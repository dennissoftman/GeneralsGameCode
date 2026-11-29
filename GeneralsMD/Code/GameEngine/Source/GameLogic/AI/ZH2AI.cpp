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
