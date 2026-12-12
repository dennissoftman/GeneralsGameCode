"""Campaign hub data mod (needs the campaign-hub engine build).

Builds
  !CampaignHub.big          hub screen (WND), the original Generals campaigns as GEN_USA / GEN_CHINA / GEN_GLA,
                            the Generals mission dialog and movie definitions ZH lacks, English hub strings
  !00RussianCampaignHub.big Russian hub strings (same path, sorts first, so it wins)

Usage
  python -I build.py            build into .\\staging (default, touches nothing in the game folder)
  python -I build.py --install  also copy both .big files into the game folder
"""
import os
import re
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
from zh2paths import GAME, TOOLS  # noqa: E402  (the Zero Hour install; ZH2/tools)
STAGING = os.path.join(HERE, 'staging')
GENERATED = os.path.join(HERE, 'generated')
OUT_BIG = '!CampaignHub.big'
RU_BIG = '!00RussianCampaignHub.big'
BS = chr(92)
CRLF = '\r\n'


def p(*parts):
    return BS.join(parts)


# --------------------------------------------------------------------------------------
# Generals install (ZH reads its .big files too, see BIGFileSystem::init)
# --------------------------------------------------------------------------------------
def generals_install():
    try:
        import winreg
        for root in (winreg.HKEY_CURRENT_USER, winreg.HKEY_LOCAL_MACHINE):
            for view in (0, winreg.KEY_WOW64_32KEY):
                try:
                    k = winreg.OpenKey(root, r'SOFTWARE\Electronic Arts\EA Games\Generals', 0, winreg.KEY_READ | view)
                    v, _ = winreg.QueryValueEx(k, 'InstallPath')
                    if v and os.path.isdir(v):
                        return v
                except OSError:
                    pass
    except ImportError:
        pass
    alt = os.path.join(GAME, 'ZH_Generals')
    return alt if os.path.isdir(alt) else None


# --------------------------------------------------------------------------------------
# BIG files
# --------------------------------------------------------------------------------------
def big_index(path):
    with open(path, 'rb') as f:
        hdr = f.read(16)
        if hdr[:4] not in (b'BIGF', b'BIG4'):
            return []
        n = struct.unpack('>I', hdr[8:12])[0]
        out = []
        for _ in range(n):
            off, size = struct.unpack('>II', f.read(8))
            name = b''
            while (c := f.read(1)) != b'\0':
                name += c
            out.append((name.decode('latin1'), off, size))
    return out


def list_bigs(root, skip=()):
    rel = []
    for dp, _dn, fn in os.walk(root):
        for f in fn:
            if f.lower().endswith('.big') and f.lower() not in skip:
                r = os.path.relpath(os.path.join(dp, f), root)
                if r.lower().endswith(p('data', 'ini', 'inizh.big')):
                    continue
                rel.append(r)
    return [os.path.join(root, r) for r in sorted(rel, key=lambda s: s.encode('latin1'))]


class ArchiveView:
    """Files as the ZH exe sees them: game folder bigs (recursive, strcmp order), then the Generals install."""

    def __init__(self, bigs):
        self.files = {}
        for b in bigs:
            for n, o, s in big_index(b):
                k = n.lower().replace('/', BS)
                if k not in self.files:
                    self.files[k] = (b, o, s, n)

    def read(self, name):
        b, o, s, _n = self.files[name.lower().replace('/', BS)]
        with open(b, 'rb') as f:
            f.seek(o)
            return f.read(s)

    def has(self, name):
        return name.lower().replace('/', BS) in self.files

    def names(self, prefix, ext=''):
        pre = prefix.lower()
        return sorted(v[3] for k, v in self.files.items() if k.startswith(pre) and k.endswith(ext.lower()))


def pack_big(files, out):
    files = sorted(files.items(), key=lambda kv: kv[0].lower())
    hdrlen = 16 + sum(8 + len(n.encode('latin1')) + 1 for n, _ in files)
    idx, data, off = b'', b'', hdrlen
    for n, d in files:
        idx += struct.pack('>II', off, len(d)) + n.encode('latin1') + b'\0'
        data += d
        off += len(d)
    blob = b'BIGF' + struct.pack('<I', hdrlen + len(data)) + struct.pack('>II', len(files), hdrlen) + idx + data
    tmp = out + '.part'
    with open(tmp, 'wb') as w:
        w.write(blob)
    os.replace(tmp, out)


# --------------------------------------------------------------------------------------
# CSF (only read, for mission titles)
# --------------------------------------------------------------------------------------
def csf_labels(data):
    labels = {}
    if data[:4] != b' FSC':
        return labels
    n = struct.unpack_from('<I', data, 8)[0]
    q = 24
    for _ in range(n):
        cnt, ln = struct.unpack_from('<II', data, q + 4)
        q += 12
        lab = data[q:q + ln].decode('latin1')
        q += ln
        txt = ''
        for _ in range(cnt):
            tag = data[q:q + 4]
            sl = struct.unpack_from('<I', data, q + 4)[0]
            q += 8
            txt = bytes(~b & 0xff for b in data[q:q + sl * 2]).decode('utf-16le', 'replace')
            q += sl * 2
            if tag == b'WRTS':
                el = struct.unpack_from('<I', data, q)[0]
                q += 4 + el
        labels[lab.lower()] = txt
    return labels


# --------------------------------------------------------------------------------------
# INI blocks
# --------------------------------------------------------------------------------------
def ini_text(data):
    return data.decode('latin1').replace('\r\n', '\n')


def blocks(text, keyword):
    """name -> full block text for top level 'keyword NAME ... End' blocks."""
    out = {}
    lines = text.split('\n')
    i = 0
    rx = re.compile(r'^\s*%s\s+(\S+)' % keyword, re.I)
    while i < len(lines):
        m = rx.match(lines[i].split(';')[0])
        if m:
            j = i + 1
            while j < len(lines) and not re.match(r'^\s*end\s*(;.*)?$', lines[j], re.I):
                j += 1
            out[m.group(1).lower()] = (m.group(1), '\n'.join(lines[i:j + 1]))
            i = j + 1
        else:
            i += 1
    return out


def defined_names(view, keywords):
    names = set()
    rx = re.compile(r'^\s*(%s)\s+([^\s;]+)' % '|'.join(keywords), re.I | re.M)
    for n in view.names(p('data', 'ini') + BS, '.ini'):
        for m in rx.finditer(ini_text(view.read(n))):
            names.add(m.group(2).lower())
    return names


# --------------------------------------------------------------------------------------
# Generals campaigns -> GEN_USA / GEN_CHINA / GEN_GLA
# --------------------------------------------------------------------------------------
GEN_CAMPAIGNS = {'usa': 'GEN_USA', 'china': 'GEN_CHINA', 'gla': 'GEN_GLA'}


def build_generals_campaigns(gen_campaign_ini):
    text = ini_text(gen_campaign_ini)
    out = ['; Campaign hub: the original Generals campaigns, played on the Zero Hour engine.',
           '; Generated by ZH2\\tools\\CampaignHub_mod\\build.py from the Generals Campaign.ini (names prefixed GEN_).', '']
    camps = blocks_campaigns(text)
    for key, new in GEN_CAMPAIGNS.items():
        body = camps[key]
        body = re.sub(r'^(\s*)Campaign\s+\S+', r'\1Campaign ' + new, body, count=1, flags=re.M)
        out += [body.rstrip(), '']
    return CRLF.join(out).replace('\n', CRLF).replace('\r\r', '\r') + CRLF


def blocks_campaigns(text):
    """Campaign blocks contain nested 'Mission ... END' blocks; the campaign ends at the END that follows them."""
    out = {}
    lines = text.split('\n')
    i = 0
    while i < len(lines):
        m = re.match(r'^\s*Campaign\s+(\S+)', lines[i].split(';')[0], re.I)
        if not m:
            i += 1
            continue
        depth = 1
        j = i + 1
        while j < len(lines) and depth:
            code = lines[j].split(';')[0].strip()
            if re.match(r'^Mission\s+\S+', code, re.I):
                depth += 1
            elif re.match(r'^end$', code, re.I):
                depth -= 1
            j += 1
        out[m.group(1).lower()] = '\n'.join(lines[i:j])
        i = j
    return out


def build_missing_blocks(gen_text, keyword, have, header):
    gb = blocks(gen_text, keyword)
    missing = [gb[k][1] for k in sorted(gb) if k not in have]
    body = [header, ''] + [b.strip() + '\n' for b in missing]
    return CRLF.join(body).replace('\n', CRLF).replace('\r\r', '\r'), len(missing)


# --------------------------------------------------------------------------------------
# Strings (UTF-8, read by the engine from Data\<language>\Strings\*.txt)
# --------------------------------------------------------------------------------------
STRINGS = {
    'HUB:Title': 'CAMPAIGNS',
    'HUB:GroupGenerals': 'GENERALS - ORIGINAL CAMPAIGNS',
    'HUB:GroupZH': 'ZERO HOUR',
    'HUB:Difficulty': 'Difficulty:',
    'HUB:Speed': 'Game speed:',
    'HUB:MenuButton': 'CAMPAIGNS',
    'HUB:MenuButtonTip': 'Every campaign mission: Generals and Zero Hour, on any difficulty',
    'HUB:Locked': 'Locked: beat the previous mission first',
    'HUB:NotBeaten': 'Not beaten yet',
    'HUB:BriefingLocked': 'Classified.\nComplete the previous mission\nto receive the briefing.',
    'HUB:BestResult': 'Beaten on: %s',
    'HUB:BestTime': 'Best time on %s: %s',
    'HUB:TimeFirst': 'Mission time: %s',
    'HUB:TimeRecord': 'New record: %s (previous best %s)',
    'HUB:TimeNoRecord': 'Mission time: %s (record %s)',
    'HUB:Progress': 'Beaten: %d of %d    On Hard: %d of %d',
    'HUB:MissionN': 'Mission %d',
    'HUB:Hint': 'Double-click a mission to start it. Beaten missions can be replayed on any difficulty.',
}
STRINGS_RU = {
    'HUB:Title': 'КАМПАНИИ',
    'HUB:GroupGenerals': 'GENERALS - ОРИГИНАЛЬНЫЕ КАМПАНИИ',
    'HUB:GroupZH': 'ZERO HOUR',
    'HUB:Difficulty': 'Сложность:',
    'HUB:Speed': 'Скорость игры:',
    'HUB:MenuButton': 'КАМПАНИИ',
    'HUB:MenuButtonTip': 'Все задания кампаний Generals и Zero Hour на любой сложности',
    'HUB:Locked': 'Закрыто: сначала пройдите предыдущее задание',
    'HUB:NotBeaten': 'Ещё не пройдено',
    'HUB:BriefingLocked': 'Сведения засекречены.\nПройдите предыдущее задание,\nчтобы получить сводку.',
    'HUB:BestResult': 'Пройдено на уровне: %s',
    'HUB:BestTime': 'Лучшее время (%s): %s',
    'HUB:TimeFirst': 'Время миссии: %s',
    'HUB:TimeRecord': 'Новый рекорд: %s (прежний %s)',
    'HUB:TimeNoRecord': 'Время миссии: %s (рекорд %s)',
    'HUB:Progress': 'Пройдено: %d из %d    На высшей сложности: %d из %d',
    'HUB:MissionN': 'Задание %d',
    'HUB:Hint': 'Двойной щелчок - начать задание. Пройденные задания можно переиграть на любой сложности.',
}

# Zero Hour missions have no title label in Campaign.ini; these game strings hold "Location   'Name'".
# (?) = picked from the map scripts' neighbours, verify in game.
ZH_TITLE_LABELS = {
    ('usa', 'mission01'): 'map:md_usa01title',
    ('usa', 'mission02'): 'map:usax02missionstart',
    ('usa', 'mission03'): 'map:usa03xopenalt',
    ('usa', 'mission04'): 'map:md-usa04_locale',
    ('usa', 'mission05'): 'map:md_usa06open',
    ('gla', 'mission01'): 'map:intro_title',            # (?) 'The Exodus'; MAP:Intro_Title2 is 'The Great Escape'
    ('gla', 'mission02'): 'mdgla02:title',
    ('gla', 'mission03'): 'mdgla03:title-01',
    ('gla', 'mission04'): 'map:md_gla04title',
    ('gla', 'mission05'): 'md_gla05-militarybriefing:string_30',
    ('china', 'mission01'): 'map:chi01xopen',
    ('china', 'mission02'): 'map:chi02xopen',
    ('china', 'mission03'): 'map:md_chi03-title-01',
    ('china', 'mission04'): 'map:md_chi04open',
    ('china', 'mission05'): 'map:md-chi05_locale',
}


# Zero Hour missions have no objective lines in Campaign.ini. Their briefings in the hub use the maps' own
# objective strings, in the format of the Generals missions: "Summary:" then "- objective" lines.
# A (en, ru) tuple is a line written for the hub where the map has no fitting string.
ZH_BRIEF_LABELS = {
    ('usa', 'mission01'): ['map:md_usa01objective1a', 'map:md_usa01objective2', 'map:md_usa01objective3a'],
    ('usa', 'mission02'): ['map:usax02objectives1', 'map:usax02objectives3'],
    ('usa', 'mission03'): ['map:usa03xobjective02', 'map:usa03xobjective03'],
    ('usa', 'mission04'): ['map:md-usa04_objective01', 'map:md-usa04_objective02_reminder'],
    ('usa', 'mission05'): ['map:md-usa06objective01', 'map:md-usa06objective15'],
    ('gla', 'mission01'): ['map:intro_mo_1', 'map:intro_mo_2'],
    ('gla', 'mission02'): ['mdgla02:obj1', 'mdgla02:obj2'],
    ('gla', 'mission03'): ['mdgla03:infomissionobjective01', 'mdgla03:info-missionobjective-02',
                           'mdgla03:info-missionobjective-03'],
    ('gla', 'mission04'): ['map:md_gla04objective1', 'map:md_gla04objective4', 'map:md_gla04objective2',
                           'map:md_gla04objective5', 'map:md_gla04objective6', 'map:md_gla04objective7'],
    ('gla', 'mission05'): ['md_gla05-militarybriefing:string_2', 'md_gla05-militarybriefing:string_28'],
    ('china', 'mission01'): ['map:chi01xobjective01'],
    ('china', 'mission02'): ['map:chi02xobjective01', 'map:chi02xobjective02'],
    ('china', 'mission03'): ['map:md_chi03-info-missionobjective-01',
                             ('Then destroy the GLA base on the north side of the river',
                              'Затем уничтожьте базу МАО на северном берегу реки')],
    ('china', 'mission04'): ['map:md_chi04missionstate0',
                             ('Do not let the GLA escape to the North', 'Не дайте силам МАО уйти на север')],
    ('china', 'mission05'): [('Destroy the GLA base and the captured USA base',
                              'Уничтожьте базу МАО и захваченную ею базу США'),
                             'map:md-chi05_hint01'],
}


def objective_line(text):
    """'MISSION OBJECTIVE #1:\\nDestroy the GLA base' -> '- Destroy the GLA base.'"""
    lines = [l.strip() for l in text.replace('\r', '').split('\n') if l.strip()]
    if len(lines) > 1 and lines[0].endswith(':'):
        lines = lines[1:]                          # drop the "MISSION OBJECTIVE:" / "INCOMING TRANSMISSION:" header
    body = ''
    for l in lines:
        if body:
            # a line break between sentences: "...rescue the POWs / Col. Burton must survive"
            if body[-1] not in '.!?,:;' and l[:1].isupper():
                body += '.'
            body += ' '
        body += l
    body = re.sub(r'\s+', ' ', body).strip()
    if body and body[-1] not in '.!?':
        body += '.'
    return '- ' + body


def brief_strings(csf, ru):
    out = {}
    header = csf.get('gui:objectives:', 'Summary:')
    for (camp, mission), items in ZH_BRIEF_LABELS.items():
        lines = [header]
        for item in items:
            if isinstance(item, tuple):
                lines.append(objective_line(item[1] if ru else item[0]))
            else:
                txt = csf.get(item)
                if not txt:
                    raise SystemExit('missing briefing string %s' % item)
                lines.append(objective_line(txt))
        out['HUB:%s_%s_Brief' % (camp, mission)] = '\n'.join(lines)
    return out


def split_title(text):
    """'Location   Operation «Name»' -> (name, location)."""
    parts = [s.strip() for s in re.split(r'\s{3,}', text.strip()) if s.strip()]
    if len(parts) >= 2:
        name = parts[-1].strip("'")
        return name, ', '.join(parts[:-1])
    return text.strip().strip("'"), ''


def mission_strings(csf):
    out = {}
    for (camp, mission), label in ZH_TITLE_LABELS.items():
        txt = csf.get(label)
        if not txt:
            continue
        name, loc = split_title(txt)
        out['HUB:%s_%s' % (camp, mission)] = name
        if loc:
            out['HUB:%s_%s_Desc' % (camp, mission)] = loc
    return out


def strings_file(d):
    lines = ['; Campaign hub strings (UTF-8). LABEL = text, \\n is a line break.']
    lines += ['%s = %s' % (k, v.replace('\n', '\\n')) for k, v in d.items()]
    return (CRLF.join(lines) + CRLF).encode('utf-8')


# --------------------------------------------------------------------------------------
# WND (built from blocks of the shipped Zero Hour screens)
# --------------------------------------------------------------------------------------
def wnd_blocks(wnd):
    """NAME -> WINDOW..END block (leaf windows only) of a .wnd file."""
    out = {}
    lines = wnd.replace('\r\n', '\n').split('\n')
    for i, line in enumerate(lines):
        if line.strip() != 'WINDOW':
            continue
        indent = line[:len(line) - len(line.lstrip())]
        j = i + 1
        while j < len(lines) and lines[j] != indent + 'END':
            j += 1
        body = lines[i + 1:j]
        if any(l == indent + '  CHILD' for l in body):
            continue
        text = '\n'.join(body)
        nm = re.search(r'NAME = "([^"]*)";', text)
        ty = re.search(r'WINDOWTYPE = (\w+);', text)
        if nm and ty:
            key = (ty.group(1), nm.group(1))
            while key in out:
                key = (key[0], key[1] + '+')
            out[key] = indent + 'WINDOW\n' + text + '\n' + indent + 'END'
    return out


def reindent(block, indent):
    lines = block.split('\n')
    cur = len(lines[0]) - len(lines[0].lstrip())
    return '\n'.join(' ' * indent + l[cur:] if l.strip() else l for l in lines)


def configure(block, name, rect, text=None, header=None, font=None, color=None):
    b = block
    b = re.sub(r'NAME = "[^"]*";', 'NAME = "CampaignHub.wnd:%s";' % name, b, count=1)
    b = re.sub(r'UPPERLEFT: \d+ \d+,(\s*)BOTTOMRIGHT: \d+ \d+',
               lambda m: 'UPPERLEFT: %d %d,%sBOTTOMRIGHT: %d %d' % (rect[0], rect[1], m.group(1), rect[2], rect[3]), b, count=1)
    if text == '':
        # the engine's WND parser crashes on TEXT = ""; (strtok returns null), so drop the line instead
        b = re.sub(r'\n[ \t]*TEXT = "[^"]*";', '', b, count=1)
    elif text is not None:
        if 'TEXT = "' in b:
            b = re.sub(r'TEXT = "[^"]*";', 'TEXT = "%s";' % text, b, count=1)
        else:
            b = b.replace('    TOOLTIPDELAY', '    TEXT = "%s";\n    TOOLTIPDELAY' % text, 1)
    if header is not None:
        b = re.sub(r'HEADERTEMPLATE = "[^"]*";', 'HEADERTEMPLATE = "%s";' % header, b, count=1)
    if font is not None:
        b = re.sub(r'FONT = NAME: "[^"]*", SIZE: \d+, BOLD: \d;', 'FONT = NAME: "%s", SIZE: %d, BOLD: %d;' % font, b, count=1)
    if color is not None:
        b = re.sub(r'TEXTCOLOR = ENABLED:  \d+ \d+ \d+ \d+', 'TEXTCOLOR = ENABLED:  %d %d %d %d' % color, b, count=1)
    return b


def panel(name, rect, fill, border, image='NoImage'):
    return CRLF.join([
        '    WINDOW',
        '      WINDOWTYPE = USER;',
        '      SCREENRECT = UPPERLEFT: %d %d,' % rect[:2],
        '                   BOTTOMRIGHT: %d %d,' % rect[2:],
        '                   CREATIONRESOLUTION: 800 600;',
        '      NAME = "CampaignHub.wnd:%s";' % name,
        '      STATUS = ENABLED+NOFOCUS;',
        '      STYLE = USER;',
        '      SYSTEMCALLBACK = "[None]";',
        '      INPUTCALLBACK = "[None]";',
        '      TOOLTIPCALLBACK = "[None]";',
        '      DRAWCALLBACK = "[None]";',
        '      FONT = NAME: "Times New Roman", SIZE: 14, BOLD: 0;',
        '      HEADERTEMPLATE = "[NONE]";',
        '      TOOLTIPDELAY = -1;',
        '      TEXTCOLOR = ENABLED:  255 255 255 0, ENABLEDBORDER:  255 255 255 0,',
        '                  DISABLED: 255 255 255 0, DISABLEDBORDER: 255 255 255 0,',
        '                  HILITE:   255 255 255 0, HILITEBORDER:   255 255 255 0;',
        draw_data('ENABLEDDRAWDATA', fill, border, image),
        draw_data('DISABLEDDRAWDATA', fill, border, image),
        draw_data('HILITEDRAWDATA', fill, border, image),
        '    END'])


def draw_data(key, fill, border, image='NoImage'):
    first = '      %s = IMAGE: %s, COLOR: %d %d %d %d, BORDERCOLOR: %d %d %d %d,' % ((key, image) + fill + border)
    pad = ' ' * (len('      %s = ' % key))
    rest = [pad + 'IMAGE: NoImage, COLOR: 255 255 255 0, BORDERCOLOR: 255 255 255 0,' for _ in range(8)]
    rest[-1] = rest[-1][:-1] + ';'
    return CRLF.join([first] + rest)


# Layout in 800x600 units (the game scales it to the screen).
TAB_RECTS = [(50, 101, 164, 127), (167, 101, 281, 127), (284, 101, 398, 127),
             (405, 101, 519, 127), (522, 101, 636, 127), (639, 101, 753, 127)]
# story order of each game: Generals China -> GLA -> USA, Zero Hour USA -> GLA -> China (CampaignHubMenu.cpp matches)
TAB_TEXT = ['CAMPAIGN:China', 'CAMPAIGN:GLA', 'CAMPAIGN:USA', 'CAMPAIGN:USA', 'CAMPAIGN:GLA', 'CAMPAIGN:China']
LAYOUT = {
    'frame': (40, 40, 760, 560),
    'title': (50, 46, 500, 76),
    'line': (42, 78, 758, 79),
    'groupGenerals': (50, 83, 398, 100),
    'groupZH': (405, 83, 753, 100),
    'list': (50, 136, 410, 470),
    'detail': (418, 136, 752, 470),
    'missionTitle': (426, 142, 746, 164),
    'briefing': (426, 168, 746, 322),
    'best': (426, 326, 746, 344),
    'diffLabel': (426, 350, 746, 366),
    'difficulty': [(426, 368, 528, 392), (535, 368, 637, 392), (644, 368, 746, 392)],
    'speedLabel': (426, 402, 746, 418),
    'speed': [(426, 420, 500, 444), (506, 420, 580, 444), (586, 420, 660, 444), (666, 420, 746, 444)],
    'progress': (50, 476, 410, 494),
    'play': (382, 505, 554, 541),
    'back': (576, 505, 748, 541),
    'hint': (46, 545, 748, 561),
}


def build_wnd(view):
    view = ArchiveView([os.path.join(GAME, 'WindowZH.big')])   # vanilla screens as templates
    ch = wnd_blocks(view.read(p('Window', 'Menus', 'ChallengeMenu.wnd')).decode('latin1'))
    sk = wnd_blocks(view.read(p('Window', 'Menus', 'SkirmishMapSelectMenu.wnd')).decode('latin1'))
    di = wnd_blocks(view.read(p('Window', 'Menus', 'DifficultySelect.wnd')).decode('latin1'))

    button = reindent(ch[('PUSHBUTTON', 'ChallengeMenu.wnd:ButtonPlay')], 4)
    title = reindent(next(v for (t, n), v in ch.items() if t == 'STATICTEXT' and 'GUI:GeneralsChallenge' in v), 4)
    label = reindent(next(v for (t, n), v in ch.items() if t == 'STATICTEXT' and 'GUI:BioName"' in v), 4)
    listbox = reindent(sk[('SCROLLLISTBOX', 'SkirmishMapSelectMenu.wnd:ListboxMap')], 4)
    radio = reindent(di[('RADIOBUTTON', 'DifficultySelect.wnd:RadioButtonEasy')], 4)
    L = LAYOUT
    kids = [
        # no full-screen background: the shellmap stays visible behind the hub, as on the challenge screen
        panel('Frame', L['frame'], (0, 0, 16, 150), (47, 55, 168, 255)),
        configure(title, 'TextTitle', L['title'], 'HUB:Title'),
        panel('Line', L['line'], (0, 0, 0, 0), (255, 255, 255, 255)),
        configure(label, 'TextGroupGenerals', L['groupGenerals'], 'HUB:GroupGenerals', color=(255, 200, 64, 255)),
        configure(label, 'TextGroupZH', L['groupZH'], 'HUB:GroupZH', color=(255, 200, 64, 255)),
    ]
    for i, r in enumerate(TAB_RECTS):
        kids.append(configure(button, 'ButtonTab%d' % i, r, TAB_TEXT[i]))
    lb = configure(listbox, 'ListMissions', L['list'])
    lb = re.sub(r'COLUMNS: \d+,\s*COLUMNSWIDTH: \d+,\s*COLUMNSWIDTH: \d+,',
                'COLUMNS: 2,\n                    COLUMNSWIDTH: 9,\n                    COLUMNSWIDTH: 91,', lb, count=1)
    kids.append(lb)
    kids.append(panel('DetailPanel', L['detail'], (0, 0, 50, 173), (47, 55, 168, 255)))
    kids.append(configure(label, 'TextMissionTitle', L['missionTitle'], '', header='Arial14Template',
                          color=(255, 255, 255, 255)))
    br = configure(listbox, 'ListBriefing', L['briefing'])
    br = re.sub(r'COLUMNS: \d+,\s*COLUMNSWIDTH: \d+,\s*COLUMNSWIDTH: \d+,',
                'COLUMNS: 1,\n                    COLUMNSWIDTH: 100,', br, count=1)
    br = br.replace('FORCESELECT: 1;', 'FORCESELECT: 0;')
    br = re.sub(r'ENABLEDDRAWDATA = IMAGE: BlackSquare, COLOR: 0 0 0 126', 'ENABLEDDRAWDATA = IMAGE: NoImage, COLOR: 0 0 0 0', br, count=1)
    br = re.sub(r'HILITEDRAWDATA = IMAGE: BlackSquare, COLOR: 0 0 0 126', 'HILITEDRAWDATA = IMAGE: NoImage, COLOR: 0 0 0 0', br, count=1)
    kids.append(br)
    kids.append(configure(label, 'TextBest', L['best'], '', color=(96, 255, 96, 255)))
    # difficulty and speed: push buttons that stay lit while chosen (the engine makes them check-like)
    # a header template scales with the screen resolution (a plain FONT size does not)
    small = re.sub(r'HEADERTEMPLATE = "[^"]*";', 'HEADERTEMPLATE = "Arial14Template";', button, count=1)
    small = re.sub(r'FONT = NAME: "[^"]*", SIZE: \d+, BOLD: \d;', 'FONT = NAME: "Arial", SIZE: 14, BOLD: 0;', small, count=1)
    kids.append(configure(label, 'TextDifficulty', L['diffLabel'], 'HUB:Difficulty'))
    for name, r, txt in zip(('ButtonEasy', 'ButtonNormal', 'ButtonHard'), L['difficulty'], ('GUI:Easy', 'GUI:Medium', 'GUI:Hard')):
        kids.append(configure(small, name, r, txt))
    kids.append(configure(label, 'TextSpeed', L['speedLabel'], 'HUB:Speed'))
    for i, r in enumerate(L['speed']):
        kids.append(configure(small, 'ButtonSpeed%d' % i, r, ''))   # the engine writes 1.0x .. 2.0x
    kids.append(configure(label, 'TextProgress', L['progress'], '', color=(255, 200, 64, 255)))
    kids.append(configure(button, 'ButtonPlay', L['play'], 'GUI:Start'))
    kids.append(configure(button, 'ButtonBack', L['back'], 'GUI:Back'))
    kids.append(configure(label, 'TextHint', L['hint'], 'HUB:Hint', color=(200, 220, 255, 255)))

    head = CRLF.join([
        'FILE_VERSION = 2;',
        'STARTLAYOUTBLOCK',
        '  LAYOUTINIT = CampaignHubMenuInit;',
        '  LAYOUTUPDATE = CampaignHubMenuUpdate;',
        '  LAYOUTSHUTDOWN = CampaignHubMenuShutdown;',
        'ENDLAYOUTBLOCK',
        'WINDOW',
        '  WINDOWTYPE = USER;',
        '  SCREENRECT = UPPERLEFT: 0 0,',
        '               BOTTOMRIGHT: 800 600,',
        '               CREATIONRESOLUTION: 800 600;',
        '  NAME = "CampaignHub.wnd:ParentCampaignHub";',
        '  STATUS = ENABLED;',
        '  STYLE = USER;',
        '  SYSTEMCALLBACK = "CampaignHubMenuSystem";',
        '  INPUTCALLBACK = "CampaignHubMenuInput";',
        '  TOOLTIPCALLBACK = "[None]";',
        '  DRAWCALLBACK = "[None]";',
        '  FONT = NAME: "Times New Roman", SIZE: 14, BOLD: 0;',
        '  HEADERTEMPLATE = "[NONE]";',
        '  TOOLTIPDELAY = -1;',
        '  TEXTCOLOR = ENABLED:  255 255 255 0, ENABLEDBORDER:  255 255 255 0,',
        '              DISABLED: 255 255 255 0, DISABLEDBORDER: 255 255 255 0,',
        '              HILITE:   255 255 255 0, HILITEBORDER:   255 255 255 0;',
        draw_data('ENABLEDDRAWDATA', (0, 0, 1, 90), (0, 0, 0, 0)).replace('      ', '  ', 1),
        draw_data('DISABLEDDRAWDATA', (0, 0, 1, 90), (0, 0, 0, 0)).replace('      ', '  ', 1),
        draw_data('HILITEDRAWDATA', (0, 0, 1, 90), (0, 0, 0, 0)).replace('      ', '  ', 1),
    ])
    # every control sits in GadgetParent: the engine hides it and fades it in/out (CampaignHubFade),
    # like the challenge menu does with its own GadgetParent
    gadget = panel('GadgetParent', (0, 0, 799, 599), (0, 0, 0, 0), (0, 0, 0, 0))
    gadget = gadget.replace('STATUS = ENABLED+NOFOCUS;', 'STATUS = ENABLED;')
    gadget = gadget.replace('SYSTEMCALLBACK = "[None]";', 'SYSTEMCALLBACK = "PassMessagesToParentSystem";')
    assert gadget.endswith('    END')
    gadget = gadget[:-len('    END')].rstrip()
    inner = ''.join(CRLF + '    CHILD' + CRLF + k.replace('\n', CRLF).replace('\r\r', '\r') for k in kids)
    # ENDALLCHILDREN closes each child list; without it the parser eats the parent's END and loops forever at EOF
    gadget = gadget + inner + CRLF + '    ENDALLCHILDREN' + CRLF + '    END'
    body = CRLF + '  CHILD' + CRLF + gadget
    return head + body + CRLF + '  ENDALLCHILDREN' + CRLF + 'END' + CRLF


# --------------------------------------------------------------------------------------
def patch_faction_transition(text):
    nl = '\r\n' if '\r\n' in text else '\n'
    # the group's closing END is the first unindented END line after its header
    m = re.search(r'WindowTransition MainMenuFactionUS\s*\n.*?^END[ \t]*\r?$', text, re.S | re.M)
    end = text.rfind('\n', 0, m.end()) + 1   # start of that END line
    extra = ''.join(nl.join(['  Window', '    WinName = MainMenu.wnd:WinFaction%s' % f,
                              '    Style   = MAINMENUMEDIUMSCALEUP', '    FrameDelay = 0', '  END']) + nl
                    for f in ('GLA', 'China'))
    out = text[:end] + extra + text[end:]
    assert out.count('WinFactionGLA') == text.count('WinFactionGLA') + 1
    # the hub fades in and out like the challenge menu (ChallengeMenuFade)
    out = out.rstrip() + nl + nl + nl.join([
        ';;---------------------------------------------------------------------------------------------',
        'WindowTransition CampaignHubFade',
        '  Window',
        '    WinName = CampaignHub.wnd:GadgetParent',
        '    Style   = FULLFADE',
        '    FrameDelay = 0',
        '  END',
        '  FireOnce = Yes',
        'END']) + nl
    return out


def patch_score_screen(text):
    # a wide label for the mission time / new record line, on the row of the (single-player hidden) chat entry,
    # left of "Game saved"; cloned from that label so it keeps its colour and header template
    name = text.find('StaticTextGameSaveComplete')
    start = [m.start() for m in re.finditer(r'^  WINDOW[ \t]*\r?$', text[:name], re.M)][-1]
    end_m = re.compile(r'^  END[ \t]*\r?\n', re.M).search(text, name)
    block = text[start:end_m.end()]
    nl = '\r\n' if '\r\n' in block else '\n'
    new = block.replace('StaticTextGameSaveComplete', 'ZH2RecordText')
    new = re.sub(r'UPPERLEFT: \d+ \d+,', 'UPPERLEFT: 68 516,', new, count=1)
    new = re.sub(r'BOTTOMRIGHT: \d+ \d+,', 'BOTTOMRIGHT: 650 541,', new, count=1)
    new = re.sub(r'[ \t]*TEXT = "[^"]*";\r?\n', '', new, count=1)   # an empty TEXT crashes the parser
    out = text[:end_m.end()] + '  CHILD' + nl + new + text[end_m.end():]
    assert out.count('ZH2RecordText') == 1
    return out


def main():
    install = '--install' in sys.argv
    gen = generals_install()
    if not gen:
        sys.exit('Generals install not found (registry InstallPath or ZH_Generals folder)')
    # our own output and every other ZH2 mod archive: read vanilla sources only
    skip = {OUT_BIG.lower(), RU_BIG.lower()} | {'!zh2.big', '!00russianzh2.big', '!challengeops.big', '!00russianchallengeops.big', '!campaignhub.big', '!00russiancampaignhub.big'}
    view = ArchiveView(list_bigs(GAME, skip) + list_bigs(gen))
    gen_ini = ArchiveView([os.path.join(gen, 'INI.big')])

    files = {}
    # 1. campaigns
    files[p('Data', 'INI', 'Campaign', 'CampaignHubGenerals.ini')] = build_generals_campaigns(
        gen_ini.read(p('Data', 'INI', 'Campaign.ini'))).encode('latin1')
    # 2. Generals mission dialog (the voice files are in the Generals Speech*.big / 00SibSpeech.big already)
    have_audio = defined_names(view, ['AudioEvent', 'DialogEvent', 'MusicTrack'])
    speech, n_speech = build_missing_blocks(ini_text(gen_ini.read(p('Data', 'INI', 'Speech.ini'))), 'DialogEvent', have_audio,
                                            '; Campaign hub: Generals mission dialog that Zero Hour does not define.')
    files[p('Data', 'INI', 'Speech', 'CampaignHubGenerals.ini')] = speech.encode('latin1')
    # 3. Generals movies (loose .bik files of the Generals install; the hub exe looks there)
    have_video = defined_names(view, ['Video'])
    video, n_video = build_missing_blocks(ini_text(gen_ini.read(p('Data', 'INI', 'Video.ini'))), 'Video', have_video,
                                          '; Campaign hub: Generals campaign movies that Zero Hour does not define.')
    files[p('Data', 'INI', 'Video', 'CampaignHubGenerals.ini')] = video.encode('latin1')
    # 4. screen
    wnd = build_wnd(view)
    files[p('Window', 'Menus', 'CampaignHub.wnd')] = wnd.encode('latin1')
    # 4b. main menu: the USA button became the single Campaigns button, so hovering it grows all three
    #     faction medallions (MainMenuFactionUS gets the GLA and China medallions too)
    trans = ArchiveView([os.path.join(GAME, 'INIZH.big')]).read(p('Data', 'INI', 'WindowTransitions.ini')).decode('latin1')
    files[p('Data', 'INI', 'WindowTransitions.ini')] = patch_faction_transition(trans).encode('latin1')
    score = ArchiveView([os.path.join(GAME, 'WindowZH.big')]).read(p('Window', 'Menus', 'ScoreScreen.wnd')).decode('latin1')
    files[p('Window', 'Menus', 'ScoreScreen.wnd')] = patch_score_screen(score).encode('latin1')
    # 5. strings
    csf_en = csf_labels(ArchiveView([os.path.join(GAME, 'EnglishZH.big')]).read(p('Data', 'English', 'generals.csf')))
    csf_cur = csf_labels(view.read(p('Data', 'English', 'generals.csf')))
    en = dict(STRINGS, **mission_strings(csf_en))
    en.update(brief_strings(csf_en, False))
    ru = dict(STRINGS_RU, **mission_strings(csf_cur))
    ru.update(brief_strings(csf_cur, True))
    strings_path = p('Data', 'English', 'Strings', 'CampaignHub.txt')
    files[strings_path] = strings_file(en)
    ru_files = {strings_path: strings_file(ru)}

    os.makedirs(STAGING, exist_ok=True)
    os.makedirs(GENERATED, exist_ok=True)
    # .staged, not .big: the game loads every .big below its folder
    pack_big(files, os.path.join(STAGING, OUT_BIG + '.staged'))
    pack_big(ru_files, os.path.join(STAGING, RU_BIG + '.staged'))
    for name, data in list(files.items()) + [(strings_path.replace('.txt', '_ru.txt'), ru_files[strings_path])]:
        with open(os.path.join(GENERATED, name.split(BS)[-1] if not name.endswith('.ini') else
                               name.split(BS)[-2] + '_' + name.split(BS)[-1]), 'wb') as w:
            w.write(data)
    print('Generals install:', gen)
    print('dialog events added: %d, videos added: %d' % (n_speech, n_video))
    print('ZH mission titles: en %d, ru %d' % (len(en) - len(STRINGS), len(ru) - len(STRINGS_RU)))
    print('staged:', STAGING)
    if install:
        for b in (OUT_BIG, RU_BIG):
            shutil.copy2(os.path.join(STAGING, b + '.staged'), os.path.join(GAME, b))
        print('installed into', GAME)


if __name__ == '__main__':
    main()
