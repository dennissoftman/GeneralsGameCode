"""Map plan render + layout check for generated maps (review before calling a map done).

plan(ter, objs, triggers, path) draws a top-down plan: terrain colours with hill shading, roads at their real
width, every object's real footprint (Geometry from the object INIs, rotated), water, trigger areas, waypoints
and labels for named objects. check(objs, triggers) lists layout problems:
  - two structures whose footprints overlap
  - a structure, prop or vehicle on a road
  - anything but vegetation in water
"""
import math
import os
import re

import numpy as np

import mapbuild as MB

ROAD_WIDTH = {'DirtRoad': 52.0, 'TwoLaneOld': 60.0}
_geom = None


def _num(v, default):
    m = re.match(r'\s*([-+]?\d*\.?\d+)', v or '')      # the INI parser also reads "18.5.0" as 18.5
    return float(m.group(1)) if m else default


def geometry():
    """template -> (kind 'BOX'|'CYLINDER'|'SPHERE', major, minor, kindof string), ChildObject inherits."""
    global _geom
    if _geom is not None:
        return _geom
    raw, parents = {}, {}
    idx = MB.big_index(os.path.join(MB.GAME, 'INIZH.big'))
    for name, (d, off, size) in idx.items():
        if not name.startswith('data\\ini\\object\\'):
            continue
        t = d[off:off + size].decode('latin1')
        for m in re.finditer(r'^(Object|ChildObject)\s+(\S+)[ \t]*(\S*)(.*?)(?=^(?:Object|ChildObject)\s|\Z)', t,
                             re.M | re.S):
            kind, nm, parent, body = m.groups()
            body = re.sub(r';[^\n]*', '', body)

            def g(k):
                mm = re.search(r'^\s*' + k + r'\s*=\s*([^\n]+)', body, re.M)
                return mm.group(1).strip() if mm else None
            raw[nm] = (g('Geometry'), g('GeometryMajorRadius'), g('GeometryMinorRadius'), g('KindOf') or '')
            if kind == 'ChildObject' and parent:
                parents[nm] = parent
    out = {}
    for nm in raw:
        chain, n = [], nm
        while n in raw and n not in chain:
            chain.append(n)
            n = parents.get(n)
        vals = [None, None, None, '']
        for n in reversed(chain):
            for k, v in enumerate(raw[n]):
                if v:
                    vals[k] = v
        gk = (vals[0] or 'CYLINDER').upper()
        ma = _num(vals[1], 5.0)
        out[nm] = (gk, ma, _num(vals[2], ma), vals[3].upper())
    _geom = out
    return out


def footprint(t, x, y, a):
    """Polygon (list of points) of an object's footprint in world units."""
    g = geometry().get(t) or ('CYLINDER', 8.0, 8.0, '')
    kind, ma, mi, _ = g
    if kind == 'BOX':
        c, s = math.cos(a), math.sin(a)
        return [(x + dx * ma * c - dy * mi * s, y + dx * ma * s + dy * mi * c)
                for dx, dy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    return [(x + ma * math.cos(k * math.pi / 8), y + ma * math.sin(k * math.pi / 8)) for k in range(16)]


def roads(objs):
    """[(template, (x1, y1), (x2, y2))] from the road point pairs."""
    out, start = [], None
    for t, x, y, z, a, f, d in objs.items:
        if f & MB.ROAD_POINT1:
            start = (t, x, y)
        elif f & MB.ROAD_POINT2 and start:
            out.append((start[0], (start[1], start[2]), (x, y)))
            start = None
    return out


def _owner(d):
    return dict((k, v) for k, _, v in d).get('originalOwner', '')


def _name(d):
    return dict((k, v) for k, _, v in d).get('objectName', '')


def _poly_overlap(p, q):
    """Separating axis test for convex polygons."""
    for poly in (p, q):
        n = len(poly)
        for i in range(n):
            (x1, y1), (x2, y2) = poly[i], poly[(i + 1) % n]
            nx, ny = y2 - y1, x1 - x2
            a = [nx * x + ny * y for x, y in p]
            b = [nx * x + ny * y for x, y in q]
            if max(a) <= min(b) or max(b) <= min(a):
                return False
    return True


def _seg_poly_dist(p1, p2, poly):
    def sd(px, py):
        (ax, ay), (bx, by) = p1, p2
        dx, dy = bx - ax, by - ay
        t = max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)))
        return math.hypot(px - ax - t * dx, py - ay - t * dy)
    cx = sum(x for x, _ in poly) / len(poly)
    cy = sum(y for _, y in poly) / len(poly)
    pts = poly + [((poly[i][0] + poly[(i + 1) % len(poly)][0]) / 2, (poly[i][1] + poly[(i + 1) % len(poly)][1]) / 2)
                  for i in range(len(poly))] + [(cx, cy)]
    return min(sd(x, y) for x, y in pts)


def _inside(x, y, pts):
    inside = False
    n = len(pts)
    for k in range(n):
        (x1, y1), (x2, y2) = pts[k], pts[(k + 1) % n]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1 + 1e-12) + x1:
            inside = not inside
    return inside


def _is_veg(t):
    return any(k in t for k in ('Tree', 'Bush', 'Vines', 'Grass', 'Shrub'))


def _placed(objs):
    for t, x, y, z, a, f, d in objs.items:
        if f & (MB.ROAD_POINT1 | MB.ROAD_POINT2) or t.startswith(('*', 'Amb_')):
            continue
        yield t, x, y, a, d


def check(objs, triggers, build_list=()):
    geo = geometry()
    problems = []
    items = []
    for t, x, y, a, d in _placed(objs):
        g = geo.get(t)
        if not g and not _is_veg(t):
            problems.append('unknown template (not in the object INIs): %s' % t)
        items.append((t, x, y, a, d, footprint(t, x, y, a), g[3] if g else ''))
    for b in build_list:          # structures the AI will build later count too
        name, t, x, y, a = b[:5]
        if t in geo:
            items.append((t, x, y, a, [('originalOwner', 3, 'build list')], footprint(t, x, y, a), geo[t][3]))
    structs = [it for it in items if 'STRUCTURE' in it[6] or 'IMMOBILE' in it[6] and not _is_veg(it[0])]
    big = [it for it in structs if it[0] in geo and geo[it[0]][1] >= 12]
    for i in range(len(big)):
        for j in range(i + 1, len(big)):
            a_, b_ = big[i], big[j]
            if math.hypot(a_[1] - b_[1], a_[2] - b_[2]) > geo[a_[0]][1] * 1.5 + geo[b_[0]][1] * 1.5:
                continue
            if a_[0] == b_[0] and any(k in a_[0] for k in ('Fence', 'Wall')):
                continue        # wall and fence pieces join their neighbours
            if _poly_overlap(a_[5], b_[5]):
                problems.append('overlap: %s (%d,%d) and %s (%d,%d)' % (a_[0], a_[1], a_[2], b_[0], b_[1], b_[2]))
    for t, p1, p2 in roads(objs):
        half = ROAD_WIDTH.get(t, 50) / 2
        for it in items:
            if _is_veg(it[0]) or 'INFANTRY' in it[6] or ('VEHICLE' in it[6] and _owner(it[4]) not in (
                    'teamPlyrCivilian', 'team', '')):
                continue        # combat units may stand on a road
            if _seg_poly_dist(p1, p2, it[5]) < half:
                problems.append('on road: %s (%d,%d)' % (it[0], it[1], it[2]))
    for tr in triggers:
        if not tr.water:
            continue
        for it in items:
            if not _is_veg(it[0]) and any(_inside(x, y, tr.points) for x, y in it[5]):
                problems.append('in water %s: %s (%d,%d)' % (tr.name, it[0], it[1], it[2]))
    return sorted(set(problems))


def plan(ter, objs, triggers, path, ppu=0.5, region=None, labels=True, tex_colors=None, build_list=()):
    """Draw the plan. ppu = pixels per world unit; region = (x0, y0, x1, y1) in world units (default whole map)."""
    from PIL import Image, ImageDraw, ImageFont
    H, W = ter.heights.shape
    b = ter.border
    x0, y0, x1, y1 = region or (-b * 10, -b * 10, (W - b) * 10, (H - b) * 10)
    # terrain colour per cell, hill shaded, then resampled to the plan scale
    if tex_colors is None:
        tex_colors = []
        for n in ter.textures:
            im = MB.terrain_texture_image(n).resize((1, 1), Image.Resampling.BOX)
            tex_colors.append(np.array(im.getpixel((0, 0))[:3], dtype=np.float64))
    img = np.zeros((H, W, 3))
    for k, c in enumerate(tex_colors):
        img[ter.classes == k] = c
    z = ter.heights * MB.MAP_HEIGHT_SCALE
    gx = np.zeros_like(z)
    gy = np.zeros_like(z)
    gx[:, 1:-1] = (z[:, 2:] - z[:, :-2]) / 20
    gy[1:-1, :] = (z[2:, :] - z[:-2, :]) / 20
    shade = np.clip(1.0 - 0.9 * gx + 0.9 * gy, 0.35, 1.4)
    img = np.clip(img * shade[..., None] * 0.85 + 20, 0, 255).astype(np.uint8)[::-1]
    base = Image.fromarray(img)
    cx0, cy1 = (x0 / 10 + b), (H - 1) - (y0 / 10 + b)
    cx1, cy0 = (x1 / 10 + b), (H - 1) - (y1 / 10 + b)
    wpx, hpx = int((x1 - x0) * ppu), int((y1 - y0) * ppu)
    im = base.transform((wpx, hpx), Image.Transform.EXTENT, (cx0, cy0, cx1 + 1, cy1 + 1), Image.Resampling.BILINEAR)
    dr = ImageDraw.Draw(im, 'RGBA')
    try:
        font = ImageFont.truetype('arial.ttf', max(10, int(22 * ppu)))
    except OSError:
        font = ImageFont.load_default()

    def P(x, y):
        return ((x - x0) * ppu, (y1 - y) * ppu)

    for tr in triggers:
        pts = [P(x, y) for x, y in tr.points]
        if tr.water:
            dr.polygon(pts, fill=(40, 110, 220, 150), outline=(20, 60, 200, 255))
        else:
            dr.line(pts + [pts[0]], fill=(255, 255, 255, 200), width=max(1, int(3 * ppu)))
    for t, p1, p2 in roads(objs):
        w = ROAD_WIDTH.get(t, 50) * ppu
        dr.line([P(*p1), P(*p2)], fill=(120, 85, 50, 200), width=max(1, int(w)))
        r = w / 2
        for p in (p1, p2):
            px, py = P(*p)
            dr.ellipse((px - r, py - r, px + r, py + r), fill=(120, 85, 50, 200))
    # waypoint paths (attack routes)
    wpos = {}
    for t, x, y, z_, a, f, d in objs.items:
        if t.startswith('*Waypoints'):
            wpos[dict((k, v) for k, _, v in d)['waypointID']] = (x, y)
    for a_, b_ in getattr(objs, 'links', []):
        if a_ in wpos and b_ in wpos:
            dr.line([P(*wpos[a_]), P(*wpos[b_])], fill=(255, 0, 255, 200), width=max(2, int(4 * ppu)))
    geo = geometry()
    for b in build_list:          # structures the AI builds later: outline only
        name, t, x, y, a = b[:5]
        fp = footprint(t, x, y, a)
        dr.polygon([P(px, py) for px, py in fp], outline=(255, 140, 0, 255), width=max(2, int(3 * ppu)))
        if labels:
            px, py = P(x, y)
            dr.text((px - 20, py - 8), 'later: ' + t.replace('China', ''), fill=(255, 140, 0, 255), font=font,
                    stroke_width=2, stroke_fill=(0, 0, 0, 200))
    for t, x, y, a, d in _placed(objs):
        fp = footprint(t, x, y, a)
        if not fp:
            continue
        kind = geo[t][3] if t in geo else ''
        owner = _owner(d)
        if _is_veg(t):
            fill, out = (40, 140, 40, 170), None
        elif owner == 'teamThePlayer':
            fill, out = (50, 100, 255, 210), (0, 0, 120, 255)
        elif owner in ('teamPlyrCivilian', 'team', ''):
            fill, out = ((235, 225, 200, 220) if 'STRUCTURE' in kind else (170, 170, 170, 220)), (60, 60, 60, 255)
        else:
            fill, out = (230, 40, 40, 210), (110, 0, 0, 255)
        dr.polygon([P(px, py) for px, py in fp], fill=fill, outline=out)
        if 'STRUCTURE' in kind and geo[t][0] == 'BOX':  # noqa     # facing: front edge tick
            fx, fy = x + geo[t][1] * math.cos(a), y + geo[t][1] * math.sin(a)
            dr.line([P(x, y), P(fx, fy)], fill=(0, 0, 0, 160), width=1)
    for t, x, y, z_, a, f, d in objs.items:
        if t.startswith('*Waypoints'):
            px, py = P(x, y)
            dr.ellipse((px - 4, py - 4, px + 4, py + 4), fill=(255, 0, 255, 255))
            if labels:
                nm = dict((k, v) for k, _, v in d).get('waypointName', '')
                dr.text((px + 6, py - 6), nm, fill=(255, 0, 255, 255), font=font)
    if labels:
        for t, x, y, a, d in _placed(objs):
            nm = _name(d)
            if nm or 'STRUCTURE' in geo.get(t, ('', 0, 0, ''))[3] and geo[t][1] >= 25:
                px, py = P(x, y)
                txt = nm or t.replace('Mogadishu', 'M.').replace('America', 'US ').replace('China', 'CN ')
                dr.text((px - 20, py - 8), txt, fill=(0, 0, 0, 255), font=font, stroke_width=2,
                        stroke_fill=(255, 255, 255, 220))
    im.save(path)
    return im
