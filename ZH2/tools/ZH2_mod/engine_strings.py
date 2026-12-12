"""ZH 2.0 strings used by the engine itself (not by one data feature).

package.py ships them as Data\\English\\Strings\\ZH2Engine.txt: English in !ZH2.big, Russian in
!00RussianZH2.big (read by GameTextExtra, like the features' own tables). "%s" / "%d" are filled in
by the engine.
"""

STRINGS = {
    # Space during a scripted cutscene (campaign, Spec Ops): ZH2CutsceneSkip.cpp
    'GUI:ZH2CutsceneSkipHint': 'Space: skip',
    'GUI:ZH2CutsceneSkipping': 'Skipping...',
    # Random <nation> in the skirmish side list: ZH2RandomGenerals.cpp
    'GUI:ZH2RandomUSA': 'Random USA',
    'GUI:ZH2RandomChina': 'Random China',
    'GUI:ZH2RandomGLA': 'Random GLA',
    # Ctrl+Q / Ctrl+W with nothing to upgrade: ZH2UpgradeSelect.cpp
    'GUI:ZH2NoUnitUpgrades': 'No unit has an upgrade available right now.',
    'GUI:ZH2NoBuildingUpgrades': 'No building has an upgrade available right now.',
    # Shift+click order queue, a queued building that can't be started: ZH2OrderQueue.cpp
    'GUI:ZH2QueuedBuildBlocked': "Queued building cancelled: it can't be built there any more.",
    'GUI:ZH2QueuedBuildNoMoney': 'Not enough money for the queued building. The builder waits at the site.',
    # LAN/skirmish game speed: the tooltip (ZH2LanGameSpeed.cpp). GUI:ZH2GameSpeedItem is only read by builds before 2026-12-10 (zh2-lan-ui); drop it once those are gone
    'GUI:ZH2GameSpeedItem': 'Speed: %ls',
    'TOOLTIP:ZH2GameSpeed': 'Game speed for everyone. A slow PC slows the game down for all players.',
    # LAN game options, the button of a player who joined (retail "ACCEPT"): LanGameOptionsMenu.cpp
    'GUI:ZH2Ready': 'READY',
    # Joining a game of another ZH 2.0 build or mod (join by IP skips the game list): ZH2LanLobby.cpp
    'GUI:ZH2JoinOtherVersion': 'Different game version or mod (host: %ls, you: %ls).',
    'GUI:ZH2JoinRefused': '%ls could not join: different game version or mod (theirs: %ls).',
    'GUI:ZH2NoMod': 'no mod',
    # Direct Connect screen, this PC on the internet (UPnP, web lookup): ZH2PublicAddress.cpp
    'GUI:ZH2PublicLooking': 'Public address: looking...',
    'GUI:ZH2PublicOpen': 'Public: %ls (UPnP)',
    'GUI:ZH2PublicForward': 'Public: %ls, forward UDP %d',
    'GUI:ZH2PublicSharedIP': 'Shared provider IP: play over a VPN',
    'GUI:ZH2PublicUnknown': 'Public address not found',
}

STRINGS_RU = {
    'GUI:ZH2CutsceneSkipHint': 'Пробел: пропустить',
    'GUI:ZH2CutsceneSkipping': 'Пропуск...',
    'GUI:ZH2RandomUSA': 'Случайный: США',
    'GUI:ZH2RandomChina': 'Случайный: Китай',
    'GUI:ZH2RandomGLA': 'Случайный: ГЛА',
    'GUI:ZH2NoUnitUpgrades': 'Сейчас нет боевых единиц с доступным улучшением.',
    'GUI:ZH2NoBuildingUpgrades': 'Сейчас нет зданий с доступным улучшением.',
    'GUI:ZH2QueuedBuildBlocked': 'Запланированная постройка отменена: здесь больше нельзя строить.',
    'GUI:ZH2QueuedBuildNoMoney': 'Не хватает денег на запланированную постройку. Строитель ждёт на месте.',
    'GUI:ZH2GameSpeedItem': 'Скорость: %ls',
    'TOOLTIP:ZH2GameSpeed': 'Скорость игры для всех. Медленный ПК замедляет игру для всех игроков.',
    'GUI:ZH2Ready': 'ГОТОВ',
    'GUI:ZH2JoinOtherVersion': 'Другая версия игры или мод (у хоста: %ls, у вас: %ls).',
    'GUI:ZH2JoinRefused': '%ls не может присоединиться: другая версия игры или мод (у игрока: %ls).',
    'GUI:ZH2NoMod': 'без мода',
    'GUI:ZH2PublicLooking': 'Внешний адрес: поиск...',
    'GUI:ZH2PublicOpen': 'Внешний: %ls (UPnP)',
    'GUI:ZH2PublicForward': 'Внешний: %ls, откройте UDP %d',
    'GUI:ZH2PublicSharedIP': 'Общий IP у провайдера: играйте через VPN',
    'GUI:ZH2PublicUnknown': 'Внешний адрес не найден',
}

# Better Russian for retail strings: written as "!LABEL = text", which replaces the generals.csf string
# (GameTextExtra.h). Retail's World Builder was "МИРО СТРОЕЦ"; it's the map editor.
OVERRIDES_RU = {
    'GUI:WorldBuilder': 'РЕДАКТОР КАРТ',
    'GUI:WorldBuilderLoadFailed': 'Не удалось запустить редактор карт.',
    'TOOLTIP:StartWorldBuilder': 'Запустить редактор карт',
    # retail called the lobby a hallway («прихожая»)
    'GUI:LANLobby': 'ЛОББИ ЛОКАЛЬНОЙ СЕТИ',
    'TOOLTIP:Network': 'Нажмите, чтобы войти в лобби локальной сети. Померьтесь силами с друзьями по локальной сети',
    'TOOLTIP:LobbyPlayers': 'Игрок сейчас в лобби игры',
    'TOOLTIP:PlayersInLobby': 'Этот игрок в вашем лобби',
    'TOOLTIP:CustomMatch': 'Нажмите, чтобы войти в лобби матча и пообщаться с игроками',
    'WOL:Lob_49_0': 'Главное лобби',
}

PATH = 'Data\\English\\Strings\\ZH2Engine.txt'


def strings_file(d, overrides=None):
    assert set(d) == set(STRINGS)
    lines = ['; ZH 2.0 engine strings (UTF-8). LABEL = text, \\n is a line break, !LABEL replaces a generals.csf string.']
    lines += ['%s = %s' % (k, v.replace('\n', '\\n')) for k, v in d.items()]
    lines += ['!%s = %s' % (k, v.replace('\n', '\\n')) for k, v in (overrides or {}).items()]
    return ('\r\n'.join(lines) + '\r\n').encode('utf-8')


def files():
    """(main files, Russian files) for the package."""
    return {PATH: strings_file(STRINGS)}, {PATH: strings_file(STRINGS_RU, OVERRIDES_RU)}
