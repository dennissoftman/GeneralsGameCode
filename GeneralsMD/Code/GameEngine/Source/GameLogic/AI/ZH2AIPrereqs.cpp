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
// FILE: ZH2AIPrereqs.cpp /////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI builds prerequisites first. See ZH2AIPrereqs.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2AIPrereqs.h"

#include <set>

#include "Common/BuildAssistant.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/ProductionPrerequisite.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "GameClient/ControlBar.h"
#include "GameClient/TerrainVisual.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/ZH2AI.h"

namespace
{
	enum { MAX_DEPTH = 6, MAX_GROUP = 8 };

	std::set<AsciiString> *s_had[MAX_PLAYER_COUNT];	///< names of buildings each AI has had (membership only)

	Bool s_abRead = FALSE;
	AsciiString s_abOff;

	Bool hadBuilding( const Player *player, const ThingTemplate *t )
	{
		const Int i = player->getPlayerIndex();
		return i >= 0 && i < MAX_PLAYER_COUNT && s_had[i] && s_had[i]->count( t->getName() ) > 0;
	}

	/// owned, finished or not
	Bool ownsAny( const Player *player, const ThingTemplate *t )
	{
		Int count = 0;
		player->countObjectsByThingTemplate( 1, &t, TRUE, &count, FALSE );
		return count > 0;
	}

	/// a priority build-list entry for `t` that isn't built yet
	Bool isRequested( Player *player, const ThingTemplate *t )
	{
		for (BuildListInfo *info = player->getBuildList(); info; info = info->getNext())
		{
			if (info->isPriorityBuild() && info->getTemplateName() == t->getName()
				&& TheGameLogic->findObjectByID( info->getObjectID() ) == nullptr)
				return TRUE;
		}
		return FALSE;
	}

	/// one of the AI's builders can put `t` up (its command set has it, prerequisites met)
	Bool canBuilderMake( const Player *player, const ThingTemplate *t )
	{
		for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
		{
			if (o->getControllingPlayer() != player || !o->isKindOf( KINDOF_DOZER ) || o->isEffectivelyDead())
				continue;
			if (TheBuildAssistant->isPossibleToMakeUnit( o, t ))
				return TRUE;
		}
		return FALSE;
	}

	/// ZH2_BUILD_LOG=<file> (tests only); `debug`: also the script debug window (actual requests)
	void note( const Player *player, const char *what, const ThingTemplate *t, const ThingTemplate *forWhat, Bool debug = FALSE )
	{
		if (debug)
		{
			AsciiString msg;
			msg.format( "ZH2: %s %s (needed for %s)", what, t->getName().str(), forWhat ? forWhat->getName().str() : "?" );
			TheScriptEngine->AppendDebugMessage( msg, false );
		}
		static Int s_logState = -1;
		if (s_logState < 0)
		{
			const char *path = getenv( "ZH2_BUILD_LOG" );
			s_logState = (path && *path) ? 1 : 0;
		}
		if (s_logState == 0)
			return;
		if (FILE *f = fopen( getenv( "ZH2_BUILD_LOG" ), "a" ))
		{
			fprintf( f, "%u\t%d\tresolve\t%s\t%s\t%s\n", TheGameLogic->getFrame(), player->getPlayerIndex(),
				what, t->getName().str(), forWhat ? forWhat->getName().str() : "?" );
			fclose( f );
		}
	}

	/// ask for `t`: its unbuilt build-list entry, or a new one in the base
	Bool request( AIPlayer *ai, Player *player, const ThingTemplate *t, const ThingTemplate *forWhat )
	{
		if (!canBuilderMake( player, t ))
			return FALSE;
		for (BuildListInfo *info = player->getBuildList(); info; info = info->getNext())
		{
			if (info->getTemplateName() != t->getName() || !info->isBuildable())
				continue;
			if (TheGameLogic->findObjectByID( info->getObjectID() ) != nullptr)
				continue;
			info->markPriorityBuild();
			zh2NotePriorityBuild( info );
			note( player, "requests", t, forWhat, TRUE );
			return TRUE;
		}
		if (zh2PlanBuildingInBase( ai, player, t ))
		{
			note( player, "plans in base", t, forWhat, TRUE );
			return TRUE;
		}
		return FALSE;
	}

	ZH2PrereqResult resolve( AIPlayer *ai, Player *player, const ThingTemplate *goal, Bool onlyLost, Int depth )
	{
		if (depth > MAX_DEPTH)
			return ZH2_PREREQ_BLOCKED;
		for (Int i = 0; i < goal->getPrereqCount(); ++i)
		{
			const ProductionPrerequisite *pre = goal->getNthPrereq( i );
			if (pre->isSatisfied( player ))
				continue;
			const ThingTemplate *group[MAX_GROUP];
			Bool science = FALSE;
			const Int n = pre->zh2FirstMissingGroup( player, group, MAX_GROUP, &science );
			if (n == 0)
			{
				note( player, "blocked by a science", goal, goal );
				return ZH2_PREREQ_BLOCKED;	// a science (general's promotion): nothing to build
			}
			for (Int k = 0; k < n; ++k)
			{
				if (ownsAny( player, group[k] ))
					note( player, "waits for (owned, under construction)", group[k], goal );
				else if (isRequested( player, group[k] ))
					note( player, "waits for (requested)", group[k], goal );
			}
			// one of them on its way already
			for (Int k = 0; k < n; ++k)
			{
				if (ownsAny( player, group[k] ) || isRequested( player, group[k] ))
					return ZH2_PREREQ_WORKING;
			}
			for (Int k = 0; k < n; ++k)
			{
				const ThingTemplate *t = group[k];
				if (!t->isKindOf( KINDOF_STRUCTURE ))
					continue;	// a unit prerequisite: not ours to build here
				if (onlyLost && !hadBuilding( player, t ))
					continue;
				const ZH2PrereqResult r = resolve( ai, player, t, onlyLost, depth + 1 );
				if (r == ZH2_PREREQ_WORKING)
					return ZH2_PREREQ_WORKING;
				if (r == ZH2_PREREQ_BLOCKED)
					continue;
				if (request( ai, player, t, goal ))
					return ZH2_PREREQ_WORKING;
			}
			return ZH2_PREREQ_BLOCKED;
		}
		return ZH2_PREREQ_MET;
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2AIResolvesPrereqs( const Player *constPlayer )
{
	Player *player = const_cast<Player *>( constPlayer );	// isSkirmishAIPlayer isn't const
	if (player == nullptr || !player->isSkirmishAIPlayer() || TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER)
		return FALSE;
	if (!s_abRead)
	{
		s_abRead = TRUE;
		const char *ab = getenv( "ZH2_AB_NO_PREREQS" );
		s_abOff = ab ? ab : "";
	}
	if (s_abOff.isEmpty())
		return TRUE;
	const Int slot = ThePlayerList->getSlotIndex( player->getPlayerIndex() );
	return !(slot >= 0 && slot <= 9 && strchr( s_abOff.str(), '0' + slot ) != nullptr);
}

//-------------------------------------------------------------------------------------------------
Bool zh2PrereqsMet( const Player *player, const ThingTemplate *goal )
{
	if (player == nullptr || goal == nullptr)
		return TRUE;
	for (Int i = 0; i < goal->getPrereqCount(); ++i)
	{
		if (!goal->getNthPrereq( i )->isSatisfied( player ))
			return FALSE;
	}
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
ZH2PrereqResult zh2ResolvePrereqs( AIPlayer *ai, Player *player, const ThingTemplate *goal, Bool onlyLost )
{
	if (ai == nullptr || player == nullptr || goal == nullptr || !zh2AIResolvesPrereqs( player ))
		return ZH2_PREREQ_BLOCKED;
	return resolve( ai, player, goal, onlyLost, 0 );
}

//-------------------------------------------------------------------------------------------------
void zh2RequestUpgradeBuilding( AIPlayer *ai, Player *player, const UpgradeTemplate *upgrade )
{
	if (ai == nullptr || player == nullptr || upgrade == nullptr || !zh2AIResolvesPrereqs( player ))
		return;
	for (BuildListInfo *info = player->getBuildList(); info; info = info->getNext())
	{
		const ThingTemplate *t = TheThingFactory->findTemplate( info->getTemplateName() );
		if (t == nullptr || !hadBuilding( player, t ))
			continue;
		const CommandSet *set = TheControlBar->findCommandSet( t->friend_getCommandSetString() );
		if (set == nullptr)
			continue;
		Bool offers = FALSE;
		for (Int j = 0; j < MAX_COMMANDS_PER_SET && !offers; ++j)
		{
			const CommandButton *button = set->getCommandButton( j );
			offers = button && button->getUpgradeTemplate() && button->getUpgradeTemplate()->getUpgradeName() == upgrade->getUpgradeName();
		}
		if (!offers)
			continue;
		if (ownsAny( player, t ) || isRequested( player, t ))
			return;	// it's there (under construction) or on its way
		if (resolve( ai, player, t, TRUE, 1 ) == ZH2_PREREQ_MET)
			request( ai, player, t, nullptr );
		return;
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2PlanBuildingInBase( AIPlayer *ai, Player *player, const ThingTemplate *building )
{
	Coord3D center;
	if (ai == nullptr || !ai->getBaseCenter( &center ))
		return FALSE;
	const Real angle = ai->zh2LayoutAngle( building->getPlacementViewAngle() );
	const Real step = 2 * PATHFIND_CELL_SIZE_F;
	const Real maxRadius = 80 * PATHFIND_CELL_SIZE_F;
	for (Real radius = step; radius <= maxRadius; radius += step)
	{
		const Int count = 8 + (Int)(radius / step) * 2;
		for (Int i = 0; i < count; ++i)
		{
			const Real a = (2 * PI * i) / count;
			Coord3D pos = center;
			pos.x += radius * Cos( a );
			pos.y += radius * Sin( a );
			if (TheBuildAssistant->isLocationLegalToBuild( &pos, building, angle,
					BuildAssistant::CLEAR_PATH | BuildAssistant::TERRAIN_RESTRICTIONS | BuildAssistant::NO_OBJECT_OVERLAP,
					nullptr, player ) != LBC_OK)
				continue;
			TheTerrainVisual->removeAllBibs();	// isLocationLegalToBuild adds bib feedback
			pos.z = 0;	// build list locations are ground relative
			player->addToPriorityBuildList( building->getName(), &pos, angle );
			return TRUE;
		}
	}
	TheTerrainVisual->removeAllBibs();
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
void zh2NoteAIBuildingHad( const Player *player, const ThingTemplate *building )
{
	const Int i = player ? player->getPlayerIndex() : -1;
	if (i < 0 || i >= MAX_PLAYER_COUNT || building == nullptr)
		return;
	if (s_had[i] == nullptr)
		s_had[i] = new std::set<AsciiString>;
	s_had[i]->insert( building->getName() );
}

//-------------------------------------------------------------------------------------------------
// ZH2_TEST_KILL=<slot>:<template>:<minute>[,...] (tests only): at that game minute, every finished
// <template> of the match-runner slot is destroyed, to see the AI rebuild a lost prerequisite.
void zh2TestKill()
{
	static Int s_state = -1;
	if (s_state < 0)
	{
		const char *v = getenv( "ZH2_TEST_KILL" );
		s_state = (v && *v) ? 1 : 0;
	}
	// ZH2_TEST_DUMP=<minute>: every structure (owner slot, template, x, y, facing) into ZH2_BUILD_LOG
	static Int s_dump = -2;
	if (s_dump == -2)
	{
		const char *v = getenv( "ZH2_TEST_DUMP" );
		s_dump = (v && *v) ? atoi( v ) : -1;
	}
	if (s_dump >= 0 && TheGameLogic->getFrame() == (UnsignedInt)(s_dump * 60 * LOGICFRAMES_PER_SECOND) && getenv( "ZH2_BUILD_LOG" ))
	{
		if (FILE *f = fopen( getenv( "ZH2_BUILD_LOG" ), "a" ))
		{
			for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
			{
				const Player *owner = o->getControllingPlayer();
				if (owner == nullptr || !o->isKindOf( KINDOF_STRUCTURE ))
					continue;
				const Int slot = ThePlayerList->getSlotIndex( owner->getPlayerIndex() );
				fprintf( f, "%u\t%d\tdump\t%s\t%.1f\t%.1f\t%.3f\t%.1f\t%.1f\n", TheGameLogic->getFrame(), slot,
					o->getTemplate()->getName().str(), o->getPosition()->x, o->getPosition()->y, o->getOrientation(),
					o->getGeometryInfo().getMajorRadius(), o->getGeometryInfo().getMinorRadius() );
			}
			fclose( f );
		}
	}
	if (s_state == 0 || TheGameLogic->getFrame() % LOGICFRAMES_PER_SECOND != 0)
		return;
	AsciiString spec = getenv( "ZH2_TEST_KILL" );
	AsciiString item;
	while (spec.nextToken( &item, "," ))
	{
		Int slot = -1, minute = -1;
		char name[128] = "";
		if (sscanf( item.str(), "%d:%127[^:]:%d", &slot, name, &minute ) != 3)
			continue;
		if (TheGameLogic->getFrame() != (UnsignedInt)(minute * 60 * LOGICFRAMES_PER_SECOND))
			continue;
		for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
		{
			const Player *owner = o->getControllingPlayer();
			if (owner == nullptr || ThePlayerList->getSlotIndex( owner->getPlayerIndex() ) != slot)
				continue;
			if (o->getTemplate()->getName() == name && !o->isEffectivelyDead()
				&& !o->getStatusBits().test( OBJECT_STATUS_UNDER_CONSTRUCTION ))
				o->kill();
		}
	}
}

//-------------------------------------------------------------------------------------------------
void zh2ResetAIPrereqs()
{
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		delete s_had[i];
		s_had[i] = nullptr;
	}
}
