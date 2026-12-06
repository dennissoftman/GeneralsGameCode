// FILE: ZH2AIPowers.cpp //////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI times its general powers with its attacks. See ZH2AIPowers.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2AIPowers.h"

#include <map>
#include <set>
#include <vector>

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "GameClient/ControlBar.h"	// COMMAND_FIRED_BY_SCRIPT
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/ZH2AI.h"
#include "GameLogic/ZH2AIAttacks.h"
#include "GameLogic/ZH2PowerCost.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/SpecialPowerModule.h"

namespace
{
	enum
	{
		UPDATE_INTERVAL = LOGICFRAMES_PER_SECOND,
		CONTACT_FRAMES = 3 * LOGICFRAMES_PER_SECOND,	///< a unit fired or was hit this recently: in contact
		HOLD_FRAMES = 180 * LOGICFRAMES_PER_SECOND		///< no strike with an attack this long: the script fires it as before
	};
	const Real SENSE_RANGE = 350.0f;		///< a unit this close to a known enemy: in contact
	const Real FRONT_RANGE = 450.0f;		///< strike spots looked for this far from the units in contact
	const Real MIN_RADIUS = 50.0f;			///< as SKIRMISH_FIRE_SPECIAL_POWER_AT_MOST_COST
	const Real OWN_MARGIN = 60.0f;			///< own units this much outside the radius still count (they move, the strike spreads)
	const Real OWN_WEIGHT = 1.5f;			///< own and allied value under the strike counts this many times against it
	const Real MIN_STRIKE_VALUE = 800.0f;	///< net value a strike must be worth

	struct Held
	{
		Int player;
		UnsignedInt power;		///< SpecialPowerTemplate ID
		UnsignedInt since;
		Bool released;			///< held too long: the script's next request fires it
	};
	typedef std::map<UnsignedInt, Held> HeldPowers;	// by player and power: the same order on every machine
	HeldPowers *s_held = nullptr;

	Bool s_abRead = FALSE;
	AsciiString s_abOff;	///< ZH2_AB_NO_POWER_TIMING: match-runner slots without it

	UnsignedInt heldKey( Int player, UnsignedInt power )
	{
		return (UnsignedInt)player << 24 | (power & 0xffffff);
	}

	Bool timingDisabled( Player *ai )
	{
		if (!s_abRead)
		{
			s_abRead = TRUE;
			const char *ab = getenv( "ZH2_AB_NO_POWER_TIMING" );
			s_abOff = ab ? ab : "";
		}
		if (s_abOff.isEmpty())
			return FALSE;
		const Int slot = ThePlayerList->getSlotIndex( ai->getPlayerIndex() );
		return slot >= 0 && slot <= 9 && strchr( s_abOff.str(), '0' + slot ) != nullptr;
	}

	/// powers that hit an area for a short time, best where the AI's army is fighting
	Bool isStrikePower( const SpecialPowerTemplate *power )
	{
		switch (power->getSpecialPowerType())
		{
			case SPECIAL_DAISY_CUTTER:
			case AIRF_SPECIAL_DAISY_CUTTER:
			case SPECIAL_CARPET_BOMB:
			case AIRF_SPECIAL_CARPET_BOMB:
			case SPECIAL_CHINA_CARPET_BOMB:
			case EARLY_SPECIAL_CHINA_CARPET_BOMB:
			case SPECIAL_A10_THUNDERBOLT_STRIKE:
			case AIRF_SPECIAL_A10_THUNDERBOLT_STRIKE:
			case SPECIAL_SPECTRE_GUNSHIP:
			case AIRF_SPECIAL_SPECTRE_GUNSHIP:
			case SPECIAL_ARTILLERY_BARRAGE:
			case SPECIAL_NAPALM_STRIKE:
			case SPECIAL_EMP_PULSE:
			case SPECIAL_ANTHRAX_BOMB:
			case SPECIAL_BLACK_MARKET_NUKE:
			case SPECIAL_LEAFLET_DROP:
			case EARLY_SPECIAL_LEAFLET_DROP:
				return TRUE;
			default:
				return FALSE;
		}
	}

	Real strikeRadius( const SpecialPowerTemplate *power )
	{
		const Real r = power->getRadiusCursorRadius();
		return r > MIN_RADIUS ? r : MIN_RADIUS;
	}

	Real dist2D( const Coord3D& a, const Coord3D& b )
	{
		const Real dx = a.x - b.x, dy = a.y - b.y;
		return sqrtf( dx * dx + dy * dy );
	}

	Bool firedSince( const Object *obj, UnsignedInt since )
	{
		for (Int i = 0; i < WEAPONSLOT_COUNT; ++i)
		{
			const Weapon *w = obj->getWeaponInWeaponSlot( (WeaponSlotType)i );
			if (w && w->getLastShotFrame() != 0 && w->getLastShotFrame() >= since)
				return TRUE;
		}
		return FALSE;
	}

	Bool hitByEnemySince( const Object *obj, UnsignedInt since )
	{
		const BodyModuleInterface *body = obj->getBodyModule();
		const UnsignedInt *stamp = body ? body->getLastDamageTimestamp() : nullptr;
		const DamageInfo *dmg = body ? body->getLastDamageInfo() : nullptr;
		if (stamp == nullptr || dmg == nullptr || *stamp == 0 || *stamp < since || dmg->in.m_sourceID == INVALID_ID)
			return FALSE;
		const Object *src = TheGameLogic->findObjectByID( dmg->in.m_sourceID );
		return src != nullptr && obj->getRelationship( src ) == ENEMIES;
	}

	/// an object of `ai` that has `power` ready (as SKIRMISH_FIRE_SPECIAL_POWER_AT_MOST_COST looks for it)
	SpecialPowerModuleInterface *readyModule( Player *ai, const SpecialPowerTemplate *power )
	{
		for (Player::PlayerTeamList::const_iterator it = ai->getPlayerTeams()->begin(); it != ai->getPlayerTeams()->end(); ++it)
			for (DLINK_ITERATOR<Team> ti = (*it)->iterate_TeamInstanceList(); !ti.done(); ti.advance())
				for (DLINK_ITERATOR<Object> oi = ti.cur()->iterate_TeamMemberList(); !oi.done(); oi.advance())
				{
					SpecialPowerModuleInterface *mod = oi.cur()->getSpecialPowerModule( power );
					if (mod && mod->isReady())
						return mod;
				}
		return nullptr;
	}

	/// the known enemy value and the own and allied value a strike of `radius` at `pos` would hit
	void valueUnder( Player *ai, const Coord3D& pos, Real radius, Real *enemy, Real *own )
	{
		*enemy = 0;
		*own = 0;
		PartitionFilterAlive alive;
		PartitionFilter *filters[] = { &alive, nullptr };
		SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( &pos, radius + OWN_MARGIN, FROM_CENTER_2D, filters );
		MemoryPoolObjectHolder hold( iter );
		for (Object *o = iter->first(); o; o = iter->next())
		{
			if (o->getTeam() == nullptr || (o->isKindOf( KINDOF_AIRCRAFT ) && o->isSignificantlyAboveTerrain()))
				continue;	// strikes don't hit flying aircraft
			const Relationship rel = ai->getRelationship( o->getTeam() );
			const Real value = (Real)o->getTemplate()->calcCostToBuild( o->getControllingPlayer() );
			if (o->getControllingPlayer() == ai || rel == ALLIES)
				*own += value;
			else if (rel == ENEMIES && dist2D( *o->getPosition(), pos ) <= radius && zh2AIKnowsObjectNow( ai, o ))
			{
				// command centres and superweapons take little from a strike (as the retail target search)
				const Bool tough = o->isKindOf( KINDOF_COMMANDCENTER ) || o->isKindOf( KINDOF_FS_SUPERWEAPON );
				*enemy += tough ? value / 10 : value;
			}
		}
	}

	Real netValue( Real enemy, Real own )
	{
		return enemy - OWN_WEIGHT * own;
	}

	/// the best strike spot near one of the AI's attacks in contact; FALSE when none is worth it
	Bool attackStrikeSpot( Player *ai, const SpecialPowerTemplate *power, Coord3D *out )
	{
		std::vector<TeamID> teams;
		zh2AttackingTeams( ai->getPlayerIndex(), &teams );
		if (teams.empty())
			return FALSE;
		const UnsignedInt now = TheGameLogic->getFrame();
		const UnsignedInt since = now > CONTACT_FRAMES ? now - CONTACT_FRAMES : 0;
		const Real radius = strikeRadius( power );
		PartitionFilterAlive alive;
		PartitionFilter *known = zh2KnownToFilter( ai );
		PartitionFilter *filters[] = { &alive, known, nullptr };

		Real best = MIN_STRIKE_VALUE;
		Bool found = FALSE;
		std::set<ObjectID> tried;	// each enemy's spot is scored once
		for (size_t t = 0; t < teams.size(); ++t)
		{
			Team *team = TheTeamFactory->findTeamByID( teams[t] );
			if (team == nullptr)
				continue;
			for (DLINK_ITERATOR<Object> it = team->iterate_TeamMemberList(); !it.done(); it.advance())
			{
				Object *unit = it.cur();
				if (unit->isEffectivelyDead() || unit->getContainedBy() != nullptr)
					continue;
				// in contact: fighting, or close to an enemy it knows of; strike spots are the known enemies near it
				const Bool fighting = firedSince( unit, since ) || hitByEnemySince( unit, since );
				SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( unit->getPosition(),
					fighting ? FRONT_RANGE : SENSE_RANGE, FROM_CENTER_2D, filters );
				MemoryPoolObjectHolder hold( iter );
				for (Object *o = iter->first(); o; o = iter->next())
				{
					if (o->getTeam() == nullptr || ai->getRelationship( o->getTeam() ) != ENEMIES
						|| (o->isKindOf( KINDOF_AIRCRAFT ) && o->isSignificantlyAboveTerrain()) || !tried.insert( o->getID() ).second)
						continue;
					Real enemy, own;
					valueUnder( ai, *o->getPosition(), radius, &enemy, &own );
					const Real net = netValue( enemy, own );
					if (net > best)
					{
						best = net;
						*out = *o->getPosition();
						found = TRUE;
					}
				}
			}
		}
		return found;
	}

	/// one line to ZH2_POWERS_LOG; the match runner plays several games at once into the same file, so
	/// each line goes in one atomic append (fopen "a" seeks then writes, and lines got lost)
	void logLine( Player *ai, const SpecialPowerTemplate *power, const char *what )
	{
		const char *path = getenv( "ZH2_POWERS_LOG" );
		if (path == nullptr)
			return;
		char line[512];
		const Int n = _snprintf( line, sizeof(line) - 1, "frame %u player %d slot %d power %s %s\n", TheGameLogic->getFrame(),
			ai->getPlayerIndex(), ThePlayerList->getSlotIndex( ai->getPlayerIndex() ), power->getName().str(), what );
		if (n <= 0)
			return;
		HANDLE h = CreateFileA( path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
		if (h == INVALID_HANDLE_VALUE)
			return;
		DWORD written = 0;
		WriteFile( h, line, (DWORD)n, &written, nullptr );
		CloseHandle( h );
	}

	void logStrike( Player *ai, const SpecialPowerTemplate *power, const Coord3D& pos, const char *how )
	{
		if (getenv( "ZH2_POWERS_LOG" ) == nullptr)
			return;
		Real enemy, own;
		valueUnder( ai, pos, strikeRadius( power ), &enemy, &own );
		char what[160];
		_snprintf( what, sizeof(what) - 1, "%s: enemy %.0f own %.0f", how, enemy, own );
		what[sizeof(what) - 1] = 0;
		logLine( ai, power, what );
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2HoldPowerForAttack( Player *ai, const SpecialPowerTemplate *power )
{
	if (ai == nullptr || power == nullptr || !ai->isSkirmishAIPlayer() || !isStrikePower( power ) || timingDisabled( ai ))
		return FALSE;
	if (s_held == nullptr)
		s_held = NEW HeldPowers;
	const UnsignedInt key = heldKey( ai->getPlayerIndex(), power->getID() );
	HeldPowers::iterator it = s_held->find( key );
	if (it != s_held->end())
	{
		if (!it->second.released)
			return TRUE;
		s_held->erase( it );	// held long enough with no attack to support: fire it as the script asks
		return FALSE;
	}
	Held h;
	h.player = ai->getPlayerIndex();
	h.power = power->getID();
	h.since = TheGameLogic->getFrame();
	h.released = FALSE;
	(*s_held)[key] = h;
	logLine( ai, power, "held" );
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
void zh2NoteScriptPowerFired( Player *ai, const SpecialPowerTemplate *power, const Coord3D *target )
{
	if (ai == nullptr || power == nullptr || target == nullptr || !ai->isSkirmishAIPlayer() || !isStrikePower( power ))
		return;
	logStrike( ai, power, *target, timingDisabled( ai ) ? "script (untimed)" : "script (after waiting)" );
}

//-------------------------------------------------------------------------------------------------
void zh2UpdateAIPowers()
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (s_held == nullptr || s_held->empty() || now % UPDATE_INTERVAL != 0)
		return;

	for (HeldPowers::iterator it = s_held->begin(); it != s_held->end(); )
	{
		Held& h = it->second;
		Player *ai = ThePlayerList->getNthPlayer( h.player );
		const SpecialPowerTemplate *power = TheSpecialPowerStore->findSpecialPowerTemplateByID( h.power );
		SpecialPowerModuleInterface *mod = (ai && power) ? readyModule( ai, power ) : nullptr;
		if (mod == nullptr)
		{
			s_held->erase( it++ );	// no longer ready (lost its building, or used some other way)
			continue;
		}
		if (!h.released && zh2CanAffordSpecialPower( ai, power ))
		{
			Coord3D spot;
			if (attackStrikeSpot( ai, power, &spot ))
			{
				spot.z = TheTerrainLogic->getGroundHeight( spot.x, spot.y );
				logStrike( ai, power, spot, "with attack" );
				mod->doSpecialPowerAtLocation( &spot, INVALID_ANGLE, COMMAND_FIRED_BY_SCRIPT );
				s_held->erase( it++ );
				continue;
			}
		}
		if (!h.released && now - h.since >= HOLD_FRAMES)
		{
			h.released = TRUE;
			logLine( ai, power, "released: no attack to support" );
		}
		++it;
	}
}

//-------------------------------------------------------------------------------------------------
void zh2ResetAIPowers()
{
	delete s_held;
	s_held = nullptr;
	s_abRead = FALSE;
}
