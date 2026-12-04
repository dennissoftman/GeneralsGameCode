// FILE: ZH2TextFallback.h ////////////////////////////////////////////////////////////////////////
// ZH2: a mod's text in the player's language where the mod didn't change it.
//
// Many mods (Shockwave, ...) ship their whole string table (Data\Generals.str, or their own
// Data\<language>\generals.csf), all in English, and it replaces the base game's. On a translated
// install (the Russian pack) the menus then turn English while ZH 2.0's own strings stay translated.
//
// When the active mod supplies the main string table, GameTextManager::init gives every mod string
// that is vanilla English word for word (case and spacing ignored) the base game's translation:
// - vanilla English: Data\English\generals.csf in EnglishZH.big;
// - the translation: Data\<language>\generals.csf from the base game's archives (the mod's skipped),
//   on the Russian install the Russian one in !00RussianZH2.big.
// Strings the mod added or reworded stay as the mod has them. Nothing happens without a mod, on an
// English install (the two tables are the same) or when either table is missing. Text only: it
// changes nothing the game logic sees.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/AsciiString.h"
#include "Common/UnicodeString.h"

#include <map>

class ZH2TextFallback
{
public:
	/// reads vanilla English and the base game's table at csfPath; FALSE if there is nothing to do
	Bool load( const AsciiString& csfPath );
	/// the base game's translation of a mod string that is vanilla English, else nullptr
	const UnicodeString *translate( const AsciiString& label, const UnicodeString& text ) const;

private:
	typedef std::map<AsciiString, UnicodeString> Table;	///< lower-case label -> text
	Table m_english;
	Table m_local;
};
