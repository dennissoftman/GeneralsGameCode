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
/// called from Money::deposit: repays the player's debt from half of the income, returns what is left to deposit
UnsignedInt zh2RepayAIDebt( Int playerIndex, UnsignedInt amount );
/// what the AI still owes (match runner trace)
UnsignedInt zh2GetAIDebt( Int playerIndex );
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
class SimpleObjectIterator;
Object *zh2FindBestEnemy( const Object *me, Real range, PartitionFilter **filters );
Object *zh2FindBestEnemyIn( const Object *me, SimpleObjectIterator *nearToFar );	// takes ownership
/// `enemy` is not disabled and can hurt `me` (itself or the people firing out of it)
Bool zh2CanThreaten( const Object *enemy, const Object *me );
/// Where `player` started (its "Player_<n>_Start" waypoint). Start positions are public on skirmish maps.
Bool zh2GetStartPosition( Player *player, Coord3D *pos );
/// Same ranking for Guard (G): candidates around the guard point, closest to it first within a tier.
/// Retail guard took the enemy closest to the guard point, harmless or disabled ones included.
Object *zh2FindBestGuardTarget( const Object *me, const Coord3D *guardPos, Real range, PartitionFilter **filters );
/// ZH2: mid-fight retargeting. The ranking above only ran when a unit picked a target, so a tank that
/// had started on a harmless target kept at it while an enemy in range shot it. Twice a second, a unit
/// whose target it chose itself (idle auto-attack, attack-move, Guard, hunt) and that can't hurt it
/// looks for an enemy within weapon range that can, and returns it. Targets the player or a script
/// picked, force-attacks and special weapons are never changed. nullptr = keep the current target.
/// `ownTarget`: the attack runs inside a sub-machine (attack-move, Guard, ...), which always picks
/// its own targets.
Object *zh2FindRetarget( Object *me, Object *victim, Bool ownTarget );
/// The attack is the unit's main AI state (a direct attack order or an idle auto-attack), not part of
/// attack-move, Guard or hunt, which choose their own targets.
Bool zh2IsDirectAttackState( Int stateID );
/// Hunt re-picks its victim every second (with a team-shared target, the team's target), which undid
/// the switch above: the unit flip-flopped and kept shooting e.g. a building while a gunship hit it.
/// Returns `current` when it is an enemy that can shoot back and is in weapon range or hit us in the
/// last 2 seconds, else `victim`.
Object *zh2KeepHuntThreat( Object *me, Object *current, Object *victim );

/// ZH2: campaign cutscenes run "idle all player units", which gives every unit a move order to the spot
/// it stands on. That also cancelled what units were busy with: hackers packed up, dozers dropped their
/// building, units using an ability stopped. True when `obj` should keep working: only units that are
/// walking get stopped. Single player only.
Bool zh2KeepWorkingThroughCutscene( const Object *obj );

/// ZH2: missions flag some neutral objects "player targetable" (for example civilians in a GLA mission).
/// Retail let you order an attack on them, but attack-move never picked them, because auto-targeting
/// takes enemies only. True when `me` is attack-moving and `other` is such a non-allied targetable object.
Bool zh2AttackMoveMayTarget( const Object *me, const Object *other );

//-------------------------------------------------------------------------------------------------
// ZH2: the skirmish AI only knows what it has seen (no map hack). See ZH2_AI_Roadmap.md, Phase 0.
// Retail read the human's whole army through the shroud: script conditions counted every tank and
// superweapon to pick counters, superweapons aimed at the richest spot the AI had never seen, hunt
// teams drove to the closest enemy anywhere on the map, and expansions checked for unseen enemies.
// Now, for a skirmish AI (skirmish and LAN games, not campaign or challenge maps):
// - positions: the AI knows an enemy object while it sees it, and a building it saw before
//   (the same ghost buildings the human sees under fog);
// - numbers ("does the enemy have 15 tanks"): it also remembers units it saw in the last 2 minutes;
// - enemy start positions are public on skirmish maps: blind superweapon shots and hunts go there.
//-------------------------------------------------------------------------------------------------
class AttackPriorityInfo;
class SpecialPowerTemplate;
class ThingTemplate;

/// The rules above apply: `observer` is a skirmish AI and `other` is its enemy.
Bool zh2AIUsesFairKnowledge( Player *observer, const Player *other );
/// `observer` sees `obj` now or saw the building before (it shows as a ghost under fog).
Bool zh2AIKnowsObjectNow( Player *observer, const Object *obj );
/// zh2AIKnowsObjectNow, or a unit `observer` saw within the last 2 minutes, or a superweapon (their
/// countdowns are on everyone's screen). For counts, not positions.
Bool zh2AIRemembersObject( Player *observer, const Object *obj );
/// Each logic frame: lets every skirmish AI look around (records the units and buildings it sees).
void zh2UpdateAIKnowledge();
/// Forget everything (new or loaded game).
void zh2ResetAIKnowledge();
/// Count `owner`'s objects of the given templates that `observer` remembers (as Player::countObjectsByThingTemplate).
Int zh2CountRememberedObjects( Player *observer, const Player *owner, Int numTemplates, const ThingTemplate * const *templates );
/// Superweapon / general's power target for the skirmish AI: the most valuable spot among what it
/// knows, or the enemy start position if it knows nothing there. FALSE = rules don't apply, use retail.
Bool zh2FairSuperweaponTarget( Player *ai, const SpecialPowerTemplate *power, Coord3D *retPos, Int playerNdx, Real weaponRadius, Bool *found );
/// Hunt target for a skirmish AI unit: the closest enemy it knows, else the enemy closest to an enemy
/// start position (scouting the base). nullptr = rules don't apply or nothing to attack: use retail.
Object *zh2FairHuntVictim( Object *owner, const AttackPriorityInfo *info );

/// ZH2: skirmish AI infantry with the capture upgrade that is shooting a harmless enemy building captures
/// it instead when no enemy the AI knows of that could hurt it is near (checked every half second in
/// zh2UpdateAIKnowledge), then hunts again. Buildings taken from an enemy are kept if they are defences
/// and sold otherwise. Called by SpecialAbilityUpdate just before the building changes hands.
void zh2NoteBuildingCaptured( Object *captor, Object *building );

/// ZH2: the skirmish AI saves up for the building it has queued. Retail spent every dollar on units as it
/// came in, so a queued building waited for cash that never piled up: a USA expansion (Supply Center $2000)
/// could wait 10 minutes and block every building queued after it (Strategy Center, Supply Drop Zones).
/// Called by AISkirmishPlayer::startTraining: while the next queued (priority) building in the build list
/// isn't built, a unit is started only if the money covers both, and dozers and harvesters always. Not while
/// the base is under attack (a building hit in the last 10 s). Saving for one building gives up after 90 s
/// (blocked spot, no dozer) and then pauses for 30 s.
Bool zh2AIMayTrain( Player *player, const ThingTemplate *unit );
/// The building the AI is saving for (zh2AIMayTrain), nullptr if none. Read-only, for the AI debug overlay.
const ThingTemplate *zh2AISavingFor( Int playerIndex );

class BuildListInfo;
/// ZH2: the skirmish AI builds queued (priority) buildings in the order they were asked for. Retail put
/// new requests at the head of the build list and took the first one, so a stream of Patriot and expansion
/// requests kept a Strategy Center asked for at minute 5 waiting until minute 13.
/// Called when a build list entry is queued (Player::addToPriorityBuildList, buildSpecificAIBuilding).
void zh2NotePriorityBuild( const BuildListInfo *info );
/// true if a was queued before b (AISkirmishPlayer::processBaseBuilding picks the oldest)
Bool zh2QueuedBefore( const BuildListInfo *a, const BuildListInfo *b );
/// A partition filter for zh2AIKnowsObjectNow (objects of non-enemies always pass), or nullptr when
/// the rules don't apply to `observer`. One shared instance: finish using it before asking again.
PartitionFilter *zh2KnownToFilter( Player *observer );
