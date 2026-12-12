"""Package every ZH 2.0 data mod into one install: !ZH2.big + !00RussianZH2.big.

Each feature keeps its own folder and build script (ChallengeOps_mod, CampaignHub_mod, ...). This script
runs every feature build in staging mode, then merges the staged archives. Two features shipping the same
file path is an error, so one feature can never silently override another.

Usage:  python -I package.py            builds ZH2\\tools\\ZH2_mod\\staging\\!ZH2.big.staged and !00RussianZH2.big.staged
        python -I package.py --install  also replaces the per-feature archives in the game folder with the two
                                        ZH2 archives (the game must be closed)

The engine loads every .big below the game folder, so staged files must not end in .big.
"""
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
from zh2paths import GAME, TOOLS  # noqa: E402
STAGING = os.path.join(HERE, 'staging')

MAIN_BIG = '!ZH2.big'
RU_BIG = '!00RussianZH2.big'

# feature folder, build arguments, its staged main archive, its staged Russian archive
FEATURES = [
    ('ChallengeOps_mod', ['--stage'], '!ChallengeOps.staged', '!00RussianChallengeOps.staged'),
    ('CampaignHub_mod', [], '!CampaignHub.big.staged', '!00RussianCampaignHub.big.staged'),
    ('PowerCost_mod', [], '!PowerCost.big.staged', '!00RussianPowerCost.big.staged'),
    ('ModsMenu_mod', [], '!ModsMenu.big.staged', '!00RussianModsMenu.big.staged'),
    ('Stealth_mod', [], '!Stealth.big.staged', '!00RussianStealth.big.staged'),
]

# A feature may replace files of an earlier feature when its build starts from that feature's staged copy
# (both changes end up in its file). Stealth_mod edits object INIs that PowerCost_mod also changes.
LAYERS_ON = {'Stealth_mod': {'PowerCost_mod'}}

# per-feature archives replaced by the ZH2 package
OLD_BIGS = ['!ChallengeOps.big', '!00RussianChallengeOps.big', '!CampaignHub.big', '!00RussianCampaignHub.big']


def read_big(path):
    with open(path, 'rb') as f:
        data = f.read()
    assert data[:4] == b'BIGF', path
    n = struct.unpack('>I', data[8:12])[0]
    pos, files = 16, {}
    for _ in range(n):
        off, size = struct.unpack('>II', data[pos:pos + 8])
        end = data.index(b'\0', pos + 8)
        files[data[pos + 8:end].decode('latin1')] = data[off:off + size]
        pos = end + 1
    return files


def pack_big(files, out):
    items = sorted(files.items(), key=lambda kv: kv[0].lower())
    hdrlen = 16 + sum(8 + len(n.encode('latin1')) + 1 for n, _ in items)
    idx, blobs, off = [], [], hdrlen
    for n, d in items:
        idx.append(struct.pack('>II', off, len(d)) + n.encode('latin1') + b'\0')
        blobs.append(d)
        off += len(d)
    body = b''.join(idx) + b''.join(blobs)
    blob = b'BIGF' + struct.pack('<I', hdrlen + sum(map(len, blobs))) + struct.pack('>II', len(items), hdrlen) + body
    tmp = out + '.part'
    with open(tmp, 'wb') as w:
        w.write(blob)
    os.replace(tmp, out)


def merge(target, source, feature, owner):
    for name, data in source.items():
        key = name.lower()
        if key in owner and owner[key] in LAYERS_ON.get(feature, ()):
            for old in [n for n in target if n.lower() == key]:
                del target[old]
            owner[key] = '%s (on %s)' % (feature, owner[key])
            target[name] = data
            continue
        if key in owner:
            raise SystemExit('ERROR: %s is shipped by both %s and %s' % (name, owner[key], feature))
        owner[key] = feature
        target[name] = data


def main():
    install = '--install' in sys.argv
    os.makedirs(STAGING, exist_ok=True)
    main_files, ru_files, main_owner, ru_owner = {}, {}, {}, {}
    for folder, args, main_staged, ru_staged in FEATURES:
        path = os.path.join(TOOLS, folder)
        print('== building', folder)
        subprocess.run([sys.executable, '-I', 'build.py'] + args, cwd=path, check=True)
        merge(main_files, read_big(os.path.join(path, 'staging', main_staged)), folder, main_owner)
        merge(ru_files, read_big(os.path.join(path, 'staging', ru_staged)), folder, ru_owner)

    # engine strings (engine_strings.py)
    sys.path.insert(0, HERE)
    import engine_strings
    eng_main, eng_ru = engine_strings.files()
    merge(main_files, eng_main, 'ZH2_mod (engine strings)', main_owner)
    merge(ru_files, eng_ru, 'ZH2_mod (engine strings)', ru_owner)

    out_main = os.path.join(STAGING, MAIN_BIG + '.staged')
    out_ru = os.path.join(STAGING, RU_BIG + '.staged')
    pack_big(main_files, out_main)
    pack_big(ru_files, out_ru)
    print('\n%s: %d files, %d bytes' % (MAIN_BIG, len(main_files), os.path.getsize(out_main)))
    for name in sorted(main_files, key=str.lower):
        print('   %-55s %s' % (name, main_owner[name.lower()]))
    print('%s: %d files, %d bytes' % (RU_BIG, len(ru_files), os.path.getsize(out_ru)))
    for name in sorted(ru_files, key=str.lower):
        print('   %-55s %s' % (name, ru_owner[name.lower()]))

    if install:
        for old in OLD_BIGS:
            p = os.path.join(GAME, old)
            if os.path.exists(p):
                os.remove(p)
                print('removed', old)
        shutil.copy2(out_main, os.path.join(GAME, MAIN_BIG))
        shutil.copy2(out_ru, os.path.join(GAME, RU_BIG))
        print('installed', MAIN_BIG, RU_BIG)


if __name__ == '__main__':
    main()
