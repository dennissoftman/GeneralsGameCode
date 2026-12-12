"""Build the chunks of a Zero Hour map from Python data: terrain (heights, textures with WorldBuilder-style
edge blends, cliff flags), objects, waypoints, polygon triggers, sides, teams and scripts.

Formats follow the engine readers (WorldHeightMap.cpp, SidesList.cpp, PolygonTrigger.cpp, Scripts.cpp) and
WorldBuilder's writers (WHeightMapEdit.cpp, WorldBuilderDoc.cpp). The texture blending is a port of
WorldHeightMapEdit::autoBlendOut / blendToThisClass / blendSpecificTiles (single blend layer).
"""
import io
import math
import os
import re
import struct
import sys

import numpy as np

import zhmap
from zhmap import Chunk, Writer, DICT_BOOL, DICT_INT, DICT_REAL, DICT_ASCII, DICT_UNICODE
import scriptenums as E

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
from zh2paths import GAME, GENERALS  # noqa: E402  (the installs; GENERALS may be None)

MAP_XY_FACTOR = 10.0
MAP_HEIGHT_SCALE = MAP_XY_FACTOR / 16.0
CLIFF_LIMIT = 9.8          # PATHFIND_CLIFF_SLOPE_LIMIT_F, world units over one cell
FLAG_VAL = 0x7ADA0000

# MapObject flags
ROAD_POINT1, ROAD_POINT2, ROAD_CORNER_ANGLED, ROAD_CORNER_TIGHT, ROAD_JOIN = 0x2, 0x4, 0x8, 0x40, 0x80


# ---------------------------------------------------------------------------------------------- game data

def big_index(path):
    with open(path, 'rb') as f:
        d = f.read()
    n = struct.unpack('>I', d[8:12])[0]
    p, out = 16, {}
    for _ in range(n):
        off, size = struct.unpack('>II', d[p:p + 8])
        e = d.index(b'\0', p + 8)
        out[d[p + 8:e].decode('latin1').lower().replace('/', '\\')] = (d, off, size)
        p = e + 1
    return out


_terrain_cache = {}


def terrain_texture_info(names):
    """name -> (numTiles, width) from Terrain.ini and the texture's size (64 px per tile)."""
    if not _terrain_cache:
        ini = big_index(os.path.join(GAME, 'INIZH.big'))
        d, off, s = ini['data\\ini\\terrain.ini']
        text = d[off:off + s].decode('latin1')
        tex = {}
        for m in re.finditer(r'^Terrain\s+(\S+)(.*?)^End', text, re.M | re.S):
            t = re.search(r'Texture\s*=\s*(\S+)', m.group(2))
            if t:
                tex[m.group(1)] = t.group(1).lower()
        files = {}
        for p in [os.path.join(GAME, 'TerrainZH.big')] + ([os.path.join(GENERALS, 'Terrain.big')] if GENERALS else []):
            if os.path.exists(p):
                for k, v in big_index(p).items():
                    files.setdefault(os.path.basename(k), v)
        _terrain_cache['tex'], _terrain_cache['files'] = tex, files
    out = {}
    for n in names:
        f = _terrain_cache['tex'].get(n)
        if f is None or f not in _terrain_cache['files']:
            raise KeyError('terrain texture %s not found' % n)
        d, off, s = _terrain_cache['files'][f]
        w, h = struct.unpack('<HH', d[off + 12:off + 16])   # TGA header
        tiles = min(w, h) // 64
        out[n] = (tiles * tiles, tiles)
    return out


def terrain_texture_image(name):
    """PIL image of a terrain texture (for previews)."""
    from PIL import Image
    terrain_texture_info([name])
    d, off, s = _terrain_cache['files'][_terrain_cache['tex'][name]]
    return Image.open(io.BytesIO(d[off:off + s])).convert('RGB')


# ---------------------------------------------------------------------------------------------- terrain

class Terrain:
    """Heights (0..255 per vertex) and one texture class per cell, in grid indices. World (0,0) is at
    grid (border, border); grid index = world / 10 + border."""

    def __init__(self, width, height, border, textures):
        self.w, self.h, self.border = width, height, border
        self.heights = np.zeros((height, width), dtype=np.float64)
        self.classes = np.zeros((height, width), dtype=np.int32)
        self.textures = list(textures)          # priority order: later ones blend over earlier ones
        info = terrain_texture_info(self.textures)
        self.tex_classes = []
        first = 0
        for n in self.textures:
            num, width_ = info[n]
            self.tex_classes.append((first, num, width_, n))
            first += num
        self.num_bitmap_tiles = first
        assert first <= 1024, 'too many terrain tiles'

    def world_to_grid(self, x, y):
        return x / MAP_XY_FACTOR + self.border, y / MAP_XY_FACTOR + self.border

    def grid_world(self):
        """World x, y arrays for every vertex."""
        jj, ii = np.mgrid[0:self.h, 0:self.w]
        return (ii - self.border) * MAP_XY_FACTOR, (jj - self.border) * MAP_XY_FACTOR

    def height_at(self, x, y):
        """World z at world x, y (bilinear)."""
        gx, gy = self.world_to_grid(x, y)
        i, j = int(math.floor(gx)), int(math.floor(gy))
        i = max(0, min(self.w - 2, i))
        j = max(0, min(self.h - 2, j))
        fx, fy = gx - i, gy - j
        h = self.heights
        v = (h[j, i] * (1 - fx) * (1 - fy) + h[j, i + 1] * fx * (1 - fy) + h[j + 1, i] * (1 - fx) * fy
             + h[j + 1, i + 1] * fx * fy)
        return v * MAP_HEIGHT_SCALE

    # --- tiles
    def tile_ndx(self, x, y, cls):
        first, num, width, _ = self.tex_classes[cls]
        t = first + (x // 2) % width + width * ((y // 2) % width)
        return (t << 2) + 2 * (y & 1) + (x & 1)

    def class_of_tile(self, ndx):
        t = ndx >> 2
        for k, (first, num, width, _) in enumerate(self.tex_classes):
            if first <= t < first + num:
                return k
        return -1

    def build_tiles(self):
        W, H = self.w, self.h
        C = self.classes
        # squish cells mostly surrounded by a higher class (WB does this so blends don't obliterate them)
        for _ in range(3):
            changed = 0
            for y in range(H):
                for x in range(W):
                    a = C[y, x]
                    best = None
                    for k in self._neighbor_classes(x, y):
                        if k > a and (best is None or k > best):
                            best = k
                    if best is None:
                        continue
                    sides, total = self._neighbors(x, y, best)
                    if sides > 2 or total > 5:
                        C[y, x] = best
                        changed += 1
            if not changed:
                break
        self.tiles = np.zeros((H, W), dtype=np.int16)
        self.blends = np.zeros((H, W), dtype=np.int16)
        for y in range(H):
            for x in range(W):
                self.tiles[y, x] = self.tile_ndx(x, y, C[y, x])
        self.blend_infos = [None]       # index 0 = no blend
        self._blend_lookup = {}
        for y in range(H):
            for x in range(W):
                a = C[y, x]
                best = None
                for k in self._neighbor_classes(x, y):
                    if k > a and (best is None or k > best):
                        best = k
                if best is not None:
                    self._blend_to_class(x, y, best)

    def _clamped(self, x, y):
        return self.classes[min(max(y, 0), self.h - 1), min(max(x, 0), self.w - 1)]

    def _neighbor_classes(self, x, y):
        s = set()
        for i in (x - 1, x, x + 1):
            for j in (y - 1, y, y + 1):
                if (i, j) != (x, y) and 0 <= i < self.w and 0 <= j < self.h:
                    s.add(int(self.classes[j, i]))
        return s

    def _neighbors(self, x, y, cls):
        sides = total = 0
        for i in (x - 1, x, x + 1):
            for j in (y - 1, y, y + 1):
                if (i, j) == (x, y):
                    continue
                if self._clamped(i, j) == cls:
                    total += 1
                    if i == x or j == y:
                        sides += 1
        return sides, total

    def _blend_to_class(self, x, y, cls):
        sides, total = self._neighbors(x, y, cls)
        if total < 1:
            return
        W, H = self.w, self.h
        if sides == 0:
            for i in (x - 1, x, x + 1):
                if not 0 <= i < W:
                    continue
                for j in (y - 1, y, y + 1):
                    if not 0 <= j < H or (i, j) == (x, y):
                        continue
                    if self.classes[j, i] == cls:
                        self._blend_tile(x, y, i, j, cls)
                        return
        elif sides == 1:
            for i in (x - 1, x, x + 1):
                if not 0 <= i < W:
                    continue
                for j in (y - 1, y, y + 1):
                    if i != x and j != y:
                        continue
                    if not 0 <= j < H or (i, j) == (x, y):
                        continue
                    if self.classes[j, i] == cls:
                        self._blend_tile(x, y, i, j, cls)
                        return
        elif sides == 2:
            top = bottom = left = right = False
            for i in (x - 1, x, x + 1):
                if not 0 <= i < W:
                    continue
                for j in (y - 1, y, y + 1):
                    if i != x and j != y:
                        continue
                    if not 0 <= j < H or (i, j) == (x, y):
                        continue
                    if self.classes[j, i] == cls:
                        if i == x:
                            if j > y:
                                top = True
                            else:
                                bottom = True
                        elif i < x:
                            left = True
                        else:
                            right = True
            sx, sy = x, y
            if top:
                sy -= 1
            if bottom:
                sy += 1
            if left:
                sx += 1
            if right:
                sx -= 1
            self._blend_specific(x, y, sx, sy, self.tile_ndx(x, y, cls), True)

    def _blend_tile(self, x, y, sx, sy, cls):
        bt = self.tile_ndx(x, y, cls)
        if self.tiles[y, x] == bt:
            self.blends[y, x] = 0
            return
        self._blend_specific(x, y, sx, sy, bt, False)

    def _blend_specific(self, x, y, sx, sy, blend_ndx, long_diag):
        horiz = vert = rdiag = ldiag = 0
        if sy == y:
            horiz, inverted = 1, int(sx < x)
        elif sx == x:
            vert, inverted = 1, int(sy < y)
        else:
            if sx > x:
                rdiag = 1
            else:
                ldiag = 1
            inverted = int(sy < y)
            if long_diag:
                inverted = 1 - inverted
                rdiag, ldiag = 1 - rdiag, 1 - ldiag
        key = (int(blend_ndx), horiz, vert, rdiag, ldiag, inverted, int(long_diag), -1)
        k = self._blend_lookup.get(key)
        if k is None:
            if len(self.blend_infos) >= 16192:
                return
            k = len(self.blend_infos)
            self.blend_infos.append(key)
            self._blend_lookup[key] = k
        self.blends[y, x] = k

    # --- cliffs
    def cliff_bits(self):
        z = self.heights * MAP_HEIGHT_SCALE
        a, b, c, d = z[:-1, :-1], z[:-1, 1:], z[1:, :-1], z[1:, 1:]
        rng = np.maximum(np.maximum(a, b), np.maximum(c, d)) - np.minimum(np.minimum(a, b), np.minimum(c, d))
        cliff = np.zeros((self.h, self.w), dtype=bool)
        cliff[:-1, :-1] = rng > CLIFF_LIMIT
        return cliff

    # --- chunks
    def height_chunk(self, boundary):
        h = np.clip(np.rint(self.heights), 0, 255).astype(np.uint8)
        w = Writer({})
        w.i32(self.w).i32(self.h).i32(self.border).i32(1).i32(boundary[0]).i32(boundary[1])
        w.i32(self.w * self.h).raw(h.tobytes())
        return Chunk('HeightMapData', 4, bytes(w.b))

    def blend_chunk(self, names):
        W, H = self.w, self.h
        size = W * H
        w = Writer(names)
        w.i32(size)
        w.raw(self.tiles.astype('<i2').tobytes())
        w.raw(self.blends.astype('<i2').tobytes())
        w.raw(np.zeros(size, dtype='<i2').tobytes())       # extra blend layer
        w.raw(np.zeros(size, dtype='<i2').tobytes())       # cliff info indices
        flip_w = (W + 7) // 8
        cliff = self.cliff_bits()
        bits = np.zeros((H, flip_w), dtype=np.uint8)
        for x in range(W):
            bits[:, x >> 3] |= (cliff[:, x].astype(np.uint8) << (x & 7))
        w.raw(bits.tobytes())
        w.i32(self.num_bitmap_tiles).i32(len(self.blend_infos)).i32(1)
        w.i32(len(self.tex_classes))
        for first, num, width, name in self.tex_classes:
            w.i32(first).i32(num).i32(width).i32(0).astr(name)
        w.i32(0).i32(0)                                   # no edge tile classes
        for info in self.blend_infos[1:]:
            ndx, horiz, vert, rdiag, ldiag, inverted, long_diag, edge = info
            w.i32(ndx).byte(horiz).byte(vert).byte(rdiag).byte(ldiag).byte(inverted).byte(long_diag)
            w.i32(edge).i32(FLAG_VAL - (1 << 32) if FLAG_VAL >= 1 << 31 else FLAG_VAL)
        return Chunk('BlendTileData', 8, bytes(w.b))


# ---------------------------------------------------------------------------------------------- objects

def obj_dict(owner='team', name=None, extra=None, health=100):
    d = [('objectInitialHealth', DICT_INT, health), ('objectEnabled', DICT_BOOL, True),
         ('objectIndestructible', DICT_BOOL, False), ('objectUnsellable', DICT_BOOL, False),
         ('objectPowered', DICT_BOOL, True), ('objectRecruitableAI', DICT_BOOL, True),
         ('objectTargetable', DICT_BOOL, False), ('originalOwner', DICT_ASCII, owner)]
    if name:
        d.append(('objectName', DICT_ASCII, name))
    for item in (extra or []):
        d.append(item)
    return d


class Objects:
    def __init__(self):
        self.items = []          # (template, x, y, z, angle, flags, dict)
        self.uid = 0
        self.waypoint_ids = {}
        self.links = []

    def add(self, template, x, y, angle=0.0, owner='team', name=None, flags=0, z=0.0, extra=None, health=100):
        self.uid += 1
        d = obj_dict(owner, name, extra, health)
        d.append(('uniqueID', DICT_ASCII, '%s %d' % (template, self.uid)))
        self.items.append((template, float(x), float(y), float(z), float(angle), flags, d))

    def waypoint(self, name, x, y, labels=()):
        wid = len(self.waypoint_ids) + 1
        self.waypoint_ids[name] = wid
        extra = [('waypointID', DICT_INT, wid), ('waypointName', DICT_ASCII, name)]
        for k in range(3):
            extra.append(('waypointPathLabel%d' % (k + 1), DICT_ASCII, labels[k] if k < len(labels) else ''))
        self.add('*Waypoints/Waypoint', x, y, extra=extra)
        return wid

    def path(self, label, points):
        prev = None
        for k, (x, y) in enumerate(points):
            wid = self.waypoint('%s_%02d' % (label, k + 1), x, y, (label,))
            if prev is not None:
                self.links.append((prev, wid))
            prev = wid

    def road(self, template, points, corner=ROAD_CORNER_TIGHT):
        """A polyline of road segments; consecutive segments share points so the road joins up."""
        for k in range(len(points) - 1):
            (x1, y1), (x2, y2) = points[k], points[k + 1]
            f1 = ROAD_POINT1 | (corner if k > 0 else 0)
            f2 = ROAD_POINT2 | (corner if k < len(points) - 2 else 0)
            self.add(template, x1, y1, flags=f1)
            self.add(template, x2, y2, flags=f2)

    def chunk(self, names):
        ol = Chunk('ObjectsList', 3, children=[])
        for t, x, y, z, a, f, d in self.items:
            w = Writer(names)
            w.f32(x).f32(y).f32(z).f32(a).i32(f).astr(t).dict(d)
            ol.children.append(Chunk('Object', 3, bytes(w.b)))
        return ol

    def links_chunk(self, names):
        w = Writer(names)
        w.i32(len(self.links))
        for a, b in self.links:
            w.i32(a).i32(b)
        return Chunk('WaypointsList', 1, bytes(w.b))


# ---------------------------------------------------------------------------------------------- triggers

class Trigger:
    def __init__(self, name, points, water=False, z=0):
        self.name, self.points, self.water, self.z = name, points, water, z


def triggers_chunk(triggers, names):
    w = Writer(names)
    w.i32(len(triggers))
    for k, t in enumerate(triggers):
        w.astr(t.name).astr('').i32(k + 1).byte(1 if t.water else 0).byte(0).i32(0)
        w.i32(len(t.points))
        for x, y in t.points:
            w.i32(int(round(x))).i32(int(round(y))).i32(int(round(t.z)))
    return Chunk('PolygonTriggers', 4, bytes(w.b))


# ---------------------------------------------------------------------------------------------- scripts

COORD3D = E.PARAMS['COORD3D']
KINDOF = {'STRUCTURE': 7, 'INFANTRY': 8, 'VEHICLE': 9}
CMP = {'<': 0, '<=': 1, '==': 2, '>=': 3, '>': 4, '!=': 5}

# Parameter types whose value is a string (everything else: int or real)
_STRING_PARAMS = {'SCRIPT', 'TEAM', 'COUNTER', 'FLAG', 'WAYPOINT', 'TRIGGER_AREA', 'TEXT_STRING', 'SIDE', 'SOUND',
                  'SCRIPT_SUBROUTINE', 'UNIT', 'OBJECT_TYPE', 'TEAM_STATE', 'DIALOG', 'MUSIC', 'MOVIE',
                  'WAYPOINT_PATH', 'LOCALIZED_TEXT', 'BRIDGE', 'ATTACK_PRIORITY_SET', 'SPECIAL_POWER', 'SCIENCE',
                  'UPGRADE', 'COMMANDBUTTON_ABILITY', 'BOUNDARY', 'COMMAND_BUTTON',
                  'FONT_NAME', 'OBJECT_STATUS', 'COMMANDBUTTON_ALL_ABILITIES', 'SKIRMISH_WAYPOINT_PATH',
                  'EMOTICON', 'OBJECT_PANEL_FLAG', 'FACTION_NAME', 'OBJECT_TYPE_LIST', 'REVEALNAME'}
_REAL_PARAMS = {'REAL', 'ANGLE', 'PERCENT'}

# Parameter lists the template table parser can't see (set in loops in ScriptEngine.cpp)
_PARAM_OVERRIDES = {
    'CAMERA_FADE_MULTIPLY': ['REAL', 'REAL', 'INT', 'INT', 'INT'],
    'CAMERA_FADE_ADD': ['REAL', 'REAL', 'INT', 'INT', 'INT'],
}


def _param(ptype, value):
    t = E.PARAMS[ptype]
    if ptype == 'COORD3D':
        return struct.pack('<i3f', t, *value)
    i, r, s = 0, 0.0, ''
    if ptype in _STRING_PARAMS:
        s = value
    elif ptype in _REAL_PARAMS:
        r = float(value)
    elif ptype == 'KIND_OF_PARAM':
        i, s = KINDOF[value], value
    elif ptype == 'COMPARISON':
        i = CMP[value] if isinstance(value, str) else int(value)
    else:
        i = int(value)
    e = s.encode('latin1')
    return struct.pack('<iif', t, i, r) + struct.pack('<H', len(e)) + e


class Op:
    """One condition or action: name and its parameter values in template order."""

    def __init__(self, name, *args):
        self.name, self.args = name, args


def C(name, *args):
    return Op(name, *args)


def A(name, *args):
    return Op(name, *args)


class Script:
    def __init__(self, name, conds, actions, else_actions=(), active=True, once=True, subroutine=False,
                 delay=0, comment='', difficulties=(1, 1, 1)):
        """conds: list of OR clauses, each a list of AND-ed conditions (a single list = one clause)."""
        if conds and isinstance(conds[0], Op):
            conds = [conds]
        self.name, self.conds, self.actions, self.else_actions = name, conds, actions, else_actions
        self.active, self.once, self.subroutine, self.delay = active, once, subroutine, delay
        self.comment, self.diff = comment, difficulties


class Group:
    def __init__(self, name, scripts, active=True, subroutine=False):
        self.name, self.scripts, self.active, self.subroutine = name, scripts, active, subroutine


def _op_chunk(w, chunk_name, version, op, is_cond):
    table = E.CONDITION_PARAMS if is_cond else E.ACTION_PARAMS
    enum = E.CONDITIONS if is_cond else E.ACTIONS
    ptypes = _PARAM_OVERRIDES.get(op.name) or table[op.name][0]
    if len(ptypes) != len(op.args):
        raise ValueError('%s takes %s, got %r' % (op.name, ptypes, op.args))
    b = Writer(w.names)
    b.i32(enum[op.name])
    b.u32(b.nid(op.name) << 8 | DICT_ASCII)
    b.i32(len(ptypes))
    for pt, v in zip(ptypes, op.args):
        b.raw(_param(pt, v))
    w.chunk(chunk_name, version, bytes(b.b))


def _script_chunk(w, s):
    b = Writer(w.names)
    b.astr(s.name).astr(s.comment).astr('').astr('')
    b.byte(int(s.active)).byte(int(s.once)).byte(s.diff[0]).byte(s.diff[1]).byte(s.diff[2])
    b.byte(int(s.subroutine)).i32(s.delay)
    for clause in (s.conds or [[C('CONDITION_TRUE')]]):
        o = Writer(w.names)
        for c in clause:
            _op_chunk(o, 'Condition', 4, c, True)
        b.chunk('OrCondition', 1, bytes(o.b))
    for a in s.actions:
        _op_chunk(b, 'ScriptAction', 2, a, False)
    for a in s.else_actions:
        _op_chunk(b, 'ScriptActionFalse', 2, a, False)
    w.chunk('Script', 2, bytes(b.b))


def script_list_bytes(w, items):
    """Scripts first, then groups (the engine's order)."""
    b = Writer(w.names)
    for it in items:
        if isinstance(it, Script):
            _script_chunk(b, it)
    for it in items:
        if isinstance(it, Group):
            g = Writer(w.names)
            g.astr(it.name).byte(int(it.active)).byte(int(it.subroutine))
            for s in it.scripts:
                _script_chunk(g, s)
            b.chunk('ScriptGroup', 2, bytes(g.b))
    w.chunk('ScriptList', 1, bytes(b.b))


# ---------------------------------------------------------------------------------------------- sides

class Side:
    def __init__(self, name, faction='', human=False, display=None, allies='', enemies='', color=None):
        self.name, self.faction, self.human = name, faction, human
        self.display = display if display is not None else (name or 'Neutral')
        self.allies, self.enemies, self.color = allies, enemies, color
        self.build_list = []
        self.scripts = []

    def dict(self):
        d = [('playerName', DICT_ASCII, self.name), ('playerIsHuman', DICT_BOOL, self.human),
             ('playerDisplayName', DICT_UNICODE, self.display), ('playerFaction', DICT_ASCII, self.faction),
             ('playerAllies', DICT_ASCII, self.allies), ('playerEnemies', DICT_ASCII, self.enemies)]
        if self.color is not None:
            d.append(('playerColor', DICT_INT, self.color))
        return d


def team_dict(name, owner, singleton=True, units=(), on_create='', on_destroyed='', max_instances=1, home='',
              priority=50, recruitable=False, description='', production_condition='', idle_frames=0,
              auto_reinforce=False, aggressiveness=0):
    """Team dict. For AI-built teams like retail missions: production_condition = a subroutine script the AI checks
    before building the team, home = muster waypoint, idle_frames = gather time before the on-create script."""
    d = [('teamName', DICT_ASCII, name), ('teamOwner', DICT_ASCII, owner), ('teamIsSingleton', DICT_BOOL, singleton)]
    if units or on_create or not singleton:
        for k in range(7):
            if k < len(units):
                t, mn, mx = units[k]
                d += [('teamUnitType%d' % (k + 1), DICT_ASCII, t), ('teamUnitMinCount%d' % (k + 1), DICT_INT, mn),
                      ('teamUnitMaxCount%d' % (k + 1), DICT_INT, mx)]
            else:
                d += [('teamUnitMinCount%d' % (k + 1), DICT_INT, 0), ('teamUnitMaxCount%d' % (k + 1), DICT_INT, 0)]
        d += [('teamExecutesActionsOnCreate', DICT_BOOL, bool(on_create)), ('teamProductionPriority', DICT_INT, priority),
              ('teamDescription', DICT_ASCII, description), ('teamMaxInstances', DICT_INT, max_instances),
              ('teamProductionPrioritySuccessIncrease', DICT_INT, 0),
              ('teamProductionPriorityFailureDecrease', DICT_INT, 0), ('teamInitialIdleFrames', DICT_INT, idle_frames),
              ('teamDestroyedThreshold', DICT_REAL, 1.0), ('teamOnCreateScript', DICT_ASCII, on_create),
              ('teamOnDestroyedScript', DICT_ASCII, on_destroyed), ('teamIsAIRecruitable', DICT_BOOL, recruitable),
              ('teamHome', DICT_ASCII, home), ('teamProductionCondition', DICT_ASCII, production_condition),
              ('teamAutoReinforce', DICT_BOOL, auto_reinforce), ('teamAggressiveness', DICT_INT, aggressiveness)]
    return d


def sides_chunk(sides, teams, names):
    w = Writer(names)
    w.i32(len(sides))
    for s in sides:
        w.dict(s.dict())
        w.i32(len(s.build_list))
        for b in s.build_list:
            # (objectName, template, x, y, angle, initiallyBuilt, rebuilds, script, health, whiner, unsellable, repairable)
            name, tmpl, x, y, ang, built, rebuilds = b[:7]
            w.astr(name).astr(tmpl).f32(x).f32(y).f32(0.0).f32(ang).byte(int(built)).i32(rebuilds)
            w.astr('').i32(100).byte(1).byte(0).byte(1)
    w.i32(len(teams))
    for t in teams:
        w.dict(t)
    psl = Writer(names)
    for s in sides:
        script_list_bytes(psl, s.scripts)
    w.chunk('PlayerScriptsList', 1, bytes(psl.b))
    return Chunk('SidesList', 3, bytes(w.b))


def world_info_chunk(names, map_name_label, weather=0):
    w = Writer(names)
    w.dict([('weather', DICT_INT, weather), ('mapName', DICT_ASCII, map_name_label), ('compression', DICT_INT, 0)])
    return Chunk('WorldInfo', 1, bytes(w.b))
