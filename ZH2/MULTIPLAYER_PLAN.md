# ZH 2.0 multiplayer on GameNetworkingSockets: plan

Status: **phases 0-5 done** except phase 5's real game between two homes (2026-12-12, results in sections 7-14; work on branch `zh2-net-gns`, merged into zero-hour-2.0). Phase 9 started: the `-zh2nettest` spike and the no-GNS build fallback are gone. Next: phase 6. Backlog at the end of section 5. Linked from `DEVELOPMENT.md` section 6.

Goal (section 0 of `DEVELOPMENT.md`): replace the raw UDP transport, LAN broadcast lobby and GameSpy-era online code with Valve's GameNetworkingSockets (GNS), and make the lockstep game desync-free and resilient. ZH 2.0 doesn't need retail compatibility; LAN games already only list identical builds (`ZH2NetworkTag.*`).

## Decisions (user, 2026-12-08)

| Question | Choice |
|---|---|
| Topology in a match | **Host relays.** Every player connects only to the host, who forwards commands. Only the host must be reachable; 1v1 has no extra hop. |
| First internet version | **LAN + direct IP.** Joiners type the host's IP:port (host opens one UDP port, or everyone uses a VPN such as Radmin/ZeroTier). A lobby/NAT server is a later phase. |
| GameSpy Online button | **Hide the button, keep the code** (no merge conflicts with upstream, who still fix it). |
| Reconnect | **Replay catch-up:** the returning player reloads and fast-forwards through the host's command log, then rejoins live. |

## 1. Today's networking (map)

All in `Core/GameEngine/{Include,Source}/GameNetwork/` (about 40,000 lines with GameSpy), plus ZH menus in `GeneralsMD/.../GUICallbacks/Menus/`.

**In-game (lockstep)**
- `Network.cpp` (`TheNetwork`, made by `NetworkInterface::createNetwork()`): lockstep driver. `update()` runs every engine tick; `timeForNewFrame()` paces logic frames by `QueryPerformanceCounter` and slows 10% when the run-ahead cushion is thin; `isFrameDataReady()` gates `GameLogic`. Run-ahead and frame rate change by `NETCOMMANDTYPE_RUNAHEAD` commands that execute on a set frame.
- `ConnectionManager.cpp` (2,600 lines): one `Connection` per slot, `FrameDataManager`/`FrameData` per slot (commands per frame, command counts in `NETCOMMANDTYPE_FRAMEINFO`), run-ahead metrics, disconnect handling with `DisconnectManager` (vote screen), file/map transfer (`FileTransfer`, `NETCOMMANDTYPE_FILE*`), chat. Already supports **relaying** through a "packet router" slot (`m_relayedCommands`, `relay` mask on sends), which the host-relay topology can build on.
- `Connection.cpp`: per-peer queue of `NetCommandRef`s, its own reliability: commands that need acks are resent every `m_retryTime` until `ACKSTAGE1/ACKBOTH` arrives.
- `NetPacket.cpp`, `NetPacketStructs.*`, `NetCommandMsg.*`, `NetCommandList.*`, `NetCommandWrapperList.*` (splits commands too big for one packet): the wire format, about 1,100-byte UDP payloads (`MAX_UDP_PAYLOAD_SIZE`).
- `Transport.cpp`: "a thin layer around a UDP socket, with queues": fixed 256-entry in/out arrays, `queueSend(ip, port, buf, len)`, `doSend`/`doRecv`, magic `0xF00D` + CRC check, debug latency/loss injection, bandwidth stats. `udp.cpp`: Winsock wrapper. Game port fixed at **8088** (`LANAPICallbacks.cpp`, `NETWORK_BASE_PORT_NUMBER`), lobby port **8086** (`LANAPI.cpp`), so two instances can't run on one PC.
- Desync detection: `GameLogic` sends `MSG_LOGIC_CRC` every `GameInfo::getCRCInterval()` frames and compares (`GameLogic.cpp` ~2660); on mismatch it only flags `TheNetwork->setSawCRCMismatch()` and the game shows a message. No data is collected.
- No reconnect: a dropped player is gone (disconnect screen, vote, `DESTROYPLAYER`).

**LAN lobby**: `LANAPI.cpp`, `LANAPIhandlers.cpp`, `LANAPICallbacks.cpp`, `LANGameInfo.cpp`: fixed-size `LANMessage` structs over UDP broadcast/unicast on port 8086 (announce game, join/accept/deny, slot options, chat, start). On start it creates `TheNetwork`, `initTransport()` on 8088, `parseUserList()`. Direct connect (`NetworkDirectConnect.cpp` → `LANAPI::RequestGameJoinDirectConnect(ip)`) is the same LAN protocol unicast to an IP.

**Online (GameSpy)**: `GameSpy/*` (peer/buddy/persistent-storage/ping/results threads), `NAT.cpp` + `FirewallHelper.cpp` (port probing/NAT negotiation that hands a ready `Transport` to `TheNetwork->attachTransport`), `StagingRoomGameInfo.cpp`, `GeneralsMD/.../GameSpy*.cpp`. ZH 2.0 can't play retail players there anyway.

**ZH2 today**: `ZH2NetworkTag.*` adds `Z2=<CRC of exe + INI>` to the game options string; LAN lists only identical builds. Mods change the tag.

**Upstream (TheSuperHackers), 2026-12**: no plan to replace the transport (no GNS issue). They keep retail compatibility, so their network work is fixes and hardening: open PRs #3756/#3766 (validate slots in disconnect/leave commands), #3631 (disconnect bug), #3769 (ALL_SLOTS constant), #3111 (debug direct-connect start options), #3010 (self-healing NAT), #3166 (configurable GameSpy host), #3036 (remove Online IP option); issue #233 (lower the 10-frame/333 ms minimum run-ahead; a contributor has working code). Consequence: they keep editing `ConnectionManager`, `DisconnectManager`, `NAT`, `LANAPI`; we hook, not rewrite, those files, and take their fixes (especially #233) instead of doing our own.

## 2. GameNetworkingSockets: facts that matter

- **License** BSD-3-Clause. Latest v1.6.x ("native ICE client out of beta" in 1.6.0).
- **Features**: connections over UDP with reliable and unreliable messages, fragmentation, encryption and authentication per connection, message **lanes** (priority/weights; reliable messages are ordered per lane), poll groups, built-in fake lag/loss for testing, IPv4/IPv6.
- **Dependencies**: protobuf (and Abseil for protobuf 22+), plus one crypto backend: OpenSSL 1.1.1+, libsodium, or Windows **bcrypt** (no extra library). C++17 for files that include protobuf; our build is C++20, so fine. vcpkg port `gamenetworkingsockets` (features `ice`, `webrtc`, `libsodium`). The docs only show x64 builds; **x86 (32-bit) is not documented** and must be proven in phase 0 (vcpkg triplet `x86-windows-static-md`, or the manual Windows build). If x86 fails, fallback: build GNS from source with bcrypt and a pinned protobuf in our CMake.
- **P2P / NAT** (open-source build): a native ICE client, compiled in by default, with STUN and TURN support (TURN since 1.6.0). The **app must provide signalling** (a channel that delivers small messages between the two peers, through a server that can push to clients; the repo has a trivial signalling server example). **Steam Datagram Relay is Steam-only**, so for symmetric NATs we need our own TURN server (e.g. coturn).
- **Threading**: GNS runs its own service thread for socket I/O, retransmission and timeouts; the API is thread-safe. The app polls from its thread: `ReceiveMessagesOnPollGroup`, and `RunCallbacks()` for connection status changes. That fits the frame loop: poll once per engine tick where `Network::update()` / `LANAPI::update()` run today. Sends never block the game.

## 3. Design

### 3.1 Module and seam (`FORK_GUIDELINES.md` 3a)
New files, Core: `ZH2Net.h/.cpp` (GNS init/shutdown, config, logging into `DEBUG_LOG`), `ZH2NetTransport.h/.cpp` (the in-game transport), later `ZH2NetLobby.*`, `ZH2NetDiscovery.*`, `ZH2NetReconnect.*`, `ZH2NetDesync.*`. Third-party code via `cmake/gns.cmake` (like `cmake/gamespy.cmake`).

The seam is `Transport`: `ConnectionManager`, `Connection` and `LANAPI` only use `init`, `update`, `doRecv`, `doSend`, `queueSend(ip, port, buf, len)`, the `m_inBuffer` array and the stats. Step one keeps that interface and puts GNS under it: a `// ZH2:` hook in `Transport.cpp` forwards to `ZH2NetTransport` (one connection per peer address; `queueSend` becomes a GNS send, received messages fill `m_inBuffer` as before). Everything above (`NetPacket`, frame data, run-ahead, disconnect screen, map transfer) keeps working unchanged. Then, step by step, the parts GNS does better move over: Connection's own ack/resend gives way to GNS reliable messages, and the 1,100-byte packet limit and `NetCommandWrapperList` splitting become unnecessary (GNS fragments up to 512 KB).

Lanes per connection: 0 = lockstep commands and frame info (reliable, highest priority), 1 = chat/lobby/control (reliable), 2 = bulk (map transfer, desync dumps, reconnect log; reliable, low weight so it never delays commands), unreliable for pings/keep-alive.

### 3.2 Topology: host relays
Clients connect to the host only; the host forwards each command to the others (the retail packet-router relay already exists in `ConnectionManager`). The host is the packet router. Benefits: one reachable machine for direct IP, one place that holds the full command log (reconnect, desync reports), one authority for disconnect decisions. Cost: an extra hop for client-to-client commands in 3+ player games; the lower run-ahead (upstream #233) more than pays for it. Host migration is not planned; if the host leaves, the game ends (as retail with the packet router mostly does).

### 3.3 Lobby and discovery
- **LAN discovery**: GNS has none. A small UDP broadcast beacon (`ZH2NetDiscovery`): hosts broadcast "game name, players, map, `Z2` tag, GNS port" a few times a second; clients list matching tags. This is the only raw UDP left.
- **Lobby**: joining opens the GNS connection to the host immediately; the lobby messages (join/accept, slots, options, chat, start) travel on it, reliable. First version may simply carry the existing `LANMessage` structs over GNS so `LANAPIhandlers.cpp` stays as is; the broadcast lobby protocol goes away.
- **Direct IP**: the retail Direct Connect screen (`NetworkDirectConnect`) becomes "join by IP[:port]"; the host shows its address and port. Port configurable (`Options.ini` `ZH2NetPort`, default 8088), which also allows two instances on one PC.
- **The game connection is the lobby connection**: no second socket and no port 8088 handshake at start.
- **GameSpy**: the Online button is hidden in ZH 2.0; GameSpy code is left untouched.
- **Later (phase 8)**: a lobby/signalling server on a small VPS (game list, chat, ICE signalling) plus a TURN server, so nobody has to open ports. Then the topology can stay host-relay (clients ICE to the host only).

### 3.4 Desync handling
Lockstep stays (deterministic logic + identical builds); the work is to catch and explain desyncs:
- On a CRC mismatch, every player writes `ZH2_CRC_DUMP`-style dumps for the mismatching frame (the per-object dump already exists) and sends them to the host on the bulk lane; the host saves all of them with the replay in `Replays\Desync\<date>\`, and everyone sees a clear message instead of the retail text. Diffing the dumps names the object/player that differs.
- The `Z2=` tag stays the gate (same build, same data, same mod).
- More frequent CRC checks in ZH 2.0 games (retail interval is coarse) once the transport is cheap enough; measured, not guessed.
- Known risk to keep watching: floating-point differences between CPUs (SSE2 build helps; the match runner `--check` only catches same-machine non-determinism). A two-PC test is part of every phase from 2 on.

### 3.5 Reconnect: replay catch-up
- The host keeps the full command log (it relays everything anyway; it is the replay data).
- A dropped client gets a grace period (e.g. 60 s, game pauses or keeps running with the player idle; to decide with a prototype) and can rejoin with the same identity.
- On rejoin: the client loads the map with the original game settings, receives the command log on the bulk lane, and runs the logic with no rendering and no frame cap (like the cutscene skip / replay fast-forward) until it reaches the live frame, then switches to normal lockstep. The others keep playing; the host buffers live commands meanwhile.
- Speed: the headless match runner does ~100x real time; with the client loaded, expect tens of times faster, so roughly a minute for a 30-minute game. Measure in phase 7.
- Savegame transfer was rejected: ZH 2.0 state (order queues, patrol, AI retreat/attack memory) isn't in savegames, so it would desync.

## 4. Testing
- **Two instances on one PC**: configurable port, plus command-line options to skip the menus: `-zh2host <port>` and `-zh2join <ip:port>` with a map and slots, so a script can start a 2-player game without clicks.
- **Network match runner**: extend `ZH2MatchRunner`/`match_runner.py` to start a host and N clients headless, each with AI players in their slots, play over GNS, and compare CRCs every frame; with GNS fake lag/loss/jitter settings. Output: frames played, stalls, run-ahead, bytes, any mismatch with dumps.
- **Soak**: 30-60 minute 4-player games over loopback with 200 ms lag and 5% loss; then the same with a client killed and reconnecting.
- **Two PCs**: the user's PC plus another machine (or a VM) for real LAN, then direct IP over the internet.
- **Regression**: replays recorded in network games must play back with `-replay` without mismatch.

## 5. Phases (rough sizes: S = a few days, M = 1-2 weeks, L = 3+ weeks of sessions)

| # | Phase | Size | Done when |
|---|---|---|---|
| 0 | **Spike** (done 2026-12-08, section 7): build GNS x86 static, link into `generalszh`, a test option that connects two instances and exchanges messages | S | Two local instances talk over GNS; exe size and start-up checked |
| 1 | **In-game transport on GNS** (done 2026-12-08, section 8) behind `Transport` (`ZH2NetTransport`), configurable port, `-zh2host/-zh2join` test start, lobby still LANAPI | M | A full 2- and 4-player LAN game plays on GNS; replays match |
| 2 | **Network match runner** (done 2026-12-08, section 9) with fake lag/loss, CRC compare | M | Automated multi-instance AI games pass; used from here on |
| 3 | **Host-relay topology + GNS reliability** (done 2026-12-09, sections 10-12): clients connect only to host, Connection's ack/resend and packet splitting off in the GNS path, lanes; take upstream's lower run-ahead (#233) | M | Lower input delay measured; soak tests pass |
| 4 | **LAN lobby and discovery on GNS** (done 2026-12-10, section 13): beacon, lobby over the connection, map transfer on the bulk lane; Online button hidden | M | LAN play without ports 8086/8088 broadcast protocol |
| 5 | **Direct IP** (started 2026-12-11, section 14): join by IP:port screen (RU strings, 4K layout), host shows address | S | Internet game between two homes with one forwarded port |
| 6 | **Desync reports**: dumps collected from all players, saved with replay, clear message | M | A forced desync produces a diffable report |
| 7 | **Reconnect** by replay catch-up | L | A killed client rejoins a running 4-player game and stays in sync |
| 8 | **Lobby/signalling server + ICE/TURN** (VPS, coturn) | L | Play without opening ports; needs the user to run a server |
| 9 | **Clean-up**: old `Transport`/`udp` path and the LAN broadcast lobby deleted, one commit each, once nothing uses them | S | `git grep` shows no users |

Phases 1-5 give a complete, playable LAN/direct-IP multiplayer; 6-7 make it resilient; 8 is optional comfort.

**Backlog (2026-12-12).**
- Phase 5: a real internet game between two homes (the user; if it fails, the Direct Connect address line and the Ctrl+Alt+F network panel show why); two players behind one router with the same LAN address (needs two PCs); host names (DNS) in the address box.
- Network address auto-detect in Options: listen and announce on every interface at once (home LAN and a VPN such as Radmin together) instead of one chosen address.
- Network panel (`ZH2NetGraph`): keep sampling while the overlay is off, so the minute of history is there when it's turned on.
- Phase 9, the rest: the retail UDP/broadcast branches inside upstream files (`LANAPI::sendMessage`, `Connection` resend timing, frame grouping) are unreachable on GNS but stay until upstream changes them or a merge makes them cheap to drop (fork rule 3a: merge cost).

## 6. Risks and open questions
- ~~32-bit build of GNS and protobuf~~: works (phase 0). Open: how the trunk build gets it (section 7).
- **Upstream churn** in `ConnectionManager`, `DisconnectManager`, `LANAPI`: hooks only; re-check open PRs before each phase.
- **Determinism across CPUs**: not a transport problem, but the first real two-PC games will show it; the desync reports (phase 6) are the tool.
- **Mods**: the transport doesn't care about data; the `Z2` tag already includes the mod.
- **Russian/4K**: every new screen or message (direct IP, desync, reconnect) needs RU strings and a 4K check.

## 7. Phase 0 results (2026-12-08)

**Build.** vcpkg (`<dev>\vcpkg`, cloned from microsoft/vcpkg) builds GNS 1.6.1 with the native ICE client, OpenSSL 3, protobuf and abseil for 32-bit in about 8 minutes, with an overlay triplet `<dev>\vcpkg-triplets\x86-windows-zh2.cmake`: x86, static libraries, dynamic CRT (`/MD`, like the `win32` preset), release only. Installed to `<dev>\vcpkg-installed-zh2\x86-windows-zh2`:
```
vcpkg install "gamenetworkingsockets[ice]:x86-windows-zh2" --overlay-triplets=<dev>/vcpkg-triplets --x-install-root=<dev>/vcpkg-installed-zh2
```
Two traps, both handled:
- GNS defines `PROTOBUF_USE_DLLS` unless `Protobuf_USE_STATIC_LIBS=ON` (link errors on `__imp_...protobuf...`). The triplet passes it to the GNS port only. After changing a triplet, `vcpkg install` says "already installed": `vcpkg remove` the port first.
- GNS's installed package config finds protobuf with CMake's `FindProtobuf` module, whose target lacks abseil (link errors on `absl::log_internal`). `cmake/gns.cmake` loads protobuf's own config first (and points it at vcpkg's `protoc`, without which it reports not found), plus static OpenSSL.

The game finds it through `ZH2_GNS_ROOT` (CMake cache or environment); without it the build has no GNS and `-zh2nettest` says so. The exe grows from 6.8 MB to 11.0 MB (protobuf, abseil, OpenSSL).

**Code.** `ZH2Net.h/.cpp` (Core): `-zh2nettest "<spec>"` with `-headless` runs a host or a client after engine init (hook in `GameMain.cpp`, like `-zh2match`) and allows several instances, like `-replay`. Run from the game folder with the build exe and `-useCwd`:

*(The `-zh2nettest` harness below was removed on 2026-12-12, phase 9; `-zh2netgame` and `net_runner.py` replaced it. `ZH2Net.*` now only starts GNS.)*
```
generalszh.exe -useCwd -headless -mod none -zh2nettest "role=host;port=8090"
generalszh.exe -useCwd -headless -mod none -zh2nettest "role=join;addr=127.0.0.1:8090;count=300;lag=100;loss=5"
```
The client sends a 96-byte reliable "frame" message and an unreliable ping 30 times a second, then one 256 KB reliable message; the host echoes everything. GNS's own fake lag and loss apply in both directions of the client.

**Results** (two instances on one PC, loopback):

| Conditions | Reliable back in order | Round trip ms min / avg / p99 / max | Unreliable back | 256 KB message | Connect |
|---|---|---|---|---|---|
| none | 300/300 | 3.0 / 4.0 / 4.9 / 5.0 | 300/300 | intact, 2.1 s | 7 ms |
| 100 ms, 5% loss each way | 300/300 | 102 / 137 / 303 / 305 | 276/300 | intact, 2.2 s | 208 ms |
| 200 ms, 10% loss each way | 600/600 | 202 / 399 / 970 / 1070 | 482/600 | intact, 3.6 s | 410 ms |

No reordering or duplicates in any run, and the connection never dropped. What it means for the next phases:
- Reliable messages arrive once and in order even under heavy loss, so in phase 3 `Connection`'s own acks and resends can go.
- A lost packet costs about one extra round trip (the p99 column), as with any resend scheme; the lockstep run-ahead has to cover that.
- The 3-5 ms on loopback is mostly the test loop's 1 ms sleeps on both sides, not GNS.
- Bulk data is capped by GNS's default send rate (about 128 KB/s at the start). Map transfers and reconnect logs need `k_ESteamNetworkingConfig_SendRateMin/Max` raised on the bulk connection (phase 4/7).

**Open: how the trunk gets GNS.** Today it needs the local vcpkg install and `ZH2_GNS_ROOT`. Options for phase 1: switch `build_zh.ps1` to the repo's existing `win32-vcpkg` preset with `gamenetworkingsockets` in `vcpkg.json` (manifest mode, builds itself on a fresh machine), or keep the prebuilt folder. Recommended: manifest mode with the overlay triplet, so a clean checkout builds without manual steps.

## 8. Phase 1 results (2026-12-08)

**What changed.** The match transport (the one `ConnectionManager::initTransport` makes for every LAN game) runs on GNS; the LAN lobby's broadcast transport and GameSpy's NAT transport stay on UDP.
- `ZH2NetTransport.*` (Core) replaces only `Transport`'s socket calls: `zh2NetTransportBind/Write/Read` instead of `UDP::Bind/Write/Read`, and `Close`/`Forget` from `reset` and the destructor. `Transport`'s queues, packet format, CRC and statistics are unchanged, and so is everything above it. Hooks: 6 lines in `Transport.cpp`, 1 in `ConnectionManager::initTransport`; no header of upstream changed.
- One GNS connection per peer. Every message starts with the sender's game address (its slot's IP and port, 6 bytes), so a peer is known from its first message without a handshake; of two peers the higher address dials, the other accepts. Until a peer is connected, up to 256 messages for it wait.
- **Sent reliable.** The game resends unacknowledged commands only after 2 s (`Connection::m_retryTime = 2000`), so every lost UDP packet froze the match for about 2 s. Measured with GNS unreliable (same as UDP) and 5% loss: stalled 104 s of a 222 s run for 2 game minutes; with GNS reliable: 0.6 s. The game's own acks stay; its late resends are duplicates it already ignores. Phase 3 can now drop them.
- `ZH2_NET_VERBOSE=1` adds per-peer state, GNS counters and close reasons to the test output.
- Port: real LAN games keep 8088 (slots carry `NETWORK_BASE_PORT_NUMBER`), so a real LAN game uses GNS on UDP 8088. A configurable port comes with the lobby (phase 4/5): the LAN protocol doesn't carry ports.

**Test start without the lobby: `-zh2netgame`** (`ZH2NetGame.*`). Every instance gets the same spec and its index; human slots are observers on 127.0.0.1 with port `baseport+i`, the AIs fight, and every instance runs the real network loop headless (real time, paced by the network), compares CRCs like a LAN game and saves its replay. Hooks: `GameMain.cpp`, `CommandLine.cpp`, and the test game info in `GameLogic::startNewGame` and `RecorderClass::startRecording` (both looked for `TheLAN` or GameSpy). Run all instances at once from the game folder, for example 2 players:
```
generalszh.exe -useCwd -headless -mod none -zh2netgame "humans=2;me=0;map=Maps\Tournament Desert\Tournament Desert.map;ai=FactionChina:hard,FactionGLA:hard;seed=5;minutes=3;replay=<dev>/netgame/p0.rep"
generalszh.exe -useCwd -headless -mod none -zh2netgame "humans=2;me=1;<same spec>;replay=<dev>/netgame/p1.rep"
```
Windows trap: GNS can't reach 127.0.0.2 and up (dials time out), so all test players are on 127.0.0.1 and the test game info names the local slot (the game normally finds it by IP).

**Results** (one PC, Tournament Desert, 2 hard AIs, the players observe):

| Game | Result | Stalled | Run-ahead at the end | Traffic per player |
|---|---|---|---|---|
| 2 players, 3 min | in sync, 181.5 s | 0 s | 4 frames | 450-710 B/s |
| 2 players, 2 min, 100 ms lag | in sync | 0.1-1.2 s | 12 | 200-280 B/s |
| 2 players, 2 min, 5% loss, reliable | in sync, 122.4 s | 0.5-0.7 s | 4 | 445-705 B/s |
| 2 players, 2 min, 200 ms round trip + 5% loss | in sync, 137.5 s | 16.5 s | 21 | 140-185 B/s |
| 4 players, 4 min | in sync, 245.5 s | about 4 s (the start) | 4 | host 2-3.8 KB/s, others 0.7-1.3 KB/s |

The replays of the 4-player game (players 0 and 3) play back to 4:00 with `-replay` and no mismatch.

**Not tested yet.**
- A real LAN game through the lobby between two PCs (the lobby's port 8086 allows one instance per PC). It takes the same code path as the test game.
- Games where humans give orders (the test players only observe; their CRC and frame messages are the traffic).

**Left for phase 3:** the stalls with lag plus loss (run-ahead adapts slowly), dropping the game's own acks and resends, and the host relay.

## 9. Phase 2 results (2026-12-08)

**The runner: `ZH2\tools\ZH2_mod\net_runner.py`** (next to `match_runner.py`). It starts `--humans` instances of a build with GNS per game, each with `-zh2netgame` and its own ports, runs `--jobs` games at once, and collects one JSON line per instance (`zh2netgame-json:`, new in `ZH2NetGame.cpp`). Options: maps, AI line-ups, seeds, minutes, GNS fake `--lag` (one-way ms), `--loss` (%), `--jitter` (mean extra ms per packet, exponential, at most 4x, order kept), `--check` (every instance's replay played back with `-replay`). Output in `ZH2_runs\net_<timestamp>\`: `results.jsonl`, logs, replays, `summary.txt`; exit code 0 when every game passed.
```
python -I ZH2\tools\ZH2_mod\net_runner.py --exe <dev>\GGC-net\build\win32\GeneralsMD\Release\generalszh.exe --humans 4 --games 2 --lag 60 --loss 1 --check
```

**Desync reports.** On a CRC mismatch every instance writes the state breakdown of `ZH2CRCDump` (objects, players, partition, AI) for the frame it saw the mismatch on, to the file in `ZH2_CRC_DUMP_MISMATCH` (one ZH2 line in `GameLogic`'s CRC check). All players see a mismatch on the same frame, so the files can be diffed directly; the runner prints the first lines that differ. `--force-desync <frame>` is the self-test: the last player draws one extra logic random number on that frame. Result: caught 6 frames later, and the diff showed only the random seed differs, as it should.

**Results** (one PC, 3-minute games, AIs on hard, every replay played back clean):

| Games | Conditions | Result | Stalled per instance | Run-ahead at the end | Ping |
|---|---|---|---|---|---|
| 3 x 2 players, Tournament Desert | 100 ms one way, 2% loss, 20 ms jitter | all in sync | 10-14 s | 18-19 frames | 220-245 ms |
| 2 x 4 players, Tournament Desert, 2 AIs | 60 ms one way, 1% loss | all in sync | 12-16 s | 35 frames | 121 ms |
| 1 x 4 players, Fortress Avalanche, 4 AIs | 60 ms one way, 1% loss | in sync | 10-11 s | 26 frames | 120 ms |
| 1 x 2 players, forced desync on frame 300 | none | caught on frame 306 | 0 | 4 | - |

**What it shows for phase 3.** The transport keeps the games in sync, but the lockstep timing is poor under ordinary internet conditions: with a 120 ms round trip and 1% loss, 4 players stall 10-16 s in 3 minutes and the run-ahead (input delay) climbs to 35 frames, over 1 s. The run-ahead only grows after stalls and comes down slowly, and a lost packet in the game's own frame messages still costs a round trip. Phase 3 targets: run-ahead from measured ping and jitter (#233), the host relay, and the game's own ack/resend off the GNS path; the runner measures each step against these numbers.

**Still open.** The test players only watch, so there are no player commands in the traffic; a scripted-orders mode would add them. One PC only: every instance shares the CPU, and loopback has no real routing.

## 10. Phase 3, first part (2026-12-08): stalls and input delay

Measured with `net_runner.py --trace` (new: per instance one line a second with the run-ahead in use, the latency the host measured and the run-ahead it chose, stalled ms, GNS ping, and counters for the game's own resends, full receive buffers and refused sends). Two causes found and fixed; both make the phase 2 numbers much better.

**1. The send interval fed the input delay (feedback loop).** The game holds outgoing messages for `frameGrouping` = run-ahead x 1000 / fps / 2 ms (half again on the host) and measures latency as the time from sending a frame message to its ack, so the hold counts as latency. Higher latency gives a higher run-ahead, which gives a longer hold. With 4 players at 120 ms ping the measured latency climbed to about 1 s and the run-ahead to 34 frames. On GNS there is nothing to gain from holding messages (no Nagle, GNS repairs losses), so `ConnectionManager::setFrameGrouping` uses 1 ms when the match transport is on GNS (`zh2NetTransportOnGns`). Traffic goes up from about 0.5 to 2.6 KB/s per player, which doesn't matter.

**2. A packet encoding bug lost relayed frame messages (upstream bug, also in retail).** `NetPacket::addCommand` writes a frame message as a 1-byte "repeat" of the previous command when its ID and frame are the previous one's plus 1 and the relay matches, but `isFrameRepeat` didn't compare the player. The receiver decodes a repeat as the previous command's player. The host relays several players' frame messages in one packet, and since every player sends one per frame their IDs and frames often line up: player 2's message was read as player 1's, player 2's frame data was missing, and every player froze until the host's 2 s resend. Found by following one stall across the four logs: the host packed the message on time, and the receiver decoded the two messages around it but not it. Fix: `isFrameRepeat` and `isAckRepeat` compare the player ID (tagged `ZH2:` in `NetPacket.cpp`). It only uses the short form less often, so the packets still decode with any version. Upstream main (2026-12-07) still has the bug; it would make a small upstream PR.

Also: a `Transport` drops a received message when its 256-slot in-buffer is full; the GNS read now leaves the message in GNS until there is room (never seen full in the tests, counted as `inboxFull`). The test game keeps its connections open 3 s after the last frame, so a player one frame behind isn't left stalled.

**Results** (same games as section 9, 3 minutes, every replay played back clean, forced desync still caught):

| Games | Conditions | Stalled per instance: before / now | Run-ahead at the end: before / now | Traffic out |
|---|---|---|---|---|
| 3 x 2 players | 100 ms one way, 2% loss, 20 ms jitter | 10-14 s / 10.5-13 s | 18-19 / 13-14 | 0.2 / 0.85 KB/s |
| 2 x 4 players, 2 AIs | 60 ms one way, 1% loss | 12-16 s / 7-9 s | 35 / 10-11 | 0.5 / 2.7 KB/s |
| 1 x 4 players, 4 AIs | 60 ms one way, 1% loss | 10-11 s / 6-7 s | 26 / 10 | 0.5 / 2.6 KB/s |

Most of the remaining stalls come at the start (the run-ahead begins at 4 frames and adapts over the first seconds) and from GNS repairing a lost packet: in-order delivery holds every later message until the lost one is resent, about one round trip, twice for messages relayed by the host. The run-ahead is computed from the mean round trip, so these tails still stall.

**Next in phase 3:**
- Frame messages are tiny: send each one unreliable, and repeat the last few frames' messages in every packet, so a lost packet costs nothing instead of a round trip (a GNS lane of its own, with game commands still reliable).
- Start at a run-ahead based on the GNS ping measured during loading, instead of 4 frames, to remove the start stalls.
- Host relay at the connection level: clients only connect to the host (needed for direct IP in phase 5).
- Drop the game's own acks and 2 s resends on the GNS path.

## 11. Phase 3, second part (2026-12-08): lost packets cost nothing

**Redundant unreliable bundles** (`ZH2NetTransport.cpp`). After part 1 most stalls came from GNS repairing a lost packet: its reliable stream is in order, so one loss held every later message for about a round trip, twice when the host relayed. Now every game message gets a sequence number per peer and goes out twice: reliable as before (the backstop: the game resends only after 2 s, so nothing may be lost for good) and unreliable in a bundle with the last 3 messages to that peer (at most 1100 bytes, one UDP packet). A lost packet is made up by the next bundle, one frame later. The receiver delivers the first copy of each message and drops the rest; delivery can be out of order, which the game handles as it did with retail UDP. Wire format after the 6-byte address: kind 0 = `[seq 4][message]`, kind 1 = `{[seq 4][length 2][message]}` oldest first. Traffic about 1 KB/s per player with 2 players, 3.3 KB/s with 4. Trace column `recovered`: messages that first came as an older entry of a bundle (300-760 per player in a 2-minute 4-player game with 1% loss).

**Run-ahead floor from the GNS ping.** At the start the host had only its own latency and averaged it with zeros, so it set 4 frames and the game stalled while the real numbers came in. On GNS the latency it uses is now at least the highest ping plus one frame (`zh2NetTransportRunAheadLatency`, one ZH2 hook in `ConnectionManager::updateRunAhead`).

**Results** (3 minutes, every replay played back clean, forced desync still caught):

| Games | Conditions | Stalled per instance: section 9 / part 1 / now | Run-ahead at the end: section 9 / part 1 / now |
|---|---|---|---|
| 3 x 2 players | 100 ms one way, 2% loss, 20 ms jitter | 10-14 s / 10.5-13 s / **0 s** | 18-19 / 13-14 / **9** |
| 2 x 4 players, 2 AIs | 60 ms one way, 1% loss | 12-16 s / 7-9 s / **0-0.8 s** | 35 / 10-11 / **7** |
| 1 x 4 players, 4 AIs (bundles only, before the floor) | 60 ms one way, 1% loss | 10-11 s / 6-7 s / 0-2.1 s | 26 / 10 / 7 |
| 2 players, no lag or loss | - | 0 s | 4 (the minimum) |

Run-ahead 7-9 frames is 230-300 ms of input delay at 120-230 ms ping; retail rounds the measured round trip up by 10% (`NetworkRunAheadSlack`), and the round trip is the floor of what lockstep through a host needs.

**Left:** one stall of about 0.6 s right after the start in 4-player games, when the run-ahead first drops from its initial 30 frames; the host relay at the connection level (clients only connect to the host, for direct IP); dropping the game's own acks and 2 s resends on the GNS path (now only a backstop that rarely fires); a soak test (30-60 minutes, 4 players, 200 ms, 5% loss).

## 12. Phase 3, third part (2026-12-09): clients connect only to the host

**Host relay in the transport** (`ZH2NetTransport.cpp`). Clients now open one GNS connection, to the packet router (the host); only the host connects to everyone. This is what direct IP (phase 5) needs: one forwarded port on the host. The game's own code is unchanged: it still sends to every player's address, and the transport wraps a message for another client as kind 2 (reliable) or kind 3 (bundle) `[to ip 4][to port 2][inner message]` and sends it to the host. The host forwards the inner message unchanged (it starts with the original sender's address), so the receiver keeps a separate sequence and duplicate filter per original sender. A reliable message to a peer that isn't connected yet waits (at most 256); an unreliable one is dropped, the reliable copy covers it. `ConnectionManager::parseUserList` and the packet-router change call `zh2NetTransportSetHost` (`ZH2:` hooks), so when the host leaves, the next packet router takes over: the clients dial it and the transport sends through it.

**Resends.** On GNS the game's own resend waits 10 s instead of 2 s (`zh2NetTransportRetryTime`, one hook in `Connection.cpp`): GNS never loses a reliable message while the connection is up, so the resend is only a backstop. The game's acks stay; they measure the latency the run-ahead uses and free the send lists.

**Start stall.** The 0.6 s stall right after the start of 4-player games (section 11) is gone: 16-30 ms now.

**Results** (every replay played back clean):

| Game | Conditions | Stalled per instance | Notes |
|---|---|---|---|
| 2 players, 3 minutes | 100 ms one way, 2% loss | 0 s | |
| 4 players, 2 minutes | 60 ms one way, 1% loss | 0.0 s | clients: "1 peers connected, ping 122 ms, 2 via host" |
| 3 players, host leaves at frame 600 | 60 ms one way, 1% loss | 0.1 s | the others finish the game |
| 4 players, host leaves at frame 900 | 60 ms one way, 2% loss | 0.2-0.3 s | player 1 becomes host, the other two relay through it |
| **Soak**: 4 players, 24 minutes (43455 frames, game won) | 100 ms one way, 5% loss, 20 ms jitter (ping 220-250 ms) | 2.2-3.3 s in total | run-ahead 16; host 6.6 KB/s out, clients 1.4 KB/s |

The test game takes `leave=FRAME` (`net_runner.py --host-leaves FRAME`): the host quits at that frame.

Phase 3 is done. Upstream's lower run-ahead (#233) was not needed: the run-ahead now follows the GNS ping. Next: phase 4, the LAN lobby on GNS.

## 13. Phase 4 design (2026-12-10): the LAN lobby on GNS

**One GNS socket per game, two channels.** `ZH2NetTransport` opens one listen socket (port 8088, `NETWORK_BASE_PORT_NUMBER`) and keeps one GNS connection per remote player, shared by the lobby (channel 1) and the match (channel 0). The channel is in the kind byte of each message; sequence numbers, duplicate filter and host relay are per channel. The socket closes when both channels are closed. So the connection a player opens when joining a game lobby is the one the match uses: no second handshake at the start, and one port for direct IP later.

**Who dials.** A client always dials the host (for the lobby: the game's creator, slot 0; for the match: the packet router); the host never dials. Before the host is known (the match runner without `SetHost`), the higher address dials, as before.

**LANAPI's transport is a hybrid.** Its UDP socket stays on port 8086 for the discovery beacon only: `MSG_LOBBY_ANNOUNCE`, `MSG_GAME_ANNOUNCE`, `MSG_REQUEST_LOCATIONS`, `MSG_REQUEST_LOBBY_LEAVE`, lobby chat (not in a game), and the host's `MSG_REQUEST_GAME_LEAVE` (so the lobby list drops the game at once). Everything addressed to a player goes over GNS channel 1. In a game lobby (`m_currentGame` set), what retail broadcast goes to each human in the game instead (clients through the host); a join request goes to the game's host. Messages of the other types that arrive over UDP are ignored, so nobody on the LAN can fake a start or a slot change with a broadcast. LANAPI keeps identifying players by IP; nothing in the handlers changes.

**Testing on one PC.** GNS can't reach 127.0.0.2 and up on Windows, so tests give each instance a fake LAN address with `-zh2lanip 127.0.0.N`. The lobby and the match identify it by that address, the transport listens on 127.0.0.1:8088+N-1 and dials 127.0.0.N:8088 as 127.0.0.1:8088+N-1. The beacon, which needs no GNS, binds 127.0.0.N:8086 and, with `-zh2lanip`, is sent to 127.0.0.1-8 instead of broadcast. `-zh2lantest` drives the lobby without clicks (host creates a game, the others join and accept, the host starts, everyone plays for a while and checks CRCs); `ZH2\tools\ZH2_mod\lan_runner.py` starts the instances.

**Also in phase 4:** the Online (GameSpy) button hidden in the multiplayer menu; map transfer already runs on the match connection (GNS, reliable).

**Back to the room after a match** (user, 2026-12-10). Retail went from the score screen to the LAN game list. Now the LAN lobby screen remembers the room of the match it comes from (`zh2LanRoomRemember`, before `TheLAN->reset()`); the host creates a room again (map, money, game speed from its preferences as before, the AI slots copied over) and the others join the room of that host as soon as it shows up, for 2 minutes (`zh2LanRoomUpdate`; Back stops it). Players who drop out go the same way. Accepting stays manual.

**Russian:** retail called the lobby «прихожая» (a hallway) in 6 strings; `engine_strings.py` replaces them with «лобби» (screen title «ЛОББИ ЛОКАЛЬНОЙ СЕТИ»).

**Results (2026-12-10)**, `ZH2\tools\ZH2_mod\lan_runner.py` (windowed instances, `-zh2lanip`, `-zh2lantest`), every match in sync:

| Test | Lobby (create, join, accept, start) | Result |
|---|---|---|
| 2 players, 30 s | host 8 s, client 11 s | pass, "1 peers connected" |
| 4 players, 45 s | 8-11 s | pass; clients "1 peers connected, 2 via host": the lobby and the match on one connection to the host |
| 3 players, 2 matches of 20 s | back in the room 2-8 s after OK on the score screen | pass |
| 4 players, 2 matches of 30 s | back in the room 2-8 s | pass |
| `net_runner.py` 4 players 2 min (60 ms, 1%), 3 players with the host leaving | - | pass, replays clean (the match transport after the rewrite) |

The Online button is gone from the Multiplayer drop-down (checked on screen, RU): Network and Back, frame one button shorter.

**Left in phase 4:** a client still notices a vanished lobby host only by LANAPI's time-out (160 s); GNS knows at once (connection closed). Lobby test with fake lag/loss. A LAN game between two PCs (the user).

## 14. Phase 5 (2026-12-11): direct IP

**How to play over the internet.** The host forwards UDP port 8088 on its router to its PC and gives its public IP to the others. They type it on the Direct Connect screen (Network, then «ПРЯМОЕ СОЕД.»), with `:port` if the host forwarded another outside port, and press Join. Nobody else forwards anything: clients only dial the host (section 12). The screen shows this PC's address with the port (`26.208.139.220:8088`). The game can't learn the router's public address without a server (phase 8), so the host still has to look it up.

**Hello on every connection** (`ZH2NetTransport.cpp`). Retail named every player by the address the lobby saw, and a typed public address isn't the address the host plays under (its LAN address, in the game options it sends). Now each side's first message on a new connection is a hello (kind 4) with the address it plays under. When the address a client dialed answers as someone else, that address stands for the dialed one from then on (an alias: sending to the host's LAN address goes to the typed public address), and `LANAPI` swaps its direct connect address for it (`zh2AcceptMessage`), so retail's "answer from the address I asked" check still holds. Two players from different homes may have the same LAN address: the host then gives the second one another (`10.254.0.N`, kind 5) and `LANAPI` plays under it; messages it sent under the old one before it heard are mapped by the host. Not tested on one PC (two instances can't bind the same beacon address).

**Typed addresses** (`zh2DirectConnectParse`): `a.b.c.d`, `a.b.c.d:port`, and the history's `a.b.c.d[:port]:host name`. A typed port is dialed exactly (a route; no test-address mapping). The history keeps what was typed (`zh2DirectConnectAddress`), not the host's LAN address.

**Back to the room** works for direct IP too: the host makes a direct IP room again, the others ask the host they dialed for it every 2 s without retail's "busy" and time-out boxes (`LANAPI::zh2RejoinDirectConnect`), and ignore its answer while the match still runs there.

**Results (2026-12-11)**, `ZH2\tools\ZH2_mod\lan_runner.py`:

| Test | Result |
|---|---|
| `--direct`, 3 players, 2 matches of 20 s: the host plays as 127.0.0.2, the others type `127.0.0.1:8089` (an address that isn't the host's, like a public IP) | pass, back in the room 5 s after the score screen |
| LAN, 4 players, 2 matches of 20 s, with the hello | pass |

The Direct Connect screen checked on screen (RU, 1280x720): «IP этого компьютера» shows `address:8088`, fits.

**Fixed after the first install (2026-12-11):** the first join after typing an address showed «Соед. невозможно: время соединения вышло». Lobby messages are numbered per player they go to, and the request for the game info went to the typed address while the join went to the host's LAN address, so the join started at 1 again and the host dropped it as a repeat. The numbering now moves with the alias. Back to the room hung for the same kind of reason: the host's lobby screen reopened its LANAPI transport, which numbered from 1 again (fixed: on the lobby channel, which has no bundles, 1 again means a new start) and closed the GNS socket, which cut the others off without telling them (fixed: the socket and its connections stay when a channel closes; only a new address closes it). `-zh2lantest ...;trace=<file>` writes every lobby message sent and taken, `lan_runner.py` turns it on. The test driver's quit had to press the quit menu's Exit too: since upstream #2336 `GameLogic::quit` opens the quit menu when the window has focus.

**Version check (2026-12-11).** A join request carries the joiner's network tag (`exeCRC`), a ZH2 mark (`iniCRC` = "ZH2_") and the mod's name (`serial`, which retail filled with the CD key) (`ZH2NetworkTag.cpp`). The host denies a different tag with `RET_CRC_MISMATCH` and writes a chat line «… не может присоединиться: другая версия игры или мод»; the joiner compares the host's tag in the game announce (the options carry `ZM=<mod>;` before `Z2=`) and stops with «Другая версия игры или мод (у хоста: …, у вас: …)». The mod part of the tag hashes every file name and size inside the mod's archives plus its loose files, minus translations: `*.csf`, `*.str`, `Data\<language>\`, `speech\` (`ZH2Mods.cpp`). Tested: a joiner with a mod is refused by the host, a host with a mod is refused by the joiner, and the same mod with extra Russian strings and speech plays 2 rounds in sync.

**Public address (2026-12-11).** `ZH2PublicAddress.cpp`, on a thread when the Direct Connect screen opens: miniupnpc 2.3.4 (`vcpkg install miniupnpc:x86-windows-zh2`, found by `cmake/gns.cmake`, define `ZH2_HAS_MINIUPNPC`) finds the router, forwards UDP 8088 to this PC ("Zero Hour 2.0", no lease, 1 day if refused) and reads its public address; then one HTTPS GET of api.ipify.org (User-Agent "ZH2"; the service sees the player's IP, nothing else is sent). The screen shows «Внешний: a.b.c.d:8088 (UPnP)», «…, откройте UDP 8088» without UPnP, or «Общий IP у провайдера: играйте через VPN» when the router's address is private/100.64/10 or differs from the web's (carrier-grade NAT). The forward is removed in `~GameEngine`. Tested on the user's router: forward added and seen with a SOAP query, gone after exit.

After the fixes, all pass: `--direct` 2 players 2 matches (3 times), `--direct` 3 players 3 matches, LAN 4 players 2 matches, `net_runner.py` 4 players with 60 ms and 1% loss, 3 players with the host leaving. One join request per player per match in every trace.

**Left:** a game between two homes (the user); two players with the same LAN address (needs two PCs); host names instead of IPs (DNS) not supported.
