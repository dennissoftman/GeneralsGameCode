# Generals' Challenge: Operations (data-only mod)

Turns the Generals' Challenge screen into a world map of single-battle operations,
grouped by theater (Middle East: USA vs GLA, Central Asia: China vs GLA, East Asia: USA vs China).

- `..\!ChallengeOps.big`: the mod itself (screen, operations, campaigns) with English text.
- `..\!00RussianChallengeOps.big`: Russian overlay (your 00RussianZH text plus the Russian operation strings).
  It sorts before `!ChallengeOps.big`, so its text wins. Delete it to get English. Note: with the mod installed,
  that also switches the rest of the game to English, because the mod's English text table outranks 00RussianZH.big.
- Uninstall: delete both `!` files. Nothing else in the game folder is changed.
- Edit operations: change `OPS`, `STRINGS` and `STRINGS_RU` in `build.py`, then run `python -I build.py`
  (`--stage` builds into `.\staging` without touching the game folder; `python -I preview.py <dir>` renders previews).
- Russian strings for review: `translations_ru.md`, `preview_ru.png`.
- Multiplayer-safe: Campaign.ini and ChallengeMode.ini aren't part of the INI CRC; the .wnd and .csf aren't either.

Limits (set by the exe, ChallengeMenu.cpp): 12 slots total. Every enemy general must also be the
player in some slot, because the load and score screens look the enemy up by name. Leang uses one
hidden slot, so 11 operations are playable. The marker shows the *player* general's medallion;
the briefing portrait shows the target.

`generated\` holds readable copies of the built ChallengeMode.ini, Campaign.ini and ChallengeMenu.wnd.
The built generals.csf = whichever generals.csf the game currently uses (here 00RussianZH.big) plus the new OPS:* lines.
