# Campaign hub (data mod for the campaign-hub engine build)

One screen with every campaign mission: the original Generals campaigns (USA, China, GLA) first,
then Zero Hour. Pick any unlocked mission, see the best difficulty you beat it on, replay it on any difficulty.

Needs the exe built from `<dev>\GGC-campaign` (branch `campaign-hub`). The stock exe ignores these files.

## Files
- `..\!CampaignHub.big`: the screen (`Window\Menus\CampaignHub.wnd`), the Generals campaigns as
  `GEN_USA` / `GEN_CHINA` / `GEN_GLA` (`Data\INI\Campaign\CampaignHubGenerals.ini`), the Generals mission
  dialog (`Data\INI\Speech\...`, 1355 events) and movie entries (`Data\INI\Video\...`, 29) that ZH lacks,
  English hub strings (`Data\English\Strings\CampaignHub.txt`).
- `..\!00RussianCampaignHub.big`: Russian hub strings, same path, sorts first so it wins.
- Nothing in these files is part of the multiplayer INI CRC (Campaign, Speech, Video, WND, strings).
- Uninstall: delete both `!` files.

## Build
- `python -I build.py`: builds `staging\*.big.staged` (the game loads every `.big` below its folder, so staged files
  must not end in `.big`). `python -I build.py --install` also copies them into the game folder.
- `python -I preview.py ru <screenshot of the Spec Ops screen>`: approximate mock, `preview_ru.png`.
- `generated\`: readable copies of everything that goes into the .big files.

## How it works in game
- Main menu, Single Player, USA / China / GLA: opens the hub on that Zero Hour campaign (the Generals tabs are next to it).- Progress per profile: `CampaignProgress.ini` in the user data folder, `<campaign>.<mission> = 0/1/2`
  (easy/normal/hard, the best one is kept). `UnlockAll = yes` there unlocks everything.
  A vanilla ZH campaign that was already finished unlocks all its missions.
- A mission is unlocked when the previous one is beaten. Winning a mission records it, then the normal
  "Continue" goes on to the next mission; "OK" returns to the hub.

## Mission titles
Generals missions use their `LocationNameLabel` plus the load screen objective lines.
Zero Hour missions have no title label, so `build.py` takes them from the game's intro strings
(`ZH_TITLE_LABELS`). GLA mission 1 is a guess ('The Exodus' vs 'The Great Escape'); check it in game.
