// ZH2: stealth rework (see GameLogic/ZH2Stealth.h). Included at the end of StealthUpdate.cpp, so the
// rework lives in its own file without a new build source.

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "GameLogic/ZH2Stealth.h"

// ------------------------------------------------------------------------------------------------
void StealthUpdate::zh2Init()
{
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
		m_zh2SeenUntil[i] = 0;
	m_zh2FoundMask = 0;
}

// ------------------------------------------------------------------------------------------------
Bool StealthUpdate::zh2DetectedBy( Int playerIndex ) const
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_detectionExpiresFrame > now)		// retail global reveal (unloading, abilities, scripts)
		return TRUE;
	if (playerIndex < 0 || playerIndex >= MAX_PLAYER_COUNT)
		return FALSE;
	return m_zh2SeenUntil[playerIndex] > now || (m_zh2FoundMask & (1u << playerIndex)) != 0;
}

// ------------------------------------------------------------------------------------------------
Bool StealthUpdate::zh2AnyoneDetects() const
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_detectionExpiresFrame > now || m_zh2FoundMask != 0)
		return TRUE;
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
		if (m_zh2SeenUntil[i] > now)
			return TRUE;
	return FALSE;
}

// ------------------------------------------------------------------------------------------------
// an enemy has found this building (for good, or for now with ZH2RehideTime): own heat overlay
Bool StealthUpdate::zh2FoundByEnemy() const
{
	if (m_zh2FoundMask != 0)
		return TRUE;
	if (getStealthUpdateModuleData()->m_zh2RehideFrames == 0)
		return FALSE;
	const UnsignedInt now = TheGameLogic->getFrame();
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
		if (m_zh2SeenUntil[i] > now)
			return TRUE;
	return FALSE;
}

// ------------------------------------------------------------------------------------------------
Real StealthUpdate::zh2CreepSpeed() const
{
	const Real speed = getStealthUpdateModuleData()->m_zh2CreepSpeed;
	return speed >= 0.0f ? speed : ZH2_CREEP_SPEED;
}

// ------------------------------------------------------------------------------------------------
// The finder's player and its allies see this object: buildings for good, units for 'frames'.
void StealthUpdate::zh2MarkSeenBy( const Player *finder, UnsignedInt frames )
{
	if (finder == nullptr)
		return;
	if (isDisguised())
	{
		markAsDetected(frames);	// a found Bomb Truck loses its disguise for everyone, as in retail
		return;
	}
	Object *self = getObject();
	const UnsignedInt now = TheGameLogic->getFrame();
	const UnsignedInt rehide = getStealthUpdateModuleData()->m_zh2RehideFrames;
	const Bool building = self->isKindOf(KINDOF_STRUCTURE) && rehide == 0;	// found for good
	if (self->isKindOf(KINDOF_STRUCTURE) && frames < rehide)
		frames = rehide;
	const Bool newly = !zh2DetectedBy(finder->getPlayerIndex());
	const Team *finderTeam = finder->getDefaultTeam();
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		const Player *q = ThePlayerList->getNthPlayer(i);
		if (q == nullptr)
			continue;
		if (q != finder)
		{
			const Team *qTeam = q->getDefaultTeam();
			if (qTeam == nullptr || finderTeam == nullptr || finder->getRelationship(qTeam) != ALLIES || q->getRelationship(finderTeam) != ALLIES)
				continue;
		}
		const Int idx = q->getPlayerIndex();
		if (idx < 0 || idx >= MAX_PLAYER_COUNT)
			continue;
		if (building)
			m_zh2FoundMask |= (1u << idx);
		else if (m_zh2SeenUntil[idx] < now + frames)
			m_zh2SeenUntil[idx] = now + frames;
	}
	// retail woke every enemy that could see a revealed unit; now only the finder's units
	if (newly && getStealthUpdateModuleData()->m_orderIdleEnemiesToAttackMeUponReveal)
		const_cast<Player *>(finder)->iterateObjects(setWakeupIfInRange, self);
}

// ------------------------------------------------------------------------------------------------
// Each frame while stealthed: whoever hits us sees us; every ZH2_SPOT_INTERVAL frames enemies close by spot us.
void StealthUpdate::zh2Update()
{
	Object *self = getObject();
	if (!self->testStatus(OBJECT_STATUS_STEALTHED) || self->testStatus(OBJECT_STATUS_DISGUISED) || self->isKindOf(KINDOF_DISGUISER))
		return;
	if (self->isKindOf(KINDOF_MINE) || self->isKindOf(KINDOF_BOOBY_TRAP) || self->isKindOf(KINDOF_DEMOTRAP))
		return;	// mines and charges: detectors (dozers, workers) only, as in retail
	const UnsignedInt now = TheGameLogic->getFrame();

	// hit: the attacker's player sees us (an explosion that hits something gives it away)
	BodyModuleInterface *body = self->getBodyModule();
	const UnsignedInt *stamp = body ? body->getLastDamageTimestamp() : nullptr;
	if (stamp && *stamp != 0xffffffff && *stamp + 1 >= now)
	{
		const DamageInfo *dmg = body->getLastDamageInfo();
		if (dmg && dmg->in.m_damageType != DAMAGE_HEALING && dmg->in.m_sourceID != INVALID_ID)
		{
			Object *src = TheGameLogic->findObjectByID(dmg->in.m_sourceID);
			if (src && src->getControllingPlayer() && src->getRelationship(self) == ENEMIES)
				zh2MarkSeenBy(src->getControllingPlayer(), ZH2_SHOT_SEEN_FRAMES);
		}
	}

	if ((now + self->getID()) % ZH2_SPOT_INTERVAL != 0)
		return;
	if (self->isContained())
		return;	// garrisoned units: detectors only (retail)

	const Bool building = self->isKindOf(KINDOF_STRUCTURE);
	const Bool forGood = building && getStealthUpdateModuleData()->m_zh2RehideFrames == 0;
	const Real ownRange = getStealthUpdateModuleData()->m_zh2SpotRange;
	PartitionFilterRelationship filterTeam(self, PartitionFilterRelationship::ALLOW_ENEMIES);
	PartitionFilterAlive filterAlive;
	PartitionFilterSameMapStatus filterMap(self);
	PartitionFilter *filters[] = { &filterTeam, &filterAlive, &filterMap, nullptr };
	SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange(self,
		ownRange > 0.0f ? ownRange : (building ? ZH2_SPOT_BUILDING_RANGE : ZH2_SPOT_UNIT_RANGE), FROM_BOUNDINGSPHERE_2D, filters);
	MemoryPoolObjectHolder hold(iter);
	for (Object *them = iter->first(); them; them = iter->next())
	{
		if (them->isContained() || them->getVisionRange() <= 0.0f)
			continue;
		if (them->isKindOf(KINDOF_MINE) || them->isKindOf(KINDOF_PROJECTILE) || them->isKindOf(KINDOF_BOOBY_TRAP)
			|| them->isKindOf(KINDOF_DEMOTRAP) || them->isKindOf(KINDOF_INERT) || them->isKindOf(KINDOF_UNATTACKABLE))
			continue;
		if (building && them->isKindOf(KINDOF_AIRCRAFT))
			continue;	// netted buildings: eyes on the ground only
		if (them->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION) || them->getRelationship(self) != ENEMIES)
			continue;
		const Player *p = them->getControllingPlayer();
		if (p == nullptr || !p->isPlayerActive())
			continue;
		if (forGood && zh2DetectedBy(p->getPlayerIndex()))
			continue;	// a building that hides again is spotted again (keeps it found while they stay)
		zh2MarkSeenBy(p, ZH2_SPOT_SEEN_FRAMES);
	}
}

// ------------------------------------------------------------------------------------------------
void StealthUpdate::zh2Xfer( Xfer *xfer )
{
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
		xfer->xferUnsignedInt( &m_zh2SeenUntil[i] );
	xfer->xferUnsignedInt( &m_zh2FoundMask );
}

// ------------------------------------------------------------------------------------------------
Bool zh2StealthDetectedFor( const Object *obj, const Player *viewer )
{
	if (viewer == nullptr)
		return obj->testStatus(OBJECT_STATUS_DETECTED);
	if (!viewer->isPlayerActive())
		return TRUE;	// observers see everything
	const Int idx = viewer->getPlayerIndex();
	const StealthUpdate *stealth = obj->getStealth();
	if (stealth && stealth->zh2DetectedBy(idx))
		return TRUE;
	// slaves of a hidden building (Stinger Site soldiers) are found with it
	if (!obj->isKindOf(KINDOF_STRUCTURE) && obj->getProducerID() != INVALID_ID)
	{
		const Object *slaver = TheGameLogic->findObjectByID(obj->getProducerID());
		if (slaver && slaver->isKindOf(KINDOF_SPAWNS_ARE_THE_WEAPONS) && slaver->getStealth() && slaver->getStealth()->zh2DetectedBy(idx))
			return TRUE;
	}
	if (stealth == nullptr)
		return obj->testStatus(OBJECT_STATUS_DETECTED);
	return FALSE;
}

Bool zh2StealthDetectedFor( const Object *obj, const Object *viewerObj )
{
	return zh2StealthDetectedFor(obj, viewerObj ? viewerObj->getControllingPlayer() : nullptr);
}

// ------------------------------------------------------------------------------------------------
Bool zh2StealthHiddenFrom( const Object *obj, const Player *viewer )
{
	return obj->testStatus(OBJECT_STATUS_STEALTHED) && !obj->testStatus(OBJECT_STATUS_DISGUISED)
		&& !zh2StealthDetectedFor(obj, viewer);
}

// ------------------------------------------------------------------------------------------------
Real zh2StealthSpeedFactor( const Object *obj )
{
	if (!obj->testStatus(OBJECT_STATUS_STEALTHED) || obj->testStatus(OBJECT_STATUS_DETECTED) || obj->testStatus(OBJECT_STATUS_DISGUISED))
		return 1.0f;
	if (obj->isKindOf(KINDOF_STRUCTURE) || obj->isKindOf(KINDOF_AIRCRAFT) || obj->isKindOf(KINDOF_PROJECTILE) || obj->isKindOf(KINDOF_MINE))
		return 1.0f;
	const StealthUpdate *stealth = obj->getStealth();
	return stealth ? stealth->zh2CreepSpeed() : ZH2_CREEP_SPEED;
}

// ------------------------------------------------------------------------------------------------
static void zh2RevealShooter( const Object *obj, const Player *victimPlayer )
{
	StealthUpdate *stealth = obj->getStealth();
	if (stealth && obj->testStatus(OBJECT_STATUS_STEALTHED) && !obj->testStatus(OBJECT_STATUS_DISGUISED))
		stealth->zh2MarkSeenBy(victimPlayer, ZH2_SHOT_SEEN_FRAMES);
}

void zh2StealthNoteShot( const Object *source, const Object *victim )
{
	if (source == nullptr || victim == nullptr)
		return;
	const Player *victimPlayer = victim->getControllingPlayer();
	if (victimPlayer == nullptr || !victimPlayer->isPlayerActive() || source->getRelationship(victim) != ENEMIES)
		return;
	zh2RevealShooter(source, victimPlayer);
	if (source->getProducerID() != INVALID_ID)
	{
		const Object *slaver = TheGameLogic->findObjectByID(source->getProducerID());
		if (slaver && slaver->isKindOf(KINDOF_SPAWNS_ARE_THE_WEAPONS))
			zh2RevealShooter(slaver, victimPlayer);
	}
}

// ------------------------------------------------------------------------------------------------
// Look of a hidden object to a player that doesn't see through it: a unit in an area the player sees
// shimmers faintly (client only: not targetable, not on the radar); buildings, mines and the rest vanish.
StealthLookType zh2StealthHiddenLook( const Object *obj, const Player *player )
{
	if (obj->isKindOf(KINDOF_STRUCTURE) || obj->isKindOf(KINDOF_MINE) || obj->isKindOf(KINDOF_BOOBY_TRAP) || obj->isKindOf(KINDOF_DEMOTRAP))
		return STEALTHLOOK_INVISIBLE;
	if (player == nullptr || obj->getShroudedStatus(player->getPlayerIndex()) != OBJECTSHROUD_CLEAR)
		return STEALTHLOOK_INVISIBLE;
	return STEALTHLOOK_ZH2_SHIMMER;
}
