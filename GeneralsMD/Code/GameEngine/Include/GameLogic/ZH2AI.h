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

class Object;
class PartitionFilter;

/// ZH2: auto-targeting without an attack priority list (every human unit, most AI units).
/// Retail took the closest enemy that passes the filters, so a jet fired at a tank that can't hit it
/// while a Gattling tank shot it, and units emptied their guns into an unpowered SAM site.
/// Among the same candidates this picks, closest first:
///   1. enemies that can hit us (working, armed, with a weapon for our air/ground kind)
///   2. enemies that can't hurt us (unarmed, or no weapon for our kind)
///   3. disabled enemies (EMP, unpowered, hacked, ...)
/// Returns nullptr only when there is no candidate at all. Single player only.
Bool zh2SmartTargeting();
Object *zh2FindBestEnemy( const Object *me, Real range, PartitionFilter **filters );
/// Same ranking for Guard (G): candidates around the guard point, closest to it first within a tier.
/// Retail guard took the enemy closest to the guard point, harmless or disabled ones included.
Object *zh2FindBestGuardTarget( const Object *me, const Coord3D *guardPos, Real range, PartitionFilter **filters );

/// ZH2: missions flag some neutral objects "player targetable" (for example civilians in a GLA mission).
/// Retail let you order an attack on them, but attack-move never picked them, because auto-targeting
/// takes enemies only. True when `me` is attack-moving and `other` is such a non-allied targetable object.
Bool zh2AttackMoveMayTarget( const Object *me, const Object *other );
