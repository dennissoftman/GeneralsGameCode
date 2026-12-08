// ZH2: anti-air realism (see GameLogic/ZH2AntiAir.h). Included at the end of Weapon.cpp.

#include "GameLogic/Locomotor.h"
#include "GameLogic/ZH2AntiAir.h"

static Bool zh2IsGun( const WeaponTemplate *weapon )
{
	return weapon->getProjectileTemplate() == nullptr && weapon->getDamageType() == DAMAGE_SMALL_ARMS
		&& weapon->getLaserName().isEmpty();
}

Real zh2AntiAirFactor( const WeaponTemplate *weapon, const Object *source, const Object *victim, Bool isProjectileDetonation )
{
	if (weapon == nullptr || source == nullptr || victim == nullptr)
		return 1.0f;
	if (!victim->isKindOf(KINDOF_AIRCRAFT) || !victim->isAirborneTarget())
		return 1.0f;
	const AIUpdateInterface *ai = victim->getAI();
	const Locomotor *loco = ai ? ai->getCurLocomotor() : nullptr;
	if (loco == nullptr || loco->getAppearance() != LOCO_THRUST)
		return 1.0f;	// helicopters and the like

	if (!isProjectileDetonation && zh2IsGun(weapon) && !source->isKindOf(KINDOF_STRUCTURE))
	{
		const PhysicsBehavior *physics = victim->getPhysics();
		const Real speed = physics ? physics->getVelocityMagnitude() * (Real)LOGICFRAMES_PER_SECOND : 0.0f;
		Real t = (speed - ZH2_GUN_TRACK_SPEED) / (ZH2_GUN_JET_FULL_SPEED - ZH2_GUN_TRACK_SPEED);
		t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
		const Real hit = 1.0f - (1.0f - ZH2_GUN_HIT_FAST_JET) * t;
		if (hit < 1.0f && GameLogicRandomValueReal(0.0f, 1.0f) >= hit)
			return 0.0f;
		return 1.0f;
	}
	if (isProjectileDetonation && source->isKindOf(KINDOF_INFANTRY))
		return ZH2_INFANTRY_MISSILE_VS_JET;
	return 1.0f;
}

Real zh2AntiAirFactorEstimate( const WeaponTemplate *weapon, const ThingTemplate *attacker, const ThingTemplate *target )
{
	if (weapon == nullptr || attacker == nullptr || target == nullptr)
		return 1.0f;
	if (!target->isKindOf(KINDOF_AIRCRAFT) || target->isKindOf(KINDOF_PRODUCED_AT_HELIPAD))
		return 1.0f;	// not a jet
	if (zh2IsGun(weapon) && !attacker->isKindOf(KINDOF_STRUCTURE))
		return ZH2_GUN_HIT_FAST_JET;
	if (weapon->getProjectileTemplate() != nullptr && attacker->isKindOf(KINDOF_INFANTRY))
		return ZH2_INFANTRY_MISSILE_VS_JET;
	return 1.0f;
}
