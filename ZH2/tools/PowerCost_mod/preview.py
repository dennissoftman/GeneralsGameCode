"""Approximate preview of the paid-power UI: control bar tooltips, buttons and the refusal message.

Usage: python -I preview.py [ru|en]
Writes preview_<lang>.png. Icons come from the game's textures; strings from generals.csf plus build.py.
The tooltip follows ControlBarPopupDescription.wnd (224 px wide at 800x600, drawn here at 3x).
"""
import io
import os
import re
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import build as b  # noqa: E402

lang = sys.argv[1] if len(sys.argv) > 1 else 'ru'
K = 3
v = b.Vanilla()


def csf_labels(d):
    n = struct.unpack('<I', d[8:12])[0]
    pos, out = 24, {}
    for _ in range(n):
        cnt, ln = struct.unpack('<II', d[pos + 4:pos + 12])
        lab = d[pos + 12:pos + 12 + ln].decode('latin1')
        pos += 12 + ln
        for i in range(cnt):
            tag = d[pos:pos + 4]
            l = struct.unpack('<I', d[pos + 4:pos + 8])[0]
            s = bytes(~x & 0xff for x in d[pos + 8:pos + 8 + 2 * l]).decode('utf-16-le')
            pos += 8 + 2 * l
            if tag == b'WRTS':
                pos += 4 + struct.unpack('<I', d[pos:pos + 4])[0]
            if i == 0:
                out[lab.lower()] = s
    return out


big = 'EnglishZH.big' if lang == 'en' else '00RussianZH.big'
csf = None
for n, o, s in b.big_index(os.path.join(b.GAME, big)):
    if n.lower().endswith('generals.csf'):
        with open(os.path.join(b.GAME, big), 'rb') as f:
            f.seek(o)
            csf = csf_labels(f.read(s))
EXTRA = b.STRINGS if lang == 'en' else b.STRINGS_RU


def T(label):
    s = EXTRA.get(label)
    if s is None:
        s = csf.get(label.lower(), label)
    return s.replace('\\n', '\n')


def strip_hotkey(s):
    return re.sub(r'\s*\[&\w\]$', '', s).replace('&', '')


# icons ---------------------------------------------------------------------------------
IMAGES = {}
for name in v.files:
    if name.startswith('data\\ini\\mappedimages') and name.endswith('.ini'):
        for m in re.finditer(r'MappedImage\s+(\S+)(.*?)End', v.read(name).decode('latin1'), re.S):
            body = m.group(2)
            tex = re.search(r'Texture\s*=\s*(\S+)', body)
            c = re.search(r'Left:(\d+)\s+Top:(\d+)\s+Right:(\d+)\s+Bottom:(\d+)', body)
            if tex and c:
                IMAGES[m.group(1)] = (tex.group(1), tuple(map(int, c.groups())))


def icon(name, grey=False):
    tex, box = IMAGES[name]
    key = next(k for k in v.files if k.endswith('\\' + tex.lower()))
    img = Image.open(io.BytesIO(v.read(key))).convert('RGBA').crop(box)
    img = img.resize((img.width * K, img.height * K), Image.LANCZOS)
    if grey:
        g = img.convert('LA').convert('RGBA')
        img = Image.blend(g, Image.new('RGBA', g.size, (0, 0, 0, 255)), 0.45)
    return img


BUTTONS = {}
cb = b.Vanilla().read(b.p('Data', 'INI', 'CommandButton.ini')).decode('latin1')
for m in re.finditer(r'^CommandButton\s+(\S+)(.*?)^End', cb, re.M | re.S):
    BUTTONS[m.group(1)] = dict(re.findall(r'^\s*(\w+)\s*=\s*([^;\r\n]*?)\s*(?:;.*)?$', m.group(2), re.M))
for name, fields in b.NEW_BUTTONS:
    BUTTONS[name] = dict(fields)
for name, fixes in b.BUTTON_FIXES.items():
    BUTTONS[name].update(fixes)

# drawing -------------------------------------------------------------------------------
FN = ImageFont.truetype('times.ttf', 14 * K)
FS = ImageFont.truetype('arial.ttf', 8 * K + 2)
FH = ImageFont.truetype('arialbd.ttf', 9 * K)
W = 224 * K


def wrap(draw, s, font, width):
    out = []
    for para in s.split('\n'):
        line = ''
        for word in para.split(' '):
            t = (line + ' ' + word).strip()
            if draw.textlength(t, font=font) <= width or not line:
                line = t
            else:
                out.append(line)
                line = word
        out.append(line)
    return out


def tooltip(name, cost, descrip):
    tmp = ImageDraw.Draw(Image.new('RGBA', (1, 1)))
    lines = wrap(tmp, descrip, FS, W - 8 * K)
    h = 20 * K + (20 * K if cost else 0) + len(lines) * (10 * K) + 8 * K
    img = Image.new('RGBA', (W, h), (0, 0, 0, 200))
    d = ImageDraw.Draw(img)
    d.rectangle((0, 0, W - 1, h - 1), outline=(120, 140, 170, 255), width=K)
    d.text((4 * K, 2 * K), name, font=FN, fill=(255, 255, 255))
    y = 20 * K
    if cost:
        d.text((4 * K, y + 4 * K), cost, font=FS, fill=(254, 254, 254))
        y += 20 * K
    for ln in lines:
        d.text((4 * K, y), ln, font=FS, fill=(254, 254, 254))
        y += 10 * K
    return img


def fire_tooltip(btn, can_pay):
    f = BUTTONS[btn]
    price = b.COSTS.get(f['SpecialPower'], 0)
    descrip = T(f['DescriptLabel'])
    if price and not can_pay:
        descrip += '\n\n' + T('TOOLTIP:TooltipNotEnoughMoneyToBuild')
    cost = T('TOOLTIP:Cost').replace('%d', str(price)) if price else ''
    return tooltip(strip_hotkey(T(f['TextLabel'])), cost, descrip)


def science_tooltip(btn):
    sci = BUTTONS[btn]['Science']
    prereq, label, desc = b.SCIENCES[sci]
    return tooltip(T(label), T('TOOLTIP:ScienceCost').replace('%d', '1'), T(desc))


CASES = [
    ('Command_ArtilleryBarrage', True), ('Command_NapalmStrike', False),
    ('Command_BlackMarketNuke', True), ('Command_TerrorCell', False),
]
PURCHASES = ['Command_PurchaseScienceNapalmStrike', 'Command_PurchaseScienceBlackMarketNuke',
             'Command_PurchaseScienceTerrorCell']
HEAD = {
    'ru': ['Кнопки сил (серые: не хватает денег)', 'Подсказки сил', 'Подсказки повышений', 'Отказ при прицеливании'],
    'en': ['Power buttons (grey: not enough money)', 'Power tooltips', 'Promotion tooltips', 'Refused while aiming'],
}[lang]

tips = [fire_tooltip(btn, ok) for btn, ok in CASES]
ptips = [science_tooltip(btn) for btn in PURCHASES]
pad = 12 * K
cw = W + pad
canvas = Image.new('RGBA', (pad + 4 * cw, 40 * K + 90 * K + max(t.height for t in tips) + max(t.height for t in ptips)
                            + 70 * K), (38, 44, 52, 255))
d = ImageDraw.Draw(canvas)
y = 6 * K
d.text((pad, y), HEAD[0], font=FH, fill=(230, 200, 120))
y += 14 * K
for i, (btn, ok) in enumerate(CASES):
    canvas.alpha_composite(icon(BUTTONS[btn]['ButtonImage'], grey=not ok), (pad + i * cw, y))
    d.text((pad + i * cw + 64 * K, y + 18 * K), strip_hotkey(T(BUTTONS[btn]['TextLabel'])), font=FS, fill=(220, 220, 220))
for i, btn in enumerate(PURCHASES):
    pass
y += 56 * K
d.text((pad, y), HEAD[1], font=FH, fill=(230, 200, 120))
y += 14 * K
for i, t in enumerate(tips):
    canvas.alpha_composite(t, (pad + i * cw, y))
y += max(t.height for t in tips) + 10 * K
d.text((pad, y), HEAD[2], font=FH, fill=(230, 200, 120))
y += 14 * K
for i, (btn, t) in enumerate(zip(PURCHASES, ptips)):
    canvas.alpha_composite(icon(BUTTONS[btn]['ButtonImage']).resize((40 * K, 32 * K)), (pad + i * cw, y))
    canvas.alpha_composite(t, (pad + i * cw, y + 34 * K))
y += max(t.height for t in ptips) + 44 * K
d.text((pad, y), HEAD[3], font=FH, fill=(230, 200, 120))
d.text((pad, y + 14 * K), T('GUI:ZH2NotEnoughMoneyForPower'), font=ImageFont.truetype('arial.ttf', 10 * K),
       fill=(255, 255, 255))
out = os.path.join(HERE, 'preview_%s.png' % lang)
canvas.convert('RGB').save(out)
print(out)
