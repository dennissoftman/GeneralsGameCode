/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the in-game Transport on GameNetworkingSockets. See ZH2NetTransport.h.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/ZH2NetTransport.h"

#include "GameNetwork/NetworkDefs.h"
#include "GameNetwork/Transport.h"
#include "GameNetwork/udp.h"
#include "GameNetwork/ZH2Net.h"

#if defined(ZH2_HAS_GNS)
#include <steam/steamnetworkingsockets.h>
#include <steam/isteamnetworkingutils.h>
#endif

#include <algorithm>
#include <deque>
#include <set>
#include <vector>

ZH2NetCounters g_zh2NetCounters;

#if defined(ZH2_HAS_GNS)

namespace
{
	constexpr size_t ADDRESS_BYTES = 6;		///< sender's game address in front of every message
	constexpr size_t MAX_PENDING = 256;
	// Every game message gets a sequence number per peer and goes out twice:
	// - reliable (KIND_RELIABLE): the game resends unacknowledged commands only after 2 s
	//   (Connection::m_retryTime), so a message must never be lost for good;
	// - unreliable, bundled with the last REDUNDANT messages to that peer (KIND_BUNDLE): the reliable
	//   stream is in order, so one lost packet holds every later message for about a round trip (twice
	//   through the packet router), which stalled the match. With the bundle, the next packet (one frame
	//   later) already carries what was lost.
	// The receiver delivers whichever copy comes first and drops the rest. Delivery can be out of order,
	// as with the UDP the game was written for.
	constexpr Int SEND_FLAGS = k_nSteamNetworkingSend_ReliableNoNagle;
	constexpr Int BUNDLE_FLAGS = k_nSteamNetworkingSend_UnreliableNoNagle;
	constexpr UnsignedByte KIND_RELIABLE = 0;		///< [seq 4][message]
	constexpr UnsignedByte KIND_BUNDLE = 1;			///< { [seq 4][length 2][message] } oldest first
	// a client's message for another client, sent to the host, which passes the inner message on unchanged
	// (it starts with the sender's address, so the receiver takes it as the sender's):
	constexpr UnsignedByte KIND_FORWARD_RELIABLE = 2;	///< [to ip 4][to port 2][inner KIND_RELIABLE message], sent on reliable
	constexpr UnsignedByte KIND_FORWARD_BUNDLE = 3;		///< [to ip 4][to port 2][inner KIND_BUNDLE message], sent on unreliable
	constexpr size_t REDUNDANT = 3;
	constexpr size_t MAX_BUNDLE_BYTES = 1100;		///< stay within one UDP packet

	typedef unsigned long long PeerKey;

	PeerKey keyOf( UnsignedInt ip, UnsignedShort port )
	{
		return ((PeerKey)ip << 16) | port;
	}

	struct Peer
	{
		PeerKey key = 0;							///< 0 until we know who it is
		HSteamNetConnection conn = k_HSteamNetConnection_Invalid;
		Bool connected = FALSE;
		Bool relayed = FALSE;							///< a client we reach through the host (no connection of its own)
		std::deque< std::vector<UnsignedByte> > pending;	///< reliable messages for it, ready to send
		UnsignedInt sendSeq = 0;						///< last sequence number sent
		std::deque< std::pair< UnsignedInt, std::vector<UnsignedByte> > > recent;	///< last messages sent, for bundles
		UnsignedInt recvNext = 1;						///< every sequence number below this was delivered
		std::set<UnsignedInt> recvAhead;				///< delivered ones at or above recvNext
	};

	struct Received
	{
		PeerKey key;
		std::vector<UnsignedByte> data;		///< without the address
	};

	struct GnsTransport
	{
		Transport *owner = nullptr;
		Bool open = FALSE;
		PeerKey myKey = 0;
		HSteamListenSocket listen = k_HSteamListenSocket_Invalid;
		HSteamNetPollGroup group = k_HSteamNetPollGroup_Invalid;
		std::vector<Peer> peers;
		std::deque<Received> inbox;
	};

	std::vector<Transport *> s_gnsTransports;	///< transports that should use GNS
	UnsignedInt s_pumps = 0, s_callbacks = 0, s_received = 0, s_dials = 0;	///< for ZH2_NET_VERBOSE
	GnsTransport s_active;						///< the open one (one match at a time)
	Bool s_hostKnown = FALSE;					///< zh2NetTransportSetHost was called for this match
	Bool s_iAmHost = FALSE;
	PeerKey s_hostKey = 0;						///< the host's address when we are a client

	Bool usesGns( Transport *transport )
	{
		return std::find( s_gnsTransports.begin(), s_gnsTransports.end(), transport ) != s_gnsTransports.end();
	}

	/// a client reaches the other clients through the host
	Bool viaHost( PeerKey key )
	{
		return s_hostKnown && !s_iAmHost && key != s_hostKey;
	}

	Peer *findPeerByKey( PeerKey key )
	{
		for (Peer &p : s_active.peers)
			if (p.key == key)
				return &p;
		return nullptr;
	}

	Peer *findPeerByConn( HSteamNetConnection conn )
	{
		for (Peer &p : s_active.peers)
			if (p.conn == conn)
				return &p;
		return nullptr;
	}

	void removePeer( HSteamNetConnection conn )
	{
		s_active.peers.erase( std::remove_if( s_active.peers.begin(), s_active.peers.end(),
			[conn]( const Peer &p ) { return p.conn == conn; } ), s_active.peers.end() );
	}

	void flushPending( Peer &peer )
	{
		if (!peer.connected || peer.key == 0)
			return;
		ISteamNetworkingSockets *gns = SteamNetworkingSockets();
		while (!peer.pending.empty())
		{
			const std::vector<UnsignedByte> &m = peer.pending.front();
			gns->SendMessageToConnection( peer.conn, m.data(), (uint32)m.size(), SEND_FLAGS, nullptr );
			peer.pending.pop_front();
		}
	}

	void onConnectionStatus( SteamNetConnectionStatusChangedCallback_t *info );

	/// Connect to a peer we talk to directly, when we have the higher address (the other one dials us).
	void dial( Peer &peer )
	{
		if (!s_active.open || peer.relayed || peer.conn != k_HSteamNetConnection_Invalid || peer.key == 0 || s_active.myKey <= peer.key)
			return;
		SteamNetworkingIPAddr addr;
		addr.SetIPv4( (UnsignedInt)(peer.key >> 16), (UnsignedShort)(peer.key & 0xffff) );
		SteamNetworkingConfigValue_t opt;
		opt.SetPtr( k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, (void *)onConnectionStatus );
		peer.conn = SteamNetworkingSockets()->ConnectByIPAddress( addr, 1, &opt );
		++s_dials;
		if (peer.conn != k_HSteamNetConnection_Invalid)
			SteamNetworkingSockets()->SetConnectionPollGroup( peer.conn, s_active.group );
	}

	/// The entry for an address, made if needed. Careful: making one moves the others (a vector).
	Peer *peerFor( PeerKey key )
	{
		Peer *peer = findPeerByKey( key );
		if (peer == nullptr)
		{
			Peer fresh;
			fresh.key = key;
			fresh.relayed = viaHost( key );
			s_active.peers.push_back( fresh );
			peer = &s_active.peers.back();
		}
		dial( *peer );
		return peer;
	}

	/// Send one GNS message on a peer's connection; until it is connected, a reliable one waits.
	Bool sendOn( Peer &peer, const std::vector<UnsignedByte> &m, Bool reliable )
	{
		if (peer.connected && peer.conn != k_HSteamNetConnection_Invalid)
		{
			const EResult r = SteamNetworkingSockets()->SendMessageToConnection( peer.conn, m.data(), (uint32)m.size(),
				reliable ? SEND_FLAGS : BUNDLE_FLAGS, nullptr );
			if (r != k_EResultOK && reliable)
				++g_zh2NetCounters.sendFailed;
			return r == k_EResultOK;
		}
		if (!reliable)
			return TRUE;	// a bundle only repeats what the reliable copy carries
		if (peer.pending.size() >= MAX_PENDING)
		{
			peer.pending.pop_front();
			++g_zh2NetCounters.sendFailed;
		}	// like a lost UDP packet: the game resends what matters
		peer.pending.push_back( m );
		return TRUE;
	}

	/// The host passes a client's message on to the client it is for.
	void forward( PeerKey to, const UnsignedByte *inner, size_t size, Bool reliable )
	{
		if (to == s_active.myKey || size <= ADDRESS_BYTES)
			return;
		Peer *dest = findPeerByKey( to );
		if (dest == nullptr)
		{
			if (!reliable)
				return;
			dest = peerFor( to );
		}
		++g_zh2NetCounters.forwarded;
		sendOn( *dest, std::vector<UnsignedByte>( inner, inner + size ), reliable );
	}

	/// Takes one received game message: into the inbox unless it was delivered already.
	Bool deliver( Peer &peer, PeerKey key, UnsignedInt seq, const UnsignedByte *data, size_t size )
	{
		if (seq < peer.recvNext || peer.recvAhead.count( seq ) != 0)
		{
			++g_zh2NetCounters.duplicates;
			return FALSE;
		}
		peer.recvAhead.insert( seq );
		if (peer.recvAhead.size() > 4096)	// a message the sender dropped (pending queue full) never comes
			peer.recvNext = *peer.recvAhead.begin();
		while (!peer.recvAhead.empty() && *peer.recvAhead.begin() == peer.recvNext)
		{
			peer.recvAhead.erase( peer.recvAhead.begin() );
			++peer.recvNext;
		}
		Received r;
		r.key = key;
		r.data.assign( data, data + size );
		s_active.inbox.push_back( std::move( r ) );
		return TRUE;
	}

	/// The game messages in one GNS message (after the address): KIND_RELIABLE or KIND_BUNDLE.
	void unpack( Peer &peer, PeerKey key, const UnsignedByte *p, size_t size )
	{
		if (size < 1 + sizeof(UnsignedInt))
			return;
		const UnsignedByte kind = p[0];
		++p;
		--size;
		UnsignedInt seq;
		if (kind == KIND_RELIABLE)
		{
			memcpy( &seq, p, sizeof(seq) );
			deliver( peer, key, seq, p + sizeof(seq), size - sizeof(seq) );
			return;
		}
		while (size >= sizeof(seq) + sizeof(UnsignedShort))
		{
			UnsignedShort len;
			memcpy( &seq, p, sizeof(seq) );
			memcpy( &len, p + sizeof(seq), sizeof(len) );
			p += sizeof(seq) + sizeof(len);
			size -= sizeof(seq) + sizeof(len);
			if (len > size)
				break;
			const Bool older = len < size;	// not the newest message of the bundle
			if (deliver( peer, key, seq, p, len ) && older)
				++g_zh2NetCounters.recovered;
			p += len;
			size -= len;
		}
	}

	void onConnectionStatus( SteamNetConnectionStatusChangedCallback_t *info )
	{
		ISteamNetworkingSockets *gns = SteamNetworkingSockets();
		const HSteamNetConnection conn = info->m_hConn;
		++s_callbacks;
		switch (info->m_info.m_eState)
		{
		case k_ESteamNetworkingConnectionState_Connecting:
			if (info->m_info.m_hListenSocket != k_HSteamListenSocket_Invalid)
			{
				// a peer with a higher address dials us; it says who it is in its first message
				if (!s_active.open || gns->AcceptConnection( conn ) != k_EResultOK)
				{
					gns->CloseConnection( conn, 0, "not accepting", false );
					break;
				}
				gns->SetConnectionPollGroup( conn, s_active.group );
				Peer peer;
				peer.conn = conn;
				s_active.peers.push_back( peer );
				DEBUG_LOG(("ZH2NetTransport: accepted %s", info->m_info.m_szConnectionDescription));
			}
			break;
		case k_ESteamNetworkingConnectionState_Connected:
			if (Peer *peer = findPeerByConn( conn ))
			{
				peer->connected = TRUE;
				DEBUG_LOG(("ZH2NetTransport: connected %s", info->m_info.m_szConnectionDescription));
				flushPending( *peer );
			}
			break;
		case k_ESteamNetworkingConnectionState_ClosedByPeer:
		case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
			// the game notices the silence (disconnect screen); a later write to it dials again
			DEBUG_LOG(("ZH2NetTransport: closed %s: %s", info->m_info.m_szConnectionDescription, info->m_info.m_szEndDebug));
			if (getenv( "ZH2_NET_VERBOSE" ) != nullptr)
				printf( "zh2nettransport: closed %s, state %d, reason %d: %s\n", info->m_info.m_szConnectionDescription, (Int)info->m_info.m_eState, info->m_info.m_eEndReason, info->m_info.m_szEndDebug );
			removePeer( conn );
			gns->CloseConnection( conn, 0, nullptr, false );
			break;
		default:
			break;
		}
	}

	void pump()
	{
		ISteamNetworkingSockets *gns = SteamNetworkingSockets();
		++s_pumps;
		gns->RunCallbacks();
		SteamNetworkingMessage_t *msgs[64];
		Int n;
		while ((n = gns->ReceiveMessagesOnPollGroup( s_active.group, msgs, 64 )) > 0)
		{
			for (Int i = 0; i < n; ++i)
			{
				SteamNetworkingMessage_t *m = msgs[i];
				++s_received;
				if (m->m_cbSize > (Int)ADDRESS_BYTES)
				{
					const UnsignedByte *p = (const UnsignedByte *)m->m_pData;
					UnsignedInt ip;
					UnsignedShort port;
					memcpy( &ip, p, sizeof(ip) );
					memcpy( &port, p + sizeof(ip), sizeof(port) );
					const PeerKey key = keyOf( ip, port );
					if (Peer *peer = findPeerByConn( m->m_conn ))
					{
						if (peer->key == 0)
						{
							// first message of a peer that dialed us: drop an older entry for that address
							// (messages queued for it before it connected move over, and what we know of its
							// stream when we reached it through the old host)
							for (size_t j = 0; j < s_active.peers.size(); ++j)
							{
								Peer &other = s_active.peers[j];
								if (&other != peer && other.key == key && other.conn == k_HSteamNetConnection_Invalid)
								{
									peer->pending.insert( peer->pending.end(), other.pending.begin(), other.pending.end() );
									peer->sendSeq = other.sendSeq;
									peer->recent = other.recent;
									peer->recvNext = other.recvNext;
									peer->recvAhead = other.recvAhead;
									const HSteamNetConnection mine = peer->conn;
									s_active.peers.erase( s_active.peers.begin() + j );
									peer = findPeerByConn( mine );
									break;
								}
							}
							peer->key = key;
							flushPending( *peer );
						}
						const UnsignedByte *body = p + ADDRESS_BYTES;
						const size_t bodySize = (size_t)m->m_cbSize - ADDRESS_BYTES;
						if (key == peer->key && (body[0] == KIND_FORWARD_RELIABLE || body[0] == KIND_FORWARD_BUNDLE))
						{
							// a client's message for another client: pass it on
							if (bodySize > 1 + ADDRESS_BYTES)
							{
								UnsignedInt toIp;
								UnsignedShort toPort;
								memcpy( &toIp, body + 1, sizeof(toIp) );
								memcpy( &toPort, body + 1 + sizeof(toIp), sizeof(toPort) );
								forward( keyOf( toIp, toPort ), body + 1 + ADDRESS_BYTES, bodySize - 1 - ADDRESS_BYTES,
									body[0] == KIND_FORWARD_RELIABLE );
							}
						}
						else if (key == peer->key)
						{
							unpack( *peer, key, body, bodySize );
						}
						else
						{
							// the host passed on another client's message: that client's stream
							Peer *from = findPeerByKey( key );
							if (from == nullptr)
							{
								Peer fresh;
								fresh.key = key;
								fresh.relayed = TRUE;
								s_active.peers.push_back( fresh );
								from = &s_active.peers.back();
							}
							unpack( *from, key, body, bodySize );
						}
					}
				}
				m->Release();
			}
		}
	}

	void closeActive()
	{
		if (!s_active.open)
			return;
		ISteamNetworkingSockets *gns = SteamNetworkingSockets();
		for (Peer &p : s_active.peers)
			if (p.conn != k_HSteamNetConnection_Invalid)
				gns->CloseConnection( p.conn, 0, "game over", true );
		if (s_active.listen != k_HSteamListenSocket_Invalid)
			gns->CloseListenSocket( s_active.listen );
		if (s_active.group != k_HSteamNetPollGroup_Invalid)
			gns->DestroyPollGroup( s_active.group );
		s_active = GnsTransport();
	}
}

void zh2NetTransportUseGns( Transport *transport )
{
	if (transport != nullptr && !usesGns( transport ))
		s_gnsTransports.push_back( transport );
}

Bool zh2NetTransportOnGns( Transport *transport )
{
	return s_active.open && s_active.owner == transport;
}

Real zh2NetTransportRunAheadLatency( Transport *transport, Real measured, Int fps )
{
	const Int ping = zh2NetTransportOnGns( transport ) ? zh2NetTransportMaxPing() : -1;
	if (ping < 0 || fps <= 0)
		return measured;
	return std::max( measured, (ping + 1000.0f / fps) / 1000.0f );
}

void zh2NetTransportForget( Transport *transport )
{
	zh2NetTransportClose( transport );
	s_hostKnown = FALSE;	// the next match names its host
	s_iAmHost = FALSE;
	s_hostKey = 0;
	s_gnsTransports.erase( std::remove( s_gnsTransports.begin(), s_gnsTransports.end(), transport ), s_gnsTransports.end() );
}

Int zh2NetTransportBind( Transport *transport, UDP &udp, UnsignedInt ip, UnsignedShort port )
{
	if (!usesGns( transport ))
		return udp.Bind( ip, port );
	if (!zh2NetEnsureGns())
		return -1;
	closeActive();
	ISteamNetworkingSockets *gns = SteamNetworkingSockets();
	SteamNetworkingIPAddr addr;
	addr.Clear();	// every interface, like the UDP socket
	addr.m_port = port;
	SteamNetworkingConfigValue_t opt;
	opt.SetPtr( k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, (void *)onConnectionStatus );
	s_active.listen = gns->CreateListenSocketIP( addr, 1, &opt );
	if (s_active.listen == k_HSteamListenSocket_Invalid)
	{
		DEBUG_LOG(("ZH2NetTransport: can't listen on port %d", port));
		return -1;
	}
	s_active.group = gns->CreatePollGroup();
	s_active.owner = transport;
	s_active.myKey = keyOf( ip, port );
	s_active.open = TRUE;
	DEBUG_LOG(("ZH2NetTransport: listening on port %d as %X:%d", port, ip, port));
	return 0;
}

Int zh2NetTransportWrite( Transport *transport, UDP &udp, const unsigned char *msg, UnsignedInt len, UnsignedInt ip, UnsignedShort port )
{
	if (!usesGns( transport ))
		return udp.Write( msg, len, ip, port );
	if (!s_active.open || s_active.owner != transport)
		return -1;

	const PeerKey key = keyOf( ip, port );
	if (key == s_active.myKey)
		return (Int)len;
	if (viaHost( key ))
		peerFor( s_hostKey );	// first, so the pointer below stays valid
	Peer *peer = peerFor( key );

	const UnsignedInt seq = ++peer->sendSeq;
	const UnsignedInt myIp = (UnsignedInt)(s_active.myKey >> 16);
	const UnsignedShort myPort = (UnsignedShort)(s_active.myKey & 0xffff);
	auto header = [&]( std::vector<UnsignedByte> &out, UnsignedByte kind )
	{
		out.resize( ADDRESS_BYTES + 1 );
		memcpy( out.data(), &myIp, sizeof(myIp) );
		memcpy( out.data() + sizeof(myIp), &myPort, sizeof(myPort) );
		out[ADDRESS_BYTES] = kind;
	};
	auto append = [&]( std::vector<UnsignedByte> &out, const void *data, size_t size )
	{
		const UnsignedByte *b = (const UnsignedByte *)data;
		out.insert( out.end(), b, b + size );
	};

	std::vector<UnsignedByte> m;
	header( m, KIND_RELIABLE );
	append( m, &seq, sizeof(seq) );
	append( m, msg, len );

	peer->recent.emplace_back( seq, std::vector<UnsignedByte>( msg, msg + len ) );
	if (peer->recent.size() > REDUNDANT + 1)
		peer->recent.pop_front();

	// the bundle: newest message always, older ones while they fit
	std::vector<UnsignedByte> bundle;
	header( bundle, KIND_BUNDLE );
	size_t first = peer->recent.size() - 1;
	const size_t forwardBytes = peer->relayed ? 1 + ADDRESS_BYTES * 2 : 0;	// the host's wrapping
	size_t bytes = forwardBytes + bundle.size() + sizeof(UnsignedInt) + sizeof(UnsignedShort) + len;
	while (first > 0 && bytes + sizeof(UnsignedInt) + sizeof(UnsignedShort) + peer->recent[first - 1].second.size() <= MAX_BUNDLE_BYTES)
	{
		--first;
		bytes += sizeof(UnsignedInt) + sizeof(UnsignedShort) + peer->recent[first].second.size();
	}
	for (size_t i = first; i < peer->recent.size(); ++i)
	{
		const UnsignedShort size = (UnsignedShort)peer->recent[i].second.size();
		append( bundle, &peer->recent[i].first, sizeof(UnsignedInt) );
		append( bundle, &size, sizeof(size) );
		append( bundle, peer->recent[i].second.data(), size );
	}

	if (peer->relayed)
	{
		// another client: through the host, wrapped with its address
		auto wrap = [&]( UnsignedByte kind, const std::vector<UnsignedByte> &inner )
		{
			std::vector<UnsignedByte> out;
			header( out, kind );
			append( out, &ip, sizeof(ip) );
			append( out, &port, sizeof(port) );
			append( out, inner.data(), inner.size() );
			return out;
		};
		Peer *host = findPeerByKey( s_hostKey );
		if (host == nullptr)
			return -1;
		sendOn( *host, wrap( KIND_FORWARD_BUNDLE, bundle ), FALSE );	// the bundle first: it overtakes nothing
		return sendOn( *host, wrap( KIND_FORWARD_RELIABLE, m ), TRUE ) ? (Int)len : -1;
	}
	sendOn( *peer, bundle, FALSE );
	return sendOn( *peer, m, TRUE ) ? (Int)len : -1;
}

void zh2NetTransportSetHost( Bool iAmHost, UnsignedInt ip, UnsignedShort port )
{
	s_hostKnown = TRUE;
	s_iAmHost = iAmHost;
	s_hostKey = iAmHost ? 0 : keyOf( ip, port );
	// a new packet router (the old one left): clients we reached through the old host are now reached
	// directly (we are the host now) or through the new one
	for (Peer &p : s_active.peers)
	{
		const Bool relay = viaHost( p.key );
		if (p.relayed && !relay)
			p.relayed = FALSE;
		else if (!p.relayed && relay && p.conn == k_HSteamNetConnection_Invalid)
			p.relayed = TRUE;
	}
	if (s_active.open)
	{
		if (!iAmHost)
			peerFor( s_hostKey );
		for (Peer &p : s_active.peers)
			dial( p );
	}
	DEBUG_LOG(("ZH2NetTransport: %s", iAmHost ? "we are the host" : "host set"));
}

Int zh2NetTransportRetryTime( Transport *transport, Int udpRetryTime )
{
	return zh2NetTransportOnGns( transport ) ? 10000 : udpRetryTime;
}

Int zh2NetTransportRead( Transport *transport, UDP &udp, unsigned char *msg, UnsignedInt len, sockaddr_in *from )
{
	if (!usesGns( transport ))
		return udp.Read( msg, len, from );
	if (!s_active.open || s_active.owner != transport)
		return -1;
	if (s_active.inbox.empty())
		pump();
	if (s_active.inbox.empty())
		return 0;
	// Transport drops a message it has no free slot for (fine for UDP, where the game resends after
	// 2 s); GNS keeps it for the next read instead
	Bool room = FALSE;
	for (const TransportMessage &slot : transport->m_inBuffer)
	{
		if (slot.length <= 0)
		{
			room = TRUE;
			break;
		}
	}
	if (!room)
	{
		++g_zh2NetCounters.inboxFull;
		return 0;
	}
	Received r = std::move( s_active.inbox.front() );
	s_active.inbox.pop_front();
	const UnsignedInt size = std::min( (UnsignedInt)r.data.size(), len );
	memcpy( msg, r.data.data(), size );
	memset( from, 0, sizeof(*from) );
	from->sin_family = AF_INET;
	from->sin_addr.S_un.S_addr = htonl( (UnsignedInt)(r.key >> 16) );
	from->sin_port = htons( (UnsignedShort)(r.key & 0xffff) );
	return (Int)size;
}

void zh2NetTransportClose( Transport *transport )
{
	if (s_active.open && s_active.owner == transport)
		closeActive();
}

Int zh2NetTransportMaxPing()
{
	Int worst = -1;
	if (!s_active.open)
		return worst;
	for (const Peer &p : s_active.peers)
	{
		SteamNetConnectionRealTimeStatus_t rt;
		if (p.connected && SteamNetworkingSockets()->GetConnectionRealTimeStatus( p.conn, &rt, 0, nullptr ) == k_EResultOK)
			worst = std::max( worst, rt.m_nPing );
	}
	return worst;
}

AsciiString zh2NetTransportStatus()
{
	if (!s_active.open)
		return "UDP";
	AsciiString status;
	Int connected = 0;
	AsciiString pings;
	for (const Peer &p : s_active.peers)
	{
		if (!p.connected)
			continue;
		++connected;
		SteamNetConnectionRealTimeStatus_t rt;
		if (SteamNetworkingSockets()->GetConnectionRealTimeStatus( p.conn, &rt, 0, nullptr ) == k_EResultOK)
		{
			AsciiString one;
			one.format( "%s%d", pings.isEmpty() ? "" : "/", rt.m_nPing );
			pings.concat( one );
		}
	}
	Int relayed = 0;
	for (const Peer &p : s_active.peers)
		relayed += p.relayed ? 1 : 0;
	status.format( "GNS: %d peers connected, ping %s ms", connected, pings.isEmpty() ? "-" : pings.str() );
	if (relayed > 0)
	{
		AsciiString more;
		more.format( ", %d via host", relayed );
		status.concat( more );
	}
	if (getenv( "ZH2_NET_VERBOSE" ) != nullptr)
	{
		AsciiString counts;
		counts.format( " pumps %u callbacks %u received %u dials %u", s_pumps, s_callbacks, s_received, s_dials );
		status.concat( counts );
		for (const Peer &p : s_active.peers)
		{
			AsciiString one;
			const UnsignedInt ip = (UnsignedInt)(p.key >> 16);
			one.format( " [%d.%d.%d.%d:%u conn %u %s pending %u]", PRINTF_IP_AS_4_INTS(ip), (UnsignedInt)(p.key & 0xffff),
				(UnsignedInt)p.conn, p.connected ? "connected" : "waiting", (UnsignedInt)p.pending.size() );
			status.concat( one );
		}
	}
	return status;
}

#else // no GameNetworkingSockets: plain UDP

void zh2NetTransportUseGns( Transport * ) {}
Bool zh2NetTransportOnGns( Transport * ) { return FALSE; }
Real zh2NetTransportRunAheadLatency( Transport *, Real measured, Int ) { return measured; }
void zh2NetTransportForget( Transport * ) {}
void zh2NetTransportSetHost( Bool, UnsignedInt, UnsignedShort ) {}
Int zh2NetTransportRetryTime( Transport *, Int udpRetryTime ) { return udpRetryTime; }
Int zh2NetTransportBind( Transport *, UDP &udp, UnsignedInt ip, UnsignedShort port ) { return udp.Bind( ip, port ); }
Int zh2NetTransportWrite( Transport *, UDP &udp, const unsigned char *msg, UnsignedInt len, UnsignedInt ip, UnsignedShort port ) { return udp.Write( msg, len, ip, port ); }
Int zh2NetTransportRead( Transport *, UDP &udp, unsigned char *msg, UnsignedInt len, sockaddr_in *from ) { return udp.Read( msg, len, from ); }
void zh2NetTransportClose( Transport * ) {}
Int zh2NetTransportMaxPing() { return -1; }
AsciiString zh2NetTransportStatus() { return "UDP"; }

#endif
