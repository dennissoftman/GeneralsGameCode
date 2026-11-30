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

#include "Common/Money.h"
#include "Common/Player.h"
#include "GameClient/CampaignManager.h"
#include "GameLogic/Scripts.h"
#include "GameLogic/AI.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/WeaponSet.h"
#include "GameLogic/ZH2Movement.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/AIStateMachine.h"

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
	if (TheCampaignManager && TheCampaignManager->getCurrentCampaign())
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

UnsignedInt zh2RepayAIDebt( Int playerIndex, UnsignedInt amount )
{
	if (s_payingLoan || playerIndex < 0 || playerIndex >= MAX_PLAYER_COUNT || s_aiDebt[playerIndex] == 0)
		return amount;
	const UnsignedInt repay = (amount < s_aiDebt[playerIndex]) ? amount : s_aiDebt[playerIndex];
	s_aiDebt[playerIndex] -= repay;
	return amount - repay;
}

//-------------------------------------------------------------------------------------------------
// ZH2: auto-targeting. See ZH2AI.h.
//-------------------------------------------------------------------------------------------------
Bool zh2SmartTargeting()
{
	return zh2SmoothMovement();	// every game without a network; multiplayer keeps retail targeting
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

static Object *zh2PickBest( const Object *me, SimpleObjectIterator *iter )
{
	MemoryPoolObjectHolder holder( iter );

	Object *best = nullptr;
	Int bestTier = -1;
	for (Object *enemy = iter->first(); enemy; enemy = iter->next())
	{
		const Int tier = zh2TargetTier( me, enemy );
		if (tier > bestTier)	// near to far: the first of each tier is its closest
		{
			best = enemy;
			bestTier = tier;
			if (tier == ZH2_TARGET_THREAT)
				break;
		}
	}
	return best;
}

Object *zh2FindBestEnemy( const Object *me, Real range, PartitionFilter **filters )
{
	return zh2PickBest( me, ThePartitionManager->iterateObjectsInRange( me, range, FROM_BOUNDINGSPHERE_2D, filters, ITER_SORTED_NEAR_TO_FAR ) );
}

Object *zh2FindBestGuardTarget( const Object *me, const Coord3D *guardPos, Real range, PartitionFilter **filters )
{
	return zh2PickBest( me, ThePartitionManager->iterateObjectsInRange( guardPos, range, FROM_CENTER_2D, filters, ITER_SORTED_NEAR_TO_FAR ) );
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
