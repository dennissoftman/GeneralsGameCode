// FILE: ZH2AIAttacks.cpp /////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI drops attacks that keep failing. See ZH2AIAttacks.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2AIAttacks.h"

#include <map>
#include <vector>

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/ZH2MapAnalysis.h"
#include "GameLogic/ZH2AIStealth.h"

namespace
{
	enum
	{
		UPDATE_INTERVAL = LOGICFRAMES_PER_SECOND,
		ATTACK_JUDGE_FRAMES = 5 * 60 * LOGICFRAMES_PER_SECOND,	///< still out after this: judged as it stands
		ROUTE_COUNT = 3,
		ROUTE_DECAY_FRAMES = 4 * 60 * LOGICFRAMES_PER_SECOND,	///< a route's failure score wears off by 1 per this
		PRIORITY_STEP = 20,										///< production priority a failure costs, a success gives back
		PRIORITY_MAX_PENALTY = 60,
		PRIORITY_DECAY_POINTS = 10,
		PRIORITY_DECAY_FRAMES = 3 * 60 * LOGICFRAMES_PER_SECOND
	};
	const char *const ROUTES[ROUTE_COUNT] = { "Center", "Flank", "Backdoor" };
	const Real ROUTE_AVOID_SCORE = 1.5f;	///< a route scoring this much is avoided...
	const Real ROUTE_SWITCH_GAIN = 1.0f;	///< ...for one scoring at least this much less
	const Real FAIL_LOSS = 0.4f;			///< failed: lost this share of its cost...
	const Real FAIL_TRADE = 0.5f;			///< ...and destroyed less than this times what it lost
	const Real WIN_SHARE = 0.25f;			///< succeeded: destroyed at least what it lost, and this share of its cost

	struct Attack
	{
		Int player;
		Int enemy;
		Int route;						///< index in ROUTES actually taken
		Int askedRoute;					///< the one the script asked for
		TeamPrototypeID proto;
		AsciiString protoName;
		UnsignedInt start;
		std::vector<ObjectID> units;	///< the team's units when it set out
		std::vector<Real> costs;
		Real value;
		Real destroyed;
		Bool leftHome;
	};
	typedef std::map<TeamID, Attack> Attacks;	// by ID: the same order on every machine
	Attacks *s_attacks = nullptr;

	struct RouteScore
	{
		Real score;
		UnsignedInt updated;
	};
	typedef std::map<Int, RouteScore> RouteScores;	// key: (player * MAX_PLAYER_COUNT + enemy) * ROUTE_COUNT + route
	RouteScores *s_routes = nullptr;

	struct Penalty
	{
		Int points;
		UnsignedInt updated;
	};
	typedef std::map<Int, Penalty> Penalties;	// key: player * 100000 + team prototype ID
	Penalties *s_penalties = nullptr;

	Int s_lastEnemy[MAX_PLAYER_COUNT];

	Bool s_abRead = FALSE;
	AsciiString s_abNoMemory;	///< ZH2_AB_NO_ATTACK_MEMORY: match-runner slots without it

	void ensure()
	{
		if (s_attacks == nullptr)
		{
			s_attacks = new Attacks;
			s_routes = new RouteScores;
			s_penalties = new Penalties;
			for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
				s_lastEnemy[i] = -1;
		}
	}

	Bool memoryDisabled( Player *ai )
	{
		if (!s_abRead)
		{
			s_abRead = TRUE;
			const char *ab = getenv( "ZH2_AB_NO_ATTACK_MEMORY" );
			s_abNoMemory = ab ? ab : "";
		}
		if (s_abNoMemory.isEmpty())
			return FALSE;
		const Int slot = ThePlayerList->getSlotIndex( ai->getPlayerIndex() );
		return slot >= 0 && slot <= 9 && strchr( s_abNoMemory.str(), '0' + slot ) != nullptr;
	}

	Int routeIndex( const AsciiString& label )
	{
		for (Int i = 0; i < ROUTE_COUNT; ++i)
			if (label.compareNoCase( ROUTES[i] ) == 0)
				return i;
		return -1;
	}

	Int routeKey( Int player, Int enemy, Int route )
	{
		return (player * MAX_PLAYER_COUNT + enemy) * ROUTE_COUNT + route;
	}

	/// the route's failure score now (worn off since it was last changed); changes nothing
	Real routeScore( Int player, Int enemy, Int route, UnsignedInt now )
	{
		RouteScores::const_iterator it = s_routes->find( routeKey( player, enemy, route ) );
		if (it == s_routes->end())
			return 0;
		const Real s = it->second.score - (Real)(now - it->second.updated) / (Real)ROUTE_DECAY_FRAMES;
		return s < 0 ? 0 : s;
	}

	void addRouteScore( Int player, Int enemy, Int route, Real delta, UnsignedInt now )
	{
		const Real s = routeScore( player, enemy, route, now );
		RouteScore& r = (*s_routes)[routeKey( player, enemy, route )];
		r.score = s + delta < 0 ? 0 : s + delta;
		r.updated = now;
	}

	Int penaltyKey( Int player, TeamPrototypeID proto )
	{
		return player * 100000 + (Int)proto;
	}

	Int penaltyNow( Penalty& p, UnsignedInt now )
	{
		const Int steps = (Int)((now - p.updated) / PRIORITY_DECAY_FRAMES);
		if (steps > 0)
		{
			p.points -= steps * PRIORITY_DECAY_POINTS;
			if (p.points < 0)
				p.points = 0;
			p.updated += steps * PRIORITY_DECAY_FRAMES;
		}
		return p.points;
	}

	void addPenalty( Int player, TeamPrototypeID proto, Int delta, UnsignedInt now )
	{
		Penalties::iterator it = s_penalties->find( penaltyKey( player, proto ) );
		if (it == s_penalties->end())
		{
			if (delta <= 0)
				return;
			Penalty fresh;
			fresh.points = 0;
			fresh.updated = now;
			it = s_penalties->insert( Penalties::value_type( penaltyKey( player, proto ), fresh ) ).first;
		}
		Int p = penaltyNow( it->second, now ) + delta;
		if (p < 0)
			p = 0;
		if (p > PRIORITY_MAX_PENALTY)
			p = PRIORITY_MAX_PENALTY;
		it->second.points = p;
		it->second.updated = now;
	}

	/// the route can be taken the same way as the asked one: both map paths, or both analysed lanes
	Bool routeAvailable( Int route, Int asked, Int myStart, Int enemyStart, const Coord3D& pos )
	{
		AsciiString name;
		name.format( "%s%d", ROUTES[asked], enemyStart + 1 );
		const Bool askedOnMap = TheTerrainLogic->getClosestWaypointOnPath( &pos, name ) != nullptr;
		name.format( "%s%d", ROUTES[route], enemyStart + 1 );
		if (askedOnMap)
			return TheTerrainLogic->getClosestWaypointOnPath( &pos, name ) != nullptr;
		if (TheTerrainLogic->getClosestWaypointOnPath( &pos, name ) != nullptr)
			return FALSE;
		// analysed lanes: Center, Flank, Backdoor are lanes 0, 1, 2 where they exist
		return route < (Int)zh2GetLanes( myStart, enemyStart ).size();
	}

	FILE *openLog()
	{
		const char *path = getenv( "ZH2_ATTACKS_LOG" );
		return path ? fopen( path, "ab" ) : nullptr;
	}

	Bool insideArea( const PolygonTrigger *area, const Coord3D& pos )
	{
		ICoord3D p;
		p.x = REAL_TO_INT( pos.x );
		p.y = REAL_TO_INT( pos.y );
		p.z = REAL_TO_INT( pos.z );
		return area->pointInTrigger( p );
	}

	/// judge an attack that is over and remember the outcome
	void finish( const Attack& a, UnsignedInt now, const char *why )
	{
		Real lost = 0;
		for (size_t i = 0; i < a.units.size(); ++i)
		{
			const Object *obj = TheGameLogic->findObjectByID( a.units[i] );
			if (obj == nullptr || obj->isEffectivelyDead())
				lost += a.costs[i];
		}
		const Bool failed = lost >= FAIL_LOSS * a.value && a.destroyed < FAIL_TRADE * lost;
		const Bool won = a.destroyed >= lost && a.destroyed >= WIN_SHARE * a.value;
		if (failed || won)
		{
			addRouteScore( a.player, a.enemy, a.route, failed ? 1.0f : -1.0f, now );
			addPenalty( a.player, a.proto, failed ? PRIORITY_STEP : -PRIORITY_STEP, now );
		}
		if (FILE *f = openLog())
		{
			Int penalty = 0;
			Penalties::iterator pit = s_penalties->find( penaltyKey( a.player, a.proto ) );
			if (pit != s_penalties->end())
				penalty = penaltyNow( pit->second, now );
			fprintf( f, "frame %u player %d team \"%s\" %s: %s (%s) after %us, cost %.0f lost %.0f destroyed %.0f -> route scores %.2f %.2f %.2f, team penalty %d\n",
				now, a.player, a.protoName.str(), ROUTES[a.route], failed ? "FAILED" : (won ? "succeeded" : "even"), why,
				(now - a.start) / LOGICFRAMES_PER_SECOND, a.value, lost, a.destroyed,
				routeScore( a.player, a.enemy, 0, now ), routeScore( a.player, a.enemy, 1, now ), routeScore( a.player, a.enemy, 2, now ),
				penalty );
			fclose( f );
		}
	}
}

//-------------------------------------------------------------------------------------------------
AsciiString zh2ChooseAttackRoute( Player *ai, Team *team, const AsciiString& label, const Coord3D& teamCenter )
{
	const Int asked = routeIndex( label );
	if (ai == nullptr || team == nullptr || asked < 0 || !ai->isSkirmishAIPlayer()
		|| TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER || memoryDisabled( ai ))	// campaign and challenge maps are scripted
		return label;
	Player *enemy = TheScriptEngine->getSkirmishEnemyPlayer();
	if (enemy == nullptr)
		return label;
	ensure();
	const UnsignedInt now = TheGameLogic->getFrame();

	// the follow order after the move order of the same launch: keep the route picked then (an
	// attack's record is dropped when it is over, so a new launch starts a new one)
	Attacks::iterator it = s_attacks->find( team->getID() );
	if (it != s_attacks->end() && it->second.askedRoute == asked)
		return AsciiString( ROUTES[it->second.route] );
	if (it != s_attacks->end())
	{
		finish( it->second, now, "relaunched" );
		s_attacks->erase( it );
	}

	const Int me = ai->getPlayerIndex();
	const Int them = enemy->getPlayerIndex();
	s_lastEnemy[me] = them;

	Int route = asked;
	const Real askedScore = routeScore( me, them, asked, now );
	if (askedScore >= ROUTE_AVOID_SCORE)
	{
		Real best = askedScore - ROUTE_SWITCH_GAIN;
		Int options[ROUTE_COUNT];
		Int count = 0;
		for (Int r = 0; r < ROUTE_COUNT; ++r)
		{
			if (r == asked || !routeAvailable( r, asked, ai->getMpStartIndex(), enemy->getMpStartIndex(), teamCenter ))
				continue;
			const Real s = routeScore( me, them, r, now );
			if (s < best - 0.01f)
			{
				best = s;
				count = 0;
			}
			if (s <= best + 0.01f)
				options[count++] = r;
		}
		if (count > 0)
			route = options[count > 1 ? GameLogicRandomValue( 0, count - 1 ) : 0];
	}

	// a hidden team prefers a side route to the Center (ZH2AIStealth.h), when one scores no worse
	if (route == asked && asked == 0 && zh2AIStealthTactics( ai ) && zh2IsHiddenTeam( team ))
	{
		Int options[ROUTE_COUNT];
		Int count = 0;
		for (Int r = 1; r < ROUTE_COUNT; ++r)
			if (routeAvailable( r, asked, ai->getMpStartIndex(), enemy->getMpStartIndex(), teamCenter )
				&& routeScore( me, them, r, now ) <= askedScore + 0.01f)
				options[count++] = r;
		if (count > 0)
			route = options[count > 1 ? GameLogicRandomValue( 0, count - 1 ) : 0];
	}

	Attack a;
	a.player = me;
	a.enemy = them;
	a.route = route;
	a.askedRoute = asked;
	a.proto = team->getPrototype()->getID();
	a.protoName = team->getPrototype()->getName();
	a.start = now;
	a.value = 0;
	a.destroyed = 0;
	a.leftHome = FALSE;
	for (DLINK_ITERATOR<Object> oit = team->iterate_TeamMemberList(); !oit.done(); oit.advance())
	{
		const Object *obj = oit.cur();
		if (obj->isEffectivelyDead() || obj->isKindOf( KINDOF_STRUCTURE ))
			continue;
		const Real cost = (Real)obj->getTemplate()->calcCostToBuild( ai );
		a.units.push_back( obj->getID() );
		a.costs.push_back( cost );
		a.value += cost;
	}
	if (a.value <= 0)
		return AsciiString( ROUTES[route] );
	(*s_attacks)[team->getID()] = a;

	if (FILE *f = openLog())
	{
		fprintf( f, "frame %u player %d team \"%s\" launched: %s%s%s, cost %.0f, scores %.2f %.2f %.2f\n", now, me,
			a.protoName.str(), ROUTES[asked], route != asked ? " -> " : "", route != asked ? ROUTES[route] : "", a.value,
			routeScore( me, them, 0, now ), routeScore( me, them, 1, now ), routeScore( me, them, 2, now ) );
		fclose( f );
	}
	return AsciiString( ROUTES[route] );
}

//-------------------------------------------------------------------------------------------------
void zh2NoteAttackKill( const Object *killer, const Object *victim )
{
	if (s_attacks == nullptr || killer == nullptr || victim == nullptr)
		return;
	const Team *team = killer->getTeam();
	if (team == nullptr)
		return;
	Attacks::iterator it = s_attacks->find( team->getID() );
	if (it == s_attacks->end())
		return;
	it->second.destroyed += (Real)victim->getTemplate()->calcCostToBuild( victim->getControllingPlayer() );
}

//-------------------------------------------------------------------------------------------------
void zh2UpdateAIAttacks()
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (s_attacks == nullptr || now % UPDATE_INTERVAL != 0)
		return;

	for (Attacks::iterator it = s_attacks->begin(); it != s_attacks->end(); )
	{
		Attack& a = it->second;
		Team *team = TheTeamFactory->findTeamByID( it->first );
		Player *ai = ThePlayerList->getNthPlayer( a.player );
		Bool over = team == nullptr || ai == nullptr || now - a.start >= ATTACK_JUDGE_FRAMES;
		const char *why = team == nullptr ? "team gone" : "timed";
		if (!over)
		{
			// the units it set out with that are still alive, and where they are
			Int alive = 0;
			Coord3D centre;
			centre.zero();
			for (size_t i = 0; i < a.units.size(); ++i)
			{
				const Object *obj = TheGameLogic->findObjectByID( a.units[i] );
				if (obj == nullptr || obj->isEffectivelyDead())
					continue;
				centre.x += obj->getPosition()->x;
				centre.y += obj->getPosition()->y;
				++alive;
			}
			if (alive == 0)
			{
				over = TRUE;
				why = "wiped";
			}
			else
			{
				centre.x /= alive;
				centre.y /= alive;
				centre.z = TheTerrainLogic->getGroundHeight( centre.x, centre.y );
				AsciiString areaName;
				areaName.format( "OuterPerimeter%d", ai->getMpStartIndex() + 1 );
				const PolygonTrigger *home = TheTerrainLogic->getTriggerAreaByName( areaName );
				const Bool inside = home != nullptr && insideArea( home, centre );
				if (!inside)
					a.leftHome = TRUE;
				else if (a.leftHome)
				{
					over = TRUE;
					why = "home";
				}
			}
		}
		if (over)
		{
			finish( a, now, why );
			s_attacks->erase( it++ );
		}
		else
			++it;
	}
}

//-------------------------------------------------------------------------------------------------
void zh2ResetAIAttacks()
{
	delete s_attacks;
	s_attacks = nullptr;
	delete s_routes;
	s_routes = nullptr;
	delete s_penalties;
	s_penalties = nullptr;
	s_abRead = FALSE;
}

//-------------------------------------------------------------------------------------------------
Int zh2AttackPriorityPenalty( const Player *ai, const TeamPrototype *proto )
{
	if (s_penalties == nullptr || ai == nullptr || proto == nullptr)
		return 0;
	Penalties::iterator it = s_penalties->find( penaltyKey( ai->getPlayerIndex(), proto->getID() ) );
	if (it == s_penalties->end())
		return 0;
	return penaltyNow( it->second, TheGameLogic->getFrame() );
}

//-------------------------------------------------------------------------------------------------
Bool zh2AIRouteScores( Int playerIndex, Int scores[3] )
{
	if (s_routes == nullptr || playerIndex < 0 || playerIndex >= MAX_PLAYER_COUNT || s_lastEnemy[playerIndex] < 0)
		return FALSE;
	// read-only: the overlay must not change the stored scores
	const UnsignedInt now = TheGameLogic->getFrame();
	Bool any = FALSE;
	for (Int r = 0; r < ROUTE_COUNT; ++r)
	{
		scores[r] = 0;
		RouteScores::const_iterator it = s_routes->find( routeKey( playerIndex, s_lastEnemy[playerIndex], r ) );
		if (it == s_routes->end())
			continue;
		const Real s = it->second.score - (Real)(now - it->second.updated) / (Real)ROUTE_DECAY_FRAMES;
		if (s > 0)
		{
			scores[r] = REAL_TO_INT( s * 10 );
			any = TRUE;
		}
	}
	return any;
}
