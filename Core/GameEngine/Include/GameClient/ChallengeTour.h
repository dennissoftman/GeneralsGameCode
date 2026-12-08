/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// FILE: ChallengeTour.h //////////////////////////////////////////////////////////////////////////
// ChallengeOps "Nation Tour": pick a nation, its three generals are your lives. Beat every enemy
// general of the two other nations in any order, then Gen. Leang. A general who loses is out for
// the rest of the tour. The tour is stored in SpecOpsTour.ini.
//
// Draft (ZH2): each battle offers two of your living generals; you send one of them. With three
// alive, the offer is the general who counters that target (a fixed, thematic table) plus one of
// the other two, picked from the tour's seed (saved with the tour, so leaving the menu doesn't
// reroll; it changes after every battle). With two or one alive, all of them are offered.
//
// Spoils of war (ZH2): after each won battle (not the finale) you take one of two rewards, drawn
// from the tour's seed; it lasts for the rest of the tour. A fallen general's return is always one
// of the two while someone has fallen. The next battle can't start before the choice is made.
//
// Enemy traits (ZH2): each target has one trait (two for Gen. Leang), picked from the tour's seed;
// every two spoils taken give all targets one more, so the tour keeps up with the player's rewards.
// The game logic applies them at the start of the battle (ZH2TourBattle).
//
// Each battle is the single mission campaign "TOUR_<general key>" (Campaign.ini, from the mod),
// fought with the player template of the deployed general.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

enum TourNation
{
	TOUR_NATION_NONE = -1,
	TOUR_NATION_USA = 0,
	TOUR_NATION_CHINA,
	TOUR_NATION_GLA,
	TOUR_NATION_COUNT,
	TOUR_NATION_BOSS	// Gen. Leang, the finale of every tour
};

enum TourStatus
{
	TOUR_STATUS_NONE = 0,	///< no tour running
	TOUR_STATUS_ACTIVE,
	TOUR_STATUS_WON,
	TOUR_STATUS_LOST
};

enum { TOUR_ROSTER_SIZE = 3 };

enum TourSpoil
{
	TOUR_SPOIL_NONE = -1,
	TOUR_SPOIL_MONEY = 0,		///< +TOUR_SPOIL_MONEY_AMOUNT at the start of every battle (adds up)
	TOUR_SPOIL_VETERANS,		///< starting units begin as Veterans (once)
	TOUR_SPOIL_POINTS,			///< +1 general point at the start of every battle (adds up)
	TOUR_SPOIL_REVIVE,			///< the first fallen general (roster order) returns
	TOUR_SPOIL_COUNT
};
enum { TOUR_SPOIL_MONEY_AMOUNT = 1000 };

enum TourTrait
{
	TOUR_TRAIT_WARCHEST = 0,	///< the enemy starts with +TOUR_TRAIT_WARCHEST_MONEY
	TOUR_TRAIT_VETERANS,			///< his units start and are built as Veterans
	TOUR_TRAIT_FORTIFIED,			///< his structures have +50% health
	TOUR_TRAIT_HARDENED,			///< his units have +25% health
	TOUR_TRAIT_COUNT
};
enum { TOUR_TRAIT_WARCHEST_MONEY = 5000 };

struct TourGeneralInfo
{
	const char *key;					///< also the campaign suffix: TOUR_<KEY>
	const char *templateName;	///< player template
	const char *portrait;			///< small portrait image
	Int nation;								///< TourNation
	Bool hasMap;							///< has a challenge map, i.e. can be a target
};

Int tourGeneralCount();
const TourGeneralInfo& tourGeneral( Int index );
Int tourRosterGeneral( Int nation, Int rosterSlot );	///< general index of a nation's roster slot

/// TRUE for the campaigns of tour battles
Bool isTourCampaignName( const AsciiString& campaignName );
AsciiString tourCampaignName( Int general );

// state, loaded from SpecOpsTour.ini on first use
TourStatus tourStatus();
Int tourNation();
Int tourDifficulty();
Int tourBattles();
Bool tourIsAlive( Int general );
Bool tourIsBeaten( Int general );
Int tourLivesLeft();
Int tourTargetsTotal();		///< not counting the finale
Int tourTargetsLeft();		///< not counting the finale
Bool tourIsFinaleUnlocked();

/// targets of the running tour's nation (beaten ones included); fills the general indices, returns the count
Int tourListTargets( Int *generals, Int maxCount );
Bool tourIsTargetAvailable( Int general );
Bool tourCanDeploy( Int general );	///< alive in the running tour
/// is this general offered for a battle against target (the draft)
Bool tourIsOffered( Int target, Int general );
/// the general of the running tour's nation who counters target, -1 = none
Int tourCounterGeneral( Int target );
/// the counter's strength, a string label (TOUR:Strength_<KEY>)
AsciiString tourStrengthLabel( Int general );
Bool tourTargetPosition( Int nation, Int general, Int *x, Int *y );	///< 800x600 layout units
const char *tourTargetTheaterLabel( Int nation, Int general );

void tourStart( Int nation, Int difficulty );
void tourReset();								///< abandon or clear a finished tour
void tourResetAllProgress();				///< tourReset plus every Spec Ops record (completion marks, finished tours)
void tourBeginBattle( Int target, Int deployed );
Bool tourHasPendingBattle();
/// apply the result of the pending battle (victory or not); a battle left without a result counts as lost
void tourResolvePendingBattle( Bool victory );

// spoils of war
Bool tourHasSpoilsChoice();						///< a won battle's reward waits to be picked
Int tourSpoilOffer( Int i );					///< TourSpoil of offer 0 or 1
void tourTakeSpoil( Int i );					///< take offer 0 or 1
Int tourReviveGeneral();							///< who TOUR_SPOIL_REVIVE brings back, -1 = nobody has fallen
Int tourSpoilMoney();									///< extra money at the start of a battle
Int tourSpoilPoints();								///< extra general points at the start of a battle
Bool tourSpoilVeterans();							///< starting units begin as Veterans
/// the running battle is a tour battle with spoils to give (read by the game logic at the start)
Bool tourBattleSpoils( Int *money, Int *points, Bool *veterans );

// enemy traits
Int tourSpoilsTaken();
UnsignedInt tourTargetTraits( Int target );	///< bit (1 << TourTrait) per trait of that target now
UnsignedInt tourBattleEnemyTraits();				///< the traits of the running battle's target, 0 = none
