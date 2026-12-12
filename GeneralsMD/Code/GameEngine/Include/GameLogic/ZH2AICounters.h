// FILE: ZH2AICounters.h //////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI builds counters to the army it has seen (AI roadmap phase 2).
//
// The skirmish scripts build attack waves with fixed unit lists ("5th wave tanks": a Microwave, an
// Avenger and 2-4 Paladins), whatever the enemy fields. When a wave is queued, each of its unit slots
// may now give up to half of its units to a better counter:
// - the enemy army is what the AI knows (ZH2AI.h: units seen in the last 2 minutes, buildings seen),
//   combat units and armed buildings only, weighted by cost; with nothing known nothing changes;
// - each unit type gets a score against it from the game data: the enemy cost it destroys per second
//   (default weapon set, its best weapon that can hit each enemy, the enemy armour's damage multiplier,
//   over the enemy's health; up to half less against an enemy that outranges it) times its health,
//   over its cost times the damage per second the enemy deals to it per enemy cost (with a floor, so
//   a unit the enemy can't hurt doesn't score endlessly): cost destroyed per cost lost;
// - a substitute is of the same kind (vehicle, infantry or aircraft), costs 0.5x to 2x the original
//   (another kind: 50% better and 0.25x to 4x; jets only for jets, never transports; the count keeps the cost),
//   is used in one of the AI's own team templates (so the scripts know it), is not a hero or a suicide
//   unit (Terrorist, Bomb Truck: one blast is no damage per second), can be built now, and scores at
//   least 25% better. The best one takes half the slot (rounded down; the
//   optional units go first, so the team's minimum is still met).
// Teams of fewer than 3 units (heroes, hackers, artillery pairs) and teams with a hero are left as
// they are. Skirmish AI only (skirmish and LAN games), deterministic (game logic data only).
//
// ZH2_COUNTERS_LOG=<file> appends every swap with its scores (tests). ZH2_AB_NO_COUNTERS=<slots> turns it
// off for those slots (A/B tests only; in a match-runner game slot 0 is the observer, the AIs are 1, 2, ...).
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

class Player;
class ThingTemplate;
class Team;
class TeamPrototype;
class WorkOrder;

/// AIPlayer::buildSpecificAITeam, once the team's work orders are made: swaps units for counters
void zh2AdaptTeamOrders( Player *player, const TeamPrototype *proto, WorkOrder *&orders );
/// AIPlayer::buildSpecificAITeam, after zh2AdaptTeamOrders: a team with transports its infantry shoots
/// from (Humvee, Battle Bus) gets the best counter infantry to ride in them (optional units, costing up
/// to 2x the transports). ZH2_AB_NO_PASSENGERS=<slots> turns it off (A/B tests).
void zh2AddTransportPassengers( Player *player, const TeamPrototype *proto, WorkOrder *&orders );
/// AIPlayer::checkReadyTeams: the team's idle infantry gets into its shooting transports; TRUE while
/// anyone is getting in (the team waits, at most the usual 60 s)
Bool zh2LoadTeamTransports( Player *player, Team *team );
/// the last swap of a player (for the AI overlay): FALSE if none
Bool zh2AILastCounter( Int playerIndex, const ThingTemplate **from, const ThingTemplate **to, Int *count, UnsignedInt *frame );
/// a new game: forgets the last swaps and the unit stats
void zh2ResetAICounters();
