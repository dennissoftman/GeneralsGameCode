"""Approximate preview of the campaign hub screen (RU or EN) from build.py layout and the game's strings.

Usage: python -I preview.py [ru|en] [background.jpg]
Writes preview_<lang>.png (1600x900, the 800x600 layout stretched to 16:9 like the game does).
The background is any screenshot of the Spec Ops screen (same world-map backdrop); without it a plain colour is used.
"""
import importlib.util
import os
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('build', os.path.join(HERE, 'build.py'))
b = importlib.util.module_from_spec(spec)
spec.loader.exec_module(b)

lang = sys.argv[1] if len(sys.argv) > 1 else 'ru'
bg_path = sys.argv[2] if len(sys.argv) > 2 else None
K = 2  # render scale

gen = b.generals_install()
view = b.ArchiveView(b.list_bigs(b.GAME, {b.OUT_BIG.lower(), b.RU_BIG.lower()}) + b.list_bigs(gen))
if lang == 'en':
    csf = b.csf_labels(b.ArchiveView([os.path.join(b.GAME, 'EnglishZH.big')]).read(b.p('Data', 'English', 'generals.csf')))
    S = dict(b.STRINGS)
else:
    csf = b.csf_labels(view.read(b.p('Data', 'English', 'generals.csf')))
    S = dict(b.STRINGS_RU)
S.update(b.mission_strings(csf))


def T(label):
    return S.get(label) or csf.get(label.lower(), label)


camps = b.blocks_campaigns(b.ini_text(b.ArchiveView([os.path.join(gen, 'INI.big')]).read(b.p('Data', 'INI', 'Campaign.ini'))))
import re
usa = camps['usa']
missions = re.findall(r'LocationNameLabel\s+(\S+)', usa)
objectives = re.findall(r'Mission Mission04.*?ObjectiveLine0\s+(\S+).*?ObjectiveLine1\s+(\S+).*?ObjectiveLine2\s+(\S+).*?ObjectiveLine3\s+(\S+)', usa, re.S)[0]

W, H = 800 * K, 600 * K
if bg_path:
    img = Image.open(bg_path).convert('RGBA').resize((W, H))
    # the Spec Ops texts on the screenshot are not part of the hub: blur them away
    img = img.filter(ImageFilter.GaussianBlur(6))
else:
    img = Image.new('RGBA', (W, H), (10, 20, 70, 255))

FT = ImageFont.truetype('arial.ttf', 22 * K)
FB = ImageFont.truetype('arialbd.ttf', 11 * K)
FR = ImageFont.truetype('arial.ttf', 11 * K)
FL = ImageFont.truetype('arialbd.ttf', 13 * K)
FBTN = ImageFont.truetype('arial.ttf', 15 * K)
problems = []


def R(r):
    return tuple(v * K for v in r)


def rect(r, fill, outline=None, width=1):
    ov = Image.new('RGBA', img.size, (0, 0, 0, 0))
    ImageDraw.Draw(ov).rectangle(R(r), fill=fill, outline=outline, width=width * K)
    img.alpha_composite(ov)


def text(r, s, font, fill, centered=False, key=''):
    d = ImageDraw.Draw(img)
    w = font.getlength(s)
    if w > (r[2] - r[0]) * K:
        problems.append('%s: %r too wide (%d > %d)' % (key, s, w / K, r[2] - r[0]))
    x = (r[0] * K + r[2] * K - w) / 2 if centered else r[0] * K + 3 * K
    d.text((x, r[1] * K), s, font=font, fill=fill, stroke_width=K, stroke_fill=(0, 0, 0))


def button(r, s, checked=False, disabled=False):
    fill = (40, 90, 200, 230) if checked else (10, 20, 60, 220)
    rect(r, fill, (90, 130, 255, 255) if not disabled else (80, 80, 100, 255), 2 if checked else 1)
    text((r[0], r[1] + (r[3] - r[1]) / 2 - 9, r[2], r[3]), s, FBTN if r[3] - r[1] > 30 else FB,
         (255, 255, 255) if not disabled else (120, 120, 140), True, s)


L = b.LAYOUT
rect(L['frame'], (0, 0, 16, 150), (47, 55, 168, 255))
text(L['title'], T('HUB:Title'), FT, (255, 255, 255), key='title')
rect(L['line'], None, (255, 255, 255, 255))
text(L['groupGenerals'], T('HUB:GroupGenerals'), FB, (255, 200, 64), key='group')
text(L['groupZH'], T('HUB:GroupZH'), FB, (255, 200, 64), key='group')
for i, r in enumerate(b.TAB_RECTS):
    button(r, T(b.TAB_TEXT[i]), checked=(i == 0))

# mission list: Generals USA, sample progress
rect(L['list'], (0, 0, 0, 126), (49, 55, 168, 255))
best = [2, 1, 0, None, None, None, None]
x0, y0 = L['list'][0], L['list'][1] + 4
for i, loc in enumerate(missions):
    y = y0 + i * 18
    unlocked = i <= 3
    color = (110, 110, 120) if not unlocked else ((186, 255, 12) if best[i] is not None else (255, 255, 255))
    if i == 3:
        rect((x0 + 2, y - 1, L['list'][2] - 14, y + 16), (40, 60, 160, 200))
    if best[i] is not None:
        for k in range(best[i] + 1):
            yy = y + 13 - k * 4
            ImageDraw.Draw(img).line([R((x0 + 8, yy - 4)), R((x0 + 16, yy)), R((x0 + 24, yy - 4))], fill=(255, 220, 0), width=2 * K)
    text((x0 + 33, y, L['list'][2] - 16, y + 16), '%d. %s' % (i + 1, T(loc)), FR, color, key='mission')
rect((L['list'][2] - 12, L['list'][1] + 2, L['list'][2] - 2, L['list'][3] - 2), (20, 30, 90, 200), (47, 55, 168, 255))

# details of mission 4
rect(L['detail'], (0, 0, 50, 173), (47, 55, 168, 255))
text(L['missionTitle'], '4. ' + T(missions[3]), FL, (255, 255, 255), key='missionTitle')
by = L['briefing'][1] + 4
for lab in objectives:
    text((L['briefing'][0], by, L['briefing'][2], by + 16), T(lab), FR, (230, 230, 230), key='objective')
    by += 17
text(L['best'], T('HUB:NotBeaten'), FB, (96, 255, 96), key='best')
text(L['diffLabel'], T('HUB:Difficulty'), FB, (255, 255, 255), key='diff')
for r, lab, on in zip(L['difficulty'], ('GUI:Easy', 'GUI:Medium', 'GUI:Hard'), (False, False, True)):
    button(r, T(lab))
text(L['speedLabel'], T('HUB:Speed'), FB, (255, 255, 255), key='diff')
for r, lab in zip(L['speed'], ('1.0x', '1.3x', '1.5x', '2.0x')):
    button(r, lab)
text(L['progress'], T('HUB:Progress').replace('%d', '{}').format(3, 7, 1, 7), FB, (255, 200, 64), key='progress')
button(L['play'], T('GUI:Start'))
button(L['back'], T('GUI:Back'))
text(L['hint'], T('HUB:Hint'), FR, (200, 220, 255), key='hint')

out = os.path.join(HERE, 'preview_%s.png' % lang)
img.convert('RGB').resize((1600, 900), Image.LANCZOS).save(out)
print('wrote', out)
print('\n'.join(problems) if problems else 'all strings fit')
