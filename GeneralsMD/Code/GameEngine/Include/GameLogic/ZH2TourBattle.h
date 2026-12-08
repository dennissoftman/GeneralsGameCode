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
// FILE: ZH2TourBattle.h //////////////////////////////////////////////////////////////////////////
// ZH2 Nation Tour battles: the player's spoils of war and the enemy's traits (ChallengeTour.h).
//
// 1 s into a tour battle (after the map's start scripts have set the money and placed the units):
// the player gets the spoils' money and general points and Veteran starting units; every enemy
// computer player gets the War chest money. From then on the enemy's units and structures get
// their traits (Veteran army, Fortified, Hardened) once each, the ones already there and every
// new one (checked twice a second).
//
// A loaded save doesn't give anything twice: the start bonuses are skipped, and the objects that
// exist when it is first checked count as done.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

/// every logic frame, after the command list
void zh2UpdateTourBattle();

/// new game / game loaded
void zh2ResetTourBattle();
