/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: playing Zero Hour mods (Project Raptor and others) on top of ZH 2.0.
**
**	A mod is a folder of .big archives and/or loose files (Data\..., Art\..., Window\...), or a single
**	.big file, in one of two places:
**	  <user data>\Mods\<Mod>\   (Documents\Command and Conquer Generals Zero Hour Data\Mods)
**	  <game folder>\Mods\<Mod>\
**
**	Selection: the in-game Mods screen saves the choice in Options.ini (ZH2Mod = <path>) and restarts
**	the game. The command line wins over the saved choice for one run: -mod <name or path>, and
**	-mod none starts without a mod. Upstream's -mod (a path relative to the user data folder, or a
**	full path) still works.
**
**	Precedence, highest first:
**	  1. the mod's loose files
**	  2. the mod's .big files, in the order the game uses for its own folder: the name that sorts
**	     first wins (so a mod's "!" archives keep winning over its other archives)
**	  3. loose files in the game folder, then the game's .big files: !00RussianZH2.big, !ZH2.big,
**	     the retail archives, then the Generals install
**	The mod loads before GameData.ini is read, so all of its INI counts, and into the INI CRC.
**	Without a selected mod nothing changes. <game folder>\Mods is never part of the base game scan.
**
**	Safety: the LAN tag (ZH2NetworkTag) includes a CRC of the mod's file names and sizes, so players
**	with different mods (or none) never see each other's games. Each mod keeps its own saves and
**	replays (Save\<Mod>\, Replays\<Mod>\). If a saved mod didn't reach the main menu on the last
**	start, the next start skips it and says so.
*/

#pragma once

#include "Common/AsciiString.h"
#include "Common/FileSystem.h"

#include <vector>

class File;
class GameWindow;

struct ZH2ModInfo
{
	AsciiString name;		///< folder name, or the .big file name without its extension
	AsciiString path;		///< full path: a folder ends in '\', else the .big file
	Bool isFolder;
	Bool inUserData;		///< in Documents\...\Mods, else in the game's Mods folder (or elsewhere, from the command line)
	Int bigCount;			///< .big archives
	Int looseCount;			///< other files
};

// --- start-up (GameEngine::init, WinMain) ---
/// Right after the archive file system: loads the selected mod (command line, else Options.ini)
void zh2ModsLoadSelected();
/// Where upstream loads -mod: sets TheGlobalData->m_modDir/m_modBIG again for an active mod and returns TRUE
/// (upstream's loadMods must not run then), FALSE without a mod
Bool zh2ModsApplyGlobals();
/// Before the window opens: the selected mod's Install_Final.bmp (start-up splash), empty if it has none
/// or won't load this start (command line "-mod none", or the last start with the saved mod failed)
AsciiString zh2ModsSplashBitmap();
/// A restarted game waits for the old process to exit (it still holds the single-instance mutex)
void zh2ModsWaitForRestartingParent();
/// BIGFileSystem's scan of the game folder skips <game>\Mods\: those archives load only when selected
Bool zh2ModsIsModsFolderPath( const AsciiString& scanDir, const AsciiString& path );

// --- file system hooks (FileSystem.cpp); no-ops without a mod ---
File *zh2ModOpenFile( const Char *filename, Int access, size_t bufferSize );
Bool zh2ModHasLooseFile( const Char *filename );
/// The active mod has this file (loose or in one of its archives), so it hides the base game's
Bool zh2ModHasFile( const Char *filename );
/// The base game's copy of a file in its archives, the mod's skipped: the one that wins, or with
/// archiveNameEnd the one in the archive whose name ends so ("EnglishZH.big"). nullptr if none.
File *zh2OpenBaseGameFile( const Char *filename, const Char *archiveNameEnd );
Bool zh2ModGetFileInfo( const AsciiString& filename, FileInfo *fileInfo );
void zh2ModAddFilesInDirectory( const AsciiString& directory, const AsciiString& searchName, FilenameList &filenameList, Bool searchSubdirectories );

// --- per-mod user data ---
/// "...\Save\" -> "...\Save\<Mod>\" (created) while a mod runs
void zh2ModsUserSubdir( AsciiString& dir );

// --- state ---
Bool zh2ModIsActive();
const ZH2ModInfo& zh2ModActive();			///< valid while zh2ModIsActive()
UnsignedInt zh2ModContentCRC();				///< 0 without a mod
Bool zh2ModActiveFromCommandLine();
AsciiString zh2ModSkippedAfterFailedStart();	///< name of a saved mod skipped at this start, else empty
void zh2ModsMainMenuReached();				///< the start worked: clears the start-up marker

// --- selection (Mods screen) ---
void zh2ModsScan( std::vector<ZH2ModInfo>& mods );	///< user data mods first, then the game's, each sorted by name
AsciiString zh2ModsUserModsDir();				///< <user data>\Mods\ (created)
AsciiString zh2ModsGameModsDir();				///< <game folder>\Mods\ (may not exist)
/// Saves the choice (empty path: no mod) and starts a new game process that waits for this one. TRUE if it started.
Bool zh2ModsRestartWith( const AsciiString& modPath );
