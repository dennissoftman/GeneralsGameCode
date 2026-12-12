/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: AI fairness helpers. See ZH2/FORK_GUIDELINES.md and ZH2_AI_Roadmap.md.
**
**	The skirmish script library (Data\Scripts\SkirmishScripts.scb) hands the AI money:
**	- "AI Bonus Early/Mid/Late/Really Late" on Hard: 10k/10k/15k/20k gifts on the escalation counter.
**	  Pure gifts with nothing tied to them: blocked.
**	- per superweapon, palace, drop zone, expansion, ...: 1k-7k given right before the script orders
**	  that building. Blocking these stalls the AI: the build order then fails and the script's
**	  "allow build" flag never comes back, so the AI stops building anything. They become loans
**	  instead: the AI gets the money now and repays it from its next income.
**	- "Give AI money to cover bug": refunds the starting dozer/collector the AI pays for and the
**	  human gets free. Fair, kept.
**	Campaign and challenge maps are scripted on purpose and keep their economy.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2AI.h"
#include "GameLogic/ZH2AIPrereqs.h"
#include "GameLogic/ZH2AIDefense.h"
#include "GameLogic/ZH2MapAnalysis.h"
#include "GameLogic/ZH2AIAttacks.h"
#include "GameLogic/ZH2AICounters.h"
#include "GameLogic/ZH2AIRetreat.h"

#include "Common/Money.h"
#include "Common/Player.h"
#include "GameClient/CampaignManager.h"
#include "GameLogic/Scripts.h"
#include "GameLogic/AI.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/WeaponSet.h"
#include "GameLogic/ZH2Movement.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/DozerAIUpdate.h"
#include "GameLogic/AIStateMachine.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"
#include "Common/PlayerList.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "Common/ThingFactory.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/AIPathfind.h"
#include "Common/ActionManager.h"
#include "Common/BuildAssistant.h"
#include "Common/Upgrade.h"
#include "GameClient/ControlBar.h"
#include "GameLogic/Module/SpecialAbilityUpdate.h"
#include "GameLogic/ZH2Stealth.h"
#include "GameLogic/ZH2AIStealth.h"

static const Script *s_executingScript = nullptr;
static UnsignedInt s_aiDebt[MAX_PLAYER_COUNT];
static Bool s_payingLoan = FALSE;

const Script *zh2GetExecutingScript()
{
	return s_executingScript;
}

void zh2SetExecutingScript( const Script *script )
{
	s_executingScript = script;
}

void zh2ResetAIDebts()
{
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
		s_aiDebt[i] = 0;
}

ZH2MoneyGrant zh2ClassifyScriptMoneyGrant( Player *player, Int money )
{
	if (money <= 0 || player == nullptr || !player->isSkirmishAIPlayer())
		return ZH2_GRANT_ALLOW;
	if (TheGameLogic->getGameMode() == GAME_SINGLE_PLAYER)
		return ZH2_GRANT_ALLOW;	// campaign and Generals' Challenge / Spec Ops maps keep their scripted economy
	const Script *script = s_executingScript;
	const char *name = script ? script->getName().str() : "";
	if (strstr(name, "money to cover bug") != nullptr)
		return ZH2_GRANT_ALLOW;
	if (strstr(name, "AI Bonus") != nullptr)
	{
		DEBUG_LOG(("ZH2 AI money: blocked gift of $%d from script '%s'", money, name));
		return ZH2_GRANT_BLOCK;
	}
	DEBUG_LOG(("ZH2 AI money: $%d from script '%s' becomes a loan", money, name));
	return ZH2_GRANT_LOAN;
}

void zh2DepositLoan( Player *player, Money *money, Int amount )
{
	if (player == nullptr || money == nullptr || amount <= 0)
		return;
	// the loan itself must not go to older debt, or the AI still can't pay for the building
	s_payingLoan = TRUE;
	money->deposit((UnsignedInt)amount, FALSE, FALSE);
	s_payingLoan = FALSE;
	const Int index = player->getPlayerIndex();
	if (index >= 0 && index < MAX_PLAYER_COUNT)
		s_aiDebt[index] += (UnsignedInt)amount;
}

UnsignedInt zh2GetAIDebt( Int playerIndex )
{
	return (playerIndex >= 0 && playerIndex < MAX_PLAYER_COUNT) ? s_aiDebt[playerIndex] : 0;
}

UnsignedInt zh2RepayAIDebt( Int playerIndex, UnsignedInt amount )
{
	if (s_payingLoan || playerIndex < 0 || playerIndex >= MAX_PLAYER_COUNT || s_aiDebt[playerIndex] == 0)
		return amount;
	// half of each income goes to the debt: repaying all of it left an AI that had just been lent the money
	// for an expansion with no income for minutes, right when it had to save up for the building
	const UnsignedInt share = (amount + 1) / 2;
	const UnsignedInt repay = (share < s_aiDebt[playerIndex]) ? share : s_aiDebt[playerIndex];
	s_aiDebt[playerIndex] -= repay;
	return amount - repay;
}

//-------------------------------------------------------------------------------------------------
// ZH2: auto-targeting. See ZH2AI.h.
//-------------------------------------------------------------------------------------------------
Bool zh2SmartTargeting()
{
	return zh2SmoothMovement();	// every game, multiplayer included
}

enum ZH2TargetTier
{
	ZH2_TARGET_DISABLED = 0,
	ZH2_TARGET_HARMLESS = 1,
	ZH2_TARGET_THREAT = 2
};

static Bool zh2CanHit( const Object *shooter, const Object *victim )
{
	if (!shooter->isAbleToAttack())
		return FALSE;
	const CanAttackResult r = shooter->getAbleToAttackSpecificObject( ATTACK_NEW_TARGET, victim, CMD_FROM_AI );
	return r == ATTACKRESULT_POSSIBLE || r == ATTACKRESULT_POSSIBLE_AFTER_MOVING;
}

static ZH2TargetTier zh2TargetTier( const Object *me, const Object *enemy )
{
	if (enemy->isDisabled())
		return ZH2_TARGET_DISABLED;
	if (zh2CanHit( enemy, me ))
		return ZH2_TARGET_THREAT;

	// garrisons and fire ports: the building or vehicle is unarmed, the people inside shoot
	const ContainModuleInterface *contain = enemy->getContain();
	if (contain && contain->getContainCount() > 0 && contain->isPassengerAllowedToFire())
	{
		const ContainedItemsList *items = contain->getContainedItemsList();
		if (items)
		{
			for (ContainedItemsList::const_iterator it = items->begin(); it != items->end(); ++it)
			{
				if (*it && !(*it)->isDisabled() && zh2CanHit( *it, me ))
					return ZH2_TARGET_THREAT;
			}
		}
	}
	return ZH2_TARGET_HARMLESS;
}

Bool zh2CanThreaten( const Object *enemy, const Object *me )
{
	return zh2TargetTier( me, enemy ) == ZH2_TARGET_THREAT;
}

// The best tier wins (threats, then harmless, then disabled). Within it, focus fire: the most
// wounded enemy we can shoot without moving (lowest health fraction, nearest on a tie), so units
// finish off what is already hurt; with none wounded in weapon range, the closest.
static Object *zh2PickBest( const Object *me, SimpleObjectIterator *iter )
{
	MemoryPoolObjectHolder holder( iter );

	enum { TIERS = ZH2_TARGET_THREAT + 1 };
	Object *closest[TIERS] = { nullptr, nullptr, nullptr };
	Object *wounded[TIERS] = { nullptr, nullptr, nullptr };
	Real woundedFraction[TIERS] = { 1.0f, 1.0f, 1.0f };
	const Real reach = me->getLargestWeaponRange();
	const Real reachSqr = reach * reach;
	for (Object *enemy = iter->first(); enemy; enemy = iter->next())
	{
		const Int tier = zh2TargetTier( me, enemy );
		if (closest[tier] == nullptr)	// near to far: the first of each tier is its closest
			closest[tier] = enemy;
		const BodyModuleInterface *body = enemy->getBodyModule();
		if (body == nullptr || body->getMaxHealth() <= 0)
			continue;
		const Real fraction = body->getHealth() / body->getMaxHealth();
		if (fraction >= woundedFraction[tier] - 0.01f)	// near to far: keep the nearer on a tie
			continue;
		if (ThePartitionManager->getDistanceSquared( me, enemy, FROM_BOUNDINGSPHERE_2D ) > reachSqr)
			continue;
		wounded[tier] = enemy;
		woundedFraction[tier] = fraction;
	}
	for (Int tier = TIERS - 1; tier >= 0; --tier)
	{
		if (closest[tier] != nullptr)
			return wounded[tier] != nullptr ? wounded[tier] : closest[tier];
	}
	return nullptr;
}

Object *zh2FindBestEnemy( const Object *me, Real range, PartitionFilter **filters )
{
	return zh2PickBest( me, ThePartitionManager->iterateObjectsInRange( me, range, FROM_BOUNDINGSPHERE_2D, filters, ITER_SORTED_NEAR_TO_FAR ) );
}

Object *zh2FindBestEnemyIn( const Object *me, SimpleObjectIterator *nearToFar )
{
	return zh2PickBest( me, nearToFar );
}

Object *zh2FindBestGuardTarget( const Object *me, const Coord3D *guardPos, Real range, PartitionFilter **filters )
{
	return zh2PickBest( me, ThePartitionManager->iterateObjectsInRange( guardPos, range, FROM_CENTER_2D, filters, ITER_SORTED_NEAR_TO_FAR ) );
}

//-------------------------------------------------------------------------------------------------
Bool zh2IsDirectAttackState( Int stateID )
{
	return stateID == AI_ATTACK_OBJECT || stateID == AI_FORCE_ATTACK_OBJECT || stateID == AI_ATTACK_AND_FOLLOW_OBJECT;
}

enum { ZH2_RETARGET_INTERVAL = LOGICFRAMES_PER_SECOND / 2, ZH2_ATTACKER_MEMORY = 2 * LOGICFRAMES_PER_SECOND };

// An enemy that hit us in the last 2 seconds, that we can hurt and that can hurt us. It may be out of
// our weapon range (a TOW Humvee outranges a tank): then the attack moves us to it.
static Object *zh2RecentAttacker( Object *me, Real visionRange )
{
	BodyModuleInterface *body = me->getBodyModule();
	if (body == nullptr)
		return nullptr;
	const UnsignedInt *stamp = body->getLastDamageTimestamp();
	const DamageInfo *dmg = body->getLastDamageInfo();
	if (stamp == nullptr || dmg == nullptr || dmg->in.m_sourceID == INVALID_ID || dmg->in.m_damageType == DAMAGE_HEALING)
		return nullptr;
	if (TheGameLogic->getFrame() > *stamp + ZH2_ATTACKER_MEMORY)
		return nullptr;
	Object *attacker = TheGameLogic->findObjectByID( dmg->in.m_sourceID );
	if (attacker == nullptr || attacker->isEffectivelyDead() || me->getRelationship( attacker ) != ENEMIES)
		return nullptr;
	if (zh2StealthHiddenFrom( attacker, me->getControllingPlayer() )) // stealth: per player
		return nullptr;
	// not across the map (superweapons, artillery far behind the lines)
	const Real maxDist = 2.0f * visionRange;
	if (ThePartitionManager->getDistanceSquared( me, attacker, FROM_BOUNDINGSPHERE_2D ) > maxDist * maxDist)
		return nullptr;
	if (!zh2CanHit( me, attacker ) || zh2TargetTier( me, attacker ) != ZH2_TARGET_THREAT)
		return nullptr;
	return attacker;
}

Object *zh2FindRetarget( Object *me, Object *victim, Bool ownTarget )
{
	if (!zh2SmartTargeting() || victim == nullptr)
		return nullptr;
	// spread the checks over frames by object id
	if ((TheGameLogic->getFrame() + me->getID()) % ZH2_RETARGET_INTERVAL != 0)
		return nullptr;
	AIUpdateInterface *ai = me->getAI();
	if (ai == nullptr)
		return nullptr;
	if (!ownTarget && ai->getLastCommandSource() != CMD_FROM_AI)
		return nullptr;	// the player or a script chose this target
	if (me->isCurWeaponLocked() || me->testStatus( OBJECT_STATUS_IS_USING_ABILITY ))
		return nullptr;
	const AttackPriorityInfo *info = ai->getAttackInfo();
	if (info != nullptr && info != TheScriptEngine->getDefaultAttackInfo())
		return nullptr;	// a mission's attack priority list decides
	if (zh2TargetTier( me, victim ) == ZH2_TARGET_THREAT)
		return nullptr;

	// only enemies we can shoot from here: switching must not send the unit chasing across the map
	UnsignedInt flags = AI::CAN_ATTACK | AI::WITHIN_ATTACK_RANGE;
	if (TheAI->getAiData()->m_attackUsesLineOfSight && me->isKindOf( KINDOF_ATTACK_NEEDS_LINE_OF_SIGHT ))
		flags |= AI::CAN_SEE;
	if (me->getControllingPlayer() && me->getControllingPlayer()->getPlayerType() == PLAYER_HUMAN)
		flags |= AI::UNFOGGED;
	const Real range = TheAI->getAdjustedVisionRangeForObject( me, AI_VISIONFACTOR_OWNERTYPE | AI_VISIONFACTOR_MOOD );
	if (range <= 0.0f)
		return nullptr;
	Object *threat = TheAI->findClosestEnemy( me, range, flags, nullptr );
	if (threat == nullptr || threat == victim || zh2TargetTier( me, threat ) != ZH2_TARGET_THREAT)
		threat = zh2RecentAttacker( me, range );	// nothing in range: whoever is shooting us from further out
	return threat != victim ? threat : nullptr;
}

//-------------------------------------------------------------------------------------------------
Object *zh2KeepHuntThreat( Object *me, Object *current, Object *victim )
{
	if (!zh2SmartTargeting() || current == nullptr || current == victim || current->isEffectivelyDead())
		return victim;
	if (me->getRelationship( current ) != ENEMIES)
		return victim;	// a crate, or the victim changed sides
	AIUpdateInterface *ai = me->getAI();
	const AttackPriorityInfo *info = ai ? ai->getAttackInfo() : nullptr;
	if (info != nullptr && info != TheScriptEngine->getDefaultAttackInfo())
		return victim;	// a mission's attack priority list decides
	if (!zh2CanHit( me, current ) || zh2TargetTier( me, current ) != ZH2_TARGET_THREAT)
		return victim;
	const Real range = TheAI->getAdjustedVisionRangeForObject( me, AI_VISIONFACTOR_OWNERTYPE | AI_VISIONFACTOR_MOOD );
	if (zh2RecentAttacker( me, range ) == current)
		return current;
	for (Int i = 0; i < WEAPONSLOT_COUNT; ++i)
	{
		const Weapon *w = me->getWeaponInWeaponSlot( (WeaponSlotType)i );
		if (w && w->isWithinAttackRange( me, current ))
			return current;
	}
	return victim;
}

//-------------------------------------------------------------------------------------------------
Bool zh2AttackMoveMayTarget( const Object *me, const Object *other )
{
	if (!zh2SmartTargeting())
		return FALSE;
	if (!other->testScriptStatusBit( OBJECT_STATUS_SCRIPT_TARGETABLE ))
		return FALSE;
	if (me->getRelationship( other ) == ALLIES)
		return FALSE;
	const AIUpdateInterface *ai = me->getAI();
	return ai && ai->getCurrentStateID() == AI_ATTACK_MOVE_TO;
}

//-------------------------------------------------------------------------------------------------
Bool zh2KeepWorkingThroughCutscene( const Object *obj )
{
	if (!zh2SmartTargeting())
		return FALSE;
	const AIUpdateInterface *ai = obj->getAI();
	if (ai == nullptr)
		return FALSE;
	if (obj->testStatus( OBJECT_STATUS_IS_USING_ABILITY ))
		return TRUE;
	const DozerAIInterface *dozer = ai->getDozerAIInterface();
	if (dozer && dozer->getCurrentTask() != DOZER_TASK_INVALID)
		return TRUE;	// building, repairing, clearing mines (also on the way there)
	return !ai->isMoving();	// hacking, firing in place, garrisoned, idle: nothing to stop
}

//-------------------------------------------------------------------------------------------------
// ZH2: the skirmish AI only knows what it has seen. See ZH2AI.h.
//-------------------------------------------------------------------------------------------------
typedef std::map<ObjectID, UnsignedInt> ZH2SightingMap;
// enemy unit -> last frame seen, per AI player. Allocated on first use: a static std::map would
// allocate before the engine's memory manager exists.
static ZH2SightingMap *s_sightings[MAX_PLAYER_COUNT];

enum
{
	ZH2_AI_LOOK_INTERVAL = LOGICFRAMES_PER_SECOND / 2,
	ZH2_AI_MEMORY_FRAMES = 120 * LOGICFRAMES_PER_SECOND
};

static Bool zh2FairKnowledgeGame()
{
	if (!zh2SmartTargeting())
		return FALSE;
	// Campaign and challenge maps (GAME_SINGLE_PLAYER) are scripted. The game mode is the same on every
	// machine; TheCampaignManager can keep a campaign from an earlier single-player game.
	return TheGameLogic->getGameMode() != GAME_SINGLE_PLAYER;
}

Bool zh2AIUsesFairKnowledge( Player *observer, const Player *other )
{
	if (observer == nullptr || other == nullptr || observer == other)
		return FALSE;
	if (!observer->isSkirmishAIPlayer() || !zh2FairKnowledgeGame())
		return FALSE;
	const Team *team = other->getDefaultTeam();
	return team != nullptr && observer->getRelationship(team) == ENEMIES;
}

/// garrisoned and transported units are where their building or transport is
static const Object *zh2Outermost( const Object *obj )
{
	for (const Object *c = obj->getContainedBy(); c != nullptr; c = c->getContainedBy())
		obj = c;
	return obj;
}

static Bool zh2SeesObject( Int playerIndex, const Object *where )
{
	const ObjectShroudStatus s = where->getShroudedStatus(playerIndex);
	if (s != OBJECTSHROUD_CLEAR && s != OBJECTSHROUD_PARTIAL_CLEAR)
		return FALSE;
	// stealthed and not detected: in plain sight, but invisible
	return !zh2StealthHiddenFrom(where, ThePlayerList->getNthPlayer(playerIndex)); // stealth: per player
}

Bool zh2AIKnowsObjectNow( Player *observer, const Object *obj )
{
	const Object *where = zh2Outermost(obj);
	const Int index = observer->getPlayerIndex();
	if (zh2SeesObject(index, where))
		return TRUE;
	// the engine fogs (instead of shrouding) only buildings this player saw before: the ghost buildings
	return where->getShroudedStatus(index) == OBJECTSHROUD_FOGGED;
}

Bool zh2AIRemembersObject( Player *observer, const Object *obj )
{
	if (zh2AIKnowsObjectNow(observer, obj))
		return TRUE;
	if (obj->isKindOf(KINDOF_FS_SUPERWEAPON))
		return TRUE;	// every player sees all superweapon countdowns on screen
	const Int index = observer->getPlayerIndex();
	if (index < 0 || index >= MAX_PLAYER_COUNT || s_sightings[index] == nullptr)
		return FALSE;
	ZH2SightingMap::const_iterator it = s_sightings[index]->find(obj->getID());
	return it != s_sightings[index]->end() && TheGameLogic->getFrame() - it->second <= ZH2_AI_MEMORY_FRAMES;
}

//-------------------------------------------------------------------------------------------------
// ZH2: skirmish AI infantry captures undefended enemy buildings instead of shooting them. See ZH2AI.h.
//-------------------------------------------------------------------------------------------------
typedef std::map<ObjectID, ObjectID> ZH2CaptureMap;
// capturer -> building, and buildings taken from an enemy -> frame. Allocated on first use, like s_sightings.
static ZH2CaptureMap *s_captures;
static ZH2SightingMap *s_capturedBuildings;

enum { ZH2_CAPTURE_SAFE_RADIUS = 300 };

static const CommandButton *zh2CaptureButton( const Object *obj )
{
	if (TheControlBar == nullptr)
		return nullptr;
	const CommandSet *set = TheControlBar->findCommandSet( obj->getCommandSetString() );
	if (set == nullptr)
		return nullptr;
	for (Int i = 0; i < MAX_COMMANDS_PER_SET; ++i)
	{
		const CommandButton *b = set->getCommandButton(i);
		const SpecialPowerTemplate *sp = b ? b->getSpecialPowerTemplate() : nullptr;
		if (sp == nullptr || sp->getSpecialPowerType() != SPECIAL_INFANTRY_CAPTURE_BUILDING)
			continue;
		const UpgradeTemplate *u = b->getUpgradeTemplate();
		if ((b->getOptions() & NEED_UPGRADE) && u)
		{
			const Bool have = u->getUpgradeType() == UPGRADE_TYPE_PLAYER
				? obj->getControllingPlayer()->hasUpgradeComplete( u ) : obj->hasUpgrade( u );
			if (!have)
				return nullptr;
		}
		return b;
	}
	return nullptr;
}

// no enemy the AI knows of that could hurt the capturer near the building
static Bool zh2CaptureIsSafe( Object *me, Object *building )
{
	PartitionFilterRelationship enemies( me, PartitionFilterRelationship::ALLOW_ENEMIES );
	PartitionFilterAlive alive;
	PartitionFilter *known = zh2KnownToFilter( me->getControllingPlayer() );
	PartitionFilter *filters[] = { &enemies, &alive, known, nullptr };
	ObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( building, ZH2_CAPTURE_SAFE_RADIUS, FROM_BOUNDINGSPHERE_2D, filters );
	MemoryPoolObjectHolder hold( iter );
	for (Object *o = iter->first(); o; o = iter->next())
	{
		if (o != building && zh2TargetTier( me, o ) == ZH2_TARGET_THREAT)
			return FALSE;
	}
	return TRUE;
}

// defences fight for us where they stand; everything else is worth more as cash (and denied to the enemy)
static Bool zh2KeepCapturedBuilding( const Object *b )
{
	return b->isKindOf( KINDOF_FS_BASE_DEFENSE ) || b->getWeaponInWeaponSlot( PRIMARY_WEAPON ) != nullptr;
}

static Bool zh2HasCapturer( ObjectID building )
{
	for (ZH2CaptureMap::const_iterator it = s_captures->begin(); it != s_captures->end(); ++it)
		if (it->second == building)
			return TRUE;
	return FALSE;
}

static void zh2UpdateAICaptures()
{
	if (s_captures == nullptr)
		s_captures = new ZH2CaptureMap;
	if (s_capturedBuildings == nullptr)
		s_capturedBuildings = new ZH2SightingMap;

	// captures under way: once the unit is idle again (done, interrupted or the target is gone), back to hunting
	for (ZH2CaptureMap::iterator it = s_captures->begin(); it != s_captures->end(); )
	{
		Object *unit = TheGameLogic->findObjectByID( it->first );
		AIUpdateInterface *ai = unit && !unit->isEffectivelyDead() ? unit->getAI() : nullptr;
		if (ai == nullptr)
		{
			s_captures->erase( it++ );
			continue;
		}
		const SpecialAbilityUpdate *sa = unit->findSpecialAbilityUpdate( SPECIAL_INFANTRY_CAPTURE_BUILDING );
		if (ai->isIdle() && !(sa && sa->isActive()))
		{
			ai->aiHunt( CMD_FROM_AI );
			s_captures->erase( it++ );
			continue;
		}
		++it;
	}

	// infantry shooting a harmless enemy building: capture it instead, when nothing nearby can hurt it
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!obj->isKindOf( KINDOF_INFANTRY ) || obj->isEffectivelyDead())
			continue;
		Player *owner = obj->getControllingPlayer();
		if (owner == nullptr || !owner->isSkirmishAIPlayer())
			continue;
		AIUpdateInterface *ai = obj->getAI();
		Object *victim = ai ? ai->getCurrentVictim() : nullptr;
		if (victim == nullptr || !victim->isKindOf( KINDOF_STRUCTURE ) || obj->getRelationship( victim ) != ENEMIES)
			continue;
		if (!obj->hasSpecialPower( SPECIAL_INFANTRY_CAPTURE_BUILDING ) || s_captures->count( obj->getID() ))
			continue;
		if (zh2TargetTier( obj, victim ) == ZH2_TARGET_THREAT || zh2HasCapturer( victim->getID() ))
			continue;
		if (!TheActionManager->canCaptureBuilding( obj, victim, CMD_FROM_AI ))
			continue;
		const CommandButton *button = zh2CaptureButton( obj );
		if (button == nullptr || !zh2CaptureIsSafe( obj, victim ))
			continue;
		obj->doCommandButtonAtObject( button, victim, CMD_FROM_AI );
		(*s_captures)[obj->getID()] = victim->getID();
	}

	// buildings taken from an enemy: keep or sell
	for (ZH2SightingMap::iterator bit = s_capturedBuildings->begin(); bit != s_capturedBuildings->end(); )
	{
		Object *b = TheGameLogic->findObjectByID( bit->first );
		if (b && !b->isEffectivelyDead() && b->getControllingPlayer() && b->getControllingPlayer()->isSkirmishAIPlayer()
			&& !zh2KeepCapturedBuilding( b ))
			TheBuildAssistant->sellObject( b );
		s_capturedBuildings->erase( bit++ );
	}
}

void zh2NoteBuildingCaptured( Object *captor, Object *building )
{
	if (!zh2FairKnowledgeGame() || captor == nullptr || building == nullptr)
		return;
	Player *p = captor->getControllingPlayer();
	if (p == nullptr || !p->isSkirmishAIPlayer() || captor->getRelationship( building ) != ENEMIES)
		return;	// tech buildings and oil derricks are neutral: always kept
	if (s_capturedBuildings == nullptr)
		s_capturedBuildings = new ZH2SightingMap;
	(*s_capturedBuildings)[building->getID()] = TheGameLogic->getFrame();
}

//-------------------------------------------------------------------------------------------------
void zh2UpdateAIKnowledge()
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (now % ZH2_AI_LOOK_INTERVAL != 0 || !zh2FairKnowledgeGame())
		return;

	Player *ais[MAX_PLAYER_COUNT];
	Int numAIs = 0;
	Int i;
	for (i = 0; i < ThePlayerList->getPlayerCount() && numAIs < MAX_PLAYER_COUNT; ++i)
	{
		Player *p = ThePlayerList->getNthPlayer(i);
		const Int index = p ? p->getPlayerIndex() : -1;
		if (p && p->isSkirmishAIPlayer() && index >= 0 && index < MAX_PLAYER_COUNT)
		{
			ais[numAIs++] = p;
			if (s_sightings[index] == nullptr)
				s_sightings[index] = new ZH2SightingMap;
		}
	}
	if (numAIs == 0)
		return;

	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (obj->isEffectivelyDead())
			continue;
		const Player *owner = obj->getControllingPlayer();
		if (owner == nullptr)
			continue;
		const Object *where = zh2Outermost(obj);
		for (Int k = 0; k < numAIs; ++k)
		{
			if (!zh2AIUsesFairKnowledge(ais[k], owner))
				continue;
			// Asking also keeps the engine's "ever seen" flag current, so a building that was in view
			// only briefly still shows as a ghost (known) once fogged. Units are remembered here.
			if (zh2SeesObject(ais[k]->getPlayerIndex(), where) && !obj->isKindOf(KINDOF_STRUCTURE))
				(*s_sightings[ais[k]->getPlayerIndex()])[obj->getID()] = now;
		}
	}

	// forget old sightings (and units that died since)
	for (Int k = 0; k < numAIs; ++k)
	{
		ZH2SightingMap *m = s_sightings[ais[k]->getPlayerIndex()];
		for (ZH2SightingMap::iterator it = m->begin(); it != m->end(); )
		{
			if (now - it->second > ZH2_AI_MEMORY_FRAMES)
				m->erase(it++);
			else
				++it;
		}
	}

	zh2UpdateAICaptures();
	zh2UpdateAIRetreats();
	zh2UpdateAIAttacks();
	zh2UpdateAIStealth();
	zh2TestKill();	// tests only (ZH2_TEST_KILL)
}

//-------------------------------------------------------------------------------------------------
// ZH2: the skirmish AI saves up for a building it has queued. See ZH2AI.h.
//-------------------------------------------------------------------------------------------------
enum
{
	ZH2_SAVE_MAX_FRAMES = 90 * LOGICFRAMES_PER_SECOND,		///< give up saving after this long...
	ZH2_SAVE_PAUSE_FRAMES = 30 * LOGICFRAMES_PER_SECOND,	///< ...and spend freely for this long
	ZH2_SAVE_ATTACK_FRAMES = 10 * LOGICFRAMES_PER_SECOND	///< a building hit this recently means the base is under attack
};

struct ZH2Saving
{
	const ThingTemplate *building;	///< the queued building the AI saves for
	UnsignedInt since;				///< frame it started saving for it
	UnsignedInt pauseUntil;			///< no saving before this frame
};
static ZH2Saving s_saving[MAX_PLAYER_COUNT];

static Bool zh2BaseUnderAttack( const Player *player, UnsignedInt now )
{
	for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
	{
		if (o->getControllingPlayer() != player || !o->isKindOf( KINDOF_STRUCTURE ) || o->getBodyModule() == nullptr)
			continue;
		const UnsignedInt *stamp = o->getBodyModule()->getLastDamageTimestamp();
		if (stamp && *stamp != 0 && *stamp + ZH2_SAVE_ATTACK_FRAMES > now)
			return TRUE;
	}
	return FALSE;
}

// when each build list entry was queued; looked up by entry, never iterated, so pointer order doesn't matter
typedef std::map<const BuildListInfo *, UnsignedInt> ZH2QueueMap;
static ZH2QueueMap *s_queued;

void zh2NotePriorityBuild( const BuildListInfo *info )
{
	if (s_queued == nullptr)
		s_queued = new ZH2QueueMap;
	(*s_queued)[info] = TheGameLogic->getFrame();
}

Bool zh2QueuedBefore( const BuildListInfo *a, const BuildListInfo *b )
{
	if (b == nullptr)
		return TRUE;
	if (a == nullptr || s_queued == nullptr || !zh2FairKnowledgeGame())
		return FALSE;
	ZH2QueueMap::const_iterator ia = s_queued->find( a );
	ZH2QueueMap::const_iterator ib = s_queued->find( b );
	const UnsignedInt fa = ia == s_queued->end() ? 0 : ia->second;
	const UnsignedInt fb = ib == s_queued->end() ? 0 : ib->second;
	return fa < fb;
}

// The building AISkirmishPlayer::processBaseBuilding takes next: the oldest queued (priority) build list
// entry that has no building and isn't waiting out a rebuild delay.
static const ThingTemplate *zh2NextQueuedBuilding( Player *player )
{
	BuildListInfo *best = nullptr;
	const ThingTemplate *bestPlan = nullptr;
	for (BuildListInfo *info = player->getBuildList(); info; info = info->getNext())
	{
		if (!info->isPriorityBuild() || info->getObjectID() != INVALID_ID || info->getObjectTimestamp() != 0)
			continue;
		const ThingTemplate *t = TheThingFactory->findTemplate( info->getTemplateName() );
		if (t && zh2AIResolvesPrereqs( player ) && !zh2PrereqsMet( player, t ))
			continue;	// can't be built yet: its prerequisite is requested first (ZH2AIPrereqs.h)
		if (t && (best == nullptr || zh2QueuedBefore( info, best )))
		{
			best = info;
			bestPlan = t;
		}
	}
	return bestPlan;
}

const ThingTemplate *zh2AISavingFor( Int playerIndex )
{
	return playerIndex >= 0 && playerIndex < MAX_PLAYER_COUNT ? s_saving[playerIndex].building : nullptr;
}

Bool zh2AIMayTrain( Player *player, const ThingTemplate *unit )
{
	const Int index = player ? player->getPlayerIndex() : -1;
	if (index < 0 || index >= MAX_PLAYER_COUNT || unit == nullptr || !player->isSkirmishAIPlayer() || !zh2FairKnowledgeGame())
		return TRUE;
	if (unit->isKindOf( KINDOF_DOZER ) || unit->isKindOf( KINDOF_HARVESTER ))
		return TRUE;	// the economy itself

	ZH2Saving& s = s_saving[index];
	const UnsignedInt now = TheGameLogic->getFrame();
	const ThingTemplate *building = zh2NextQueuedBuilding( player );
	if (building == nullptr || now < s.pauseUntil)
	{
		s.building = nullptr;
		return TRUE;
	}
	if (building != s.building)
	{
		s.building = building;
		s.since = now;
	}
	else if (now - s.since > ZH2_SAVE_MAX_FRAMES)
	{
		s.building = nullptr;	// it doesn't get built (blocked, no dozer): spend for a while
		s.pauseUntil = now + ZH2_SAVE_PAUSE_FRAMES;
		return TRUE;
	}
	const UnsignedInt reserve = (UnsignedInt)building->calcCostToBuild( player );
	if (player->getMoney()->countMoney() >= reserve + (UnsignedInt)unit->calcCostToBuild( player ))
		return TRUE;
	return zh2BaseUnderAttack( player, now );
}

void zh2ResetAIKnowledge()
{
	zh2ResetQuickRepaths();
	zh2ResetAIRetreats();
	zh2ResetAICounters();
	zh2ResetAIAttacks();
	zh2ResetAIStealth();
	zh2ResetAIPrereqs();
	zh2ResetAIDefense();
	zh2ResetMapAnalysis();
	zh2AddMissingSkirmishAreas();
	delete s_queued;
	s_queued = nullptr;
	for (Int si = 0; si < MAX_PLAYER_COUNT; ++si)
	{
		s_saving[si].building = nullptr;
		s_saving[si].since = 0;
		s_saving[si].pauseUntil = 0;
	}
	delete s_captures;
	s_captures = nullptr;
	delete s_capturedBuildings;
	s_capturedBuildings = nullptr;
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		delete s_sightings[i];
		s_sightings[i] = nullptr;
	}
}

Int zh2CountRememberedObjects( Player *observer, const Player *owner, Int numTemplates, const ThingTemplate * const *templates )
{
	Int count = 0;
	for (Player::PlayerTeamList::const_iterator it = owner->getPlayerTeams()->begin(); it != owner->getPlayerTeams()->end(); ++it)
	{
		for (DLINK_ITERATOR<Team> iter = (*it)->iterate_TeamInstanceList(); !iter.done(); iter.advance())
		{
			Team *team = iter.cur();
			if (!team)
				continue;
			for (DLINK_ITERATOR<Object> oi = team->iterate_TeamMemberList(); !oi.done(); oi.advance())
			{
				Object *obj = oi.cur();
				const ThingTemplate *tmpl = obj->getTemplate();
				for (Int t = 0; t < numTemplates; ++t)
				{
					if (!tmpl->isEquivalentTo(templates[t]))
						continue;
					// as Team::countObjectsByThingTemplate: buildings under construction don't count
					if (!obj->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION) && zh2AIRemembersObject(observer, obj))
						++count;
					break;
				}
			}
		}
	}
	return count;
}

/// Where `player` started. Start positions are public on skirmish maps.
Bool zh2GetStartPosition( Player *player, Coord3D *pos )
{
	if (player == nullptr || player->getMpStartIndex() < 0)
		return FALSE;
	AsciiString name;
	name.format("Player_%d_Start", player->getMpStartIndex() + 1);	// start waypoints are 1-based
	for (Waypoint *way = TheTerrainLogic->getFirstWaypoint(); way; way = way->getNext())
	{
		if (way->getName() == name)
		{
			*pos = *way->getLocation();
			pos->z = TheTerrainLogic->getGroundHeight(pos->x, pos->y);
			return TRUE;
		}
	}
	return FALSE;
}

struct ZH2TargetValue
{
	Coord3D pos;
	Real value;
	Bool negative;
};

/// AIPlayer::getPlayerSuperweaponValue over the known objects only
static Real zh2SuperweaponValue( const std::vector<ZH2TargetValue> &known, const Coord3D &center, Real radius )
{
	if (radius < 4*PATHFIND_CELL_SIZE_F)
		radius = 4*PATHFIND_CELL_SIZE_F;
	const Real radSqr = radius*radius;
	Real cash = 0;
	for (size_t i = 0; i < known.size(); ++i)
	{
		const Real dx = center.x - known[i].pos.x;
		const Real dy = center.y - known[i].pos.y;
		if (dx*dx + dy*dy >= radSqr)
			continue;
		const Real factor = 1.0f - WWMath::Sqrt(dx*dx + dy*dy) / (2*radius);	// 1.0 in the center, 0.5 on the edge
		if (known[i].negative)
			cash -= factor * known[i].value * 5.0f;
		else
			cash += factor * known[i].value;
	}
	return cash;
}

Bool zh2FairSuperweaponTarget( Player *ai, const SpecialPowerTemplate *power, Coord3D *retPos, Int playerNdx, Real weaponRadius, Bool *found )
{
	Player *enemy = ThePlayerList->getNthPlayer(playerNdx);
	if (!zh2AIUsesFairKnowledge(ai, enemy))
		return FALSE;
	*found = FALSE;

	// what the AI knows of the enemy, valued as in AIPlayer::getPlayerSuperweaponValue
	const Bool includeMilitaryUnits = power->getSpecialPowerType() != SPECIAL_SNEAK_ATTACK;	// sneak attack avoids defences
	std::vector<ZH2TargetValue> known;
	Region2D bounds, objBounds;
	bounds.zero();
	objBounds.zero();
	Bool anyStructure = FALSE;
	for (Player::PlayerTeamList::const_iterator it = enemy->getPlayerTeams()->begin(); it != enemy->getPlayerTeams()->end(); ++it)
	{
		for (DLINK_ITERATOR<Team> iter = (*it)->iterate_TeamInstanceList(); !iter.done(); iter.advance())
		{
			Team *team = iter.cur();
			if (!team)
				continue;
			for (DLINK_ITERATOR<Object> oi = team->iterate_TeamMemberList(); !oi.done(); oi.advance())
			{
				Object *obj = oi.cur();
				if (obj->isEffectivelyDead() || !zh2AIKnowsObjectNow(ai, obj))
					continue;
				Bool negative = FALSE;
				if (!includeMilitaryUnits)
				{
					if (obj->isKindOf(KINDOF_FS_BASE_DEFENSE) || obj->isKindOf(KINDOF_TECH_BASE_DEFENSE))
						negative = TRUE;
					else if ((obj->isKindOf(KINDOF_VEHICLE) || obj->isKindOf(KINDOF_INFANTRY))
						&& !obj->isKindOf(KINDOF_DOZER) && !obj->isKindOf(KINDOF_HARVESTER))
						negative = TRUE;
				}
				else if (obj->isKindOf(KINDOF_AIRCRAFT) && obj->isSignificantlyAboveTerrain())
					continue;	// don't target flying aircraft
				Real value = obj->getTemplate()->calcCostToBuild(enemy);
				if (obj->isKindOf(KINDOF_COMMANDCENTER) || obj->isKindOf(KINDOF_FS_SUPERWEAPON))
					value = includeMilitaryUnits ? value / 10 : value * 5.0f;	// superweapons can't kill them; sneak attacks love them
				ZH2TargetValue v;
				v.pos = *obj->getPosition();
				v.value = value;
				v.negative = negative;
				if (known.empty())
				{
					objBounds.lo.x = objBounds.hi.x = v.pos.x;
					objBounds.lo.y = objBounds.hi.y = v.pos.y;
				}
				else
					objBounds.uniteWith(v.pos.asCoord2D());
				if (obj->isKindOf(KINDOF_STRUCTURE))
				{
					if (!anyStructure)
					{
						bounds.lo.x = bounds.hi.x = v.pos.x;
						bounds.lo.y = bounds.hi.y = v.pos.y;
					}
					else
						bounds.uniteWith(v.pos.asCoord2D());
					anyStructure = TRUE;
				}
				known.push_back(v);
			}
		}
	}

	if (!known.empty())
	{
		if (!anyStructure)
			bounds = objBounds;
		if (weaponRadius < 1.0f)
			weaponRadius = 1.0f;
		Int xCount = REAL_TO_INT_CEIL(bounds.width()/weaponRadius) + 1;
		Int yCount = REAL_TO_INT_CEIL(bounds.height()/weaponRadius) + 1;
		if (xCount > 10) xCount = 10;
		if (yCount > 10) yCount = 10;

		// coarse grid over the known base, then fine-tune around the best spot (as retail)
		Real best = 0;
		Coord3D bestPos;
		bestPos.zero();
		Int x, y;
		for (x = 0; x <= xCount; ++x)
		{
			for (y = 0; y <= yCount; ++y)
			{
				Coord3D pos;
				pos.set(bounds.lo.x + (bounds.width()*x)/xCount, bounds.lo.y + (bounds.height()*y)/yCount, 0);
				const Real cash = zh2SuperweaponValue(known, pos, 2*weaponRadius);
				if (cash > best)
				{
					best = cash;
					bestPos = pos;
				}
			}
		}
		if (best > 0)
		{
			Coord3D veryBestPos = bestPos;
			Real veryBest = -1;
			for (x = 0; x < 11; ++x)
			{
				for (y = 0; y < 11; ++y)
				{
					Coord3D pos;
					pos.set(bestPos.x + (x-5)*(weaponRadius/10), bestPos.y + (y-5)*(weaponRadius/10), 0);
					const Real cash = zh2SuperweaponValue(known, pos, weaponRadius);
					if (cash > veryBest)
					{
						veryBest = cash;
						veryBestPos = pos;
					}
				}
			}
			veryBestPos.z = TheTerrainLogic->getGroundHeight(veryBestPos.x, veryBestPos.y);
			*retPos = veryBestPos;
			*found = TRUE;
			return TRUE;
		}
	}

	// nothing worth it in sight: fire blind at the enemy base, like a human who knows where it started
	*found = zh2GetStartPosition(enemy, retPos);
	return TRUE;
}

class PartitionFilterZH2KnownTo : public PartitionFilter
{
public:
	Player *m_observer;
	PartitionFilterZH2KnownTo() : m_observer(nullptr) { }
	virtual Bool allow(Object *objOther) override
	{
		return !zh2AIUsesFairKnowledge(m_observer, objOther->getControllingPlayer()) || zh2AIKnowsObjectNow(m_observer, objOther);
	}
#if defined(RTS_DEBUG)
	virtual const char* debugGetName() override { return "PartitionFilterZH2KnownTo"; }
#endif
};

static PartitionFilterZH2KnownTo s_knownToFilter;

PartitionFilter *zh2KnownToFilter( Player *observer )
{
	if (observer == nullptr || !observer->isSkirmishAIPlayer() || !zh2FairKnowledgeGame())
		return nullptr;
	s_knownToFilter.m_observer = observer;
	return &s_knownToFilter;
}

Object *zh2FairHuntVictim( Object *owner, const AttackPriorityInfo *info )
{
	Player *player = owner->getControllingPlayer();
	PartitionFilter *known = zh2KnownToFilter(player);
	if (known == nullptr)
		return nullptr;

	Object *victim = TheAI->findClosestEnemy(owner, 9999.9f, AI::CAN_ATTACK, info, known);
	if (victim == nullptr && player->getUnitsShouldHunt())
		victim = TheAI->findClosestEnemy(owner, 9999.9f, AI::CAN_ATTACK, nullptr, known);
	if (victim)
		return victim;

	// Nothing known to attack: scout the enemy base. Go for the enemy object closest to the start
	// position of the AI's enemy (or the nearest enemy start), which leads the team into the base.
	Coord3D start;
	Bool haveStart = zh2GetStartPosition(player->getCurrentEnemy(), &start);
	if (!haveStart)
	{
		Real bestDistSqr = 0;
		for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
		{
			Player *p = ThePlayerList->getNthPlayer(i);
			Coord3D pos;
			if (!zh2AIUsesFairKnowledge(player, p) || !zh2GetStartPosition(p, &pos))
				continue;
			const Real distSqr = sqr(pos.x - owner->getPosition()->x) + sqr(pos.y - owner->getPosition()->y);
			if (!haveStart || distSqr < bestDistSqr)
			{
				start = pos;
				bestDistSqr = distSqr;
				haveStart = TRUE;
			}
		}
	}
	if (!haveStart)
		return nullptr;

	PartitionFilterRelationship filterEnemy(owner, PartitionFilterRelationship::ALLOW_ENEMIES);
	PartitionFilterAlive filterAlive;
	PartitionFilterPossibleToAttack filterAttack(ATTACK_NEW_TARGET, owner, CMD_FROM_AI);
	PartitionFilterZH2NotHiddenFrom filterStealth(owner->getControllingPlayer()); // stealth: per player
	PartitionFilter *filters[] = { &filterEnemy, &filterAlive, &filterAttack, &filterStealth, nullptr };
	return ThePartitionManager->getClosestObject(&start, HUGE_DIST, FROM_CENTER_2D, filters);
}
