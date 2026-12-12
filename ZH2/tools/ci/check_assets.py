"""No EA game data in the repository: ZH 2.0's data is generated from the player's own game files
(ZH2/tools/*_mod/build.py), so archives, models, textures, sounds, videos, maps and game INI/WND files
must not be committed. Files upstream already had are listed in asset_allowlist.txt.

Usage: python -I ZH2/tools/ci/check_assets.py        exit 1 if a tracked file breaks the rule
"""
import os
import re
import subprocess
import sys

ASSET = re.compile(r'\.(big|w3d|bik|map|csf|str|tga|dds|wav|mp3|scb|wnd|ini)$', re.I)
HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    files = subprocess.run(['git', 'ls-files'], capture_output=True, text=True, check=True).stdout.split('\n')
    with open(os.path.join(HERE, 'asset_allowlist.txt'), encoding='utf-8') as f:
        allowed = {l.strip() for l in f if l.strip() and not l.startswith('#')}
    bad = [f for f in files if ASSET.search(f) and f not in allowed]
    for f in bad:
        print('game data file in the repository:', f)
    print('%d file(s) not allowed' % len(bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
