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
// FILE: ZH2AIPrereqs.h ///////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI builds what it wants by building its prerequisites first.
//
// Retail never read the Prerequisites of what it built: a chain came out right only because the
// skirmish scripts asked for buildings in that order. A requested building whose prerequisite had
// been destroyed (a Patriot without a Power Plant, a Supply Drop Zone without the Strategy Center)
// was picked every time, refused, and held up every request behind it.
//
// Now a requested building whose prerequisites aren't met is skipped, and the missing prerequisite is
// requested instead (and its own, recursively): the unbuilt build-list entry for it, or a new one at the
// nearest legal spot to the base centre. For teams and upgrades only a building the AI has had and lost
// is rebuilt, so the AI doesn't tech into something the scripts never asked for. Skirmish AIs only.
// Deterministic: build-list order, object order, no client state.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

class AIPlayer;
class Player;
class ThingTemplate;
class UpgradeTemplate;

enum ZH2PrereqResult
{
	ZH2_PREREQ_MET,		///< every prerequisite is there
	ZH2_PREREQ_WORKING,	///< a missing prerequisite is requested or under construction
	ZH2_PREREQ_BLOCKED	///< can't be helped (a science, nothing the AI can build or may rebuild)
};

/// all of `goal`'s prerequisites are met for `player` (finished buildings, sciences)
Bool zh2PrereqsMet( const Player *player, const ThingTemplate *goal );

/// Request what `goal` is missing. `onlyLost`: only buildings the AI has had before.
ZH2PrereqResult zh2ResolvePrereqs( AIPlayer *ai, Player *player, const ThingTemplate *goal, Bool onlyLost );

/// The AI asked for an upgrade no finished building of its can make: rebuild a lost one that can.
void zh2RequestUpgradeBuilding( AIPlayer *ai, Player *player, const UpgradeTemplate *upgrade );

/// Plan `building` at the nearest legal spot to the AI's base centre (a priority build-list entry).
Bool zh2PlanBuildingInBase( AIPlayer *ai, Player *player, const ThingTemplate *building );

/// Remember that the AI has (had) this finished building (called from the base-building loop).
void zh2NoteAIBuildingHad( const Player *player, const ThingTemplate *building );

/// ZH2_AB_NO_PREREQS=<slots>: match-runner slots without it (A/B tests)
Bool zh2AIResolvesPrereqs( const Player *player );

/// ZH2_TEST_KILL test hook (every frame)
void zh2TestKill();

void zh2ResetAIPrereqs();
