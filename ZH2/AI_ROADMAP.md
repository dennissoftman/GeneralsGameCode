# Zero Hour 2.0 — AI roadmap

Goal: an AI that is **smarter, not harder**. It should discover any map on its own, adapt when something doesn't work, and win by outplaying the player instead of cheating. Multiplayer and retail compatibility don't matter.

Engine source: this repository, branch `zero-hour-2.0` (built with `ZH2\tools\build_zh.ps1`; see `ZH2/DEVELOPMENT.md`).

## How the current AI works, and why it feels dumb

- **Strategy is script, not C++.** Each faction has build lists and a "build team X → attack" loop in the skirmish script library. That's why you get the endless rush and attack loop, with no learning when an attack fails.
- **The C++ side is mechanics.** `AIPlayer.cpp` and `AISkirmishPlayer.cpp` (~5,000 lines) handle building placement, supply gathering, repair and rebuild. Under them sit the unit-level AI (`AIUpdate`/`AIStates`) and the pathfinder (`AIPathfind.cpp`).
- **Maps feed it hand-placed waypoint paths and areas** (start positions, flanks, centre). Without them it attacks blindly.
- **Cheats:** scripted money grants to the AI, and reading the human's army through the shroud. Phase 0 documents and removes these (see the findings below). Difficulty bonuses turned out not to apply in skirmish.

## Target architecture

A new C++ strategy "brain" replaces the scripts. It keeps the existing unit control and pathfinding, and grows on top of them.

1. **Map analysis at game start.** Built from the pathfinder grid and its zone manager:
   - connected regions
   - choke points (distance transform)
   - supply docks and oil derricks
   - expansion sites
   - attack lanes between bases, from flow fields or several different paths

   This works on any map, with no waypoints needed.
2. **Scouting and memory, no map hack.** The AI knows only what it has seen: the enemy's composition, defences and when it last looked.
3. **Strategy layer.** A utility-based choice between economy, tech, expanding, harassing, defending and attacking.
   - Builds counter-compositions from what it has scouted, using a counter table generated from the weapon and armour INI files.
   - After a failed attack (judged by the value of units lost), it changes something: lane, composition, harassment instead of assault, or a tech switch. This kills the repetitiveness.
4. **Squad tactics:**
   - regroup before engaging: **tried and shelved 2026-12-06** (see the status line; code kept as `ZH2/shelved/ai-regroup.patch`)
   - pull damaged units back
   - avoid static defences
   - flank along the analysed lanes
   - time general powers with attacks: **tried and shelved 2026-12-06** (see the status line; `ZH2/shelved/ai-power-timing.patch`)
   - capture instead of shooting: infantry with the capture upgrade takes undefended buildings, then keeps or sells them (seen in a 2026-12-02 test: Red Guards shooting an undefended USA base). **First version done 2026-12-02**: defences kept, the rest sold.
5. **Per-general personalities.** For example, Kassad harasses with stealth and Townes turtles with lasers. Stealth tactics for any hidden unit planned 2026-12-08 (section below).
6. **Fair economy and vision.** No bonus money, no free vision.

## Phases (each one playable on its own)

| Phase | Scope | Rough size |
|---|---|---|
| **0** | Remove AI cheats in skirmish (always on); measure a baseline | days |
| **1** | Map analyser and debug overlay; the existing AI uses analysed lanes instead of map waypoints, so maps without zones work | 1–2 weeks |
| **2** | Adaptive layer on top of the existing team system: counter-compositions, drop failing attack patterns, retreat instead of feeding units in | 2–4 weeks |
| **3** | Full replacement brain with personalities | longer |
| ongoing | Automated AI-vs-AI test matches without graphics, to measure whether changes really make it smarter | — |

## Stealth tactics (planned 2026-12-08)

The user found the Stealth General (Kassad) weak after the stealth rework. Kassad got data buffs (no slowdown, buildings hide again), but the AI side was the real gap: the skirmish AI buys camo nets and its hidden units are hidden, yet nothing in its code uses that. Hidden units attack-move in normal waves, shoot the first thing they meet and give themselves away. The user chose all four behaviours below, for **any hidden unit** (Kassad uses them most; camouflaged GLA rebels and USA Pathfinders too). It is a first slice of target-architecture points 4 and 5.

Rules for every step: skirmish AIs only, deterministic (logic random, no client state), only what the AI knows (`zh2AIKnowsObjectNow`), an A/B switch `ZH2_AB_NO_STEALTH_TACTICS=<slots>` like the others, and A/B test matches with Kassad and regular GLA against USA, Air Force and China before it counts. Lesson from the shelved regroup: don't make visible armies stand near enemies; hidden units can wait because they aren't seen.

A "hidden team" is a team whose living units are mostly (by cost) hidden from the enemy it attacks (`zh2StealthHiddenFrom`), or able to hide again (stealth module, not detected).

1. **Hidden approach** (first; the others build on it). When `zh2ChooseAttackRoute` launches a hidden team, prefer the Flank or Backdoor route (attack memory still overrides), and move it with a plain move, not attack-move, so its units don't fire on the way. When it reaches the target area (the enemy it knows within ~300 of the front, or the path's end), release it all at once to attack (hunt as the scripts do now). A hidden unit that gets spotted on the way may fight back. Also: the retail rule that lets a unit hide again before auto-targeting after a move/stop order applies only to player orders (`AIGroup.cpp`, `CMD_FROM_PLAYER`); give the AI the same.
2. **Re-hide and strike again.** Extend `ZH2AIRetreat`: a hidden team whose units are spotted (detected by that enemy) and that is losing pulls back to the nearest spot out of the enemy's known sight and detector range (not all the way home), waits until most units are hidden again (their StealthDelay), then attacks again with step 1. Gives up after two tries, or when detectors cover the target, and goes home as now.
3. **Raids on soft targets.** A small raid group (2 to 6 hidden fast units: combat bikes, rebels, bomb trucks, saboteurs) is split off from what the AI builds, at most one per enemy at a time. It picks, among what the AI knows, harvesters, supply docks and centres, power plants and undefended buildings, far from known enemy defences and detectors (Pathfinder, Radar Van scan area, Listening Outpost, Gattling and Avenger detectors, Stinger Site...). It approaches with step 1 and leaves when defenders arrive. Raid outcomes are judged like attacks (`ZH2AIAttacks`), and a target area that keeps killing raids is avoided for a while.
4. **Ambush at home.** Hidden units the AI keeps at home (the scripts' defence teams) wait at the approach paths into the base, inside the outer perimeter, with fire held while enemies pass. They open fire together when enemy units are committed (inside the perimeter or attacking a building), or when one of them is spotted.

Status: **step 1 done 2026-12-08** (`ZH2AIStealth.*`; not yet played by the user). Seen in a logged match (`ZH2_STEALTH_LOG`): Kassad's rebel and tank teams sneak, Center becomes Flank or Backdoor, and they strike when an enemy is close (most) or they're spotted. A/B, Kassad (Hard) vs USA, Air Force, China, 6 seeds each, 25 min, tactics off for Kassad on one side: wins 3 vs 1 of 18, units killed 113 vs 101 and buildings 8.5 vs 5.8 per game, losses the same (183 vs 185); replays deterministic. Most games time out, so it's a small signal. The debug overlay doesn't show hidden teams yet.

Order: 1, then 2 and 3 (independent of each other), then 4. Each step: build, A/B, determinism check, then the user plays it. The AI debug overlay shows hidden teams, their state (approach, strike, re-hide, raid, ambush) and the raid target.

## Planning review (2026-12-09)

The user asked whether the AI plans its buildings: it should build a structure because a target needs it, with the prerequisite chain worked out, not just because a list says so.

**How the AI decides what to build today**
- **Order:** the skirmish script library. "Base Building" scripts ask for one building at a time ("build X", "build X by supplies") when their conditions hold (time, money, what the AI has, what it has seen of the enemy). In `AIData.ini` almost every build-list entry is `AutomaticallyBuild = No`, so in practice nothing is built that a script didn't ask for. Units come from team prototypes with production conditions and priorities; upgrades from script actions.
- **C++ executes.** `AISkirmishPlayer::processBaseBuilding` picks among the requested ("priority") buildings and builds one. A team is skipped when its factory is missing (`isPossibleToBuildTeam`), with no request to build the factory.
- **Prerequisites are never reasoned about.** Nothing in the AI reads the `Prerequisites` of a building or unit. A chain is built in the right order only because the script authors ordered their scripts that way. Once a prerequisite is destroyed, nothing rebuilds it on purpose.

**Gaps found**
1. **A requested building whose prerequisite is missing blocks the queue.** It is picked every time, the build is refused (`BuildAssistant::buildObjectNow` checks prerequisites), and it stays first in line. ZH2's "oldest request first" and "save up for the queued building" (2026-12-03) make it worse: a later script request for the missing prerequisite waits behind the blocked building. Only Power Plants get out of it, because an under-powered AI forces a power plant first. Measured (test log `ZH2_BUILD_LOG`, 12 Hard games, all 12 factions, Tournament Desert, 25 min): 95 blocked picks, all after a prerequisite was destroyed. Patriot or Supply Center waiting for a Power Plant (up to 10 minutes in one Air Force game), Supply Drop Zone and Particle Cannon waiting for a lost Strategy Center, a Tank General Bunker waiting for a lost Barracks. GLA never hit it in these games.
2. **Retail bug in the same loop.** Automatic build-list entries are checked with `canMakeUnit(dozer, bldgPlan)`, the building already picked (often none), instead of the entry itself (`AISkirmishPlayer.cpp`, the `canMakeUnit` line). Automatic entries are rare, so it matters little, but it's wrong.
3. **Teams and upgrades have the same blind spot.** A team whose factory is gone is never built, and nothing asks for the factory. An upgrade whose building is gone is never bought.
4. **Map assumptions.** The supply center was placed only next to a supply pile, so on oil-only maps (The End of Days' Oil Rush) it was never built, and nor was anything that needs it. Fixed 2026-12-09: with no pile to build by, it is planned in the base. On Oil Rush A, USA and China still never captured oil derricks: The End of Days builds their barracks by a supply pile too, and the capture upgrade needs one. Fixed 2026-12-12: such buildings go in the base as well. Not looked into yet.

**What the ZH2 AI has so far (progress against the target architecture above)**

| Area | State |
|---|---|
| Cheats (money, map hack) | Done, Phase 0 |
| Map analysis (lanes, areas for unmarked maps), debug overlay | Done, Phase 1 |
| Economy: loans, request order, saving for queued buildings | Done (2026-12-03); request order is part of gap 1 |
| Counter-compositions from what it has seen | Done, first version |
| Attack memory (drop failing routes and teams) | Done |
| Retreat instead of feeding units | Done |
| Capture instead of shooting | Done, first version |
| Stealth tactics | Step 1 of 4 done |
| Regroup, power timing | Tried and shelved |
| Build planning (goals, prerequisite chains) | **None**: the scripts' order only (this review) |
| Strategy layer (economy vs tech vs expand vs attack), personalities | Not started (Phase 3) |

**Options for build planning**
- **A. Prerequisite resolution (small, fits now).** When the building, team or upgrade the AI wants can't be made because a prerequisite building is missing, it builds the prerequisite first, recursively (Strategy Center needs a War Factory, which needs a Supply Center...), using the build list's spot for it or the nearest legal spot in the base. A request that is blocked no longer holds up the others. Fix the retail `canMakeUnit` bug too. The scripts still choose the goals; the AI works out how to reach them.
**Chosen: A** (user, 2026-12-09), done the same day: `ZH2AIPrereqs.*`. In 12 Hard AI-vs-AI games the outcome didn't change: the stalls there came in bases already collapsing, with no money to rebuild. With buildings destroyed on purpose (`ZH2_TEST_KILL`), the scripts rebuilt the War Factory and Strategy Center themselves within a minute, so the fix mostly unblocks requests stuck behind such a building and stops the AI saving for something it can't build yet. On Oil Rush A, China's AI now earns (44k by minute 12, was 0); USA still never captures derricks there. Replays deterministic.

- **B. Goal planner (Phase 3 start).** C++ picks goals itself (tech to the Strategy Center by minute N, a second War Factory when rich, an Airfield against an enemy without anti-air...) and plans each one's chain from the INI prerequisites. That replaces the "Base Building" scripts per faction and general. Much bigger, and it should come with the strategy layer.

## Decisions and constraints

- **Challenge / Spec Ops maps stay as they are for now.** Their opponents are map-scripted, so the cheat removal and the new AI apply to **skirmish** only. They may be moved over later.
- The pathfinding work (big-tank hesitation and wiggle) is a separate effort in `AIPathfind.cpp` and `Locomotor.cpp`. Phase 1 builds on the same files, so coordinate with it.
- Commit only when asked, locally, never push. Install only after approval, with the game closed.

## Phase 0 findings: the AI's free money (skirmish script library)

Source: `Data\Scripts\SkirmishScripts.scb`, decoded with a script dumper. That's 155 `PLAYER_GIVE_MONEY` actions, all given to the AI's own player:

| Script group | When | Amount |
|---|---|---|
| World State Detection: "AI Bonus Early / Mid / Late / Really Late" | Hard, on the `_ESCALATION` counter (~5 / 20 / 40 / 75 min) | 10k (5k for some generals) / 10k / 15k / 20k |
| Base Building – Hard: superweapons, palace, black market, prop center, strategy center, supply drop zones, internet center, war factory, supply defences, tunnels | Hard, when it decides to build one | 1k–7k each |
| Base Expansion: "Base Expand Start" | Normal and Hard, each expansion | 3.5k–4k |
| Team Behaviors: "Hacker Enter IC" | all difficulties | 750 |
| Paper Work: "Give AI money to cover bug" | all, once at start | 2,200 USA / 1,600 China / 200 GLA |

The "cover bug" grant refunds the starting dozer or collector the AI has to pay for, which the human gets free. It's equalisation, not a cheat, so it is **kept**.

**No AI cheats, always on** (no setting; ZH 2.0 features have no off switches). It applies in **skirmish** only:
- "AI Bonus" gifts are blocked.
- Build money becomes a **loan**: the AI gets it and repays it from its next income.
- The "cover bug" refund is kept.
- Campaign and challenge maps are left untouched.

Code: `GeneralsMD/.../GameLogic/AI/ZH2AI.cpp`, with hooks in `ScriptActions::doGiveMoney`, `Money::deposit` and `ScriptEngine::executeScript`.

Lesson from the first version: blocking the build money outright **stalled the AI**. A Hard build script does "disallow other builds → give money → build X". When X could not be paid for, the build failed and the "allow build" flag never came back, so the AI stopped building after its barracks. With loans, the scripted build order still works, but the AI's total spending is limited to its real income. Later phases replace the scripts.

## Phase 0 findings: difficulty bonuses (none in skirmish)

- **`OBJECT_ALLOW_BONUSES` and the solo health/weapon bonuses** (`HumanSoloPlayerHealthBonus_*`, `AISoloPlayerHealthBonus_*`, `WEAPONBONUSCONDITION_SOLO_AI_*`) are applied in `Player::friend_applyDifficultyBonusesForObject` only when `isInSinglePlayerGame()`, which is `GAME_SINGLE_PLAYER` (campaign and challenge maps). Skirmish is `GAME_SKIRMISH`, so they never apply there. The skirmish script library doesn't use the action either. No change; campaign and challenge maps keep them on purpose.
- **Build cost and time** (`ThingTemplate::calcCostToBuild` / `calcTimeToBuild`) depend only on general/upgrade modifiers, power, and the player's handicap. Skirmish never sets a handicap (it's read only from map player dicts). The AI pays full price and waits full build time.
- **Generals' points:** the AI buys sciences only with points it earned (`AIPlayer::doUpgradesAndSkills`). No script grants it sciences, rank or skill points.
- **What difficulty does change** (behaviour, not cheats, left alone): which scripts run (Easy/Normal/Hard flags), supply trucks per depot (`ResourceGatherers*`), how squads pick victims (random / closest / focus fire), and Easy doesn't focus fire.
- The skirmish scripts use no other freebies: no object creation, map reveal, upgrade or science grants. Full action list checked (2026-12-02).

## Phase 0 findings: the AI's map hack (fixed)

The retail skirmish AI read the human's whole army through the shroud:
- **Counter-building**: ~200 `PLAYER_HAS_OBJECT_COMPARISON` conditions on "<This Player's Enemy>" counted every tank, aircraft, infantry, base defence and superweapon on the map. That decided which counter teams the AI built. `PLAYER_HAS_COMPARISON_UNIT_TYPE_IN_TRIGGER_AREA` checked what stood in the human's own base (`EnemyInnerPerimeter`: Paladins, Overlords, Patriots, ...).
- **Superweapons and generals' powers** (`SKIRMISH_FIRE_SPECIAL_POWER_AT_MOST_COST` → `AIPlayer::computeSuperweaponTarget`) aimed at the richest spot among every enemy object, seen or not.
- **Hunt** (`TEAM_HUNT`, the AI's main attack order) sent teams to the closest enemy anywhere on the map. The code comment says "we want to find everything".
- **Area alerts** (`SKIRMISH_VALUE_IN_AREA`, combat zone and base perimeter checks) and **expansion safety** (`AIPlayer::isLocationSafe`, used for `SUPPLY_SOURCE_SAFE` and base building) counted enemies under fog.

Now (skirmish AI in skirmish and LAN games, not campaign or challenge maps; always on):
- The AI knows an enemy object while it **sees** it (not stealthed), or a **building it saw before**. That's the same ghost building the human sees under fog. It's taken from the engine's per-player shroud and "ever seen" data.
- For **counts** it also remembers enemy units it saw in the **last 2 minutes**. Superweapons always count, since every player sees their countdowns.
- **Superweapons and powers** aim at the best spot among what the AI knows. If it knows nothing worth hitting, they go blind at the enemy's **start position**, which is public on skirmish maps.
- **Hunt** goes for the closest enemy it knows. Otherwise it scouts: it targets the enemy object closest to the enemy's start position, which leads the team into the base.
- Every half second each skirmish AI "looks around". That records sightings and keeps the engine's "ever seen" flag current for it.
- Code: `ZH2AI.*` (`zh2AIKnowsObjectNow`, `zh2UpdateAIKnowledge`, `zh2FairSuperweaponTarget`, `zh2FairHuntVictim`, `zh2KnownToFilter`). Hooks are in `ScriptConditions.cpp` (three conditions, which are no longer cached for the AI), `AIPlayer.cpp` (superweapon target, `isLocationSafe`), `AIStates.cpp` (`AIHuntState::update`) and `GameLogic.cpp` (per-frame look and reset).

Known limits, left for later phases:
- `PLAYER_BUILT_UPGRADE` on the enemy (GLA Camouflage, TOW missiles) still reads the human's upgrades directly. These are minor, and the upgrades are soon visible in combat.
- Enemy base location comes from start positions. On maps with more than 2 start positions this is more than a human knows before scouting.
- The unit memory is not saved: after loading a save the AI forgets units it saw (buildings stay known).
- Unit auto-targeting (`AIUpdateInterface::getNextMoodTarget`) lets AI units pick targets in fog within their weapon range (retail adds `UNFOGGED` only for humans). That matters for long-range artillery. Not changed yet: it's unit micro, not strategy knowledge, and needs in-game testing.
- Behaviour to watch: counters now start when the AI sees the threat and stop about 2 minutes after it last saw it. The expansion check "enemy has 2+ supply buildings" only fires once the AI has seen them, so the AI may expand later.

## Other ZH 2.0 ideas (not AI)

- **Campaign hub:** a new campaign menu with mission select for Generals and the Zero Hour campaigns. It would track per-profile progress for each mission and its best difficulty, let you replay any unlocked mission at a higher difficulty, and run the original Generals missions on the ZH engine, so they get the better controls and features.

## Status

- 2026-11-29: roadmap written. Phase 0 money cheats found and removed in skirmish (gifts blocked, build money as loans). There is no off switch, by the fork rule.
- 2026-12-02: Phase 0 checks finished. There are no difficulty bonuses in skirmish (only campaign and challenge maps have them). The AI's map hack is removed in skirmish: counts, superweapon aim, hunt, area alerts and expansion safety now use only what the AI has seen. Installed as `generalszh_test.exe` on 2026-12-02, not yet tested in game.
- 2026-12-02: skirmish Observer slot added, so you can watch AI-vs-AI games by hand (full map view, no stats recorded). This is a first step towards the baseline. ZH 2.0 logic also runs in LAN games now, and LAN only lists hosts with the identical build. Installed as `generalszh_test.exe` on 2026-12-02 (previous build kept as `generalszh_test.prev.exe`), not yet tested in game.
- 2026-12-02: AI-vs-AI match runner built (`ZH2\tools\ZH2_mod\match_runner.py`, engine `-zh2match`): headless matches at ~100x speed, win-rate summary, and a determinism check that replays each match. First baseline, Tournament Desert, USA vs China (both Hard), 8 matches up to 45 min: China 5 wins, USA 1, 2 timeouts; average 29 game minutes; China captured ~1.5 buildings per game; all 8 replays deterministic. Phase 0 is done.
- 2026-12-02: first AI-vs-AI watch found units shooting buildings while a Comanche or Humvees killed them (hunt undid the mid-fight retarget; outranging attackers were ignored). Fixed, committed and installed. Phase 0 still needs the baseline measurement (AI-vs-AI test matches).
- 2026-12-03: why USA loses (Phase 0 baseline, 40 Hard matches, all factions). The original AI is already weak for USA: with every ZH2 change off, USA won 2 of 16. Causes found: loan repayment took all income (an expansion loan left USA with no income for minutes); the AI spent every dollar on units, so queued buildings waited; and the newest build request always went first, so Patriot and expansion requests kept the Strategy Center waiting from minute 5 to 13, and the Supply Drop Zones were never built. Fixed: repayment takes half of income, the AI saves up for its queued building, and builds in request order. Result: USA 5 of 28 wins (was 3; Air Force 3 of 7, was 0), every replay deterministic. The rest of the gap is early-game pace and faction design (Chinook income about 890/min vs a China truck about 1,160/min; a 2000 supply centre): Phase 2 work. GLA being strong is accepted.
- 2026-12-03: Phase 1 started: maps without AI markings. The skirmish scripts launch attacks only from the map's "OuterPerimeter<n>" area and attack along its "Center/Flank/Backdoor<n>" paths. Every official map has them; of the 143 downloaded maps, 14 lack the paths and 10 of those also lack the areas, and there the AI armies never left home. Now missing areas are made from the start positions at game start, and missing paths use ground lanes worked out from the pathfinder grid (`ZH2_LANES_DUMP` + `ZH2\tools\ZH2_mod\lanes_png.py` draw them). Six such maps, 3 line-ups, 2 seeds, 30 min: games decided rose from 9 of 36 to 17 of 36 (Arena of War 0 to 5 of 6, Liquid Gold 0 to 3 of 6), all replays deterministic. All 14 such maps, 84 matches (installed 2026-12-03 as `generalszh_test.exe`): 7 play out properly (4 to 6 of 6 games decided, 11 to 23 min); Make Make 4 barely (1 of 6); on 6 maps (Cobalt Rush and the five "[NMC]" maps) the AIs build nothing at all, not even with 10,000 cash and a dozer. Cause unknown: not checked whether the original game behaves the same there. Installed 2026-12-03 and played in game.
- 2026-12-03: AI debug overlay done (Ctrl+Alt+O, single player, replays and observers): areas, map paths and analysed lanes, each computer player's teams with where they are heading, and a panel with money, debt, enemy, the building it saves for and team count. It only reads state (no lane computing, no enemy re-pick), and replays stay deterministic. Tested in game at 4K. Phase 1 is done, apart from the maps where the AI builds nothing (Cobalt Rush, the five "[NMC]" maps; not investigated) and Make Make 4.
- 2026-12-03: the 6 maps where the AI built nothing lacked the skirmish AI sides ("Skirmish<faction>") a skirmish map normally carries, or had leftover "Plyr<faction>" editor sides. The game then quietly made those AI slots human players without an AI. Now the missing sides are made and loaded with the AI script library (maps with their own sides unchanged: Tournament Desert played identically). All 14 unmarked maps, 84 matches, all replays deterministic: 12 maps play out (the five "[NMC]" maps now build 45 to 59 buildings per game and fight); Make Make 4 still builds little (not looked into); Cobalt Rush has no supply sources at all, so the AI builds little. Installed as `generalszh_test.exe` (commit ea4f64e0).
- 2026-12-04: Phase 2 counter-compositions, first version: when a skirmish AI queues an attack team, each unit slot can give up to half its units to a better counter against the army the AI has seen, scored from the weapon, armour, health and cost data (cost destroyed per cost lost, with a range penalty). Suicide units and heroes are never used, small special teams are left alone. Seen in tests: China Battlemasters to Dragons against infantry and Patriots, USA Paladins and Crusaders to Humvees against infantry-heavy armies, GLA Scorpions to Quad Cannons against air and to Toxin Trucks against infantry. A/B, 3 line-ups, 8 games per side: 21 wins with counters, 21 without; faction balance decides these AI-vs-AI games and the scripted armies are mixed. Replays deterministic. Not yet played against a human. Note: the A/B switches number the AIs from slot 1 (slot 0 is the observer).
- 2026-12-04: Phase 2 attack memory: each attack along an approach path is judged (cost lost vs enemy cost destroyed). A route that failed about twice against an enemy is swapped for the least-failing route the map has, and a team template whose attacks fail loses up to 60 production priority for a while. Seen in tests: China air waves moved from Center to Backdoor and tanks from Center to Flank after being wiped twice. A/B, 3 line-ups, 8 games per side (memory off for one side): 20 wins with it, 21 without, the same as the counters: in AI-vs-AI the faction balance decides (GLA beats both, China beats USA). Replays deterministic. Not yet played against a human, which is where a fixed defence on one route should show the difference.
- 2026-12-04: attack-move traffic jams fixed (pathfinding). A unit that stopped on an attack-move to fight still counted as "moving", so vehicles behind it waited as long as the fight lasted and stood under fire; a vehicle boxed in while turning waited for good. Now a stopped blocker counts as parked and gets driven around, and a boxed-in turn repaths after 2 s. AI-vs-AI attack-move test with the AIs playing by human rules: jam time 720 s to 338 s, longest jam 92 s to 5 s; replays deterministic, no performance cost. Installed with the smarter skirmish Random (commit 7a5741ee). Phase 2 as planned (counters, dropping failing attacks, retreat) is done; what is left of it is squad tactics (point 4 of the target architecture).
- 2026-12-06: regroup before engaging, tried twice and shelved. Version 1 (waves stopped to gather when the front met any known enemy) lost its A/B 15–19 over 48 games: waves standing near enemy armies got caught, and its team-wide orders reached GLA units inside a tunnel and crashed the game (a retail bug: `AITNGuardOuterState::update` used a missing attack state; fixed with a null check and kept). Version 2 gathered only outside static defences' weapon range: no crash, every replay deterministic, but it fired only 6 times in 48 games, because waves mostly meet armies rather than defences, and won 20–20. Removed; the patch is kept in `ZH2/shelved/ai-regroup.patch`. Next: time general powers with attacks.
- 2026-12-06: general powers timed with attacks, tried and shelved. Strike powers the scripts asked to fire were held until one of the AI's attack waves was in contact, then fired at the best known enemy spot near its front (own units under the strike counted against it); after 3 minutes without contact the script fired them as before. A/B, 4 line-ups (one with the Air Force general) x 8 games x both sides, every replay deterministic: wins 22-22; timed strikes 158 vs 188 untimed (holding cost about 15% of uses), and the known enemy value under a strike averaged 4,185 vs 7,107: the scripts' targets, clusters in the base, are worth more than the armies at the front (strikes with an attack: 3,687). Strikes on own units 2 vs 6. Removed; the patch is kept in `ZH2/shelved/ai-power-timing.patch`. Squad tactics left: avoid static defences, flank along the analysed lanes, raid supply lines.
