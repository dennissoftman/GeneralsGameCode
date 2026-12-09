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

// FILE: GameTextExtra.h //////////////////////////////////////////////////////////////////////////
// ZH2: extra string tables. Every Data\<language>\Strings\*.txt file (loose or in a .big) is read as
// UTF-8 text with one "LABEL = text" entry per line. Lines starting with ';' or '//' are comments,
// "\n" is a line break. GameTextManager looks these labels up after generals.csf, so mods can add
// strings without shipping a whole copy of generals.csf. "!LABEL = text" replaces a generals.csf string
// instead (looked up first): for retail translations that read badly.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/AsciiString.h"
#include "Common/UnicodeString.h"

/// (Re)load all extra string tables of the current language.
void gameTextExtraLoad();

/// Look up a label (case insensitive). Returns TRUE and sets 'text' when it exists.
Bool gameTextExtraFetch(const char *label, UnicodeString &text);

/// A "!LABEL" replacement of a generals.csf string. Returns TRUE and sets 'text' when it exists.
Bool gameTextOverrideFetch(const char *label, UnicodeString &text);
