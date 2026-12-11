/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the LAN lobby driven without clicks, for tests. See ZH2LanTest.h.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2LanTest.h"

#include "Common/GameEngine.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Shell.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/NetworkInterface.h"
#include "GameNetwork/ZH2LanLobby.h"
#include "GameNetwork/ZH2NetTransport.h"

void StartPressed();	// LanGameOptionsMenu.cpp

namespace
{
	enum Step { STEP_START, STEP_LOBBY, STEP_ROOM, STEP_MATCH, STEP_SCORE, STEP_DONE };

	struct LanTest
	{
		Bool parsed = FALSE;
		Bool host = FALSE;
		Int humans = 2;
		UnicodeString name;
		Int seconds = 60;
		AsciiString map;
		AsciiString result;
		Int timeout = 120;
		Int rounds = 1;			///< matches in a row: after each, back to the room by itself (ZH2LanLobby.h)
		Int round = 1;
		Bool direct = FALSE;	///< direct=1: the host makes a direct IP game
		AsciiString connect;	///< connect=a.b.c.d[:port]: join by IP (as typed on the direct IP screen)

		Step step = STEP_START;
		DWORD start = 0;
		DWORD nextTry = 0;
		DWORD roomAt = 0;		///< when we got into the game lobby
		DWORD matchAt = 0;		///< when the match started
		Bool mapSet = FALSE;
	};
	LanTest s_test;

	Bool parse()
	{
		AsciiString rest = zh2LanTestSpec();
		AsciiString pair;
		while (rest.nextToken( &pair, ";" ))
		{
			pair.trim();
			const char *eq = strchr( pair.str(), '=' );
			if (eq == nullptr)
				continue;
			AsciiString key;
			key.set( pair.str(), (Int)(eq - pair.str()) );
			key.trim();
			AsciiString value = eq + 1;
			value.trim();
			if (key.compareNoCase( "role" ) == 0) s_test.host = value.compareNoCase( "host" ) == 0;
			else if (key.compareNoCase( "humans" ) == 0) s_test.humans = atoi( value.str() );
			else if (key.compareNoCase( "name" ) == 0) s_test.name.translate( value );
			else if (key.compareNoCase( "seconds" ) == 0) s_test.seconds = atoi( value.str() );
			else if (key.compareNoCase( "lag" ) == 0) zh2NetTransportFakeLag( atoi( value.str() ), 0.5f );	// round trip, ms
			else if (key.compareNoCase( "map" ) == 0) s_test.map = value;
			else if (key.compareNoCase( "result" ) == 0) s_test.result = value;
			else if (key.compareNoCase( "timeout" ) == 0) s_test.timeout = atoi( value.str() );
			else if (key.compareNoCase( "rounds" ) == 0) s_test.rounds = atoi( value.str() );
			else if (key.compareNoCase( "direct" ) == 0) s_test.direct = atoi( value.str() ) != 0;
			else if (key.compareNoCase( "connect" ) == 0) s_test.connect = value;
			// trace= is read by ZH2LanLobby.cpp
		}
		if (s_test.name.isEmpty())
			s_test.name = s_test.host ? L"Host" : L"Join";
		return TRUE;
	}

	void finish( const char *outcome, const char *detail )
	{
		AsciiString name;
		name.translate( s_test.name );
		const UnsignedInt frame = TheGameLogic ? TheGameLogic->getFrame() : 0;
		AsciiString transport = zh2NetTransportStatus();
		AsciiString line;
		line.format( "{\"name\":\"%s\",\"role\":\"%s\",\"humans\":%d,\"result\":\"%s\",\"detail\":\"%s\",\"round\":%d,\"frames\":%u,"
			"\"lobbySeconds\":%.1f,\"matchSeconds\":%.1f,\"transport\":\"%s\"}",
			name.str(), s_test.host ? "host" : "join", s_test.humans, outcome, detail ? detail : "", s_test.round, frame,
			s_test.roomAt ? (s_test.roomAt - s_test.start) / 1000.0 : -1.0,
			s_test.matchAt ? (GetTickCount() - s_test.matchAt) / 1000.0 : -1.0, transport.str() );
		printf( "zh2lantest-json: %s\n", line.str() );
		fflush( stdout );
		if (s_test.result.isNotEmpty())
		{
			if (FILE *f = fopen( s_test.result.str(), "w" ))
			{
				fprintf( f, "%s\n", line.str() );
				fclose( f );
			}
		}
		s_test.step = STEP_DONE;
		TheGameEngine->setQuitting( TRUE );
	}

	/// the first official map with room for everyone, or map=
	void pickMap( LANGameInfo *game )
	{
		AsciiString chosen;
		const MapMetaData *md = nullptr;
		if (s_test.map.isNotEmpty())
		{
			md = TheMapCache->findMap( s_test.map );
			chosen = s_test.map;
		}
		for (MapCache::const_iterator it = TheMapCache->begin(); md == nullptr && it != TheMapCache->end(); ++it)
		{
			if (it->second.m_isOfficial && it->second.m_isMultiplayer && it->second.m_numPlayers >= s_test.humans)
			{
				md = &it->second;
				chosen = it->first;
			}
		}
		if (md == nullptr)
			return;
		game->setMap( chosen );
		game->getSlot( 0 )->setMapAvailability( true );
		game->setMapCRC( md->m_CRC );
		game->setMapSize( md->m_filesize );
		game->resetStartSpots();
		game->adjustSlotsForMap();
		PostToLanGameOptions( SEND_GAME_OPTS );
	}

	Int countHumans( LANGameInfo *game, Bool acceptedOnly )
	{
		Int n = 0;
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			LANGameSlot *slot = game->getLANSlot( i );
			if (slot->isHuman() && (!acceptedOnly || i == 0 || slot->isAccepted()))
				++n;
		}
		return n;
	}
}

void zh2LanTestUpdate()
{
	if (zh2LanTestSpec().isEmpty() || s_test.step == STEP_DONE)
		return;
	if (!s_test.parsed)
	{
		s_test.parsed = parse();
		s_test.start = GetTickCount();
	}
	const DWORD now = GetTickCount();
	if (s_test.step != STEP_MATCH && s_test.step != STEP_SCORE && now - s_test.start > (DWORD)s_test.timeout * 1000)
	{
		finish( "fail", s_test.step == STEP_LOBBY ? "no game joined" : "the game didn't start" );
		return;
	}

	switch (s_test.step)
	{
	case STEP_START:
		// the main menu is up: open the LAN lobby
		if (TheShell != nullptr && TheShell->isShellActive() && TheShell->getScreenCount() > 0 && TheLAN == nullptr
			&& now - s_test.start > 3000 && TheShell->isAnimFinished())
		{
			TheShell->push( "Menus/LanLobbyMenu.wnd" );
			s_test.step = STEP_LOBBY;
			s_test.nextTry = now + 2000;
		}
		break;

	case STEP_LOBBY:
		if (TheLAN == nullptr || now < s_test.nextTry)
			break;
		if (TheLAN->GetMyGame() != nullptr)
		{
			s_test.step = STEP_ROOM;
			s_test.roomAt = now;
			break;
		}
		s_test.nextTry = now + 3000;
		if (s_test.round > 1)
			break;	// back to the room by itself
		TheLAN->RequestSetName( s_test.name );
		if (s_test.host && s_test.direct)
		{
			UnicodeString name;	// as the direct IP screen does it
			name.format( L"%d.%d.%d.%d", PRINTF_IP_AS_4_INTS(TheLAN->GetLocalIP()) );
			TheLAN->RequestGameCreate( name, TRUE );
		}
		else if (s_test.host)
			TheLAN->RequestGameCreate( L"", FALSE );
		else if (s_test.connect.isNotEmpty())
		{
			UnsignedShort port;
			if (const UnsignedInt ip = zh2DirectConnectParse( s_test.connect, &port ))
				TheLAN->zh2RejoinDirectConnect( ip );	// RequestGameJoinDirectConnect without its "busy" boxes
		}
		else if (LANGameInfo *game = TheLAN->LookupGameByListOffset( 0 ))
		{
			if (!game->isGameInProgress())
				TheLAN->RequestGameJoin( game );
		}
		break;

	case STEP_ROOM:
	{
		if (TheNetwork != nullptr)
		{
			s_test.step = STEP_MATCH;
			break;
		}
		LANGameInfo *game = TheLAN ? TheLAN->GetMyGame() : nullptr;
		if (game == nullptr || now < s_test.nextTry)
			break;
		s_test.nextTry = now + 1000;
		if (s_test.host)
		{
			if (!s_test.mapSet)
			{
				pickMap( game );
				s_test.mapSet = TRUE;
			}
			else if (countHumans( game, FALSE ) >= s_test.humans && countHumans( game, TRUE ) >= s_test.humans)
			{
				StartPressed();
				s_test.nextTry = now + 10000;	// the countdown
			}
		}
		else if (game->getLocalSlotNum() >= 0 && !game->getLANSlot( game->getLocalSlotNum() )->isAccepted()	// not seated yet while the room is rebuilt
			&& countHumans( game, FALSE ) >= s_test.humans)
		{
			TheLAN->RequestAccept();
			s_test.nextTry = now + 2000;
		}
		break;
	}

	case STEP_MATCH:
		if (TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() && TheNetwork != nullptr)
		{
			if (s_test.matchAt == 0)
				s_test.matchAt = now;
			if (TheNetwork->sawCRCMismatch())
				finish( "fail", "CRC mismatch" );
			else if (TheGameLogic->getFrame() >= (UnsignedInt)s_test.seconds * LOGICFRAMES_PER_SECOND)
			{
				if (s_test.round >= s_test.rounds)
					finish( "pass", nullptr );
				else
				{
					// leave as from the quit menu; the score screen comes next
					TheGameLogic->quit( FALSE );
					if (TheInGameUI != nullptr && TheInGameUI->isQuitMenuVisible())
						TheGameLogic->quit( FALSE );	// the focused window got the quit menu: its Exit does this
					s_test.step = STEP_SCORE;
					s_test.start = now;
				}
			}
		}
		else if (s_test.matchAt != 0 && TheNetwork == nullptr)
			finish( "fail", "the match ended early" );
		else if (s_test.matchAt == 0 && now - s_test.start > (DWORD)(s_test.timeout + 120) * 1000)
			finish( "fail", "the match didn't load" );
		break;

	case STEP_SCORE:
		// OK on the score screen, then the LAN lobby screen opens and takes us back to the room
		if (TheShell != nullptr && TheShell->top() != nullptr && strstr( TheShell->top()->getFilename().str(), "ScoreScreen" ) != nullptr
			&& TheShell->isAnimFinished())
		{
			TheShell->pop();
			++s_test.round;
			s_test.step = STEP_LOBBY;
			s_test.start = now;
			s_test.roomAt = 0;
			s_test.matchAt = 0;
			s_test.nextTry = now + 2000;
		}
		else if (now - s_test.start > 60000)
			finish( "fail", "no score screen" );
		break;

	default:
		break;
	}
}
