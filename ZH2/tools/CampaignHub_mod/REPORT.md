# Campaign hub: feasibility report and prototype

Date: 2026-11-29. Engine worktree `<dev>\GGC-campaign`, branch `campaign-hub` (from `challenge-ops` b8d0354).
Nothing is committed, nothing is installed. Build script: `<dev>\build_zh_campaign.ps1` (copy of build_zh.ps1 pointed at the worktree).

## 1. How campaigns work today
- `Campaign.ini` (INIZH.big) defines `Campaign <name>` blocks with a `FirstMission` and `Mission` blocks linked by `NextMission`.
  `CampaignManager::init` loads `Data\INI\Campaign.ini` **and every `Data\INI\Campaign\*.ini`** (`INI::loadFileDirectory`),
  so a mod can add campaigns without replacing Campaign.ini (ChallengeOps already replaces Campaign.ini itself).
- ZH campaigns: `USA`, `GLA`, `China`, 5 missions each (`Maps\MD_*`). Main menu: USA/GLA/China buttons, then 3 difficulty
  buttons, then `prepareCampaignGame` always starts the **first** mission. There is no mission select.
- Progress: only "campaign finished on difficulty X" (`SkirmishBattleHonors::setUSACampaignComplete` etc. in
  `ScoreScreen.cpp finishSinglePlayerInit`, stored in SkirmishStats.ini). **No per-mission progress exists anywhere.**
  The only way into a later mission was the automatic mission save (Save\ folder).
- Difficulty: `OptionPreferences::setCampaignDifficulty` + `TheScriptEngine->setGlobalDifficulty`; the map scripts read it.

## 2. Original Generals missions on the ZH engine: feasible, low effort
### What the engine already does
- ZH mounts **every `.big` below the game folder recursively** (so `ZH_Generals\*.big`) **plus the Generals install
  from the registry** (`D:\...\Command and Conquer Generals\`), at lower priority than ZH's own files
  (`BIGFileSystem::init`, `std::set` strcmp order, first file wins). So `Maps\USA01\USA01.map` etc., the Generals
  textures/models, and the Generals voice files (incl. the Russian dub `00SibSpeech.big`) are **already reachable**.
  ZH's own files with the same path (Campaign.ini, Speech.ini, Video.ini, generals.csf) shadow the Generals ones.
- Map scripts: actions/conditions in the Generals mission maps are stored by number (old chunk versions without name keys).
  ZH only appended to both enums, except one condition inserted at index 108; the Generals missions use conditions
  up to 104 and actions up to 329, all inside the shared range. **Scripts translate 1:1.**
- Factions: the Generals maps use `FactionAmericaTankCommand`, `FactionGLAChooseAGeneral` etc. (missing in both
  games); `PlayerTemplateStore::findPlayerTemplate` already remaps them to FactionAmerica/China/GLA.
- `Fundamentalist*` object names are remapped by `Parameter::ReadParameter` (existing hack).

### Static scan of all 21 missions (objects, teams, script parameters, map.ini)
| Item | Result | Fix |
|---|---|---|
| Placed objects | all exist in ZH except props `Fountain01-03`, `Snowman`, `Frosty` (Generals-only), `GLAPrison`, `ThisIsNotAMosque`, `SimpleUrbanFixed` (missing in Generals too) | none (props are skipped at load); optional compat Object INI later |
| Team unit types | `Vagabond01/02`, `CarBMW01-03`, `CINEGLATankScorpion`, cinema angry mob: missing in Generals too | none |
| Upgrades, sciences, special powers, music, movies named in scripts | all exist in ZH | none |
| `AmericaDetentionCamp` (USA02-08, GLA06) | removed in ZH; only used in tech-tree setup, "dead criteria" lists and lose conditions `player has 0 of X` | none (harmless: it can't be built anyway) |
| GLA01 bomb truck upgrades `Command_UpgradeGLABiobombs/HighExplosiveBomb` | broken in Generals 1.08 too | engine remap to ZH `Command_UpgradeGLABombTruck*` (done) |
| Mission dialog (`DialogEvent MisUSA01Echo102` ... 724 used, 1355 missing) | defined in Generals Speech.ini, shadowed by ZH's | `Data\INI\Speech\CampaignHubGenerals.ini` (done, generated) |
| Briefing voices `BriefingUSA01`... and movies `USACampaign1`..., `*CampaignVictory` | not defined in ZH | `Data\INI\Speech\...` + `Data\INI\Video\CampaignHubGenerals.ini` (done) |
| Movie files `*.bik` | loose in `ZH_Generals\Data\Movies` / Generals install, ZH only looks in its own `Data\Movies` | engine fallback in `BinkVideoPlayer::open` (done) |
| Strings (`LOAD:USA01_1`, `OBJECT:Baghdad`, `CAMPAIGN:USA`, script texts) | all 131 Campaign.ini labels and all script labels exist in the ZH string table, in Russian too | none |
| map.ini overrides (`AddModule/RemoveModule/ReplaceModule`, `SkyboxTexture*`, crates) | every module tag they touch exists in the ZH objects; all keywords parse | none |
| Campaign names collide (`USA`, `GLA`, `China`) | | Generals campaigns renamed `GEN_USA/GEN_CHINA/GEN_GLA` in `Data\INI\Campaign\CampaignHubGenerals.ini` |

### Load test (real engine, headless)
New release switch in the branch: `generalszh.exe -setCwd "<game>" -headless -mapLoadTest Maps\USA01.map 1500`
loads the map as a single player game, runs N logic frames (30 = 1 s), logs to `%TEMP%\zh_maptest.log`, quits.

All 21 missions of the three Generals campaigns load and run 1500 frames (50 s of game time, scripts, AI and
intro cinematics included) without an error:

| Campaign | Missions | Result |
|---|---|---|
| USA | USA01, 02, 03, 04, 06, 07, 08 | all OK (USA08: 4500 frames) |
| GLA | GLA01, 02, 04, 05, 06, 07, 08 | all OK |
| China | CHI01-07 | all OK |
| ZH control | MD_USA01 | OK, 2400 frames |

USA08 first crashed at about frame 1450. Under cdb this turned out to be a **headless-only** engine bug:
`RadiusDecalTemplate::createRadiusDecal` uses `TheProjectedShadowManager`, which is null with `-headless`.
A 2-line `// ZH2:` guard in `RadiusDecal.cpp` fixed it. The real game has a shadow manager, so it was never
a mission problem.

Not covered by the headless test: rendering, audio and video (no device), and anything after 50 s.
The missions still need a real playthrough.

## 3. UI
List hub with campaign tabs, in the style of the Spec Ops screen (same world-map backdrop, same buttons and fonts):
tabs `GENERALS: USA | China | GLA` and `ZERO HOUR: USA | China | GLA`, mission list with best-difficulty chevrons
(the Spec Ops SSChevron art), briefing panel (location + load screen objectives), difficulty radio buttons, Play/Back.
Mock: `preview_ru.png` / `preview_en.png`. Main menu USA/China/GLA open the hub on that ZH campaign.

## 4. Prototype (built, not installed)
Engine (`<dev>\GGC-campaign`, uncommitted), written to `ZH2\FORK_GUIDELINES.md`: logic in new files,
upstream files get only `// ZH2:` hooks (13 files, +117 lines), new CMake sources in their own `# ZH2:` blocks,
no new data members in upstream classes.
- New `GeneralsMD/.../Menus/CampaignHubMenu.cpp` + `GameClient/CampaignProgress.h`: hub screen and per-profile
  progress (`CampaignProgress.ini`).
- New `Core/.../GameClient/GameTextExtra.cpp/.h`: extra UTF-8 string tables `Data\<lang>\Strings\*.txt`
  (`LABEL = text`), looked up after generals.csf, so mods no longer need to ship a whole generals.csf
  (avoids the ChallengeOps CSF conflict). Hooks: 2 calls in `GameText.cpp`.
- New `Core/.../Common/MapLoadTest.cpp/.h`: `-mapLoadTest`. Hooks: 1 table entry in `CommandLine.cpp`, 1 call in `GameLogic::update`.
- Hooks: `MainMenu.cpp` (USA/China/GLA open the hub), `ScoreScreen.cpp` (record a won mission before "Continue"),
  `CampaignManager::findCampaign` (method at the class end), FunctionLexicon/GUICallbacks registration,
  `BinkVideoPlayer.cpp` (Generals movie fallback), `Scripts.cpp` (bomb truck button remap).
- No Options.ini switch (user decision: the hub is always on). The engine falls back to the vanilla
  flow only when `Window\Menus\CampaignHub.wnd` is missing, i.e. the data mod is not installed.
Data (`ZH2\tools\CampaignHub_mod\build.py` -> `staging\*.big.staged`): see README.md.

## Open points
- Not played in a real window yet: menu look at 4K, a full mission from the hub, Continue/OK flow back to the hub.
- Generals missions use ZH's faction tech trees (e.g. ZH-only units are buildable unless the map script forbids them).
- ZH GLA mission 1 title is a guess.
