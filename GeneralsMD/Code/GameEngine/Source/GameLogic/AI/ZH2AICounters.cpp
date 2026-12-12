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
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/TransportContain.h"

namespace
{
	const Real SWAP_MIN_GAIN = 1.25f;		///< a substitute scores at least this much better
	const Real COST_RANGE = 2.0f;			///< and costs between 1/2 and 2 times as much
	const Real CROSS_KIND_GAIN = 1.5f;		///< another kind (infantry for tanks, helicopters for infantry): this much better
	const Real CROSS_KIND_COST_RANGE = 4.0f;	///< and between 1/4 and 4 times the cost
	const Int MAX_COUNT_FACTOR = 3;			///< swaps keep the cost: up to 3 cheap units for an expensive one
	const Real SPLASH_SPACING_INFANTRY = 18.0f;	///< typical distance between infantry in a group
	const Real SPLASH_SPACING_VEHICLE = 40.0f;	///< and between vehicles
	const Real SPLASH_MAX_HITS = 4.0f;		///< a blast hits at most this many units
	const Real MIN_RANGE_MAX_PENALTY = 0.5f;	///< units that close in under a minimum range: down to half the damage
	const Real PASSENGER_BUDGET = 2.0f;		///< passengers for a transport cost up to this many times the transport
	const Int MIN_TEAM_UNITS = 3;			///< smaller teams are special (heroes, hackers, artillery pairs)

	enum Family { FAMILY_NONE, FAMILY_VEHICLE, FAMILY_INFANTRY, FAMILY_AIR };

	struct WeaponStat
	{
		Real rate;			///< shots per logic frame (clips and reloads included)
		Real primary, secondary;	///< damage per shot inside the primary radius, and between it and the secondary
		Real primaryRadius, secondaryRadius;
		Real range;
		Real minRange;		///< minimum attack range (artillery)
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
		Bool jet;			///< a fixed-wing aircraft: needs a parking place
		Bool transport;		///< carries troops (Humvee, Battle Bus, Troop Crawler): its worth is who rides in it
		Int fireSlots;		///< a transport whose infantry shoot from inside (Humvee, Battle Bus): its slots
	};

	/// Caches, all for the game (the data doesn't change in a game; cleared in zh2ResetAICounters).
	typedef std::map<const ThingTemplate *, UnitStat> StatMap;
	StatMap s_stats;

	/// a weapon of `a` that can hit `b`, and its damage multiplier against it (rate, armour, anti-air)
	struct PairWeapon
	{
		const WeaponStat *w;	///< points into s_stats (map nodes don't move)
		Real mult;
	};
	typedef std::pair<const ThingTemplate *, const ThingTemplate *> Pair;
	typedef std::map<Pair, std::vector<PairWeapon> > PairMap;
	PairMap s_pairs;

	/// the units each player's team templates use (its "vocabulary"), by player index
	Bool s_vocabularyKnown[MAX_PLAYER_COUNT];
	std::vector<const ThingTemplate *> s_vocabulary[MAX_PLAYER_COUNT];

	struct LastSwap
	{
		const ThingTemplate *from, *to;
		Int count;
		UnsignedInt frame;
	};
	LastSwap s_last[MAX_PLAYER_COUNT];

	/// boarding orders given: infantry id -> (frame of the last order, orders given), so an order that
	/// fails (the infantry can't reach or enter) isn't repeated every frame
	struct Boarding
	{
		UnsignedInt frame;
		Int tries;
	};
	std::map<ObjectID, Boarding> s_boarding;
	const UnsignedInt BOARD_RETRY_FRAMES = 3 * LOGICFRAMES_PER_SECOND;
	const Int BOARD_MAX_TRIES = 3;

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

	/// the damaging weapons of one weapon set of `t`
	void readWeaponSet( const WeaponTemplateSet *set, UnitStat& s )
	{
		if (set == nullptr)
			return;
		const WeaponBonus bonus;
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
			ws.rate = clip > 0
				? clip / (clip * delay + (Real)std::max( 0, w->getClipReloadTime( bonus ) ))
				: 1.0f / delay;
			ws.primary = damage;
			ws.primaryRadius = std::max( 0.0f, w->getPrimaryDamageRadius( bonus ) );
			ws.secondary = std::max( 0.0f, w->getSecondaryDamage( bonus ) );
			ws.secondaryRadius = std::max( 0.0f, w->getSecondaryDamageRadius( bonus ) );
			if (ws.secondary >= HUGE_DAMAGE_AMOUNT)
				ws.secondary = 0;
			ws.range = w->getAttackRange( bonus );
			ws.minRange = std::max( 0.0f, w->getMinimumAttackRange() );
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

	Real setDamage( const UnitStat& s )
	{
		Real sum = 0;
		for (size_t i = 0; i < s.weapons.size(); ++i)
			sum += s.weapons[i].rate * s.weapons[i].primary;
		return sum;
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
		// The default weapon set. When it has no damaging weapon (mod units and Combat Cycles whose gun
		// comes with a rider, a deployed state or an upgrade), the strongest of its other sets.
		readWeaponSet( t->findWeaponTemplateSet( WeaponSetFlags() ), s );
		if (!s.combat)
		{
			const WeaponTemplateSetVector& sets = t->getWeaponTemplateSets();
			UnitStat bestSet;
			Real bestDamage = 0;
			for (size_t i = 0; i < sets.size(); ++i)
			{
				UnitStat trial;
				trial.combat = FALSE;
				trial.suicide = FALSE;
				readWeaponSet( &sets[i], trial );
				const Real d = setDamage( trial );
				if (trial.combat && d > bestDamage)
				{
					bestDamage = d;
					bestSet = trial;
				}
			}
			if (bestDamage > 0)
			{
				s.weapons = bestSet.weapons;
				s.combat = TRUE;
				s.suicide = s.suicide || bestSet.suicide;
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
		s.jet = t->isKindOf( KINDOF_AIRCRAFT ) && !t->isKindOf( KINDOF_PRODUCED_AT_HELIPAD );
		s.transport = t->isKindOf( KINDOF_TRANSPORT );
		s.fireSlots = 0;
		const ModuleInfo& mi = t->getBehaviorModuleInfo();
		for (Int i = 0; i < mi.getCount(); ++i)
		{
			const AsciiString name = mi.getNthName( i );	// (by module too: mods that forget the KindOf)
			if (name.compare( "TransportContain" ) == 0 || name.compare( "HelixContain" ) == 0
				|| name.compare( "OverlordContain" ) == 0 || name.compare( "RiderChangeContain" ) == 0)
				s.transport = TRUE;
			if (name.compare( "TransportContain" ) == 0 && mi.getNthData( i ) != nullptr)
			{
				const TransportContainModuleData *d = (const TransportContainModuleData *)mi.getNthData( i );
				const Bool infantryFit = !d->m_allowInsideKindOf.any() || d->m_allowInsideKindOf.test( KINDOF_INFANTRY );
				if (d->m_passengersAllowedToFire && infantryFit && !d->m_forbidInsideKindOf.test( KINDOF_INFANTRY )
					&& !t->isKindOf( KINDOF_AIRCRAFT ))
					s.fireSlots = std::max( 0, d->m_slotCapacity );
			}
		}
		return s_stats[t] = s;
	}

	const std::vector<PairWeapon>& pairWeapons( const ThingTemplate *a, const ThingTemplate *b )
	{
		const Pair key( a, b );
		PairMap::iterator it = s_pairs.find( key );
		if (it != s_pairs.end())
			return it->second;
		std::vector<PairWeapon>& out = s_pairs[key];
		const UnitStat& sa = stats( a );
		const UnitStat& sb = stats( b );
		const Bool bAir = b->isKindOf( KINDOF_AIRCRAFT );
		for (size_t i = 0; i < sa.weapons.size(); ++i)
		{
			const WeaponStat& w = sa.weapons[i];
			if (bAir ? !w.air : !w.ground)
				continue;
			PairWeapon pw;
			pw.w = &w;
			pw.mult = w.rate * (sb.armor ? sb.armor->adjustDamage( w.type, 1.0f ) : 1.0f)
				* zh2AntiAirFactorEstimate( w.tmpl, a, b );	// ZH2: anti-air
			if (pw.mult > 0)
				out.push_back( pw );
		}
		return out;
	}

	/// how many units of `b`'s kind a blast of this radius hits, when `group` of them are about
	Real splashHits( Real radius, const UnitStat& sb, Real group )
	{
		if (radius <= 0 || group <= 1)
			return 1.0f;
		Real spacing;
		if (sb.family == FAMILY_INFANTRY)
			spacing = SPLASH_SPACING_INFANTRY;
		else if (sb.family == FAMILY_VEHICLE)
			spacing = SPLASH_SPACING_VEHICLE;
		else
			return 1.0f;	// aircraft spread out, a building is one target
		const Real r = radius / spacing;
		return std::max( 1.0f, std::min( std::min( SPLASH_MAX_HITS, group ), 1.0f + r * r ) );
	}

	/// damage per frame `a` deals to `b` with its best weapon that can hit it (and that weapon's range).
	/// `group`: how many units of `b`'s kind stand together (splash damage hits several); a weapon with a
	/// minimum range loses up to half against units that can drive or walk under it.
	Real dpf( const ThingTemplate *a, const ThingTemplate *b, Real group, Real *range = nullptr )
	{
		const std::vector<PairWeapon>& ws = pairWeapons( a, b );
		const UnitStat& sb = stats( b );
		const Bool closesIn = sb.family == FAMILY_INFANTRY || sb.family == FAMILY_VEHICLE;
		Real best = 0;
		if (range)
			*range = 0;
		for (size_t i = 0; i < ws.size(); ++i)
		{
			const WeaponStat& w = *ws[i].w;
			const Real inner = splashHits( w.primaryRadius, sb, group );
			const Real outer = w.secondaryRadius > w.primaryRadius ? splashHits( w.secondaryRadius, sb, group ) : inner;
			Real d = ws[i].mult * (w.primary * inner + w.secondary * (outer - inner));
			if (closesIn && w.minRange > 0 && w.range > 0)
				d *= std::max( MIN_RANGE_MAX_PENALTY, 1.0f - w.minRange / w.range );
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
		Real group;		///< how many known units of its kind (infantry, vehicles) there are, for splash
	};

	/// the enemy army `ai` knows: its combat units and armed buildings, by template
	void knownArmy( Player *ai, std::vector<Known>& out )
	{
		out.clear();
		Real total = 0;
		Real kindCount[FAMILY_AIR + 1] = { 0, 0, 0, 0 };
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
				Known n = { t, 0, cost, 1 };
				out.push_back( n );
			}
			out[k].weight += cost;
			total += cost;
			if (!t->isKindOf( KINDOF_STRUCTURE ))
				kindCount[stats( t ).family] += 1;
		}
		for (size_t k = 0; k < out.size(); ++k)
		{
			out[k].weight /= total;
			out[k].group = std::max( 1.0f, kindCount[stats( out[k].t ).family] );
		}
	}

	/// `c` against the army: offense = enemy cost it destroys per second, exposure = damage per second it
	/// takes per enemy cost (value = offense x health / (cost x exposure): cost traded per cost lost)
	void score( const ThingTemplate *c, const Player *owner, const std::vector<Known>& army, Real teamSize,
		Real *offense, Real *exposure, Real *cost )
	{
		*offense = 0;
		*exposure = 0;
		for (size_t k = 0; k < army.size(); ++k)
		{
			// outranged: it takes fire while closing in, so it counts for up to half less against that enemy
			Real myRange = 0, theirRange = 0;
			const Real mine = dpf( c, army[k].t, army[k].group, &myRange );
			const Real theirs = dpf( army[k].t, c, teamSize, &theirRange );	// their splash on our team
			Real rangeFactor = 1.0f;
			if (theirs > 0 && theirRange > myRange && theirRange > 0)
				rangeFactor = std::max( 0.5f, myRange / theirRange );
			*offense += army[k].weight * rangeFactor * mine * army[k].cost / stats( army[k].t ).health;
			*exposure += army[k].weight * theirs / army[k].cost;
		}
		*cost = std::max( 1.0f, (Real)c->calcCostToBuild( owner ) );
	}

	Bool slotListed( Player *ai, const char *env )
	{
		const char *list = getenv( env );
		if (list == nullptr || *list == 0)
			return FALSE;
		const Int slot = ThePlayerList->getSlotIndex( ai->getPlayerIndex() );
		return slot >= 0 && slot <= 9 && strchr( list, '0' + slot ) != nullptr;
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
		const Int index = ai->getPlayerIndex();
		if (index < 0 || index >= MAX_PLAYER_COUNT)
			return;
		std::vector<const ThingTemplate *>& vocabulary = s_vocabulary[index];
		if (!s_vocabularyKnown[index])
		{
			s_vocabularyKnown[index] = TRUE;
			vocabulary.clear();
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

	/// value of each unit against the army: cost destroyed per cost lost (see score)
	void values( const Player *owner, const std::vector<Known>& army, Real teamSize, const std::vector<const ThingTemplate *>& all,
		std::vector<Real>& offense, std::vector<Real>& exposure, std::vector<Real>& cost, std::vector<Real>& value, Real *floorOut )
	{
		offense.resize( all.size() );
		exposure.resize( all.size() );
		cost.resize( all.size() );
		value.resize( all.size() );
		Real maxExposure = 0;
		for (size_t i = 0; i < all.size(); ++i)
		{
			score( all[i], owner, army, teamSize, &offense[i], &exposure[i], &cost[i] );
			maxExposure = std::max( maxExposure, exposure[i] );
		}
		// the exposure floor keeps units the enemy can't hurt from scoring infinitely
		const Real floor = std::max( 1e-6f, 0.2f * maxExposure );
		for (size_t i = 0; i < all.size(); ++i)
			value[i] = offense[i] * stats( all[i] ).health / (cost[i] * std::max( exposure[i], floor ));
		if (floorOut)
			*floorOut = floor;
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

	// scores of everything in play
	std::vector<const ThingTemplate *> all = pool;
	for (WorkOrder *o = orders; o; o = o->m_next)
		if (std::find( all.begin(), all.end(), o->m_thing ) == all.end())
			all.push_back( o->m_thing );
	std::vector<Real> offense, exposure, cost, value;
	Real floor = 0;
	values( player, army, (Real)teamUnits, all, offense, exposure, cost, value, &floor );

	// each slot of the team: its units are in one optional and one required order of the same template
	std::vector<const ThingTemplate *> done;
	for (WorkOrder *o = orders; o; o = o->m_next)
	{
		const ThingTemplate *from = o->m_thing;
		if (std::find( done.begin(), done.end(), from ) != done.end())
			continue;
		done.push_back( from );
		const UnitStat& fs = stats( from );
		if (!fs.combat || fs.suicide || fs.transport || fs.family == FAMILY_NONE || from->isKindOf( KINDOF_HERO ))
			continue;	// (transports: the scripts may load them, and some come with troops inside)
		const size_t fi = std::find( all.begin(), all.end(), from ) - all.begin();
		if (value[fi] <= 0 && offense[fi] <= 0)
			continue;

		// the same kind, or another kind if clearly better
		const ThingTemplate *best = nullptr;
		Real bestValue = 0;
		for (size_t i = 0; i < all.size(); ++i)
		{
			const ThingTemplate *c = all[i];
			if (c == from || std::find( pool.begin(), pool.end(), c ) == pool.end())
				continue;
			const Bool sameKind = stats( c ).family == fs.family;
			if (stats( c ).jet != fs.jet || stats( c ).transport)
				continue;	// jets only for jets: an airfield has room for few, and jet teams have their own targets
			const Real costRange = sameKind ? COST_RANGE : CROSS_KIND_COST_RANGE;
			if (cost[i] > cost[fi] * costRange || cost[i] * costRange < cost[fi])
				continue;
			const Real needed = std::max( 1e-12f, value[fi] * (sameKind ? SWAP_MIN_GAIN : CROSS_KIND_GAIN) );
			if (value[i] >= needed && value[i] > bestValue)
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
		// the same money: more of a cheaper unit, fewer of a dearer one
		const size_t bi = std::find( all.begin(), all.end(), best ) - all.begin();
		const Real ratio = cost[fi] / cost[bi];
		Int made = 0;
		for (WorkOrder *p = orders; p && swap > 0; p = p->m_next)
		{
			if (p->m_thing != from || p->m_required || p->m_numRequired <= 0)
				continue;
			const Int n = std::min( swap, p->m_numRequired );
			p->m_numRequired -= n;
			const Int m = std::max( 1, std::min( n * MAX_COUNT_FACTOR, (Int)REAL_TO_INT_FLOOR( n * ratio + 0.5f ) ) );
			orders = newOrder( best, m, false, orders );
			made += m;
			swap -= n;
		}
		for (WorkOrder *p = orders; p && swap > 0; p = p->m_next)
		{
			if (p->m_thing != from || !p->m_required || p->m_numRequired <= 0)
				continue;
			const Int n = std::min( swap, p->m_numRequired );
			p->m_numRequired -= n;
			const Int m = std::max( 1, std::min( n * MAX_COUNT_FACTOR, (Int)REAL_TO_INT_FLOOR( n * ratio + 0.5f ) ) );
			orders = newOrder( best, m, true, orders );
			made += m;
			swap -= n;
		}
		const Int index = player->getPlayerIndex();
		if (index >= 0 && index < MAX_PLAYER_COUNT)
		{
			s_last[index].from = from;
			s_last[index].to = best;
			s_last[index].count = made;
			s_last[index].frame = TheGameLogic->getFrame();
		}
		char detail[256];
		snprintf( detail, sizeof(detail), "%d for %d; from off %.4g exp %.4g hp %.0f cost %.0f; to off %.4g exp %.4g hp %.0f cost %.0f; floor %.4g",
			made, total, offense[fi], exposure[fi], stats( from ).health, cost[fi], offense[bi], exposure[bi], stats( best ).health, cost[bi], floor );
		logSwap( player, proto, from, best, made, value[fi] > 0 ? value[bi] / value[fi] : 0, army, detail );
	}
}

//-------------------------------------------------------------------------------------------------
void zh2AddTransportPassengers( Player *player, const TeamPrototype *proto, WorkOrder *&orders )
{
	if (player == nullptr || proto == nullptr || orders == nullptr || !player->isSkirmishAIPlayer()
		|| TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER || slotListed( player, "ZH2_AB_NO_PASSENGERS" ))
		return;

	// the room in the team's shooting transports, less what its own infantry takes
	Int slots = 0;
	Real budget = 0;
	Int teamUnits = 0;
	for (WorkOrder *o = orders; o; o = o->m_next)
	{
		if (o->m_thing->isKindOf( KINDOF_HERO ))
			return;
		teamUnits += o->m_numRequired;
		const UnitStat& st = stats( o->m_thing );
		if (st.fireSlots > 0)
		{
			slots += st.fireSlots * o->m_numRequired;
			budget += PASSENGER_BUDGET * std::max( 1, o->m_thing->calcCostToBuild( player ) ) * o->m_numRequired;
		}
		else if (o->m_thing->isKindOf( KINDOF_INFANTRY ))
			slots -= std::max( 1, o->m_thing->getRawTransportSlotCount() ) * o->m_numRequired;
	}
	if (slots <= 0 || budget <= 0)
		return;

	// the best infantry that can ride and shoot, against the army the AI knows (or, knowing nothing,
	// the most damage for the money)
	std::vector<const ThingTemplate *> pool, riders;
	candidates( player, pool );
	for (size_t i = 0; i < pool.size(); ++i)
	{
		const UnitStat& st = stats( pool[i] );
		if (st.family == FAMILY_INFANTRY && !st.transport && st.combat && !st.suicide)
			riders.push_back( pool[i] );
	}
	if (riders.empty())
		return;
	std::vector<Known> army;
	knownArmy( player, army );
	std::vector<Real> offense, exposure, cost, value;
	if (!army.empty())
		values( player, army, (Real)teamUnits, riders, offense, exposure, cost, value, nullptr );
	else
	{
		value.resize( riders.size() );
		cost.resize( riders.size() );
		for (size_t i = 0; i < riders.size(); ++i)
		{
			const UnitStat& st = stats( riders[i] );
			Real dps = 0;
			for (size_t w = 0; w < st.weapons.size(); ++w)
				if (st.weapons[w].ground)
					dps = std::max( dps, st.weapons[w].rate * st.weapons[w].primary );
			cost[i] = std::max( 1.0f, (Real)riders[i]->calcCostToBuild( player ) );
			value[i] = dps * st.health / cost[i];
		}
	}
	size_t best = 0;
	for (size_t i = 1; i < riders.size(); ++i)
		if (value[i] > value[best])
			best = i;
	if (value[best] <= 0)
		return;

	const Int perRider = std::max( 1, riders[best]->getRawTransportSlotCount() );
	const Int count = std::min( slots / perRider, (Int)REAL_TO_INT_FLOOR( budget / cost[best] ) );
	if (count <= 0)
		return;
	// optional (the team may go without them), and last, so the team's own units are made first
	WorkOrder **tail = &orders;
	while (*tail)
		tail = &(*tail)->m_next;
	*tail = newOrder( riders[best], count, false, nullptr );

	const char *path = getenv( "ZH2_COUNTERS_LOG" );
	if (path)
	{
		if (FILE *f = fopen( path, "ab" ))
		{
			fprintf( f, "frame %u player %d %s team \"%s\": +%d %s to ride (%s)\n", TheGameLogic->getFrame(),
				player->getPlayerIndex(), player->getSide().str(), proto->getName().str(), count,
				riders[best]->getName().str(), army.empty() ? "nothing seen" : "vs seen army" );
			fclose( f );
		}
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2LoadTeamTransports( Player *player, Team *team )
{
	if (player == nullptr || team == nullptr || team == player->getDefaultTeam() || !player->isSkirmishAIPlayer()
		|| TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER || slotListed( player, "ZH2_AB_NO_PASSENGERS" ))
		return FALSE;	// (the default team: every loose unit, not a team that goes together)

	// the team's shooting transports and the room left in each
	std::vector<Object *> transports;
	std::vector<Int> room;
	for (DLINK_ITERATOR<Object> it = team->iterate_TeamMemberList(); !it.done(); it.advance())
	{
		Object *obj = it.cur();
		ContainModuleInterface *contain = obj->getContain();
		if (obj->isEffectivelyDead() || contain == nullptr || stats( obj->getTemplate() ).fireSlots <= 0
			|| obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ))
			continue;
		Int used = 0;
		if (const ContainedItemsList *items = contain->getContainedItemsList())
			for (ContainedItemsList::const_iterator c = items->begin(); c != items->end(); ++c)
				used += (*c)->getTransportSlotCount();
		transports.push_back( obj );
		room.push_back( contain->getContainMax() - used );
	}
	if (transports.empty())
		return FALSE;

	if (const char *path = getenv( "ZH2_COUNTERS_LOG" ))
	{
		static std::vector<TeamID> logged;	// (test log only)
		if (std::find( logged.begin(), logged.end(), team->getID() ) == logged.end())
		{
			logged.push_back( team->getID() );
			Int infantry = 0, inside = 0;
			for (DLINK_ITERATOR<Object> it = team->iterate_TeamMemberList(); !it.done(); it.advance())
				if (it.cur()->isKindOf( KINDOF_INFANTRY ))
					(it.cur()->getContainedBy() ? inside : infantry) += 1;
			if (FILE *f = fopen( path, "ab" ))
			{
				fprintf( f, "frame %u player %d: team \"%s\" ready: %d transports, %d infantry outside, %d inside\n",
					TheGameLogic->getFrame(), player->getPlayerIndex(), team->getPrototype()->getName().str(),
					(Int)transports.size(), infantry, inside );
				fclose( f );
			}
		}
	}

	// infantry on its way in takes its room first
	for (DLINK_ITERATOR<Object> it = team->iterate_TeamMemberList(); !it.done(); it.advance())
	{
		Object *obj = it.cur();
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if (obj->isEffectivelyDead() || !obj->isKindOf( KINDOF_INFANTRY ) || obj->getContainedBy() != nullptr || ai == nullptr || ai->isIdle())
			continue;
		const Object *goal = ai->getGoalObject();
		for (size_t t = 0; t < transports.size(); ++t)
			if (transports[t] == goal)
				room[t] -= obj->getTransportSlotCount();
	}

	// idle infantry that fits gets in; TRUE while anyone is getting in
	Bool loading = FALSE;
	for (DLINK_ITERATOR<Object> it = team->iterate_TeamMemberList(); !it.done(); it.advance())
	{
		Object *obj = it.cur();
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if (obj->isEffectivelyDead() || !obj->isKindOf( KINDOF_INFANTRY ) || obj->isKindOf( KINDOF_HERO )
			|| obj->getContainedBy() != nullptr || ai == nullptr || !stats( obj->getTemplate() ).combat
			|| obj->findUpdateModule( NAMEKEY( "SlavedUpdate" ) ) != nullptr)
			continue;	// (slaved: a Stinger Site's soldiers stay by their site)
		if (!ai->isIdle())
		{
			const Object *goal = ai->getGoalObject();
			if (std::find( transports.begin(), transports.end(), goal ) != transports.end())
			{
				loading = TRUE;	// on its way in
				continue;
			}
			if (ai->isAttacking())
				continue;	// fighting: leave it (moving to the rally point or guarding is fine to break off)
		}
		const UnsignedInt now = TheGameLogic->getFrame();
		std::map<ObjectID, Boarding>::iterator b = s_boarding.find( obj->getID() );
		if (b != s_boarding.end() && (b->second.tries >= BOARD_MAX_TRIES || now < b->second.frame + BOARD_RETRY_FRAMES))
			continue;	// gave up on it, or wait before asking again
		const Int need = obj->getTransportSlotCount();
		for (size_t t = 0; t < transports.size(); ++t)
		{
			if (room[t] < need || !transports[t]->getContain()->isValidContainerFor( obj, TRUE ))
				continue;
			ai->aiEnter( transports[t], CMD_FROM_AI );
			Boarding& rec = s_boarding[obj->getID()];
			rec.tries = (b != s_boarding.end() ? rec.tries : 0) + 1;
			rec.frame = now;
			if (const char *path = getenv( "ZH2_COUNTERS_LOG" ))
				if (FILE *f = fopen( path, "ab" ))
				{
					fprintf( f, "frame %u player %d: %s %u gets into %s %u\n", TheGameLogic->getFrame(), player->getPlayerIndex(),
						obj->getTemplate()->getName().str(), obj->getID(), transports[t]->getTemplate()->getName().str(), transports[t]->getID() );
					fclose( f );
				}
			room[t] -= need;
			loading = TRUE;
			break;
		}
	}
	return loading;
}

//-------------------------------------------------------------------------------------------------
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
	s_boarding.clear();
	s_pairs.clear();	// (points into s_stats)
	s_stats.clear();
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		s_vocabularyKnown[i] = FALSE;
		s_vocabulary[i].clear();
	}
}
