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

// FILE: ChallengeTour.cpp ////////////////////////////////////////////////////////////////////////
// ChallengeOps "Nation Tour" state and rules, see ChallengeTour.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ChallengeTour.h"

#include "Common/SkirmishBattleHonors.h"
#include "Common/UserPreferences.h"

//-------------------------------------------------------------------------------------------------
// data
//-------------------------------------------------------------------------------------------------
static const TourGeneralInfo s_generals[] =
{
	{ "GRANGER",   "FactionAmericaAirForceGeneral",    "PAAirGen_S",      TOUR_NATION_USA,   TRUE  },
	{ "TOWNES",    "FactionAmericaLaserGeneral",       "PALaserGen_S",    TOUR_NATION_USA,   TRUE  },
	{ "ALEXANDER", "FactionAmericaSuperWeaponGeneral", "PASuperwpnGen_S", TOUR_NATION_USA,   TRUE  },
	{ "TAO",       "FactionChinaNukeGeneral",          "PNNukeGen_S",     TOUR_NATION_CHINA, TRUE  },
	{ "KWAI",      "FactionChinaTankGeneral",          "PNTankGen_S",     TOUR_NATION_CHINA, TRUE  },
	{ "FAI",       "FactionChinaInfantryGeneral",      "PNInfantryGen_S", TOUR_NATION_CHINA, FALSE },	// no challenge map
	{ "THRAX",     "FactionGLAToxinGeneral",           "PUThraxGen_S",    TOUR_NATION_GLA,   TRUE  },
	{ "KASSAD",    "FactionGLAStealthGeneral",         "PUStealth_S",     TOUR_NATION_GLA,   TRUE  },
	{ "JUHZIZ",    "FactionGLADemolitionGeneral",      "PUDemolGen_S",    TOUR_NATION_GLA,   TRUE  },
	{ "LEANG",     "FactionBossGeneral",               "PNBossGen_S",     TOUR_NATION_BOSS,  TRUE  },
};
enum { TOUR_GENERAL_COUNT = ARRAY_SIZE(s_generals), TOUR_LEANG = TOUR_GENERAL_COUNT - 1 };

// target positions on the 800x600 world map, per player nation; 0,0 = not a target of that nation
struct TourTargetPos { Int x, y; const char *theater; };
static const TourTargetPos s_targetPos[TOUR_NATION_COUNT][TOUR_GENERAL_COUNT] =
{
	{	// USA tour: GLA in the Middle East, China in East Asia
		{ 0, 0, nullptr }, { 0, 0, nullptr }, { 0, 0, nullptr },
		{ 730, 190, "OPS:TheaterEA" }, { 680, 262, "OPS:TheaterEA" }, { 0, 0, nullptr },
		{ 482, 225, "OPS:TheaterME" }, { 522, 198, "OPS:TheaterME" }, { 528, 245, "OPS:TheaterME" },
		{ 690, 195, "OPS:TheaterEA" },
	},
	{	// China tour: USA in East Asia, GLA in Central Asia
		{ 730, 190, "OPS:TheaterEA" }, { 738, 232, "OPS:TheaterEA" }, { 680, 262, "OPS:TheaterEA" },
		{ 0, 0, nullptr }, { 0, 0, nullptr }, { 0, 0, nullptr },
		{ 585, 168, "OPS:TheaterCA" }, { 605, 210, "OPS:TheaterCA" }, { 632, 175, "OPS:TheaterCA" },
		{ 690, 195, "OPS:TheaterEA" },
	},
	{	// GLA tour: USA in the Middle East, China in Central Asia
		{ 522, 198, "OPS:TheaterME" }, { 528, 245, "OPS:TheaterME" }, { 566, 222, "OPS:TheaterME" },
		{ 585, 168, "OPS:TheaterCA" }, { 632, 175, "OPS:TheaterCA" }, { 0, 0, nullptr },
		{ 0, 0, nullptr }, { 0, 0, nullptr }, { 0, 0, nullptr },
		{ 690, 195, "OPS:TheaterEA" },
	},
};

// The draft's counters: which of the player nation's generals counters a target (by key).
struct TourCounter { Int nation; const char *target; const char *counter; };
static const TourCounter s_counters[] =
{
	{ TOUR_NATION_USA,   "KWAI",      "GRANGER"   },	// air power over tank columns
	{ TOUR_NATION_USA,   "TAO",       "TOWNES"    },	// fast lasers before the nukes are up
	{ TOUR_NATION_USA,   "THRAX",     "TOWNES"    },	// precision from range, away from the toxins
	{ TOUR_NATION_USA,   "KASSAD",    "ALEXANDER" },	// a fortified base against raids from hiding
	{ TOUR_NATION_USA,   "JUHZIZ",    "GRANGER"   },	// out of reach of bombs and booby traps
	{ TOUR_NATION_CHINA, "GRANGER",   "FAI"       },	// massed infantry and gatlings against air
	{ TOUR_NATION_CHINA, "TOWNES",    "KWAI"      },	// heavy armour soaks up the lasers
	{ TOUR_NATION_CHINA, "ALEXANDER", "TAO"       },	// nuclear firepower against fortifications
	{ TOUR_NATION_CHINA, "THRAX",     "TAO"       },	// nuclear firepower clears the toxin camps
	{ TOUR_NATION_CHINA, "KASSAD",    "FAI"       },	// infantry swarms sweep out the hidden
	{ TOUR_NATION_CHINA, "JUHZIZ",    "KWAI"      },	// armour shrugs off the demolitions
	{ TOUR_NATION_GLA,   "GRANGER",   "KASSAD"    },	// hidden anti-air ambushes
	{ TOUR_NATION_GLA,   "TOWNES",    "JUHZIZ"    },	// demolitions break the laser lines
	{ TOUR_NATION_GLA,   "ALEXANDER", "THRAX"     },	// toxins over the walls
	{ TOUR_NATION_GLA,   "TAO",       "KASSAD"    },	// strike from hiding before the nukes are up
	{ TOUR_NATION_GLA,   "KWAI",      "JUHZIZ"    },	// demolitions against tanks
};

static const char *const TourFileName = "SpecOpsTour.ini";

//-------------------------------------------------------------------------------------------------
// state
//-------------------------------------------------------------------------------------------------
struct TourState
{
	Bool loaded;
	Int status;
	Int nation;
	Int difficulty;
	Int battles;
	UnsignedInt seed;					///< the draft's offers, saved with the tour
	Int pendingTarget;				///< -1 = no battle running
	Int pendingDeployed;
	Bool alive[TOUR_GENERAL_COUNT];
	Bool beaten[TOUR_GENERAL_COUNT];
	Int spoilOffer[2];				///< TourSpoil; NONE = no choice waiting
	Int spoilMoney;						///< times taken
	Int spoilPoints;					///< times taken
	Bool spoilVeterans;
	Int spoilsTaken;					///< all rewards taken (enemy traits grow with it)
};
static TourState s_tour;

static void clearState()
{
	s_tour.status = TOUR_STATUS_NONE;
	s_tour.nation = TOUR_NATION_NONE;
	s_tour.difficulty = DIFFICULTY_NORMAL;
	s_tour.battles = 0;
	s_tour.seed = 0;
	s_tour.pendingTarget = -1;
	s_tour.pendingDeployed = -1;
	for (Int i = 0; i < TOUR_GENERAL_COUNT; i++)
	{
		s_tour.alive[i] = TRUE;
		s_tour.beaten[i] = FALSE;
	}
	s_tour.spoilOffer[0] = s_tour.spoilOffer[1] = TOUR_SPOIL_NONE;
	s_tour.spoilMoney = 0;
	s_tour.spoilPoints = 0;
	s_tour.spoilVeterans = FALSE;
	s_tour.spoilsTaken = 0;
}

static Bool validSpoil( Int spoil )
{
	return spoil > TOUR_SPOIL_NONE && spoil < TOUR_SPOIL_COUNT;
}

static Bool validGeneral( Int general )
{
	return general >= 0 && general < TOUR_GENERAL_COUNT;
}

static Int findGeneral( const AsciiString& key )
{
	for (Int i = 0; i < TOUR_GENERAL_COUNT; i++)
	{
		if (key.compareNoCase(s_generals[i].key) == 0)
			return i;
	}
	return -1;
}

static UnsignedInt newSeed()
{
	UnsignedInt seed = (UnsignedInt)timeGetTime() * 2654435761u;
	return seed != 0 ? seed : 1;
}

static void save();

static void ensureLoaded()
{
	if (s_tour.loaded)
		return;
	clearState();
	s_tour.loaded = TRUE;

	UserPreferences pref;
	pref.load(TourFileName);
	s_tour.status = pref.getInt("Status", TOUR_STATUS_NONE);
	s_tour.nation = pref.getInt("Nation", TOUR_NATION_NONE);
	if (s_tour.status == TOUR_STATUS_NONE || s_tour.nation < 0 || s_tour.nation >= TOUR_NATION_COUNT)
	{
		clearState();
		return;
	}
	s_tour.difficulty = pref.getInt("Difficulty", DIFFICULTY_NORMAL);
	s_tour.battles = pref.getInt("Battles", 0);
	s_tour.seed = (UnsignedInt)pref.getInt("Seed", 0);
	s_tour.pendingTarget = findGeneral(pref.getAsciiString("PendingTarget", AsciiString::TheEmptyString));
	s_tour.pendingDeployed = findGeneral(pref.getAsciiString("PendingGeneral", AsciiString::TheEmptyString));
	for (Int i = 0; i < TOUR_GENERAL_COUNT; i++)
	{
		AsciiString key;
		key.format("Lost_%s", s_generals[i].key);
		s_tour.alive[i] = pref.getInt(key, 0) == 0;
		key.format("Beaten_%s", s_generals[i].key);
		s_tour.beaten[i] = pref.getInt(key, 0) != 0;
	}
	for (Int k = 0; k < 2; k++)
	{
		AsciiString key;
		key.format("SpoilOffer%d", k);
		s_tour.spoilOffer[k] = pref.getInt(key, TOUR_SPOIL_NONE);
		if (!validSpoil(s_tour.spoilOffer[k]))
			s_tour.spoilOffer[k] = TOUR_SPOIL_NONE;
	}
	if (s_tour.spoilOffer[0] == TOUR_SPOIL_NONE || s_tour.spoilOffer[1] == TOUR_SPOIL_NONE)
		s_tour.spoilOffer[0] = s_tour.spoilOffer[1] = TOUR_SPOIL_NONE;
	s_tour.spoilMoney = pref.getInt("SpoilMoney", 0);
	s_tour.spoilPoints = pref.getInt("SpoilPoints", 0);
	s_tour.spoilVeterans = pref.getInt("SpoilVeterans", 0) != 0;
	s_tour.spoilsTaken = pref.getInt("SpoilsTaken", 0);
	if (s_tour.seed == 0)
	{
		// a tour from before the draft
		s_tour.seed = newSeed();
		save();
	}
}

static void save()
{
	UserPreferences pref;
	pref.load(TourFileName);
	pref.clear();
	pref.setInt("Status", s_tour.status);
	pref.setInt("Nation", s_tour.nation);
	pref.setInt("Difficulty", s_tour.difficulty);
	pref.setInt("Battles", s_tour.battles);
	pref.setInt("Seed", (Int)s_tour.seed);
	pref.setAsciiString("PendingTarget", validGeneral(s_tour.pendingTarget) ? s_generals[s_tour.pendingTarget].key : "");
	pref.setAsciiString("PendingGeneral", validGeneral(s_tour.pendingDeployed) ? s_generals[s_tour.pendingDeployed].key : "");
	for (Int i = 0; i < TOUR_GENERAL_COUNT; i++)
	{
		AsciiString key;
		key.format("Lost_%s", s_generals[i].key);
		pref.setInt(key, s_tour.alive[i] ? 0 : 1);
		key.format("Beaten_%s", s_generals[i].key);
		pref.setInt(key, s_tour.beaten[i] ? 1 : 0);
	}
	pref.setInt("SpoilOffer0", s_tour.spoilOffer[0]);
	pref.setInt("SpoilOffer1", s_tour.spoilOffer[1]);
	pref.setInt("SpoilMoney", s_tour.spoilMoney);
	pref.setInt("SpoilPoints", s_tour.spoilPoints);
	pref.setInt("SpoilVeterans", s_tour.spoilVeterans ? 1 : 0);
	pref.setInt("SpoilsTaken", s_tour.spoilsTaken);
	pref.write();
}

//-------------------------------------------------------------------------------------------------
// data access
//-------------------------------------------------------------------------------------------------
Int tourGeneralCount()
{
	return TOUR_GENERAL_COUNT;
}

const TourGeneralInfo& tourGeneral( Int index )
{
	DEBUG_ASSERTCRASH(validGeneral(index), ("bad tour general %d", index));
	return s_generals[validGeneral(index) ? index : 0];
}

Int tourRosterGeneral( Int nation, Int rosterSlot )
{
	Int n = 0;
	for (Int i = 0; i < TOUR_GENERAL_COUNT; i++)
	{
		if (s_generals[i].nation == nation)
		{
			if (n == rosterSlot)
				return i;
			n++;
		}
	}
	return -1;
}

Bool isTourCampaignName( const AsciiString& campaignName )
{
	return campaignName.startsWithNoCase("TOUR_");
}

AsciiString tourCampaignName( Int general )
{
	AsciiString name;
	name.format("TOUR_%s", tourGeneral(general).key);
	return name;
}

//-------------------------------------------------------------------------------------------------
// state access
//-------------------------------------------------------------------------------------------------
TourStatus tourStatus()	{ ensureLoaded(); return (TourStatus)s_tour.status; }
Int tourNation()				{ ensureLoaded(); return s_tour.nation; }
Int tourDifficulty()		{ ensureLoaded(); return s_tour.difficulty; }
Int tourBattles()				{ ensureLoaded(); return s_tour.battles; }

Bool tourIsAlive( Int general )
{
	ensureLoaded();
	return validGeneral(general) && s_tour.alive[general];
}

Bool tourIsBeaten( Int general )
{
	ensureLoaded();
	return validGeneral(general) && s_tour.beaten[general];
}

Int tourLivesLeft()
{
	ensureLoaded();
	Int lives = 0;
	for (Int r = 0; r < TOUR_ROSTER_SIZE; r++)
	{
		if (tourIsAlive(tourRosterGeneral(s_tour.nation, r)))
			lives++;
	}
	return lives;
}

static Bool isRegularTarget( Int nation, Int general )
{
	return nation >= 0 && nation < TOUR_NATION_COUNT && general != TOUR_LEANG
		&& s_generals[general].hasMap && s_targetPos[nation][general].theater != nullptr;
}

Int tourTargetsTotal()
{
	ensureLoaded();
	Int n = 0;
	for (Int i = 0; i < TOUR_GENERAL_COUNT; i++)
	{
		if (isRegularTarget(s_tour.nation, i))
			n++;
	}
	return n;
}

Int tourTargetsLeft()
{
	ensureLoaded();
	Int n = 0;
	for (Int i = 0; i < TOUR_GENERAL_COUNT; i++)
	{
		if (isRegularTarget(s_tour.nation, i) && !s_tour.beaten[i])
			n++;
	}
	return n;
}

Bool tourIsFinaleUnlocked()
{
	return tourStatus() != TOUR_STATUS_NONE && tourTargetsLeft() == 0;
}

Int tourListTargets( Int *generals, Int maxCount )
{
	ensureLoaded();
	Int n = 0;
	for (Int i = 0; i < TOUR_GENERAL_COUNT && n < maxCount; i++)
	{
		if (isRegularTarget(s_tour.nation, i) || (i == TOUR_LEANG && s_tour.nation >= 0))
			generals[n++] = i;
	}
	return n;
}

Bool tourIsTargetAvailable( Int general )
{
	if (tourStatus() != TOUR_STATUS_ACTIVE || !validGeneral(general) || s_tour.beaten[general])
		return FALSE;
	if (general == TOUR_LEANG)
		return tourIsFinaleUnlocked();
	return isRegularTarget(s_tour.nation, general);
}

Bool tourCanDeploy( Int general )
{
	if (tourStatus() != TOUR_STATUS_ACTIVE || !validGeneral(general))
		return FALSE;
	return s_generals[general].nation == s_tour.nation && s_tour.alive[general];
}

Int tourCounterGeneral( Int target )
{
	ensureLoaded();
	if (!validGeneral(target))
		return -1;
	for (Int i = 0; i < ARRAY_SIZE(s_counters); i++)
	{
		if (s_counters[i].nation == s_tour.nation && findGeneral(s_counters[i].target) == target)
			return findGeneral(s_counters[i].counter);
	}
	return -1;
}

AsciiString tourStrengthLabel( Int general )
{
	AsciiString label;
	if (validGeneral(general))
		label.format("TOUR:Strength_%s", s_generals[general].key);
	return label;
}

static UnsignedInt offerHash( Int target )
{
	UnsignedInt h = s_tour.seed ^ ((UnsignedInt)s_tour.battles * 0x9E3779B9u) ^ ((UnsignedInt)(target + 1) * 0x85EBCA6Bu);
	h ^= h >> 16;
	h *= 0x7FEB352Du;
	h ^= h >> 15;
	h *= 0x846CA68Bu;
	h ^= h >> 16;
	return h;
}

Bool tourIsOffered( Int target, Int general )
{
	if (!tourCanDeploy(general) || !validGeneral(target))
		return FALSE;
	Int alive[TOUR_ROSTER_SIZE];
	Int count = 0;
	for (Int r = 0; r < TOUR_ROSTER_SIZE; r++)
	{
		const Int g = tourRosterGeneral(s_tour.nation, r);
		if (tourCanDeploy(g))
			alive[count++] = g;
	}
	if (count <= 2)
		return TRUE;	// everyone left is offered

	const UnsignedInt h = offerHash(target);
	const Int counter = tourCounterGeneral(target);
	if (tourCanDeploy(counter))
	{
		// the counter, plus one of the other two
		if (general == counter)
			return TRUE;
		Int others[2];
		Int n = 0;
		for (Int i = 0; i < count; i++)
			if (alive[i] != counter && n < 2)
				others[n++] = alive[i];
		return general == others[h % 2];
	}
	// no counter (Gen. Leang, or he is out): two of the three
	return general != alive[h % 3];
}

Bool tourTargetPosition( Int nation, Int general, Int *x, Int *y )
{
	if (nation < 0 || nation >= TOUR_NATION_COUNT || !validGeneral(general))
		return FALSE;
	const TourTargetPos& p = s_targetPos[nation][general];
	if (p.theater == nullptr)
		return FALSE;
	*x = p.x;
	*y = p.y;
	return TRUE;
}

const char *tourTargetTheaterLabel( Int nation, Int general )
{
	if (nation < 0 || nation >= TOUR_NATION_COUNT || !validGeneral(general))
		return nullptr;
	return s_targetPos[nation][general].theater;
}

//-------------------------------------------------------------------------------------------------
// changes
//-------------------------------------------------------------------------------------------------
void tourStart( Int nation, Int difficulty )
{
	ensureLoaded();
	clearState();
	s_tour.status = TOUR_STATUS_ACTIVE;
	s_tour.nation = nation;
	s_tour.difficulty = difficulty;
	s_tour.seed = newSeed();
	save();
}

void tourReset()
{
	ensureLoaded();
	clearState();
	save();
}

void tourResetAllProgress()
{
	tourReset();
	// only the mod's own keys: vanilla honors and medals stay
	SkirmishBattleHonors stats;
	Bool changed = FALSE;
	PreferenceMap::iterator it = stats.begin();
	while (it != stats.end())
	{
		if (it->first.startsWith("ChallengeComplete_") || it->first.startsWith("TourComplete_"))
		{
			stats.erase(it++);
			changed = TRUE;
		}
		else
		{
			++it;
		}
	}
	if (changed)
		stats.write();
}

//-------------------------------------------------------------------------------------------------
// spoils of war
//-------------------------------------------------------------------------------------------------
Int tourReviveGeneral()
{
	ensureLoaded();
	for (Int r = 0; r < TOUR_ROSTER_SIZE; r++)
	{
		const Int g = tourRosterGeneral(s_tour.nation, r);
		if (validGeneral(g) && !s_tour.alive[g])
			return g;
	}
	return -1;
}

/// two different rewards for the battle just won (from the tour's seed, so they don't reroll)
static void rollSpoils()
{
	Int pool[TOUR_SPOIL_COUNT];
	Int count = 0;
	pool[count++] = TOUR_SPOIL_MONEY;
	if (!s_tour.spoilVeterans)
		pool[count++] = TOUR_SPOIL_VETERANS;
	pool[count++] = TOUR_SPOIL_POINTS;

	const UnsignedInt h = offerHash(0x5B011u);
	if (tourReviveGeneral() >= 0)
	{
		// a fallen general's return against one of the others
		s_tour.spoilOffer[0] = TOUR_SPOIL_REVIVE;
		s_tour.spoilOffer[1] = pool[h % count];
		return;
	}
	const Int a = h % count;
	const Int b = (a + 1 + (h / count) % (count - 1)) % count;
	s_tour.spoilOffer[0] = pool[a < b ? a : b];
	s_tour.spoilOffer[1] = pool[a < b ? b : a];
}

Bool tourHasSpoilsChoice()
{
	ensureLoaded();
	return s_tour.status == TOUR_STATUS_ACTIVE && validSpoil(s_tour.spoilOffer[0]) && validSpoil(s_tour.spoilOffer[1]);
}

Int tourSpoilOffer( Int i )
{
	if (!tourHasSpoilsChoice() || i < 0 || i > 1)
		return TOUR_SPOIL_NONE;
	return s_tour.spoilOffer[i];
}

void tourTakeSpoil( Int i )
{
	const Int spoil = tourSpoilOffer(i);
	switch (spoil)
	{
		case TOUR_SPOIL_MONEY: s_tour.spoilMoney++; break;
		case TOUR_SPOIL_POINTS: s_tour.spoilPoints++; break;
		case TOUR_SPOIL_VETERANS: s_tour.spoilVeterans = TRUE; break;
		case TOUR_SPOIL_REVIVE:
		{
			const Int g = tourReviveGeneral();
			if (g >= 0)
				s_tour.alive[g] = TRUE;
			break;
		}
		default: return;
	}
	s_tour.spoilsTaken++;
	s_tour.spoilOffer[0] = s_tour.spoilOffer[1] = TOUR_SPOIL_NONE;
	save();
}

Int tourSpoilMoney()		{ ensureLoaded(); return s_tour.spoilMoney * TOUR_SPOIL_MONEY_AMOUNT; }
Int tourSpoilPoints()		{ ensureLoaded(); return s_tour.spoilPoints; }
Bool tourSpoilVeterans()	{ ensureLoaded(); return s_tour.spoilVeterans; }

Bool tourBattleSpoils( Int *money, Int *points, Bool *veterans )
{
	if (!tourHasPendingBattle())
		return FALSE;
	*money = tourSpoilMoney();
	*points = tourSpoilPoints();
	*veterans = tourSpoilVeterans();
	return *money > 0 || *points > 0 || *veterans;
}

//-------------------------------------------------------------------------------------------------
// enemy traits
//-------------------------------------------------------------------------------------------------
Int tourSpoilsTaken()	{ ensureLoaded(); return s_tour.spoilsTaken; }

UnsignedInt tourTargetTraits( Int target )
{
	ensureLoaded();
	if (s_tour.status == TOUR_STATUS_NONE || !validGeneral(target))
		return 0;
	// the order the target gains traits in: a shuffle from the tour's seed and the target
	Int order[TOUR_TRAIT_COUNT];
	for (Int i = 0; i < TOUR_TRAIT_COUNT; i++)
		order[i] = i;
	UnsignedInt h = s_tour.seed ^ ((UnsignedInt)(target + 1) * 0x27D4EB2Fu) ^ 0x7A11u;
	for (Int i = TOUR_TRAIT_COUNT - 1; i > 0; i--)
	{
		h ^= h >> 15;
		h *= 0x2C1B3C6Du;
		h ^= h >> 12;
		const Int j = (Int)(h % (UnsignedInt)(i + 1));
		const Int t = order[i];
		order[i] = order[j];
		order[j] = t;
	}
	Int count = (target == TOUR_LEANG ? 2 : 1) + s_tour.spoilsTaken / 2;
	if (count > TOUR_TRAIT_COUNT)
		count = TOUR_TRAIT_COUNT;
	UnsignedInt traits = 0;
	for (Int i = 0; i < count; i++)
		traits |= 1u << order[i];
	return traits;
}

UnsignedInt tourBattleEnemyTraits()
{
	if (!tourHasPendingBattle())
		return 0;
	return tourTargetTraits(s_tour.pendingTarget);
}

void tourBeginBattle( Int target, Int deployed )
{
	ensureLoaded();
	s_tour.pendingTarget = target;
	s_tour.pendingDeployed = deployed;
	save();
}

Bool tourHasPendingBattle()
{
	ensureLoaded();
	return s_tour.status == TOUR_STATUS_ACTIVE && validGeneral(s_tour.pendingTarget) && validGeneral(s_tour.pendingDeployed);
}

void tourResolvePendingBattle( Bool victory )
{
	if (!tourHasPendingBattle())
		return;

	const Int target = s_tour.pendingTarget;
	const Int deployed = s_tour.pendingDeployed;
	s_tour.pendingTarget = -1;
	s_tour.pendingDeployed = -1;
	s_tour.battles++;

	if (victory)
	{
		s_tour.beaten[target] = TRUE;
		if (target != TOUR_LEANG)
			rollSpoils();
		if (target == TOUR_LEANG)
		{
			s_tour.status = TOUR_STATUS_WON;
			// remember the best finished tour per nation
			SkirmishBattleHonors stats;
			AsciiString key;
			key.format("TourComplete_%d", s_tour.nation);
			if (stats.getInt(key, -1) < s_tour.difficulty)
			{
				stats.setInt(key, s_tour.difficulty);
				stats.write();
			}
		}
	}
	else
	{
		s_tour.alive[deployed] = FALSE;
		if (tourLivesLeft() == 0)
			s_tour.status = TOUR_STATUS_LOST;
	}
	save();
}
