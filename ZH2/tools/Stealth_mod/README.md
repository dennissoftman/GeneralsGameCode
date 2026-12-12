# Stealth rework (ZH 2.0)

Needs the ZH 2.0 engine with `GameLogic/ZH2Stealth.h` (per-player detection, close-range spotting, firing reveals to the target, creeping, shimmer). Design agreed with the user on 2026-12-08.

## Rules (engine + data)
- Detection is per player (and that player's allies). A building that a player finds stays found for that player for good; a unit stays seen 1.5 s after the last spot.
- Any enemy spots a hidden unit within 60 (edge to edge) and a hidden building within 150 (ground units and buildings only). Detector units keep their range.
- Scans (Spy Satellite, Radar Van scan, Strategy Center) find hidden units but not buildings.
- A hidden building that fires is found by the player it shoots; one that is hit is found by the attacker. Stinger Site soldiers share their site's detection.
- Hidden ground units move at 70% speed while no enemy sees them; infantry no longer has to stand still to stay hidden (Pathfinder, Hijacker).
- Burton, Black Lotus and the Infantry General's Hacker are revealed to everyone for their whole ability, unpacking included, and 4 s after.
- A hidden enemy unit inside your vision shows as a faint shimmer: not targetable, not on the radar.
- Your own netted building that an enemy has found keeps a dim heat overlay.
- Stealth General (Kassad, `Slth_` objects): hidden units keep full speed (`ZH2CreepSpeed = 100%`); his buildings are spotted within 100 (`ZH2SpotRange`) and hide again 20 s after the last enemy spot or hit (`ZH2RehideTime`) instead of staying found for good.
- Camo netting: $300 (was $500), same access. New tooltips for camo netting and camouflage (EN/RU).

## Anti-air tooltips
The engine's anti-air rule (`GameLogic/ZH2AntiAir.h`: guns hit fast jets 1 time in 4) lives in the engine; this build only relabels the gun units' tooltips (Quad Cannon, Gattling Tank, Mini Gunner, Overlord/Emperor and Helix gattling upgrades) to "strong vs. helicopters, weak vs. jets", EN/RU (`ANTI_AIR` in `build.py`).

## What the build changes
`build.py` edits every object INI with stealth modules (see `generated\changes.txt`), `Upgrade.ini` and `CommandButton.ini`, and writes `Strings\Stealth.txt` (EN/RU). INI files that `PowerCost_mod` also changes are read from PowerCost's staged archive, so both changes land in one file; `ZH2\tools\ZH2_mod\package.py` (`LAYERS_ON`) lets this feature replace those files. Build PowerCost first (`package.py` does).

## Use
- `python -I build.py` writes `staging\` (packaged by `..\ZH2_mod\package.py`) and copies of every file to `generated\` for review.
