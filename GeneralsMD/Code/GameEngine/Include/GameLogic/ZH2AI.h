/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: AI fairness helpers (no free money for the skirmish AI).
*/

#pragma once

class Money;
class Player;
class Script;

// ZH2: the script whose actions run right now (set by ScriptEngine::executeScript), nullptr outside actions
const Script *zh2GetExecutingScript();
void zh2SetExecutingScript( const Script *script );

enum ZH2MoneyGrant
{
	ZH2_GRANT_ALLOW,	///< pay it as usual
	ZH2_GRANT_BLOCK,	///< a pure gift: drop it
	ZH2_GRANT_LOAN		///< pay it, but the AI repays it from its own income
};

/// ZH2: what to do with a script PLAYER_GIVE_MONEY (no free money for the skirmish AI)
ZH2MoneyGrant zh2ClassifyScriptMoneyGrant( Player *player, Int money );
/// pay a loan and remember the debt
void zh2DepositLoan( Player *player, Money *money, Int amount );
/// called from Money::deposit: repays the player's debt first, returns what is left to deposit
UnsignedInt zh2RepayAIDebt( Int playerIndex, UnsignedInt amount );
/// forget all debts (new or loaded game)
void zh2ResetAIDebts();
