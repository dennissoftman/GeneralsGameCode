// ZH2: anti-air realism. Code in GameLogic/Object/ZH2AntiAir.inl (included at the end of Weapon.cpp); hooks
// are tagged "ZH2: anti-air".
//
// Retail guns (Quad Cannon, Gattling Tank, Overlord and Helix gattlings, minigunners) did 120% damage to jets:
// a fully upgraded Quad Cannon downed a Raptor in about a second. Now guns can't track fast jets: a gun burst
// at a fixed-wing aircraft (thrust locomotor) hits with ZH2_GUN_HIT_FAST_JET chance at full speed, rising to
// 100% at ZH2_GUN_TRACK_SPEED or slower (landing, taking off). Helicopters, laser weapons (Avenger) and gun
// buildings (the Gattling Cannon, a radar-directed fixed defence) are unchanged. Missiles fired by infantry
// (Stinger Soldiers, so Stinger Sites too; Tank Hunters; Missile Defenders) do ZH2_INFANTRY_MISSILE_VS_JET
// damage to jets.
#pragma once

class Object;
class WeaponTemplate;
class ThingTemplate;

#define ZH2_GUN_HIT_FAST_JET			0.25f
#define ZH2_GUN_TRACK_SPEED				60.0f		// dist/sec: at or below this, guns hit every time
#define ZH2_GUN_JET_FULL_SPEED		120.0f		// dist/sec: at or above this, ZH2_GUN_HIT_FAST_JET
#define ZH2_INFANTRY_MISSILE_VS_JET	1.25f

// Damage factor for this weapon's hit on victim: 0 = the burst missed, else a multiplier. Logic only
// (uses the logic random numbers).
Real zh2AntiAirFactor(const WeaponTemplate *weapon, const Object *source, const Object *victim, Bool isProjectileDetonation);

// The same rule for the skirmish AI's counter scoring (templates, no randomness): average factor of
// weapon fired by attacker against target.
Real zh2AntiAirFactorEstimate(const WeaponTemplate *weapon, const ThingTemplate *attacker, const ThingTemplate *target);
