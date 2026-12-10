/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the in-game Transport on GameNetworkingSockets (multiplayer plan phase 1).
**
**	Transport keeps its queues, packet format and statistics; only its socket calls (bind, write,
**	read) go to GNS for the transport the ConnectionManager makes for a match. The LAN lobby's
**	transport (broadcasts) and GameSpy's NAT transport stay on plain UDP.
**
**	Clients connect only to the host (the packet router); the host connects to every client. A client's
**	message for another client goes to the host wrapped with the destination address, and the host
**	forwards it unchanged, so the receiver sees it as coming from its sender (the game only sends acks
**	and disconnect messages client to client; commands already go through the packet router). So
**	only the host needs a reachable port, which direct IP needs. When the packet router leaves, the
**	game names the next one (zh2NetTransportSetHost) and the clients connect to it.
**
**	Every message starts with the sender's game address (the IP and
**	port its slot has in the game info, 6 bytes), so a peer is known from its first message, with
**	no handshake. Of two peers the one with the higher address connects, the other accepts, so a
**	pair never ends up with two connections. Every message gets a sequence number per peer and is
**	sent twice: reliable (the game resends only after 2 s, so nothing may get lost for good) and
**	unreliable in a bundle with the last 3 messages to that peer, so a lost packet is made up by the
**	next one instead of holding the in-order reliable stream for a round trip. The receiver keeps
**	the first copy of each message (delivery can be out of order, as with UDP). Until a peer is
**	connected (or, when it connects to us, until its first message), up to 256 messages for it
**	wait in a queue.
**	Built without GNS (no ZH2_HAS_GNS) everything falls through to UDP.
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
};
extern ZH2NetCounters g_zh2NetCounters;

/// The ConnectionManager's match transport uses GNS (call right after creating it).
void zh2NetTransportUseGns( Transport *transport );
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
/// Close the GNS sockets of this transport (Transport::reset).
void zh2NetTransportClose( Transport *transport );
