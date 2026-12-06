// FILE: ZH2AIAttacks.h ///////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI remembers how its attacks went and drops what keeps failing (AI roadmap,
// phase 2).
//
// The skirmish scripts give every attack team template a fixed approach path ("Center", "Flank" or
// "Backdoor") and a fixed production priority. So the AI sent the same team down the same path into
// the same defence all game.
//
// Now every attack a skirmish AI launches along an approach path is tracked: the cost of the team's
// units when it sets out, the cost of those that die, and the enemy cost its units destroy. It ends
// when the team is back inside its outer perimeter, has no units left from the start, or after
// ATTACK_JUDGE_FRAMES. It failed if it lost at least 40% of its cost and destroyed less than half of
// what it lost; it succeeded if it destroyed at least what it lost and a quarter of its cost.
// - Routes: each route against each enemy has a failure score (+1 a failure, -1 a success, wearing
//   off by 1 every 4 minutes). A team sent down a route that scores 1.5 or more takes the route that
//   scores lowest (at least 1 lower) among those the map has (map paths, or analysed lanes where the
//   map has none), ties at random.
// - Team templates: a failure costs the template 20 production priority points for this AI, a
//   success gives 20 back, wearing off by 10 every 3 minutes (at most 60). So among the teams the
//   scripts allow at the same time, a team that keeps dying loses to the others for a while.
//
// The AI debug overlay shows the route scores. Not saved with the game (after loading, it starts
// from nothing). ZH2_ATTACKS_LOG=<file> logs attacks and their outcomes; for A/B tests,
// ZH2_AB_NO_ATTACK_MEMORY=<slots> leaves those match-runner slots without it (the AIs are slots
// 1, 2, ...; 0 is the observer).
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include <vector>

class Object;
class Player;
class Team;
class TeamPrototype;

/// SKIRMISH_MOVE_TO_APPROACH_PATH / SKIRMISH_FOLLOW_APPROACH_PATH for a team of `ai`: the approach
/// path label to use instead of `label` (starts tracking the attack). `teamCenter` is where the team is.
AsciiString zh2ChooseAttackRoute( Player *ai, Team *team, const AsciiString& label, const Coord3D& teamCenter );
/// Object::scoreTheKill, for an enemy kill
void zh2NoteAttackKill( const Object *killer, const Object *victim );
/// once a second, from zh2UpdateAIKnowledge
void zh2UpdateAIAttacks();
/// forget everything (new or loaded game)
void zh2ResetAIAttacks();
/// production priority points `proto` has lost for `ai` (AIPlayer::selectTeamToBuild)
Int zh2AttackPriorityPenalty( const Player *ai, const TeamPrototype *proto );
/// the teams of `playerIndex` on a tracked attack that have left their base, in ID order
void zh2AttackingTeams( Int playerIndex, std::vector<UnsignedInt> *out );
/// route failure scores of `playerIndex` against its current enemy, x10 (Center, Flank, Backdoor), for
/// the AI debug overlay; FALSE if it has none
Bool zh2AIRouteScores( Int playerIndex, Int scores[3] );
