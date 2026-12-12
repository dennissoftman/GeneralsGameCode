r"""Build !ChallengeOps.big - Generals' Challenge "Operations" mod (data-only).

The exe (ChallengeMenu.cpp) has 12 fixed slots. Each slot = persona (player general)
+ campaign. We turn every slot into a single-battle *operation*: a chosen player
general against a chosen enemy, with a marker placed on the world map.

Engine rules this respects (see GeneralsGameCode ChallengeMenu/LoadScreen/ScoreScreen):
  * the enemy is looked up by BioName among the 12 personas -> every enemy general
    must be the player of some slot (Leang gets a hidden slot);
  * BioName/BioRank/BioStrategy/portrait-large/movies/sounds feed the load and score
    screens, so they keep the player general's real data;
  * BioBranch (bio line 3) and BioPortraitSmall are menu-only -> reused for the
    operation text and the enemy's portrait.

Usage:  python -I build.py [--stage]   (writes ..\!ChallengeOps.big and ..\!00RussianChallengeOps.big; --stage writes to .\staging instead)
"""
import os
import collections
import re
import shutil
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
from zh2paths import GAME, TOOLS  # noqa: E402  (the Zero Hour install; ZH2/tools)
OUT_BIG = os.path.join(GAME, '!ChallengeOps.big')
BS = chr(92)

# --------------------------------------------------------------------------------------
# Generals (original persona index in ChallengeMode.ini) and their challenge maps
# --------------------------------------------------------------------------------------
GEN = {
    'granger':   dict(pos=0, tmpl='FactionAmericaAirForceGeneral',    map='GC_AirGeneral'),
    'thrax':     dict(pos=1, tmpl='FactionGLAToxinGeneral',           map='GC_ChemGeneral'),
    'tao':       dict(pos=2, tmpl='FactionChinaNukeGeneral',          map='GC_NukeGeneral'),
    'alexander': dict(pos=3, tmpl='FactionAmericaSuperWeaponGeneral', map='GC_SuperWeaponsGeneral'),
    'kwai':      dict(pos=4, tmpl='FactionChinaTankGeneral',          map='GC_TankGeneral'),
    'townes':    dict(pos=5, tmpl='FactionAmericaLaserGeneral',       map='GC_LaserGeneral'),
    'kassad':    dict(pos=6, tmpl='FactionGLAStealthGeneral',         map='GC_Stealth'),
    'fai':       dict(pos=7, tmpl='FactionChinaInfantryGeneral',      map=None),
    'juhziz':    dict(pos=8, tmpl='FactionGLADemolitionGeneral',      map='GC_DemolitionGeneral'),  # shipped, unused by retail ladders
    'leang':     dict(pos=9, tmpl='FactionBossGeneral',               map='GC_ChinaBoss'),
}

# --------------------------------------------------------------------------------------
# Operations: (player, enemy, marker centre x,y on the 800x600 world map, operation text)
# --------------------------------------------------------------------------------------
OPS = [
    # Middle East - USA vs GLA
    ('granger',   'kassad',    522, 198, 'DESERT VIPER  -  Iraq  -  vs Gen. Kassad'),
    ('townes',    'juhziz',    528, 245, 'BURNING SANDS  -  Arabia  -  vs Gen. Juhziz'),
    ('thrax',     'alexander', 482, 225, 'BLACK RAIN  -  Sinai  -  vs Gen. Alexander'),
    ('juhziz',    'granger',   566, 222, 'OIL FIRE  -  Kuwait  -  vs Gen. Granger'),
    # Central Asia - China vs GLA
    ('kwai',      'thrax',     585, 168, 'STEPPE THUNDER  -  Kazakhstan  -  vs Dr. Thrax'),
    ('fai',       'kassad',    605, 210, 'MOUNTAIN SWEEP  -  Afghanistan  -  vs Gen. Kassad'),
    ('kassad',    'kwai',      632, 175, 'SILK ROAD AMBUSH  -  Xinjiang  -  vs Gen. Kwai'),
    # East Asia - USA vs China
    ('granger',   'tao',       730, 190, 'SILENT SKY  -  Korea  -  vs Gen. Tao'),
    ('tao',       'townes',    738, 232, 'RISING TIDE  -  Okinawa  -  vs Gen. Townes'),
    ('townes',    'kwai',      680, 262, 'MONSOON  -  Vietnam  -  vs Gen. Kwai'),
    ('alexander', 'leang',     690, 195, "DRAGON'S GATE  -  Beijing  -  vs Gen. Leang"),
]
HIDDEN_SLOT = ('leang', 300, 560)   # slot 11: enemy-only persona, never shown

STRINGS = {
    'OPS:Title': 'SPEC OPS',
    'OPS:Briefing': 'TOUR BRIEFING',
    'OPS:LabelOperation': 'Mission:',
    'OPS:LabelCommander': 'General:',
    'OPS:LabelTarget': 'TARGET',
    'OPS:Hint': 'Nation Tour: 3 generals = 3 lives. Beat every target, then Gen. Leang.',
    'OPS:TheaterME': 'MIDDLE EAST',
    'OPS:TheaterMEvs': 'USA vs GLA',
    'OPS:TheaterCA': 'CENTRAL ASIA',
    'OPS:TheaterCAvs': 'CHINA vs GLA',
    'OPS:TheaterEA': 'EAST ASIA',
    'OPS:TheaterEAvs': 'USA vs CHINA',
    'OPS:GameSpeed': 'Speed:',
    'OPS:CompletedOn': 'Completed:',
}
for i, op in enumerate(OPS):
    STRINGS['OPS:Op%02d' % i] = op[4]

# Russian overlay. Names follow the installed Russian pack (00RussianZH.big):
# Алексис, Линг, Джазиз, Тоунс, МАО; operations quoted «...» like its campaign intros.
STRINGS_RU = {
    'OPS:Title': 'СПЕЦЗАДАНИЯ',
    'OPS:Briefing': 'СВОДКА ПОХОДА',
    'OPS:LabelOperation': 'Задание:',
    'OPS:LabelCommander': 'Командир:',
    'OPS:LabelTarget': 'ЦЕЛЬ',
    'OPS:Hint': 'Поход: 3 генерала = 3 жизни. Разбейте все цели, затем ген. Линга.',
    'OPS:TheaterME': 'БЛИЖНИЙ ВОСТОК',
    'OPS:TheaterMEvs': 'США против МАО',
    'OPS:TheaterCA': 'СРЕДНЯЯ АЗИЯ',
    'OPS:TheaterCAvs': 'КИТАЙ против МАО',
    'OPS:TheaterEA': 'ВОСТОЧНАЯ АЗИЯ',
    'OPS:TheaterEAvs': 'США против КИТАЯ',
    'OPS:GameSpeed': 'Скорость:',
    'OPS:CompletedOn': 'Пройдено:',
    'OPS:Op00': '«Пустынная гадюка» — Ирак — против Кассада',
    'OPS:Op01': '«Горящие пески» — Аравия — против ген. Джазиза',
    'OPS:Op02': '«Чёрный дождь» — Синай — против ген. Алексис',
    'OPS:Op03': '«Нефтяной пожар» — Кувейт — против ген. Грейнджера',
    'OPS:Op04': '«Гром в степи» — Казахстан — против д-ра Тракса',
    'OPS:Op05': '«Горная зачистка» — Афганистан — против Кассада',
    'OPS:Op06': '«Шёлковый путь» — Синьцзян — против ген. Квая',
    'OPS:Op07': '«Безмолвное небо» — Корея — против ген. Тао',
    'OPS:Op08': '«Прилив» — Окинава — против ген. Тоунса',
    'OPS:Op09': '«Муссон» — Вьетнам — против ген. Квая',
    'OPS:Op10': '«Врата дракона» — Пекин — против ген. Линг',
}
assert set(STRINGS_RU) == set(STRINGS), set(STRINGS) ^ set(STRINGS_RU)

# Nation Tour (engine-patched exe). Status line: ~34 chars, bio rows: ~50 chars.
TOUR_STRINGS = {
    'TOUR:ButtonTour': 'NATION TOUR',
    'TOUR:ButtonOps': 'OPERATIONS',
    'TOUR:Abandon': 'ABANDON',
    'TOUR:Confirm': 'SURE?',
    'TOUR:NewTour': 'NEW TOUR',
    'TOUR:Reset': 'RESET PROGRESS',
    'TOUR:ResetConfirm': 'RESET ALL?',
    'OPS:BackToMap': 'BACK TO MAP',
    'TOUR:Nation0': 'USA',
    'TOUR:Nation1': 'China',
    'TOUR:Nation2': 'GLA',
    'TOUR:Title': 'NATION TOUR',
    'TOUR:PickNation': 'Pick a nation on the map',
    'TOUR:Rules': '3 generals = 3 lives. A loser is out. Each battle: pick 1 of 2.',
    'TOUR:CounterLine': 'Counter: %ls - %ls',
    'TOUR:SpoilsTitle': 'SPOILS OF WAR',
    'TOUR:SpoilsPick': 'Victory! Pick a reward (every 2: enemies +1 trait):',
    'TOUR:TraitsLine': 'Enemy: %ls',
    'TOUR:Trait_WARCHEST': '+$%d',
    'TOUR:Trait_VETERANS': 'Veterans',
    'TOUR:Trait_FORTIFIED': 'buildings +50%',
    'TOUR:Trait_HARDENED': 'units +25%',
    'TOUR:Spoil_MONEY': '+$%d CASH',
    'TOUR:Spoil_VETERANS': 'VETERANS',
    'TOUR:Spoil_POINTS': '+1 GENERAL POINT',
    'TOUR:Spoil_REVIVE': 'REVIVE GENERAL',
    'TOUR:SpoilDesc_MONEY': '+$%d at the start of every battle',
    'TOUR:SpoilDesc_VETERANS': 'Starting units begin as Veterans',
    'TOUR:SpoilDesc_POINTS': '+1 general point in every battle',
    'TOUR:SpoilDesc_REVIVE': '%ls returns to the roster',
    'TOUR:SpoilsSummary': 'Spoils: %ls',
    'TOUR:SpoilsVeterans': 'Veterans',
    'TOUR:SpoilsPoints': '+%d general points',
    'TOUR:Strength_GRANGER': 'air power',
    'TOUR:Strength_TOWNES': 'laser precision',
    'TOUR:Strength_ALEXANDER': 'fortified defense',
    'TOUR:Strength_TAO': 'nuclear firepower',
    'TOUR:Strength_KWAI': 'heavy armor',
    'TOUR:Strength_FAI': 'infantry swarms',
    'TOUR:Strength_THRAX': 'toxins',
    'TOUR:Strength_KASSAD': 'stealth ambushes',
    'TOUR:Strength_JUHZIZ': 'demolitions',
    'TOUR:NationTitle': '%ls tour',
    'TOUR:Targets': 'Targets: %d, then Gen. Leang in Beijing',
    'TOUR:NationLine': '%ls tour: %d targets, then Gen. Leang',
    'TOUR:Status': '%ls: lives %d/3, targets %d',
    'TOUR:MarkLost': ' (lost)',
    'TOUR:MarkResting': ' (resting)',
    'TOUR:PickTarget': 'Pick a target on the map, then 1 of the 2 generals offered.',
    'TOUR:Finished': 'Press NEW TOUR to start again.',
    'TOUR:VsLine': '%ls  -  vs %ls',
    'TOUR:Beaten': 'Defeated',
    'TOUR:Locked': 'Finale: beat all targets first',
    'TOUR:PickGeneral': 'Pick your general, bottom left',
    'TOUR:Won': 'TOUR COMPLETE!',
    'TOUR:Lost': 'TOUR FAILED',
}
TOUR_STRINGS_RU = {
    'TOUR:ButtonTour': 'ПОХОД',
    'TOUR:ButtonOps': 'ОПЕРАЦИИ',
    'TOUR:Abandon': 'ПРЕРВАТЬ',
    'TOUR:Confirm': 'ТОЧНО?',
    'TOUR:NewTour': 'НОВЫЙ ПОХОД',
    'TOUR:Reset': 'СБРОС',
    'TOUR:ResetConfirm': 'СБРОСИТЬ ВСЁ?',
    'OPS:BackToMap': 'К КАРТЕ',
    'TOUR:Nation0': 'США',
    'TOUR:Nation1': 'Китай',
    'TOUR:Nation2': 'МАО',
    'TOUR:Title': 'ПОХОД',
    'TOUR:PickNation': 'Выберите страну на карте',
    'TOUR:Rules': '3 жизни. Проигравший выбывает. На бой - 1 из 2.',
    'TOUR:CounterLine': 'Контрвыбор: %ls - %ls',
    'TOUR:SpoilsTitle': 'ТРОФЕИ',
    'TOUR:SpoilsPick': 'Победа! Награда (каждые 2: враги +1 усиление):',
    'TOUR:TraitsLine': 'Враг: %ls',
    'TOUR:Trait_WARCHEST': '+$%d',
    'TOUR:Trait_VETERANS': 'ветераны',
    'TOUR:Trait_FORTIFIED': 'здания +50%',
    'TOUR:Trait_HARDENED': 'войска +25%',
    'TOUR:Spoil_MONEY': '+$%d В КАЗНУ',
    'TOUR:Spoil_VETERANS': 'ВЕТЕРАНЫ',
    'TOUR:Spoil_POINTS': '+1 ОЧКО ГЕНЕРАЛА',
    'TOUR:Spoil_REVIVE': 'ВЕРНУТЬ ГЕНЕРАЛА',
    'TOUR:SpoilDesc_MONEY': '+$%d в начале каждого боя',
    'TOUR:SpoilDesc_VETERANS': 'Стартовые войска - ветераны',
    'TOUR:SpoilDesc_POINTS': '+1 очко генерала в каждом бою',
    'TOUR:SpoilDesc_REVIVE': '%ls возвращается в строй',
    'TOUR:SpoilsSummary': 'Трофеи: %ls',
    'TOUR:SpoilsVeterans': 'ветераны',
    'TOUR:SpoilsPoints': '+%d очк. генерала',
    'TOUR:Strength_GRANGER': 'авиация',
    'TOUR:Strength_TOWNES': 'лазерная точность',
    'TOUR:Strength_ALEXANDER': 'укрепления',
    'TOUR:Strength_TAO': 'ядерная мощь',
    'TOUR:Strength_KWAI': 'тяжёлая броня',
    'TOUR:Strength_FAI': 'пехотные массы',
    'TOUR:Strength_THRAX': 'токсины',
    'TOUR:Strength_KASSAD': 'засады из невидимости',
    'TOUR:Strength_JUHZIZ': 'подрывное дело',
    'TOUR:NationTitle': 'Поход: %ls',
    'TOUR:Targets': 'Целей: %d, затем ген. Линг в Пекине',
    'TOUR:NationLine': 'Поход за %ls: целей %d, затем ген. Линг',
    'TOUR:Status': '%ls: жизни %d/3, целей %d',
    'TOUR:MarkLost': ' (выбыл)',
    'TOUR:MarkResting': ' (отдыхает)',
    'TOUR:PickTarget': 'Выберите цель, затем одного из двух генералов.',
    'TOUR:Finished': 'Нажмите НОВЫЙ ПОХОД, чтобы начать заново.',
    'TOUR:VsLine': '%ls  —  враг: %ls',
    'TOUR:Beaten': 'Разбит',
    'TOUR:Locked': 'Финал: сначала все цели',
    'TOUR:PickGeneral': 'Выберите генерала слева внизу',
    'TOUR:Won': 'ПОХОД ЗАВЕРШЁН!',
    'TOUR:Lost': 'ПОХОД ПРОВАЛЕН',
}
assert set(TOUR_STRINGS_RU) == set(TOUR_STRINGS), set(TOUR_STRINGS) ^ set(TOUR_STRINGS_RU)
STRINGS.update(TOUR_STRINGS)
STRINGS_RU.update(TOUR_STRINGS_RU)

# Nation Tour layout
MODE_RECT = (224, 505, 376, 541)        # OPERATIONS / NATION TOUR toggle, between speed and play
ABANDON_RECT = MODE_RECT               # bottom bar, between speed and play
RESET_RECT = (560, 46, 748, 76)        # top right, next to the title: clears all Spec Ops progress
SPOIL_RECTS = ((224, 505, 394, 541), (400, 505, 570, 541))   # spoils of war: the two rewards, over ABANDON and PLAY
ROSTER_RECTS = [(49, 457, 88, 491), (99, 457, 138, 491), (149, 457, 189, 491)]   # over the USA/China/GLA emblems

# Typo fixes for the installed Russian pack (00RussianZH.big), applied to the overlay's copy.
# (label, wrong text, correct text). Each must match exactly once or the build fails.
RU_FIXES = [
    ('GUI:SuperweaponParticleUplinkCannon', 'Малекулярная', 'Молекулярная'),
    ('TOOLTIP:SuperWeapons', 'Супер оружие. Малекулярная', 'Супероружие. Молекулярная'),
    ('GUI:BioDefeatedEntry_Pos3', 'супер оружие', 'супероружие'),
    ('GUI:BioVictoriousEntry_Pos3', 'супер оружия', 'супероружия'),
    ('GUI:BioFeatures_Pos3', 'стрежнями', 'стержнями'),
    ('HELP:KingRaptor-01', 'белее', 'более'),
    ('ACADEMY:UseSecondaryIncomeMethods', 'мнабжения', 'снабжения'),
    ('ACADEMY:UseSecondaryIncomeMethods', 'будите', 'будете'),
    ('ACADEMY:UseSelectionHotkeys', 'будите', 'будете'),
    ('ACADEMY:UseSelectionHotkeys', 'на экрана', 'на экране'),
    ('CONTROLBAR:ToolTipUSABuildComanche', 'противо воздушнойобороны', 'противовоздушной обороны'),
    ('CONTROLBAR:TooltipUSAUpgradeAdvancedTraining', 'получаю ', 'получают '),
    ('CONTROLBAR:NeutronMissileShortcut', 'чдерной', 'ядерной'),
    ('CONTROLBAR:Infa_ToolTipChinaBuildTroopCrawler', 'аиации', 'авиации'),
    ('CONTROLBAR:AirF_ToolTipUSAScienceCarpetBomb', 'бомбардировщиу', 'бомбардировщику'),
    ('TOOLTIP:UseStats', 'Влючить', 'Включить'),
    ('CONTROLBAR:ToolTipUSAScienceSpyDrone', 'вппараты', 'аппараты'),
    ('CONTROLBAR:ToolTipGLABuildSaboteur', 'вражиские', 'вражеские'),
    ('CONTROLBAR:TooltipFrenzy', 'Врямя', 'Время'),
    ('MAP:GLA06Only4Bunkers', 'задение', 'задание'),
    ('MAP:MD-USA06Objective15', 'Защищите', 'Защитите'),
    ('GUI:BioFeatures_Pos6', 'маскеровочная', 'маскировочная'),
    ('HELP:FortifiedBunkers-01', 'мощьной', 'мощной'),
    ('TOOLTIP:BioStrategyLong_Pos3', 'орежие', 'оружие'),
    ('CONTROLBAR:OptionsDescription', 'Отрыть', 'Открыть'),
    ('WOL:BadMatchParams', 'параметны', 'параметры'),
    ('GUI:SuperweaponParadropAmerica', 'Парашутный', 'Парашютный'),
    ('CONTROLBAR:ToolTipGLAScienceSCUDLauncher', 'продавеца', 'продавца'),
    ('CONTROLBAR:ToolTipGLaScienceMarauderTank', 'продавеца', 'продавца'),
    ('CONTROLBAR:ToolTipGLABuildPalace', 'Произведство', 'Производство'),
    ('CONTROLBAR:Infa_ToolTipChinaScienceRedGuardTraining', 'пулёмётчики', 'пулемётчики'),
    ('CONTROLBAR:AirF_ToolTipUSABuildAurora', 'Силбна', 'Сильна'),
    ('TOOLTIP:BioStrategyLong_Pos5', 'скоих', 'своих'),
    ('MAP:Intro_MO_2b', 'ВХОДЯЩИЕ СОБЩЕНИЕ', 'ВХОДЯЩЕЕ СООБЩЕНИЕ'),
    ('CREDITS:SpecialThanxKeyMessage1', 'благодарнясть', 'благодарность'),
]
# Labels the game uses that the Russian pack lacks (would show as MISSING:...)
# "Generals' Challenge" renamed to Spec Ops everywhere the menus show it (whole strings replaced).
RENAME_EN = {
    'GUI:Generals_Challenge': 'SPEC OPS',
    'GUI:Generals_Challenge_Title': 'Spec Ops',
    'TOOLTIP:ChallengeButton': 'Spec Ops: single battles picked on the world map',
    'TOOLTIP:BattleHonorCampaignChallenge': 'Spec Ops Honor \n Complete a Spec Ops operation to earn this honor \n'
                                            ' Complete one on Hard difficulty to earn the highest honor',
    'TOOLTIP:BattleHonorCampaignChallengeDisabled': 'Spec Ops Honor \n Complete a Spec Ops operation to earn this honor \n'
                                                    ' Complete one on Hard difficulty to earn the highest honor',
}
RENAME_RU = {
    'GUI:Generals_Challenge': 'СПЕЦЗАДАНИЯ',
    'GUI:Generals_Challenge_Title': 'Спецзадания',
    'TOOLTIP:ChallengeButton': 'Спецзадания: отдельные бои на карте мира',
    'TOOLTIP:BattleHonorCampaignChallenge': 'Медаль спецзаданий \n Выполните спецзадание, чтобы получить эту медаль \n'
                                            ' Выполните его на невыносимой сложности, чтобы получить высшую награду',
    'TOOLTIP:BattleHonorCampaignChallengeDisabled': 'Медаль спецзаданий \n Выполните спецзадание, чтобы получить эту медаль \n'
                                                    ' Выполните его на невыносимой сложности, чтобы получить высшую награду',
}

# General names in the faction lists (skirmish, score screen): spec + name, no country.
# Base factions (USA, China, GLA) keep their names. Russian names follow the Russian pack's bios,
# except Alexander (the pack has «Алексис»), which the user asked to fix.
SIDE_NAMES_EN = {
    'SIDE:AmericaSuperWeaponGeneral': 'Super Weapon General Alexander',
    'SIDE:AmericaLaserGeneral': 'Laser General Townes',
    'SIDE:AmericaAirForceGeneral': 'Air Force General Granger',
    'SIDE:ChinaTankGeneral': 'Tank General Kwai',
    'SIDE:ChinaInfantryGeneral': 'Infantry General Fai',
    'SIDE:ChinaNukeGeneral': 'Nuke General Tao',
    'SIDE:GLAToxinGeneral': 'Toxin General Thrax',
    'SIDE:GLADemolitionGeneral': 'Demolition General Juhziz',
    'SIDE:GLAStealthGeneral': 'Stealth General Kassad',
    'SIDE:Boss': 'Boss General Leang',
}
SIDE_NAMES_RU = {
    'SIDE:AmericaSuperWeaponGeneral': 'Генерал Супероружия Александр',
    'SIDE:AmericaLaserGeneral': 'Лазерный генерал Тоунс',
    'SIDE:AmericaAirForceGeneral': 'Авиационный генерал Грейнджер',
    'SIDE:ChinaTankGeneral': 'Танковый генерал Квай',
    'SIDE:ChinaInfantryGeneral': 'Пехотный генерал Фай',
    'SIDE:ChinaNukeGeneral': 'Ядерный генерал Тао',
    'SIDE:GLAToxinGeneral': 'Химический генерал Тракс',
    'SIDE:GLADemolitionGeneral': 'Подрывной генерал Джазиз',
    'SIDE:GLAStealthGeneral': 'Скрытный генерал Кассад',
    'SIDE:Boss': 'Главный генерал Линг',
}
RENAME_EN.update(SIDE_NAMES_EN)
RENAME_RU.update(SIDE_NAMES_RU)

RU_ADD = {
    'GUI:ControlBarBack': 'НАЗАД',
}

RU_BIG_NAME = '!00RussianChallengeOps.big'   # sorts before !ChallengeOps.big -> its CSF wins
EN_CSF_SOURCE = 'EnglishZH.big'
RU_CSF_SOURCE = '00RussianZH.big'

# Fonts come from header templates: the game scales those with the screen resolution, but not
# explicit FONT entries in a .wnd (those stay at their point size and look tiny at 4K).
HEADER_TEMPLATES = {   # name: (font, point, bold); added next to the stock HeaderTemplate.ini
    'OpsRegion': ('Generals', 16, False),
    'OpsMatchup': ('Arial', 12, True),
    'OpsLabel': ('Arial', 10, True),
    'OpsHint': ('Arial', 10, False),
}
HEADER_TEMPLATE_FILE = BS.join(['Data', 'English', 'HeaderTemplate', 'ChallengeOps.ini'])


def build_header_templates():
    out = ['; ChallengeOps: fonts for the operations screen (scaled with resolution by the game)']
    for name, (font, point, bold) in HEADER_TEMPLATES.items():
        out += ['HeaderTemplate %s' % name, '  Font = "%s"' % font, '  Point = %d' % point,
                '  Bold = %s' % ('Yes' if bold else 'No'), 'End', '']
    return '\r\n'.join(out)


# label rectangles (x1,y1,x2,y2), text label - wide enough for the Russian text
SHOW_THEATER_LABELS = False   # the tour-only menu has no fixed operations
THEATER_LABELS = [   # big region name in the Generals title font, matchup line below it
    ((350, 268, 560, 291), 'OPS:TheaterME',   'OpsRegion'),
    ((350, 291, 560, 310), 'OPS:TheaterMEvs', 'OpsMatchup'),
    ((560, 103, 760, 126), 'OPS:TheaterCA',   'OpsRegion'),
    ((560, 126, 760, 145), 'OPS:TheaterCAvs', 'OpsMatchup'),
    ((556, 314, 760, 337), 'OPS:TheaterEA',   'OpsRegion'),
    ((556, 337, 760, 356), 'OPS:TheaterEAvs', 'OpsMatchup'),
]

# engine-patched exe only (challenge-ops branch); the stock exe ignores these windows
SPEED_RECT = (46, 505, 218, 541)        # game speed button, cycles 1.0x/1.3x/1.5x/2.0x
HINT_RECT = (46, 545, 748, 561)         # strip under the buttons
COMPLETED_RECT = (400, 384, 640, 401)   # bio header row, between BRIEFING and TARGET
BRIEFING_RECT = (204, 383, 400, 404)


MARKER_R = 10   # medallion half-size in 800x600 layout units (the patched exe scales it with the screen)


def badge_rect(x, y):
    # completion chevron (60x48 art -> 14x11) on the medallion's lower edge, like unit veterancy
    return (x - 7, y + 3, x + 7, y + 14)


def set_first_rect(block, rect):
    return re.sub(r'UPPERLEFT: \d+ \d+,(\s*)BOTTOMRIGHT: \d+ \d+',
                  lambda m: 'UPPERLEFT: %d %d,%sBOTTOMRIGHT: %d %d' % (rect[0], rect[1], m.group(1), rect[2], rect[3]),
                  block, count=1)


def child_block(wnd, name, indent):
    # (start, end) of the CHILD..END block holding NAME = "<name>" at the given END indent
    i = wnd.index('NAME = "%s";' % name)
    st = wnd.rindex('CHILD', 0, i)
    end_tok = '\n' + ' ' * indent + 'END'
    en = wnd.index(end_tok, i) + len(end_tok)
    return st, en


# --------------------------------------------------------------------------------------
# BIG helpers
# --------------------------------------------------------------------------------------
def big_index(path):
    with open(path, 'rb') as f:
        hdr = f.read(16)
        if hdr[:4] != b'BIGF' and hdr[:4] != b'BIG4':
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


def game_bigs():
    """BIGs in the order the engine searches them (std::set<AsciiString>: strcmp order)."""
    # our own output and every other ZH2 mod archive: read vanilla sources only
    ours = {os.path.basename(OUT_BIG).lower(), RU_BIG_NAME.lower()} | {'!zh2.big', '!00russianzh2.big', '!challengeops.big', '!00russianchallengeops.big', '!campaignhub.big', '!00russiancampaignhub.big'}
    names = [n for n in os.listdir(GAME) if n.lower().endswith('.big') and n.lower() not in ours]
    return [os.path.join(GAME, n) for n in sorted(names, key=lambda s: s.encode('latin1'))]


def read_from_game(inner, only=None):
    for big in game_bigs():
        if only and os.path.basename(big).lower() != only.lower():
            continue
        for name, off, size in big_index(big):
            if name.lower() == inner.lower():
                with open(big, 'rb') as f:
                    f.seek(off)
                    return f.read(size), os.path.basename(big)
    raise FileNotFoundError(inner)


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
# CSF
# --------------------------------------------------------------------------------------
def csf_patch(csf, fixes):
    """Replace text inside existing strings. fixes: [(label, old, new)]; each must hit exactly once."""
    hdr, p = csf[:24], 24
    nlabels = struct.unpack('<I', csf[8:12])[0]
    todo = collections.defaultdict(list)
    for lab, old, new in fixes:
        todo[lab.lower()].append((old, new))
    out = bytearray(hdr)
    done = collections.Counter()
    for _ in range(nlabels):
        cnt, ln = struct.unpack('<II', csf[p + 4:p + 12])
        lab = csf[p + 12:p + 12 + ln].decode('latin1')
        out += csf[p:p + 12 + ln]
        p += 12 + ln
        for _ in range(cnt):
            tag = csf[p:p + 4]
            sl = struct.unpack('<I', csf[p + 4:p + 8])[0]
            raw = csf[p + 8:p + 8 + sl * 2]
            p += 8 + sl * 2
            extra = b''
            if tag == b'WRTS':
                el = struct.unpack('<I', csf[p:p + 4])[0]
                extra = csf[p:p + 4 + el]
                p += 4 + el
            text = bytes((~b) & 0xFF for b in raw).decode('utf-16-le')
            for old, new in todo.get(lab.lower(), []):
                n = text.count(old)
                if n != 1:
                    raise ValueError('%s: %r found %d times' % (lab, old, n))
                text = text.replace(old, new)
                done[(lab.lower(), old)] += 1
            enc = bytes((~b) & 0xFF for b in text.encode('utf-16-le'))
            out += tag + struct.pack('<I', len(text)) + enc + extra
    missing = [(l, o) for l, o, _n in fixes if done[(l.lower(), o)] == 0]
    if missing:
        raise ValueError('fixes not applied: %s' % missing)
    return bytes(out)


def csf_replace(csf, strings):
    """Replace the whole text of existing labels. strings: {label: text}; every label must exist."""
    want = {k.lower(): v for k, v in strings.items()}
    hit = set()
    hdr, p = csf[:24], 24
    nlabels = struct.unpack('<I', csf[8:12])[0]
    out = bytearray(hdr)
    for _ in range(nlabels):
        cnt, ln = struct.unpack('<II', csf[p + 4:p + 12])
        lab = csf[p + 12:p + 12 + ln].decode('latin1')
        out += csf[p:p + 12 + ln]
        p += 12 + ln
        for _ in range(cnt):
            tag = csf[p:p + 4]
            sl = struct.unpack('<I', csf[p + 4:p + 8])[0]
            raw = csf[p + 8:p + 8 + sl * 2]
            p += 8 + sl * 2
            extra = b''
            if tag == b'WRTS':
                el = struct.unpack('<I', csf[p:p + 4])[0]
                extra = csf[p:p + 4 + el]
                p += 4 + el
            if lab.lower() in want:
                hit.add(lab.lower())
                text = want[lab.lower()]
                raw = bytes((~b) & 0xFF for b in text.encode('utf-16-le'))
                sl = len(text)
            out += tag + struct.pack('<I', sl) + raw + extra
    missing = set(want) - hit
    if missing:
        raise ValueError('labels not found: %s' % sorted(missing))
    return bytes(out)


def csf_add(csf, strings):
    if csf[:4] != b' FSC':
        raise ValueError('not a CSF file')
    version, nlabels, nstrings, reserved, lang = struct.unpack('<5I', csf[4:24])
    # collect existing labels so we never duplicate
    existing, p = set(), 24
    for _ in range(nlabels):
        assert csf[p:p + 4] == b' LBL', 'bad CSF label at %d' % p
        cnt, ln = struct.unpack('<II', csf[p + 4:p + 12])
        existing.add(csf[p + 12:p + 12 + ln].decode('latin1').lower())
        p += 12 + ln
        for _ in range(cnt):
            tag = csf[p:p + 4]
            sl = struct.unpack('<I', csf[p + 4:p + 8])[0]
            p += 8 + sl * 2
            if tag == b'WRTS':
                el = struct.unpack('<I', csf[p:p + 4])[0]
                p += 4 + el
    body = csf[24:p]
    add = b''
    added = 0
    for label, text in strings.items():
        if label.lower() in existing:
            continue
        lb = label.encode('latin1')
        enc = bytes((~b) & 0xFF for b in text.encode('utf-16-le'))
        add += b' LBL' + struct.pack('<II', 1, len(lb)) + lb
        add += b' RTS' + struct.pack('<I', len(text)) + enc
        added += 1
    hdr = b' FSC' + struct.pack('<5I', version, nlabels + added, nstrings + added, reserved, lang)
    return hdr + body + add


# --------------------------------------------------------------------------------------
# ChallengeMode.ini
# --------------------------------------------------------------------------------------
def parse_personas(text):
    personas = {}
    cur = None
    for line in text.splitlines():
        s = line.split(';', 1)[0].strip()
        m = re.match(r'GeneralPersona(\d+)$', s)
        if m:
            cur = int(m.group(1))
            personas[cur] = []
            continue
        if cur is not None:
            if s.upper() == 'END':
                cur = None
            elif '=' in s:
                k, v = s.split('=', 1)
                personas[cur].append((k.strip(), v.strip()))
    return personas


def persona_block(idx, fields, overrides):
    out = ['  GeneralPersona%d' % idx]
    seen = set()
    for k, v in fields:
        if k in overrides:
            v = overrides[k]
        seen.add(k)
        out.append('    %s = %s' % (k, v))
    for k, v in overrides.items():
        if k not in seen:
            out.append('    %s = %s' % (k, v))
    out.append('  END')
    return '\n'.join(out)


def build_challenge_ini(orig):
    personas = parse_personas(orig)
    blocks = []
    for i, (player, enemy, x, y, text) in enumerate(OPS):
        pf = personas[GEN[player]['pos']]
        ef = dict(personas[GEN[enemy]['pos']])
        blocks.append(persona_block(i, pf, {
            'StartsEnabled': 'yes',
            'Campaign': 'OPS_%02d' % i,
            'BioBranchString': 'OPS:Op%02d' % i,
            'BioPortraitSmall': ef['BioPortraitSmall'],
        }))
    hid = HIDDEN_SLOT[0]
    blocks.append(persona_block(len(OPS), personas[GEN[hid]['pos']], {
        'StartsEnabled': 'no',
        'Campaign': 'unimplemented',
    }))
    assert len(blocks) == 12
    head = ('; Generals\' Challenge - Operations mod. Generated by ZH2\\tools\\ChallengeOps_mod\\build.py\n'
            '; Each slot is one operation: player general (all persona data) vs enemy\n'
            '; (BioPortraitSmall + BioBranchString + campaign OPS_nn).\n\n')
    return head + 'ChallengeGenerals\n' + '\n'.join(blocks) + '\nEND\n'


def validate():
    players = {p for p, *_ in OPS} | {HIDDEN_SLOT[0]}
    for p, e, x, y, t in OPS:
        assert p != e, (p, e)
        assert GEN[e]['map'], 'enemy %s has no challenge map' % e
        assert e in players, 'enemy %s must be the player of some slot' % e
    pts = [(x, y) for _, _, x, y, _ in OPS]
    for i, a in enumerate(pts):
        for b in pts[i + 1:]:
            d = ((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2) ** 0.5
            assert d >= 40, 'markers overlap: %s %s' % (a, b)


# --------------------------------------------------------------------------------------
# Campaign.ini (original kept, operations appended)
# --------------------------------------------------------------------------------------
def build_campaign_ini(orig):
    out = [orig.rstrip('\r\n'), '', '', '; ---- Generals\' Challenge - Operations mod ----']
    for i, (player, enemy, *_r) in enumerate(OPS):
        out += [
            'Campaign OPS_%02d' % i,
            '  CampaignNameLabel OPS:Op%02d' % i,
            '  FirstMission Mission01',
            '  IsChallengeCampaign yes',
            '  PlayerFaction %s' % GEN[player]['tmpl'],
            '  Mission Mission01',
            '    Map Maps\\%s\\%s.map' % (GEN[enemy]['map'], GEN[enemy]['map']),
            '    GeneralName GUI:BioNameEntry_Pos%d' % GEN[enemy]['pos'],
            '    IntroMovie GeneralsChallengeBackground',
            '  END',
            'END',
            '',
        ]
    # Nation Tour battles: the engine picks the player template, the campaign only fixes map + enemy
    out.append("; ---- Nation Tour: TOUR_<general> = a battle against that general ----")
    for key, g in GEN.items():
        if not g['map']:
            continue
        out += [
            'Campaign TOUR_%s' % key.upper(),
            '  CampaignNameLabel GUI:BioNameEntry_Pos%d' % g['pos'],
            '  FirstMission Mission01',
            '  IsChallengeCampaign yes',
            '  PlayerFaction %s' % g['tmpl'],
            '  Mission Mission01',
            '    Map Maps\\%s\\%s.map' % (g['map'], g['map']),
            '    GeneralName GUI:BioNameEntry_Pos%d' % g['pos'],
            '    IntroMovie GeneralsChallengeBackground',
            '  END',
            'END',
            '',
        ]
    return '\r\n'.join(out) + '\r\n'


# --------------------------------------------------------------------------------------
# ChallengeMenu.wnd
# --------------------------------------------------------------------------------------
def set_rect(wnd, name, x1, y1, x2, y2):
    pat = re.compile(r'(SCREENRECT = UPPERLEFT: )\d+ \d+(,\s*BOTTOMRIGHT: )\d+ \d+(,\s*CREATIONRESOLUTION: 800 600;\s*NAME = "%s";)'
                     % re.escape(name))
    new, n = pat.subn(lambda m: '%s%d %d%s%d %d%s' % (m.group(1), x1, y1, m.group(2), x2, y2, m.group(3)), wnd)
    assert n == 1, name
    return new


def set_rect_by_text(wnd, text_label, x1, y1, x2, y2, new_text=None):
    """For the unnamed static labels: locate by their TEXT label."""
    i = wnd.index('TEXT = "%s";' % text_label)
    s = wnd.rindex('SCREENRECT', 0, i)
    e = wnd.index(';', s)
    rect = 'SCREENRECT = UPPERLEFT: %d %d,\n              BOTTOMRIGHT: %d %d,\n              CREATIONRESOLUTION: 800 600;' % (x1, y1, x2, y2)
    wnd = wnd[:s] + rect + wnd[e + 1:]
    if new_text:
        wnd = wnd.replace('TEXT = "%s";' % text_label, 'TEXT = "%s";' % new_text, 1)
    return wnd


def static_block(template, x1, y1, x2, y2, text, header, color, centered):
    font, point, bold = HEADER_TEMPLATES[header]
    b = template
    b = re.sub(r'UPPERLEFT: \d+ \d+,(\s*)BOTTOMRIGHT: \d+ \d+', 'UPPERLEFT: %d %d,\\1BOTTOMRIGHT: %d %d' % (x1, y1, x2, y2), b, count=1)
    b = re.sub(r'TEXT = "[^"]*";', 'TEXT = "%s";' % text, b, count=1)
    b = re.sub(r'FONT = NAME: "[^"]*", SIZE: \d+, BOLD: \d;',
               'FONT = NAME: "%s", SIZE: %d, BOLD: %d;' % (font, point, bold), b, count=1)
    b = re.sub(r'HEADERTEMPLATE = "[^"]*";', 'HEADERTEMPLATE = "%s";' % header, b, count=1)
    b = re.sub(r'ENABLED:  254 254 254 255', 'ENABLED:  %s' % color, b, count=1)
    b = b.replace('CENTERED: 0;', 'CENTERED: %d;' % (1 if centered else 0))
    return b


def build_wnd(wnd):
    # operation markers (medallions are 40x40; the exe resizes from the upper-left corner)
    for i, (_p, _e, x, y, _t) in enumerate(OPS):
        wnd = set_rect(wnd, 'ChallengeMenu.wnd:GeneralPosition%d' % i, x - MARKER_R, y - MARKER_R, x + MARKER_R, y + MARKER_R)
    _, hx, hy = HIDDEN_SLOT
    wnd = set_rect(wnd, 'ChallengeMenu.wnd:GeneralPosition11', hx, hy, hx + 2 * MARKER_R, hy + 2 * MARKER_R)

    # title
    wnd = wnd.replace('TEXT = "GUI:GeneralsChallenge";', 'TEXT = "OPS:Title";', 1)
    wnd = set_rect_by_text(wnd, 'OPS:Title', 46, 46, 700, 78)

    # briefing panel: row1 Operation (bio line 3), row2 Commander (line 1), row3 Rank (line 2), row4 Strategy (line 4)
    wnd = set_rect_by_text(wnd, 'GUI:Biography', *BRIEFING_RECT, new_text='OPS:Briefing')
    wnd = set_rect_by_text(wnd, 'GUI:BioName', 204, 405, 276, 422, 'OPS:LabelOperation')
    wnd = set_rect_by_text(wnd, 'GUI:BioRank', 204, 422, 276, 439, 'OPS:LabelCommander')
    wnd = set_rect_by_text(wnd, 'GUI:BioBranch', 204, 439, 276, 456, 'GUI:BioRank')
    wnd = set_rect_by_text(wnd, 'GUI:BioStrategy', 204, 456, 276, 473)
    wnd = set_rect(wnd, 'ChallengeMenu.wnd:BioBirthplaceEntry', 278, 405, 648, 422)
    wnd = set_rect(wnd, 'ChallengeMenu.wnd:BioNameEntry', 278, 422, 648, 439)
    wnd = set_rect(wnd, 'ChallengeMenu.wnd:BioDOBEntry', 278, 439, 648, 456)
    wnd = set_rect(wnd, 'ChallengeMenu.wnd:BioStrategyEntry', 278, 456, 648, 490)
    wnd = set_rect(wnd, 'ChallengeMenu.wnd:BioPortrait', 650, 400, 738, 488)

    # template: the 'Strategy:' label block (a plain static text inside the bio panel)
    i = wnd.index('TEXT = "GUI:BioStrategy";')
    s = wnd.rindex('CHILD', 0, i)
    e = wnd.index('END', wnd.index('STATICTEXTDATA', i)) + 3
    tmpl = wnd[s:e]
    target = static_block(tmpl, 641, 382, 745, 399, 'OPS:LabelTarget',
                          'OpsLabel', '255 96 64 255', True)
    completed = static_block(tmpl, *COMPLETED_RECT, 'OPS:CompletedOn',
                             'OpsLabel', '96 255 96 255', True)
    completed = completed.replace('NAME = "ChallengeMenu.wnd:";', 'NAME = "ChallengeMenu.wnd:BioCompletedEntry";', 1)
    assert 'BioCompletedEntry' in completed
    wnd = wnd[:e] + '\n' + target + '\n' + completed + wnd[e:]

    # game speed button: a copy of BACK
    s, e = child_block(wnd, 'ChallengeMenu.wnd:ButtonBack', 10)
    btn = wnd[s:e].replace('ChallengeMenu.wnd:ButtonBack', 'ChallengeMenu.wnd:ButtonSpeed')
    btn = set_first_rect(btn, SPEED_RECT)
    btn = btn.replace('TEXT = "GUI:BACK";', 'TEXT = "OPS:GameSpeed";').replace('SIZE: 15,', 'SIZE: 13,')
    wnd = wnd[:e] + '\n' + btn + wnd[e:]

    # Nation Tour: abandon / new tour button, a copy of BACK
    s, e = child_block(wnd, 'ChallengeMenu.wnd:ButtonBack', 10)
    back = wnd[s:e]
    abandon = set_first_rect(back.replace('ChallengeMenu.wnd:ButtonBack', 'ChallengeMenu.wnd:ButtonAbandon'), ABANDON_RECT)
    abandon = abandon.replace('TEXT = "GUI:BACK";', 'TEXT = "TOUR:Abandon";')
    abandon = abandon.replace('STATUS = ENABLED+IMAGE;', 'STATUS = ENABLED+HIDDEN+IMAGE;', 1)
    assert 'HIDDEN' in abandon
    reset = set_first_rect(back.replace('ChallengeMenu.wnd:ButtonBack', 'ChallengeMenu.wnd:ButtonReset'), RESET_RECT)
    reset = reset.replace('TEXT = "GUI:BACK";', 'TEXT = "TOUR:Reset";')
    spoils = []
    for k, rect in enumerate(SPOIL_RECTS):
        sp = set_first_rect(back.replace('ChallengeMenu.wnd:ButtonBack', 'ChallengeMenu.wnd:ButtonSpoil%d' % k), rect)
        sp = sp.replace('TEXT = "GUI:BACK";', 'TEXT = "TOUR:SpoilsTitle";').replace('SIZE: 15,', 'SIZE: 13,')
        sp = sp.replace('STATUS = ENABLED+IMAGE;', 'STATUS = ENABLED+HIDDEN+IMAGE;', 1)
        assert 'HIDDEN' in sp
        spoils.append(sp)
    wnd = wnd[:e] + '\n' + abandon + '\n' + reset + '\n' + '\n'.join(spoils) + wnd[e:]

    # completion badges: transparent image-only windows over the medallions, after GeneralPosition11
    s, e = child_block(wnd, 'ChallengeMenu.wnd:BioPortrait', 12)
    ptmpl = wnd[s:e]
    ptmpl = re.sub(r'COLOR: \d+ \d+ \d+ \d+, BORDERCOLOR: \d+ \d+ \d+ \d+',
                   'COLOR: 255 255 255 0, BORDERCOLOR: 255 255 255 0', ptmpl)
    ptmpl = ptmpl.replace('SYSTEMCALLBACK = "PassMessagesToParentSystem";', 'SYSTEMCALLBACK = "[None]";')
    ptmpl = ptmpl.replace('STATUS = ENABLED+IMAGE;', 'STATUS = ENABLED+HIDDEN+IMAGE+NOINPUT;')
    ptmpl = '\n'.join(l[2:] if l.startswith('  ') else l for l in ptmpl.split('\n'))   # one level up
    assert 'NOINPUT' in ptmpl
    rects = [badge_rect(x, y) for (_p, _e, x, y, _t) in OPS]
    _, hx, hy = HIDDEN_SLOT
    rects.append(badge_rect(hx + MARKER_R, hy + MARKER_R))
    badges = []
    for n, r in enumerate(rects):
        bb = ptmpl.replace('ChallengeMenu.wnd:BioPortrait', 'ChallengeMenu.wnd:GeneralCompleted%d' % n)
        badges.append(set_first_rect(bb, r))
    s, e = child_block(wnd, 'ChallengeMenu.wnd:GeneralPosition11', 10)
    wnd = wnd[:e] + '\n' + '\n'.join(badges) + wnd[e:]

    # Nation Tour roster: check-like buttons over the nation emblems (transparent until a tour runs)
    s, e = child_block(wnd, 'ChallengeMenu.wnd:GeneralPosition0', 10)
    rtmpl = wnd[s:e]
    rtmpl = re.sub(r'COLOR: \d+ \d+ \d+ \d+, BORDERCOLOR: \d+ \d+ \d+ \d+',
                   'COLOR: 255 255 255 0, BORDERCOLOR: 255 255 255 0', rtmpl)
    rtmpl = rtmpl.replace('IMAGE: PlayerStartDisabled,', 'IMAGE: NoImage,')
    rtmpl = rtmpl.replace('STATUS = ENABLED+IMAGE+RIGHT_CLICK+CHECK_LIKE;', 'STATUS = ENABLED+HIDDEN+IMAGE+CHECK_LIKE;')
    assert 'HIDDEN+IMAGE+CHECK_LIKE' in rtmpl
    roster = []
    for n, r in enumerate(ROSTER_RECTS):
        rb = rtmpl.replace('ChallengeMenu.wnd:GeneralPosition0', 'ChallengeMenu.wnd:TourRoster%d' % n)
        roster.append(set_first_rect(rb, r))
    s, e = child_block(wnd, 'ChallengeMenu.wnd:GeneralCompleted11', 10)
    wnd = wnd[:e] + '\n' + '\n'.join(roster) + wnd[e:]

    # theatre labels + hint, siblings of the title (children of MainBackdrop)
    i = wnd.index('TEXT = "OPS:Title";')
    s = wnd.rindex('CHILD', 0, i)
    extra = []
    if SHOW_THEATER_LABELS:
        for (x1, y1, x2, y2), lbl, font in THEATER_LABELS:
            extra.append(static_block(tmpl, x1, y1, x2, y2, lbl, font, '255 200 64 255', True))
    extra.append(static_block(tmpl, *HINT_RECT, 'OPS:Hint', 'OpsHint', '200 220 255 255', False))
    wnd = wnd[:s] + '\n'.join(extra) + '\n' + wnd[s:]

    for text, name in (('OPS:LabelOperation', 'BioLabelOperation'), ('OPS:LabelCommander', 'BioLabelCommander'),
                       ('GUI:BioRank', 'BioLabelRank'), ('GUI:BioStrategy', 'BioLabelStrategy')):
        i = wnd.index('TEXT = "%s";' % text)
        n = wnd.rindex('NAME = "ChallengeMenu.wnd:";', 0, i)
        assert wnd.rindex('CHILD', 0, i) < n, text
        wnd = wnd[:n] + 'NAME = "ChallengeMenu.wnd:%s";' % name + wnd[n + len('NAME = "ChallengeMenu.wnd:";'):]
    return wnd


# --------------------------------------------------------------------------------------
def main():
    validate()
    stage = '--stage' in sys.argv
    out_dir = os.path.join(HERE, 'staging') if stage else GAME
    os.makedirs(out_dir, exist_ok=True)
    # The engine loads *.big from every subfolder of the game dir, so staged builds must not end in .big
    ext = '.staged' if stage else '.big'
    out_big = os.path.join(out_dir, os.path.splitext(os.path.basename(OUT_BIG))[0] + ext)
    out_ru = os.path.join(out_dir, os.path.splitext(RU_BIG_NAME)[0] + ext)
    files = {}
    wnd, src_w = read_from_game('Window\\Menus\\ChallengeMenu.wnd')
    files['Window\\Menus\\ChallengeMenu.wnd'] = build_wnd(wnd.decode('latin1')).encode('latin1')
    ini, src_i = read_from_game('Data\\INI\\ChallengeMode.ini')
    files['Data\\INI\\ChallengeMode.ini'] = build_challenge_ini(ini.decode('latin1')).encode('latin1')
    camp, _ = read_from_game('Data\\INI\\Campaign.ini')
    files['Data\\INI\\Campaign.ini'] = build_campaign_ini(camp.decode('latin1')).encode('latin1')
    files[HEADER_TEMPLATE_FILE] = build_header_templates().encode('latin1')
    csf_en, _ = read_from_game('Data\\English\\generals.csf', EN_CSF_SOURCE)
    files['Data\\English\\generals.csf'] = csf_add(csf_replace(csf_en, RENAME_EN), STRINGS)
    csf_ru, _ = read_from_game('Data\\English\\generals.csf', RU_CSF_SOURCE)
    csf_ru = csf_replace(csf_patch(csf_ru, RU_FIXES), RENAME_RU)
    ru_files = {'Data\\English\\generals.csf': csf_add(csf_ru, dict(STRINGS_RU, **RU_ADD))}
    print('russian pack: %d typo fixes, %d added labels' % (len(RU_FIXES), len(RU_ADD)))
    print('sources: wnd<-%s ini<-%s csf EN<-%s RU<-%s' % (src_w, src_i, EN_CSF_SOURCE, RU_CSF_SOURCE))

    dbg = os.path.join(HERE, 'generated')
    shutil.rmtree(dbg, ignore_errors=True)
    for name, data in files.items():
        if name.endswith('.csf'):
            continue
        p = os.path.join(dbg, name.replace(BS, os.sep))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as w:
            w.write(data)
    pack_big(files, out_big)
    pack_big(ru_files, out_ru)
    print('wrote', out_big, '(%d operations)' % len(OPS))
    print('wrote', out_ru, '(Russian overlay)')


if __name__ == '__main__':
    main()
