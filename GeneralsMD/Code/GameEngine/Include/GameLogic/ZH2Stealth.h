// ZH2: stealth rework. Code in GameLogic/Object/Update/ZH2Stealth.inl (included at the end of StealthUpdate.cpp);
// hooks are tagged "ZH2: stealth".
//
// Retail detection was one global bit (OBJECT_STATUS_DETECTED): when any enemy's detector found a hidden
// unit, every player could see and shoot it, and only detector units could find anything. ZH 2.0:
// - detection is per player (and that player's allies): StealthUpdate keeps, per player, the frame until
//   which that player sees the object, and for buildings a "found for good" mask (a building doesn't move).
//   OBJECT_STATUS_DETECTED now means "at least one player sees through it" (own look, sounds, retaliation).
// - any enemy spots a hidden unit within ZH2_SPOT_UNIT_RANGE of its edge, and a hidden building within
//   ZH2_SPOT_BUILDING_RANGE (ground eyes only; aircraft don't). Detector units keep their own range.
// - a hidden object that fires is seen by the player it shoots at; one that is hit is seen by the attacker.
// - a hidden ground unit nobody sees moves at ZH2_CREEP_SPEED of its speed.
// - per object, StealthUpdate can change that (the Stealth General's objects do):
//   ZH2CreepSpeed (percent), ZH2SpotRange (replaces 60 / 150), ZH2RehideTime (a found building is not
//   found for good: it hides again from a player this long after that player last spotted or hit it).
// - a hidden enemy unit in an area the local player sees is drawn as a faint shimmer (client only).
#pragma once

#include "GameLogic/PartitionManager.h"

class Object;
class Player;
enum StealthLookType CPP_11(: Int);

enum
{
	ZH2_SPOT_INTERVAL = 10,								// frames between close-range spot checks of one hidden object
	ZH2_SPOT_SEEN_FRAMES = 45,						// a spotted unit stays seen this long after the last spot
	ZH2_SHOT_SEEN_FRAMES = 4 * LOGICFRAMES_PER_SECOND,	// a hidden unit that fires is seen by its target this long
};
#define ZH2_SPOT_UNIT_RANGE			60.0f		// from edge to edge
#define ZH2_SPOT_BUILDING_RANGE	150.0f
#define ZH2_CREEP_SPEED					0.7f

// TRUE when 'viewer' sees through obj's stealth (also TRUE when obj isn't hidden at all, or the viewer is an
// observer). viewer null: the retail global answer (OBJECT_STATUS_DETECTED).
Bool zh2StealthDetectedFor(const Object *obj, const Player *viewer);
Bool zh2StealthDetectedFor(const Object *obj, const Object *viewerObj);

// TRUE when obj is stealthed, not disguised and 'viewer' doesn't see through it.
Bool zh2StealthHiddenFrom(const Object *obj, const Player *viewer);

// speed factor for a moving object: ZH2_CREEP_SPEED for a hidden ground unit nobody sees, else 1
Real zh2StealthSpeedFactor(const Object *obj);

// source fired at victim: a hidden source (or the hidden building whose slave it is) is seen by the victim's player
void zh2StealthNoteShot(const Object *source, const Object *victim);

// look of a hidden object to a player that doesn't see through it (shimmer or invisible)
StealthLookType zh2StealthHiddenLook(const Object *obj, const Player *player);

// partition filter: rejects objects that are hidden from 'viewer' (replaces the retail
// PartitionFilterRejectByObjectStatus(STEALTHED, DETECTED|DISGUISED) in target searches)
class PartitionFilterZH2NotHiddenFrom : public PartitionFilter
{
	const Player *m_viewer;
public:
	PartitionFilterZH2NotHiddenFrom(const Player *viewer) : m_viewer(viewer) { }
	virtual Bool allow(Object *objOther) override { return !zh2StealthHiddenFrom(objOther, m_viewer); }
#if defined(RTS_DEBUG)
	virtual const char* debugGetName() override { return "PartitionFilterZH2NotHiddenFrom"; }
#endif
};
