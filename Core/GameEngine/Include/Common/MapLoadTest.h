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

// FILE: MapLoadTest.h ////////////////////////////////////////////////////////////////////////////
// ZH2: release-mode map load test.
//   generalszh.exe -headless -mapLoadTest Maps\USA01.map [frames]
// loads the map as a single player game, runs that many logic frames (default 300), appends progress
// and one "OK <map> frames= objects= players=" line to %TEMP%\zh_maptest.log and quits.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

extern Int TheMapLoadTestFrames;	///< > 0 while a map load test runs

/// Command line parser for -mapLoadTest.
Int parseMapLoadTest(char *args[], int num);

/// Append "  <text> <value>" to the log (only during a map load test).
void mapLoadTestLog(const char *text, UnsignedInt value);

/// Called every logic frame: logs progress and quits the game when the test is done.
void mapLoadTestUpdate(UnsignedInt frame);
