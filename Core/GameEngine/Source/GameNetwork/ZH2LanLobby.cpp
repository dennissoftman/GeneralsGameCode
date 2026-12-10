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
		UnsignedInt hostIP = 0;
		Bool ai[MAX_SLOTS] = {};
		LANGameSlot slots[MAX_SLOTS];
		DWORD since = 0;
		DWORD nextTry = 0;
	};
	Room s_room;
	constexpr DWORD ROOM_WAIT_MS = 120000;

	/// discovery: everyone on the LAN may hear these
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
		s_lanIP = sscanf( args[1], "%u.%u.%u.%u", &a, &b, &c, &d ) == 4 ? (a << 24) | (b << 16) | (c << 8) | d : 0;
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

Bool LANAPI::zh2AcceptMessage( const LANMessage *msg, UnsignedInt fromPort )
{
	if (!zh2NetTransportOnGns( m_transport ) || zh2NetLobbyOverGns( fromPort ))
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
		TheLAN->RequestGameCreate( L"", FALSE );
		if (LANGameInfo *game = TheLAN->GetMyGame())
		{
			// the game options screen takes the map, money and speed from the preferences; the AIs from here
			for (Int i = 1; i < MAX_SLOTS; ++i)
				if (s_room.ai[i])
					game->setSlot( i, s_room.slots[i] );
		}
	}
	else if (LANGameInfo *game = TheLAN->LookupGameByHost( s_room.hostIP ))
	{
		if (!game->isGameInProgress())
			TheLAN->RequestGameJoin( game );
	}
}
