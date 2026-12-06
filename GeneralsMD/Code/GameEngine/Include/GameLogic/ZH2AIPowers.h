// FILE: ZH2AIPowers.h ////////////////////////////////////////////////////////////////////////////
// ZH2: the skirmish AI times its general powers with its attacks (AI roadmap, phase 2: squad tactics).
//
// The skirmish scripts fire a ready power at the most valuable spot the AI knows in the enemy base:
// on Hard when an attack wave launches (so the strike lands minutes before the wave arrives, and
// rarely where it is heading), below Hard as soon as the power is ready.
//
// Now a strike power (A-10, Spectre, Fuel Air Bomb, carpet bombs, Artillery Barrage, Napalm, EMP,
// Anthrax Bomb, Black Market Nuke, Leaflet Drop) that the script asks a skirmish AI to fire is held. Once a
// second, every held power looks at the AI's attacks out of its base (ZH2AIAttacks.h): a wave in
// contact (one of its units fired or was hit in the last CONTACT_FRAMES, or is within SENSE_RANGE of
// an enemy the AI knows) gets the strike, on the spot near its front where the known enemy value
// under the power's radius, minus OWN_WEIGHT times the value of the AI's own and allied units there,
// is highest and at least MIN_STRIKE_VALUE. No such strike within HOLD_FRAMES: the hold ends and the
// script's next request fires it as before. Superweapons, paradrops, scans, mines and sneak attacks
// are left to the scripts. Targets are what the AI knows (no map hack), and it still pays for the power.
//
// Not saved with the game: after loading, a held power waits for the script's next request.
// ZH2_AB_NO_POWER_TIMING=<slots> leaves those match-runner slots without it (1, 2, ...: 0 is the
// observer). ZH2_POWERS_LOG=<file> logs every strike a skirmish AI fires: how, and the known enemy
// value and own value under it.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

struct Coord3D;
class Player;
class SpecialPowerTemplate;

/// SKIRMISH_FIRE_SPECIAL_POWER_AT_MOST_COST: TRUE when the power is held for an attack (don't fire it now)
Bool zh2HoldPowerForAttack( Player *ai, const SpecialPowerTemplate *power );
/// the script is firing `power` at `target` (for the log)
void zh2NoteScriptPowerFired( Player *ai, const SpecialPowerTemplate *power, const Coord3D *target );
/// once a second, from zh2UpdateAIKnowledge
void zh2UpdateAIPowers();
/// forget all held powers (new or loaded game)
void zh2ResetAIPowers();
