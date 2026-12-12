# ZH 2.0 data package

The game loads two archives from its folder:
- `!ZH2.big`: every ZH 2.0 data feature.
- `!00RussianZH2.big`: the Russian overlay. Its name sorts before `!ZH2.big`, so its files win.

They need the ZH 2.0 engine (`generalszh_test.exe`, built from `<repo>`, branch `zero-hour-2.0`).

## Features (each keeps its own folder and build)

| Feature | Folder | Ships |
|---|---|---|
| Spec Ops / Nation Tour | `..\ChallengeOps_mod` | `ChallengeMenu.wnd`, `ChallengeMode.ini`, `Campaign.ini`, header templates, `generals.csf` (EN and RU) |
| Campaign hub | `..\CampaignHub_mod` | `CampaignHub.wnd`, `Data\INI\Campaign\`, `Speech\` and `Video\` entries for the Generals campaigns, `Strings\CampaignHub.txt` |
| Paid powers, campaign powers in skirmish | `..\PowerCost_mod` | `SpecialPower.ini`, `Science.ini`, `CommandButton.ini`, `CommandSet.ini`, command centre objects, `Default\AIData.ini`, `Data\Scripts\ZH2SkirmishScripts.scb`, `Strings\PowerCost.txt` (EN and RU) |

## Build and install
- `python -I package.py` runs every feature build and merges them into `staging\!ZH2.big.staged` and `staging\!00RussianZH2.big.staged`. If two features ship the same file path, the build stops with an error.
- `python -I package.py --install` (game closed) also deletes the old per-feature archives (`!ChallengeOps.big`, `!CampaignHub.big` and their Russian overlays) and copies in the two ZH2 archives.
- To add a feature, give it a folder with a `build.py` that writes staged archives, then add one line to `FEATURES` in `package.py`.
- Every feature build reads vanilla sources only. It skips all ZH2 archives, so installed mod files never get patched twice.

## AI-vs-AI match runner
`python -I ZH2\tools\ZH2_mod\match_runner.py` (from the game folder) plays headless AI-vs-AI skirmish matches with the engine's `-zh2match` mode, several at a time (~100x real time), and prints win rates and per-game stats. `--check` replays every match and compares the game-state checksums: a failure means the game logic isn't deterministic (a multiplayer desync). `--trace` writes `trace.jsonl`: one line per AI player and game minute with its money, loan debt, income, power and the objects it owns, for finding out why a side wins or loses. Results, replays and `summary.txt` go to `ZH2_runs\<timestamp>\`. Run with `-h` for maps, line-ups, seeds and limits. It uses `generalszh_test.exe` unless `--exe` names another build.

`python -I ZH2\tools\ZH2_mod\net_runner.py --exe <build with GNS>` plays LAN games between several game instances on this PC with the engine's `-zh2netgame` mode (multiplayer plan phase 2): `--humans` instances per game watch the AIs fight over the real network code, in real time, with optional GNS fake `--lag`, `--loss` and `--jitter`. A game passes when every instance plays to the end with no CRC mismatch or stall; on a mismatch the runner shows where the players' states differ. `--check` plays every instance's replay back, `--force-desync <frame>` is the self-test (every game must fail). Output goes to `ZH2_runs\net_<timestamp>\`.

To see the attack lanes the skirmish AI works out for a map, run one short match with `ZH2_LANES_DUMP=<file>` set, then `python -I ZH2\tools\ZH2_mod\lanes_png.py <file> lanes.png` (`--from N` picks the start position, `--scale` the size).
