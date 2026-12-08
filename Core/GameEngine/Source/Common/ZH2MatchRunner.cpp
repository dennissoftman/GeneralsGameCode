// FILE: ZH2MatchRunner.cpp ///////////////////////////////////////////////////////////////////////
// ZH2: headless AI-vs-AI skirmish matches. See ZH2MatchRunner.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/ZH2MatchRunner.h"

#include "GameClient/ClientInstance.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/Money.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/RandomValue.h"
#include "Common/Recorder.h"
#include "Common/ScoreKeeper.h"
#include "GameClient/MapUtil.h"
#include "Common/ThingTemplate.h"
#include "GameClient/CampaignManager.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/Object.h"
#include "GameLogic/ZH2AI.h"
#include "GameLogic/ZH2MapAnalysis.h"
#include "GameLogic/VictoryConditions.h"
#include "GameNetwork/GameInfo.h"

#include <vector>

namespace
{
	struct ZH2MatchPlayer
	{
		AsciiString faction;	///< as given ("random" allowed)
		Int templateNum;
		SlotState difficulty;
		Int team;				///< -1 = free for all
	};

	struct ZH2MatchSpec
	{
		AsciiString map;
		std::vector<ZH2MatchPlayer> players;
		Int seed;
		Int cash;
		Int minutes;
		AsciiString out;
		AsciiString replay;
		AsciiString trace;
		Bool superweaponsLimited;
		AsciiString campaign;		///< campaign mission instead of a skirmish (profiling)
		AsciiString mission;
		GameDifficulty difficulty;
	};

	Bool s_requested = FALSE;
	AsciiString s_specText;

	const char *difficultyName( SlotState s )
	{
		switch (s)
		{
			case SLOT_EASY_AI: return "easy";
			case SLOT_MED_AI: return "normal";
			case SLOT_BRUTAL_AI: return "hard";
			default: return "?";
		}
	}

	// "Maps\USA01.map" -> "Maps\USA01\USA01.map"
	AsciiString longMapPath( const AsciiString& shortPath )
	{
		AsciiString path = shortPath;
		AsciiString token;
		AsciiString result;
		path.nextToken( &token, "\\/" );
		while (!token.endsWithNoCase( ".map" ) && !token.isEmpty())
		{
			result.concat( token );
			result.concat( '\\' );
			path.nextToken( &token, "\\/" );
		}
		if (!token.endsWithNoCase( ".map" ))
			return shortPath;
		token.truncateBy( 4 );
		result.concat( token );
		result.concat( '\\' );
		result.concat( token );
		result.concat( ".map" );
		return result;
	}

	Bool fail( const char *what, const char *detail )
	{
		printf( "zh2match: %s%s%s\n", what, detail ? ": " : "", detail ? detail : "" );
		fflush( stdout );
		return FALSE;
	}

	Bool parseSpec( ZH2MatchSpec& spec )
	{
		spec.seed = (Int)GetTickCount();
		spec.cash = 10000;
		spec.minutes = 60;
		spec.superweaponsLimited = FALSE;
		spec.difficulty = DIFFICULTY_NORMAL;

		AsciiString rest = s_specText;
		AsciiString pair;
		while (rest.nextToken( &pair, ";" ))
		{
			pair.trim();
			if (pair.isEmpty())
				continue;
			const char *eq = strchr( pair.str(), '=' );
			if (eq == nullptr)
				return fail( "expected key=value", pair.str() );
			AsciiString key;
			key.set( pair.str(), (Int)(eq - pair.str()) );
			key.trim();
			AsciiString value = eq + 1;
			value.trim();

			if (key.compareNoCase( "map" ) == 0)
				spec.map = value;
			else if (key.compareNoCase( "seed" ) == 0)
				spec.seed = atoi( value.str() );
			else if (key.compareNoCase( "cash" ) == 0)
				spec.cash = atoi( value.str() );
			else if (key.compareNoCase( "minutes" ) == 0)
				spec.minutes = atoi( value.str() );
			else if (key.compareNoCase( "out" ) == 0)
				spec.out = value;
			else if (key.compareNoCase( "replay" ) == 0)
				spec.replay = value;
			else if (key.compareNoCase( "trace" ) == 0)
				spec.trace = value;
			else if (key.compareNoCase( "campaign" ) == 0)
				spec.campaign = value;
			else if (key.compareNoCase( "mission" ) == 0)
				spec.mission = value;
			else if (key.compareNoCase( "difficulty" ) == 0)
				spec.difficulty = value.compareNoCase( "easy" ) == 0 ? DIFFICULTY_EASY
					: (value.compareNoCase( "hard" ) == 0 ? DIFFICULTY_HARD : DIFFICULTY_NORMAL);
			else if (key.compareNoCase( "superweapons" ) == 0)
				spec.superweaponsLimited = atoi( value.str() ) == 0;
			else if (key.compareNoCase( "players" ) == 0)
			{
				AsciiString list = value;
				AsciiString entry;
				while (list.nextToken( &entry, "," ))
				{
					entry.trim();
					AsciiString part;
					ZH2MatchPlayer p;
					p.team = -1;
					p.difficulty = SLOT_BRUTAL_AI;
					entry.nextToken( &part, ":" );
					p.faction = part;
					if (p.faction.compareNoCase( "random" ) == 0)
						p.templateNum = PLAYERTEMPLATE_RANDOM;
					else
					{
						p.templateNum = ThePlayerTemplateStore->getTemplateNumByName( p.faction );
						if (p.templateNum < 0)
							return fail( "unknown faction", p.faction.str() );
					}
					if (entry.nextToken( &part, ":" ))
					{
						if (part.compareNoCase( "easy" ) == 0) p.difficulty = SLOT_EASY_AI;
						else if (part.compareNoCase( "normal" ) == 0 || part.compareNoCase( "medium" ) == 0) p.difficulty = SLOT_MED_AI;
						else if (part.compareNoCase( "hard" ) == 0 || part.compareNoCase( "brutal" ) == 0) p.difficulty = SLOT_BRUTAL_AI;
						else return fail( "unknown difficulty", part.str() );
					}
					if (entry.nextToken( &part, ":" ))
						p.team = atoi( part.str() ) - 1;
					spec.players.push_back( p );
				}
			}
			else
				return fail( "unknown key", key.str() );
		}

		if (spec.campaign.isEmpty())
		{
			if (spec.map.isEmpty())
				return fail( "no map", nullptr );
			if (spec.players.size() < 2 || spec.players.size() > MAX_SLOTS - 1)
				return fail( "need 2 to 7 players", nullptr );
		}
		if (spec.minutes <= 0)
			spec.minutes = 60;
		if (spec.out.isEmpty())
		{
			spec.out = TheGlobalData->getPath_UserData();
			spec.out.concat( "ZH2Matches.jsonl" );
		}
		return TRUE;
	}

	const MapMetaData *findMap( AsciiString& map )
	{
		if (TheMapCache == nullptr)
			return nullptr;
		const MapMetaData *md = TheMapCache->findMap( map );
		if (md == nullptr)
		{
			AsciiString longPath = longMapPath( map );
			md = TheMapCache->findMap( longPath );
			if (md)
				map = longPath;
		}
		return md;
	}

	// The skirmish menu's start, without the menu: slot 0 is an observer, the AIs fill the next slots.
	Bool setUpGame( const ZH2MatchSpec& spec, const MapMetaData *md )
	{
		if (TheSkirmishGameInfo == nullptr)
			TheSkirmishGameInfo = NEW SkirmishGameInfo;
		TheSkirmishGameInfo->init();
		TheSkirmishGameInfo->clearSlotList();
		TheSkirmishGameInfo->reset();
		TheSkirmishGameInfo->setLocalIP( TheSkirmishGameInfo->getSlot(0)->getIP() );
		TheSkirmishGameInfo->enterGame();

		GameSlot observer;
		observer.setState( SLOT_PLAYER, UnicodeString(L"ZH2 Match") );
		observer.setPlayerTemplate( PLAYERTEMPLATE_OBSERVER );
		observer.setStartPos( -1 );
		TheSkirmishGameInfo->setSlot( 0, observer );

		Int i;
		for (i = 0; i < (Int)spec.players.size(); ++i)
		{
			GameSlot ai;
			ai.setState( spec.players[i].difficulty );
			ai.setPlayerTemplate( spec.players[i].templateNum );
			ai.setColor( i );
			ai.setStartPos( -1 );
			ai.setTeamNumber( spec.players[i].team );
			TheSkirmishGameInfo->setSlot( i + 1, ai );
		}
		for (i = (Int)spec.players.size() + 1; i < MAX_SLOTS; ++i)
		{
			GameSlot closed;
			closed.setState( SLOT_CLOSED );
			TheSkirmishGameInfo->setSlot( i, closed );
		}

		Money cash;
		cash.init();
		cash.deposit( (UnsignedInt)spec.cash, FALSE, FALSE );
		TheSkirmishGameInfo->setStartingCash( cash );
		TheSkirmishGameInfo->setSuperweaponRestriction( spec.superweaponsLimited ? 1 : 0 );
		TheSkirmishGameInfo->setSeed( spec.seed );
		TheSkirmishGameInfo->setMap( spec.map );
		TheSkirmishGameInfo->setMapCRC( md->m_CRC );
		TheSkirmishGameInfo->setMapSize( md->m_filesize );

		TheWritableGlobalData->m_mapName = spec.map;
		TheWritableGlobalData->m_pendingFile = spec.map;
		TheSkirmishGameInfo->startGame( 0 );
		InitRandom( spec.seed );

		// Straight into the command list, like replay simulation: the message stream isn't updated here.
		GameMessage *msg = newInstance(GameMessage)( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument( GAME_SKIRMISH );
		msg->appendIntegerArgument( DIFFICULTY_NORMAL );
		msg->appendIntegerArgument( 0 );
		msg->appendIntegerArgument( 1000 );	// FPS limit; unused, the loop runs the logic as fast as it can
		TheCommandList->appendMessage( msg );
		return TRUE;
	}

	// A campaign mission, started like the campaign menu does; the human player gives no orders.
	Bool setUpCampaign( const ZH2MatchSpec& spec )
	{
		TheCampaignManager->setCampaignAndMission( spec.campaign, spec.mission );
		if (TheCampaignManager->getCurrentMission() == nullptr)
			return fail( "unknown campaign or mission", spec.campaign.str() );
		TheCampaignManager->setGameDifficulty( spec.difficulty );
		TheScriptEngine->setGlobalDifficulty( spec.difficulty );
		TheWritableGlobalData->m_pendingFile = TheCampaignManager->getCurrentMap();
		InitRandom( spec.seed );

		GameMessage *msg = newInstance(GameMessage)( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument( GAME_SINGLE_PLAYER );
		msg->appendIntegerArgument( spec.difficulty );
		msg->appendIntegerArgument( TheCampaignManager->getRankPoints() );
		msg->appendIntegerArgument( 1000 );
		TheCommandList->appendMessage( msg );
		return TRUE;
	}

	// The logic puts its CRCs (and any other network message) into the message stream, which a normal game
	// passes on to the command list every frame. Do that here, so the replay records them.
	// Messages from before the match is loaded are dropped (keep = FALSE): with no shell map, the stand-in
	// local player of that update posts MSG_ENABLE_RETALIATION_MODE, which would be recorded on frame 0
	// and, in the replay, run before the map loads, one AIGroup ID earlier than here: a frame-0 desync.
	void passMessagesOn( Bool keep )
	{
		GameMessage *msg = TheMessageStream->getFirstMessage();
		while (msg)
		{
			GameMessage *next = msg->next();
			TheMessageStream->removeMessage( msg );
			if (keep && msg->getType() > GameMessage::MSG_BEGIN_NETWORK_MESSAGES && msg->getType() < GameMessage::MSG_END_NETWORK_MESSAGES)
				TheCommandList->appendMessage( msg );
			else
				deleteInstance( msg );
			msg = next;
		}
	}

	// One JSON line per AI player and game minute: money, debt, income, power and what it owns.
	void writeTrace( const ZH2MatchSpec& spec, UnsignedInt frame )
	{
		FILE *f = fopen( spec.trace.str(), "a" );
		if (f == nullptr)
			return;
		for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
		{
			Player *p = ThePlayerList->getNthPlayer( i );
			const Int slotIndex = p ? ThePlayerList->getSlotIndex( p->getPlayerIndex() ) : -1;
			if (slotIndex < 1 || slotIndex > (Int)spec.players.size())
				continue;
			std::vector< std::pair<const ThingTemplate *, Int> > owned;
			for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
			{
				if (o->getControllingPlayer() != p || o->isEffectivelyDead())
					continue;
				size_t k = 0;
				while (k < owned.size() && owned[k].first != o->getTemplate())
					++k;
				if (k == owned.size())
					owned.push_back( std::make_pair( o->getTemplate(), 0 ) );
				++owned[k].second;
			}
			ScoreKeeper *s = p->getScoreKeeper();
			const PlayerTemplate *pt = p->getPlayerTemplate();
			fprintf( f, "{\"seed\":%d,\"min\":%u,\"slot\":%d,\"faction\":\"%s\",\"money\":%u,\"debt\":%u,\"earned\":%d,\"spent\":%d,"
				"\"powerProd\":%d,\"powerUse\":%d,\"objects\":{",
				spec.seed, frame / (60 * LOGICFRAMES_PER_SECOND), slotIndex, pt ? pt->getName().str() : "?",
				p->getMoney()->countMoney(), zh2GetAIDebt( p->getPlayerIndex() ), s->getTotalMoneyEarned(), s->getTotalMoneySpent(),
				p->getEnergy()->getProduction(), p->getEnergy()->getConsumption() );
			for (size_t k = 0; k < owned.size(); ++k)
				fprintf( f, "%s\"%s\":%d", k ? "," : "", owned[k].first->getName().str(), owned[k].second );
			fprintf( f, "}}\n" );
		}
		fclose( f );
	}

	void writeResult( const ZH2MatchSpec& spec, const char *result, UnsignedInt frames, DWORD wallMillis, const AsciiString& replay )
	{
		FILE *f = fopen( spec.out.str(), "a" );
		if (f == nullptr)
		{
			fail( "can't write results to", spec.out.str() );
			return;
		}
		AsciiString map = spec.map;
		AsciiString mapEscaped;
		for (const char *c = map.str(); *c; ++c)
		{
			if (*c == '\\' || *c == '"')
				mapEscaped.concat( '\\' );
			mapEscaped.concat( *c );
		}
		AsciiString replayEscaped;
		for (const char *r = replay.str(); *r; ++r)
		{
			if (*r == '\\' || *r == '"')
				replayEscaped.concat( '\\' );
			replayEscaped.concat( *r );
		}

		fprintf( f, "{\"map\":\"%s\",\"seed\":%d,\"result\":\"%s\",\"frames\":%u,\"gameMinutes\":%.2f,\"wallSeconds\":%.1f,\"replay\":\"%s\",\"players\":[",
			mapEscaped.str(), spec.seed, result, frames, frames / (60.0 * LOGICFRAMES_PER_SECOND), wallMillis / 1000.0, replayEscaped.str() );

		Bool first = TRUE;
		for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
		{
			Player *p = ThePlayerList->getNthPlayer( i );
			if (p == nullptr)
				continue;
			const Int slotIndex = ThePlayerList->getSlotIndex( p->getPlayerIndex() );
			if (slotIndex < 1 || slotIndex > (Int)spec.players.size())
				continue;	// the observer, civilians, neutral
			const ZH2MatchPlayer& sp = spec.players[slotIndex - 1];
			ScoreKeeper *s = p->getScoreKeeper();
			const PlayerTemplate *pt = p->getPlayerTemplate();
			fprintf( f, "%s{\"slot\":%d,\"faction\":\"%s\",\"difficulty\":\"%s\",\"team\":%d,\"won\":%s,\"defeated\":%s,"
				"\"unitsBuilt\":%d,\"unitsLost\":%d,\"unitsKilled\":%d,\"buildingsBuilt\":%d,\"buildingsLost\":%d,\"buildingsKilled\":%d,"
				"\"moneyEarned\":%d,\"moneySpent\":%d,\"buildingsCaptured\":%d,\"techCaptured\":%d}",
				first ? "" : ",", slotIndex, pt ? pt->getName().str() : sp.faction.str(), difficultyName( sp.difficulty ), sp.team + 1,
				TheVictoryConditions->hasAchievedVictory( p ) ? "true" : "false",
				TheVictoryConditions->hasSinglePlayerBeenDefeated( p ) ? "true" : "false",
				s->getTotalUnitsBuilt(), s->getTotalUnitsLost(), s->getTotalUnitsDestroyed(),
				s->getTotalBuildingsBuilt(), s->getTotalBuildingsLost(), s->getTotalBuildingsDestroyed(),
				s->getTotalMoneyEarned(), s->getTotalMoneySpent(),
				s->getTotalFactionBuildingsCaptured(), s->getTotalTechBuildingsCaptured() );
			first = FALSE;
		}
		fprintf( f, "]}\n" );
		fclose( f );
	}
}

//-------------------------------------------------------------------------------------------------
Int parseZH2Match( char *args[], int num )
{
	if (num > 1)
	{
		s_requested = TRUE;
		s_specText = args[1];
		TheWritableGlobalData->m_playIntro = FALSE;
		TheWritableGlobalData->m_playSizzle = FALSE;
		TheWritableGlobalData->m_shellMapOn = FALSE;
		// several matches at once, next to a running game
		rts::ClientInstance::setMultiInstance( TRUE );
		rts::ClientInstance::skipPrimaryInstance();
		return 2;
	}
	return 1;
}

Bool zh2MatchRequested()
{
	return s_requested;
}

//-------------------------------------------------------------------------------------------------
Int zh2RunMatch()
{
	if (!TheGlobalData->m_headless)
	{
		fail( "-zh2match needs -headless", nullptr );
		return 2;
	}
	ZH2MatchSpec spec;
	if (!parseSpec( spec ))
		return 2;
	const DWORD start = GetTickCount();
	if (spec.campaign.isNotEmpty())
	{
		if (!setUpCampaign( spec ))
			return 2;
		spec.map = TheCampaignManager->getCurrentMap();
		printf( "zh2match: campaign %s %s (%s), seed %d\n", spec.campaign.str(), spec.mission.str(), spec.map.str(), spec.seed );
		fflush( stdout );
	}
	else
	{
		const MapMetaData *md = findMap( spec.map );
		if (md == nullptr)
		{
			fail( "map not found", spec.map.str() );
			return 2;
		}
		if (!md->m_isMultiplayer || (Int)spec.players.size() > md->m_numPlayers)
		{
			fail( "the map isn't a skirmish map for that many players", spec.map.str() );
			return 2;
		}

		printf( "zh2match: %s, %d players, seed %d\n", spec.map.str(), (Int)spec.players.size(), spec.seed );
		fflush( stdout );
		setUpGame( spec, md );
	}

	const UnsignedInt limit = (UnsignedInt)spec.minutes * 60 * LOGICFRAMES_PER_SECOND;
	const char *result = nullptr;
	Int updatesBeforeGame = 0;
	Int updates = 0;
	for (;;)
	{
		// update 1 handles MSG_NEW_GAME and update 2 loads the map; keep what the logic posts from then on
		passMessagesOn( updates >= 2 );
		TheGameLogic->UPDATE();
		++updates;
		if (!TheGameLogic->isInGame())
		{
			if (++updatesBeforeGame > 100)
			{
				fail( "the game didn't start", spec.map.str() );
				return 3;
			}
			continue;
		}
		const UnsignedInt frame = TheGameLogic->getFrame();
		if (TheVictoryConditions->getEndFrame() != 0)
		{
			result = "win";
			break;
		}
		if (frame >= limit)
		{
			result = "timeout";
			break;
		}
		// ZH2_LANES_DUMP: work out the lanes once the start buildings are in place, so the dump is written
		// even on maps whose approach paths mean the scripts never ask for them
		if (frame == LOGICFRAMES_PER_SECOND && getenv( "ZH2_LANES_DUMP" ) != nullptr)
			zh2GetLanes( 0, 1 );
		if (spec.trace.isNotEmpty() && frame % (60 * LOGICFRAMES_PER_SECOND) == 0)
			writeTrace( spec, frame );
		if (frame % (5 * 60 * LOGICFRAMES_PER_SECOND) == 0 && frame > 0)
		{
			printf( "zh2match: game %u min, wall %lu s\n", frame / (60 * LOGICFRAMES_PER_SECOND), (GetTickCount() - start) / 1000 );
			fflush( stdout );
		}
	}

	const UnsignedInt frames = TheGameLogic->getFrame();
	const DWORD wall = GetTickCount() - start;

	// End the game the normal way, so the recorder writes and closes the replay.
	passMessagesOn( TRUE );
	TheCommandList->appendMessage( newInstance(GameMessage)( GameMessage::MSG_CLEAR_GAME_DATA ) );
	writeResult( spec, result, frames, wall, spec.replay );	// before the clear: it needs the players
	TheGameLogic->UPDATE();

	if (spec.replay.isNotEmpty())
	{
		AsciiString last = TheRecorder->getReplayDir();
		last.concat( TheRecorder->getLastReplayFileName() );
		last.concat( TheRecorder->getReplayExtention() );
		if (!CopyFile( last.str(), spec.replay.str(), FALSE ))
			fail( "can't copy the replay to", spec.replay.str() );
	}

	printf( "zh2match: %s after %.1f game minutes (%.1f s)\n", result, frames / (60.0 * LOGICFRAMES_PER_SECOND), wall / 1000.0 );
	fflush( stdout );
	return 0;
}
