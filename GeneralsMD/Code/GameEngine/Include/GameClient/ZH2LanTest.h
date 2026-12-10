/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: a LAN game set up through the real LAN lobby without clicks, for testing the lobby on
**	GameNetworkingSockets (multiplayer plan phase 4). Run several windowed instances, host first:
**	  generalszh.exe -win -xres 800 -yres 600 -noshellmap -nologo -noaudio -zh2lanip 127.0.0.1
**	      -zh2lantest "role=host;humans=3;name=Host;seconds=60;result=p0.json"
**	  generalszh.exe ... -zh2lanip 127.0.0.2 -zh2lantest "role=join;humans=3;name=Join1;seconds=60"
**	Keys: role (host|join), humans (players in the game, host included, default 2), name (lobby name,
**	default from role), seconds (game seconds to play, default 60), map (host; default: the first
**	official map with room for everyone), result (file for the JSON line), timeout (s to get into the
**	game, default 120), rounds (matches in a row, default 1: after each, everyone quits to the score
**	screen, presses OK and must get back into the same room without help).
**	The host opens the LAN lobby, creates a game, sets the map, waits for the others to join and
**	accept, and starts it; the others join the first game they see and accept. Everyone plays the
**	given game time, prints one "zh2lantest-json:" line (also written to result=) and quits.
**	Exit: the JSON says pass or fail (no game, CRC mismatch).
*/

#pragma once

/// Called every engine update; does nothing without -zh2lantest.
void zh2LanTestUpdate();
