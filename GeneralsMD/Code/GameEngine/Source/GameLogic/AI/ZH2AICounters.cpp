// FILE: ZH2AICounters.cpp ////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI builds counters to the army it has seen. See ZH2AICounters.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2AICounters.h"

#include <algorithm>
#include <map>
#include <vector>

#include "Common/BuildAssistant.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "GameClient/ControlBar.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/Armor.h"
#include "GameLogic/ArmorSet.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/WeaponSet.h"
#include "GameLogic/ZH2AI.h"
#include "GameLogic/ZH2AntiAir.h"
#include "GameLogic/Module/ActiveBody.h"

namespace
{
	const Real SWAP_MIN_GAIN = 1.25f;		///< a substitute scores at least this much better
	const Real COST_RANGE = 2.0f;			///< and costs between 1/2 and 2 times as much
	const Int MIN_TEAM_UNITS = 3;			///< smaller teams are special (heroes, hackers, artillery pairs)

	enum Family { FAMILY_NONE, FAMILY_VEHICLE, FAMILY_INFANTRY, FAMILY_AIR };

	struct WeaponStat
	{
		Real dpf;			///< damage per logic frame (clips and reloads included)
		Real range;
		DamageType type;
		Bool air, ground;	///< can hit aircraft, ground
		const WeaponTemplate *tmpl;	// ZH2: anti-air
	};

	struct UnitStat
	{
		Real health;
		const ArmorTemplate *armor;
		std::vector<WeaponStat> weapons;
		Family family;
		Bool combat;		///< has a weapon that does real damage
		Bool suicide;		///< a weapon kills the unit itself (Terrorist, Bomb Truck)
	};

	typedef std::map<const ThingTemplate *, UnitStat> StatMap;
	StatMap s_stats;

	struct LastSwap
	{
		const ThingTemplate *from, *to;
		Int count;
		UnsignedInt frame;
	};
	LastSwap s_last[MAX_PLAYER_COUNT];

	Bool s_abRead = FALSE;
	AsciiString s_abNoCounters;

	Bool damaging( DamageType t )
	{
		switch (t)
		{
			case DAMAGE_HEALING: case DAMAGE_DEPLOY: case DAMAGE_SURRENDER: case DAMAGE_HACK:
			case DAMAGE_KILLPILOT: case DAMAGE_PENALTY: case DAMAGE_FALLING: case DAMAGE_DISARM:
			case DAMAGE_HAZARD_CLEANUP: case DAMAGE_TOPPLING: case DAMAGE_SUBDUAL_MISSILE:
			case DAMAGE_SUBDUAL_VEHICLE: case DAMAGE_SUBDUAL_BUILDING: case DAMAGE_SUBDUAL_UNRESISTABLE:
			case DAMAGE_KILL_GARRISONED: case DAMAGE_STATUS: case DAMAGE_WATER:
				return FALSE;
			default:
				return TRUE;
		}
	}

	Real maxHealth( const ThingTemplate *t )
	{
		const ModuleInfo& mi = t->getBehaviorModuleInfo();
		for (Int i = 0; i < mi.getCount(); ++i)
		{
			const AsciiString name = mi.getNthName( i );
			if (name.endsWith( "Body" ) && name.compare( "InactiveBody" ) != 0 && mi.getNthData( i ) != nullptr)
				return ((const ActiveBodyModuleData *)mi.getNthData( i ))->m_maxHealth;
		}
		return 0;
	}

	const UnitStat& stats( const ThingTemplate *t )
	{
		StatMap::iterator it = s_stats.find( t );
		if (it != s_stats.end())
			return it->second;

		UnitStat s;
		s.health = std::max( 1.0f, maxHealth( t ) );
		const ArmorTemplateSet *armorSet = t->findArmorTemplateSet( ArmorSetFlags() );
		s.armor = armorSet ? armorSet->getArmorTemplate() : nullptr;
		s.combat = FALSE;
		s.suicide = FALSE;
		const WeaponBonus bonus;
		if (const WeaponTemplateSet *set = t->findWeaponTemplateSet( WeaponSetFlags() ))
		{
			for (Int slot = PRIMARY_WEAPON; slot < WEAPONSLOT_COUNT; ++slot)
			{
				const WeaponTemplate *w = set->getNth( (WeaponSlotType)slot );
				if (w == nullptr)
					continue;
				if (w->getAffectsMask() & WEAPON_KILLS_SELF)
				{
					s.suicide = TRUE;
					continue;
				}
				if (!damaging( w->getDamageType() ))
					continue;
				const Real damage = w->getPrimaryDamage( bonus );
				if (damage <= 0 || damage >= HUGE_DAMAGE_AMOUNT)
					continue;
				const Real delay = (Real)std::max( 1, w->getDelayBetweenShots( bonus ) );
				const Int clip = w->getClipSize();
				WeaponStat ws;
				ws.dpf = clip > 0
					? damage * clip / (clip * delay + (Real)std::max( 0, w->getClipReloadTime( bonus ) ))
					: damage / delay;
				ws.range = w->getAttackRange( bonus );
				ws.type = w->getDamageType();
				ws.tmpl = w;
				ws.air = (w->getAntiMask() & WEAPON_ANTI_AIRBORNE_VEHICLE) != 0;
				ws.ground = (w->getAntiMask() & WEAPON_ANTI_GROUND) != 0;
				if (ws.air || ws.ground)
				{
					s.weapons.push_back( ws );
					s.combat = TRUE;
				}
			}
		}
		if (t->isKindOf( KINDOF_AIRCRAFT ))
			s.family = FAMILY_AIR;
		else if (t->isKindOf( KINDOF_INFANTRY ))
			s.family = FAMILY_INFANTRY;
		else if (t->isKindOf( KINDOF_VEHICLE ))
			s.family = FAMILY_VEHICLE;
		else
			s.family = FAMILY_NONE;
		return s_stats[t] = s;
	}

	/// damage per frame `a` deals to `b` with its best weapon that can hit it (and that weapon's range)
	Real dpf( const ThingTemplate *a, const ThingTemplate *b, Real *range = nullptr )
	{
		const UnitStat& sa = stats( a );
		const UnitStat& sb = stats( b );
		const Bool bAir = b->isKindOf( KINDOF_AIRCRAFT );
		Real best = 0;
		if (range)
			*range = 0;
		for (size_t i = 0; i < sa.weapons.size(); ++i)
		{
			const WeaponStat& w = sa.weapons[i];
			if (bAir ? !w.air : !w.ground)
				continue;
			const Real d = w.dpf * (sb.armor ? sb.armor->adjustDamage( w.type, 1.0f ) : 1.0f)
				* zh2AntiAirFactorEstimate( w.tmpl, a, b );	// ZH2: anti-air
			if (d > best)
			{
				best = d;
				if (range)
					*range = w.range;
			}
		}
		return best;
	}

	struct Known
	{
		const ThingTemplate *t;
		Real weight;	///< share of the known army's cost
		Real cost;
	};

	/// the enemy army `ai` knows: its combat units and armed buildings, by template
	void knownArmy( Player *ai, std::vector<Known>& out )
	{
		out.clear();
		Real total = 0;
		for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
		{
			if (obj->isEffectivelyDead() || obj->getControllingPlayer() == nullptr
				|| ai->getRelationship( obj->getTeam() ) != ENEMIES)
				continue;
			const ThingTemplate *t = obj->getTemplate();
			if (!(t->isKindOf( KINDOF_INFANTRY ) || t->isKindOf( KINDOF_VEHICLE ) || t->isKindOf( KINDOF_AIRCRAFT )
				|| t->isKindOf( KINDOF_STRUCTURE )))
				continue;
			if (!stats( t ).combat || !zh2AIRemembersObject( ai, obj ))
				continue;
			Real cost = (Real)t->calcCostToBuild( obj->getControllingPlayer() );
			if (cost <= 0)
				cost = 200;	// free units and parts (GLA holes' guns): count a little
			size_t k = 0;
			while (k < out.size() && out[k].t != t)
				++k;
			if (k == out.size())
			{
				Known n = { t, 0, cost };
				out.push_back( n );
			}
			out[k].weight += cost;
			total += cost;
		}
		for (size_t k = 0; k < out.size(); ++k)
			out[k].weight /= total;
	}

	/// `c` against the army: offense = enemy cost it destroys per second, exposure = damage per second it
	/// takes per enemy cost (value = offense x health / (cost x exposure): cost traded per cost lost)
	void score( const ThingTemplate *c, const Player *owner, const std::vector<Known>& army, Real *offense, Real *exposure, Real *cost )
	{
		*offense = 0;
		*exposure = 0;
		for (size_t k = 0; k < army.size(); ++k)
		{
			// outranged: it takes fire while closing in, so it counts for up to half less against that enemy
			Real myRange = 0, theirRange = 0;
			const Real mine = dpf( c, army[k].t, &myRange );
			const Real theirs = dpf( army[k].t, c, &theirRange );
			Real rangeFactor = 1.0f;
			if (theirs > 0 && theirRange > myRange && theirRange > 0)
				rangeFactor = std::max( 0.5f, myRange / theirRange );
			*offense += army[k].weight * rangeFactor * mine * army[k].cost / stats( army[k].t ).health;
			*exposure += army[k].weight * theirs / army[k].cost;
		}
		*cost = std::max( 1.0f, (Real)c->calcCostToBuild( owner ) );
	}

	Bool countersDisabled( Player *ai )
	{
		if (!s_abRead)
		{
			s_abRead = TRUE;
			const char *ab = getenv( "ZH2_AB_NO_COUNTERS" );
			s_abNoCounters = ab ? ab : "";
		}
		if (s_abNoCounters.isEmpty())
			return FALSE;
		const Int slot = ThePlayerList->getSlotIndex( ai->getPlayerIndex() );
		return slot >= 0 && slot <= 9 && strchr( s_abNoCounters.str(), '0' + slot ) != nullptr;
	}

	/// the units `ai` can build now, that its own team templates use
	void candidates( Player *ai, std::vector<const ThingTemplate *>& out )
	{
		out.clear();
		std::vector<const ThingTemplate *> vocabulary;
		const Player::PlayerTeamList *protos = ai->getPlayerTeams();
		for (Player::PlayerTeamList::const_iterator it = protos->begin(); it != protos->end(); ++it)
		{
			const TeamTemplateInfo *info = (*it)->getTemplateInfo();
			for (Int u = 0; u < info->m_numUnitsInfo; ++u)
			{
				const ThingTemplate *t = TheThingFactory->findTemplate( info->m_unitsInfo[u].unitThingName );
				if (t && std::find( vocabulary.begin(), vocabulary.end(), t ) == vocabulary.end())
					vocabulary.push_back( t );
			}
		}
		for (BuildListInfo *info = ai->getBuildList(); info; info = info->getNext())
		{
			Object *factory = TheGameLogic->findObjectByID( info->getObjectID() );
			if (factory == nullptr || factory->getControllingPlayer() != ai
				|| factory->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || factory->testStatus( OBJECT_STATUS_SOLD )
				|| factory->getProductionUpdateInterface() == nullptr)
				continue;
			const CommandSet *set = TheControlBar->findCommandSet( factory->getCommandSetString() );
			if (set == nullptr)
				continue;
			for (Int i = 0; i < MAX_COMMANDS_PER_SET; ++i)
			{
				const CommandButton *b = set->getCommandButton( i );
				if (b == nullptr || b->getCommandType() != GUI_COMMAND_UNIT_BUILD || b->getThingTemplate() == nullptr)
					continue;
				const ThingTemplate *t = b->getThingTemplate();
				if (std::find( vocabulary.begin(), vocabulary.end(), t ) == vocabulary.end()
					|| std::find( out.begin(), out.end(), t ) != out.end())
					continue;
				if (t->isKindOf( KINDOF_HERO ) || !stats( t ).combat || stats( t ).suicide || stats( t ).family == FAMILY_NONE)
					continue;
				if (TheBuildAssistant->isPossibleToMakeUnit( factory, t ))
					out.push_back( t );
			}
		}
	}

	WorkOrder *newOrder( const ThingTemplate *t, Int count, Bool required, WorkOrder *next )
	{
		WorkOrder *order = newInstance(WorkOrder);
		order->m_thing = t;
		order->m_factoryID = INVALID_ID;
		order->m_numRequired = count;
		order->m_numCompleted = 0;
		order->m_required = required;
		order->m_isResourceGatherer = false;
		order->m_next = next;
		return order;
	}

	void logSwap( Player *ai, const TeamPrototype *proto, const ThingTemplate *from, const ThingTemplate *to, Int count,
		Real gain, const std::vector<Known>& army, const char *detail )
	{
		const char *path = getenv( "ZH2_COUNTERS_LOG" );
		if (path == nullptr)
			return;
		FILE *f = fopen( path, "ab" );
		if (f == nullptr)
			return;
		fprintf( f, "frame %u player %d %s team \"%s\": %d %s -> %s (x%.2f) vs", TheGameLogic->getFrame(),
			ai->getPlayerIndex(), ai->getSide().str(), proto->getName().str(), count, from->getName().str(),
			to->getName().str(), gain );
		for (size_t k = 0; k < army.size(); ++k)
			fprintf( f, " %s %.0f%%", army[k].t->getName().str(), army[k].weight * 100 );
		fprintf( f, " | %s\n", detail );
		fclose( f );
	}
}

//-------------------------------------------------------------------------------------------------
void zh2AdaptTeamOrders( Player *player, const TeamPrototype *proto, WorkOrder *&orders )
{
	if (player == nullptr || proto == nullptr || orders == nullptr || !player->isSkirmishAIPlayer()
		|| TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER || countersDisabled( player ))	// campaign and challenge maps are scripted
		return;
	const TeamTemplateInfo *info = proto->getTemplateInfo();
	Int teamUnits = 0;
	for (Int u = 0; u < info->m_numUnitsInfo; ++u)
	{
		const ThingTemplate *t = TheThingFactory->findTemplate( info->m_unitsInfo[u].unitThingName );
		if (t && t->isKindOf( KINDOF_HERO ))
			return;
		teamUnits += info->m_unitsInfo[u].maxUnits;
	}
	if (teamUnits < MIN_TEAM_UNITS)
		return;

	std::vector<Known> army;
	knownArmy( player, army );
	if (army.empty())
		return;
	std::vector<const ThingTemplate *> pool;
	candidates( player, pool );

	// scores of everything in play; the exposure floor keeps units the enemy can't hurt from scoring infinitely
	std::vector<const ThingTemplate *> all = pool;
	for (WorkOrder *o = orders; o; o = o->m_next)
		if (std::find( all.begin(), all.end(), o->m_thing ) == all.end())
			all.push_back( o->m_thing );
	std::vector<Real> offense( all.size() ), exposure( all.size() ), cost( all.size() );
	Real maxExposure = 0;
	for (size_t i = 0; i < all.size(); ++i)
	{
		score( all[i], player, army, &offense[i], &exposure[i], &cost[i] );
		maxExposure = std::max( maxExposure, exposure[i] );
	}
	const Real floor = std::max( 1e-6f, 0.2f * maxExposure );
	std::vector<Real> value( all.size() );
	for (size_t i = 0; i < all.size(); ++i)
		value[i] = offense[i] * stats( all[i] ).health / (cost[i] * std::max( exposure[i], floor ));

	// each slot of the team: its units are in one optional and one required order of the same template
	std::vector<const ThingTemplate *> done;
	for (WorkOrder *o = orders; o; o = o->m_next)
	{
		const ThingTemplate *from = o->m_thing;
		if (std::find( done.begin(), done.end(), from ) != done.end())
			continue;
		done.push_back( from );
		const UnitStat& fs = stats( from );
		if (!fs.combat || fs.suicide || fs.family == FAMILY_NONE || from->isKindOf( KINDOF_HERO ))
			continue;
		const size_t fi = std::find( all.begin(), all.end(), from ) - all.begin();
		if (value[fi] <= 0 && offense[fi] <= 0)
			continue;

		const ThingTemplate *best = nullptr;
		Real bestValue = value[fi] * SWAP_MIN_GAIN;
		if (bestValue <= 0)
			bestValue = 1e-12f;
		for (size_t i = 0; i < all.size(); ++i)
		{
			const ThingTemplate *c = all[i];
			if (c == from || std::find( pool.begin(), pool.end(), c ) == pool.end() || stats( c ).family != fs.family)
				continue;
			if (cost[i] > cost[fi] * COST_RANGE || cost[i] * COST_RANGE < cost[fi])
				continue;
			if (value[i] >= bestValue)
			{
				best = c;
				bestValue = value[i];
			}
		}
		if (best == nullptr)
			continue;

		// half the slot, optional units first
		Int optional = 0, required = 0;
		for (WorkOrder *p = orders; p; p = p->m_next)
			if (p->m_thing == from)
				(p->m_required ? required : optional) += p->m_numRequired;
		Int swap = (optional + required) / 2;
		if (swap <= 0)
			continue;
		const Int total = swap;
		for (WorkOrder *p = orders; p && swap > 0; p = p->m_next)
		{
			if (p->m_thing != from || p->m_required || p->m_numRequired <= 0)
				continue;
			const Int n = std::min( swap, p->m_numRequired );
			p->m_numRequired -= n;
			orders = newOrder( best, n, false, orders );
			swap -= n;
		}
		for (WorkOrder *p = orders; p && swap > 0; p = p->m_next)
		{
			if (p->m_thing != from || !p->m_required || p->m_numRequired <= 0)
				continue;
			const Int n = std::min( swap, p->m_numRequired );
			p->m_numRequired -= n;
			orders = newOrder( best, n, true, orders );
			swap -= n;
		}
		const size_t bi = std::find( all.begin(), all.end(), best ) - all.begin();
		const Int index = player->getPlayerIndex();
		if (index >= 0 && index < MAX_PLAYER_COUNT)
		{
			s_last[index].from = from;
			s_last[index].to = best;
			s_last[index].count = total;
			s_last[index].frame = TheGameLogic->getFrame();
		}
		char detail[256];
		snprintf( detail, sizeof(detail), "from off %.4g exp %.4g hp %.0f cost %.0f; to off %.4g exp %.4g hp %.0f cost %.0f; floor %.4g",
			offense[fi], exposure[fi], stats( from ).health, cost[fi], offense[bi], exposure[bi], stats( best ).health, cost[bi], floor );
		logSwap( player, proto, from, best, total, value[fi] > 0 ? value[bi] / value[fi] : 0, army, detail );
	}
}

Bool zh2AILastCounter( Int playerIndex, const ThingTemplate **from, const ThingTemplate **to, Int *count, UnsignedInt *frame )
{
	if (playerIndex < 0 || playerIndex >= MAX_PLAYER_COUNT || s_last[playerIndex].to == nullptr)
		return FALSE;
	*from = s_last[playerIndex].from;
	*to = s_last[playerIndex].to;
	*count = s_last[playerIndex].count;
	*frame = s_last[playerIndex].frame;
	return TRUE;
}

void zh2ResetAICounters()
{
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		s_last[i].from = s_last[i].to = nullptr;
		s_last[i].count = 0;
		s_last[i].frame = 0;
	}
	s_stats.clear();
}
