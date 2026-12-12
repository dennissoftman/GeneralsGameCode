"""Render approximate previews of the Operations screen (EN and RU) from build.py data.

Usage: python -I preview.py <scratch dir holding bg.png + sel.png + SCGenChallengeSelect512.INI>
Writes preview_en.png and preview_ru.png next to this script, and reports any string wider than its box.
"""
import importlib.util
import os
import re
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('build', os.path.join(HERE, 'build.py'))
b = importlib.util.module_from_spec(spec)
spec.loader.exec_module(b)

src = sys.argv[1]
R = b.MARKER_R
MED = {'granger': 'AirGeneral', 'townes': 'LaserGeneral', 'alexander': 'SuperWGeneral', 'thrax': 'ToxinGeneral',
       'kassad': 'StealthGeneral', 'juhziz': 'DemoGeneral', 'kwai': 'TankGeneral', 'tao': 'NukeGeneral',
       'fai': 'InfantryGeneral'}
PORTRAIT = {'granger': 'PAAirGen_S', 'townes': 'PALaserGen_S', 'alexander': 'PASuperwpnGen_S', 'thrax': 'PUThraxGen_S',
            'kassad': 'PUStealth_S', 'juhziz': 'PUDemolGen_S', 'kwai': 'PNTankGen_S', 'tao': 'PNNukeGen_S',
            'leang': 'PNBossGen_S'}
with open(os.path.join(src, 'SCGenChallengeSelect512.INI')) as fh:
    ini = fh.read()
coords = {m[0]: tuple(map(int, m[1:])) for m in re.findall(
    r'MappedImage (\S+)\s+Texture = \S+\s+TextureWidth = \d+\s+TextureHeight = \d+\s+'
    r'Coords = Left:(\d+) Top:(\d+) Right:(\d+) Bottom:(\d+)', ini)}
tex = Image.open(os.path.join(src, 'sel.png')).convert('RGBA')

# game Arial 10pt at 800x600 is roughly 13px
FB = ImageFont.truetype('arialbd.ttf', 13)
FR = ImageFont.truetype('arial.ttf', 13)
FT = ImageFont.truetype('arialbd.ttf', 22)
FH = ImageFont.truetype('arial.ttf', 16)
FREG = ImageFont.truetype('arialbd.ttf', 21)
FVS = ImageFont.truetype('arialbd.ttf', 16)

# per-language rows of the bio panel for one sample operation (Townes vs Juhziz)
SAMPLE = {
    'en': {'GUI:BioRank': 'Rank:', 'GUI:BioStrategy': 'Tactics:', 'name': 'General Townes', 'rank': '4 Star General',
           'start': 'PLAY GAME', 'back': 'BACK', 'hard': 'HARD'},
    'ru': {'GUI:BioRank': 'Звание:', 'GUI:BioStrategy': 'Тактика:', 'name': 'Генерал Тоунс', 'rank': 'Генерал 4 ранга',
           'start': 'ИГРАТЬ', 'back': 'НАЗАД', 'hard': 'ТРУДНО'},
}
problems = []
drawn = []   # actual text extents, for overlap checks


def put(d, box, text, font, fill, centered=False, key=''):
    x1, y1, x2, y2 = box
    w = font.getlength(text)
    if w > x2 - x1:
        problems.append('%s: %r is %dpx, box %dpx' % (key, text, w, x2 - x1))
    x = (x1 + x2 - w) / 2 if centered else x1
    if key.startswith('OPS:Theater'):
        r = (x, y1, x + w, y2)
        for k2, r2 in drawn:
            if r[0] < r2[2] and r2[0] < r[2] and r[1] < r2[3] and r2[1] < r[3]:
                problems.append('%s overlaps %s' % (key, k2))
        for i, (_p, _e, mx, my, _t) in enumerate(b.OPS):
            if r[0] < mx + R and mx - R < r[2] and r[1] < my + R and my - R < r[3]:
                problems.append('%s overlaps marker %d' % (key, i))
        drawn.append((key, r))
    d.text((x, y1), text, fill=fill, font=font, stroke_width=1, stroke_fill=(0, 0, 0))


def render(lang):
    drawn.clear()
    S = b.STRINGS if lang == 'en' else b.STRINGS_RU
    T = SAMPLE[lang]
    img = Image.open(os.path.join(src, 'bg.png')).crop((0, 0, 800, 600)).convert('RGBA')
    d = ImageDraw.Draw(img)
    for i, (p, e, x, y, t) in enumerate(b.OPS):
        c = coords.get(MED[p] + '_slvr')
        if c:
            img.alpha_composite(tex.crop(c).resize((2 * R, 2 * R)), (x - R, y - R))
        d.text((x + R - 4, y + R - 8), str(i), fill=(255, 255, 255), font=FR, stroke_width=1, stroke_fill=(0, 0, 0))
    # sample completion badges: op0 easy, op1 hard, op4 normal (1/2/3 yellow chevrons)
    for i, n in ((0, 1), (1, 3), (4, 2)):
        x1, y1, x2, y2 = b.badge_rect(b.OPS[i][2], b.OPS[i][3])
        for k in range(n):
            yy = y2 - 1 - k * 3
            d.line([(x1 + 1, yy - 4), ((x1 + x2) / 2, yy), (x2 - 1, yy - 4)], fill=(255, 220, 0), width=2)
    for i, (_p, _e, x, y, _t) in enumerate(b.OPS):
        drawn.append(('badge%d' % i, b.badge_rect(x, y)))
    for box, lbl, font in b.THEATER_LABELS:
        f = FREG if font == 'OpsRegion' else FVS   # Generals 16pt ~21px, Arial 12pt ~16px
        put(d, box, S[lbl], f, (255, 200, 64), True, lbl)
    put(d, (46, 48, 700, 78), S['OPS:Title'], FT, (255, 255, 255), key='OPS:Title')
    ov = Image.new('RGBA', img.size, (0, 0, 0, 0))
    ImageDraw.Draw(ov).rectangle((199, 379, 747, 493), fill=(0, 0, 50, 173), outline=(254, 254, 254, 255))
    img.alpha_composite(ov)
    d = ImageDraw.Draw(img)
    put(d, b.BRIEFING_RECT, S['OPS:Briefing'], FH, (254, 254, 254), key='OPS:Briefing')
    put(d, b.COMPLETED_RECT, S['OPS:CompletedOn'] + ' ' + T['hard'], FB, (96, 255, 96), True, 'OPS:CompletedOn')
    rows = [(S['OPS:LabelOperation'], S['OPS:Op01'], 'OPS:Op01'),
            (S['OPS:LabelCommander'], T['name'], ''),
            (T['GUI:BioRank'], T['rank'], ''),
            (T['GUI:BioStrategy'], '...', '')]
    for k, (lab, val, key) in enumerate(rows):
        y = 405 + 17 * k
        put(d, (204, y, 276, y + 17), lab, FB, (254, 254, 254), key='label')
        put(d, (278, y, 648, y + 17), val, FB, (254, 254, 254), key=key)
    put(d, (641, 383, 745, 399), S['OPS:LabelTarget'], FB, (255, 96, 64), True, 'OPS:LabelTarget')
    enemy = b.OPS[1][1]
    pc = coords.get(PORTRAIT[enemy])
    if pc:
        img.alpha_composite(tex.crop(pc).resize((88, 88)), (650, 400))
    d.rectangle((650, 400, 738, 488), outline=(255, 96, 64))
    put(d, b.HINT_RECT, S['OPS:Hint'], FR, (200, 220, 255), key='OPS:Hint')
    speed = S['OPS:GameSpeed'] + ' 1.5×'
    for box, tx in ((b.SPEED_RECT, speed), ((382, 505, 554, 541), T['start']), ((576, 505, 748, 541), T['back'])):
        d.rectangle(box, outline=(200, 200, 255))
        put(d, (box[0], box[1] + 10, box[2], box[3]), tx, FB, (255, 255, 255), True)
    # every operation line must fit the 370px operation row
    for i in range(len(b.OPS)):
        k = 'OPS:Op%02d' % i
        if FB.getlength(S[k]) > 370:
            problems.append('%s: %r too wide' % (k, S[k]))
    out = os.path.join(HERE, 'preview_%s.png' % lang)
    img.convert('RGB').save(out)
    return out


for lang in ('en', 'ru'):
    print('wrote', render(lang))
print('\n'.join(problems) if problems else 'all strings fit')
