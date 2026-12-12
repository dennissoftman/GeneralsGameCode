"""ZH 2.0 paid special powers + campaign powers in skirmish: data build.

Reads vanilla archives only (INIZH.big, the loose retail SkirmishScripts.scb) and writes
  staging\\!PowerCost.big.staged          INI, AI script library, English strings
  staging\\!00RussianPowerCost.big.staged Russian strings
which ZH2\\tools\\ZH2_mod\\package.py merges into !ZH2.big / !00RussianZH2.big. Copies of every generated file go to
generated\\ for review.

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
OUT_BIG = '!PowerCost.big.staged'
RU_BIG = '!00RussianPowerCost.big.staged'
BS = chr(92)
CRLF = '\r\n'

sys.path.insert(0, HERE)
import scb  # noqa: E402


def p(*parts):
    return BS.join(parts)


# --------------------------------------------------------------------------------------
# Archives
# --------------------------------------------------------------------------------------
def big_index(path):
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


class Vanilla:
    """Vanilla game archives in load order (first file wins). ZH2 archives (names starting with '!') are skipped."""

    def __init__(self):
        self.files = {}
        bigs = sorted(f for f in os.listdir(GAME) if f.lower().endswith('.big') and not f.startswith('!'))
        for b in bigs:
            path = os.path.join(GAME, b)
            for n, o, s in big_index(path):
                self.files.setdefault(n.lower(), (path, o, s))

    def read(self, name):
        path, o, s = self.files[name.lower()]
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
# Data: prices and the campaign powers
# --------------------------------------------------------------------------------------
# Money per use (ZH2Cost). One price for every rank of a power.
COSTS = {
    'SuperweaponParadropAmerica': 500, 'Infa_SuperweaponInfantryParadrop': 500,
    'SuperweaponRebelAmbush': 500, 'Chem_SuperweaponRebelAmbush': 500,
    'SuperweaponEmergencyRepair': 500, 'Early_SuperweaponEmergencyRepair': 500,
    'SuperweaponFrenzy': 500, 'Early_SuperweaponFrenzy': 500,
    'SuperweaponClusterMines': 800, 'SuperweaponGPSScrambler': 800, 'Slth_SuperweaponGPSScrambler': 800,
    'SuperweaponA10ThunderboltMissileStrike': 1000, 'AirF_SuperweaponA10ThunderboltMissileStrike': 1000,
    'SuperweaponArtilleryBarrage': 1000, 'SuperweaponSneakAttack': 1000,
    'SuperweaponLeafletDrop': 1000, 'Early_SuperweaponLeafletDrop': 1000,
    'Tank_SuperweaponTankParadrop': 1000,
    'SuperweaponSpectreGunship': 1500, 'AirF_SuperweaponSpectreGunship': 1500,
    'SuperweaponCarpetBomb': 1500, 'AirF_SuperweaponCarpetBomb': 1500, 'SuperweaponChinaCarpetBomb': 1500,
    'Early_SuperweaponChinaCarpetBomb': 1500, 'Nuke_SuperweaponChinaCarpetBomb': 1500,
    'Nuke_SuperweaponNukeDrop': 1500,
    'SuperweaponEMPPulse': 2000,
    'SuperweaponAnthraxBomb': 2500, 'SuperweaponDaisyCutter': 2500, 'AirF_SuperweaponDaisyCutter': 2500,
    'SuperweaponMOAB': 2500,
    # campaign powers
    'SuperweaponNapalmStrike': 1500, 'SuperweaponTerrorCell': 1000, 'SuperweaponBlackMarketNuke': 2500,
}

# Campaign powers: timers like the generals' powers they sit next to (ms), private timers, shared between
# command centres.
CAMPAIGN_POWERS = {
    'SuperweaponNapalmStrike': 240000,
    'SuperweaponTerrorCell': 240000,
    'SuperweaponBlackMarketNuke': 360000,
}

SCIENCES = {
    # science: (prerequisites, display name label, description label)
    'SCIENCE_NapalmStrike': ('SCIENCE_CHINA SCIENCE_Rank5', 'SCIENCE:ZH2NapalmStrike', 'CONTROLBAR:ZH2ToolTipScienceNapalmStrike'),
    'SCIENCE_BlackMarketNuke': ('SCIENCE_GLA SCIENCE_Rank5', 'SCIENCE:ZH2BlackMarketNuke', 'CONTROLBAR:ZH2ToolTipScienceBlackMarketNuke'),
    'SCIENCE_TerrorCell': ('SCIENCE_GLA SCIENCE_Rank3', 'SCIENCE:ZH2TerrorCell', 'CONTROLBAR:ZH2ToolTipScienceTerrorCell'),
}

TARGET = 'NEED_SPECIAL_POWER_SCIENCE NEED_TARGET_POS CONTEXTMODE_COMMAND'


def button(name, fields):
    lines = ['CommandButton %s' % name] + ['  %-17s = %s' % kv for kv in fields] + ['End', '']
    return CRLF.join(lines)


NEW_BUTTONS = [
    ('Command_PurchaseScienceNapalmStrike', [('Command', 'PURCHASE_SCIENCE'), ('Science', 'SCIENCE_NapalmStrike'),
                                             ('ButtonImage', 'SNFirestorm'), ('ButtonBorderType', 'UPGRADE')]),
    ('Command_PurchaseScienceBlackMarketNuke', [('Command', 'PURCHASE_SCIENCE'), ('Science', 'SCIENCE_BlackMarketNuke'),
                                                ('ButtonImage', 'SNNukeBomb'), ('ButtonBorderType', 'UPGRADE')]),
    ('Command_PurchaseScienceTerrorCell', [('Command', 'PURCHASE_SCIENCE'), ('Science', 'SCIENCE_TerrorCell'),
                                           ('ButtonImage', 'SUTerrorist'), ('ButtonBorderType', 'UPGRADE')]),
    ('Command_BlackMarketNuke', [('Command', 'SPECIAL_POWER'), ('SpecialPower', 'SuperweaponBlackMarketNuke'),
                                 ('Options', TARGET), ('TextLabel', 'ZH2POWER:BlackMarketNuke'),
                                 ('ButtonImage', 'SNNukeBomb'), ('InvalidCursorName', 'GenericInvalid'),
                                 ('ButtonBorderType', 'ACTION'), ('DescriptLabel', 'ZH2POWER:TooltipFireBlackMarketNuke'),
                                 ('RadiusCursorType', 'NUCLEARMISSILE')]),
    ('Command_BlackMarketNukeFromShortcut', [('Command', 'SPECIAL_POWER_FROM_SHORTCUT'),
                                             ('SpecialPower', 'SuperweaponBlackMarketNuke'), ('Options', TARGET),
                                             ('TextLabel', 'ZH2POWER:BlackMarketNukeShortcut'),
                                             ('ButtonImage', 'SNNukeBomb'), ('InvalidCursorName', 'GenericInvalid'),
                                             ('DescriptLabel', 'ZH2POWER:TooltipFireBlackMarketNuke'),
                                             ('RadiusCursorType', 'NUCLEARMISSILE')]),
    ('Command_TerrorCellFromShortcut', [('Command', 'SPECIAL_POWER_FROM_SHORTCUT'),
                                        ('SpecialPower', 'SuperweaponTerrorCell'), ('Options', TARGET),
                                        ('TextLabel', 'ZH2POWER:TerrorCellShortcut'), ('ButtonImage', 'SUTerrorist'),
                                        ('InvalidCursorName', 'GenericInvalid'),
                                        ('DescriptLabel', 'ZH2POWER:TooltipFireTerrorCell'), ('RadiusCursorType', 'AMBUSH')]),
]

# Existing buttons: field changes
BUTTON_FIXES = {
    'Command_NapalmStrike': {'DescriptLabel': 'ZH2POWER:TooltipFireNapalmStrike'},
    'Command_NapalmStrikeFromShortcut': {'DescriptLabel': 'ZH2POWER:TooltipFireNapalmStrike'},
    'Command_TerrorCell': {'TextLabel': 'ZH2POWER:TerrorCell', 'ButtonImage': 'SUTerrorist',
                           'DescriptLabel': 'ZH2POWER:TooltipFireTerrorCell'},
}

CHINA = ['', 'Nuke_', 'Infa_', 'Tank_']
GLA = ['', 'Chem_', 'Demo_', 'Slth_', 'GC_Chem_', 'GC_Slth_']
CC_SLOTS_CHINA = [3, 5, 11, 2, 4, 10]
CC_SLOTS_GLA = [9, 10, 11, 2, 3]

# (command set, button, preferred slots): the button goes into the first free slot (skipped if present)
PLACEMENTS = []
for g in CHINA:
    for s in ('', 'Upgrade'):
        PLACEMENTS.append((g + 'ChinaCommandCenterCommandSet' + s, 'Command_NapalmStrike', CC_SLOTS_CHINA))
    PLACEMENTS.append((g + 'SCIENCE_CHINA_CommandSetRank8', 'Command_PurchaseScienceNapalmStrike', [1, 2, 3, 4]))
    PLACEMENTS.append((g + 'SpecialPowerShortcutChina', 'Command_NapalmStrikeFromShortcut', list(range(1, 11))))
for s in ('', 'Upgrade'):
    PLACEMENTS.append(('Boss_ChinaCommandCenterCommandSet' + s, 'Command_NapalmStrike', CC_SLOTS_CHINA))
PLACEMENTS.append(('Boss_SCIENCE_CHINA_CommandSetRank8', 'Command_PurchaseScienceNapalmStrike', [1, 2, 3, 4]))
PLACEMENTS.append(('SpecialPowerShortcutBoss', 'Command_NapalmStrikeFromShortcut', list(range(1, 11))))
for g in GLA:
    for s in ('', 'Upgrade'):
        name = g + 'GLACommandCenterCommandSet' + s
        PLACEMENTS.append((name, 'Command_BlackMarketNuke', CC_SLOTS_GLA))
        PLACEMENTS.append((name, 'Command_TerrorCell', CC_SLOTS_GLA))
    PLACEMENTS.append((g + 'SCIENCE_GLA_CommandSetRank8', 'Command_PurchaseScienceBlackMarketNuke', [1, 2, 3, 4]))
    PLACEMENTS.append((g + 'SCIENCE_GLA_CommandSetRank3', 'Command_PurchaseScienceTerrorCell', [2, 3, 13, 14, 15]))
    PLACEMENTS.append((g + 'SpecialPowerShortcutGLA', 'Command_BlackMarketNukeFromShortcut', list(range(1, 11))))
    PLACEMENTS.append((g + 'SpecialPowerShortcutGLA', 'Command_TerrorCellFromShortcut', list(range(1, 11))))
OPTIONAL_SETS = {g + 'GLACommandCenterCommandSetUpgrade' for g in GLA} | \
    {g + 'ChinaCommandCenterCommandSetUpgrade' for g in CHINA}

# Power modules added to command centres: (ini file, object, anchor power, module text)
TERROR_MODULE = ['  Behavior           = OCLSpecialPower ModuleTag_ZH2TerrorCell',
                 '    SpecialPowerTemplate = SuperweaponTerrorCell',
                 '    OCL                  = SUPERWEAPON_TerrorCell',
                 '    CreateLocation       = CREATE_AT_LOCATION',
                 '  End']
NAPALM_MODULE = ['  Behavior           = OCLSpecialPower ModuleTag_ZH2NapalmStrike',
                 '    SpecialPowerTemplate = SuperweaponNapalmStrike',
                 '    OCL                  = SUPERWEAPON_NapalmStrike',
                 '  End']
MODULES = [
    ('FactionBuilding.ini', 'GLACommandCenter', 'SuperweaponBlackMarketNuke', TERROR_MODULE),
    ('ChemicalGeneral.ini', 'Chem_GLACommandCenter', 'SuperweaponBlackMarketNuke', TERROR_MODULE),
    ('DemoGeneral.ini', 'Demo_GLACommandCenter', 'SuperweaponBlackMarketNuke', TERROR_MODULE),
    ('StealthGeneral.ini', 'Slth_GLACommandCenter', 'SuperweaponBlackMarketNuke', TERROR_MODULE),
    ('GC_Chem_GLABuildings.ini', 'GC_Chem_GLACommandCenter', 'SuperweaponBlackMarketNuke', TERROR_MODULE),
    ('GC_Slth_GLABuildings.ini', 'GC_Slth_GLACommandCenter', 'SuperweaponBlackMarketNuke', TERROR_MODULE),
    ('BossGeneral.ini', 'Boss_CommandCenter', 'SuperweaponEMPPulse', NAPALM_MODULE),
]

# Skirmish AI: an extra promotion plan per China / GLA side that takes the campaign powers
AI_SKILLSET3 = {
    'China': ['SCIENCE_NukeLauncher', 'SCIENCE_ArtilleryTraining', 'SCIENCE_ClusterMines', 'SCIENCE_ArtilleryBarrage1',
              'SCIENCE_ArtilleryBarrage2', 'SCIENCE_NapalmStrike', 'SCIENCE_EMPPulse'],
    'ChinaTankGeneral': ['SCIENCE_BattlemasterTraining', 'SCIENCE_TankParadrop1', 'SCIENCE_TankParadrop2',
                         'SCIENCE_TankParadrop3', 'SCIENCE_Frenzy1', 'SCIENCE_NapalmStrike', 'SCIENCE_EMPPulse'],
    'ChinaInfantryGeneral': ['Infa_SCIENCE_RedGuardTraining', 'Infa_SCIENCE_InfantryParadrop1',
                             'Infa_SCIENCE_InfantryParadrop2', 'Infa_SCIENCE_InfantryParadrop3',
                             'SCIENCE_ArtilleryBarrage1', 'SCIENCE_NapalmStrike', 'SCIENCE_EMPPulse'],
    'ChinaNukeGeneral': ['SCIENCE_RedGuardTraining', 'SCIENCE_ClusterMines', 'SCIENCE_ArtilleryBarrage1',
                         'SCIENCE_ArtilleryBarrage2', 'SCIENCE_ArtilleryBarrage3', 'SCIENCE_NapalmStrike',
                         'SCIENCE_EMPPulse'],
    'GLA': ['SCIENCE_ScudLauncher', 'SCIENCE_CashBounty1', 'SCIENCE_TerrorCell', 'SCIENCE_RebelAmbush1',
            'SCIENCE_BlackMarketNuke', 'SCIENCE_AnthraxBomb', 'SCIENCE_SneakAttack'],
    'GLADemolitionGeneral': ['SCIENCE_ScudLauncher', 'SCIENCE_CashBounty1', 'SCIENCE_TerrorCell',
                             'SCIENCE_RebelAmbush1', 'SCIENCE_BlackMarketNuke', 'SCIENCE_AnthraxBomb',
                             'SCIENCE_SneakAttack'],
    'GLAStealthGeneral': ['Slth_SCIENCE_GPSScrambler', 'SCIENCE_CashBounty1', 'SCIENCE_TerrorCell',
                          'SCIENCE_RebelAmbush1', 'SCIENCE_BlackMarketNuke', 'SCIENCE_AnthraxBomb',
                          'SCIENCE_SneakAttack'],
    'GLAToxinGeneral': ['SCIENCE_ScudLauncher', 'SCIENCE_CashBounty1', 'SCIENCE_TerrorCell',
                        'Chem_SCIENCE_RebelAmbush1', 'SCIENCE_BlackMarketNuke', 'SCIENCE_AnthraxBomb',
                        'SCIENCE_SneakAttack'],
}

# Skirmish AI scripts: per player list, clone the scripts of a template power for a new power
# (player script list name, template power, new power, word in the script names, new word)
AI_SCRIPT_CLONES = []
for player in ('SkirmishChina', 'SkirmishChinaTankGeneral', 'SkirmishChinaNukeGeneral', 'SkirmishChinaInfantryGeneral'):
    AI_SCRIPT_CLONES.append((player, 'SuperweaponEMPPulse', 'SuperweaponNapalmStrike', 'EMP', 'Napalm'))
for player in ('SkirmishGLA', 'SkirmishGLADemolitionGeneral', 'SkirmishGLAToxinGeneral', 'SkirmishGLAStealthGeneral'):
    AI_SCRIPT_CLONES.append((player, 'SuperweaponAnthraxBomb', 'SuperweaponBlackMarketNuke', 'Anthrax', 'Black Market Nuke'))
    AI_SCRIPT_CLONES.append((player, 'SuperweaponAnthraxBomb', 'SuperweaponTerrorCell', 'Anthrax', 'Terror Cell'))

STRINGS = {
    'GUI:ZH2NotEnoughMoneyForPower': "You don't have enough money to use that",
    'SCIENCE:ZH2NapalmStrike': 'Napalm Strike',
    'SCIENCE:ZH2BlackMarketNuke': 'Black Market Nuke',
    'SCIENCE:ZH2TerrorCell': 'Terror Cell',
    'CONTROLBAR:ZH2ToolTipScienceNapalmStrike':
        'Calls in 5 MiGs that fire napalm missiles at the target area\n\nDeploy from: Command Center',
    'CONTROLBAR:ZH2ToolTipScienceBlackMarketNuke':
        'A cargo plane drops a nuclear bomb bought on the black market\n\nDeploy from: Command Center',
    'CONTROLBAR:ZH2ToolTipScienceTerrorCell':
        '5 suicide bombers appear anywhere on the map\n\nDeploy from: Command Center',
    'ZH2POWER:BlackMarketNuke': 'Black Market &Nuke',
    'ZH2POWER:BlackMarketNukeShortcut': 'Black Market Nuke',
    'ZH2POWER:TerrorCell': 'Terror &Cell',
    'ZH2POWER:TerrorCellShortcut': 'Terror Cell',
    'ZH2POWER:TooltipFireNapalmStrike': 'Strong vs. Infantry and buildings\n\nCountdown Timer: 4:00',
    'ZH2POWER:TooltipFireBlackMarketNuke': 'Strong vs. everything\n\nCountdown Timer: 6:00',
    'ZH2POWER:TooltipFireTerrorCell': 'Strong vs. Vehicles and buildings\n\nCountdown Timer: 4:00',
}
STRINGS_RU = {
    'GUI:ZH2NotEnoughMoneyForPower': 'У вас недостаточно денег для применения этой способности',
    'SCIENCE:ZH2NapalmStrike': 'Удар напалмом',
    'SCIENCE:ZH2BlackMarketNuke': 'Ядерная бомба с чёрного рынка',
    'SCIENCE:ZH2TerrorCell': 'Террористическая группировка',
    'CONTROLBAR:ZH2ToolTipScienceNapalmStrike':
        'Вызывает 5 МиГов, которые наносят удар напалмовыми ракетами по выбранной зоне.\n\nУправление из командного центра',
    'CONTROLBAR:ZH2ToolTipScienceBlackMarketNuke':
        'Транспортный самолёт сбрасывает ядерную бомбу, купленную на чёрном рынке.\n\nУправление из командного центра',
    'CONTROLBAR:ZH2ToolTipScienceTerrorCell':
        'В любом месте карты появляются 5 террористов-смертников.\n\nУправление из командного центра',
    'ZH2POWER:BlackMarketNuke': 'Ядерная бомба с чёрного рынка [&N]',
    'ZH2POWER:BlackMarketNukeShortcut': 'Ядерная бомба с чёрного рынка',
    'ZH2POWER:TerrorCell': 'Террористическая группировка [&C]',
    'ZH2POWER:TerrorCellShortcut': 'Террористическая группировка',
    'ZH2POWER:TooltipFireNapalmStrike': 'Силён против пехоты и зданий\n\nВремя для готовности: 4:00',
    'ZH2POWER:TooltipFireBlackMarketNuke': 'Сильна против всего\n\nВремя для готовности: 6:00',
    'ZH2POWER:TooltipFireTerrorCell': 'Сильна против техники и зданий\n\nВремя для готовности: 4:00',
}


# --------------------------------------------------------------------------------------
# INI editing (flat blocks: "Keyword Name" ... "End", End matched case-insensitively)
# --------------------------------------------------------------------------------------
def block_span(lines, keyword, name):
    head = re.compile(r'^\s*%s\s+%s\s*(;.*)?$' % (re.escape(keyword), re.escape(name)), re.I)
    for i, line in enumerate(lines):
        if head.match(line):
            for j in range(i + 1, len(lines)):
                if re.match(r'^\s*end\b', lines[j], re.I):
                    return i, j
    raise SystemExit('ERROR: %s %s not found' % (keyword, name))


def set_field(lines, i, j, key, value, keep_comment=True):
    """Replace 'key = ...' inside lines[i:j], or insert it before the End line. Returns the new End index."""
    for k in range(i + 1, j):
        m = re.match(r'^(\s*)%s(\s*)=\s*([^;]*?)(\s*;.*)?$' % re.escape(key), lines[k], re.I)
        if m:
            comment = (m.group(4) or '') if keep_comment else ''
            lines[k] = '%s%s%s= %s%s' % (m.group(1), key, m.group(2), value, comment)
            return j
    lines.insert(j, '  %s = %s' % (key, value))
    return j + 1


def edit_special_powers(text):
    lines = text.split(CRLF)
    for name, cost in COSTS.items():
        i, j = block_span(lines, 'SpecialPower', name)
        if name in CAMPAIGN_POWERS:
            j = set_field(lines, i, j, 'ReloadTime', str(CAMPAIGN_POWERS[name]))
            j = set_field(lines, i, j, 'PublicTimer', 'No')
            j = set_field(lines, i, j, 'SharedSyncedTimer', 'Yes')
        set_field(lines, i, j, 'ZH2Cost', str(cost))
    return CRLF.join(lines)


def edit_sciences(text):
    lines = text.split(CRLF)
    for name, (prereq, label, desc) in SCIENCES.items():
        i, j = block_span(lines, 'Science', name)
        j = set_field(lines, i, j, 'PrerequisiteSciences', prereq)
        j = set_field(lines, i, j, 'SciencePurchasePointCost', '1', keep_comment=False)
        j = set_field(lines, i, j, 'DisplayName', label)
        set_field(lines, i, j, 'Description', desc)
    return CRLF.join(lines)


def edit_buttons(text):
    lines = text.split(CRLF)
    for name, fields in BUTTON_FIXES.items():
        i, j = block_span(lines, 'CommandButton', name)
        for k, v in fields.items():
            j = set_field(lines, i, j, k, v)
    out = CRLF.join(lines)
    if not out.endswith(CRLF):
        out += CRLF
    out += CRLF + '; ZH2: campaign powers in skirmish (PowerCost_mod)' + CRLF
    for name, fields in NEW_BUTTONS:
        out += button(name, fields) + CRLF
    return out


def edit_command_sets(text, log):
    lines = text.split(CRLF)
    for set_name, btn, slots in PLACEMENTS:
        try:
            i, j = block_span(lines, 'CommandSet', set_name)
        except SystemExit:
            if set_name in OPTIONAL_SETS:
                continue
            raise
        used = {}
        for k in range(i + 1, j):
            m = re.match(r'^\s*(\d+)\s*=\s*(\S+)', lines[k])
            if m:
                used[int(m.group(1))] = m.group(2)
        if btn in used.values():
            continue
        free = [s for s in slots if s not in used]
        if not free:
            raise SystemExit('ERROR: no free slot for %s in %s' % (btn, set_name))
        lines.insert(j, '  %d = %s  ; ZH2' % (free[0], btn))
        log.append('%-45s slot %2d  %s' % (set_name, free[0], btn))
    return CRLF.join(lines)


def add_module(text, obj, anchor, module):
    lines = text.split(CRLF)
    start = next(i for i, l in enumerate(lines) if re.match(r'^Object\s+%s\s*(;.*)?$' % re.escape(obj), l))
    end = next((i for i in range(start + 1, len(lines)) if re.match(r'^Object(Reskin)?\s', lines[i])), len(lines))
    a = next(i for i in range(start, end) if re.match(r'^\s*SpecialPowerTemplate\s*=\s*%s\b' % anchor, lines[i]))
    e = next(i for i in range(a, end) if re.match(r'^\s*End\b', lines[i], re.I))
    lines[e + 1:e + 1] = [''] + module
    return CRLF.join(lines)


def edit_ai_data(text):
    lines = text.split(CRLF)
    for side, skills in AI_SKILLSET3.items():
        i, _ = block_span(lines, 'SideInfo', side)
        # SideInfo holds SkillSet blocks; find the SideInfo's own End (indent 2)
        j = next(k for k in range(i + 1, len(lines)) if re.match(r'^  End\b', lines[k], re.I))
        if any(re.match(r'^\s*SkillSet3\b', lines[k]) for k in range(i, j)):
            raise SystemExit('ERROR: %s already has SkillSet3' % side)
        block = ['    SkillSet3  ; ZH2: campaign powers'] + ['      Science = %s' % s for s in skills] + ['    End', '']
        lines[j:j] = block
    return CRLF.join(lines)


# --------------------------------------------------------------------------------------
# Skirmish AI scripts
# --------------------------------------------------------------------------------------
def player_names(f):
    """Player names of the PlayerScriptsList lists, from the ScriptsPlayers chunk."""
    sp = next(c for c in f.chunks if c.name == 'ScriptsPlayers')
    rd = scb.Reader(sp.raw)
    has_dicts = rd.i32() if sp.version >= 2 else 0
    assert has_dicts == 0, 'ScriptsPlayers with dicts is not supported'
    return [rd.astr() for _ in range(rd.i32())]


def edit_skirmish_scripts(data, log):
    f = scb.ScbFile(data)
    names = player_names(f)
    lists = f.chunks[0].children
    for player, src, dst, word, new_word in AI_SCRIPT_CLONES:
        sl = lists[names.index(player)]
        done = False
        for parent in sl.walk():
            scripts = [c for c in parent.children if c.name == 'Script' and
                       any(prm.s == src for x in c.walk() for prm in x.params)]
            if not scripts:
                continue
            rename = {s.fields[0]: s.fields[0].replace(word, new_word) for s in scripts}
            assert all(old != new for old, new in rename.items()), rename
            clones = []
            for s in scripts:
                c = s.copy()
                c.fields[0] = rename[s.fields[0]]
                for x in c.walk():
                    for prm in x.params:
                        if prm.s == src:
                            prm.s = dst
                        elif prm.s in rename:
                            prm.s = rename[prm.s]
                clones.append(c)
            at = parent.children.index(scripts[-1]) + 1
            parent.children[at:at] = clones
            log.append('%-30s %s' % (player, ', '.join(c.fields[0] for c in clones)))
            done = True
            break
        if not done:
            raise SystemExit('ERROR: no %s scripts for %s' % (src, player))
    return f.write()


def strings_file(d):
    lines = ['; ZH 2.0 paid powers / campaign powers (UTF-8). LABEL = text, \\n is a line break.']
    lines += ['%s = %s' % (k, v.replace('\n', '\\n')) for k, v in d.items()]
    return (CRLF.join(lines) + CRLF).encode('utf-8')


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    v = Vanilla()
    ini = lambda name: v.read(p('Data', 'INI', name)).decode('latin1')
    enc = lambda text: text.encode('latin1')
    files, log = {}, []

    files[p('Data', 'INI', 'SpecialPower.ini')] = enc(edit_special_powers(ini('SpecialPower.ini')))
    files[p('Data', 'INI', 'Science.ini')] = enc(edit_sciences(ini('Science.ini')))
    files[p('Data', 'INI', 'CommandButton.ini')] = enc(edit_buttons(ini('CommandButton.ini')))
    files[p('Data', 'INI', 'CommandSet.ini')] = enc(edit_command_sets(ini('CommandSet.ini'), log))
    objects = {}
    for fname, obj, anchor, module in MODULES:
        key = p('Data', 'INI', 'Object', fname)
        objects[key] = add_module(objects.get(key) or ini(p('Object', fname)), obj, anchor, module)
        log.append('%-45s + %s' % (obj, module[1].split('=')[1].strip()))
    for key, text in objects.items():
        files[key] = enc(text)
    files[p('Data', 'INI', 'Default', 'AIData.ini')] = enc(edit_ai_data(ini(p('Default', 'AIData.ini'))))

    with open(os.path.join(GAME, 'Data', 'Scripts', 'SkirmishScripts.scb'), 'rb') as fh:
        scripts = fh.read()
    assert scb.roundtrip(scripts), 'SkirmishScripts.scb does not round-trip'
    files[p('Data', 'Scripts', 'ZH2SkirmishScripts.scb')] = edit_skirmish_scripts(scripts, log)

    strings_path = p('Data', 'English', 'Strings', 'PowerCost.txt')
    files[strings_path] = strings_file(STRINGS)
    ru_files = {strings_path: strings_file(STRINGS_RU)}

    os.makedirs(STAGING, exist_ok=True)
    os.makedirs(GENERATED, exist_ok=True)
    pack_big(files, os.path.join(STAGING, OUT_BIG))
    pack_big(ru_files, os.path.join(STAGING, RU_BIG))
    for name, data in files.items():
        with open(os.path.join(GENERATED, name.split(BS)[-1]), 'wb') as w:
            w.write(data)
    with open(os.path.join(GENERATED, 'PowerCost_ru.txt'), 'wb') as w:
        w.write(ru_files[strings_path])
    print('\n'.join(log))
    print('%s: %d files' % (OUT_BIG, len(files)))


if __name__ == '__main__':
    main()
