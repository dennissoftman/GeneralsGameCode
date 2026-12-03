# ZH 2.0: developer guide

Everything a fresh session needs to keep working on "Zero Hour 2.0". Merge rules are in `FORK_GUIDELINES.md` (same folder); read both before you change anything.

## 1. Where things live

| What | Where |
|---|---|
| Engine fork (git) | `<repo>`, branch `challenge-ops` (the ZH 2.0 trunk), upstream `origin/main` = TheSuperHackers/GeneralsGameCode |
| Build script | `<dev>\build_zh.ps1`, output `build\vc6-weekly\GeneralsMD\generalszh.exe` |
| Game folder (not git) | `<game>` |
| Data mods (in the game folder) | `ChallengeOps_mod\` (Spec Ops screen), `CampaignHub_mod\` (campaign hub), `ModsMenu_mod\` (Mods screen), `ZH2_mod\` (packages them all into one install) |
| Third-party mods the player installs | `<game>\Mods\<Mod>\` and `%USERPROFILE%\Documents\Command and Conquer Generals Zero Hour Data\Mods\<Mod>\` (BIGs and/or loose `Art\`, `Data\`, `Window\`, `Maps\`) |
| AI plans | `ZH2_AI_Roadmap.md` in the game folder |
| Generals (vanilla) install, read by the hub build | `<generals>\` |

## 2. The user and how they work

- They play single player in **Russian** (`00RussianZH.big`, which puts a Russian `generals.csf` at the `Data\English` path), at **4K, 120 Hz**. They also use GenLauncher/GenTool.
- **ZH 2.0 logic runs in every game, multiplayer included** (`zh2SmoothMovement()` / `zh2SmartTargeting()` are always true; the user doesn't want ZH 2.0 limited to single player). So ZH 2.0 is not compatible with retail in multiplayer, and LAN games only list hosts running the identical build and data (`ZH2NetworkTag.*`). ZH2 logic must be deterministic: no local-player, client, real-time or option state in game logic (use `TheGameLogic->getGameMode()`, not `TheCampaignManager`, which keeps a campaign from earlier games). Retail replays desync. The user plans to rework multiplayer to make it reliable and remove desyncs.
- **Preview before replacing anything installed.** That means rendered UI previews (`CampaignHub_mod\preview.py`) and translations shown before they ship.
- **Install only after the user approves, with the game closed.** Never overwrite the user's `generalszh.exe`: the test exe is `generalszh_test.exe`, and the previous one is kept as `generalszh_test.prev.exe`.
- **Commit only when asked, locally; never push.**
- **No off switches** for ZH 2.0 features (see `FORK_GUIDELINES.md` §3). That includes the campaign hub: the user explicitly wants it always on. The only fallback is the hub data missing (no `CampaignHub.wnd`), and then the old menu is used.
- They like testing in game themselves. If they take over the desktop during automated testing, stop.
- Naming: the challenge screen is "Spec Ops" / «Спецзадания». Avoid «Спецоперации» (politically loaded).
- Challenge maps stay scripted: don't strip their scripts or economy when changing AI.

## 3. Build, install, test

### Engine
- Build: `<dev>\build_zh.ps1`. It occasionally fails transiently, so run it again once before you investigate.
- **The VC6 ninja build has no header dependency tracking.** After editing a header, delete the `.obj` files of every `.cpp` that includes it (`git grep -l "Header.h" -- '*.cpp'`, objects under `build\vc6-weekly\GeneralsMD\Code\GameEngine\CMakeFiles\z_gameengine.dir\...`). A class layout change needs a full rebuild. After editing a precompiled header, also delete `cmake_pch.cxx.pch`.
- VC6: no C++11 in compiled code (`CPP_11(...)` macros exist), and a `for (Int i…)` variable stays in scope after the loop.
- Install: copy the exe to `<game>\generalszh_test.exe` (back up the old one to `generalszh_test.prev.exe` first), then compare hashes.
- **The exe must run from the game folder.** Run from the build dir, it crashes in `INI::loadFileDirectory`.

### Data
- `python -I ZH2_mod\package.py` runs every feature's `build.py`, then merges the results into `ZH2_mod\staging\!ZH2.big.staged` and `!00RussianZH2.big.staged`.
- `python -I ZH2_mod\package.py --install` (game closed) replaces `!ZH2.big` and `!00RussianZH2.big` in the game folder. Afterwards, compare the staged and installed hashes.
- `!ZH2.big` overrides vanilla files (first file wins; the `!` sorts first). `!00RussianZH2.big` sorts before it, so the Russian strings win.
- Feature builds read **vanilla** archives only (`WindowZH.big`, `INIZH.big`, `EnglishZH.big`, `00RussianZH.big`), never installed ZH2 files, so nothing gets patched twice.
- Python from the sandbox: use `-I`. `-I` ignores `PYTHONIOENCODING`, so scripts call `sys.stdout.reconfigure(encoding='utf-8')`.

### Running and debugging
- Windowed test run: `generalszh_test.exe -win -xres 1280 -yres 720 -quickstart`.
- Mods: `-mod "<Name>"` (a folder name in either Mods folder, or a path) runs that mod for one start without saving it; `-mod none` runs without a mod even if one is chosen in the Mods screen. Testing ZH2 data before installing: `-mod <folder holding the staged BIGs>`.
- Crash info goes to `%USERPROFILE%\Documents\Command and Conquer Generals Zero Hour Data\`: `ReleaseCrashInfo.txt`, `CrashDumps\`, and the user's screenshots in `Screenshots\`.
- cdb: `C:\Program Files (x86)\Windows Kits\10\Debuggers\x86\cdb.exe`, with symbols from the build dir.
  - Break on first-chance AV and print the stack: `sxe -c ".echo FIRSTCHANCE_AV;r;kp 40;.echo END" av`. Add `sxe ... eh` for C++ exceptions and `sxd ld`, then `g`.
  - For a hang, get a non-invasive stack: `cdb -pv -pn generalszh_test.exe -c "~0s;kb 30;qd"`.
- Screen automation helper from earlier sessions (DPI aware, client coordinates): `gw.ps1` with shot/click. It's in the session scratchpad, so recreate it if it's gone.

## 4. Engine and data gotchas we hit

### WND parser
- `TEXT = "";` crashes `parseText` (`strtok` returns null). Omit the TEXT line instead.
- Each child list must end with `ENDALLCHILDREN` before the parent's `END`. Without it, the parser loops forever at end of file.
- A plain `FONT` size doesn't scale with resolution; a `HEADERTEMPLATE` does. Use templates such as `Arial14Template`, or define your own in `Data\English\HeaderTemplate\*.ini`.
- Check-like push buttons (`GadgetButtonEnableCheckLike`) draw the "enabled selected" images (enabled image indices 1, 3, 4). Template buttons have none there, so copy the hilite images (0, 5, 6) into them or the selected state disappears.

### Window transitions
- Defined in `Data\INI\WindowTransitions.ini`. ZH2 ships a patched copy: the hub build appends groups to it.
- `TransitionGroup::init` looks windows up by name every time a group starts. `ButtonFlashTransition::draw` doesn't null-check `m_win`, so any window a transition names must exist. To get rid of a main-menu window, park it off-screen (-20000); never clear its ID.
- Screen fade pattern (challenge menu, campaign hub):
  - The controls live in a `GadgetParent` window that starts hidden.
  - Two updates later, call `setGroup("<X>Fade")` with a `FULLFADE` group.
  - On a non-immediate shutdown, `reverse()` the group, then call `shutdownComplete` from Update once the transition and shell animations finish.
  - `GadgetParent` needs `SYSTEMCALLBACK = "PassMessagesToParentSystem"`.

### Shell and text
- The shellmap shows behind a menu unless the menu draws an opaque full-screen window. The hub uses none.
- `GameTextExtra` reads `Data\<lang>\Strings\*.txt` (labels such as `HUB:Title`), and `\n` in a string becomes a line break.

### Client timers
- `FramePacer::getBaseFrame()` is a ZH2 real-time 30 Hz clock that starts at 1000. It drives move-hint lifetime and flashes. Retail code sometimes relied on the client frame starting at 0: during the first 40 frames it pre-created and hid every move-hint model. With the clock starting at 1000, models are created on demand, so they must start hidden or they're never added to the scene. That was the 2026-11-30 "no move marker" bug (fix in `W3DInGameUI::drawMoveHints`).

### Pathfinding and AI
- Group moves: `AIGroup::friend_moveVehicleToPos` puts vehicles in lanes along a 6-cell `findGroundPath`.
- Attack-move: `AIGroup::groupAttackMoveToPosition`.
- Auto-target choice: `AI::findClosestEnemy`. It is called from `AIUpdateInterface::getNextMoodTarget`.
- `AIGroup::groupFollowPath` (a list of points) is an empty stub: it compiles, does nothing, and the team stands still. Give each member `AIUpdateInterface::aiFollowPath` instead (it pathfinds from point to point).

- The score screen's single-player code (`finishSinglePlayerInit`) runs after `clearGameData`, so `TheGameLogic->getFrame()` is 0 there. Anything about the finished match (like the mission time) must be captured earlier: the hub notes the frame in `ScriptActions::doVictory`/`doQuickVictory`.

## 5. What ZH 2.0 has (engine + data)

| Feature | Code | Data / settings |
|---|---|---|
| Spec Ops screen (challenge menu reworked): operations on the world map, speed button, completion badges | `ChallengeMenu.cpp`, `ChallengeGenerals.*` | `ChallengeOps_mod` (`ChallengeMenu.wnd`, `ChallengeMode.ini`, header templates, CSF EN and RU). `Options.ini ChallengeGameSpeedFPS`. `SkirmishStats.ini ChallengeComplete_<campaign>_<diff>` |
| Nation Tour (pick a nation, generals are your lives, Leang is the finale) | `ChallengeTour.*` and tour mode in `ChallengeMenu.cpp` | `TOUR_<GENERAL>` campaigns, `TOUR:*` strings (RU «Поход»). State in `SpecOpsTour.ini` |
| Game speed presets 1.0/1.2/1.5/2.0× (30/36/45/60 logic FPS; rendering stays at the display refresh rate) | `ChallengeGenerals.cpp` (`beginSinglePlayerGameSpeed`, speed owner), FramePacer time scale | `ChallengeGameSpeedFPS`, `CampaignGameSpeedFPS` |
| Camera heights | | `Options.ini CameraDefaultHeight`/`CameraMaxHeight` (310/520) |
| Terrain window fits the camera: retail built terrain only in a 129×129-cell window, cut off on wide screens and with a high camera. Now sized from the camera's ground footprint (grows only, per map) | `ZH2TerrainView.*` (Core/GameEngineDevice), hook in `W3DView::updateTerrain` | |
| Native refresh rate rendering in all single-player games | engine | |
| LAN games only between identical ZH 2.0 builds: the host's options string ends with `Z2=<CRC of the exe bytes and INI data>;`. Retail can't parse the extra key, so it doesn't list ZH 2.0 games; ZH 2.0 lists only games with its own tag. Saved skirmish settings and replays carry the tag, and their parser skips it. Needed because Zero Hour's LAN exe/INI CRC join check is disabled upstream and the VC6 build reports the retail exe CRC | `ZH2NetworkTag.*` (Core), hooks in `GameInfo.cpp` (`buildGameInfoAsciiString`, `ParseAsciiStringToGameInfo`) and `LANGameInfo.cpp` (`ParseGameOptionsString`) | |
| Boss general (Leang) playable by the human player in skirmish. AI slots and Random never get it: it has no skirmish AI (no build list or AI scripts). Retail locks it through the Spec Ops persona (`StartsEnabled = no`), which stays as is | `zh2HumanSkirmishGeneral` in `ChallengeGenerals.*`, checks in `GUIUtil.cpp` (`PopulatePlayerTemplateComboBox`) and `GameLogic.cpp` (start-up lock) | |
| Observer in skirmish: the human slot can pick "Observer" to watch AI-only games (full map view, no stats or battle honours recorded). Game start, observer shroud reveal and the score screen already handled observers for LAN games. The observer takes no start position and doesn't count towards the map's player limit. The choice is saved with the other skirmish settings (written on Start, before game start turns the slot into FactionObserver) | hooks in `GUIUtil.cpp` (`PopulatePlayerTemplateComboBox`) and `SkirmishGameOptionsMenu.cpp` (`handlePlayerTemplateSelection`, `startPressed`) | |
| Fair skirmish AI money: script gifts blocked, build grants turned into loans, repaid from half of each income (repaying all of it left an AI with no income for minutes right after an expansion loan) | `ZH2AI.*` | |
| Skirmish AI economy: it saves up for the building it has queued (no new units except dozers and harvesters until the money covers both, unless a building was hit in the last 10 s; gives up after 90 s, then 30 s free), and builds queued buildings in request order (retail took the newest request, so Patriot and expansion requests kept a Strategy Center waiting from minute 5 to 13 and the USA Supply Drop Zones were never built) | `zh2AIMayTrain`, `zh2NotePriorityBuild`, `zh2QueuedBefore` in `ZH2AI.*`; hooks in `AISkirmishPlayer.cpp` (`startTraining`, `processBaseBuilding`, `buildSpecificAIBuilding`) and `Player::addToPriorityBuildList` | |
| No AI map hack in skirmish: the AI knows only enemies it sees, buildings it saw (ghosts) and, for counts, units seen in the last 2 minutes. It applies to counter-building conditions, area alerts, superweapon/power aim (blind at the enemy start if nothing is known), hunt (scouts the enemy base) and expansion safety. Details and limits in `ZH2_AI_Roadmap.md` | `zh2AIKnowsObjectNow` etc. in `ZH2AI.*`, hooks in `ScriptConditions.cpp`, `AIPlayer.cpp`, `AIStates.cpp` (`AIHuntState::update`), `GameLogic.cpp` | |
| Skirmish AI captures instead of shooting: infantry with the capture upgrade that is shooting a harmless enemy building captures it when no enemy the AI knows of that could hurt the infantry is within 300 of the building; afterwards it hunts again. Buildings taken from an enemy are kept if they are defences (base defence or armed) and sold otherwise; neutral tech buildings and derricks are always kept. Not saved: after loading a save, captures under way don't resume hunting | `zh2UpdateAICaptures`, `zh2NoteBuildingCaptured` in `ZH2AI.*` (runs in the AI look pass), hook in `SpecialAbilityUpdate.cpp` before `defect` | |
| Skirmish maps without AI markings (AI roadmap phase 1). The skirmish scripts need areas and paths the map author draws: attack teams gather in "OuterPerimeter<n>" and launch only once inside it, guard "InnerPerimeter<n>", fight over "CombatZone", and attack along "Center<n>"/"Flank<n>"/"Backdoor<n>" waypoint paths (n = start position). Official maps have them all; of the 143 downloaded maps here, 14 lack the paths and 10 of those lack the areas too; there the AI armies never left home (0 of 24 test games decided in 30 min). Now missing areas are added at game start from the start positions (outer: 32% of the way to every other start; inner: 22%, within a box around the base; combat zone: the band between two starts or a square around the middle), and a missing path uses a ground lane worked out from the pathfinder grid when first needed (Dijkstra; then up to two more lanes kept a quarter of the base distance away from earlier ones, so flanks take other corridors). `ZH2_LANES_DUMP=<file>` writes the grid, lanes and areas (the match runner asks for lanes 1 s into the game so the dump is written on any map); `ZH2_mod\lanes_png.py` draws it | `ZH2MapAnalysis.*` (`zh2AddMissingSkirmishAreas` called from `zh2ResetAIKnowledge`), hooks in `ScriptActions.cpp` (`doTeamFollowSkirmishApproachPath`, `doTeamMoveToSkirmishApproachPath`), dump trigger in `ZH2MatchRunner.cpp` | |
| Skirmish AI on maps without skirmish AI sides: a skirmish map normally carries a "Skirmish<faction>" side per AI faction (WorldBuilder adds them) and the AI script library is loaded into those. Some downloaded maps have none, or only "Plyr<faction>" sides left over from the editor; the game then quietly turned those AI slots into human players without an AI (or a leftover side owned the AI's starting buildings), and the AI built nothing. Now a side is made for each library side the map lacks (replacing a leftover same-faction side), and the library's scripts and teams are loaded into those sides only; maps with all their skirmish sides are unchanged | `ZH2SkirmishSides.*` (incl. `SidesList::zh2AdoptSkirmishSide`), hooks in `SidesList.cpp` (`prepareForMP_or_Skirmish`, `ParseTeamsDataChunk`), declaration in `SidesList.h` | |
| AI debug overlay (AI roadmap phase 1), Ctrl+Alt+O (`ZH2_TOGGLE_AI_OVERLAY`): draws the skirmish areas (inner perimeter white, outer orange, combat zone purple), the map's Center/Flank/Backdoor paths (yellow), the analysed lanes computed so far (cyan/green/blue), each computer player's teams (diamond, name and size, line to where the units are heading) and a panel per computer player (money, loan debt, current enemy, building it saves for, teams). Only in single player, replays and while observing a multiplayer game. It only reads state: it never computes lanes or picks an enemy (`zh2PeekCachedLanes`, `Player::zh2PeekCurrentEnemy`, `zh2AISavingFor`). Labels are English (a debug tool); player and building names are localised | `ZH2AIOverlay.*` (GameClient), hooks in `InGameUI.cpp` (`preDraw`, destructor), `MSG_META_ZH2_TOGGLE_AI_OVERLAY` in `MessageStream.h/.cpp`, `MetaEvent.cpp` (name, default key), `CommandXlat.cpp`; `zh2PeekAiEnemy` in `AIPlayer.h`/`AISkirmishPlayer.h` | |
| AI-vs-AI match runner: `-headless -zh2match "map=...;players=FactionAmerica:hard,FactionChina:hard;seed=1;minutes=45;out=...;replay=..."` plays a skirmish (slot 0 observer, AIs in slots 1..7) with the game logic only (~100x real time), appends one JSON line of results (winner, length, per-player score stats) and saves the replay. `ZH2_mod\match_runner.py` (game folder) runs batches in parallel, sums up win rates, with `--trace` (`trace=<file>` key) writes one JSON line per AI player and game minute (money, loan debt, income, power, objects owned by template), and with `--check` replays every match with `-replay`, which fails at the first CRC mismatch: the determinism (desync) check. It only catches non-determinism on one machine (uninitialised data, pointer order, local state), not differences between CPUs. To find what a desync is about, set `ZH2_CRC_DUMP=<file>` (and `ZH2_CRC_DUMP_FRAME=<n>`, default 0) for the match and again for its replay, then diff the two files: one line per object, per player, the partition manager and TheAI | `ZH2MatchRunner.*` (Core), `ZH2CRCDump.*`, hooks in `CommandLine.cpp` (`-zh2match`), `GameMain.cpp` and `GameLogic::update` | |
| Smoother tank movement (no stop-and-wiggle before driving off) | `ZH2Movement.*`, hooks in `Locomotor.cpp`, `AIUpdate.cpp` | |
| Group lanes: lanes as wide as the vehicles, 3 lanes for 6+ vehicles. Attack-move spreads into a wide front | `ZH2Movement.*`, hooks in `AIGroup.cpp` | |
| Vehicles drive through friendly infantry instead of stopping behind soldiers who are walking, shooting or busy (retail only moved idle ones aside) | `ZH2Pathfind.h` (Core), hook in `Pathfinder::checkForMovement` | |
| Smart auto-targeting: enemies that can hit us first, harmless ones next, disabled ones (EMP, unpowered) last | `ZH2AI.*`, hooks in `AI.cpp` (`findClosestEnemy`) and `AIGuard.cpp` (Guard used its own closest-to-the-guard-point search) | |
| Mid-fight retargeting: twice a second, a unit shooting a target it chose itself (idle, attack-move, Guard, hunt) that can't hurt it switches to an enemy within weapon range that can, or else to an enemy that hit it in the last 2 seconds (within 2× vision range, e.g. a TOW Humvee that outranges a tank). Player/script-chosen targets, force-attack, special weapons and mission attack-priority lists are left alone. Hunt keeps that switch: its once-a-second re-pick (or the team's shared target) used to send the unit back to e.g. a building while a gunship shot it | `zh2FindRetarget`, `zh2KeepHuntThreat` in `ZH2AI.*`, hooks in `AIAttackState::update` and `AIHuntState::update` (`AIStates.cpp`) | |
| Cutscenes no longer cancel work: retail "idle all player units" (campaign cinematics) gave every unit a move order to its own spot, so hackers packed up, dozers dropped their building and abilities stopped. Now only walking units are stopped | `zh2KeepWorkingThroughCutscene` in `ZH2AI.*`, hook in `Player::setUnitsShouldIdleOrResume` | |
| Attack-move also auto-targets neutral objects a mission flags "player targetable" (e.g. civilians in a GLA mission); idle units still ignore them | `zh2AttackMoveMayTarget` in `ZH2AI.*`, hook in `PartitionFilterLiveMapEnemies` (`AI.cpp`) | |
| Campaign hub: one "Campaigns" button (all three faction emblems animate); tabs for every campaign in story order; mission list with locked briefings; difficulty and speed; per-profile progress; the Generals campaigns playable inside ZH | `CampaignHubMenu.cpp`, `CampaignProgress.h`, hooks in `MainMenu.cpp` | `CampaignHub_mod` (`CampaignHub.wnd`, Generals campaign/speech/video INI, `Strings\CampaignHub.txt`, patched `WindowTransitions.ini`). Progress in `CampaignProgress.ini`: `<campaign>.<mission>` = best difficulty, `<campaign>.<mission>.time<difficulty>` = best in-game time (logic frames). The score screen shows the mission time / "New record" in `ScoreScreen.wnd:ZH2RecordText` (a label the hub build adds to `ScoreScreen.wnd`) |
| Mods: a MODS button (code-made, above Credits; it takes Credits' slot in every main-menu transition group, so it flashes in like the other buttons with whatever `WindowTransitions.ini` is loaded, and follows Credits' visibility only when no group animates Credits) opens a screen listing the mods in `<game>\Mods\` and `<userdata>\Mods\`; Restart saves the choice and starts the game again with it. Precedence: the mod's loose files, then the mod's BIGs (name order, first wins, so `!A.big` beats `B.big`), then ZH 2.0 and the base game. The mod loads before `GameData.ini`, unlike upstream `-mod`. With no mod chosen nothing changes. Modded games get their own saves and replays (`Save\<Mod>\`, `Replays\<Mod>\`) and a LAN tag that includes the mod's content CRC (file names and sizes). If a mod fails to start, the `ZH2ModStarting.txt` marker makes the next start run without it and say so. `<game>\Mods\` is left out of the base game's recursive BIG scan | `ZH2Mods.*` (Core), `ZH2ModsMenu.*` (screen and button), `zh2AddWindowLike` in `GameWindowTransitions.*` (Core), hooks in `FileSystem.cpp`, `BIGFileSystem.cpp`, `ArchiveFileSystem.h` (friend), `GameEngine.cpp`, `WinMain.cpp` (waits for the old process on restart, `ZH2_RESTART_WAIT_PID`), `GameState.cpp`, `Recorder.cpp`, `ZH2NetworkTag.cpp`, `MainMenu.cpp`, `FunctionLexicon.cpp` | `ModsMenu_mod` (`ZH2Mods.wnd`, `Strings\ZH2Mods.txt` EN and RU). `Options.ini ZH2Mod` = path of the chosen mod. The screen exists only when `ZH2Mods.wnd` does |
| Paid special powers (C&C 3 style): generals' powers cost money per use (A-10 $1000, Anthrax Bomb $2500, ...). An unaffordable power's button is greyed like an unaffordable unit; the tooltip shows the price (`TOOLTIP:Cost`) and "Insufficient funds"; running out of money while aiming gives the EVA warning and `GUI:ZH2NotEnoughMoneyForPower`. Everyone pays, the skirmish AI included (it only fires what it can pay for); powers that a mission script fires for a non-skirmish-AI player stay free. Superweapons, unit abilities, Cash Hack and spy powers are free | `ZH2PowerCost.*` (side table keyed by template ID), hooks in `SpecialPower.cpp` (`ZH2Cost` field), `SpecialPowerModule.cpp` (`canDoSpecialPower` refuses, `initiateIntentToDoSpecialPower` charges), `ScriptActions.cpp` (script scope, `doSkirmishFireSpecialPowerAtMostCost`), `ControlBarCommand.cpp`, `ControlBarPopupDescription.cpp` | `PowerCost_mod`: `ZH2Cost = <money>` in `SpecialPower.ini`, prices in `build.py` `COSTS` |
| Campaign powers in skirmish and Spec Ops: Napalm Strike (China, Leang included, rank 5), Black Market Nuke (GLA, rank 5), Terror Cell (GLA, rank 3), with command centre and shortcut-bar buttons; timers 4/6/4 min. The skirmish AI buys them (an extra `SkillSet3` per China/GLA side) and fires them (script copies of the EMP/Anthrax scripts). Retail ships `SkirmishScripts.scb` loose, which beats any .big, so ZH2 ships `Data\Scripts\ZH2SkirmishScripts.scb` and the engine prefers it | `zh2SkirmishScriptsPath()` in `ZH2PowerCost.*`, hooks in `SidesList.cpp` and `GlobalData.cpp` | `PowerCost_mod` (`Science.ini`, `CommandButton.ini`, `CommandSet.ini`, command centre objects, `Default\AIData.ini`, the AI script library via `scb.py`, `Strings\PowerCost.txt` EN and RU); `preview.py` renders the tooltips |

The "story order" of the hub tabs is Generals China, GLA, USA, then Zero Hour USA, GLA, China.

## 6. Ideas and open items
- Nation Tour v1 has not been playtested. The original vision adds pick/counterpick of generals (draft 1 of 2, or a thematic counter), a saved RNG seed, and "real decisions". The user wants Juhziz (`GC_DemolitionGeneral`) used as an enemy.
- `ChallengeMenu.cpp` hard-codes 12 general slots, and the enemy is found by persona BioName, so every enemy must also be a player persona.
- Possible clean-up: move the Nation Tour UI out of `ChallengeMenu.cpp` into its own file.
- Group lanes and the attack-move front have not been verified in game yet (2026-11-30).
- Mods (2026-12-02): Foxtrot Code (loose files) reaches the main menu. Project Raptor War Commanders (a full game copy, 6 GB) crashes during initialization with no stack; the user's copy may be incomplete. A mod that replaces `MainMenu.wnd`, `ChallengeMenu.wnd` or `WindowTransitions.ini` can break or reshape ZH 2.0 screens (with Foxtrot the MODS button leaves a one-row gap above Credits).
