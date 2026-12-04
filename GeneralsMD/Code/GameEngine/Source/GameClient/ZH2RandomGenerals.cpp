// FILE: ZH2RandomGenerals.cpp ////////////////////////////////////////////////////////////////////
// ZH2: skirmish Random that varies more, and Random USA / China / GLA. See ZH2RandomGenerals.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2RandomGenerals.h"

#include <random>
#include <time.h>
#include <vector>

#include "Common/PlayerTemplate.h"
#include "Common/SkirmishPreferences.h"
#include "GameClient/ChallengeGenerals.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GameText.h"
#include "GameNetwork/GameInfo.h"

namespace
{
	enum { HISTORY_SIZE = 12 };
	const Real SAME_GAME_WEIGHT = 0.1f;
	/// weight by place in the history (newest first): the AIs' picks, and your own (slot 0) apart, else
	/// the AIs' picks would fill the list and your general would barely vary more than before
	const Real AI_HISTORY_WEIGHT[] = { 0.3f, 0.3f, 0.3f, 0.6f, 0.6f, 0.6f, 0.6f, 0.6f };
	const Real YOUR_HISTORY_WEIGHT[] = { 0.15f, 0.4f, 0.4f, 0.7f, 0.7f };
	const char *const AI_HISTORY_KEY = "ZH2RandomHistory";
	const char *const YOUR_HISTORY_KEY = "ZH2RandomHistoryYou";

	Int s_nation[MAX_SLOTS] = { -1, -1, -1, -1, -1, -1, -1, -1 };

	/// a general Random may give: one the side list offers, minus locked ones (the Boss)
	Bool isCandidate( const PlayerTemplate *fac, const GameInfo *game )
	{
		if (fac == nullptr || fac->getStartingBuilding().isEmpty())
			return FALSE;
		if (game && game->oldFactionsOnly() && !fac->isOldFaction())
			return FALSE;
		const GeneralPersona *general = TheChallengeGenerals ? TheChallengeGenerals->getGeneralByTemplateName( fac->getName() ) : nullptr;
		return general == nullptr || general->isStartingEnabled();
	}

	/// the nations, in data order: the base sides that have a candidate and a string
	std::vector<AsciiString> nations( const GameInfo *game )
	{
		std::vector<AsciiString> out;
		for (Int i = 0; i < ThePlayerTemplateStore->getPlayerTemplateCount(); ++i)
		{
			const PlayerTemplate *fac = ThePlayerTemplateStore->getNthPlayerTemplate( i );
			if (!isCandidate( fac, game ) || fac->getBaseSide().isEmpty())
				continue;
			Bool seen = FALSE;
			for (size_t n = 0; n < out.size(); ++n)
				seen = seen || out[n] == fac->getBaseSide();
			if (seen)
				continue;
			AsciiString label;
			label.format( "GUI:ZH2Random%s", fac->getBaseSide().str() );
			Bool exists = FALSE;
			TheGameText->fetch( label, &exists );
			if (exists)
				out.push_back( fac->getBaseSide() );
		}
		return out;
	}

	std::vector<AsciiString> loadHistory( const SkirmishPreferences& prefs, const char *key )
	{
		std::vector<AsciiString> out;
		AsciiString rest = prefs.getAsciiString( key, AsciiString::TheEmptyString ), token;
		while (rest.nextToken( &token, "," ) && (Int)out.size() < HISTORY_SIZE)
			out.push_back( token );
		return out;
	}

	void saveHistory( SkirmishPreferences& prefs, const char *key, const std::vector<AsciiString>& history )
	{
		AsciiString s;
		for (size_t i = 0; i < history.size() && (Int)i < HISTORY_SIZE; ++i)
		{
			if (i > 0)
				s.concat( "," );
			s.concat( history[i] );
		}
		prefs.setAsciiString( key, s );
	}

	UnsignedInt clientSeed()
	{
		LARGE_INTEGER qpc;
		QueryPerformanceCounter( &qpc );
		return (UnsignedInt)qpc.LowPart ^ (UnsignedInt)qpc.HighPart ^ (UnsignedInt)GetTickCount() ^ (UnsignedInt)time( nullptr ) * 2654435761u;
	}
}

//-------------------------------------------------------------------------------------------------
void zh2AddRandomNationEntries( GameWindow *combo, const GameInfo *game, Color color )
{
	const std::vector<AsciiString> list = nations( game );
	for (size_t n = 0; n < list.size(); ++n)
	{
		AsciiString label;
		label.format( "GUI:ZH2Random%s", list[n].str() );
		const Int index = GadgetComboBoxAddEntry( combo, TheGameText->fetch( label ), color );
		GadgetComboBoxSetItemData( combo, index, (void *)(intptr_t)(ZH2_RANDOM_NATION_ITEM - (Int)n) );
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2RandomNationFromItem( Int itemData, Int *nation )
{
	if (itemData > ZH2_RANDOM_NATION_ITEM)
		return FALSE;
	*nation = ZH2_RANDOM_NATION_ITEM - itemData;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
Int zh2GetRandomNation( Int slot )
{
	return (slot >= 0 && slot < MAX_SLOTS) ? s_nation[slot] : -1;
}

void zh2SetRandomNation( Int slot, Int nation )
{
	if (slot >= 0 && slot < MAX_SLOTS)
		s_nation[slot] = nation;
}

//-------------------------------------------------------------------------------------------------
Int zh2SideItemForSlot( Int slot, Int playerTemplate )
{
	const Int nation = zh2GetRandomNation( slot );
	if (playerTemplate == PLAYERTEMPLATE_RANDOM && nation >= 0)
		return ZH2_RANDOM_NATION_ITEM - nation;
	return playerTemplate;
}

//-------------------------------------------------------------------------------------------------
void zh2LoadRandomNations( const SkirmishPreferences& prefs )
{
	AsciiString rest = prefs.getAsciiString( "ZH2RandomNations", AsciiString::TheEmptyString ), token;
	const Int count = (Int)nations( TheSkirmishGameInfo ).size();
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		Int nation = -1;
		if (rest.nextToken( &token, "," ))
			nation = atoi( token.str() );
		s_nation[i] = (nation >= 0 && nation < count) ? nation : -1;
	}
}

void zh2SaveRandomNations( SkirmishPreferences& prefs )
{
	AsciiString s;
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		AsciiString one;
		one.format( i == 0 ? "%d" : ",%d", s_nation[i] );
		s.concat( one );
	}
	prefs.setAsciiString( "ZH2RandomNations", s );
}

//-------------------------------------------------------------------------------------------------
void zh2ResolveRandomGenerals( GameInfo *game )
{
	if (game == nullptr)
		return;
	const std::vector<AsciiString> nationList = nations( game );
	SkirmishPreferences prefs;
	std::vector<AsciiString> aiHistory = loadHistory( prefs, AI_HISTORY_KEY );
	std::vector<AsciiString> yourHistory = loadHistory( prefs, YOUR_HISTORY_KEY );
	std::mt19937 rng( clientSeed() );
	Bool picked = FALSE;
	for (Int i = 0; i < MAX_SLOTS; ++i)
		if (GameSlot *slot = game->getSlot( i ))
			slot->zh2SetChoseRandom( FALSE );

	// slots with a nation first (they have fewer choices), then plain Random
	for (Int pass = 0; pass < 2; ++pass)
	{
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			GameSlot *slot = game->getSlot( i );
			if (slot == nullptr || !slot->isOccupied() || slot->getPlayerTemplate() != PLAYERTEMPLATE_RANDOM)
				continue;
			Int nation = zh2GetRandomNation( i );
			if (nation >= (Int)nationList.size())
				nation = -1;
			if ((pass == 0) != (nation >= 0))
				continue;
			std::vector<AsciiString>& history = i == game->getLocalSlotNum() ? yourHistory : aiHistory;
			const Real *historyWeight = i == game->getLocalSlotNum() ? YOUR_HISTORY_WEIGHT : AI_HISTORY_WEIGHT;
			const Int historyWeights = i == game->getLocalSlotNum() ? ARRAY_SIZE( YOUR_HISTORY_WEIGHT ) : ARRAY_SIZE( AI_HISTORY_WEIGHT );

			std::vector<Int> candidates;
			std::vector<Real> weights;
			Real total = 0.0f;
			for (Int t = 0; t < ThePlayerTemplateStore->getPlayerTemplateCount(); ++t)
			{
				const PlayerTemplate *fac = ThePlayerTemplateStore->getNthPlayerTemplate( t );
				if (!isCandidate( fac, game ) || (nation >= 0 && fac->getBaseSide() != nationList[nation]))
					continue;
				Real w = 1.0f;
				for (Int j = 0; j < MAX_SLOTS; ++j)
				{
					const GameSlot *other = game->getConstSlot( j );
					if (other && j != i && other->isOccupied() && other->getPlayerTemplate() == t)
						w *= SAME_GAME_WEIGHT;
				}
				for (Int h = 0; h < (Int)history.size() && h < historyWeights; ++h)
				{
					if (history[h] == fac->getName())
					{
						w *= historyWeight[h];
						break;
					}
				}
				candidates.push_back( t );
				weights.push_back( w );
				total += w;
			}
			if (candidates.empty())
				continue;	// the game's own Random takes it

			Real roll = std::uniform_real_distribution<Real>( 0.0f, total )( rng );
			size_t pick = 0;
			while (pick + 1 < candidates.size() && roll >= weights[pick])
				roll -= weights[pick++];
			const PlayerTemplate *fac = ThePlayerTemplateStore->getNthPlayerTemplate( candidates[pick] );
			DEBUG_LOG(("ZH2 random: slot %d nation %d -> %s", i, nation, fac->getName().str()));
			slot->setPlayerTemplate( candidates[pick] );
			slot->zh2SetChoseRandom( TRUE );
			history.insert( history.begin(), fac->getName() );
			if ((Int)history.size() > HISTORY_SIZE)
				history.resize( HISTORY_SIZE );
			picked = TRUE;
		}
	}
	if (picked)
	{
		saveHistory( prefs, AI_HISTORY_KEY, aiHistory );
		saveHistory( prefs, YOUR_HISTORY_KEY, yourHistory );
		prefs.UserPreferences::write();	// not SkirmishPreferences::write: that saves the setup, now resolved
	}
}
