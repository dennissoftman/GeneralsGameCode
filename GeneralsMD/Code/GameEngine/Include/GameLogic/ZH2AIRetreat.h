// FILE: ZH2AIRetreat.h ///////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI pulls back a losing attack instead of fighting to the last unit (AI roadmap,
// phase 2).
//
// The skirmish scripts send an attack team along its approach path and then hunt until every unit is
// dead; the only retreat in the script library is for teams guarding the combat zone. So a wave that met
// a stronger defence trickled into it and died, and the next wave did the same.
//
// Now, once a second, every team of a skirmish AI that is outside its outer perimeter is weighed: its
// strength is the cost of its living ground units times their health, against its highest strength
// since it left home. The enemy it faces is what the AI knows (sees, or ghost buildings) within 350 of
// the team that can hurt it, weighed the same way (garrisons by the people inside). A team that has lost
// RETREAT_LOSS_PERCENT of its strength and faces more than RETREAT_ODDS_PERCENT of what it has left goes
// home (a plain move, so it doesn't stop to fight). Back inside the outer perimeter it guards it and is
// available for recruitment, like the library's own combat-zone retreat: new teams take its units in,
// and the next attack wave launches it again with them.
//
// Not saved with the game: after loading a save, teams that were on their way home are not tracked.
// For A/B tests, ZH2_AB_NO_RETREAT=<slots> (e.g. "2" or "13") leaves those match-runner slots without it.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

class Team;

/// once a second, from zh2UpdateAIKnowledge
void zh2UpdateAIRetreats();
/// forget all teams (new or loaded game)
void zh2ResetAIRetreats();
/// the team is on its way home (AI debug overlay; read-only)
Bool zh2IsTeamRetreating( const Team *team );
