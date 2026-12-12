/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the match and LAN lobby Transports on GameNetworkingSockets (multiplayer plan phases 1-4).
**
**	Transport keeps its queues, packet format and statistics; only its socket calls (bind, write,
**	read) go to GNS. One GNS listen socket per game (the game port, 8088) and one connection per remote
**	game, shared by two channels: the match (the ConnectionManager's transport) and the LAN lobby
**	(LANAPI's transport). The lobby keeps its UDP socket (port 8086) for the discovery beacon: LANAPI
**	sends to the game port for GNS and to the lobby port for the beacon. GameSpy's NAT transport stays UDP.
**
**	Clients connect only to the host (the lobby game's creator, the match's packet router); the host
**	connects to nobody and accepts everyone. A client's message for another client goes to the host
**	wrapped with the destination address, and the host forwards it unchanged, so the receiver sees it
**	as coming from its sender. So only the host needs a reachable port, which direct IP needs. When the
**	packet router leaves, the game names the next one (zh2NetTransportSetHost) and the clients dial it.
**
**	Every message starts with the sender's game address (the IP and port its slot has in the game
**	info, 6 bytes), so a peer is known from its first message, with no handshake, then a byte with
**	the channel and the kind. Every message gets a sequence number per peer and channel. The match
**	sends each twice: reliable (nothing may get lost for good) and unreliable in a bundle with the last
**	3 messages to that peer, so a lost packet is made up by the next one instead of holding the
**	in-order reliable stream for a round trip. The receiver keeps the first copy of each message
**	(delivery can be out of order, as with UDP). Until a connection is up, up to 256 messages for it
**	wait in a queue.
**	Tests on one PC give each instance a LAN address 127.0.0.N (-zh2lanip); GNS can't reach 127.0.0.2
**	and up on Windows, so that address is reached at 127.0.0.1 with the port + N - 1.
*/

#pragma once

class Transport;
class UDP;
struct sockaddr_in;

/// Counters for the -zh2netgame trace and ZH2_NET_VERBOSE.
struct ZH2NetCounters
{
	UnsignedInt resends = 0;		///< commands the game sent again (no ack after Connection::m_retryTime)
	UnsignedInt inboxFull = 0;		///< reads put off because Transport's in-buffer was full
	UnsignedInt sendFailed = 0;		///< messages GNS refused, or dropped while a peer wasn't connected yet
	UnsignedInt recovered = 0;		///< messages that first came as an older entry of a bundle (their own packet was lost or late)
	UnsignedInt duplicates = 0;		///< copies dropped because the message was delivered already
	UnsignedInt forwarded = 0;		///< messages the host passed on from one client to another
	UnsignedInt spoofed = 0;		///< messages dropped because they named another sender than their connection's player
};
extern ZH2NetCounters g_zh2NetCounters;

/// The ConnectionManager's match transport uses GNS (call right after creating it).
void zh2NetTransportUseGns( Transport *transport );
/// LANAPI's transport: its messages to the game port go over GNS (the lobby channel), the rest is UDP.
void zh2NetTransportUseGnsForLobby( Transport *transport );
/// Who hosts the lobby game we are in or joining: us, or the player at ip (LANAPI, ZH2 hooks).
void zh2NetLobbySetHost( Bool iAmHost, UnsignedInt ip );
/// Direct IP: the lobby reaches ip (its game port) at realPort, exactly as the player typed it (0: as usual).
void zh2NetLobbyRoute( UnsignedInt ip, UnsignedShort realPort );
/// The address we dialed to reach the player at ip (its public address, for direct IP) and its real port.
UnsignedInt zh2NetLobbyDialedIP( UnsignedInt ip, UnsignedShort *realPort );
/// The address the player we reached at ip plays under (its LAN address), or ip.
UnsignedInt zh2NetLobbyCanonicalIP( UnsignedInt ip );
/// The address we play under (the host may hand out another one when ours is taken); 0 before GNS is open.
UnsignedInt zh2NetLobbyIdentity();
/// Tests: listen on this port of 127.0.0.1 whatever the address (-zh2lanip a.b.c.d@port).
void zh2NetTransportSetListenPort( UnsignedShort port );
/// A LANAPI message that came from this port came over GNS (not the beacon).
Bool zh2NetLobbyOverGns( UnsignedInt fromPort );
/// True while this transport's messages go over GNS (bound and open).
Bool zh2NetTransportOnGns( Transport *transport );
/// The latency (seconds) the packet router bases the run-ahead on: on GNS at least the highest ping plus
/// one frame, so the run-ahead is right from the start (before the players have reported a latency).
Real zh2NetTransportRunAheadLatency( Transport *transport, Real measured, Int fps );
/// Who the host (packet router) is: this player, or the one at ip:port. Clients send everything for
/// the other clients through it. Called when the game starts and when the packet router changes.
void zh2NetTransportSetHost( Bool iAmHost, UnsignedInt ip, UnsignedShort port );
/// How long Connection waits for an ack before sending a command again: 2 s on UDP; on GNS, which
/// delivers everything, only a backstop for a full send queue (10 s), so a lag spike sends no copies.
Int zh2NetTransportRetryTime( Transport *transport, Int udpRetryTime );
/// The transport is being destroyed.
void zh2NetTransportForget( Transport *transport );
/// Instead of udp.Bind; returns 0 on success like UDP::Bind.
Int zh2NetTransportBind( Transport *transport, UDP &udp, UnsignedInt ip, UnsignedShort port );
/// Instead of udp.Write; returns the bytes taken (> 0) or -1.
Int zh2NetTransportWrite( Transport *transport, UDP &udp, const unsigned char *msg, UnsignedInt len, UnsignedInt ip, UnsignedShort port );
/// Instead of udp.Read; returns the bytes read, 0 when nothing is waiting, -1 on error.
Int zh2NetTransportRead( Transport *transport, UDP &udp, unsigned char *msg, UnsignedInt len, sockaddr_in *from );
/// "GNS: <n> peers, ping <ms>/..." for the open match transport, or "UDP" (tests and logs).
AsciiString zh2NetTransportStatus();
/// The highest GNS ping (ms) of the connected peers of the match transport, or -1.
Int zh2NetTransportMaxPing();
/// One GNS connection of the match, for the network panel of the performance overlay (ZH2NetGraph.h).
struct ZH2NetLinkStats
{
	UnsignedInt ip;			///< the address the player plays under
	UnsignedShort port;
	Int ping;				///< ms
	Real delivered;			///< share of our packets it got lately (0-1), -1 if not known yet
	Real sendKBps, recvKBps;
};
/// The connected links while a match runs over GNS (clients: the host; the host: every client); returns
/// how many were filled.
Int zh2NetTransportLinkStats( ZH2NetLinkStats *out, Int max );
/// Tests: GNS adds this round-trip delay (ms) and loss (percent each way) to every connection.
void zh2NetTransportFakeLag( Int lagMs, Real lossPercent );
/// Close the GNS sockets of this transport (Transport::reset).
void zh2NetTransportClose( Transport *transport );
