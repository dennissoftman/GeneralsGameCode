"""Mods screen data (needs the ZH 2.0 engine with ZH2ModsMenu.cpp).

Builds (into .\\staging; ZH2\\tools\\ZH2_mod\\package.py merges them into !ZH2.big / !00RussianZH2.big)
  !ModsMenu.big.staged           Window\\Menus\\ZH2Mods.wnd, Window\\Menus\\ZH2Hotkeys.wnd, English MODS:* / HOTKEYS:* strings
  !00RussianModsMenu.big.staged  Russian MODS:* / HOTKEYS:* strings (same path, sorts first, so it wins)

ZH2Hotkeys.wnd is the Hotkeys list of the Options menu (ZH2HotkeysMenu.cpp): the engine fills it from the
key map, so only the frame, the two-column list and the Close button are here.

The engine adds the main menu's MODS button itself (a copy of the Credits button), so no MainMenu.wnd or
WindowTransitions.ini change is needed, and the button also appears when a mod ships its own main menu.
Strings live in Data\\English\\Strings\\ZH2Mods.txt (GameTextExtra), not in generals.csf: a mod that ships its
own generals.csf must not take the Mods screen's labels away.

Usage
  python -I build.py      build into .\\staging (touches nothing in the game folder)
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
OUT_BIG = '!ModsMenu.big'
RU_BIG = '!00RussianModsMenu.big'
BS = chr(92)
CRLF = '\r\n'
WND = 'ZH2Mods.wnd'


def p(*parts):
    return BS.join(parts)


# --------------------------------------------------------------------------------------
# Strings (UTF-8 tables, read by GameTextExtra). "%s" / "%d" are filled in by the engine.
# --------------------------------------------------------------------------------------
STRINGS = {
    'MODS:MenuButton': 'MODS',
    'MODS:MenuButtonTip': 'Play Zero Hour mods such as Project Raptor',
    'MODS:MenuButtonTipActive': 'Running mod: %s',
    'MODS:Title': 'MODS',
    'MODS:None': 'Zero Hour 2.0 (no mod)',
    'MODS:NoneDesc': 'The standard game with every ZH 2.0 improvement.',
    'MODS:ActiveSuffix': '(running)',
    'MODS:LocationDocuments': 'In the Documents folder',
    'MODS:LocationGame': 'In the game folder',
    'MODS:LocationOther': 'In another folder (command line)',
    'MODS:Contents': '.big archives: %d, other files: %d',
    'MODS:SingleBig': 'A single .big archive',
    'MODS:IsActive': 'Running now.',
    'MODS:RestartNeeded': 'Press Restart to play it: the game closes and starts again.',
    'MODS:RestartNeededNone': 'Press Restart: the game closes and starts again without a mod.',
    'MODS:FromCommandLine': 'The running mod was chosen on the command line (-mod).',
    'MODS:Skipped': 'The mod "%s" did not reach the main menu last time, so the game started without it.',
    'MODS:RestartFailed': 'Could not restart the game. Start it again yourself to switch the mod.',
    'MODS:Restart': 'RESTART',
    'MODS:OpenFolder': 'OPEN MODS FOLDER',
    'MODS:Hint': 'Put a mod folder (with its .big files) into %s or into the Mods folder of the game. '
                 'Each mod keeps its own saves and replays; LAN games only show players with the same mod.',
}

STRINGS_RU = {
    'MODS:MenuButton': 'МОДЫ',
    'MODS:MenuButtonTip': 'Играть в моды для Zero Hour, например Project Raptor',
    'MODS:MenuButtonTipActive': 'Запущен мод: %s',
    'MODS:Title': 'МОДЫ',
    'MODS:None': 'Zero Hour 2.0 (без модов)',
    'MODS:NoneDesc': 'Обычная игра со всеми улучшениями ZH 2.0.',
    'MODS:ActiveSuffix': '(запущен)',
    'MODS:LocationDocuments': 'В папке «Документы»',
    'MODS:LocationGame': 'В папке игры',
    'MODS:LocationOther': 'В другой папке (командная строка)',
    'MODS:Contents': 'Архивов .big: %d, других файлов: %d',
    'MODS:SingleBig': 'Один архив .big',
    'MODS:IsActive': 'Запущен сейчас.',
    'MODS:RestartNeeded': 'Нажмите «Перезапуск»: игра закроется и запустится снова с этим модом.',
    'MODS:RestartNeededNone': 'Нажмите «Перезапуск»: игра закроется и запустится снова без модов.',
    'MODS:FromCommandLine': 'Текущий мод выбран в командной строке (-mod).',
    'MODS:Skipped': 'Мод «%s» в прошлый раз не дошёл до главного меню, поэтому игра запущена без него.',
    'MODS:RestartFailed': 'Не удалось перезапустить игру. Запустите её снова сами, чтобы сменить мод.',
    'MODS:Restart': 'ПЕРЕЗАПУСК',
    'MODS:OpenFolder': 'ОТКРЫТЬ ПАПКУ МОДОВ',
    'MODS:Hint': 'Положите папку мода (с его файлами .big) в %s или в папку Mods игры. '
                 'У каждого мода свои сохранения и повторы; в сетевой игре видны только игроки с тем же модом.',
}


# Hotkeys list (ZH2HotkeysMenu.cpp). Key names come from the key map; only these few are translated.
HOTKEYS = {
    'HOTKEYS:Button': 'HOTKEYS',
    'HOTKEYS:ButtonTip': 'All keys of the game in one list',
    'HOTKEYS:Title': 'HOTKEYS',
    'HOTKEYS:Hint': 'The keys the game uses now, a mod\'s own keys included. Orders by mouse follow the mouse setting in Options.',
    'HOTKEYS:Close': 'CLOSE',
    'HOTKEYS:KeySpace': 'Space',
    'HOTKEYS:KeyEnter': 'Enter',
    'HOTKEYS:KeyDoubleClick': 'Double-click',
    'HOTKEYS:KeyShiftClick': 'Shift+click',
    'HOTKEYS:KeyShiftOrder': 'Shift+order',
    'HOTKEYS:KeyCtrlClick': 'Ctrl+click',
    'HOTKEYS:KeyAltClick': 'Alt+click',
    'HOTKEYS:GroupSelect': 'Selecting',
    'HOTKEYS:SelectAll': 'All combat units on screen; press again: on the whole map',
    'HOTKEYS:SelectAllAircraft': 'All aircraft',
    'HOTKEYS:SelectMatching': 'Units of the selected types on screen; press again: on the whole map',
    'HOTKEYS:NextUpgradableUnit': 'Next unit with an upgrade you can buy now (ZH 2.0)',
    'HOTKEYS:NextUpgradableBuilding': 'Next building with an upgrade you can buy now (ZH 2.0)',
    'HOTKEYS:NextUnit': 'Next / previous unit',
    'HOTKEYS:NextWorker': 'Next / previous worker',
    'HOTKEYS:NextIdleWorker': 'Next idle worker',
    'HOTKEYS:SelectHero': 'Hero',
    'HOTKEYS:DoubleClick': 'All units of that type on screen',
    'HOTKEYS:ShiftClick': 'Add a unit to the selection or take it out',
    'HOTKEYS:GroupTeams': 'Groups',
    'HOTKEYS:CreateTeam': 'Make a group of the selected units',
    'HOTKEYS:SelectTeam': 'Select a group; press twice: camera to it',
    'HOTKEYS:AddTeam': 'Add the selected units to a group',
    'HOTKEYS:ViewTeam': 'Camera to a group',
    'HOTKEYS:GroupOrders': 'Orders',
    'HOTKEYS:ShiftOrder': 'Queue the order: it starts when the earlier ones are done (ZH 2.0)',
    'HOTKEYS:CtrlClick': 'Force attack: fire at the ground or at any unit',
    'HOTKEYS:AltClick': 'Waypoints: hold Alt and click the route',
    'HOTKEYS:Stop': 'Stop',
    'HOTKEYS:Patrol': 'Patrol: to the clicked point and back, fighting; Shift+click adds points (ZH 2.0)',
    'HOTKEYS:Cheer': 'Cheer',
    'HOTKEYS:Beacon': 'Place a beacon / delete the selected one',
    'HOTKEYS:GroupCamera': 'Camera',
    'HOTKEYS:CommandCenter': 'To your command center',
    'HOTKEYS:RadarEvent': 'To the last radar event',
    'HOTKEYS:ViewView': 'To a saved camera position',
    'HOTKEYS:SaveView': 'Save the camera position',
    'HOTKEYS:Rotate': 'Turn left / right (hold)',
    'HOTKEYS:Zoom': 'Zoom in / out (hold)',
    'HOTKEYS:CameraReset': 'Reset turn and zoom',
    'HOTKEYS:GroupInterface': 'Interface',
    'HOTKEYS:Options': 'Menu',
    'HOTKEYS:Diplomacy': 'Diplomacy',
    'HOTKEYS:Chat': 'Chat',
    'HOTKEYS:ChatAllies': 'Chat to allies',
    'HOTKEYS:ControlBar': 'Hide or show the control bar',
    'HOTKEYS:LowerDetails': 'Low detail on or off (shadows, clouds, effects)',
    'HOTKEYS:Screenshot': 'Screenshot (JPEG / PNG)',
    'HOTKEYS:RenderFps': 'Raise / lower the frame-rate limit',
    'HOTKEYS:GroupSolo': 'Single player and replays',
    'HOTKEYS:SkipCutscene': 'Skip a cutscene (ZH 2.0)',
    'HOTKEYS:Pause': 'Pause (not in multiplayer)',
    'HOTKEYS:StepFrame': 'One frame forward while paused',
    'HOTKEYS:GameSpeed': 'Game faster / slower (not in multiplayer)',
    'HOTKEYS:FastForward': 'Fast forward (replays)',
    'HOTKEYS:GroupZH2': 'ZH 2.0 tools',
    'HOTKEYS:FrameGraph': 'Frame-time graph',
    'HOTKEYS:AIOverlay': 'AI overlay: what each AI is doing',
}

HOTKEYS_RU = {
    'HOTKEYS:Button': 'КЛАВИШИ',
    'HOTKEYS:ButtonTip': 'Все клавиши игры одним списком',
    'HOTKEYS:Title': 'КЛАВИШИ',
    'HOTKEYS:Hint': 'Клавиши, которые игра использует сейчас, включая клавиши мода. Приказы мышью зависят от настройки мыши в параметрах.',
    'HOTKEYS:Close': 'ЗАКРЫТЬ',
    'HOTKEYS:KeySpace': 'Пробел',
    'HOTKEYS:KeyEnter': 'Enter',
    'HOTKEYS:KeyDoubleClick': 'Двойной щелчок',
    'HOTKEYS:KeyShiftClick': 'Shift+щелчок',
    'HOTKEYS:KeyShiftOrder': 'Shift+приказ',
    'HOTKEYS:KeyCtrlClick': 'Ctrl+щелчок',
    'HOTKEYS:KeyAltClick': 'Alt+щелчок',
    'HOTKEYS:GroupSelect': 'Выделение',
    'HOTKEYS:SelectAll': 'Все боевые единицы на экране; ещё раз: на всей карте',
    'HOTKEYS:SelectAllAircraft': 'Вся авиация',
    'HOTKEYS:SelectMatching': 'Единицы выделенных типов на экране; ещё раз: на всей карте',
    'HOTKEYS:NextUpgradableUnit': 'Следующая единица с улучшением, доступным сейчас (ZH 2.0)',
    'HOTKEYS:NextUpgradableBuilding': 'Следующее здание с улучшением, доступным сейчас (ZH 2.0)',
    'HOTKEYS:NextUnit': 'Следующая / предыдущая единица',
    'HOTKEYS:NextWorker': 'Следующий / предыдущий рабочий',
    'HOTKEYS:NextIdleWorker': 'Следующий бездействующий рабочий',
    'HOTKEYS:SelectHero': 'Герой',
    'HOTKEYS:DoubleClick': 'Все единицы этого типа на экране',
    'HOTKEYS:ShiftClick': 'Добавить единицу к выделению или убрать её',
    'HOTKEYS:GroupTeams': 'Группы',
    'HOTKEYS:CreateTeam': 'Сделать группу из выделенных единиц',
    'HOTKEYS:SelectTeam': 'Выделить группу; дважды: камера к ней',
    'HOTKEYS:AddTeam': 'Добавить выделенные единицы в группу',
    'HOTKEYS:ViewTeam': 'Камера к группе',
    'HOTKEYS:GroupOrders': 'Приказы',
    'HOTKEYS:ShiftOrder': 'Приказ в очередь: выполнится после предыдущих (ZH 2.0)',
    'HOTKEYS:CtrlClick': 'Принудительная атака: огонь по земле или по любой единице',
    'HOTKEYS:AltClick': 'Путевые точки: держите Alt и щёлкайте по маршруту',
    'HOTKEYS:Stop': 'Стоп',
    'HOTKEYS:Patrol': 'Патруль: до точки и обратно с боем; Shift+щелчок добавляет точки (ZH 2.0)',
    'HOTKEYS:Cheer': 'Ликование',
    'HOTKEYS:Beacon': 'Поставить маяк / удалить выделенный',
    'HOTKEYS:GroupCamera': 'Камера',
    'HOTKEYS:CommandCenter': 'К вашему командному центру',
    'HOTKEYS:RadarEvent': 'К последнему событию на радаре',
    'HOTKEYS:ViewView': 'К сохранённому положению камеры',
    'HOTKEYS:SaveView': 'Сохранить положение камеры',
    'HOTKEYS:Rotate': 'Поворот влево / вправо (удерживать)',
    'HOTKEYS:Zoom': 'Приблизить / отдалить (удерживать)',
    'HOTKEYS:CameraReset': 'Сбросить поворот и приближение',
    'HOTKEYS:GroupInterface': 'Интерфейс',
    'HOTKEYS:Options': 'Меню',
    'HOTKEYS:Diplomacy': 'Дипломатия',
    'HOTKEYS:Chat': 'Чат',
    'HOTKEYS:ChatAllies': 'Чат с союзниками',
    'HOTKEYS:ControlBar': 'Скрыть или показать панель управления',
    'HOTKEYS:LowerDetails': 'Низкая детализация вкл./выкл. (тени, облака, эффекты)',
    'HOTKEYS:Screenshot': 'Снимок экрана (JPEG / PNG)',
    'HOTKEYS:RenderFps': 'Поднять / снизить предел частоты кадров',
    'HOTKEYS:GroupSolo': 'Одиночная игра и повторы',
    'HOTKEYS:SkipCutscene': 'Пропустить заставку (ZH 2.0)',
    'HOTKEYS:Pause': 'Пауза (не в сетевой игре)',
    'HOTKEYS:StepFrame': 'Один кадр вперёд во время паузы',
    'HOTKEYS:GameSpeed': 'Игра быстрее / медленнее (не в сетевой игре)',
    'HOTKEYS:FastForward': 'Перемотка вперёд (повторы)',
    'HOTKEYS:GroupZH2': 'Инструменты ZH 2.0',
    'HOTKEYS:FrameGraph': 'График времени кадра',
    'HOTKEYS:AIOverlay': 'Слой ИИ: что делает каждый ИИ',
}


def strings_file(d):
    lines = ['; Mods screen strings (UTF-8). LABEL = text, \\n is a line break.']
    lines += ['%s = %s' % (k, v.replace('\n', '\\n')) for k, v in d.items()]
    return (CRLF.join(lines) + CRLF).encode('utf-8')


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


def read_big_file(big, inner):
    for n, o, s in big_index(big):
        if n.lower() == inner.lower():
            with open(big, 'rb') as f:
                f.seek(o)
                return f.read(s)
    raise KeyError('%s not in %s' % (inner, big))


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
# WND (built from blocks of the shipped Zero Hour screens, like the campaign hub)
# --------------------------------------------------------------------------------------
def wnd_blocks(wnd):
    """(TYPE, NAME) -> WINDOW..END block (leaf windows only) of a .wnd file."""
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


def configure(block, name, rect, text=None, header=None, font=None, color=None, wnd=WND):
    b = block
    b = re.sub(r'NAME = "[^"]*";', 'NAME = "%s:%s";' % (wnd, name), b, count=1)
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


def draw_data(key, fill, border, image='NoImage'):
    first = '      %s = IMAGE: %s, COLOR: %d %d %d %d, BORDERCOLOR: %d %d %d %d,' % ((key, image) + fill + border)
    pad = ' ' * (len('      %s = ' % key))
    rest = [pad + 'IMAGE: NoImage, COLOR: 255 255 255 0, BORDERCOLOR: 255 255 255 0,' for _ in range(8)]
    rest[-1] = rest[-1][:-1] + ';'
    return CRLF.join([first] + rest)


def panel(name, rect, fill, border, wnd=WND):
    return CRLF.join([
        '    WINDOW',
        '      WINDOWTYPE = USER;',
        '      SCREENRECT = UPPERLEFT: %d %d,' % rect[:2],
        '                   BOTTOMRIGHT: %d %d,' % rect[2:],
        '                   CREATIONRESOLUTION: 800 600;',
        '      NAME = "%s:%s";' % (wnd, name),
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
        draw_data('ENABLEDDRAWDATA', fill, border),
        draw_data('DISABLEDDRAWDATA', fill, border),
        draw_data('HILITEDRAWDATA', fill, border),
        '    END'])


# Layout in 800x600 units (the game scales it to the screen; fonts come from header templates, which scale too).
LAYOUT = {
    'frame': (120, 60, 680, 540),
    'title': (130, 66, 560, 96),
    'line': (122, 98, 678, 99),
    'list': (130, 108, 380, 420),
    'detail': (388, 108, 670, 420),
    'info': (394, 114, 664, 414),
    'hint': (130, 426, 670, 476),
    'folder': (130, 488, 352, 524),
    'restart': (360, 488, 516, 524),
    'back': (524, 488, 670, 524),
}


def build_wnd():
    window_big = os.path.join(GAME, 'WindowZH.big')   # vanilla screens as templates
    ch = wnd_blocks(read_big_file(window_big, p('Window', 'Menus', 'ChallengeMenu.wnd')).decode('latin1'))
    sk = wnd_blocks(read_big_file(window_big, p('Window', 'Menus', 'SkirmishMapSelectMenu.wnd')).decode('latin1'))

    button = reindent(ch[('PUSHBUTTON', 'ChallengeMenu.wnd:ButtonPlay')], 4)
    title = reindent(next(v for (t, n), v in ch.items() if t == 'STATICTEXT' and 'GUI:GeneralsChallenge' in v), 4)
    label = reindent(next(v for (t, n), v in ch.items() if t == 'STATICTEXT' and 'GUI:BioName"' in v), 4)
    listbox = reindent(sk[('SCROLLLISTBOX', 'SkirmishMapSelectMenu.wnd:ListboxMap')], 4)
    one_column = lambda lb: re.sub(r'COLUMNS: \d+,\s*COLUMNSWIDTH: \d+,\s*COLUMNSWIDTH: \d+,',
                                   'COLUMNS: 1,\n                    COLUMNSWIDTH: 100,', lb, count=1)
    L = LAYOUT
    kids = [
        # no full-screen background: the shellmap stays visible behind, as on the campaign hub
        panel('Frame', L['frame'], (0, 0, 16, 150), (47, 55, 168, 255)),
        configure(title, 'TextTitle', L['title'], 'MODS:Title'),
        panel('Line', L['line'], (0, 0, 0, 0), (255, 255, 255, 255)),
        one_column(configure(listbox, 'ListMods', L['list'])),
        panel('DetailPanel', L['detail'], (0, 0, 50, 173), (47, 55, 168, 255)),
    ]
    info = one_column(configure(listbox, 'ListInfo', L['info']))
    info = info.replace('FORCESELECT: 1;', 'FORCESELECT: 0;')
    info = re.sub(r'ENABLEDDRAWDATA = IMAGE: BlackSquare, COLOR: 0 0 0 126', 'ENABLEDDRAWDATA = IMAGE: NoImage, COLOR: 0 0 0 0', info, count=1)
    info = re.sub(r'HILITEDRAWDATA = IMAGE: BlackSquare, COLOR: 0 0 0 126', 'HILITEDRAWDATA = IMAGE: NoImage, COLOR: 0 0 0 0', info, count=1)
    kids.append(info)
    # the engine writes the hint (it names the real Documents path)
    kids.append(configure(label, 'TextHint', L['hint'], '', header='Arial10BoldTemplate', color=(200, 220, 255, 255)))
    kids.append(configure(button, 'ButtonFolder', L['folder'], 'MODS:OpenFolder'))
    kids.append(configure(button, 'ButtonRestart', L['restart'], 'MODS:Restart'))
    kids.append(configure(button, 'ButtonBack', L['back'], 'GUI:Back'))

    return layout_file(WND, 'ParentZH2Mods', 'ZH2ModsMenu', kids, (0, 0, 1, 90))


def layout_file(wnd, parent, callbacks, kids, fill):
    head = CRLF.join([
        'FILE_VERSION = 2;',
        'STARTLAYOUTBLOCK',
        '  LAYOUTINIT = %sInit;' % callbacks,
        '  LAYOUTUPDATE = %sUpdate;' % callbacks,
        '  LAYOUTSHUTDOWN = %sShutdown;' % callbacks,
        'ENDLAYOUTBLOCK',
        'WINDOW',
        '  WINDOWTYPE = USER;',
        '  SCREENRECT = UPPERLEFT: 0 0,',
        '               BOTTOMRIGHT: 800 600,',
        '               CREATIONRESOLUTION: 800 600;',
        '  NAME = "%s:%s";' % (wnd, parent),
        '  STATUS = ENABLED;',
        '  STYLE = USER;',
        '  SYSTEMCALLBACK = "%sSystem";' % callbacks,
        '  INPUTCALLBACK = "%sInput";' % callbacks,
        '  TOOLTIPCALLBACK = "[None]";',
        '  DRAWCALLBACK = "[None]";',
        '  FONT = NAME: "Times New Roman", SIZE: 14, BOLD: 0;',
        '  HEADERTEMPLATE = "[NONE]";',
        '  TOOLTIPDELAY = -1;',
        '  TEXTCOLOR = ENABLED:  255 255 255 0, ENABLEDBORDER:  255 255 255 0,',
        '              DISABLED: 255 255 255 0, DISABLEDBORDER: 255 255 255 0,',
        '              HILITE:   255 255 255 0, HILITEBORDER:   255 255 255 0;',
        draw_data('ENABLEDDRAWDATA', fill, (0, 0, 0, 0)).replace('      ', '  ', 1),
        draw_data('DISABLEDDRAWDATA', fill, (0, 0, 0, 0)).replace('      ', '  ', 1),
        draw_data('HILITEDRAWDATA', fill, (0, 0, 0, 0)).replace('      ', '  ', 1),
    ])
    # the controls sit directly in the parent: no fade group, so the screen works without ZH2's
    # WindowTransitions.ini (a mod may ship its own)
    inner = ''.join(CRLF + '  CHILD' + CRLF + reindent(k.replace('\r\n', '\n'), 2).replace('\n', CRLF) for k in kids)
    # ENDALLCHILDREN closes the child list; without it the parser eats the parent's END and loops forever at EOF
    return head + inner + CRLF + '  ENDALLCHILDREN' + CRLF + 'END' + CRLF


HK_WND = 'ZH2Hotkeys.wnd'
# on top of the Options menu (main menu and in game); the screen behind is dimmed
HK_LAYOUT = {
    'frame': (90, 24, 710, 576),
    'title': (100, 30, 500, 60),
    'line': (92, 62, 708, 63),
    'list': (100, 72, 700, 520),
    'hint': (100, 526, 540, 570),
    'close': (554, 532, 700, 566),
}


def build_hotkeys_wnd():
    window_big = os.path.join(GAME, 'WindowZH.big')
    ch = wnd_blocks(read_big_file(window_big, p('Window', 'Menus', 'ChallengeMenu.wnd')).decode('latin1'))
    sk = wnd_blocks(read_big_file(window_big, p('Window', 'Menus', 'SkirmishMapSelectMenu.wnd')).decode('latin1'))
    button = reindent(ch[('PUSHBUTTON', 'ChallengeMenu.wnd:ButtonPlay')], 4)
    title = reindent(next(v for (t, n), v in ch.items() if t == 'STATICTEXT' and 'GUI:GeneralsChallenge' in v), 4)
    label = reindent(next(v for (t, n), v in ch.items() if t == 'STATICTEXT' and 'GUI:BioName"' in v), 4)
    listbox = reindent(sk[('SCROLLLISTBOX', 'SkirmishMapSelectMenu.wnd:ListboxMap')], 4)
    L = HK_LAYOUT
    keys = configure(listbox, 'ListKeys', L['list'], wnd=HK_WND)
    keys, n = re.subn(r'COLUMNS: \d+,\s*COLUMNSWIDTH: \d+,\s*COLUMNSWIDTH: \d+,',
                      'COLUMNS: 2,\n                    COLUMNSWIDTH: 30,\n                    COLUMNSWIDTH: 70,', keys, count=1)
    assert n == 1
    # a list to read, not to pick from: no selection bar
    keys = keys.replace('FORCESELECT: 1;', 'FORCESELECT: 0;')
    keys = re.sub(r'HILITEDRAWDATA = IMAGE: BlackSquare, COLOR: 0 0 0 126', 'HILITEDRAWDATA = IMAGE: NoImage, COLOR: 0 0 0 0', keys, count=1)
    kids = [
        panel('Frame', L['frame'], (2, 6, 28, 255), (47, 55, 168, 255), wnd=HK_WND),
        configure(title, 'TextTitle', L['title'], 'HOTKEYS:Title', wnd=HK_WND),
        panel('Line', L['line'], (0, 0, 0, 0), (255, 255, 255, 255), wnd=HK_WND),
        keys,
        configure(label, 'TextHint', L['hint'], 'HOTKEYS:Hint', header='Arial10BoldTemplate', color=(200, 220, 255, 255), wnd=HK_WND),
        configure(button, 'ButtonClose', L['close'], 'HOTKEYS:Close', wnd=HK_WND),
    ]
    return layout_file(HK_WND, 'ParentZH2Hotkeys', 'ZH2HotkeysMenu', kids, (0, 0, 1, 170))


def validate_hotkeys(wnd):
    assert 'TEXT = "";' not in wnd
    lines = wnd.split(CRLF)
    for i, l in enumerate(lines):
        if l.strip() == 'WINDOW':
            ind = l[:len(l) - len(l.lstrip())]
            assert ind + 'END' in lines[i + 1:], i
    for name in ('ParentZH2Hotkeys', 'ListKeys', 'TextHint', 'ButtonClose'):
        assert wnd.count('"%s:%s"' % (HK_WND, name)) == 1, name
    assert set(HOTKEYS) == set(HOTKEYS_RU)
    # every label the engine asks for is here (ZH2HotkeysMenu.cpp)
    cpp = os.path.join(r'<repo>', 'GeneralsMD', 'Code', 'GameEngine', 'Source', 'GameClient', 'GUI',
                       'GUICallbacks', 'Menus', 'ZH2HotkeysMenu.cpp')
    if os.path.exists(cpp):
        used = set(re.findall(r'"(HOTKEYS:\w+)"', open(cpp, encoding='utf-8').read()))
        missing = used - set(HOTKEYS)
        assert not missing, missing


def validate(wnd):
    assert 'TEXT = "";' not in wnd
    # every WINDOW has its END at the same indent
    lines = wnd.split(CRLF)
    for i, l in enumerate(lines):
        if l.strip() == 'WINDOW':
            ind = l[:len(l) - len(l.lstrip())]
            assert ind + 'END' in lines[i + 1:], i
    for name in ('ParentZH2Mods', 'ListMods', 'ListInfo', 'TextHint', 'ButtonFolder', 'ButtonRestart', 'ButtonBack'):
        assert wnd.count('"%s:%s"' % (WND, name)) == 1, name
    for d in (STRINGS, STRINGS_RU):
        assert set(d) == set(STRINGS)
        for k, v in d.items():
            assert v.count('%s') == STRINGS[k].count('%s') and v.count('%d') == STRINGS[k].count('%d'), k


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    wnd = build_wnd()
    validate(wnd)
    hk = build_hotkeys_wnd()
    validate_hotkeys(hk)
    files = {
        p('Window', 'Menus', WND): wnd.encode('latin1'),
        p('Window', 'Menus', HK_WND): hk.encode('latin1'),
        p('Data', 'English', 'Strings', 'ZH2Mods.txt'): strings_file(STRINGS),
        p('Data', 'English', 'Strings', 'ZH2Hotkeys.txt'): strings_file(HOTKEYS),
    }
    ru_files = {p('Data', 'English', 'Strings', 'ZH2Mods.txt'): strings_file(STRINGS_RU),
                p('Data', 'English', 'Strings', 'ZH2Hotkeys.txt'): strings_file(HOTKEYS_RU)}

    os.makedirs(STAGING, exist_ok=True)
    os.makedirs(GENERATED, exist_ok=True)
    # .staged, not .big: the game loads every .big below its folder
    pack_big(files, os.path.join(STAGING, OUT_BIG + '.staged'))
    pack_big(ru_files, os.path.join(STAGING, RU_BIG + '.staged'))
    for name, data in (('ZH2Mods.wnd', wnd.encode('latin1')), ('ZH2Mods.txt', strings_file(STRINGS)),
                       ('ZH2Mods_ru.txt', strings_file(STRINGS_RU)), ('ZH2Hotkeys.wnd', hk.encode('latin1')),
                       ('ZH2Hotkeys.txt', strings_file(HOTKEYS)), ('ZH2Hotkeys_ru.txt', strings_file(HOTKEYS_RU))):
        with open(os.path.join(GENERATED, name), 'wb') as w:
            w.write(data)
    print('staged:', STAGING)


if __name__ == '__main__':
    main()
