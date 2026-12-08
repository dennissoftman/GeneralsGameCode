/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: Valve GameNetworkingSockets (GNS), the future multiplayer transport.
**	Plan: ZH2/MULTIPLAYER_PLAN.md. Phase 0 (spike): GNS is built and linked, and a headless test
**	connects two game instances and checks what lockstep needs from it.
**
**	Test: run two instances from the game folder, host first.
**	  generalszh.exe -headless -zh2nettest "role=host;port=8090"
**	  generalszh.exe -headless -zh2nettest "role=join;addr=127.0.0.1:8090;count=300;lag=100;loss=5"
**	Keys: role (host|join), port (host, default 8090), addr (join), count (frame messages, default 300),
**	rate (messages a second, default 30), lag (ms, both ways, GNS fake lag), loss (percent, GNS fake
**	loss), big (KB of one bulk message, default 256), timeout (s, default 60).
**	The client sends <count> reliable "frame" messages (seq, time, 96 bytes) and as many unreliable
**	pings, then one bulk message; the host echoes everything. The client checks that every reliable
**	message came back once and in order, counts the unreliable echoes, times the round trips and
**	the bulk transfer, prints one "zh2net:" result line and exits.
**	Exit codes: 0 passed, 1 failed (missing, out of order, timeout), 2 bad spec, 3 GNS not available.
*/

#pragma once

/// Starts GameNetworkingSockets once per process; FALSE when it can't (or the build has no GNS).
Bool zh2NetEnsureGns();

/// Command line parser for -zh2nettest <spec>.
Int parseZH2NetTest(char *args[], int num);

/// True when -zh2nettest was given.
Bool zh2NetTestRequested();

/// Runs the test (after TheGameEngine->init) and returns the process exit code.
Int zh2RunNetTest();
