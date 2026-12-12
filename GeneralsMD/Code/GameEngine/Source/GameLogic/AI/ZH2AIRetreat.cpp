// FILE: ZH2AIRetreat.cpp /////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI pulls back a losing attack. See ZH2AIRetreat.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2AIRetreat.h"
#include "GameLogic/Module/AIUpdate.h"

#include <map>

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "GameLogic/AI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/ZH2AI.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/ContainModule.h"

namespace
{
	enum
	{
		RETREAT_INTERVAL = LOGICFRAMES_PER_SECOND,
		THREAT_RADIUS = 350,
		RETREAT_LOSS_PERCENT = 45,		///< lost this much of its strength since it left home...
		RETREAT_ODDS_PERCENT = 120,		///< ...and the enemy near it is this much stronger than what is left
		RETREAT_GIVE_UP_FRAMES = 90 * LOGICFRAMES_PER_SECOND	///< not home by then (blocked): stop tracking the retreat
	};

	struct TeamRecord
	{
		Real peak;					///< highest strength since it left home
		Bool retreating;
		UnsignedInt retreatSince;
		UnsignedInt seen;			///< last frame it was looked at (records of gone teams are dropped)
	};
	typedef std::map<TeamID, TeamRecord> TeamRecords;	// looked up and erased by ID, so iteration order is the ID order on every machine
	TeamRecords *s_teams = nullptr;

	Bool s_abRead = FALSE;
	AsciiString s_abNoRetreat;	///< ZH2_AB_NO_RETREAT: match-runner slots without retreats

	Real healthFraction( const Object *obj )
	{
		const BodyModuleInterface *body = obj->getBodyModule();
		if (body == nullptr || body->getMaxHealth() <= 0)
			return 1.0f;
		return body->getHealth() / body->getMaxHealth();
	}

	Real objectValue( const Object *obj )
	{
		const Player *owner = obj->getControllingPlayer();
		Real value = (Real)obj->getTemplate()->calcCostToBuild( owner ) * healthFraction( obj );
		// a garrison: the people inside do the shooting
		const ContainModuleInterface *contain = obj->getContain();
		if (contain && contain->isPassengerAllowedToFire())
		{
			const ContainedItemsList *items = contain->getContainedItemsList();
			if (items)
			{
				for (ContainedItemsList::const_iterator it = items->begin(); it != items->end(); ++it)
				{
					if (*it && !(*it)->isEffectivelyDead())
						value += (Real)(*it)->getTemplate()->calcCostToBuild( (*it)->getControllingPlayer() ) * healthFraction( *it );
				}
			}
		}
		return value;
	}

	/// the ground units of the team: where they are, what they are worth, the most valuable one
	struct TeamStrength
	{
		Coord3D centre;
		Real value;
		const Object *strongest;
	};

	Bool weighTeam( Team *team, TeamStrength *out )
	{
		Int count = 0;
		Real best = -1.0f;
		out->centre.zero();
		out->value = 0;
		out->strongest = nullptr;
		for (DLINK_ITERATOR<Object> it = team->iterate_TeamMemberList(); !it.done(); it.advance())
		{
			const Object *obj = it.cur();
			if (obj->isEffectivelyDead() || obj->isKindOf( KINDOF_AIRCRAFT ) || obj->isKindOf( KINDOF_STRUCTURE )
				|| obj->getContainedBy() != nullptr)
				continue;
			const Real v = objectValue( obj );
			out->centre.x += obj->getPosition()->x;
			out->centre.y += obj->getPosition()->y;
			out->value += v;
			++count;
			if (v > best)
			{
				best = v;
				out->strongest = obj;
			}
		}
		if (count == 0 || out->strongest == nullptr)
			return FALSE;
		out->centre.x /= count;
		out->centre.y /= count;
		out->centre.z = TheTerrainLogic->getGroundHeight( out->centre.x, out->centre.y );
		return TRUE;
	}

	/// what the AI knows near the team that can hurt it
	Real knownThreat( Player *ai, const TeamStrength& team )
	{
		PartitionFilterRelationship enemies( team.strongest, PartitionFilterRelationship::ALLOW_ENEMIES );
		PartitionFilterAlive alive;
		PartitionFilter *known = zh2KnownToFilter( ai );
		PartitionFilter *filters[] = { &enemies, &alive, known, nullptr };
		SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( &team.centre, THREAT_RADIUS, FROM_CENTER_2D, filters );
		MemoryPoolObjectHolder hold( iter );
		Real threat = 0;
		for (Object *o = iter->first(); o; o = iter->next())
		{
			if (zh2CanThreaten( o, team.strongest ))
				threat += objectValue( o );
		}
		return threat;
	}

	Bool insideArea( const PolygonTrigger *area, const Coord3D& pos )
	{
		ICoord3D p;
		p.x = REAL_TO_INT( pos.x );
		p.y = REAL_TO_INT( pos.y );
		p.z = REAL_TO_INT( pos.z );
		return area->pointInTrigger( p );
	}

	void orderTeam( Team *team, const Coord3D *moveTo, const PolygonTrigger *guardArea )
	{
		if (moveTo)
		{
			// Each unit on its own: a group move computes the group's whole path home at once, outside
			// the pathfind queue (7 to 19 ms in one frame on WW2 maps); these paths go through the queue,
			// which spreads long searches over frames.
			for (DLINK_ITERATOR<Object> it = team->iterate_TeamMemberList(); !it.done(); it.advance())
			{
				Object *obj = it.cur();
				if (obj->isEffectivelyDead() || obj->getContainedBy() != nullptr || obj->getAI() == nullptr)
					continue;
				obj->getAI()->aiMoveToPosition( moveTo, CMD_FROM_SCRIPT );
			}
			return;
		}
		AIGroupPtr group = TheAI->createGroup();
		if (!group)
			return;
#if RETAIL_COMPATIBLE_AIGROUP
		team->getTeamAsAIGroup( group );
#else
		team->getTeamAsAIGroup( group.Peek() );
#endif
		if (moveTo)
			group->groupMoveToPosition( moveTo, FALSE, CMD_FROM_SCRIPT );
		else
			group->groupGuardArea( guardArea, GUARDMODE_NORMAL, CMD_FROM_SCRIPT );
	}

	Bool retreatsDisabled( Player *ai )
	{
		if (!s_abRead)
		{
			s_abRead = TRUE;
			const char *ab = getenv( "ZH2_AB_NO_RETREAT" );
			s_abNoRetreat = ab ? ab : "";
		}
		if (s_abNoRetreat.isEmpty())
			return FALSE;
		const Int slot = ThePlayerList->getSlotIndex( ai->getPlayerIndex() );
		return slot >= 0 && slot <= 9 && strchr( s_abNoRetreat.str(), '0' + slot ) != nullptr;
	}

	void updatePlayer( Player *ai, UnsignedInt now )
	{
		AsciiString areaName;
		areaName.format( "OuterPerimeter%d", ai->getMpStartIndex() + 1 );
		const PolygonTrigger *home = TheTerrainLogic->getTriggerAreaByName( areaName );
		Coord3D start;
		if (home == nullptr || !zh2GetStartPosition( ai, &start ))
			return;

		const Team *defaultTeam = ai->getDefaultTeam();
		const Player::PlayerTeamList *protos = ai->getPlayerTeams();
		for (Player::PlayerTeamList::const_iterator pit = protos->begin(); pit != protos->end(); ++pit)
		{
			for (DLINK_ITERATOR<Team> tit = (*pit)->iterate_TeamInstanceList(); !tit.done(); tit.advance())
			{
				Team *team = tit.cur();
				TeamStrength strength;
				if (team == defaultTeam || !weighTeam( team, &strength ))
					continue;

				TeamRecords::iterator rit = s_teams->find( team->getID() );
				if (rit == s_teams->end())
				{
					TeamRecord fresh;
					fresh.peak = 0;
					fresh.retreating = FALSE;
					fresh.retreatSince = 0;
					fresh.seen = now;
					rit = s_teams->insert( TeamRecords::value_type( team->getID(), fresh ) ).first;
				}
				TeamRecord& rec = rit->second;
				rec.seen = now;

				if (insideArea( home, strength.centre ))
				{
					if (rec.retreating)
					{
						// home: guard it and let new teams take the units in
						orderTeam( team, nullptr, home );
						team->setRecruitable( TRUE );
						rec.retreating = FALSE;
					}
					rec.peak = strength.value;	// strength it leaves with next time
					continue;
				}

				if (rec.retreating)
				{
					if (now - rec.retreatSince > RETREAT_GIVE_UP_FRAMES)
					{
						rec.retreating = FALSE;
						rec.peak = strength.value;
					}
					continue;
				}

				if (strength.value > rec.peak)
					rec.peak = strength.value;
				if (strength.value * 100 > rec.peak * (100 - RETREAT_LOSS_PERCENT))
					continue;
				if (knownThreat( ai, strength ) * 100 <= strength.value * RETREAT_ODDS_PERCENT)
					continue;

				TheScriptEngine->removeAllSequentialScripts( team );
				orderTeam( team, &start, nullptr );
				rec.retreating = TRUE;
				rec.retreatSince = now;
			}
		}
	}
}

//-------------------------------------------------------------------------------------------------
void zh2UpdateAIRetreats()
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (now % RETREAT_INTERVAL != 0)
		return;
	if (s_teams == nullptr)
		s_teams = new TeamRecords;

	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		if (p && p->isSkirmishAIPlayer() && p->isPlayerActive() && !retreatsDisabled( p ))
			updatePlayer( p, now );
	}

	// teams that are gone
	for (TeamRecords::iterator it = s_teams->begin(); it != s_teams->end(); )
	{
		if (it->second.seen != now)
			s_teams->erase( it++ );
		else
			++it;
	}
}

//-------------------------------------------------------------------------------------------------
void zh2ResetAIRetreats()
{
	delete s_teams;
	s_teams = nullptr;
	s_abRead = FALSE;
}

//-------------------------------------------------------------------------------------------------
Bool zh2IsTeamRetreating( const Team *team )
{
	if (s_teams == nullptr || team == nullptr)
		return FALSE;
	TeamRecords::const_iterator it = s_teams->find( team->getID() );
	return it != s_teams->end() && it->second.retreating;
}
