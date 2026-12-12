"""Where things are, for the ZH 2.0 tools (data builds, packaging, test runners, map tools).

GAME      the Zero Hour install the tools read retail data from and install into
GENERALS  the Generals (vanilla) install, or None (the campaign hub and the map tools read it)
TOOLS     this folder (ZH2/tools in the repository)
REPO      the repository root

GAME and GENERALS come from the environment variables ZH2_GAME and ZH2_GENERALS when set; otherwise
they are looked up in the Steam libraries (Steam's libraryfolders.vdf).
"""

import os
import re

TOOLS = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(TOOLS))


def _steam_libraries():
    roots = []
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r'Software\Valve\Steam') as k:
            roots.append(winreg.QueryValueEx(k, 'SteamPath')[0])
    except OSError:
        pass
    libs = []
    for root in roots:
        libs.append(root)
        vdf = os.path.join(root, 'steamapps', 'libraryfolders.vdf')
        if os.path.isfile(vdf):
            with open(vdf, encoding='utf-8', errors='replace') as f:
                libs += [p.replace('\\\\', '\\') for p in re.findall(r'"path"\s+"([^"]+)"', f.read())]
    return libs


def _find(env, folder, required):
    path = os.environ.get(env)
    if path:
        return os.path.abspath(path)
    for lib in _steam_libraries():
        p = os.path.join(lib, 'steamapps', 'common', folder)
        if os.path.isdir(p):
            return os.path.normpath(p)
    if required:
        raise SystemExit('%s not found: set %s to its folder' % (folder, env))
    return None


GAME = _find('ZH2_GAME', 'Command & Conquer Generals - Zero Hour', True)
GENERALS = _find('ZH2_GENERALS', 'Command and Conquer Generals', False)
