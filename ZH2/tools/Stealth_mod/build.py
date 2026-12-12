"""ZH 2.0 stealth rework: data build. The engine side is GameLogic/ZH2Stealth.h (per-player detection,
close-range spotting, firing reveals to the target, creeping, shimmer).

Reads vanilla archives, and for an INI file that PowerCost_mod also changes, PowerCost's staged copy
(so both changes land in one file; ZH2\\tools\\ZH2_mod\\package.py lets this feature replace those files). Writes
  staging\\!Stealth.big.staged            INI, English strings
  staging\\!00RussianStealth.big.staged   Russian strings
and copies of every generated file to generated\\ for review.

What it changes:
- hidden buildings (camo netting, Kassad): firing and being hit no longer reveal them to everyone (the engine
  reveals them to the target / attacker only); Stinger Site soldiers follow their site.
- infantry may stay hidden while moving (the engine makes hidden units creep at 70%; the Stealth General's at full speed).
- Burton, Black Lotus and the stealth Hacker: revealed to everyone for their whole ability (unpacking
  included) and 4 s after.
- scans (Spy Satellite, Radar Van scan, Strategy Center) can't find buildings.
- camo netting costs $300 (was $500); new tooltips for camo netting and camouflage.
- anti-air (engine: GameLogic/ZH2AntiAir.h): gun units' tooltips say helicopters and weak vs. jets.

Usage: python -I build.py
"""
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
from zh2paths import GAME, TOOLS  # noqa: E402  (the Zero Hour install; ZH2/tools)
STAGING = os.path.join(HERE, 'staging')
GENERATED = os.path.join(HERE, 'generated')
OUT_BIG = '!Stealth.big.staged'
RU_BIG = '!00RussianStealth.big.staged'
LAYER_ON = os.path.join(TOOLS, 'PowerCost_mod', 'staging', '!PowerCost.big.staged')
BS = chr(92)
CRLF = '\r\n'

CAMO_NET_COST = 300
INFILTRATOR_STEALTH_DELAY = 4000		# ms hidden units stay revealed after their ability (and re-hide delay)
INFILTRATORS = ('ColonelBurton', 'BlackLotus', 'InfantryHacker')
# The Stealth General (Slth_ objects) is built around hiding (designed with the user 2026-12-08):
# his hidden units don't slow down, and his buildings are spotted closer and hide again after a while.
KASSAD_PREFIX = 'Slth_'
KASSAD_CREEP_SPEED = '100%'
KASSAD_BUILDING_SPOT_RANGE = 100		# others: 150 (engine ZH2_SPOT_BUILDING_RANGE)
KASSAD_REHIDE_TIME = 20000			# ms after the last enemy spot or hit; others stay found for good
SCANS = ('SpySatellitePing', 'RadarVanPing')	# plus every Strategy Center detector (InitiallyDisabled)
UNIT_REVEAL_FLAGS = {'ATTACKING', 'TAKING_DAMAGE', 'FIRING_PRIMARY', 'FIRING_SECONDARY', 'FIRING_TERTIARY'}

STRINGS = {
    'CONTROLBAR:ZH2ToolTipGLACamoNetting':
        'This structure gains camouflage.\n'
        'Scans can\'t see it. Enemy ground units that come close, and detectors, find it for good\n'
        '(Stealth General: it hides again 20 s after they leave).\n'
        'Firing gives it away to its target.',
    'CONTROLBAR:ZH2ToolTipGLAUpgradeCamouflage':
        'Rebels are hidden from enemy sight when not shooting.\n'
        'Hidden units move slower. Enemies right next to them spot them.',
}
STRINGS_RU = {
    'CONTROLBAR:ZH2ToolTipGLACamoNetting':
        'Это здание будет замаскировано.\n'
        'Сканирование его не обнаруживает. Вражеские наземные войска, подошедшие близко, и детекторы находят его навсегда\n'
        '(у генерала-невидимки оно снова скрывается через 20 с после их ухода).\n'
        'Открыв огонь, оно выдаёт себя тому, по кому стреляет.',
    'CONTROLBAR:ZH2ToolTipGLAUpgradeCamouflage':
        'Повстанцы невидимы для врага, пока не стреляют.\n'
        'Скрытые бойцы передвигаются медленнее. Враг, подошедший вплотную, их замечает.',
}

# ZH 2.0 anti-air (engine: GameLogic/ZH2AntiAir.h): guns hit fast jets 1 time in 4, so their tooltips say
# "helicopters" and "weak vs. jets". Vanilla label -> (new label, EN, RU). The Gattling Cannon building
# keeps full damage and its tooltip.
ANTI_AIR = {
    'CONTROLBAR:ToolTipGLABuildQuadCannon': ('CONTROLBAR:ZH2ToolTipGLABuildQuadCannon',
        'Can upgrade weapon with scavenged parts from enemy kills\n \nStrong vs. infantry, helicopters\nWeak vs. tanks, jets',
        'Может улучшить своё орудие с помощью обломков уничтоженной техники врага.\n \nСильна против пехоты и вертолётов\nСлаба против танков и реактивных самолётов'),
    'CONTROLBAR:ToolTipChinaBuildGattlingTank': ('CONTROLBAR:ZH2ToolTipChinaBuildGattlingTank',
        'Strong vs. infantry, helicopters\nWeak vs. tanks, jets',
        'Силён против пехоты и вертолётов\nСлаб против танков и реактивных самолётов'),
    'CONTROLBAR:ToolTipChinaBuildMiniGunner': ('CONTROLBAR:ZH2ToolTipChinaBuildMiniGunner',
        'Strong vs. infantry, helicopters\nWeak vs. tanks, jets',
        'Силён против пехоты и вертолётов\nСлаб против танков и реактивных самолётов'),
    'CONTROLBAR:TooltipUpgradeChinaOverlordGattlingCannon': ('CONTROLBAR:ZH2TooltipUpgradeChinaOverlordGattlingCannon',
        'Build a Gattling Cannon on this Overlord\n \nStrong vs. infantry, helicopters\nWeak vs. jets',
        'Построить пулемётную пушку на этом «Владыке»\n \nСильна против пехоты и вертолётов\nСлаба против реактивных самолётов'),
    'CONTROLBAR:Tank_TooltipUpgradeChinaOverlordGattlingCannon': ('CONTROLBAR:ZH2Tank_TooltipUpgradeChinaOverlordGattlingCannon',
        'Build a Gattling Cannon on this Emperor\n \nStrong vs. infantry, helicopters\nWeak vs. jets',
        'Построить пулемётную пушку на этом «Императоре»\n \nСильна против пехоты и вертолётов\nСлаба против реактивных самолётов'),
    'CONTROLBAR:TooltipUpgradeChinaHelixGattlingCannon': ('CONTROLBAR:ZH2TooltipUpgradeChinaHelixGattlingCannon',
        'Build a Gattling Cannon on this Helix\n \nStrong vs. infantry, helicopters\nWeak vs. jets',
        'Построить пулемёт на этой «Улитке»\n \nСилён против пехоты и вертолётов\nСлаб против реактивных самолётов'),
}
for _old, (_new, _en, _ru) in ANTI_AIR.items():
    STRINGS[_new] = _en
    STRINGS_RU[_new] = _ru


def p(*parts):
    return BS.join(parts)


# --------------------------------------------------------------------------------------
# Archives
# --------------------------------------------------------------------------------------
def read_big(path):
    with open(path, 'rb') as f:
        data = f.read()
    assert data[:4] == b'BIGF', path
    n = struct.unpack('>I', data[8:12])[0]
    pos, files = 16, {}
    for _ in range(n):
        off, size = struct.unpack('>II', data[pos:pos + 8])
        end = data.index(b'\0', pos + 8)
        files[data[pos + 8:end].decode('latin1').lower()] = data[off:off + size]
        pos = end + 1
    return files


def big_names(path):
    with open(path, 'rb') as f:
        head = f.read(16)
        n, hdr = struct.unpack('>II', head[8:16])
        f.seek(0)
        data = f.read(hdr)
    pos, out = 16, []
    for _ in range(n):
        off, size = struct.unpack('>II', data[pos:pos + 8])
        end = data.index(b'\0', pos + 8)
        out.append((data[pos + 8:end].decode('latin1'), off, size))
        pos = end + 1
    return out


class Sources:
    """Vanilla archives in load order (first file wins; ZH2 '!' archives skipped), with PowerCost's staged
    files on top: an INI both features change must carry both changes."""

    def __init__(self):
        self.files = {}
        for b in sorted(f for f in os.listdir(GAME) if f.lower().endswith('.big') and not f.startswith('!')):
            path = os.path.join(GAME, b)
            for n, o, s in big_names(path):
                self.files.setdefault(n.lower(), (path, o, s, n))
        self.layer = read_big(LAYER_ON) if os.path.exists(LAYER_ON) else {}
        if not self.layer:
            sys.exit('ERROR: %s missing: build PowerCost_mod first (ZH2\\tools\\ZH2_mod\\package.py does)' % LAYER_ON)
        self.layered = set()

    def names(self, prefix):
        """archive names (original case) starting with prefix"""
        return sorted(v[3] for k, v in self.files.items() if k.startswith(prefix.lower()))

    def read(self, name):
        key = name.lower()
        if key in self.layer:
            self.layered.add(name)
            return self.layer[key]
        path, o, s, _ = self.files[key]
        with open(path, 'rb') as f:
            f.seek(o)
            return f.read(s)


def pack_big(files, out):
    items = sorted(files.items(), key=lambda kv: kv[0].lower())
    hdrlen = 16 + sum(8 + len(n.encode('latin1')) + 1 for n, _ in items)
    idx, blobs, off = [], [], hdrlen
    for n, d in items:
        idx.append(struct.pack('>II', off, len(d)) + n.encode('latin1') + b'\0')
        blobs.append(d)
        off += len(d)
    blob = b'BIGF' + struct.pack('<I', hdrlen + sum(map(len, blobs))) + struct.pack('>II', len(items), hdrlen)
    tmp = out + '.part'
    with open(tmp, 'wb') as w:
        w.write(blob + b''.join(idx) + b''.join(blobs))
    os.replace(tmp, out)


# --------------------------------------------------------------------------------------
# INI editing
# --------------------------------------------------------------------------------------
def code(line):
    return line.split(';')[0].split('//')[0].strip()


def objects(lines):
    """(name, start, end) of every top-level Object block; end is the index of its End line."""
    out, i = [], 0
    while i < len(lines):
        m = re.match(r'^(Object|ObjectReskin)\s+(\S+)', lines[i])
        if m:
            j = i + 1
            while j < len(lines) and not re.match(r'^End\b', lines[j]):
                j += 1
            out.append((m.group(2), i, j))
            i = j
        i += 1
    return out


def modules(lines, start, end, kind):
    """(start, end) of each module of this kind inside an object; end is the index of its End line."""
    out, i = [], start + 1
    while i < end:
        m = re.match(r'^\s+(Behavior|Update|Upgrade|Body|Draw)\s*=\s*(\w+)\b', lines[i])
        if m and m.group(2) == kind:
            j = i + 1
            while j < end and code(lines[j]).lower() != 'end':
                j += 1
            out.append((i, j))
            i = j
        i += 1
    return out


def obj_end(lines, start):
    j = start + 1
    while j < len(lines) and not re.match(r'^End\b', lines[j]):
        j += 1
    return j


def kindof(lines, start, end):
    for i in range(start + 1, end):
        m = re.match(r'^\s*KindOf\s*=\s*(.*)', code(lines[i]))
        if m:
            return set(m.group(1).split())
    return set()


def field(lines, s, e, key):
    for i in range(s + 1, e):
        m = re.match(r'^(\s*)%s\s*=\s*(.*)$' % key, code(lines[i]))
        if m:
            return i, m.group(2).strip()
    return None, None


def set_field(lines, s, e, key, value, log, what):
    i, old = field(lines, s, e, key)
    indent = re.match(r'^(\s*)', lines[s + 1]).group(1) or '    '
    if i is None:
        lines.insert(e, '%s%s = %s ; ZH2: stealth' % (indent, key, value))
        log.append('%s: + %s = %s' % (what, key, value))
        return 1
    if old != str(value):
        lead = re.match(r'^(\s*)', lines[i]).group(1)
        lines[i] = '%s%s = %s ; ZH2: stealth (was %s)' % (lead, key, value, old)
        log.append('%s: %s %s -> %s' % (what, key, old, value))
    return 0


def edit_objects(text, fname, log):
    lines = text.split(CRLF) if CRLF in text else text.split('\n')
    sep = CRLF if CRLF in text else '\n'
    changed = False
    # walk objects from the end so inserted lines don't move the ones still to do
    for name, start, end in reversed(objects(lines)):
        kinds = kindof(lines, start, end)
        what = '%s %s' % (fname, name)
        before = list(lines)
        stealth = modules(lines, start, end, 'StealthUpdate')
        for s, e in reversed(stealth):
            i, flags = field(lines, s, e, 'StealthForbiddenConditions')
            if i is not None:
                cur = [f for f in flags.split() if f.upper() != 'NONE']
                new = cur
                if 'STRUCTURE' in kinds or 'StingerSoldier' in name:
                    # the engine reveals a firing / hit hidden building to its target / attacker only;
                    # Stinger Site soldiers follow their site (they share its detection)
                    new = [f for f in new if f.upper() not in UNIT_REVEAL_FLAGS]
                if 'INFANTRY' in kinds:
                    new = [f for f in new if f.upper() != 'MOVING']	# creeping instead
                if new != cur:
                    set_field(lines, s, e, 'StealthForbiddenConditions', ' '.join(new) or 'NONE', log, what)
            if name.startswith(KASSAD_PREFIX):
                e += set_field(lines, s, e, 'ZH2CreepSpeed', KASSAD_CREEP_SPEED, log, what)
                if 'STRUCTURE' in kinds:
                    e += set_field(lines, s, e, 'ZH2SpotRange', KASSAD_BUILDING_SPOT_RANGE, log, what)
                    e += set_field(lines, s, e, 'ZH2RehideTime', KASSAD_REHIDE_TIME, log, what)
            if any(t in name for t in INFILTRATORS):
                set_field(lines, s, e, 'StealthDelay', INFILTRATOR_STEALTH_DELAY, log, what)
        if stealth and any(t in name for t in INFILTRATORS):
            # caught in the act: revealed to everyone for the whole ability, unpacking included
            for s, e in reversed(modules(lines, start, obj_end(lines, start), 'SpecialAbilityUpdate')):
                _, unpack = field(lines, s, e, 'UnpackTime')
                if unpack is None or int(float(unpack)) <= 0:
                    continue
                e += set_field(lines, s, e, 'LoseStealthOnTrigger', 'Yes', log, what)
                set_field(lines, s, e, 'PreTriggerUnstealthTime', int(float(unpack)), log, what)
        is_scan = name in SCANS
        for s, e in reversed(modules(lines, start, obj_end(lines, start), 'StealthDetectorUpdate')):
            _, disabled = field(lines, s, e, 'InitiallyDisabled')
            if is_scan or ('StrategyCenter' in name and (disabled or '').lower() == 'yes'):
                set_field(lines, s, e, 'ExtraForbiddenKindOf', 'STRUCTURE', log, what)
        changed |= lines != before
    return (sep.join(lines), changed)


def edit_block_field(text, header, key, value, log):
    lines = text.split(CRLF)
    for i, l in enumerate(lines):
        if re.match(r'^%s\s*$' % re.escape(header), code(l)):
            j = i + 1
            while code(lines[j]).lower() != 'end':
                j += 1
            set_field(lines, i, j, key, value, log, header)
            return CRLF.join(lines)
    sys.exit('ERROR: %s not found' % header)


def strings_file(d):
    lines = ['; ZH 2.0 stealth rework (UTF-8). LABEL = text, \\n is a line break.']
    lines += ['%s = %s' % (k, v.replace('\n', '\\n')) for k, v in d.items()]
    return (CRLF.join(lines) + CRLF).encode('utf-8')


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    src = Sources()
    files, log = {}, []
    enc = lambda t: t.encode('latin1')

    for real in src.names(p('Data', 'INI', 'Object') + BS):
        if not real.lower().endswith('.ini'):
            continue
        name = real
        text = src.read(real).decode('latin1')
        if 'StealthUpdate' not in text and 'StealthDetectorUpdate' not in text:
            continue
        new, changed = edit_objects(text, name.split(BS)[-1], log)
        if changed:
            files[real] = enc(new)

    up = p('Data', 'INI', 'Upgrade.ini')
    files[up] = enc(edit_block_field(src.read(up).decode('latin1'), 'Upgrade Upgrade_GLACamoNetting', 'BuildCost', CAMO_NET_COST, log))
    cb = p('Data', 'INI', 'CommandButton.ini')
    text = src.read(cb).decode('latin1')
    for button in ('CommandButton Command_UpgradeGLACamoNetting', 'CommandButton Command_UpgradeCamoNetting'):
        text = edit_block_field(text, button, 'DescriptLabel', 'CONTROLBAR:ZH2ToolTipGLACamoNetting', log)
    text = edit_block_field(text, 'CommandButton Command_UpgradeGLACamouflage', 'DescriptLabel', 'CONTROLBAR:ZH2ToolTipGLAUpgradeCamouflage', log)
    for old_label, (new_label, _en, _ru) in ANTI_AIR.items():
        pat = re.compile(r'^(\s*DescriptLabel\s*=\s*)' + re.escape(old_label) + r'(?=\s)', re.M)
        text, n = pat.subn(lambda m: m.group(1) + new_label, text)
        if n == 0:
            raise SystemExit('no button uses ' + old_label)
        log.append('CommandButton.ini: %d buttons %s -> %s' % (n, old_label, new_label))
    files[cb] = enc(text)

    strings_path = p('Data', 'English', 'Strings', 'Stealth.txt')
    files[strings_path] = strings_file(STRINGS)
    ru_files = {strings_path: strings_file(STRINGS_RU)}

    os.makedirs(STAGING, exist_ok=True)
    os.makedirs(GENERATED, exist_ok=True)
    pack_big(files, os.path.join(STAGING, OUT_BIG))
    pack_big(ru_files, os.path.join(STAGING, RU_BIG))
    for name, data in files.items():
        with open(os.path.join(GENERATED, name.split(BS)[-1]), 'wb') as w:
            w.write(data)
    with open(os.path.join(GENERATED, 'Stealth_ru.txt'), 'wb') as w:
        w.write(ru_files[strings_path])
    with open(os.path.join(GENERATED, 'changes.txt'), 'w', encoding='utf-8') as w:
        w.write('\n'.join(log) + '\n')
    print('%d changes (generated\\changes.txt)' % len(log))
    print('layered on PowerCost_mod: %s' % ', '.join(sorted(n.split(BS)[-1] for n in src.layered)))
    print('%s: %d files' % (OUT_BIG, len(files)))


if __name__ == '__main__':
    main()
