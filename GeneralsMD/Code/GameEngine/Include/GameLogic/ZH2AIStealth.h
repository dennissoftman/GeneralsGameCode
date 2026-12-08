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
// FILE: ZH2AIStealth.h ///////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI uses its own stealth (ZH2_AI_Roadmap.md, "Stealth tactics", step 1).
//
// The skirmish AI bought camo nets and its hidden units were hidden, but nothing used that: AI teams
// in an Alert or Aggressive mood turn every move along an approach path into an attack-move
// (AIUpdateInterface::getMoodMatrixActionAdjustment), so hidden units shot the first thing they met
// and gave themselves away.
//
// Hidden approach: a "hidden team" is one whose ground units are mostly (HIDDEN_SHARE of their cost)
// able to hide. When a skirmish AI launches one along an approach path:
// - the route chooser (ZH2AIAttacks) prefers Flank or Backdoor over Center when they score no worse;
// - its units move along the path with a plain move, holding fire;
// - it strikes (the mood's attack-move comes back, and the scripts' hunt takes over at the path's end)
//   when an enemy the AI knows is within STRIKE_RANGE of one of its units, when one of them is hit or
//   spotted by the enemy, or after APPROACH_MAX_FRAMES.
// Also, an AI move or stop order to a hidden unit that is out of hiding waits for it to hide again
// before it looks for targets, as retail did for player orders only (AIGroup.cpp).
//
// Skirmish AIs only (not campaign or challenge maps). Deterministic: teams are kept by ID. Not saved
// with the game (after loading, teams on their way just attack as before). For A/B tests,
// ZH2_AB_NO_STEALTH_TACTICS=<slots> leaves those match-runner slots without it (AIs are slots 1, 2, ...).
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

class Object;
class Player;
class Team;

/// the stealth tactics apply to this player (a skirmish AI, not switched off for A/B)
Bool zh2AIStealthTactics( Player *player );

/// the team's ground units are mostly able to hide
Bool zh2IsHiddenTeam( Team *team );

/// SKIRMISH_MOVE_TO / FOLLOW_APPROACH_PATH launched `team` of `ai`: a hidden team moves hidden
void zh2NoteHiddenApproach( Player *ai, Team *team );

/// `obj` belongs to a hidden team on its way (its path move stays a plain move)
Bool zh2InHiddenApproach( const Object *obj );

/// the team is on a hidden approach (AI debug overlay; read-only)
Bool zh2IsTeamInHiddenApproach( const Team *team );

/// every logic frame, from zh2UpdateAIKnowledge
void zh2UpdateAIStealth();

/// forget all teams (new or loaded game)
void zh2ResetAIStealth();
