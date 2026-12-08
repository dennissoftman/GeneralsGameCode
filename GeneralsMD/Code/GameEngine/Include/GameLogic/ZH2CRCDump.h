// FILE: ZH2CRCDump.h /////////////////////////////////////////////////////////////////////////////
// ZH2: debug breakdown of the game-logic CRC, for finding what a desync is about.
//
// Set ZH2_CRC_DUMP=<file> (and optionally ZH2_CRC_DUMP_FRAME=<n>, default 0) before starting the game,
// a -zh2match or a -replay. When the CRC of that frame is generated, the file gets one line per object
// (ID, template, owner, position, health, its CRC), per player and for each other part of the CRC.
// Dump a match and its replay, then diff the two files.
// In a network game, ZH2_CRC_DUMP_MISMATCH=<file> writes the same breakdown on the frame a CRC mismatch is
// seen: every player sees it on the same frame, so the players' files can be diffed directly.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

/// Called right after GameLogic generates the CRC of a frame; does nothing unless ZH2_CRC_DUMP is set.
void zh2DumpCRC( UnsignedInt frame );

/// Called when a network game sees a CRC mismatch; does nothing unless ZH2_CRC_DUMP_MISMATCH is set.
void zh2DumpCRCOnMismatch( UnsignedInt frame );
