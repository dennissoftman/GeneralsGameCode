/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the LAN lobby on GameNetworkingSockets. See ZH2LanLobby.h.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/ZH2LanLobby.h"

#include "GameClient/ClientInstance.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/LANGameInfo.h"
#include "GameNetwork/NetworkDefs.h"
#include "GameNetwork/Transport.h"
#include "GameNetwork/ZH2NetTransport.h"
#include "GameNetwork/ZH2NetworkTag.h"
#include "GameClient/GameText.h"
#include "GameClient/MessageBox.h"

namespace
{
	constexpr UnsignedShort BEACON_PORT = 8086;	///< LANAPI's lobbyPort
	UnsignedInt s_lanIP = 0;
	AsciiString s_testSpec;

	/// the room of the match we come from
	struct Room
	{
		Bool active = FALSE;
		Bool wasHost = FALSE;
		Bool direct = FALSE;	///< a direct IP game: no beacon, ask the host
		UnsignedInt hostIP = 0;
		Bool ai[MAX_SLOTS] = {};
		LANGameSlot slots[MAX_SLOTS];
		DWORD since = 0;
		DWORD nextTry = 0;
	};
	Room s_room;
	constexpr DWORD ROOM_WAIT_MS = 120000;

	/// discovery: everyone on the LAN may hear these
	/// -zh2lantest ...;trace=<file>: the lobby's messages, one line each (tests)
	FILE *s_trace = nullptr;
	Bool s_traceChecked = FALSE;
	void trace( const char *fmt, ... )
	{
		if (!s_traceChecked)
		{
			s_traceChecked = TRUE;
			const char *t = strstr( s_testSpec.str(), "trace=" );
			if (t != nullptr)
			{
				AsciiString name = t + 6;
				AsciiString file;
				name.nextToken( &file, ";" );
				s_trace = fopen( file.str(), "w" );
			}
		}
		if (s_trace == nullptr)
			return;
		va_list args;
		va_start( args, fmt );
		fprintf( s_trace, "%8lu ", (unsigned long)GetTickCount() );
		vfprintf( s_trace, fmt, args );
		fprintf( s_trace, "\n" );
		fflush( s_trace );
		va_end( args );
	}

	Bool isBeacon( UnsignedInt type )
	{
		return type == LANMessage::MSG_LOBBY_ANNOUNCE || type == LANMessage::MSG_GAME_ANNOUNCE
			|| type == LANMessage::MSG_REQUEST_LOCATIONS || type == LANMessage::MSG_REQUEST_LOBBY_LEAVE;
	}
}

Int parseZH2LanIP( char *args[], int num )
{
	if (num > 1)
	{
		UnsignedInt a, b, c, d;
		UnsignedInt listenPort = 0;
		const Int fields = sscanf( args[1], "%u.%u.%u.%u@%u", &a, &b, &c, &d, &listenPort );
		s_lanIP = fields >= 4 ? (a << 24) | (b << 16) | (c << 8) | d : 0;
		if (fields == 5)
			zh2NetTransportSetListenPort( (UnsignedShort)listenPort );	// two players with one address (tests)
		rts::ClientInstance::setMultiInstance( TRUE );	// several players on one PC
		rts::ClientInstance::skipPrimaryInstance();
		return 2;
	}
	return 1;
}

Int parseZH2LanTest( char *args[], int num )
{
	if (num > 1)
	{
		s_testSpec = args[1];
		rts::ClientInstance::setMultiInstance( TRUE );
		rts::ClientInstance::skipPrimaryInstance();
		return 2;
	}
	return 1;
}

AsciiString zh2LanTestSpec()
{
	return s_testSpec;
}

UnsignedInt zh2LanLocalIP( UnsignedInt chosen )
{
	return s_lanIP != 0 ? s_lanIP : chosen;
}

Bool LANAPI::zh2SendMessage( LANMessage *msg, UnsignedInt ip )
{
	if (!zh2NetTransportOnGns( m_transport ))
		return FALSE;	// no GNS: retail's broadcasts
	const UnsignedInt type = msg->messageType;
	const unsigned char *data = (const unsigned char *)msg;
	trace( "send %d to %X pending %d game %d", (Int)type, ip, (Int)m_pendingAction, m_currentGame != nullptr );

	if (ip == 0 && type == LANMessage::MSG_REQUEST_JOIN)
		ip = msg->GameToJoin.gameIP;	// retail broadcast it with the host's address inside
	if (ip != 0)
	{
		if (type == LANMessage::MSG_REQUEST_JOIN || type == LANMessage::MSG_REQUEST_GAME_INFO)
			zh2NetLobbySetHost( FALSE, ip );	// joining that game: connect to its host
		m_transport->queueSend( ip, NETWORK_BASE_PORT_NUMBER, data, sizeof(LANMessage) );
		return TRUE;
	}

	const Bool inGame = m_currentGame != nullptr && !m_inLobby;
	Bool beacon = isBeacon( type ) || !inGame;
	Bool members = inGame && !isBeacon( type );
	if (inGame && type == LANMessage::MSG_REQUEST_GAME_LEAVE && AmIHost())
		beacon = TRUE;	// the game is gone: the lobby lists drop it at once
	if (members)
	{
		for (Int i = 0; i < MAX_SLOTS; ++i)
		{
			const GameSlot *slot = m_currentGame->getConstSlot( i );
			if (slot != nullptr && slot->isHuman() && slot->getIP() != 0 && slot->getIP() != m_localIP)
				m_transport->queueSend( slot->getIP(), NETWORK_BASE_PORT_NUMBER, data, sizeof(LANMessage) );
		}
	}
	if (beacon)
	{
		if ((m_localIP >> 24) == 127)
		{
			// tests on one PC: loopback has no broadcast
			for (UnsignedInt n = 1; n <= MAX_SLOTS; ++n)
			{
				const UnsignedInt to = 0x7f000000u | n;
				if (to != m_localIP)
					m_transport->queueSend( to, BEACON_PORT, data, sizeof(LANMessage) );
			}
		}
		else
			m_transport->queueSend( m_broadcastAddr, BEACON_PORT, data, sizeof(LANMessage) );
	}
	return TRUE;
}

namespace
{
	template <typename T, size_t N> void terminate( T (&text)[N] ) { text[N - 1] = 0; }

	/// Lobby messages come from the internet too (direct IP): every text field ends inside its array,
	/// whatever the sender put there.
	void terminateTexts( LANMessage *msg )
	{
		terminate( msg->name );
		terminate( msg->userName );
		terminate( msg->hostName );
		switch (msg->messageType)
		{
			case LANMessage::MSG_REQUEST_GAME_LEAVE: terminate( msg->GameToLeave.gameName ); break;
			case LANMessage::MSG_GAME_ANNOUNCE: terminate( msg->GameInfo.gameName ); terminate( msg->GameInfo.options ); break;
			case LANMessage::MSG_REQUEST_GAME_INFO: terminate( msg->PlayerInfo.playerName ); break;
			case LANMessage::MSG_REQUEST_JOIN: terminate( msg->GameToJoin.serial ); break;
			case LANMessage::MSG_JOIN_ACCEPT: terminate( msg->GameJoined.gameName ); break;
			case LANMessage::MSG_JOIN_DENY: terminate( msg->GameNotJoined.gameName ); break;
			case LANMessage::MSG_SET_ACCEPT: terminate( msg->Accept.gameName ); break;
			case LANMessage::MSG_MAP_AVAILABILITY: terminate( msg->MapStatus.gameName ); break;
			case LANMessage::MSG_CHAT: terminate( msg->Chat.gameName ); terminate( msg->Chat.message ); break;
			case LANMessage::MSG_GAME_OPTIONS: terminate( msg->GameOptions.options ); break;
			default: break;
		}
	}
}

Bool LANAPI::zh2AcceptMessage( const LANMessage *msg, UnsignedInt fromPort, UnsignedInt senderIP )
{
	terminateTexts( const_cast<LANMessage *>( msg ) );	// (the receive buffer, ours to change)
	if (!zh2NetTransportOnGns( m_transport ))
		return TRUE;
	trace( "recv %d port %d pending %d game %d direct %X", (Int)msg->messageType, (Int)fromPort, (Int)m_pendingAction,
		m_currentGame != nullptr, m_directConnectRemoteIP );
	// direct IP: the host we dialed (say at its public address) plays under its LAN address, and the host
	// may have handed us another address when ours was taken by another player
	if (m_directConnectRemoteIP != 0)
		m_directConnectRemoteIP = zh2NetLobbyCanonicalIP( m_directConnectRemoteIP );
	const UnsignedInt identity = zh2NetLobbyIdentity();
	if (identity != 0 && identity != m_localIP && (m_currentGame == nullptr || !m_currentGame->isGameInProgress()))
	{
		DEBUG_LOG(("ZH2LanLobby: we play as %d.%d.%d.%d", PRINTF_IP_AS_4_INTS(identity)));
		for (Int i = 0; m_currentGame != nullptr && i < MAX_SLOTS; ++i)
			if (m_currentGame->getSlot( i )->getIP() == m_localIP)
				m_currentGame->getSlot( i )->setIP( identity );
		m_localIP = identity;
	}
	if (msg->messageType == LANMessage::MSG_GAME_ANNOUNCE && m_currentGame == nullptr && m_directConnectRemoteIP != 0
		&& senderIP == m_directConnectRemoteIP)
	{
		// joining by IP skips the game list, which hides games of other builds and mods: say what differs
		char options[ARRAY_SIZE(msg->GameInfo.options) + 1] = {};
		memcpy( options, msg->GameInfo.options, sizeof(msg->GameInfo.options) );
		const AsciiString opts = options;
		// tests: skipcheck=1 asks anyway, so the host's own check can be seen
		if (!zh2HasMatchingNetworkTag( opts ) && strstr( s_testSpec.str(), "skipcheck=1" ) == nullptr)
		{
			m_directConnectRemoteIP = 0;
			m_pendingAction = ACT_NONE;
			m_expiration = 0;
			s_room.active = FALSE;
			UnicodeString body;
			body.format( TheGameText->fetch( "GUI:ZH2JoinOtherVersion" ).str(),
				zh2ModNameForPlayers( zh2ModNameFromOptions( opts ) ).str(), zh2ModNameForPlayers( zh2OwnModName() ).str() );
			trace( "refused: other build, host mod '%s'", zh2ModNameFromOptions( opts ).str() );
			MessageBoxOk( TheGameText->fetch( "LAN:JoinFailed" ), body, nullptr );
			return FALSE;
		}
		// tests: skipcheck=1 asks to join even when another build's options don't parse here, so the host's
		// own check can be seen
		const char *hostSlot = strstr( options, ";S=H" );
		const char *comma = hostSlot ? strchr( hostSlot, ',' ) : nullptr;
		LANGameInfo probe;
		if (comma != nullptr && strstr( s_testSpec.str(), "skipcheck=1" ) != nullptr && !ParseGameOptionsString( &probe, opts ))
		{
			probe.getSlot( 0 )->setState( SLOT_PLAYER, UnicodeString( L"host" ), (UnsignedInt)strtoul( comma + 1, nullptr, 16 ) );
			trace( "skipcheck: asking to join anyway" );
			RequestGameJoin( &probe, m_directConnectRemoteIP );
			return FALSE;
		}
	}
	if (msg->messageType == LANMessage::MSG_GAME_ANNOUNCE && msg->GameInfo.inProgress && s_room.active && s_room.direct)
		return FALSE;	// asking a direct IP host for its room while its match still runs: wait, don't try to join
	if (zh2NetLobbyOverGns( fromPort ))
		return TRUE;
	// from the beacon: discovery, and in the game list its chat and games going away
	const UnsignedInt type = msg->messageType;
	if (isBeacon( type ))
		return TRUE;
	return m_inLobby && (type == LANMessage::MSG_CHAT || type == LANMessage::MSG_REQUEST_GAME_LEAVE);
}

void zh2LanRoomRemember()
{
	s_room = Room();
	if (TheLAN == nullptr)
		return;
	LANGameInfo *game = TheLAN->GetMyGame();
	if (game == nullptr || !game->isGameInProgress())
		return;
	s_room.active = TRUE;
	s_room.hostIP = game->getIP( 0 );
	s_room.wasHost = s_room.hostIP == TheLAN->GetLocalIP();
	s_room.direct = game->getIsDirectConnect();
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		LANGameSlot *slot = game->getLANSlot( i );
		s_room.ai[i] = slot->isAI();
		if (s_room.ai[i])
			s_room.slots[i] = *slot;
	}
	s_room.since = GetTickCount();
	s_room.nextTry = s_room.since + 1000;	// the lobby screen settles first
}

void zh2LanRoomForget()
{
	s_room.active = FALSE;
}

void zh2LanRoomUpdate()
{
	if (!s_room.active || TheLAN == nullptr)
		return;
	const DWORD now = GetTickCount();
	if (TheLAN->GetMyGame() != nullptr || now - s_room.since > ROOM_WAIT_MS)
	{
		s_room.active = FALSE;	// in a game (this one or another), or the host didn't come back
		return;
	}
	if (now < s_room.nextTry)
		return;
	s_room.nextTry = now + 2000;
	if (s_room.wasHost)
	{
		s_room.active = FALSE;
		UnicodeString name;
		if (s_room.direct)
			name.format( L"%d.%d.%d.%d", PRINTF_IP_AS_4_INTS(TheLAN->GetLocalIP()) );	// as the direct IP screen names it
		TheLAN->RequestGameCreate( name, s_room.direct );
		if (LANGameInfo *game = TheLAN->GetMyGame())
		{
			// the game options screen takes the map, money and speed from the preferences; the AIs from here
			for (Int i = 1; i < MAX_SLOTS; ++i)
				if (s_room.ai[i])
					game->setSlot( i, s_room.slots[i] );
		}
	}
	else if (s_room.direct)
		TheLAN->zh2RejoinDirectConnect( s_room.hostIP );
	else if (LANGameInfo *game = TheLAN->LookupGameByHost( s_room.hostIP ))
	{
		if (!game->isGameInProgress())
			TheLAN->RequestGameJoin( game );
	}
}

void LANAPI::zh2RejoinDirectConnect( UnsignedInt ipaddress )
{
	// RequestGameJoinDirectConnect without its pending action: no "busy" or time-out boxes while the host
	// isn't back yet. The host's game announcement then joins (handleGameAnnounce).
	if (m_pendingAction != ACT_NONE || m_currentGame != nullptr)
		return;
	m_directConnectRemoteIP = ipaddress;
	LANMessage msg;
	msg.messageType = LANMessage::MSG_REQUEST_GAME_INFO;
	fillInLANMessage( &msg );
	msg.PlayerInfo.ip = GetLocalIP();
	wcslcpy( msg.PlayerInfo.playerName, m_name.str(), ARRAY_SIZE(msg.PlayerInfo.playerName) );
	sendMessage( &msg, ipaddress );
}

UnsignedInt zh2DirectConnectParse( const AsciiString &entry, UnsignedShort *port )
{
	UnsignedInt a, b, c, d, p = NETWORK_BASE_PORT_NUMBER;
	char rest[2] = {};
	*port = NETWORK_BASE_PORT_NUMBER;
	const Int fields = sscanf( entry.str(), " %u.%u.%u.%u:%u%1c", &a, &b, &c, &d, &p, rest );
	if (fields < 4 || a > 255 || b > 255 || c > 255 || d > 255)
		return 0;
	// a.b.c.d:port, a.b.c.d:port:name; a.b.c.d:name has no port (sscanf stops at the name)
	const Bool portGiven = fields >= 5 && (fields == 5 || rest[0] == ':') && p != 0 && p <= 65535;
	if (portGiven)
		*port = (UnsignedShort)p;
	const UnsignedInt ip = (a << 24) | (b << 16) | (c << 8) | d;
	zh2NetLobbyRoute( ip, portGiven ? *port : 0 );	// a port typed: dial exactly that
	return ip;
}

AsciiString zh2DirectConnectAddress( UnsignedInt ip )
{
	UnsignedShort port;
	const UnsignedInt dialed = zh2NetLobbyDialedIP( ip, &port );
	AsciiString s;
	if (port != NETWORK_BASE_PORT_NUMBER)
		s.format( "%d.%d.%d.%d:%d", PRINTF_IP_AS_4_INTS(dialed), (Int)port );
	else
		s.format( "%d.%d.%d.%d", PRINTF_IP_AS_4_INTS(dialed) );
	return s;
}

UnicodeString zh2DirectConnectHostText( UnsignedInt localIP )
{
	UnicodeString s;
	s.format( L"%d.%d.%d.%d:%d", PRINTF_IP_AS_4_INTS(localIP), (Int)NETWORK_BASE_PORT_NUMBER );
	return s;
}

void LANAPI::zh2JoinRefused( const LANMessage *msg )
{
	char mod[ARRAY_SIZE(msg->GameToJoin.serial) + 1] = {};
	memcpy( mod, msg->GameToJoin.serial, sizeof(msg->GameToJoin.serial) );
	// an older build sends a CD key there, not a mod name
	const AsciiString theirMod = zh2JoinRequestFromZH2( msg->GameToJoin.iniCRC ) ? AsciiString( mod ) : AsciiString( "?" );
	UnicodeString text;
	text.format( TheGameText->fetch( "GUI:ZH2JoinRefused" ).str(), msg->name, zh2ModNameForPlayers( theirMod ).str() );
	trace( "refused a join: their mod '%s'", theirMod.str() );
	OnChat( UnicodeString::TheEmptyString, m_localIP, text, LANCHAT_SYSTEM );
}
