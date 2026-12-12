# Zero Hour 2.0

An unofficial, modernized *Command & Conquer: Generals – Zero Hour*: modern RTS controls, a skirmish AI that thinks instead of following scripts, smoother units, high refresh rates and reliable multiplayer.

> **Unofficial.** Zero Hour 2.0 is a fan project. It is not made, endorsed or supported by Electronic Arts, and it is a modified version of the game, not the original. It is also not part of [TheSuperHackers/GeneralsGameCode](https://github.com/TheSuperHackers/GeneralsGameCode), which it is built on. You need your own copy of Zero Hour (Steam or EA app).

It doesn't keep compatibility with the original game: multiplayer, replays and saves work only with the same Zero Hour 2.0 build.

## What's new

### Controls
- Shift+click order queue, for building too: placed buildings are shared among the selected builders
- Patrol (P)
- Ctrl+Q / Ctrl+W: next unit / building with an upgrade available
- Idle-worker button skips GLA Workers on supply runs
- Hotkeys list in Options
- Space skips cutscenes

### Units
- Smart targeting: dangerous enemies first, wounded ones finished off, disabled ones last
- Units switch to an enemy that can hurt them
- Smoother tank movement, no wiggle before driving off
- Wider group lanes; attack-move spreads into a front
- Vehicles drive through friendly infantry
- No traffic jams behind units that stopped to fight
- Stealth rework: detection per player
- Anti-air rework: guns no longer shred jets
- Paid general powers (C&C 3 style)
- Campaign powers in skirmish: Napalm Strike, Black Market Nuke, Terror Cell

### Skirmish AI: it thinks instead of following scripts
- Plays any map: finds its own bases, approaches and chokepoints, no AI zones needed
- Fights fair: sees only what it has scouted, gets no free money
- Plans its build: saves for what it needs, builds missing requirements first
- Reads you: counters the units you field, taking armour, splash and range into account
- Fills Humvees and Battle Buses with infantry that counters you
- Learns from battle: pulls back losing attacks, stops attacks that keep failing
- Defends where you attack it
- Bases face the enemy and differ every game
- Captures buildings with upgraded infantry
- Works on oil-only maps without supply piles

### Single player
- Spec Ops screen on the world map, with a game speed selector
- Nation Tour: generals are your lives, Leang is the finale
- Campaigns menu: all campaigns, Generals campaigns included
- Leang playable in skirmish
- Observer slot in skirmish
- Random USA / China / GLA

### Graphics
- Native refresh rate, smooth motion at 120 Hz+
- Higher camera; last zoom height remembered
- FPS counter and frame-time graph (Ctrl+Alt+F)

### Multiplayer
- Networking on Valve's GameNetworkingSockets: no more freezes after a lost packet, the game goes on when the host leaves
- Play over the internet by IP; the router's port is opened by UPnP when it can be
- After a match everyone returns to the same lobby
- LAN game speed selector (1.0–2.0x), picked by the host
- Only identical Zero Hour 2.0 builds and mods play together; a translated mod still counts as the same

### Mods
- MODS button in the main menu
- Engine strings overridable per language

### Bug fixes
- Terrain no longer cut off on wide screens or with a high camera
- EMP'd units and unpowered buildings no longer glow yellow on dark maps
- Building placement checks round objects as circles, not squares
- Buildings queued with Shift are no longer refused when the builder arrives
- Crash in guarding units (e.g. GLA tunnel guards) fixed
- Stutter when the AI searches for a building spot fixed

### For developers
- Headless AI-vs-AI match runner with replay check
- Built-in profiler
- AI debug overlay (Ctrl+Alt+O)

## Status

Work in progress, played and tested by its author. There are no release builds yet: build it yourself.

## Building and installing

Windows, Visual Studio 2022 or newer (or its Build Tools) with the C++ workload, Python 3.

1. Build GameNetworkingSockets (the multiplayer library) once, with [vcpkg](https://github.com/microsoft/vcpkg) cloned and bootstrapped: `powershell -ExecutionPolicy Bypass -File ZH2\tools\install_gns.ps1 -VcpkgRoot <vcpkg folder>` (10-20 minutes; it goes next to the checkout, in `vcpkg-installed-zh2`).
2. Build the game: `powershell -ExecutionPolicy Bypass -File ZH2\tools\build_zh.ps1`. The exe is `build\win32\GeneralsMD\Release\generalszh.exe`.
3. Build the data (menus, strings, unit changes) from your own game files and install it: `python -I ZH2\tools\ZH2_mod\package.py --install`. It finds Zero Hour in your Steam libraries, or set `ZH2_GAME` to its folder.
4. Copy the exe into your Zero Hour folder under a new name, for example `generalszh_zh2.exe`, and start that. Keep the original `generalszh.exe`.

The data is generated from the game's own archives on your PC, so this repository contains no EA game data.

Developer guide: [`ZH2/DEVELOPMENT.md`](../ZH2/DEVELOPMENT.md). Fork rules: [`ZH2/FORK_GUIDELINES.md`](../ZH2/FORK_GUIDELINES.md).

## License

GPL-3.0 with Electronic Arts' additional terms, like the original source release: see [`LICENSE.md`](../LICENSE.md). Command & Conquer, Generals and Zero Hour are trademarks of Electronic Arts. This project is based on [TheSuperHackers/GeneralsGameCode](https://github.com/TheSuperHackers/GeneralsGameCode); thanks to everyone who works on it.
