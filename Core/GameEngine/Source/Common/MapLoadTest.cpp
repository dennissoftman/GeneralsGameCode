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

// FILE: MapLoadTest.cpp //////////////////////////////////////////////////////////////////////////
// ZH2: release-mode map load test, see MapLoadTest.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/MapLoadTest.h"

#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/MapObject.h"
#include "Common/PlayerList.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"

Int TheMapLoadTestFrames = 0;

// "Maps\USA01.map" -> "Maps\USA01\USA01.map" (like the static helper in CommandLine.cpp)
static AsciiString longMapPath(const char *shortPath)
{
	AsciiString path = shortPath;
	AsciiString token;
	AsciiString result;
	path.nextToken(&token, "\\/");
	while (!token.endsWithNoCase(".map") && !token.isEmpty())
	{
		result.concat(token);
		result.concat('\\');
		path.nextToken(&token, "\\/");
	}
	if (!token.endsWithNoCase(".map"))
		return AsciiString(shortPath);
	token.truncateBy(4);
	result.concat(token);
	result.concat('\\');
	result.concat(token);
	result.concat(".map");
	return result;
}

Int parseMapLoadTest(char *args[], int num)
{
	if (num > 1)
	{
		TheWritableGlobalData->m_initialFile = longMapPath(args[1]);
		TheMapLoadTestFrames = 300;
		if (num > 2 && atoi(args[2]) > 0)
		{
			TheMapLoadTestFrames = atoi(args[2]);
			return 3;
		}
	}
	return 2;
}

static FILE *openLog()
{
	char path[_MAX_PATH];
	const char *tmp = getenv("TEMP");
	snprintf(path, ARRAY_SIZE(path), "%s\\zh_maptest.log", tmp ? tmp : ".");
	return fopen(path, "a");
}

void mapLoadTestLog(const char *text, UnsignedInt value)
{
	if (TheMapLoadTestFrames <= 0)
		return;
	FILE *f = openLog();
	if (f)
	{
		fprintf(f, "  %s %u\n", text, value);
		fclose(f);
	}
}

void mapLoadTestUpdate(UnsignedInt frame)
{
	if (TheMapLoadTestFrames <= 0 || TheGameLogic == nullptr)
		return;

	static UnsignedInt s_lastLoggedFrame = 0xffffffff;
	if ((frame % 100) == 0 && frame != s_lastLoggedFrame)
	{
		s_lastLoggedFrame = frame;
		mapLoadTestLog(TheGameLogic->isInGame() ? "frame (in game)" : "frame (not in game)", frame);
	}

	if (!TheGameLogic->isInGame() || frame < (UnsignedInt)TheMapLoadTestFrames)
		return;

	FILE *f = openLog();
	if (f)
	{
		Int objects = 0;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
			++objects;
		fprintf(f, "OK %s frames=%u objects=%d players=%d\n", TheGlobalData->m_mapName.str(), frame, objects,
			ThePlayerList ? ThePlayerList->getPlayerCount() : 0);
		fclose(f);
	}
	TheMapLoadTestFrames = 0;
	TheGameEngine->setQuitting(TRUE);
}
