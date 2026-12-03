// FILE: ZH2MapAnalysis.h /////////////////////////////////////////////////////////////////////////
// ZH2: map analysis for the skirmish AI (AI roadmap, phase 1).
//
// The skirmish scripts attack along waypoint paths the map author drew ("Center<n>", "Flank<n>",
// "Backdoor<n>", n = the target's start position). Maps without them left the attack teams standing at
// home until they fell back to hunting. Here the ground routes between start positions are worked out
// from the pathfinder grid instead: the cheapest route, then up to two more that keep away from the
// routes already found. An approach path the map lacks uses one of these lanes.
//
// Lanes are computed when first asked for (by then the map and its buildings are in place) and kept
// until the next game. Everything is integer and grid-ordered, so every machine gets the same lanes.
//
// ZH2_LANES_DUMP=<file> writes the grid and the lanes between every pair of start positions when the
// first lane is computed; ZH2_mod\lanes_png.py turns that into a picture.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include <vector>

class AIGroup;

enum { ZH2_MAX_LANES = 3 };

/// Ground lanes from start position 'from' to start position 'to' (0-based), most direct first; empty
/// when there is no ground route. Points are about 80 units apart.
const std::vector< std::vector<Coord3D> >& zh2GetLanes( Int fromStart, Int toStart );

/// Script approach path the map doesn't have: send the group along the analysed lane for that label
/// ("Center" = most direct, "Flank" = second, "Backdoor" = third, or the nearest one that exists),
/// from the lane point closest to 'teamCenter'. moveOnly: just go to that point (SKIRMISH_MOVE_TO_APPROACH_PATH).
/// Returns FALSE if there is no lane.
Bool zh2FollowAnalysedApproachPath( AIGroup *group, Int fromStart, Int toStart, const AsciiString& label,
	const Coord3D& teamCenter, Bool moveOnly );

/// The skirmish scripts gather attack teams in "[Skirmish]MyOuterPerimeter" and launch them only once
/// they are inside it; they guard "[Skirmish]MyInnerPerimeter" and fight over "CombatZone". The map
/// author draws these as "OuterPerimeter<n>", "InnerPerimeter<n>" (n = start position) and "CombatZone".
/// On a map without them the AI's armies never left home. At game start (any mode but campaign and
/// challenge) this adds the missing ones, worked out from the start positions: the outer perimeter
/// reaches 32% of the way to every other start, the inner one 22% (within a box around the base),
/// the combat zone is the band in between (two starts) or a square around the middle.
void zh2AddMissingSkirmishAreas();

/// The lanes computed so far, for the AI debug overlay (read-only: computes nothing, so drawing them
/// can't change the game). Each entry: start positions and the lane's index (0 = most direct).
struct ZH2CachedLane { Int fromStart, toStart, index; const std::vector<Coord3D> *points; };
void zh2PeekCachedLanes( std::vector<ZH2CachedLane>& out );

/// forget the lanes (new or loaded game)
void zh2ResetMapAnalysis();
