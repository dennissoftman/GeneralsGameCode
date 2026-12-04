// FILE: ZH2TextFallback.cpp //////////////////////////////////////////////////////////////////////
// ZH2: a mod's text in the player's language where the mod didn't change it. See ZH2TextFallback.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2TextFallback.h"

#include <vector>

#include "Common/file.h"
#include "Common/ZH2Mods.h"

namespace
{
	UnsignedInt u32( const unsigned char *p )
	{
		return (UnsignedInt)p[0] | ((UnsignedInt)p[1] << 8) | ((UnsignedInt)p[2] << 16) | ((UnsignedInt)p[3] << 24);
	}

	UnsignedInt tag( char a, char b, char c, char d )
	{
		return ((UnsignedInt)a << 24) | ((UnsignedInt)b << 16) | ((UnsignedInt)c << 8) | (UnsignedInt)d;
	}

	/// a .csf: header, then per label "LBL " count length name, per string "STR "/"STRW" length and
	/// length UTF-16 characters stored inverted ("STRW" adds a wave name). The first string counts.
	Bool readCsf( File *file, std::map<AsciiString, UnicodeString>& out )
	{
		if (file == nullptr)
			return FALSE;
		const Int size = file->size();
		std::vector<unsigned char> data( size > 0 ? size : 0 );
		const Bool ok = size >= 24 && file->read( &data[0], size ) == size;
		file->close();
		if (!ok || u32( &data[0] ) != tag( 'C', 'S', 'F', ' ' ))
			return FALSE;

		const unsigned char *p = &data[0];
		const unsigned char *end = p + size;
		const UnsignedInt labels = u32( p + 8 );
		p += 24;
		std::vector<WideChar> text;
		for (UnsignedInt l = 0; l < labels; ++l)
		{
			if (end - p < 12 || u32( p ) != tag( 'L', 'B', 'L', ' ' ))
				return FALSE;
			const UnsignedInt count = u32( p + 4 );
			const UnsignedInt nameLen = u32( p + 8 );
			p += 12;
			if ((UnsignedInt)(end - p) < nameLen)
				return FALSE;
			AsciiString name;
			name.set( (const char *)p, nameLen );
			name.toLower();
			p += nameLen;
			for (UnsignedInt s = 0; s < count; ++s)
			{
				if (end - p < 8)
					return FALSE;
				const UnsignedInt id = u32( p );
				const UnsignedInt len = u32( p + 4 );
				p += 8;
				if ((UnsignedInt)(end - p) / 2 < len)
					return FALSE;
				if (s == 0)
				{
					text.resize( len + 1 );
					for (UnsignedInt c = 0; c < len; ++c)
						text[c] = (WideChar)(~((UnsignedInt)p[2 * c] | ((UnsignedInt)p[2 * c + 1] << 8)) & 0xFFFF);
					text[len] = 0;
					out[name] = UnicodeString( &text[0] );
				}
				p += 2 * len;
				if (id == tag( 'S', 'T', 'R', 'W' ))
				{
					if (end - p < 4)
						return FALSE;
					const UnsignedInt waveLen = u32( p );
					p += 4;
					if ((UnsignedInt)(end - p) < waveLen)
						return FALSE;
					p += waveLen;
				}
			}
		}
		return TRUE;
	}

	/// English text compared loosely: ASCII case, runs of spaces and line breaks, outer spaces
	Bool sameEnglish( const UnicodeString& a, const UnicodeString& b )
	{
		const WideChar *pa = a.str();
		const WideChar *pb = b.str();
		struct Reader
		{
			const WideChar *p;
			Bool started;
			WideChar next()	///< 0 at the end; one ' ' per run of spaces between words
			{
				Bool space = FALSE;
				while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
				{
					space = TRUE;
					++p;
				}
				if (*p == 0)
					return 0;
				if (space && started)
					return ' ';
				started = TRUE;
				WideChar c = *p++;
				if (c >= 'A' && c <= 'Z')
					c = (WideChar)(c - 'A' + 'a');
				return c;
			}
		};
		Reader ra = { pa, FALSE };
		Reader rb = { pb, FALSE };
		for (;;)
		{
			const WideChar ca = ra.next();
			const WideChar cb = rb.next();
			if (ca != cb)
				return FALSE;
			if (ca == 0)
				return TRUE;
		}
	}
}

//-------------------------------------------------------------------------------------------------
Bool ZH2TextFallback::load( const AsciiString& csfPath )
{
	m_english.clear();
	m_local.clear();
	if (!readCsf( zh2OpenBaseGameFile( "Data\\English\\generals.csf", "EnglishZH.big" ), m_english )
		|| !readCsf( zh2OpenBaseGameFile( csfPath.str(), nullptr ), m_local ))
	{
		m_english.clear();
		m_local.clear();
		return FALSE;
	}
	return TRUE;
}

const UnicodeString *ZH2TextFallback::translate( const AsciiString& label, const UnicodeString& text ) const
{
	if (m_local.empty())
		return nullptr;
	AsciiString key = label;
	key.toLower();
	Table::const_iterator en = m_english.find( key );
	if (en == m_english.end() || !sameEnglish( text, en->second ))
		return nullptr;
	Table::const_iterator local = m_local.find( key );
	if (local == m_local.end() || local->second.isEmpty())
		return nullptr;
	return &local->second;
}
