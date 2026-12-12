# Paid special powers and campaign powers in skirmish (ZH 2.0)

Needs the ZH 2.0 engine from branch `power-costs` (`ZH2PowerCost.*`): it reads `ZH2Cost` and `Data\Scripts\ZH2SkirmishScripts.scb`.

## What the build changes
- `SpecialPower.ini`: `ZH2Cost = <money>` on the generals' powers (`COSTS` in `build.py`); Napalm Strike, Terror Cell and Black Market Nuke get 4/4/6 minute private timers shared between command centres.
- `Science.ini`: the three campaign sciences become purchasable (Napalm: China rank 5, Black Market Nuke: GLA rank 5, Terror Cell: GLA rank 3) with real names.
- `CommandButton.ini` / `CommandSet.ini`: purchase, command centre and shortcut-bar buttons, each placed in the first free slot (the build prints where).
- Command centre objects: a Terror Cell module on every GLA command centre, Napalm Strike on Leang's.
- `Default\AIData.ini`: a third promotion plan per China / GLA side that takes the new powers.
- `ZH2SkirmishScripts.scb`: the retail skirmish AI scripts plus copies of the EMP (China) and Anthrax (GLA) firing scripts for the new powers. `scb.py` reads and writes the script format; an unchanged file round-trips byte for byte.
- `Strings\PowerCost.txt`: English and Russian strings.

## Use
- `python -I build.py` writes `staging\` (packaged by `..\ZH2_mod\package.py`) and copies of every file to `generated\` for review.
- `python -I preview.py ru` (or `en`) renders `preview_<lang>.png`: buttons, tooltips, promotion tooltips, refusal message.
