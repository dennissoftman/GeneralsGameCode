// FILE: ZH2MapAnalysis.cpp ///////////////////////////////////////////////////////////////////////
// ZH2: map analysis for the skirmish AI. See ZH2MapAnalysis.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2MapAnalysis.h"

#include <algorithm>
#include <functional>
#include <map>
#include <queue>
#include <stdio.h>
#include <stdlib.h>

#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/TerrainLogic.h"

namespace
{
	enum
	{
		COST_CLEAR = 10,
		COST_BRIDGE = 12,
		COST_RUBBLE = 15,
		COST_OBSTACLE = 50,			///< structures: destructible, and the start positions sit on one
		LANE_SPACING = 8,			///< cells between lane points
		AVOID_MIN_RADIUS = 12,		///< cells around an earlier lane that cost extra for the next one:
		AVOID_MAX_RADIUS = 40,		///< a quarter of the distance between the bases, within these limits
		AVOID_PENALTY = 40,
		// a new lane within half that radius of an earlier one counts as the same...
		OVERLAP_PERCENT = 60,		///< ...if this much of it is that close
		BASE_RADIUS = 25,			///< cells around both ends where lanes may share (no penalty, no overlap count)
		MAX_STARTS = 8
	};

	typedef std::vector< std::vector<Coord3D> > LaneList;
	typedef std::map<Int, LaneList> LaneCache;

	struct Grid
	{
		Int w, h;
		std::vector<UnsignedByte> cost;		///< per cell; 0 = no ground unit can cross
	};

	Grid *s_grid = nullptr;
	LaneCache *s_lanes = nullptr;
	Bool s_dumped = FALSE;

	Real cellSize() { return PATHFIND_CELL_SIZE_F; }

	const Grid& grid()
	{
		if (s_grid)
			return *s_grid;
		s_grid = new Grid;
		Pathfinder *pf = TheAI->pathfinder();
		const ICoord2D *hi = pf->getExtent();
		s_grid->w = hi->x + 1;
		s_grid->h = hi->y + 1;
		s_grid->cost.assign( s_grid->w * s_grid->h, 0 );
		for (Int y = 0; y < s_grid->h; ++y)
		{
			for (Int x = 0; x < s_grid->w; ++x)
			{
				const PathfindCell *c = pf->getCell( LAYER_GROUND, x, y );
				if (c == nullptr)
					continue;
				UnsignedByte cost = 0;
				switch (c->getType())
				{
					case PathfindCell::CELL_CLEAR: cost = COST_CLEAR; break;
					case PathfindCell::CELL_RUBBLE: cost = COST_RUBBLE; break;
					case PathfindCell::CELL_OBSTACLE: cost = COST_OBSTACLE; break;
					default:
					{
						Coord3D pos;
						pos.x = (x + 0.5f) * cellSize();
						pos.y = (y + 0.5f) * cellSize();
						pos.z = 0;
						if (TheTerrainLogic->findBridgeAt( &pos ))
							cost = COST_BRIDGE;
						break;
					}
				}
				s_grid->cost[y * s_grid->w + x] = cost;
			}
		}
		return *s_grid;
	}

	Bool startCell( Int start, Int *cell )
	{
		AsciiString name;
		name.format( "Player_%d_Start", start + 1 );	// start waypoints are 1-based
		const Waypoint *way = TheTerrainLogic->getWaypointByName( name );
		if (way == nullptr)
			return FALSE;
		const Grid& g = grid();
		const Int cx = (Int)(way->getLocation()->x / cellSize());
		const Int cy = (Int)(way->getLocation()->y / cellSize());
		// the nearest passable cell, searching outwards ring by ring
		for (Int r = 0; r <= 10; ++r)
		{
			for (Int dy = -r; dy <= r; ++dy)
			{
				for (Int dx = -r; dx <= r; ++dx)
				{
					if (abs( dx ) != r && abs( dy ) != r)
						continue;
					const Int x = cx + dx, y = cy + dy;
					if (x < 0 || y < 0 || x >= g.w || y >= g.h || g.cost[y * g.w + x] == 0)
						continue;
					*cell = y * g.w + x;
					return TRUE;
				}
			}
		}
		return FALSE;
	}

	// cheapest route from cell a to cell b (8 neighbours), extra cost per cell from 'penalty'
	Bool cheapestRoute( Int a, Int b, const std::vector<Int>& penalty, std::vector<Int>& route )
	{
		const Grid& g = grid();
		const Int n = g.w * g.h;
		std::vector<Int> dist( n, 0x7fffffff );
		std::vector<Int> prev( n, -1 );
		typedef std::pair<Int, Int> Entry;	// cost, cell: ties go to the lower cell index on every machine
		std::priority_queue< Entry, std::vector<Entry>, std::greater<Entry> > open;
		dist[a] = 0;
		open.push( Entry( 0, a ) );
		static const Int dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
		static const Int dy[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
		while (!open.empty())
		{
			const Entry e = open.top();
			open.pop();
			if (e.first != dist[e.second])
				continue;
			if (e.second == b)
				break;
			const Int x = e.second % g.w, y = e.second / g.w;
			for (Int k = 0; k < 8; ++k)
			{
				const Int nx = x + dx[k], ny = y + dy[k];
				if (nx < 0 || ny < 0 || nx >= g.w || ny >= g.h)
					continue;
				const Int next = ny * g.w + nx;
				const Int cost = g.cost[next];
				if (cost == 0)
					continue;
				if (k >= 4 && (g.cost[y * g.w + nx] == 0 || g.cost[ny * g.w + x] == 0))
					continue;	// no squeezing diagonally between two blocked cells
				const Int step = (k < 4 ? cost : cost * 14 / 10) + penalty[next];
				if (dist[e.second] + step < dist[next])
				{
					dist[next] = dist[e.second] + step;
					prev[next] = e.second;
					open.push( Entry( dist[next], next ) );
				}
			}
		}
		if (prev[b] < 0 && a != b)
			return FALSE;
		route.clear();
		for (Int c = b; c >= 0; c = prev[c])
			route.push_back( c );
		std::reverse( route.begin(), route.end() );
		return TRUE;
	}

	Bool nearEnds( Int cell, Int a, Int b, Int w )
	{
		const Int x = cell % w, y = cell / w;
		const Int ax = a % w, ay = a / w, bx = b % w, by = b / w;
		return (x - ax) * (x - ax) + (y - ay) * (y - ay) <= BASE_RADIUS * BASE_RADIUS
			|| (x - bx) * (x - bx) + (y - by) * (y - by) <= BASE_RADIUS * BASE_RADIUS;
	}

	// cells within 'radius' steps (4 neighbours) of the route, away from both ends
	void markAround( const std::vector<Int>& route, Int a, Int b, Int radius, std::vector<Int>& dist )
	{
		const Grid& g = grid();
		std::queue<Int> q;
		for (size_t i = 0; i < route.size(); ++i)
		{
			if (nearEnds( route[i], a, b, g.w ) || dist[route[i]] == 0)
				continue;
			dist[route[i]] = 0;
			q.push( route[i] );
		}
		while (!q.empty())
		{
			const Int c = q.front();
			q.pop();
			if (dist[c] >= radius)
				continue;
			const Int x = c % g.w, y = c / g.w;
			const Int nb[4] = { x + 1 < g.w ? c + 1 : -1, x > 0 ? c - 1 : -1, y + 1 < g.h ? c + g.w : -1, y > 0 ? c - g.w : -1 };
			for (Int k = 0; k < 4; ++k)
			{
				if (nb[k] >= 0 && dist[nb[k]] > dist[c] + 1)
				{
					dist[nb[k]] = dist[c] + 1;
					q.push( nb[k] );
				}
			}
		}
	}

	std::vector<Coord3D> toPoints( const std::vector<Int>& route )
	{
		const Grid& g = grid();
		std::vector<Coord3D> points;
		for (size_t i = 0; i < route.size(); ++i)
		{
			if (i % LANE_SPACING != 0 && i + 1 != route.size())
				continue;
			Coord3D p;
			p.x = (route[i] % g.w + 0.5f) * cellSize();
			p.y = (route[i] / g.w + 0.5f) * cellSize();
			p.z = TheTerrainLogic->getGroundHeight( p.x, p.y );
			points.push_back( p );
		}
		return points;
	}

	LaneList computeLanes( Int fromStart, Int toStart )
	{
		LaneList lanes;
		Int a, b;
		if (!startCell( fromStart, &a ) || !startCell( toStart, &b ))
			return lanes;
		const Grid& g = grid();
		const Int n = g.w * g.h;
		std::vector<Int> penalty( n, 0 );
		std::vector<Int> nearEarlier( n, 0x7fffffff );
		std::vector<Int> route;
		// keep later lanes well away from earlier ones, so a flank really takes another way in
		const Int dx = abs( a % g.w - b % g.w ), dy = abs( a / g.w - b / g.w );
		const Int dist = max( dx, dy ) + min( dx, dy ) / 2;
		const Int avoidRadius = min( (Int)AVOID_MAX_RADIUS, max( (Int)AVOID_MIN_RADIUS, dist / 4 ) );
		const Int overlapRadius = avoidRadius / 2;
		for (Int k = 0; k < ZH2_MAX_LANES; ++k)
		{
			if (!cheapestRoute( a, b, penalty, route ))
				break;
			if (k > 0)
			{
				// the same route again, give or take a few cells: no more distinct lanes
				Int counted = 0, close = 0;
				for (size_t i = 0; i < route.size(); ++i)
				{
					if (nearEnds( route[i], a, b, g.w ))
						continue;
					++counted;
					if (nearEarlier[route[i]] <= overlapRadius)
						++close;
				}
				if (counted == 0 || close * 100 > counted * OVERLAP_PERCENT)
					break;
			}
			lanes.push_back( toPoints( route ) );
			markAround( route, a, b, overlapRadius, nearEarlier );
			std::vector<Int> around( n, 0x7fffffff );
			markAround( route, a, b, avoidRadius, around );
			for (Int c = 0; c < n; ++c)
			{
				if (around[c] <= avoidRadius)
					penalty[c] += AVOID_PENALTY;
			}
		}
		return lanes;
	}

	void dump( const char *path )
	{
		FILE *f = fopen( path, "w" );
		if (f == nullptr)
			return;
		const Grid& g = grid();
		fprintf( f, "grid %d %d %g\n", g.w, g.h, cellSize() );
		std::vector<char> row( g.w + 1, 0 );
		for (Int y = 0; y < g.h; ++y)
		{
			for (Int x = 0; x < g.w; ++x)
			{
				const Int c = g.cost[y * g.w + x];
				row[x] = c == 0 ? '#' : c == COST_CLEAR ? '.' : c == COST_BRIDGE ? '=' : c == COST_RUBBLE ? ':' : 'o';
			}
			fprintf( f, "%s\n", &row[0] );
		}
		Int starts[MAX_STARTS];
		Int numStarts = 0;
		for (Int s = 0; s < MAX_STARTS; ++s)
		{
			Int cell;
			if (startCell( s, &cell ))
			{
				starts[numStarts++] = s;
				fprintf( f, "start %d %d %d\n", s, cell % g.w, cell / g.w );
			}
		}
		for (Int i = 0; i < numStarts; ++i)
		{
			for (Int j = 0; j < numStarts; ++j)
			{
				if (i == j)
					continue;
				const LaneList& lanes = zh2GetLanes( starts[i], starts[j] );
				for (size_t k = 0; k < lanes.size(); ++k)
				{
					fprintf( f, "lane %d %d %d", starts[i], starts[j], (Int)k );
					for (size_t p = 0; p < lanes[k].size(); ++p)
						fprintf( f, " %.0f %.0f", lanes[k][p].x / cellSize(), lanes[k][p].y / cellSize() );
					fprintf( f, "\n" );
				}
			}
		}
		// the skirmish areas the scripts use (the map's own and any ZH2 added)
		for (PolygonTrigger *t = PolygonTrigger::getFirstPolygonTrigger(); t; t = t->getNext())
		{
			const AsciiString& name = t->getTriggerName();
			if (!name.startsWith( "InnerPerimeter" ) && !name.startsWith( "OuterPerimeter" ) && name.compare( "CombatZone" ) != 0)
				continue;
			fprintf( f, "area %s", name.str() );
			for (Int p = 0; p < t->getNumPoints(); ++p)
				fprintf( f, " %.0f %.0f", t->getPoint( p )->x / cellSize(), t->getPoint( p )->y / cellSize() );
			fprintf( f, "\n" );
		}
		fclose( f );
	}
}

//-------------------------------------------------------------------------------------------------
const std::vector< std::vector<Coord3D> >& zh2GetLanes( Int fromStart, Int toStart )
{
	if (s_lanes == nullptr)
		s_lanes = new LaneCache;
	const Int key = fromStart * MAX_STARTS + toStart;
	LaneCache::iterator it = s_lanes->find( key );
	if (it == s_lanes->end())
		it = s_lanes->insert( LaneCache::value_type( key, computeLanes( fromStart, toStart ) ) ).first;

	if (!s_dumped)
	{
		s_dumped = TRUE;
		const char *path = getenv( "ZH2_LANES_DUMP" );
		if (path && *path)
			dump( path );
	}
	return it->second;
}

//-------------------------------------------------------------------------------------------------
Bool zh2FollowAnalysedApproachPath( AIGroup *group, Int fromStart, Int toStart, const AsciiString& label,
	const Coord3D& teamCenter, Bool moveOnly )
{
	if (group == nullptr || fromStart < 0 || toStart < 0 || fromStart == toStart)
		return FALSE;
	const LaneList& lanes = zh2GetLanes( fromStart, toStart );
	if (lanes.empty())
		return FALSE;
	size_t index = 0;
	if (label.compareNoCase( "Flank" ) == 0)
		index = 1;
	else if (label.compareNoCase( "Backdoor" ) == 0)
		index = 2;
	if (index >= lanes.size())
		index = lanes.size() - 1;
	const std::vector<Coord3D>& lane = lanes[index];

	size_t closest = 0;
	Real best = 0;
	for (size_t i = 0; i < lane.size(); ++i)
	{
		const Real dx = lane[i].x - teamCenter.x, dy = lane[i].y - teamCenter.y;
		const Real d = dx * dx + dy * dy;
		if (i == 0 || d < best)
		{
			best = d;
			closest = i;
		}
	}
	if (moveOnly)
	{
		// as for a map path: go to the path point nearest the team
		group->groupMoveToPosition( &lane[closest], FALSE, CMD_FROM_SCRIPT );
		return TRUE;
	}

	// every third point (about 240 apart, like map waypoints); each unit pathfinds from one to the next.
	// AIGroup::groupFollowPath is an empty stub, so the units get the path one by one.
	std::vector<Coord3D> path;
	for (size_t p = closest; p < lane.size(); p += 3)
		path.push_back( lane[p] );
	if (path.empty() || (lane.size() - 1 - closest) % 3 != 0)
		path.push_back( lane.back() );
	const VecObjectID& ids = group->getAllIDs();
	for (size_t m = 0; m < ids.size(); ++m)
	{
		Object *obj = TheGameLogic->findObjectByID( ids[m] );
		AIUpdateInterface *ai = obj ? obj->getAIUpdateInterface() : nullptr;
		if (ai)
			ai->aiFollowPath( &path, nullptr, CMD_FROM_SCRIPT );
	}
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
namespace
{
	struct AreaPoint { Real x, y; };
	typedef std::vector<AreaPoint> AreaPolygon;

	/// keep the part of a convex polygon where (p - c) . u <= limit
	void clipArea( AreaPolygon& poly, const AreaPoint& c, Real ux, Real uy, Real limit )
	{
		AreaPolygon out;
		const size_t n = poly.size();
		for (size_t i = 0; i < n; ++i)
		{
			const AreaPoint& a = poly[i];
			const AreaPoint& b = poly[(i + 1) % n];
			const Real da = (a.x - c.x) * ux + (a.y - c.y) * uy - limit;
			const Real db = (b.x - c.x) * ux + (b.y - c.y) * uy - limit;
			if (da <= 0)
				out.push_back( a );
			if ((da < 0 && db > 0) || (da > 0 && db < 0))
			{
				const Real t = da / (da - db);
				AreaPoint p;
				p.x = a.x + (b.x - a.x) * t;
				p.y = a.y + (b.y - a.y) * t;
				out.push_back( p );
			}
		}
		poly.swap( out );
	}

	void clipToBox( AreaPolygon& poly, const AreaPoint& c, Real half )
	{
		clipArea( poly, c, 1, 0, half );
		clipArea( poly, c, -1, 0, half );
		clipArea( poly, c, 0, 1, half );
		clipArea( poly, c, 0, -1, half );
	}

	void addArea( const AsciiString& name, const AreaPolygon& poly )
	{
		if (poly.size() < 3)
			return;
		PolygonTrigger *t = newInstance(PolygonTrigger)( (Int)poly.size() );
		t->setTriggerName( name );
		t->setShouldRender( FALSE );
		for (size_t i = 0; i < poly.size(); ++i)
		{
			ICoord3D p;
			p.x = REAL_TO_INT_FLOOR( poly[i].x + 0.5f );
			p.y = REAL_TO_INT_FLOOR( poly[i].y + 0.5f );
			p.z = 0;
			t->addPoint( p );
		}
		PolygonTrigger::addPolygonTrigger( t );
	}

	Bool hasArea( const AsciiString& name )
	{
		return TheTerrainLogic->getTriggerAreaByName( name ) != nullptr;
	}

	// sizes, as fractions of the distance to another start position (taken from Tournament Desert)
	const Real INNER_REACH = 0.22f;		///< inner perimeter: this far towards every other start...
	const Real INNER_BOX = 0.35f;		///< ...and within a box this size (half width) around the base
	const Real OUTER_REACH = 0.32f;		///< outer perimeter: this far towards every other start
	const Real COMBAT_FROM = 0.30f;		///< two starts: the combat zone is the band between these
	const Real COMBAT_TO = 0.70f;
	const Real COMBAT_BOX = 0.5f;		///< more starts: a square around their centre, this × the nearest start's distance from it
}

void zh2AddMissingSkirmishAreas()
{
	if (TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER)
		return;	// campaign and challenge maps are scripted for their own areas

	AreaPoint starts[MAX_STARTS];
	Int index[MAX_STARTS];
	Int count = 0;
	for (Int s = 0; s < MAX_STARTS; ++s)
	{
		AsciiString name;
		name.format( "Player_%d_Start", s + 1 );
		const Waypoint *way = TheTerrainLogic->getWaypointByName( name );
		if (way == nullptr)
			continue;
		starts[count].x = way->getLocation()->x;
		starts[count].y = way->getLocation()->y;
		index[count++] = s + 1;
	}
	if (count < 2)
		return;

	Region3D extent;
	TheTerrainLogic->getExtent( &extent );
	AreaPolygon map( 4 );
	map[0].x = extent.lo.x; map[0].y = extent.lo.y;
	map[1].x = extent.hi.x; map[1].y = extent.lo.y;
	map[2].x = extent.hi.x; map[2].y = extent.hi.y;
	map[3].x = extent.lo.x; map[3].y = extent.hi.y;

	for (Int i = 0; i < count; ++i)
	{
		AsciiString inner, outer;
		inner.format( "InnerPerimeter%d", index[i] );
		outer.format( "OuterPerimeter%d", index[i] );
		const Bool needInner = !hasArea( inner ), needOuter = !hasArea( outer );
		if (!needInner && !needOuter)
			continue;
		AreaPolygon innerPoly = map, outerPoly = map;
		Real nearest = 0;
		for (Int j = 0; j < count; ++j)
		{
			if (j == i)
				continue;
			const Real dx = starts[j].x - starts[i].x, dy = starts[j].y - starts[i].y;
			const Real d = (Real)sqrt( dx * dx + dy * dy );
			if (d < 1)
				continue;
			if (nearest == 0 || d < nearest)
				nearest = d;
			clipArea( innerPoly, starts[i], dx / d, dy / d, INNER_REACH * d );
			clipArea( outerPoly, starts[i], dx / d, dy / d, OUTER_REACH * d );
		}
		clipToBox( innerPoly, starts[i], INNER_BOX * nearest );
		if (needInner)
			addArea( inner, innerPoly );
		if (needOuter)
			addArea( outer, outerPoly );
	}

	if (!hasArea( "CombatZone" ))
	{
		AreaPolygon zone = map;
		if (count == 2)
		{
			const Real dx = starts[1].x - starts[0].x, dy = starts[1].y - starts[0].y;
			const Real d = (Real)sqrt( dx * dx + dy * dy );
			if (d >= 1)
			{
				clipArea( zone, starts[0], dx / d, dy / d, COMBAT_TO * d );
				clipArea( zone, starts[0], -dx / d, -dy / d, -COMBAT_FROM * d );
			}
		}
		else
		{
			AreaPoint centre;
			centre.x = centre.y = 0;
			for (Int i = 0; i < count; ++i)
			{
				centre.x += starts[i].x / count;
				centre.y += starts[i].y / count;
			}
			Real nearest = 0;
			for (Int k = 0; k < count; ++k)
			{
				const Real dx = starts[k].x - centre.x, dy = starts[k].y - centre.y;
				const Real d = (Real)sqrt( dx * dx + dy * dy );
				if (k == 0 || d < nearest)
					nearest = d;
			}
			clipToBox( zone, centre, COMBAT_BOX * nearest );
		}
		addArea( "CombatZone", zone );
	}
}

//-------------------------------------------------------------------------------------------------
void zh2PeekCachedLanes( std::vector<ZH2CachedLane>& out )
{
	out.clear();
	if (s_lanes == nullptr)
		return;
	for (LaneCache::const_iterator it = s_lanes->begin(); it != s_lanes->end(); ++it)
	{
		for (size_t k = 0; k < it->second.size(); ++k)
		{
			ZH2CachedLane lane;
			lane.fromStart = it->first / MAX_STARTS;
			lane.toStart = it->first % MAX_STARTS;
			lane.index = (Int)k;
			lane.points = &it->second[k];
			out.push_back( lane );
		}
	}
}

//-------------------------------------------------------------------------------------------------
void zh2ResetMapAnalysis()
{
	delete s_grid;
	s_grid = nullptr;
	delete s_lanes;
	s_lanes = nullptr;
	s_dumped = FALSE;
}
