/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: a LAN game started from the command line, for testing the network (multiplayer
**	plan phase 1). No lobby: every instance gets the same spec and its own index, and builds the same
**	game info from it.
**
**	  generalszh.exe -useCwd -headless -mod none -zh2netgame "map=...;humans=2;me=0;ai=FactionChina:hard,FactionGLA:hard;seed=1;minutes=3"
**	  generalszh.exe -useCwd -headless -mod none -zh2netgame "<same>;me=1"
**
**	Human slot i is an observer at 127.0.0.1, port baseport+i (default 8100; GNS can't reach
**	127.0.0.2 and up on Windows, so the port tells the players apart); the AIs (ai=, as in -zh2match) fight. Every instance simulates the
**	match in lockstep over the real network code (Network, ConnectionManager, Transport on GNS), sends
**	its CRCs and compares everyone's, as in a LAN game. It runs in real time (the network paces the
**	frames). Keys: map, humans (2-8), me, ai, seed, cash, minutes, baseport, replay (copy of this
**	instance's replay), lag/loss/jitter (GNS fake lag in ms, loss in percent, jitter mean in ms, both
**	directions), desync (a frame: the last player draws one extra random number then, to test that a
**	desync is caught), trace (a file: one line a second with the run-ahead, the latency the host
**	measured, stalls and ping).
**	Prints one "zh2netgame:" result line (frames, wall time, run-ahead, stalls, traffic) and the same as
**	one "zh2netgame-json:" line. ZH2_mod
et_runner.py runs these games in batches.
**	Exit codes: 0 finished in sync, 1 CRC mismatch or stalled, 2 bad spec, 3 the game could not start.
*/

#pragma once

class GameInfo;

/// Command line parser for -zh2netgame <spec>.
Int parseZH2NetGame( char *args[], int num );

/// True when -zh2netgame was given.
Bool zh2NetGameRequested();

/// Runs the game (after TheGameEngine->init) and returns the process exit code.
Int zh2RunNetGame();

/// ConnectionManager::updateRunAhead tells the -zh2netgame trace the latency it measured and the run-ahead it chose.
void zh2NetGameNoteRunAhead( Real latencySeconds, Int runAhead );

/// The game info of the running -zh2netgame match, else null (GameLogic uses it instead of TheLAN's).
GameInfo *zh2NetGameInfo();
