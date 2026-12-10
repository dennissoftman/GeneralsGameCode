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

// ZH2AIDefense.h /////////////////////////////////////////////////////////////////////////////////
// ZH2: where the skirmish AI puts its base defenses.
//
// Retail put them on a ring around the base, starting straight toward the map's "Center" path (or
// the enemy) and stepping left/right up to 60 degrees; a blocked spot was skipped for good, flank
// requests on maps without flank paths were dropped, and nothing reacted to where attacks came from.
// Now each skirmish AI remembers (fading, half-life 3 minutes) the directions its base was hit
// from, and each defense goes to the direction with the most need: attacks there plus the
// scripts' front/flank wish, divided by the defenses already there. The spot is searched around
// that direction, so a blocked spot no longer leaves the approach open.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

class AIPlayer;
class Player;
class ThingTemplate;
struct Coord3D;

/// once per frame per skirmish AI: note structures in the base hit by enemies
void zh2UpdateAIDefenseThreat( AIPlayer *ai, Player *player );

/** Pick a spot for a base defense. `front` is where the front faces (the Center path or the
	enemy), `flanks` the flank directions (paths, or +-90 degrees when the map has none), `ring`
	the retail ring radius. FALSE: no legal spot (nothing is requested then). */
Bool zh2PlaceAIDefense( AIPlayer *ai, Player *player, const ThingTemplate *defense, Bool flank,
	const Coord3D *front, const Coord3D *flanks, Int flankCount, Real ring, Coord3D *pos, Real *angle );

/// adaptive placement on (ZH2_AB_NO_DEFENSE=<slots>: match-runner slots without it, A/B tests)
Bool zh2AIAdaptiveDefense( const Player *player );

void zh2ResetAIDefense();
