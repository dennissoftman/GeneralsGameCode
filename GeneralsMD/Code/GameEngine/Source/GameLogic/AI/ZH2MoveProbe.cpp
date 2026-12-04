// FILE: ZH2MoveProbe.cpp /////////////////////////////////////////////////////////////////////////
// ZH2: test tools for attack-move stalls. See ZH2MoveProbe.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2MoveProbe.h"

#include <map>

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/ThingTemplate.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIStateMachine.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/ZH2AI.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"

namespace
{
	enum { SAMPLE_FRAMES = LOGICFRAMES_PER_SECOND / 2, MIN_MOVE = 3, MIN_STALL_FRAMES = LOGICFRAMES_PER_SECOND };

	struct Track
	{
		Coord3D samplePos;
		UnsignedInt sampleFrame;
		UnsignedInt lastCall;
		UnsignedInt stallStart;		///< 0: not stalled
		std::map<AsciiString, Int> reasons;
		std::map<AsciiString, Int> shooters;
		std::map<AsciiString, Int> targets;
		Real goalDist;
	};
	std::map<ObjectID, Track> s_tracks;
	Int s_on = -1;

	const char *logPath()
	{
		return getenv( "ZH2_STALL_LOG" );
	}

	void closeEpisode( ObjectID id, Track& t, UnsignedInt endFrame )
	{
		if (t.stallStart != 0 && endFrame - t.stallStart >= MIN_STALL_FRAMES)
		{
			if (FILE *f = fopen( logPath(), "ab" ))
			{
				const Object *obj = TheGameLogic->findObjectByID( id );
				fprintf( f, "frame %u obj %u %s stalled %.1fs goal %.0f |", t.stallStart, (UnsignedInt)id,
					obj ? obj->getTemplate()->getName().str() : "(dead)", (endFrame - t.stallStart) / (Real)LOGICFRAMES_PER_SECOND, t.goalDist );
				for (std::map<AsciiString, Int>::const_iterator it = t.reasons.begin(); it != t.reasons.end(); ++it)
					fprintf( f, " %s:%d", it->first.str(), it->second );
				fprintf( f, " | target" );
				for (std::map<AsciiString, Int>::const_iterator it = t.targets.begin(); it != t.targets.end(); ++it)
					fprintf( f, " %s:%d", it->first.str(), it->second );
				fprintf( f, " | shot by" );
				for (std::map<AsciiString, Int>::const_iterator it = t.shooters.begin(); it != t.shooters.end(); ++it)
					fprintf( f, " %s:%d", it->first.str(), it->second );
				fprintf( f, "\n" );
				fclose( f );
			}
		}
		t.stallStart = 0;
		t.reasons.clear();
		t.shooters.clear();
		t.targets.clear();
	}

	UnsignedInt lastShot( const Object *obj )
	{
		UnsignedInt last = 0;
		for (Int i = 0; i < WEAPONSLOT_COUNT; ++i)
		{
			const Weapon *w = obj->getWeaponInWeaponSlot( (WeaponSlotType)i );
			if (w && w->getLastShotFrame() > last)
				last = w->getLastShotFrame();
		}
		return last;
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2StallProbeOn()
{
	if (s_on < 0)
		s_on = logPath() != nullptr ? 1 : 0;
	return s_on == 1;
}

//-------------------------------------------------------------------------------------------------
void zh2NoteAttackMove( Object *owner, Int subState, const Object *target, Bool sleeping, const Coord3D *goal )
{
	if (owner->isKindOf( KINDOF_AIRCRAFT ) || owner->isKindOf( KINDOF_INFANTRY ))
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	Track& t = s_tracks[owner->getID()];
	if (t.lastCall == 0 || now - t.lastCall > SAMPLE_FRAMES)
	{
		// new, or it was doing something else in between
		closeEpisode( owner->getID(), t, t.lastCall );
		t.samplePos = *owner->getPosition();
		t.sampleFrame = now;
	}
	t.lastCall = now;
	if (now - t.sampleFrame < SAMPLE_FRAMES)
		return;

	const Real dx = owner->getPosition()->x - t.samplePos.x, dy = owner->getPosition()->y - t.samplePos.y;
	const Bool moved = dx * dx + dy * dy >= MIN_MOVE * MIN_MOVE;
	const Bool fired = lastShot( owner ) + SAMPLE_FRAMES >= now && lastShot( owner ) != 0;
	t.samplePos = *owner->getPosition();
	t.sampleFrame = now;
	if (moved || fired)
	{
		closeEpisode( owner->getID(), t, now );
		return;
	}

	if (t.stallStart == 0)
		t.stallStart = now - SAMPLE_FRAMES;
	if (goal)
	{
		const Real gx = goal->x - owner->getPosition()->x, gy = goal->y - owner->getPosition()->y;
		t.goalDist = sqrtf( gx * gx + gy * gy );
	}

	AIUpdateInterface *ai = owner->getAI();
	AsciiString reason;
	if (subState == AI_ATTACK_OBJECT && target)
	{
		Bool inRange = FALSE;
		for (Int i = 0; i < WEAPONSLOT_COUNT; ++i)
		{
			const Weapon *w = owner->getWeaponInWeaponSlot( (WeaponSlotType)i );
			if (w && w->isWithinAttackRange( owner, target ))
				inRange = TRUE;
		}
		const Weapon *cur = owner->getCurrentWeapon();
		const Bool reloading = cur && cur->getPossibleNextShotFrame() > now;
		reason.format( "attack-%s%s%s%s", inRange ? (reloading ? "inRange-reload" : "inRange-ready") : "outOfRange",
			target->isKindOf( KINDOF_AIRCRAFT ) ? "-air" : "", ai && ai->isWaitingForPath() ? "-waitPath" : "",
			target->isKindOf( KINDOF_STRUCTURE ) ? "-bldg" : "" );
	}
	else if (subState == AI_ATTACK_OBJECT)
		reason = "attack-noTarget";
	else if (sleeping)
		reason.format( "retrySleep%s", ai && ai->getPath() == nullptr ? "-noPath" : "" );
	else if (ai && ai->isWaitingForPath())
		reason = "waitPath";
	else if (ai && ai->getPath() == nullptr)
		reason = "noPath";
	else if (ai && ai->isBlockedAndStuck())
		reason = "blockedStuck";
	else if (ai && ai->getNumFramesBlocked() > 0)
		reason = "blocked";
	else if (ai && ai->zh2GetQueueForPathFrame() > now)
		reason = "pathQueued";
	else
		reason.format( "idle-sub%d-speed%.0f", subState, ai ? ai->getCurLocomotorSpeed() : -1.0f );
	t.reasons[reason] += 1;
	if (target)
		t.targets[target->getTemplate()->getName()] += 1;
	if (reason.startsWith( "blocked" ) || reason.startsWith( "idle" ))
	{
		// what stands next to it: the two closest objects, whose they are and whether they move
		SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( owner, 30.0f, FROM_BOUNDINGSPHERE_2D, nullptr, ITER_SORTED_NEAR_TO_FAR );
		MemoryPoolObjectHolder hold( iter );
		Int n = 0;
		for (Object *o = iter->first(); o && n < 2; o = iter->next())
		{
			if (o == owner || o->isKindOf( KINDOF_PROJECTILE ) || o->isEffectivelyDead())
				continue;
			const AIUpdateInterface *oai = o->getAI();
			AsciiString who;
			who.format( "near:%s(%s,%s,st%d)", o->getTemplate()->getName().str(),
				owner->getRelationship( o ) == ALLIES ? "ally" : (owner->getRelationship( o ) == ENEMIES ? "enemy" : "neutral"),
				oai ? (oai->isMoving() ? "moving" : "still") : "noAI", oai ? (Int)const_cast<AIUpdateInterface *>( oai )->getCurrentStateID() : -1 );
			t.targets[who] += 1;
			++n;
		}
		AsciiString where;
		where.format( "at:%.0f,%.0f", owner->getPosition()->x, owner->getPosition()->y );
		t.targets[where] += 1;
	}

	BodyModuleInterface *body = owner->getBodyModule();
	const UnsignedInt *stamp = body ? body->getLastDamageTimestamp() : nullptr;
	const DamageInfo *dmg = body ? body->getLastDamageInfo() : nullptr;
	if (stamp && dmg && *stamp + SAMPLE_FRAMES >= now && dmg->in.m_sourceID != INVALID_ID)
	{
		const Object *src = TheGameLogic->findObjectByID( dmg->in.m_sourceID );
		if (src && !src->isEffectivelyDead() && owner->getRelationship( src ) == ENEMIES)
		{
			const CanAttackResult r = owner->getAbleToAttackSpecificObject( ATTACK_NEW_TARGET, src, CMD_FROM_AI );
			AsciiString who;
			who.format( "%s(%s)", src->getTemplate()->getName().str(),
				r == ATTACKRESULT_POSSIBLE ? "canHit" : (r == ATTACKRESULT_POSSIBLE_AFTER_MOVING ? "canHitAfterMoving" : "cannotHit") );
			t.shooters[who] += 1;
		}
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2TestAttackMoveInsteadOfHunt( Player *ai, Coord3D *goal )
{
	const char *slots = getenv( "ZH2_TEST_ATTACK_MOVE" );
	if (slots == nullptr || ai == nullptr || !ai->isSkirmishAIPlayer())
		return FALSE;
	const Int slot = ThePlayerList->getSlotIndex( ai->getPlayerIndex() );
	if (slot < 0 || slot > 9 || strchr( slots, '0' + slot ) == nullptr)
		return FALSE;
	Player *enemy = TheScriptEngine->getSkirmishEnemyPlayer();
	if (enemy == nullptr || !zh2GetStartPosition( enemy, goal ))
		return FALSE;
	// its units follow a human player's rules from now on: they don't chase targets they picked
	// themselves, and they only pick targets they can see (the AI scripts keep running)
	if (getenv( "ZH2_TEST_AS_HUMAN" ) && ai->getPlayerType() != PLAYER_HUMAN)
		ai->zh2TestActAsHuman();
	return TRUE;
}
