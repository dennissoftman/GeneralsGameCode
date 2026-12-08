// FILE: ZH2MatchRunner.h /////////////////////////////////////////////////////////////////////////
// ZH2: headless AI-vs-AI skirmish matches, for measuring the AI and checking determinism.
//
//   generalszh.exe -headless -zh2match "map=Maps\Tournament Desert\Tournament Desert.map;players=FactionAmerica:hard,FactionChina:hard;seed=42;minutes=40;out=C:\runs\results.jsonl;replay=C:\runs\match42.rep"
//
// Keys (separated by ';'):
//   map      map path as the map list shows it (Maps\<Name>\<Name>.map, or the short Maps\<Name>.map)
//   players  comma list of <faction>:<difficulty>[:<team>]. Faction is a PlayerTemplate name
//            (FactionAmerica, FactionChinaTankGeneral, ...) or "random"; difficulty easy|normal|hard;
//            team 1..4, default free-for-all. Slot 0 is always an observer, so the AIs take slots 1..7.
//   seed     random seed (default: tick count)
//   cash     starting money (default 10000)
//   minutes  game-time limit; the match ends as a "timeout" (default 60)
//   out      results file; one JSON line is appended per match (default: ZH2Matches.jsonl in the user data folder)
//   replay   copy of the match replay (default: none; the game's LastReplay is written either way)
//   trace    per-minute trace file: one JSON line per AI player and game minute (money, debt, income,
//            power, objects owned by template); default: none
//   superweapons 0 = limited (like the skirmish option), 1 = normal (default 1)
//   campaign, mission, difficulty  instead of map/players: a campaign mission (Campaign.ini names,
//            e.g. campaign=gla;mission=mission03;difficulty=hard) with the human player idle, for
//            profiling with ZH2_PERF: the mission scripts, its AI and the attacks run as in a game
//
// The match runs the game logic only, as fast as the machine allows, and records a normal skirmish
// replay with CRCs. Replaying it with "-headless -replay <file>" re-simulates the match and stops with
// exit code 1 at the first CRC mismatch: that's the determinism check (ZH2_mod\match_runner.py does both).
//
// Exit codes: 0 match finished (winner or timeout), 2 bad spec, 3 the game could not start.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

/// Command line parser for -zh2match <spec>.
Int parseZH2Match(char *args[], int num);

/// True when -zh2match was given.
Bool zh2MatchRequested();

/// Runs the match (after TheGameEngine->init) and returns the process exit code.
Int zh2RunMatch();
