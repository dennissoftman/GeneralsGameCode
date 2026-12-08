/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// FILE: GameTextExtra.cpp ////////////////////////////////////////////////////////////////////////
// ZH2: extra UTF-8 string tables, see GameTextExtra.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/GameTextExtra.h"

#include "Common/FileSystem.h"
#include "Common/Registry.h"

#include <map>

typedef std::map<AsciiString, UnicodeString> ExtraStringMap;
static ExtraStringMap s_extraStrings;
static ExtraStringMap s_overrideStrings;	///< "!LABEL = text": wins over generals.csf

enum { EXTRA_TEXT_MAX = 4096 };

static Int decodeUtf8(const unsigned char *s, Int len, WideChar *out, Int outMax)
{
	Int n = 0;
	Int i = 0;
	while (i < len && n < outMax - 1)
	{
		unsigned int c = s[i];
		unsigned int cp = '?';
		Int extra = 0;
		if (c < 0x80) { cp = c; extra = 0; }
		else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; extra = 1; }
		else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
		else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; extra = 3; }
		++i;
		for (Int k = 0; k < extra && i < len; ++k, ++i)
			cp = (cp << 6) | (s[i] & 0x3F);
		if (cp > 0xFFFF)
			cp = '?';
		if (cp == '\\' && i < len && s[i] == 'n')
		{
			cp = '\n';
			++i;
		}
		out[n++] = (WideChar)cp;
	}
	out[n] = 0;
	return n;
}

static void parseTable(const char *data, Int size)
{
	static WideChar buffer[EXTRA_TEXT_MAX];
	const char *p = data;
	const char *end = data + size;
	if (size >= 3 && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF)
		p += 3;
	while (p < end)
	{
		const char *lineEnd = p;
		while (lineEnd < end && *lineEnd != '\n' && *lineEnd != '\r')
			++lineEnd;
		const char *eq = p;
		while (eq < lineEnd && *eq != '=')
			++eq;
		if (eq < lineEnd && *p != ';' && !(p[0] == '/' && p + 1 < lineEnd && p[1] == '/'))
		{
			const char *ke = eq;
			while (ke > p && (ke[-1] == ' ' || ke[-1] == '\t'))
				--ke;
			const char *ks = p;
			while (ks < ke && (*ks == ' ' || *ks == '\t'))
				++ks;
			const char *vs = eq + 1;
			while (vs < lineEnd && (*vs == ' ' || *vs == '\t'))
				++vs;
			const char *ve = lineEnd;
			while (ve > vs && (ve[-1] == ' ' || ve[-1] == '\t'))
				--ve;
			if (ke > ks)
			{
				char keyBuf[256];
				Int kl = (Int)(ke - ks);
				if (kl > 255)
					kl = 255;
				memcpy(keyBuf, ks, kl);
				keyBuf[kl] = 0;
				// "!LABEL = text" replaces a generals.csf string (a better translation of a retail one)
				const Bool isOverride = keyBuf[0] == '!';
				AsciiString key = isOverride ? keyBuf + 1 : keyBuf;
				key.toLower();
				decodeUtf8((const unsigned char *)vs, (Int)(ve - vs), buffer, EXTRA_TEXT_MAX);
				(isOverride ? s_overrideStrings : s_extraStrings)[key] = UnicodeString(buffer);
			}
		}
		p = lineEnd;
		while (p < end && (*p == '\n' || *p == '\r'))
			++p;
	}
}

void gameTextExtraLoad()
{
	s_extraStrings.clear();
	s_overrideStrings.clear();
	if (TheFileSystem == nullptr)
		return;

	AsciiString dir;
	dir.format("Data\\%s\\Strings\\", GetRegistryLanguage().str());
	FilenameList files;
	TheFileSystem->getFileListInDirectory(dir, "*.txt", files, FALSE);

	for (FilenameListIter fit = files.begin(); fit != files.end(); ++fit)
	{
		File *file = TheFileSystem->openFile(fit->str(), File::READ | File::BINARY);
		if (file == nullptr)
			continue;
		Int size = file->size();
		char *data = NEW char[size + 1];
		Int got = file->read(data, size);
		file->close();
		if (got < 0)
			got = 0;
		data[got] = 0;
		parseTable(data, got);
		delete [] data;
	}
}

static Bool fetchFrom(const ExtraStringMap& map, const char *label, UnicodeString &text)
{
	if (map.empty() || label == nullptr)
		return FALSE;
	AsciiString lower = label;
	lower.toLower();
	ExtraStringMap::const_iterator it = map.find(lower);
	if (it == map.end())
		return FALSE;
	text = it->second;
	return TRUE;
}

Bool gameTextOverrideFetch(const char *label, UnicodeString &text)
{
	return fetchFrom(s_overrideStrings, label, text);
}

Bool gameTextExtraFetch(const char *label, UnicodeString &text)
{
	if (s_extraStrings.empty() || label == nullptr)
		return FALSE;
	AsciiString lower = label;
	lower.toLower();
	ExtraStringMap::const_iterator it = s_extraStrings.find(lower);
	if (it == s_extraStrings.end())
		return FALSE;
	text = it->second;
	return TRUE;
}
