// FILE: ZH2MoveProbe.h ///////////////////////////////////////////////////////////////////////////
// ZH2: test tools for attack-move stalls (units that stand still on an attack-move while they are
// shot at). Off unless their environment variables are set; they change nothing in normal games.
//
// - ZH2_STALL_LOG=<file>: every attack-moving ground unit that doesn't move for 1 s or more without
//   firing is logged when it moves again, with what it was doing each half second (attacking a target
//   in or out of range, waiting for a path, the 3 s retry sleep, no path, blocked) and who shot it
//   (and whether it could shoot back).
// - ZH2_TEST_ATTACK_MOVE=<slots>: those match-runner slots' skirmish AIs attack-move to the enemy start
//   instead of hunting (TEAM_HUNT), like a player's attack-move order, so headless matches exercise it.
//   With ZH2_TEST_AS_HUMAN=1 those players also count as human from their first attack on (their units
//   don't chase targets they picked themselves and only pick targets they can see, as a player's do).
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

class Object;
class Player;

/// ZH2_STALL_LOG is set
Bool zh2StallProbeOn();
/// AIAttackMoveToState::update: the unit's sub-state (AI_IDLE, AI_ATTACK_OBJECT, ...), its target,
/// whether it sleeps before retrying the move, and where it is going
void zh2NoteAttackMove( Object *owner, Int subState, const Object *target, Bool sleeping, const Coord3D *goal );
/// ScriptActions::doTeamHunt: TRUE when `ai` should attack-move instead (ZH2_TEST_ATTACK_MOVE), with
/// the place to go
Bool zh2TestAttackMoveInsteadOfHunt( Player *ai, Coord3D *goal );
