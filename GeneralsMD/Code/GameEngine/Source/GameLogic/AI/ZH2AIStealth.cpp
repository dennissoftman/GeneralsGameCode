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
// FILE: ZH2AIStealth.cpp /////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI uses its own stealth. See ZH2AIStealth.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2AIStealth.h"

#include <map>

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/ZH2AI.h"
#include "GameLogic/ZH2Stealth.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/StealthUpdate.h"

namespace
{
	enum
	{
		CHECK_INTERVAL = LOGICFRAMES_PER_SECOND / 2,
		APPROACH_MAX_FRAMES = 4 * 60 * LOGICFRAMES_PER_SECOND,	///< still sneaking after this: strike anyway
		RELAUNCH_FRAMES = 60 * LOGICFRAMES_PER_SECOND,			///< a launch this soon after a strike is the same attack
		HIT_FRAMES = 2 * LOGICFRAMES_PER_SECOND					///< hit this recently: strike
	};
	const Real HIDDEN_SHARE = 0.6f;	///< a hidden team: at least this share of its ground units' cost can hide
	const Real STRIKE_RANGE = 250.0f;	///< an enemy the AI knows this close to one of the team's units: strike

	struct HiddenTeam
	{
		Int player;
		Int enemy;
		UnsignedInt start;
		UnsignedInt struck;		///< frame it struck (0: still sneaking)
	};
	typedef std::map<TeamID, HiddenTeam> HiddenTeams;	// by ID: the same order on every machine
	HiddenTeams *s_teams = nullptr;

	Bool s_abRead = FALSE;
	AsciiString s_abOff;	///< ZH2_AB_NO_STEALTH_TACTICS: match-runner slots without it

	/// ZH2_STEALTH_LOG=<file>: hidden approaches and why they struck (tests only)
	FILE *openLog()
	{
		const char *path = getenv( "ZH2_STEALTH_LOG" );
		return path && *path ? fopen( path, "a" ) : nullptr;
	}

	Bool canHide( const Object *obj )
	{
		return obj->getStealth() != nullptr
			&& (obj->testStatus( OBJECT_STATUS_CAN_STEALTH ) || obj->testStatus( OBJECT_STATUS_STEALTHED ));
	}

	Bool groundUnit( const Object *obj )
	{
		return !obj->isEffectivelyDead() && !obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isKindOf( KINDOF_AIRCRAFT )
			&& obj->getContainedBy() == nullptr;
	}

	Bool hitRecently( const Object *obj, UnsignedInt now )
	{
		const BodyModuleInterface *body = obj->getBodyModule();
		if (body == nullptr)
			return FALSE;
		const UnsignedInt *stamp = body->getLastDamageTimestamp();
		if (stamp == nullptr || *stamp == 0xffffffff || *stamp + HIT_FRAMES < now)
			return FALSE;
		const DamageInfo *dmg = body->getLastDamageInfo();
		return dmg && dmg->in.m_damageType != DAMAGE_HEALING;
	}

	/// an enemy the AI knows is close to `obj`
	Bool knownEnemyClose( Player *ai, Object *obj )
	{
		PartitionFilterRelationship enemies( obj, PartitionFilterRelationship::ALLOW_ENEMIES );
		PartitionFilterAlive alive;
		PartitionFilterSameMapStatus sameMap( obj );
		PartitionFilter *filters[] = { &enemies, &alive, &sameMap, nullptr };
		SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( obj, STRIKE_RANGE, FROM_BOUNDINGSPHERE_2D, filters );
		MemoryPoolObjectHolder hold( iter );
		for (Object *them = iter->first(); them; them = iter->next())
		{
			if (them->isKindOf( KINDOF_MINE ) || them->isKindOf( KINDOF_PROJECTILE ) || them->isKindOf( KINDOF_INERT )
				|| them->isKindOf( KINDOF_UNATTACKABLE ) || them->isKindOf( KINDOF_BOOBY_TRAP ) || them->isKindOf( KINDOF_DEMOTRAP ))
				continue;
			if (zh2AIKnowsObjectNow( ai, them ))
				return TRUE;
		}
		return FALSE;
	}

	/// time to strike: an enemy close, hit, spotted, or sneaking too long (why: for the log)
	Bool shouldStrike( Team *team, Player *ai, Player *enemy, const HiddenTeam& h, UnsignedInt now, const char **why )
	{
		*why = "timeout";
		if (now - h.start > APPROACH_MAX_FRAMES)
			return TRUE;
		for (DLINK_ITERATOR<Object> it = team->iterate_TeamMemberList(); !it.done(); it.advance())
		{
			Object *obj = it.cur();
			if (!groundUnit( obj ))
				continue;
			*why = "hit";
			if (hitRecently( obj, now ))
				return TRUE;
			*why = "spotted";
			if (canHide( obj ) && obj->testStatus( OBJECT_STATUS_STEALTHED ) && zh2StealthDetectedFor( obj, enemy ))
				return TRUE;
			*why = "enemy close";
			if (knownEnemyClose( ai, obj ))
				return TRUE;
		}
		return FALSE;
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2AIStealthTactics( Player *player )
{
	if (player == nullptr || !player->isSkirmishAIPlayer() || TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER)
		return FALSE;	// campaign and challenge maps are scripted
	if (!s_abRead)
	{
		s_abRead = TRUE;
		const char *ab = getenv( "ZH2_AB_NO_STEALTH_TACTICS" );
		s_abOff = ab ? ab : "";
	}
	if (s_abOff.isEmpty())
		return TRUE;
	const Int slot = ThePlayerList->getSlotIndex( player->getPlayerIndex() );
	return !(slot >= 0 && slot <= 9 && strchr( s_abOff.str(), '0' + slot ) != nullptr);
}

//-------------------------------------------------------------------------------------------------
Bool zh2IsHiddenTeam( Team *team )
{
	if (team == nullptr)
		return FALSE;
	Real total = 0, hidden = 0;
	for (DLINK_ITERATOR<Object> it = team->iterate_TeamMemberList(); !it.done(); it.advance())
	{
		const Object *obj = it.cur();
		if (!groundUnit( obj ))
			continue;
		const Real cost = (Real)obj->getTemplate()->calcCostToBuild( obj->getControllingPlayer() ) + 1.0f;
		total += cost;
		if (canHide( obj ))
			hidden += cost;
	}
	return total > 0 && hidden >= HIDDEN_SHARE * total;
}

//-------------------------------------------------------------------------------------------------
void zh2NoteHiddenApproach( Player *ai, Team *team )
{
	if (team == nullptr || !zh2AIStealthTactics( ai ))
		return;
	Player *enemy = TheScriptEngine->getSkirmishEnemyPlayer();
	if (enemy == nullptr)
		return;
	if (s_teams == nullptr)
		s_teams = new HiddenTeams;
	const UnsignedInt now = TheGameLogic->getFrame();
	HiddenTeams::iterator it = s_teams->find( team->getID() );
	if (it != s_teams->end() && it->second.struck != 0 && now - it->second.struck < RELAUNCH_FRAMES)
		return;	// the follow order of a launch that has already struck
	if (it != s_teams->end() && it->second.struck == 0)
		return;	// the follow order after the move order of the same launch
	if (!zh2IsHiddenTeam( team ))
	{
		if (it != s_teams->end())
			s_teams->erase( it );
		return;
	}
	HiddenTeam h;
	h.player = ai->getPlayerIndex();
	h.enemy = enemy->getPlayerIndex();
	h.start = now;
	h.struck = 0;
	(*s_teams)[team->getID()] = h;
	if (FILE *f = openLog())
	{
		fprintf( f, "frame %u player %d team \"%s\" hidden approach\n", now, h.player, team->getPrototype()->getName().str() );
		fclose( f );
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2InHiddenApproach( const Object *obj )
{
	if (s_teams == nullptr || s_teams->empty() || obj == nullptr)
		return FALSE;
	return zh2IsTeamInHiddenApproach( obj->getTeam() );
}

Bool zh2IsTeamInHiddenApproach( const Team *team )
{
	if (s_teams == nullptr || team == nullptr)
		return FALSE;
	HiddenTeams::const_iterator it = s_teams->find( team->getID() );
	return it != s_teams->end() && it->second.struck == 0;
}

//-------------------------------------------------------------------------------------------------
void zh2UpdateAIStealth()
{
	if (s_teams == nullptr || s_teams->empty())
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	if (now % CHECK_INTERVAL != 0)
		return;
	for (HiddenTeams::iterator it = s_teams->begin(); it != s_teams->end(); )
	{
		HiddenTeam& h = it->second;
		Team *team = TheTeamFactory->findTeamByID( it->first );
		Player *ai = ThePlayerList->getNthPlayer( h.player );
		Player *enemy = ThePlayerList->getNthPlayer( h.enemy );
		if (team == nullptr || ai == nullptr || enemy == nullptr || !team->hasAnyUnits()
			|| (h.struck != 0 && now - h.struck >= RELAUNCH_FRAMES))
		{
			s_teams->erase( it++ );
			continue;
		}
		const char *why = "";
		if (h.struck == 0 && shouldStrike( team, ai, enemy, h, now, &why ))
		{
			h.struck = now;
			if (FILE *f = openLog())
			{
				fprintf( f, "frame %u player %d team \"%s\" strikes after %us: %s\n", now, h.player,
					team->getPrototype()->getName().str(), (now - h.start) / LOGICFRAMES_PER_SECOND, why );
				fclose( f );
			}
		}
		++it;
	}
}

//-------------------------------------------------------------------------------------------------
void zh2ResetAIStealth()
{
	delete s_teams;
	s_teams = nullptr;
}
