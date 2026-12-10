/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: a LAN game started from the command line, for testing the network. See ZH2NetGame.h.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/ZH2NetGame.h"

#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/Money.h"
#include "Common/PlayerTemplate.h"
#include "Common/RandomValue.h"
#include "Common/Recorder.h"
#include "GameClient/ClientInstance.h"
#include "GameClient/MapUtil.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/VictoryConditions.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/NetworkInterface.h"
#include "GameNetwork/ZH2Net.h"
#include "GameNetwork/ZH2NetTransport.h"

#if defined(ZH2_HAS_GNS)
#include <steam/steamnetworkingsockets.h>
#include <steam/isteamnetworkingutils.h>
#endif

#include <algorithm>
#include <vector>

namespace
{
	struct NetGameAI
	{
		Int templateNum;
		SlotState difficulty;
		Int team;
	};

	struct NetGameSpec
	{
		AsciiString map;
		Int humans = 2;
		Int me = -1;
		std::vector<NetGameAI> ais;
		Int seed = 1;
		Int cash = 10000;
		Int minutes = 3;
		Int basePort = 8100;
		AsciiString replay;
		Int lagMs = 0;
		Real lossPercent = 0.0f;
		Int jitterMs = 0;
		Int speed = 0;	///< logic frames per second, 0 = normal (LAN lobby game speed)
		UnsignedInt desyncFrame = 0;
		UnsignedInt leaveFrame = 0;	///< the host (player 0) quits at this frame; the others go on with the next packet router
		AsciiString trace;
	};

	/// A plain game info (LANGameInfo needs TheLAN). All players are on 127.0.0.1 (GNS can't reach
	/// 127.0.0.2 and up on Windows), told apart by port, so the local slot can't come from the IP.
	class NetTestGameInfo : public SkirmishGameInfo
	{
	public:
		Int m_me = -1;
		virtual Int getLocalSlotNum() const override { return isInGame() ? m_me : -1; }
		virtual Bool amIHost() const override { return m_me == 0; }
	};

	Bool s_requested = FALSE;
	Real s_noteLatency = 0.0f;	// what the packet router measured last (seconds), see zh2NetGameNoteRunAhead
	Int s_noteRunAhead = 0;
	AsciiString s_specText;
	NetTestGameInfo *s_game = nullptr;

	Bool fail( const char *what, const char *detail )
	{
		printf( "zh2netgame: %s%s%s\n", what, detail ? ": " : "", detail ? detail : "" );
		fflush( stdout );
		return FALSE;
	}

	UnsignedInt loopbackIP( Int )
	{
		return 0x7f000001u;	// 127.0.0.1
	}

	Bool parseSpec( NetGameSpec& spec )
	{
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
			if (key.compareNoCase( "map" ) == 0) spec.map = value;
			else if (key.compareNoCase( "humans" ) == 0) spec.humans = atoi( value.str() );
			else if (key.compareNoCase( "me" ) == 0) spec.me = atoi( value.str() );
			else if (key.compareNoCase( "seed" ) == 0) spec.seed = atoi( value.str() );
			else if (key.compareNoCase( "cash" ) == 0) spec.cash = atoi( value.str() );
			else if (key.compareNoCase( "minutes" ) == 0) spec.minutes = atoi( value.str() );
			else if (key.compareNoCase( "baseport" ) == 0) spec.basePort = atoi( value.str() );
			else if (key.compareNoCase( "replay" ) == 0) spec.replay = value;
			else if (key.compareNoCase( "lag" ) == 0) spec.lagMs = atoi( value.str() );
			else if (key.compareNoCase( "loss" ) == 0) spec.lossPercent = (Real)atof( value.str() );
			else if (key.compareNoCase( "jitter" ) == 0) spec.jitterMs = atoi( value.str() );
			else if (key.compareNoCase( "speed" ) == 0) spec.speed = atoi( value.str() );
			else if (key.compareNoCase( "trace" ) == 0) spec.trace = value;
			else if (key.compareNoCase( "desync" ) == 0) spec.desyncFrame = (UnsignedInt)atoi( value.str() );
			else if (key.compareNoCase( "leave" ) == 0) spec.leaveFrame = (UnsignedInt)atoi( value.str() );
			else if (key.compareNoCase( "ai" ) == 0)
			{
				AsciiString list = value;
				AsciiString entry;
				while (list.nextToken( &entry, "," ))
				{
					entry.trim();
					AsciiString part;
					NetGameAI ai;
					ai.team = -1;
					ai.difficulty = SLOT_BRUTAL_AI;
					entry.nextToken( &part, ":" );
					ai.templateNum = ThePlayerTemplateStore->getTemplateNumByName( part );
					if (ai.templateNum < 0)
						return fail( "unknown faction", part.str() );
					if (entry.nextToken( &part, ":" ))
					{
						if (part.compareNoCase( "easy" ) == 0) ai.difficulty = SLOT_EASY_AI;
						else if (part.compareNoCase( "normal" ) == 0) ai.difficulty = SLOT_MED_AI;
						else if (part.compareNoCase( "hard" ) == 0) ai.difficulty = SLOT_BRUTAL_AI;
						else return fail( "unknown difficulty", part.str() );
					}
					if (entry.nextToken( &part, ":" ))
						ai.team = atoi( part.str() ) - 1;
					spec.ais.push_back( ai );
				}
			}
			else
				return fail( "unknown key", key.str() );
		}
		if (spec.map.isEmpty())
			return fail( "no map", nullptr );
		if (spec.humans < 2 || spec.humans > MAX_SLOTS || spec.me < 0 || spec.me >= spec.humans)
			return fail( "humans must be 2-8 and me one of them", nullptr );
		if (spec.humans + (Int)spec.ais.size() > MAX_SLOTS || spec.ais.size() < 2)
			return fail( "need 2 or more AIs and at most 8 slots", nullptr );
		return TRUE;
	}

	const MapMetaData *findMap( AsciiString& map )
	{
		if (TheMapCache == nullptr)
			return nullptr;
		TheMapCache->updateCache();
		return TheMapCache->findMap( map );
	}

	void setUpGame( const NetGameSpec& spec, const MapMetaData *md )
	{
		s_game = NEW NetTestGameInfo;
		s_game->m_me = spec.me;
		s_game->init();
		s_game->clearSlotList();
		s_game->reset();
		s_game->setLocalIP( loopbackIP( spec.me ) );
		s_game->enterGame();

		Int slot = 0;
		for (Int i = 0; i < spec.humans; ++i, ++slot)
		{
			GameSlot human;
			UnicodeString name;
			name.format( L"Net%d", i );
			human.setState( SLOT_PLAYER, name, loopbackIP( i ) );
			human.setPort( (UnsignedShort)(spec.basePort + i) );
			human.setPlayerTemplate( PLAYERTEMPLATE_OBSERVER );
			human.setStartPos( -1 );
			s_game->setSlot( slot, human );
		}
		for (size_t i = 0; i < spec.ais.size(); ++i, ++slot)
		{
			GameSlot ai;
			ai.setState( spec.ais[i].difficulty );
			ai.setPlayerTemplate( spec.ais[i].templateNum );
			ai.setColor( (Int)i );
			ai.setStartPos( -1 );
			ai.setTeamNumber( spec.ais[i].team );
			s_game->setSlot( slot, ai );
		}
		for (; slot < MAX_SLOTS; ++slot)
		{
			GameSlot closed;
			closed.setState( SLOT_CLOSED );
			s_game->setSlot( slot, closed );
		}

		Money cash;
		cash.init();
		cash.deposit( (UnsignedInt)spec.cash, FALSE, FALSE );
		s_game->setStartingCash( cash );
		s_game->setZH2GameSpeed( spec.speed );
		s_game->setSeed( spec.seed );
		s_game->setMap( spec.map );
		s_game->setMapCRC( md->m_CRC );
		s_game->setMapSize( md->m_filesize );

		// as LANAPI::OnGameStart, without the lobby
		TheNetwork = NetworkInterface::createNetwork();
		TheNetwork->init();
		TheNetwork->setLocalAddress( loopbackIP( spec.me ), (UnsignedInt)(spec.basePort + spec.me) );
		TheNetwork->initTransport();
		TheNetwork->parseUserList( s_game );

		TheWritableGlobalData->m_mapName = spec.map;
		TheWritableGlobalData->m_pendingFile = spec.map;
		s_game->startGame( 0 );
		InitRandom( spec.seed );

		GameMessage *msg = newInstance(GameMessage)( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument( GAME_LAN );
		TheCommandList->appendMessage( msg );
	}

	// as ZH2MatchRunner: the client would move the logic's messages (CRCs) to the command list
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
}

Int parseZH2NetGame( char *args[], int num )
{
	if (num > 1)
	{
		s_requested = TRUE;
		s_specText = args[1];
		rts::ClientInstance::setMultiInstance( TRUE );	// all the players on one PC
		rts::ClientInstance::skipPrimaryInstance();
		return 2;
	}
	return 1;
}

Bool zh2NetGameRequested()
{
	return s_requested;
}

void zh2NetGameNoteRunAhead( Real latencySeconds, Int runAhead )
{
	s_noteLatency = latencySeconds;
	s_noteRunAhead = runAhead;
}

GameInfo *zh2NetGameInfo()
{
	return s_game;
}

Int zh2RunNetGame()
{
	if (!TheGlobalData->m_headless)
	{
		fail( "-zh2netgame needs -headless", nullptr );
		return 2;
	}
	NetGameSpec spec;
	if (!parseSpec( spec ))
		return 2;
	const MapMetaData *md = findMap( spec.map );
	if (md == nullptr)
	{
		fail( "map not found", spec.map.str() );
		return 2;
	}
	if (!md->m_isMultiplayer || (Int)spec.ais.size() > md->m_numPlayers)
	{
		fail( "not a multiplayer map for that many AIs", spec.map.str() );
		return 2;
	}
#if defined(ZH2_HAS_GNS)
	if (zh2NetEnsureGns())
	{
		ISteamNetworkingUtils *utils = SteamNetworkingUtils();
		if (spec.lagMs > 0)
		{
			utils->SetGlobalConfigValueInt32( k_ESteamNetworkingConfig_FakePacketLag_Send, spec.lagMs / 2 );
			utils->SetGlobalConfigValueInt32( k_ESteamNetworkingConfig_FakePacketLag_Recv, spec.lagMs - spec.lagMs / 2 );
		}
		if (spec.lossPercent > 0.0f)
		{
			utils->SetGlobalConfigValueFloat( k_ESteamNetworkingConfig_FakePacketLoss_Send, spec.lossPercent );
			utils->SetGlobalConfigValueFloat( k_ESteamNetworkingConfig_FakePacketLoss_Recv, spec.lossPercent );
		}
		if (spec.jitterMs > 0)
		{
			// every packet gets a random extra delay, exponential with this mean, at most 4x; GNS keeps the order
			const ESteamNetworkingConfigValue keys[2][3] = {
				{ k_ESteamNetworkingConfig_FakePacketJitter_Send_Avg, k_ESteamNetworkingConfig_FakePacketJitter_Send_Max, k_ESteamNetworkingConfig_FakePacketJitter_Send_Pct },
				{ k_ESteamNetworkingConfig_FakePacketJitter_Recv_Avg, k_ESteamNetworkingConfig_FakePacketJitter_Recv_Max, k_ESteamNetworkingConfig_FakePacketJitter_Recv_Pct } };
			for (Int d = 0; d < 2; ++d)
			{
				utils->SetGlobalConfigValueFloat( keys[d][0], spec.jitterMs / 2.0f );
				utils->SetGlobalConfigValueFloat( keys[d][1], spec.jitterMs * 2.0f );
				utils->SetGlobalConfigValueFloat( keys[d][2], 100.0f );
			}
		}
	}
#endif

	printf( "zh2netgame: player %d of %d, %s, %d AIs, seed %d\n", spec.me, spec.humans, spec.map.str(), (Int)spec.ais.size(), spec.seed );
	fflush( stdout );
	setUpGame( spec, md );

	const UnsignedInt limit = (UnsignedInt)spec.minutes * 60 * LOGICFRAMES_PER_SECOND;
	const DWORD start = GetTickCount();
	DWORD lastProgress = start;
	DWORD gameStart = 0;
	DWORD stallMs = 0;
	DWORD lastLoop = start;
	UnsignedInt maxRunAhead = 0;
	Int updates = 0;
	const char *result = nullptr;
	Real inBytes = 0, outBytes = 0;
	AsciiString transportStatus;
	UnsignedInt lastRunAhead = 0;
	// trace=: one line a second: time, frame, run-ahead in use, the router's measured latency and the
	// run-ahead it chose from it, stalled ms in that second, highest GNS ping
	FILE *trace = spec.trace.isNotEmpty() ? fopen( spec.trace.str(), "w" ) : nullptr;
	DWORD nextTrace = 0;
	DWORD stallAtTrace = 0;
	if (trace)
		fprintf( trace, "sec frame runAhead fps routerLatencyMs routerRunAhead stallMs pingMs resends inboxFull sendFailed recovered speedCap avgFps\n" );
	for (;;)
	{
		passMessagesOn( updates >= 2 );
		TheNetwork->UPDATE();
		const DWORD now = GetTickCount();
		if (TheNetwork->isFrameDataReady())
		{
			// desync= (runner self-test): the last player draws one extra logic random number on that frame
			if (spec.desyncFrame != 0 && spec.me == spec.humans - 1 && TheGameLogic->getFrame() == spec.desyncFrame)
				GameLogicRandomValue( 0, 1 );
			TheGameLogic->UPDATE();
			++updates;
			lastProgress = now;
		}
		else
		{
			if (gameStart != 0 && TheNetwork->isStalling())
				stallMs += now - lastLoop;
			Sleep( 1 );
		}
		lastLoop = now;

		if (TheNetwork->sawCRCMismatch())
		{
			result = "mismatch";
			break;
		}
		if (now - lastProgress > 30000)
		{
			transportStatus = zh2NetTransportStatus();
			result = "stalled";
			break;
		}
		if (!TheGameLogic->isInGame())
		{
			if (now - start > 120000)
			{
				fail( "the game didn't start", spec.map.str() );
				return 3;
			}
			continue;
		}
		if (gameStart == 0)
			gameStart = now;
		maxRunAhead = std::max( maxRunAhead, TheNetwork->getRunAhead() );
		if (trace && now >= gameStart + nextTrace)
		{
			fprintf( trace, "%u %u %u %u %.0f %d %u %d %u %u %u %u %d %d\n", nextTrace / 1000, TheGameLogic->getFrame(), TheNetwork->getRunAhead(),
				TheNetwork->getFrameRate(), s_noteLatency * 1000.0f, s_noteRunAhead, stallMs - stallAtTrace, zh2NetTransportMaxPing(),
				g_zh2NetCounters.resends, g_zh2NetCounters.inboxFull, g_zh2NetCounters.sendFailed, g_zh2NetCounters.recovered,
				zh2GameSpeedFps( TheGameInfo ), TheNetwork->getAverageFPS() );
			stallAtTrace = stallMs;
			nextTrace += 1000;
		}
		lastRunAhead = TheNetwork->getRunAhead();
		if (TheGameLogic->getFrame() == limit / 2)	// at the end the first player out has closed its connections
			transportStatus = zh2NetTransportStatus();
		inBytes = TheNetwork->getIncomingBytesPerSecond();
		outBytes = TheNetwork->getOutgoingBytesPerSecond();
		if (TheVictoryConditions->getEndFrame() != 0)
		{
			result = "win";
			break;
		}
		if (spec.leaveFrame != 0 && spec.me == 0 && TheGameLogic->getFrame() >= spec.leaveFrame)
		{
			// leave= : the host quits as from the quit menu; the others must carry on without it
			transportStatus = zh2NetTransportStatus();
			TheNetwork->quitGame();
			result = "left";
			break;
		}
		if (TheGameLogic->getFrame() >= limit)
		{
			result = "done";
			break;
		}
	}

	if (trace)
		fclose( trace );
	const UnsignedInt frames = TheGameLogic->getFrame();
	const DWORD wall = GetTickCount() - (gameStart ? gameStart : start);
	const Bool inSync = strcmp( result, "mismatch" ) != 0 && strcmp( result, "stalled" ) != 0;

	// keep sending for a while: a player still a frame or two behind needs our last frame data, or it
	// stalls once we close the connections
	if (strcmp( result, "done" ) == 0 || strcmp( result, "win" ) == 0 || strcmp( result, "left" ) == 0)
	{
		const DWORD flushEnd = GetTickCount() + 3000;
		while (GetTickCount() < flushEnd)
		{
			TheNetwork->liteupdate();
			Sleep( 5 );
		}
	}

	// end like the match runner, so the recorder closes the replay
	passMessagesOn( FALSE );
	TheCommandList->appendMessage( newInstance(GameMessage)( GameMessage::MSG_CLEAR_GAME_DATA ) );
	TheGameLogic->UPDATE();
	if (spec.replay.isNotEmpty())
	{
		AsciiString last = TheRecorder->getReplayDir();
		last.concat( TheRecorder->getLastReplayFileName() );
		last.concat( TheRecorder->getReplayExtention() );
		if (!CopyFile( last.str(), spec.replay.str(), FALSE ))
			fail( "can't copy the replay to", spec.replay.str() );
	}

	printf( "zh2netgame: player %d %s, %u frames (%.1f game min) in %.1f s, run-ahead %u (up to %u), stalled %.1f s, in %.0f B/s, out %.0f B/s, %s\n",
		spec.me, inSync ? (strcmp( result, "win" ) == 0 ? "PASS (game won)" : "PASS") : (strcmp( result, "mismatch" ) == 0 ? "FAIL: CRC mismatch" : "FAIL: stalled"),
		frames, frames / (60.0 * LOGICFRAMES_PER_SECOND), wall / 1000.0, lastRunAhead, maxRunAhead, stallMs / 1000.0, inBytes, outBytes, transportStatus.str() );
	// the same as one JSON line, for ZH2_mod\net_runner.py
	AsciiString map;
	for (const char *c = spec.map.str(); *c; ++c)
	{
		if (*c == '\\' || *c == '"')
			map.concat( '\\' );
		map.concat( *c );
	}
	printf( "zh2netgame-json: {\"player\":%d,\"humans\":%d,\"map\":\"%s\",\"seed\":%d,\"lag\":%d,\"loss\":%.2f,\"jitter\":%d,\"speed\":%d,\"frameRate\":%u,"
		"\"result\":\"%s\",\"frames\":%u,\"wallSeconds\":%.1f,\"runAhead\":%u,\"maxRunAhead\":%u,\"stalledSeconds\":%.1f,"
		"\"inBytesPerSecond\":%.0f,\"outBytesPerSecond\":%.0f,\"transport\":\"%s\"}\n",
		spec.me, spec.humans, map.str(), spec.seed, spec.lagMs, spec.lossPercent, spec.jitterMs, spec.speed, TheNetwork ? TheNetwork->getFrameRate() : 0u,
		result, frames, wall / 1000.0, lastRunAhead, maxRunAhead, stallMs / 1000.0, inBytes, outBytes, transportStatus.str() );
	fflush( stdout );

	delete TheNetwork;
	TheNetwork = nullptr;
	return inSync ? 0 : 1;
}
