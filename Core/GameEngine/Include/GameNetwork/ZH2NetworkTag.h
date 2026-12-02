/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: which games a ZH 2.0 build may play over LAN.
**
**	ZH 2.0 runs its own game logic in multiplayer too (smart targeting, movement, AI), so a LAN game
**	only stays in sync between identical builds with identical data. Retail Zero Hour doesn't
**	compare executables on LAN (the check is disabled), and the VC6 build even reports the retail
**	1.04 exe CRC, so nothing stopped a ZH 2.0 player from joining a retail game.
**
**	Every game options string now carries "Z2=<tag>", a CRC of this executable's bytes and of the
**	INI data. Retail can't parse the extra key, so it doesn't list ZH 2.0 games. A ZH 2.0 build
**	lists only games whose tag equals its own: no retail games, no other ZH 2.0 builds.
**	Saved skirmish settings and replays carry the tag too; their parser just skips it.
*/

#pragma once

/// "Z2=XXXXXXXX;" for this build and data
AsciiString zh2NetworkTagOption();
/// The LAN game options carry exactly our tag
Bool zh2HasMatchingNetworkTag( const AsciiString& options );
