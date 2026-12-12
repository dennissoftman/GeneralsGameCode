/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: playing Zero Hour mods on top of ZH 2.0. See ZH2Mods.h.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/ZH2Mods.h"

#include "Common/ArchiveFile.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/crc.h"
#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/GlobalData.h"
#include "Common/LocalFileSystem.h"
#include "Common/OptionPreferences.h"

#include <set>
#include <map>
#include <string>

static const char *const ZH2_MOD_KEY = "ZH2Mod";					// Options.ini
static const char *const ZH2_MOD_MARKER = "ZH2ModStarting.txt";		// user data folder, while a saved mod starts
static const char *const ZH2_RESTART_ENV = "ZH2_RESTART_WAIT_PID";

typedef std::map<AsciiString, UnsignedInt, FilenameLess> ZH2ModFileSizes;

#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#endif

static Bool s_active = FALSE;
static ZH2ModInfo s_mod;
static Bool s_fromCommandLine = FALSE;
static AsciiString s_skippedName;
static UnsignedInt s_contentCRC = 0;
static FilenameList s_looseFiles;			// relative to the mod folder
static std::set<ArchiveFile *> s_modArchives;
static FilenameList s_hiddenFiles;			// base game files the mod hides (normalized), see hideBaseFiles

static Bool startsWithPathNoCase( const AsciiString& path, const AsciiString& prefix );
static AsciiString normalized( const AsciiString& s );

//-------------------------------------------------------------------------------------------------
// Archives: loaded on top of the game's, with the access ArchiveFileSystem keeps for its own loaders
//-------------------------------------------------------------------------------------------------
class ZH2ModLoader
{
public:
	static Bool loadArchive( const AsciiString& path )
	{
		ArchiveFileSystem *fs = TheArchiveFileSystem;
		ArchiveFile *archive = fs->openArchiveFile( path.str() );
		if (archive == nullptr)
		{
			DEBUG_LOG(("ZH2Mods: could not open %s", path.str()));
			return FALSE;
		}
		fs->loadIntoDirectoryTree( archive, TRUE );	// on top of every file of the same name
		fs->m_archiveFileMap[path] = archive;
		s_modArchives.insert( archive );
		DEBUG_LOG(("ZH2Mods: loaded %s", path.str()));
		return TRUE;
	}

	/// GenLauncher's convention: a mod hides a base game archive with an empty one of the same name
	/// (stubNames: "INIZH.big"). A mod that hides INIZH.big brings all the game's data, so then the
	/// Data\INI and Data\Scripts files of every other archive go too (ours, language packs, patches):
	/// they describe the retail game's objects. Strings, windows and art stay. A mod that hides a language
	/// archive (EnglishZH.big) brings its own menu art, so Data\<language>\Art of every other archive goes
	/// (language packs such as 00RussianZH.big): the game looks there before Art\Textures.
	static void hideBaseFiles( const std::vector<AsciiString>& stubNames )
	{
		static const char *const LANGUAGES[] = { "English", "German", "French", "Spanish", "Italian", "Polish",
			"Korean", "Chinese", "Brazilian" };
		ArchiveFileSystem *fs = TheArchiveFileSystem;
		std::set<ArchiveFile *> hidden;
		Bool dataReplaced = FALSE;
		std::vector<AsciiString> artDirs;
		for (size_t i = 0; i < stubNames.size(); ++i)
		{
			if (stubNames[i].compareNoCase("INIZH.big") == 0)
				dataReplaced = TRUE;
			for (Int l = 0; l < (Int)ARRAY_SIZE(LANGUAGES); ++l)
			{
				AsciiString name = LANGUAGES[l];
				name.concat("ZH.big");
				if (stubNames[i].compareNoCase(name) == 0)
				{
					AsciiString dir = "data\\";
					dir.concat(LANGUAGES[l]);
					dir.concat("\\art\\");
					artDirs.push_back( normalized(dir) );
				}
			}
		}
		for (ArchiveFileMap::const_iterator it = fs->m_archiveFileMap.begin(); it != fs->m_archiveFileMap.end(); ++it)
		{
			if (s_modArchives.find( it->second ) != s_modArchives.end())
				continue;
			const char *leaf = it->first.str();
			for (const char *c = leaf; *c; ++c)
			{
				if (*c == '\\' || *c == '/')
					leaf = c + 1;
			}
			for (size_t i = 0; i < stubNames.size(); ++i)
			{
				if (stubNames[i].compareNoCase( leaf ) == 0)
				{
					hidden.insert( it->second );
					DEBUG_LOG(("ZH2Mods: the mod hides %s", it->first.str()));
				}
			}
		}
		if (!hidden.empty() || dataReplaced || !artDirs.empty())
			hideIn( fs->m_rootDirectory, hidden, dataReplaced, artDirs );
	}

private:
	static void hideIn( ArchivedDirectoryInfo& dir, const std::set<ArchiveFile *>& hidden, Bool dataReplaced, const std::vector<AsciiString>& artDirs )
	{
		Bool gameData = dataReplaced && (startsWithPathNoCase( dir.m_path, AsciiString("data\\ini\\") )
			|| startsWithPathNoCase( dir.m_path, AsciiString("data\\scripts\\") ));
		for (size_t i = 0; i < artDirs.size() && !gameData; ++i)
			gameData = startsWithPathNoCase( dir.m_path, artDirs[i] );
		for (ArchivedFileLocationMap::iterator it = dir.m_files.begin(); it != dir.m_files.end(); )
		{
			ArchiveFile *archive = it->second;
			if (s_modArchives.find( archive ) == s_modArchives.end() && (gameData || hidden.find( archive ) != hidden.end()))
			{
				AsciiString path = dir.m_path;
				path.concat( it->first );
				s_hiddenFiles.insert( normalized(path) );
				dir.m_files.erase( it++ );
			}
			else
			{
				++it;
			}
		}
		for (ArchivedDirectoryInfoMap::iterator it = dir.m_directories.begin(); it != dir.m_directories.end(); ++it)
			hideIn( it->second, hidden, dataReplaced, artDirs );
	}
};

//-------------------------------------------------------------------------------------------------
// Paths
//-------------------------------------------------------------------------------------------------
static Bool isAbsolute( const char *p )
{
	return p[0] == '\\' || p[0] == '/' || (p[0] != 0 && p[1] == ':');
}

static AsciiString gameDir()
{
	char buf[_MAX_PATH];
	DWORD n = GetCurrentDirectory( sizeof(buf), buf );
	if (n == 0 || n >= sizeof(buf))
		return AsciiString::TheEmptyString;
	AsciiString dir = buf;
	if (!dir.endsWith("\\") && !dir.endsWith("/"))
		dir.concat('\\');
	return dir;
}

AsciiString zh2ModsUserModsDir()
{
	AsciiString dir = TheGlobalData->getPath_UserData();
	dir.concat("Mods\\");
	CreateDirectory( dir.str(), nullptr );
	return dir;
}

AsciiString zh2ModsGameModsDir()
{
	AsciiString dir = gameDir();
	dir.concat("Mods\\");
	return dir;
}

static Bool startsWithPathNoCase( const AsciiString& path, const AsciiString& prefix )
{
	const Int n = prefix.getLength();
	if (n == 0 || path.getLength() < n)
		return FALSE;
	for (Int i = 0; i < n; ++i)
	{
		char a = path.getCharAt(i), b = prefix.getCharAt(i);
		if (a == '/') a = '\\';
		if (b == '/') b = '\\';
		if (tolower((unsigned char)a) != tolower((unsigned char)b))
			return FALSE;
	}
	return TRUE;
}

/// lower case, '\' separators
static AsciiString normalized( const AsciiString& s )
{
	AsciiString out;
	for (Int i = 0; i < s.getLength(); ++i)
	{
		const char c = s.getCharAt(i);
		out.concat(c == '/' ? '\\' : (char)tolower((unsigned char)c));
	}
	return out;
}

/// A file that only translates (strings, a language's folder, voices): not part of the network tag.
/// Takes a normalized path (lower case, backslashes).
static Bool isTranslation( const AsciiString& name )
{
	static const char *const LANGUAGES[] = { "english", "russian", "german", "french", "spanish", "italian", "polish",
		"korean", "chinese", "japanese", "brazilian", "portuguese", "czech", "ukrainian", "swedish", "dutch", "hungarian",
		"turkish", "arabic", "finnish", "norwegian", "danish", "greek", "romanian" };
	const char *s = name.str();
	const Int len = name.getLength();
	if (len > 4 && (strcmp( s + len - 4, ".csf" ) == 0 || strcmp( s + len - 4, ".str" ) == 0))
		return TRUE;
	if (strstr( s, "\\speech\\" ) != nullptr || strncmp( s, "speech\\", 7 ) == 0)
		return TRUE;	// voices
	if (strncmp( s, "data\\", 5 ) == 0)
	{
		for (Int i = 0; i < (Int)ARRAY_SIZE(LANGUAGES); ++i)
		{
			const size_t n = strlen( LANGUAGES[i] );
			if (strncmp( s + 5, LANGUAGES[i], n ) == 0 && s[5 + n] == '\\')
				return TRUE;	// Data\<language>\...
		}
	}
	return FALSE;
}

static Bool wildcardMatch( const char *pattern, const char *s )
{
	// '*' and '?', case insensitive (FindFirstFile style, enough for "*.ini", "*.txt", "*")
	while (*pattern)
	{
		if (*pattern == '*')
		{
			while (*pattern == '*')
				++pattern;
			if (*pattern == 0)
				return TRUE;
			for (; *s; ++s)
			{
				if (wildcardMatch(pattern, s))
					return TRUE;
			}
			return FALSE;
		}
		if (*s == 0)
			return FALSE;
		if (*pattern != '?' && tolower((unsigned char)*pattern) != tolower((unsigned char)*s))
			return FALSE;
		++pattern;
		++s;
	}
	return *s == 0;
}

//-------------------------------------------------------------------------------------------------
// Discovery
//-------------------------------------------------------------------------------------------------
/// every file below root (relative names) with its size
static void listFiles( const AsciiString& root, const AsciiString& rel, ZH2ModFileSizes& files )
{
	AsciiString search = root;
	search.concat(rel);
	search.concat('*');
	WIN32_FIND_DATA fd;
	HANDLE h = FindFirstFile( search.str(), &fd );
	if (h == INVALID_HANDLE_VALUE)
		return;
	do
	{
		if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
			continue;
		AsciiString name = rel;
		name.concat(fd.cFileName);
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			name.concat('\\');
			listFiles( root, name, files );
		}
		else
		{
			files[name] = fd.nFileSizeLow;
		}
	} while (FindNextFile( h, &fd ));
	FindClose( h );
}

/// .big, or GenLauncher's name for a mod's archives, .gib
static Bool isBig( const AsciiString& name )
{
	return name.endsWithNoCase(".big") || name.endsWithNoCase(".gib");
}

/// An archive with no files (GenLauncher's stub that hides the base archive of the same name)
static Bool isEmptyBig( const AsciiString& path )
{
	FILE *fp = fopen( path.str(), "rb" );
	if (fp == nullptr)
		return FALSE;
	unsigned char h[16];
	const size_t n = fread( h, 1, sizeof(h), fp );
	fclose( fp );
	if (n < 12 || memcmp( h, "BIG", 3 ) != 0)
		return FALSE;
	return h[8] == 0 && h[9] == 0 && h[10] == 0 && h[11] == 0;	// file count, big-endian
}

static void countContents( ZH2ModInfo& info )
{
	info.bigCount = 0;
	info.looseCount = 0;
	if (!info.isFolder)
	{
		info.bigCount = 1;
		return;
	}
	ZH2ModFileSizes files;
	listFiles( info.path, AsciiString::TheEmptyString, files );
	for (ZH2ModFileSizes::const_iterator it = files.begin(); it != files.end(); ++it)
	{
		if (isBig(it->first))
			++info.bigCount;
		else
			++info.looseCount;
	}
}

/// a folder or .big file path -> mod info, FALSE if it isn't there
static Bool describe( const AsciiString& pathIn, Bool inUserData, ZH2ModInfo& info )
{
	AsciiString path = pathIn;
	while (path.endsWith("\\") || path.endsWith("/"))
		path.removeLastChar();
	if (path.isEmpty())
		return FALSE;
	const DWORD attr = GetFileAttributes( path.str() );
	if (attr == INVALID_FILE_ATTRIBUTES)
		return FALSE;

	const char *leaf = path.reverseFind('\\');
	const char *leaf2 = path.reverseFind('/');
	if (leaf2 > leaf)
		leaf = leaf2;
	info.name = leaf ? leaf + 1 : path.str();
	info.inUserData = inUserData;
	if (attr & FILE_ATTRIBUTE_DIRECTORY)
	{
		info.isFolder = TRUE;
		info.path = path;
		info.path.concat('\\');
	}
	else
	{
		if (!isBig(path))
			return FALSE;
		info.isFolder = FALSE;
		info.path = path;
		info.name.truncateBy(4);	// ".big"
	}
	countContents( info );
	return info.isFolder ? (info.bigCount + info.looseCount > 0) : TRUE;
}

static void scanModsDir( const AsciiString& modsDir, Bool inUserData, std::vector<ZH2ModInfo>& out )
{
	FilenameList names;	// sorted, case insensitive
	AsciiString search = modsDir;
	search.concat('*');
	WIN32_FIND_DATA fd;
	HANDLE h = FindFirstFile( search.str(), &fd );
	if (h == INVALID_HANDLE_VALUE)
		return;
	do
	{
		if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
			continue;
		names.insert( AsciiString(fd.cFileName) );
	} while (FindNextFile( h, &fd ));
	FindClose( h );

	for (FilenameList::const_iterator it = names.begin(); it != names.end(); ++it)
	{
		AsciiString path = modsDir;
		path.concat(*it);
		ZH2ModInfo info;
		if (describe( path, inUserData, info ))
			out.push_back( info );
	}
}

void zh2ModsScan( std::vector<ZH2ModInfo>& mods )
{
	mods.clear();
	scanModsDir( zh2ModsUserModsDir(), TRUE, mods );
	scanModsDir( zh2ModsGameModsDir(), FALSE, mods );
}

/// -mod argument or saved choice -> mod. Same rules as upstream's -mod first (full path, or relative
/// to the user data folder), then a name in either Mods folder (with or without .big).
static Bool resolve( const AsciiString& arg, ZH2ModInfo& info )
{
	if (arg.isEmpty())
		return FALSE;
	if (isAbsolute(arg.str()))
	{
		const AsciiString userMods = zh2ModsUserModsDir();
		return describe( arg, startsWithPathNoCase(arg, userMods), info );
	}

	AsciiString p = TheGlobalData->getPath_UserData();
	p.concat(arg);
	if (describe( p, TRUE, info ))
		return TRUE;

	const AsciiString dirs[2] = { zh2ModsUserModsDir(), zh2ModsGameModsDir() };
	for (Int i = 0; i < 2; ++i)
	{
		p = dirs[i];
		p.concat(arg);
		if (describe( p, i == 0, info ))
			return TRUE;
		p.concat(".big");
		if (describe( p, i == 0, info ))
			return TRUE;
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
// Start-up
//-------------------------------------------------------------------------------------------------
static Bool commandLineMod( AsciiString& arg )
{
	for (Int i = 1; i < __argc; ++i)
	{
		if (stricmp(__argv[i], "-mod") == 0)
		{
			arg = (i + 1 < __argc) ? __argv[i + 1] : "";
			return TRUE;
		}
	}
	return FALSE;
}

static AsciiString markerPath()
{
	AsciiString p = TheGlobalData->getPath_UserData();
	p.concat(ZH2_MOD_MARKER);
	return p;
}

static void saveChoice( const AsciiString& modPath )
{
	OptionPreferences pref;
	if (modPath.isEmpty())
		pref.erase( AsciiString(ZH2_MOD_KEY) );
	else
		pref[AsciiString(ZH2_MOD_KEY)] = modPath;
	pref.write();
}

static void loadMod( const ZH2ModInfo& info )
{
	ZH2ModFileSizes files;
	if (info.isFolder)
	{
		listFiles( info.path, AsciiString::TheEmptyString, files );
		// archives: the game's own folder rule, "first name wins". Each load goes on top, so load in reverse.
		FilenameList bigs;
		std::vector<AsciiString> stubs;
		for (ZH2ModFileSizes::const_iterator it = files.begin(); it != files.end(); ++it)
		{
			if (!isBig(it->first))
			{
				s_looseFiles.insert(it->first);
				continue;
			}
			AsciiString full = info.path;
			full.concat(it->first);
			if (strpbrk( it->first.str(), "\\/" ) == nullptr && isEmptyBig( full ))
			{
				AsciiString base = it->first;
				base.truncateBy(4);
				base.concat(".big");
				stubs.push_back( base );
			}
			else
			{
				bigs.insert(it->first);
			}
		}
		for (FilenameList::reverse_iterator rit = bigs.rbegin(); rit != bigs.rend(); ++rit)
		{
			AsciiString full = info.path;
			full.concat(*rit);
			ZH2ModLoader::loadArchive( full );
		}
		ZH2ModLoader::hideBaseFiles( stubs );
	}
	else
	{
		ZH2ModLoader::loadArchive( info.path );
		WIN32_FIND_DATA fd;
		HANDLE h = FindFirstFile( info.path.str(), &fd );
		if (h != INVALID_HANDLE_VALUE)
		{
			files[AsciiString("mod.big")] = fd.nFileSizeLow;
			FindClose( h );
		}
	}

	// content CRC for the network tag: the names and sizes of the files the mod brings, inside its archives
	// too (same mod in another folder or on another PC = same CRC). Translations don't count: players
	// with the same mod in another language play together (isTranslation).
	std::set< std::pair<std::string, UnsignedInt> > content;
	for (ZH2ModFileSizes::const_iterator it = files.begin(); it != files.end(); ++it)
	{
		const AsciiString name = normalized(it->first);
		if (!isBig(name) && !isTranslation(name))
			content.insert( std::make_pair( std::string( name.str() ), it->second ) );
	}
	for (std::set<ArchiveFile *>::const_iterator ait = s_modArchives.begin(); ait != s_modArchives.end(); ++ait)
	{
		FilenameList entries;
		(*ait)->getFileListInDirectory( AsciiString::TheEmptyString, AsciiString::TheEmptyString, "*", entries, TRUE );
		for (FilenameList::const_iterator eit = entries.begin(); eit != entries.end(); ++eit)
		{
			AsciiString name = normalized(*eit);
			while (name.startsWith( "\\" ))
				name = name.str() + 1;	// the listing starts at the archive's root
			FileInfo fi;
			if (!isTranslation(name) && (*ait)->getFileInfo( *eit, &fi ))
				content.insert( std::make_pair( std::string( name.str() ), (UnsignedInt)fi.sizeLow ) );
		}
	}
	CRC crc;
	for (std::set< std::pair<std::string, UnsignedInt> >::const_iterator it = content.begin(); it != content.end(); ++it)
	{
		crc.computeCRC( it->first.c_str(), (Int)it->first.size() );
		const UnsignedInt size = it->second;
		crc.computeCRC( &size, sizeof(size) );
	}
	s_contentCRC = crc.get();
	if (s_contentCRC == 0)
		s_contentCRC = 1;

	s_mod = info;
	s_active = TRUE;
	zh2ModsApplyGlobals();
	DEBUG_LOG(("ZH2Mods: '%s' active, %d archives, %d loose files", info.name.str(), info.bigCount, info.looseCount));
}

void zh2ModsLoadSelected()
{
	if (TheGlobalData == nullptr || TheArchiveFileSystem == nullptr)
		return;

	AsciiString arg;
	ZH2ModInfo info;
	if (commandLineMod( arg ))
	{
		// the command line wins for this run and leaves the saved choice alone; "-mod none" runs without a mod
		if (arg.isEmpty() || arg.compareNoCase("none") == 0)
			return;
		if (!resolve( arg, info ))
		{
			DEBUG_LOG(("ZH2Mods: -mod %s not found", arg.str()));
			return;
		}
		s_fromCommandLine = TRUE;
		loadMod( info );
		return;
	}

	AsciiString saved;
	{
		OptionPreferences pref;
		OptionPreferences::const_iterator it = pref.find( AsciiString(ZH2_MOD_KEY) );
		if (it != pref.end())
			saved = it->second;
	}
	if (saved.isEmpty() || !resolve( saved, info ))
	{
		DeleteFile( markerPath().str() );
		return;
	}

	// the last start with this saved mod never reached the main menu: start without it this time
	if (GetFileAttributes( markerPath().str() ) != INVALID_FILE_ATTRIBUTES)
	{
		DeleteFile( markerPath().str() );
		saveChoice( AsciiString::TheEmptyString );
		s_skippedName = info.name;
		DEBUG_LOG(("ZH2Mods: '%s' failed to start last time, starting without it", info.name.str()));
		return;
	}
	FILE *fp = fopen( markerPath().str(), "w" );
	if (fp)
	{
		fprintf( fp, "%s\n", info.path.str() );
		fclose( fp );
	}
	loadMod( info );
}

AsciiString zh2ModsSplashBitmap()
{
	AsciiString arg;
	ZH2ModInfo info;
	if (commandLineMod( arg ))
	{
		if (arg.isEmpty() || arg.compareNoCase("none") == 0 || !resolve( arg, info ))
			return AsciiString::TheEmptyString;
	}
	else
	{
		OptionPreferences pref;
		OptionPreferences::const_iterator it = pref.find( AsciiString(ZH2_MOD_KEY) );
		if (it == pref.end() || !resolve( it->second, info ))
			return AsciiString::TheEmptyString;
		if (GetFileAttributes( markerPath().str() ) != INVALID_FILE_ATTRIBUTES)
			return AsciiString::TheEmptyString;	// this start runs without it (zh2ModsLoadSelected)
	}
	if (!info.isFolder)
		return AsciiString::TheEmptyString;
	AsciiString path = info.path;
	path.concat("Install_Final.bmp");
	const DWORD attr = GetFileAttributes( path.str() );
	if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY))
		return AsciiString::TheEmptyString;
	return path;
}

Bool zh2ModsApplyGlobals()
{
	if (!s_active)
		return FALSE;
	if (s_mod.isFolder)
	{
		TheWritableGlobalData->m_modDir = s_mod.path;	// loose movies and cursors (Bink, Win32Mouse)
		TheWritableGlobalData->m_modBIG.clear();
	}
	else
	{
		TheWritableGlobalData->m_modDir.clear();
		TheWritableGlobalData->m_modBIG = s_mod.path;
	}
	return TRUE;
}

void zh2ModsWaitForRestartingParent()
{
	char buf[32];
	const DWORD n = GetEnvironmentVariable( ZH2_RESTART_ENV, buf, sizeof(buf) );
	if (n == 0 || n >= sizeof(buf))
		return;
	SetEnvironmentVariable( ZH2_RESTART_ENV, nullptr );	// not for our own children
	const DWORD pid = (DWORD)strtoul( buf, nullptr, 10 );
	HANDLE h = OpenProcess( SYNCHRONIZE, FALSE, pid );
	if (h)
	{
		WaitForSingleObject( h, 30000 );
		CloseHandle( h );
	}
}

Bool zh2ModsIsModsFolderPath( const AsciiString& scanDir, const AsciiString& path )
{
	return scanDir.isEmpty() && startsWithPathNoCase( path, AsciiString("Mods\\") );
}

void zh2ModsMainMenuReached()
{
	if (s_active && !s_fromCommandLine)
		DeleteFile( markerPath().str() );
}

//-------------------------------------------------------------------------------------------------
// File system hooks
//-------------------------------------------------------------------------------------------------
static Bool topArchiveIsMod( const Char *filename )
{
	if (s_modArchives.empty())
		return FALSE;
	ArchivedDirectoryInfo *dir = TheArchiveFileSystem->friend_getArchivedDirectoryInfo( filename );
	if (dir == nullptr)
		return FALSE;
	const char *leaf = filename;
	for (const char *c = filename; *c; ++c)
	{
		if (*c == '\\' || *c == '/')
			leaf = c + 1;
	}
	AsciiString key = leaf;
	key.toLower();
	ArchivedFileLocationMap::const_iterator it = dir->m_files.lower_bound( key );
	if (it == dir->m_files.end() || it->first != key)
		return FALSE;
	return s_modArchives.find( it->second ) != s_modArchives.end();
}

static Bool isModLoose( const Char *filename )
{
	return !s_looseFiles.empty() && !isAbsolute(filename) && s_looseFiles.find( AsciiString(filename) ) != s_looseFiles.end();
}

File *zh2ModOpenFile( const Char *filename, Int access, size_t bufferSize )
{
	if (!s_active || filename == nullptr || (access & (File::WRITE | File::CREATE)) || isAbsolute(filename))
		return nullptr;
	if (isModLoose( filename ))
	{
		AsciiString full = s_mod.path;
		full.concat(filename);
		return TheLocalFileSystem->openFile( full.str(), access, bufferSize );
	}
	// a mod archive beats loose files in the game folder (e.g. Data\Scripts\SkirmishScripts.scb)
	if (topArchiveIsMod( filename ))
		return TheArchiveFileSystem->openFile( filename, 0, 0 );
	return nullptr;
}

Bool zh2ModHasLooseFile( const Char *filename )
{
	return s_active && filename != nullptr && isModLoose( filename );
}

Bool zh2ModHasFile( const Char *filename )
{
	return s_active && filename != nullptr && !isAbsolute(filename) && (isModLoose( filename ) || topArchiveIsMod( filename ));
}

File *zh2OpenBaseGameFile( const Char *filename, const Char *archiveNameEnd )
{
	if (filename == nullptr || TheArchiveFileSystem == nullptr || isAbsolute(filename))
		return nullptr;
	ArchivedDirectoryInfo *dir = TheArchiveFileSystem->friend_getArchivedDirectoryInfo( filename );
	if (dir == nullptr)
		return nullptr;
	const char *leaf = filename;
	for (const char *c = filename; *c; ++c)
	{
		if (*c == '\\' || *c == '/')
			leaf = c + 1;
	}
	AsciiString key = leaf;
	key.toLower();
	// the copies of the file, the one that wins first
	for (ArchivedFileLocationMap::const_iterator it = dir->m_files.lower_bound( key ); it != dir->m_files.end() && it->first == key; ++it)
	{
		if (s_modArchives.find( it->second ) != s_modArchives.end())
			continue;
		if (archiveNameEnd != nullptr && !it->second->getName().endsWithNoCase( archiveNameEnd ))
			continue;
		return it->second->openFile( filename, File::READ | File::BINARY );
	}
	return nullptr;
}

Bool zh2ModGetFileInfo( const AsciiString& filename, FileInfo *fileInfo )
{
	if (!s_active || filename.isEmpty() || fileInfo == nullptr || isAbsolute(filename.str()))
		return FALSE;
	if (isModLoose( filename.str() ))
	{
		AsciiString full = s_mod.path;
		full.concat(filename);
		return TheLocalFileSystem->getFileInfo( full, fileInfo );
	}
	if (topArchiveIsMod( filename.str() ))
		return TheArchiveFileSystem->getFileInfo( filename, fileInfo, 0 );
	return FALSE;
}

void zh2ModAddFilesInDirectory( const AsciiString& directory, const AsciiString& searchName, FilenameList &filenameList, Bool searchSubdirectories )
{
	if (!s_active || isAbsolute(directory.str()))
		return;
	// archives list their own files: drop the ones the mod hides (hideBaseFiles), unless another copy is there
	if (!s_hiddenFiles.empty())
	{
		for (FilenameList::iterator it = filenameList.begin(); it != filenameList.end(); )
		{
			if (s_hiddenFiles.find( normalized(*it) ) != s_hiddenFiles.end()
				&& !TheArchiveFileSystem->doesFileExist( it->str() ) && !TheLocalFileSystem->doesFileExist( it->str() ))
				filenameList.erase( it++ );
			else
				++it;
		}
	}
	if (s_looseFiles.empty())
		return;
	AsciiString dir = normalized(directory);
	if (dir.isNotEmpty() && !dir.endsWith("\\"))
		dir.concat('\\');
	const Int dirLen = dir.getLength();
	for (FilenameList::const_iterator it = s_looseFiles.begin(); it != s_looseFiles.end(); ++it)
	{
		const AsciiString name = normalized(*it);
		if (dirLen > 0 && (name.getLength() <= dirLen || strncmp(name.str(), dir.str(), dirLen) != 0))
			continue;
		const char *rest = it->str() + dirLen;
		const char *leaf = rest;
		Bool nested = FALSE;
		for (const char *c = rest; *c; ++c)
		{
			if (*c == '\\' || *c == '/')
			{
				nested = TRUE;
				leaf = c + 1;
			}
		}
		if (nested && !searchSubdirectories)
			continue;
		if (!wildcardMatch( searchName.isEmpty() ? "*" : searchName.str(), leaf ))
			continue;
		AsciiString found = directory;
		if (found.isNotEmpty() && !found.endsWith("\\") && !found.endsWith("/"))
			found.concat('\\');
		found.concat(rest);
		filenameList.insert( found );
	}
}

//-------------------------------------------------------------------------------------------------
// Per-mod user data
//-------------------------------------------------------------------------------------------------
void zh2ModsUserSubdir( AsciiString& dir )
{
	if (!s_active)
		return;
	static FilenameList s_created;
	if (s_created.find(dir) == s_created.end())
	{
		CreateDirectory( dir.str(), nullptr );
		s_created.insert(dir);
	}
	dir.concat(s_mod.name);
	dir.concat('\\');
	if (s_created.find(dir) == s_created.end())
	{
		CreateDirectory( dir.str(), nullptr );
		s_created.insert(dir);
	}
}

//-------------------------------------------------------------------------------------------------
// State
//-------------------------------------------------------------------------------------------------
Bool zh2ModIsActive() { return s_active; }
const ZH2ModInfo& zh2ModActive() { return s_mod; }
UnsignedInt zh2ModContentCRC() { return s_active ? s_contentCRC : 0; }
Bool zh2ModActiveFromCommandLine() { return s_active && s_fromCommandLine; }
AsciiString zh2ModSkippedAfterFailedStart() { return s_skippedName; }

//-------------------------------------------------------------------------------------------------
// Restart
//-------------------------------------------------------------------------------------------------
static void appendArg( AsciiString& cmd, const char *arg )
{
	if (cmd.isNotEmpty())
		cmd.concat(' ');
	if (*arg != 0 && strpbrk(arg, " \t\"") == nullptr)
	{
		cmd.concat(arg);
		return;
	}
	cmd.concat('"');
	for (const char *c = arg; *c; ++c)
	{
		if (*c == '"')
			cmd.concat('\\');
		cmd.concat(*c);
	}
	cmd.concat('"');
}

Bool zh2ModsRestartWith( const AsciiString& modPath )
{
	char exe[_MAX_PATH];
	const DWORD n = GetModuleFileName( nullptr, exe, sizeof(exe) );
	if (n == 0 || n >= sizeof(exe))
		return FALSE;

	saveChoice( modPath );

	// same arguments, minus -mod: the saved choice decides
	AsciiString cmd;
	appendArg( cmd, exe );
	for (Int i = 1; i < __argc; ++i)
	{
		if (stricmp(__argv[i], "-mod") == 0)
		{
			++i;
			continue;
		}
		appendArg( cmd, __argv[i] );
	}

	char pid[32];
	sprintf( pid, "%lu", (unsigned long)GetCurrentProcessId() );
	SetEnvironmentVariable( ZH2_RESTART_ENV, pid );

	char *cmdBuf = NEW char[cmd.getLength() + 1];
	strcpy( cmdBuf, cmd.str() );
	STARTUPINFO si;
	memset( &si, 0, sizeof(si) );
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi;
	memset( &pi, 0, sizeof(pi) );
	const BOOL ok = CreateProcess( exe, cmdBuf, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi );
	delete [] cmdBuf;
	SetEnvironmentVariable( ZH2_RESTART_ENV, nullptr );
	if (!ok)
	{
		DEBUG_LOG(("ZH2Mods: restart failed (%lu)", (unsigned long)GetLastError()));
		return FALSE;
	}
	CloseHandle( pi.hThread );
	CloseHandle( pi.hProcess );
	return TRUE;
}
