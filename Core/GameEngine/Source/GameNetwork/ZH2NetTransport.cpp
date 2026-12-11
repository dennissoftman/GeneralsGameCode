/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the match and LAN lobby Transports on GameNetworkingSockets. See ZH2NetTransport.h.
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
	// Every game message gets a sequence number per peer and channel. The match sends each one twice:
	// - reliable (KIND_RELIABLE): the game's own resend is only a backstop, so a message must never be
	//   lost for good;
	// - unreliable, bundled with the last REDUNDANT messages to that peer (KIND_BUNDLE): the reliable
	//   stream is in order, so one lost packet holds every later message for about a round trip (twice
	//   through the packet router), which stalled the match. With the bundle, the next packet (one frame
	//   later) already carries what was lost.
	// The lobby sends reliable only (a few messages a second, nothing waits on them).
	// The receiver delivers whichever copy comes first and drops the rest. Delivery can be out of order,
	// as with the UDP the game was written for.
	constexpr Int SEND_FLAGS = k_nSteamNetworkingSend_ReliableNoNagle;
	constexpr Int BUNDLE_FLAGS = k_nSteamNetworkingSend_UnreliableNoNagle;
	// the byte after the address: channel in the high 4 bits, kind in the low 4
	constexpr UnsignedByte KIND_RELIABLE = 0;		///< [seq 4][message]
	constexpr UnsignedByte KIND_BUNDLE = 1;			///< { [seq 4][length 2][message] } oldest first
	// a client's message for another client, sent to the host, which passes the inner message on unchanged
	// (it starts with the sender's address, so the receiver takes it as the sender's):
	constexpr UnsignedByte KIND_FORWARD_RELIABLE = 2;	///< [to ip 4][to port 2][inner message], sent on reliable
	constexpr UnsignedByte KIND_FORWARD_BUNDLE = 3;		///< [to ip 4][to port 2][inner bundle], sent on unreliable
	// the first message each side sends on a new connection (any channel byte): who it is. The address a
	// player dialed (a public IP for direct IP) can differ from the one it plays under (its LAN address).
	constexpr UnsignedByte KIND_HELLO = 4;			///< [identity ip 4][identity port 2]
	// the host's answer when a client's identity is taken (two homes with the same LAN address): play as this
	constexpr UnsignedByte KIND_IDENTITY = 5;		///< [identity ip 4][identity port 2]
	constexpr UnsignedInt VIRTUAL_IP_BASE = 0x0afe0000u;	///< 10.254.0.N for identities the host hands out
	constexpr Int CHANNEL_MATCH = 0;
	constexpr Int CHANNEL_LOBBY = 1;
	constexpr Int CHANNELS = 2;
	constexpr size_t REDUNDANT = 3;
	constexpr size_t MAX_BUNDLE_BYTES = 1100;		///< stay within one UDP packet

	typedef unsigned long long PeerKey;

	PeerKey keyOf( UnsignedInt ip, UnsignedShort port )
	{
		return ((PeerKey)ip << 16) | port;
	}

	/// Where a game address is really reached. Tests on one PC give each instance a LAN address 127.0.0.N
	/// (-zh2lanip), but GNS can't reach 127.0.0.2 and up on Windows: that instance listens on 127.0.0.1
	/// at port + N - 1 instead.
	/// Addresses the player typed (direct IP): dialed exactly as typed, with the port typed
	struct Route
	{
		PeerKey key;					///< the address as the lobby knows it (the game port)
		UnsignedShort realPort;
	};
	std::vector<Route> s_routes;
	UnsignedShort s_listenPortOverride = 0;		///< tests: -zh2lanip a.b.c.d@port

	SteamNetworkingIPAddr realAddress( PeerKey key )
	{
		for (const Route &r : s_routes)
		{
			if (r.key == key)
			{
				SteamNetworkingIPAddr addr;
				addr.SetIPv4( (UnsignedInt)(key >> 16), r.realPort );
				return addr;
			}
		}
		UnsignedInt ip = (UnsignedInt)(key >> 16);
		UnsignedShort port = (UnsignedShort)(key & 0xffff);
		if ((ip >> 24) == 127 && ip != 0x7f000001u)
		{
			port = (UnsignedShort)(port + (ip & 0xff) - 1);
			ip = 0x7f000001u;
		}
		SteamNetworkingIPAddr addr;
		addr.SetIPv4( ip, port );
		return addr;
	}

	/// One GNS connection to a remote game, shared by the lobby and the match.
	struct Link
	{
		PeerKey key = 0;							///< who it plays as; 0 until its hello
		HSteamNetConnection conn = k_HSteamNetConnection_Invalid;
		Bool connected = FALSE;
		Bool dialed = FALSE;						///< we connected to it (else it connected to us)
		PeerKey dialKey = 0;						///< the address we dialed
		PeerKey claimed = 0;						///< the identity it claimed, when the host gave it another one
		std::deque< std::vector<UnsignedByte> > pending;	///< reliable messages for it, sent once connected
	};

	/// identity -> the address that reaches it (learned when a dialed address answered as someone else)
	struct Alias
	{
		PeerKey identity;
		PeerKey address;
	};

	/// What a channel knows of one player.
	struct Peer
	{
		PeerKey key = 0;
		Bool relayed = FALSE;							///< reached through the host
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

	/// The match or the lobby: one Transport's messages.
	struct Channel
	{
		Transport *owner = nullptr;
		Bool open = FALSE;
		Bool bundles = FALSE;
		Bool hostKnown = FALSE;			///< who the host is was set
		Bool iAmHost = FALSE;
		PeerKey hostKey = 0;			///< the host's address when we are a client
		std::vector<Peer> peers;
		std::deque<Received> inbox;
	};

	struct Socket
	{
		Bool open = FALSE;
		PeerKey myKey = 0;
		HSteamListenSocket listen = k_HSteamListenSocket_Invalid;
		HSteamNetPollGroup group = k_HSteamNetPollGroup_Invalid;
		std::vector<Link> links;
	};

	struct Registered
	{
		Transport *transport;
		Int channel;
	};

	std::vector<Registered> s_registered;		///< transports that use GNS, and their channel
	UnsignedInt s_pumps = 0, s_callbacks = 0, s_received = 0, s_dials = 0;	///< for ZH2_NET_VERBOSE
	Socket s_socket;
	Channel s_channels[CHANNELS];
	std::vector<Alias> s_aliases;
	UnsignedInt s_nextVirtual = 1;

	/// the identity an address stands for (a dialed address that answered as someone else)
	PeerKey canonical( PeerKey key )
	{
		for (const Alias &a : s_aliases)
			if (a.address == key)
				return a.identity;
		return key;
	}

	/// where to dial an identity
	PeerKey dialAddressOf( PeerKey identity )
	{
		for (const Alias &a : s_aliases)
			if (a.identity == identity)
				return a.address;
		return identity;
	}

	Int channelOf( Transport *transport )
	{
		for (const Registered &r : s_registered)
			if (r.transport == transport)
				return r.channel;
		return -1;
	}

	/// the channel this transport has open, or null
	Channel *openChannel( Transport *transport )
	{
		const Int c = channelOf( transport );
		if (c < 0 || !s_channels[c].open || s_channels[c].owner != transport)
			return nullptr;
		return &s_channels[c];
	}

	/// a client reaches the other clients through the host
	Bool viaHost( const Channel &ch, PeerKey key )
	{
		return ch.hostKnown && !ch.iAmHost && key != ch.hostKey;
	}

	Link *findLink( PeerKey key )
	{
		for (Link &l : s_socket.links)
			if (l.key == key)
				return &l;
		return nullptr;
	}

	Link *findLinkByConn( HSteamNetConnection conn )
	{
		for (Link &l : s_socket.links)
			if (l.conn == conn)
				return &l;
		return nullptr;
	}

	void removeLink( HSteamNetConnection conn )
	{
		s_socket.links.erase( std::remove_if( s_socket.links.begin(), s_socket.links.end(),
			[conn]( const Link &l ) { return l.conn == conn; } ), s_socket.links.end() );
	}

	Peer *findPeer( Channel &ch, PeerKey key )
	{
		for (Peer &p : ch.peers)
			if (p.key == key)
				return &p;
		return nullptr;
	}

	Peer &peerFor( Channel &ch, PeerKey key )
	{
		if (Peer *p = findPeer( ch, key ))
			return *p;
		Peer fresh;
		fresh.key = key;
		fresh.relayed = viaHost( ch, key );
		ch.peers.push_back( fresh );
		return ch.peers.back();
	}

	/// Clients dial the host and the host waits for them. Before a host is known (the match runner's
	/// first moments) the higher address dials, so a pair never ends up with two connections.
	Bool shouldDial( PeerKey key )
	{
		Bool anyHost = FALSE;
		for (const Channel &ch : s_channels)
		{
			if (!ch.open || !ch.hostKnown)
				continue;
			anyHost = TRUE;
			if (!ch.iAmHost && ch.hostKey == key)
				return TRUE;
		}
		return !anyHost && s_socket.myKey > key;
	}

	void flushPending( Link &link )
	{
		if (!link.connected || link.key == 0)
			return;
		ISteamNetworkingSockets *gns = SteamNetworkingSockets();
		while (!link.pending.empty())
		{
			const std::vector<UnsignedByte> &m = link.pending.front();
			gns->SendMessageToConnection( link.conn, m.data(), (uint32)m.size(), SEND_FLAGS, nullptr );
			link.pending.pop_front();
		}
	}

	void onConnectionStatus( SteamNetConnectionStatusChangedCallback_t *info );

	/// a hello or identity message on a link (channel byte 0)
	void sendControl( Link &link, UnsignedByte kind, PeerKey what )
	{
		std::vector<UnsignedByte> m( ADDRESS_BYTES + 1 + ADDRESS_BYTES );
		const UnsignedInt myIp = (UnsignedInt)(s_socket.myKey >> 16);
		const UnsignedShort myPort = (UnsignedShort)(s_socket.myKey & 0xffff);
		const UnsignedInt ip = (UnsignedInt)(what >> 16);
		const UnsignedShort port = (UnsignedShort)(what & 0xffff);
		memcpy( m.data(), &myIp, sizeof(myIp) );
		memcpy( m.data() + sizeof(myIp), &myPort, sizeof(myPort) );
		m[ADDRESS_BYTES] = kind;
		memcpy( m.data() + ADDRESS_BYTES + 1, &ip, sizeof(ip) );
		memcpy( m.data() + ADDRESS_BYTES + 1 + sizeof(ip), &port, sizeof(port) );
		SteamNetworkingSockets()->SendMessageToConnection( link.conn, m.data(), (uint32)m.size(), SEND_FLAGS, nullptr );
	}

	void dial( Link &link )
	{
		if (!s_socket.open || link.conn != k_HSteamNetConnection_Invalid || link.key == 0 || !shouldDial( link.key ))
			return;
		link.dialed = TRUE;
		link.dialKey = dialAddressOf( link.key );
		const SteamNetworkingIPAddr addr = realAddress( link.dialKey );
		SteamNetworkingConfigValue_t opt;
		opt.SetPtr( k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, (void *)onConnectionStatus );
		link.conn = SteamNetworkingSockets()->ConnectByIPAddress( addr, 1, &opt );
		++s_dials;
		if (link.conn != k_HSteamNetConnection_Invalid)
			SteamNetworkingSockets()->SetConnectionPollGroup( link.conn, s_socket.group );
	}

	/// The link to an address, made (and dialed, if it is ours to dial) if needed.
	Link &linkFor( PeerKey key )
	{
		Link *link = findLink( key );
		if (link == nullptr)
		{
			Link fresh;
			fresh.key = key;
			s_socket.links.push_back( fresh );
			link = &s_socket.links.back();
		}
		dial( *link );
		return *link;
	}

	/// Send one GNS message on a link; until it is connected, a reliable one waits.
	Bool sendOn( Link &link, const std::vector<UnsignedByte> &m, Bool reliable )
	{
		if (link.connected && link.conn != k_HSteamNetConnection_Invalid)
		{
			const EResult r = SteamNetworkingSockets()->SendMessageToConnection( link.conn, m.data(), (uint32)m.size(),
				reliable ? SEND_FLAGS : BUNDLE_FLAGS, nullptr );
			if (r != k_EResultOK && reliable)
				++g_zh2NetCounters.sendFailed;
			return r == k_EResultOK;
		}
		if (!reliable)
			return TRUE;	// a bundle only repeats what the reliable copy carries
		if (link.pending.size() >= MAX_PENDING)
		{
			link.pending.pop_front();
			++g_zh2NetCounters.sendFailed;
		}	// like a lost UDP packet: the game resends what matters
		link.pending.push_back( m );
		return TRUE;
	}

	/// The host passes a client's message on to the client it is for.
	void forward( PeerKey to, const UnsignedByte *inner, size_t size, Bool reliable )
	{
		if (to == s_socket.myKey || size <= ADDRESS_BYTES)
			return;
		Link *dest = findLink( to );
		if (dest == nullptr)
		{
			if (!reliable)
				return;
			dest = &linkFor( to );
		}
		++g_zh2NetCounters.forwarded;
		sendOn( *dest, std::vector<UnsignedByte>( inner, inner + size ), reliable );
	}

	/// Takes one received game message: into the channel's inbox unless it was delivered already.
	Bool deliver( Channel &ch, Peer &peer, UnsignedInt seq, const UnsignedByte *data, size_t size )
	{
		if (seq == 1 && !ch.bundles && (peer.recvNext > 1 || !peer.recvAhead.empty()))
		{
			// the lobby: the sender started over (its lobby screen opened again, say after a match) while
			// we kept counting. Without bundles nothing repeats a message, so 1 again is a new start.
			peer.recvNext = 1;
			peer.recvAhead.clear();
		}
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
		r.key = peer.key;
		r.data.assign( data, data + size );
		ch.inbox.push_back( std::move( r ) );
		return TRUE;
	}

	/// The game messages in one GNS message (from the kind byte on): KIND_RELIABLE or KIND_BUNDLE.
	void unpack( Channel &ch, Peer &peer, const UnsignedByte *p, size_t size )
	{
		if (size < 1 + sizeof(UnsignedInt))
			return;
		const UnsignedByte kind = p[0] & 0x0f;
		++p;
		--size;
		UnsignedInt seq;
		if (kind == KIND_RELIABLE)
		{
			memcpy( &seq, p, sizeof(seq) );
			deliver( ch, peer, seq, p + sizeof(seq), size - sizeof(seq) );
			return;
		}
		if (kind != KIND_BUNDLE)
			return;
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
			if (deliver( ch, peer, seq, p, len ) && older)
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
				// a client dials us; it says who it is in its first message
				if (!s_socket.open || gns->AcceptConnection( conn ) != k_EResultOK)
				{
					gns->CloseConnection( conn, 0, "not accepting", false );
					break;
				}
				gns->SetConnectionPollGroup( conn, s_socket.group );
				Link link;
				link.conn = conn;
				s_socket.links.push_back( link );
				DEBUG_LOG(("ZH2NetTransport: accepted %s", info->m_info.m_szConnectionDescription));
			}
			break;
		case k_ESteamNetworkingConnectionState_Connected:
			if (Link *link = findLinkByConn( conn ))
			{
				link->connected = TRUE;
				DEBUG_LOG(("ZH2NetTransport: connected %s", info->m_info.m_szConnectionDescription));
				sendControl( *link, KIND_HELLO, s_socket.myKey );
				flushPending( *link );
			}
			break;
		case k_ESteamNetworkingConnectionState_ClosedByPeer:
		case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
			// the game notices the silence (disconnect screen, lobby time-out); a later write to it dials again
			DEBUG_LOG(("ZH2NetTransport: closed %s: %s", info->m_info.m_szConnectionDescription, info->m_info.m_szEndDebug));
			if (getenv( "ZH2_NET_VERBOSE" ) != nullptr)
				printf( "zh2nettransport: closed %s, state %d, reason %d: %s\n", info->m_info.m_szConnectionDescription, (Int)info->m_info.m_eState, info->m_info.m_eEndReason, info->m_info.m_szEndDebug );
			removeLink( conn );
			gns->CloseConnection( conn, 0, nullptr, false );
			break;
		default:
			break;
		}
	}

	/// Messages queued for an identity before its connection said who it is move over to that connection.
	void adoptPending( Link *&link, PeerKey key )
	{
		for (size_t j = 0; j < s_socket.links.size(); ++j)
		{
			Link &other = s_socket.links[j];
			if (&other != link && other.key == key && other.conn == k_HSteamNetConnection_Invalid)
			{
				link->pending.insert( link->pending.end(), other.pending.begin(), other.pending.end() );
				const HSteamNetConnection mine = link->conn;
				s_socket.links.erase( s_socket.links.begin() + j );
				link = findLinkByConn( mine );
				break;
			}
		}
	}

	/// A connection's hello: who the other side plays as.
	void onHello( Link *&link, PeerKey identity )
	{
		if (link->dialed)
		{
			if (identity != link->key)
			{
				// the address we dialed (say a public IP) answers as its LAN identity: use that from now on
				const PeerKey dialed = link->dialKey;
				s_aliases.erase( std::remove_if( s_aliases.begin(), s_aliases.end(),
					[identity, dialed]( const Alias &a ) { return a.identity == identity || a.address == dialed; } ), s_aliases.end() );
				s_aliases.push_back( Alias{ identity, dialed } );
				const PeerKey old = link->key;
				adoptPending( link, identity );
				link->key = identity;
				for (Channel &ch : s_channels)
				{
					// what we sent to the dialed address went to this player: keep counting from there, or
					// the next message's number would look like a repeat to it
					Peer *was = findPeer( ch, old );
					if (was != nullptr)
					{
						Peer moved = *was;
						ch.peers.erase( ch.peers.begin() + (was - ch.peers.data()) );
						if (Peer *is = findPeer( ch, identity ))
							is->sendSeq = std::max( is->sendSeq, moved.sendSeq );
						else
						{
							moved.key = identity;
							ch.peers.push_back( moved );
						}
					}
					if (ch.hostKnown && !ch.iAmHost && ch.hostKey == old)
						ch.hostKey = identity;
					for (Peer &p : ch.peers)
						p.relayed = viaHost( ch, p.key );
				}
				DEBUG_LOG(("ZH2NetTransport: %X:%d answers as %X:%d", (UnsignedInt)(dialed >> 16), (Int)(dialed & 0xffff),
					(UnsignedInt)(identity >> 16), (Int)(identity & 0xffff)));
			}
		}
		else if (link->key == 0)
		{
			// a client connected to us; if another player (or we) already has its identity, it gets a new one
			Bool taken = identity == s_socket.myKey;
			for (const Link &l : s_socket.links)
				taken = taken || (&l != link && l.key == identity && l.conn != k_HSteamNetConnection_Invalid);
			PeerKey key = identity;
			if (taken)
			{
				key = ((PeerKey)(VIRTUAL_IP_BASE | s_nextVirtual++) << 16) | (identity & 0xffff);
				link->claimed = identity;
				sendControl( *link, KIND_IDENTITY, key );
				DEBUG_LOG(("ZH2NetTransport: %X:%d is taken, the client plays as %X", (UnsignedInt)(identity >> 16), (Int)(identity & 0xffff),
					(UnsignedInt)(key >> 16)));
			}
			adoptPending( link, key );
			link->key = key;
		}
		flushPending( *link );
	}

	void pump()
	{
		if (!s_socket.open)
			return;
		ISteamNetworkingSockets *gns = SteamNetworkingSockets();
		++s_pumps;
		gns->RunCallbacks();
		SteamNetworkingMessage_t *msgs[64];
		Int n;
		while (s_socket.open && (n = gns->ReceiveMessagesOnPollGroup( s_socket.group, msgs, 64 )) > 0)
		{
			for (Int i = 0; i < n; ++i)
			{
				SteamNetworkingMessage_t *m = msgs[i];
				++s_received;
				Link *link = findLinkByConn( m->m_conn );
				if (link != nullptr && m->m_cbSize > (Int)ADDRESS_BYTES + 1)
				{
					const UnsignedByte *p = (const UnsignedByte *)m->m_pData;
					UnsignedInt ip;
					UnsignedShort port;
					memcpy( &ip, p, sizeof(ip) );
					memcpy( &port, p + sizeof(ip), sizeof(port) );
					PeerKey key = keyOf( ip, port );
					const UnsignedByte *body = p + ADDRESS_BYTES;
					const size_t bodySize = (size_t)m->m_cbSize - ADDRESS_BYTES;
					const Int c = body[0] >> 4;
					const UnsignedByte kind = body[0] & 0x0f;
					if ((body[0] == KIND_HELLO || body[0] == KIND_IDENTITY) && bodySize >= 1 + ADDRESS_BYTES)
					{
						UnsignedInt idIp;
						UnsignedShort idPort;
						memcpy( &idIp, body + 1, sizeof(idIp) );
						memcpy( &idPort, body + 1 + sizeof(idIp), sizeof(idPort) );
						if (body[0] == KIND_HELLO)
							onHello( link, keyOf( idIp, idPort ) );
						else if (link->dialed)
						{
							// the host gave us another identity (ours was taken): play as that from now on
							s_socket.myKey = keyOf( idIp, idPort );
							DEBUG_LOG(("ZH2NetTransport: we play as %X:%d", idIp, (Int)idPort));
						}
					}
					else if (link->key == 0)
					{
						// before the hello (an unreliable bundle overtook it): the reliable copy follows
					}
					else if (c < CHANNELS && s_channels[c].open)
					{
						if (link->claimed != 0 && key == link->claimed)
							key = link->key;	// sent before it heard of its new identity
						Channel &ch = s_channels[c];
						if (key == link->key && (kind == KIND_FORWARD_RELIABLE || kind == KIND_FORWARD_BUNDLE))
						{
							// a client's message for another client: pass it on
							if (bodySize > 1 + ADDRESS_BYTES)
							{
								UnsignedInt toIp;
								UnsignedShort toPort;
								memcpy( &toIp, body + 1, sizeof(toIp) );
								memcpy( &toPort, body + 1 + sizeof(toIp), sizeof(toPort) );
								forward( keyOf( toIp, toPort ), body + 1 + ADDRESS_BYTES, bodySize - 1 - ADDRESS_BYTES,
									kind == KIND_FORWARD_RELIABLE );
							}
						}
						else
						{
							// from the player on this link, or another client's message the host passed on
							unpack( ch, peerFor( ch, key ), body, bodySize );
						}
					}
				}
				m->Release();
			}
		}
	}

	void closeSocket()
	{
		if (!s_socket.open)
			return;
		ISteamNetworkingSockets *gns = SteamNetworkingSockets();
		for (Link &l : s_socket.links)
			if (l.conn != k_HSteamNetConnection_Invalid)
				gns->CloseConnection( l.conn, 0, "game over", true );
		if (s_socket.listen != k_HSteamListenSocket_Invalid)
			gns->CloseListenSocket( s_socket.listen );
		if (s_socket.group != k_HSteamNetPollGroup_Invalid)
			gns->DestroyPollGroup( s_socket.group );
		s_socket = Socket();
	}

	/// The socket and its connections stay when a channel closes: the lobby screen resets LANAPI's
	/// transport every time it opens (after each match too), and closing the listen socket then would cut
	/// the other players off without telling them. A new address (Bind) closes it.
	void closeChannel( Int c )
	{
		s_channels[c] = Channel();
	}

	Bool openSocket( PeerKey key )
	{
		ISteamNetworkingSockets *gns = SteamNetworkingSockets();
		SteamNetworkingIPAddr addr = realAddress( key );
		const UnsignedShort port = s_listenPortOverride != 0 ? s_listenPortOverride : addr.m_port;
		addr.Clear();	// every interface, like the UDP socket
		addr.m_port = port;
		SteamNetworkingConfigValue_t opt;
		opt.SetPtr( k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, (void *)onConnectionStatus );
		s_socket.listen = gns->CreateListenSocketIP( addr, 1, &opt );
		if (s_socket.listen == k_HSteamListenSocket_Invalid)
		{
			DEBUG_LOG(("ZH2NetTransport: can't listen on port %d", port));
			return FALSE;
		}
		s_socket.group = gns->CreatePollGroup();
		s_socket.myKey = key;
		s_socket.open = TRUE;
		DEBUG_LOG(("ZH2NetTransport: listening on port %d as %X:%d", port, (UnsignedInt)(key >> 16), (Int)(key & 0xffff)));
		return TRUE;
	}

	void setHost( Channel &ch, Bool iAmHost, PeerKey hostKey )
	{
		ch.hostKnown = TRUE;
		ch.iAmHost = iAmHost;
		ch.hostKey = iAmHost ? 0 : canonical( hostKey );
		// a new host (the old one left, or another lobby game): the other clients are reached through it
		for (Peer &p : ch.peers)
			p.relayed = viaHost( ch, p.key );
		if (s_socket.open)
		{
			if (!iAmHost)
				linkFor( ch.hostKey );
			for (Link &l : s_socket.links)
				dial( l );
		}
	}

	void registerTransport( Transport *transport, Int channel )
	{
		if (transport == nullptr)
			return;
		for (Registered &r : s_registered)
		{
			if (r.transport == transport)
			{
				r.channel = channel;
				return;
			}
		}
		s_registered.push_back( Registered{ transport, channel } );
	}
}

void zh2NetTransportUseGns( Transport *transport )
{
	registerTransport( transport, CHANNEL_MATCH );
}

void zh2NetTransportUseGnsForLobby( Transport *transport )
{
	registerTransport( transport, CHANNEL_LOBBY );
}

Bool zh2NetTransportOnGns( Transport *transport )
{
	return openChannel( transport ) != nullptr;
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
	s_registered.erase( std::remove_if( s_registered.begin(), s_registered.end(),
		[transport]( const Registered &r ) { return r.transport == transport; } ), s_registered.end() );
}

Int zh2NetTransportBind( Transport *transport, UDP &udp, UnsignedInt ip, UnsignedShort port )
{
	const Int c = channelOf( transport );
	if (c < 0)
		return udp.Bind( ip, port );
	UnsignedShort gnsPort = port;
	if (c == CHANNEL_LOBBY)
	{
		// the lobby keeps its UDP socket for the discovery beacon; the rest goes over GNS at the game port.
		// An address the host handed out (ours was taken) is no address of this PC: any interface.
		const Int r = udp.Bind( (ip & 0xffff0000u) == VIRTUAL_IP_BASE ? 0 : ip, port );
		if (r != 0)
			return r;
		gnsPort = NETWORK_BASE_PORT_NUMBER;
	}
	if (!zh2NetEnsureGns())
		return c == CHANNEL_LOBBY ? 0 : -1;
	if (s_channels[c].open)
		closeChannel( c );
	const PeerKey key = keyOf( ip, gnsPort );
	if (s_socket.open && s_socket.myKey != key)
	{
		DEBUG_LOG(("ZH2NetTransport: the other channel is open as %X:%d, reopening", (UnsignedInt)(s_socket.myKey >> 16), (Int)(s_socket.myKey & 0xffff)));
		for (Int other = 0; other < CHANNELS; ++other)
			s_channels[other] = Channel();
		closeSocket();
	}
	if (!s_socket.open && !openSocket( key ))
		return c == CHANNEL_LOBBY ? 0 : -1;
	Channel &ch = s_channels[c];
	ch.owner = transport;
	ch.open = TRUE;
	ch.bundles = c == CHANNEL_MATCH;
	return 0;
}

Int zh2NetTransportWrite( Transport *transport, UDP &udp, const unsigned char *msg, UnsignedInt len, UnsignedInt ip, UnsignedShort port )
{
	const Int c = channelOf( transport );
	if (c < 0 || (c == CHANNEL_LOBBY && port != NETWORK_BASE_PORT_NUMBER))
		return udp.Write( msg, len, ip, port );	// not GNS, or the lobby's beacon
	Channel *chp = openChannel( transport );
	if (chp == nullptr)
		return c == CHANNEL_LOBBY ? (Int)len : -1;	// the lobby without GNS: dropped, like a lost packet
	Channel &ch = *chp;

	const PeerKey key = canonical( keyOf( ip, port ) );
	if (key == s_socket.myKey)
		return (Int)len;
	Peer &peer = peerFor( ch, key );

	const UnsignedInt seq = ++peer.sendSeq;
	const UnsignedInt myIp = (UnsignedInt)(s_socket.myKey >> 16);
	const UnsignedShort myPort = (UnsignedShort)(s_socket.myKey & 0xffff);
	auto header = [&]( std::vector<UnsignedByte> &out, UnsignedByte kind )
	{
		out.resize( ADDRESS_BYTES + 1 );
		memcpy( out.data(), &myIp, sizeof(myIp) );
		memcpy( out.data() + sizeof(myIp), &myPort, sizeof(myPort) );
		out[ADDRESS_BYTES] = (UnsignedByte)((c << 4) | kind);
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

	// the bundle (match only): newest message always, older ones while they fit
	std::vector<UnsignedByte> bundle;
	if (ch.bundles)
	{
		peer.recent.emplace_back( seq, std::vector<UnsignedByte>( msg, msg + len ) );
		if (peer.recent.size() > REDUNDANT + 1)
			peer.recent.pop_front();
		header( bundle, KIND_BUNDLE );
		size_t first = peer.recent.size() - 1;
		const size_t forwardBytes = peer.relayed ? 1 + ADDRESS_BYTES * 2 : 0;	// the host's wrapping
		size_t bytes = forwardBytes + bundle.size() + sizeof(UnsignedInt) + sizeof(UnsignedShort) + len;
		while (first > 0 && bytes + sizeof(UnsignedInt) + sizeof(UnsignedShort) + peer.recent[first - 1].second.size() <= MAX_BUNDLE_BYTES)
		{
			--first;
			bytes += sizeof(UnsignedInt) + sizeof(UnsignedShort) + peer.recent[first].second.size();
		}
		for (size_t i = first; i < peer.recent.size(); ++i)
		{
			const UnsignedShort size = (UnsignedShort)peer.recent[i].second.size();
			append( bundle, &peer.recent[i].first, sizeof(UnsignedInt) );
			append( bundle, &size, sizeof(size) );
			append( bundle, peer.recent[i].second.data(), size );
		}
	}

	if (peer.relayed)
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
		Link &host = linkFor( ch.hostKey );
		if (ch.bundles)
			sendOn( host, wrap( KIND_FORWARD_BUNDLE, bundle ), FALSE );	// the bundle first: it overtakes nothing
		return sendOn( host, wrap( KIND_FORWARD_RELIABLE, m ), TRUE ) ? (Int)len : -1;
	}
	Link &link = linkFor( key );
	if (ch.bundles)
		sendOn( link, bundle, FALSE );
	return sendOn( link, m, TRUE ) ? (Int)len : -1;
}

void zh2NetTransportSetHost( Bool iAmHost, UnsignedInt ip, UnsignedShort port )
{
	setHost( s_channels[CHANNEL_MATCH], iAmHost, keyOf( ip, port ) );
	DEBUG_LOG(("ZH2NetTransport: %s", iAmHost ? "we are the host" : "host set"));
}

void zh2NetLobbySetHost( Bool iAmHost, UnsignedInt ip )
{
	Channel &ch = s_channels[CHANNEL_LOBBY];
	if (!ch.open)
		return;
	setHost( ch, iAmHost, keyOf( ip, NETWORK_BASE_PORT_NUMBER ) );
	DEBUG_LOG(("ZH2NetTransport: lobby %s %X", iAmHost ? "host is us" : "host", ip));
}

void zh2NetLobbyRoute( UnsignedInt ip, UnsignedShort realPort )
{
	const PeerKey key = keyOf( ip, NETWORK_BASE_PORT_NUMBER );
	s_routes.erase( std::remove_if( s_routes.begin(), s_routes.end(), [key]( const Route &r ) { return r.key == key; } ),
		s_routes.end() );
	if (realPort != 0)
		s_routes.push_back( Route{ key, realPort } );
}

UnsignedInt zh2NetLobbyDialedIP( UnsignedInt ip, UnsignedShort *realPort )
{
	const PeerKey dialKey = dialAddressOf( keyOf( ip, NETWORK_BASE_PORT_NUMBER ) );
	if (realPort != nullptr)
	{
		*realPort = NETWORK_BASE_PORT_NUMBER;
		for (const Route &r : s_routes)
			if (r.key == dialKey)
				*realPort = r.realPort;
	}
	return (UnsignedInt)(dialKey >> 16);
}

UnsignedInt zh2NetLobbyCanonicalIP( UnsignedInt ip )
{
	return (UnsignedInt)(canonical( keyOf( ip, NETWORK_BASE_PORT_NUMBER ) ) >> 16);
}

UnsignedInt zh2NetLobbyIdentity()
{
	return s_socket.open ? (UnsignedInt)(s_socket.myKey >> 16) : 0;
}

void zh2NetTransportSetListenPort( UnsignedShort port )
{
	s_listenPortOverride = port;
}

Bool zh2NetLobbyOverGns( UnsignedInt fromPort )
{
	return fromPort == NETWORK_BASE_PORT_NUMBER && s_channels[CHANNEL_LOBBY].open;
}

Int zh2NetTransportRetryTime( Transport *transport, Int udpRetryTime )
{
	return zh2NetTransportOnGns( transport ) ? 10000 : udpRetryTime;
}

Int zh2NetTransportRead( Transport *transport, UDP &udp, unsigned char *msg, UnsignedInt len, sockaddr_in *from )
{
	const Int c = channelOf( transport );
	if (c < 0)
		return udp.Read( msg, len, from );
	Channel *chp = openChannel( transport );
	if (chp == nullptr)
		return c == CHANNEL_LOBBY ? udp.Read( msg, len, from ) : -1;
	Channel &ch = *chp;
	if (ch.inbox.empty())
		pump();
	if (ch.inbox.empty())
		return c == CHANNEL_LOBBY ? udp.Read( msg, len, from ) : 0;	// the lobby: then the beacon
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
	Received r = std::move( ch.inbox.front() );
	ch.inbox.pop_front();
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
	const Int c = channelOf( transport );
	if (c >= 0 && s_channels[c].open && s_channels[c].owner == transport)
		closeChannel( c );
}

Int zh2NetTransportMaxPing()
{
	Int worst = -1;
	if (!s_socket.open)
		return worst;
	for (const Link &l : s_socket.links)
	{
		SteamNetConnectionRealTimeStatus_t rt;
		if (l.connected && SteamNetworkingSockets()->GetConnectionRealTimeStatus( l.conn, &rt, 0, nullptr ) == k_EResultOK)
			worst = std::max( worst, rt.m_nPing );
	}
	return worst;
}

void zh2NetTransportFakeLag( Int lagMs, Real lossPercent )
{
	if (!zh2NetEnsureGns())
		return;
	ISteamNetworkingUtils *utils = SteamNetworkingUtils();
	utils->SetGlobalConfigValueInt32( k_ESteamNetworkingConfig_FakePacketLag_Send, lagMs / 2 );
	utils->SetGlobalConfigValueInt32( k_ESteamNetworkingConfig_FakePacketLag_Recv, lagMs - lagMs / 2 );
	utils->SetGlobalConfigValueFloat( k_ESteamNetworkingConfig_FakePacketLoss_Send, lossPercent );
	utils->SetGlobalConfigValueFloat( k_ESteamNetworkingConfig_FakePacketLoss_Recv, lossPercent );
}

Int zh2NetTransportLinkStats( ZH2NetLinkStats *out, Int max )
{
	Int n = 0;
	if (!s_channels[CHANNEL_MATCH].open)
		return n;
	for (const Link &l : s_socket.links)
	{
		SteamNetConnectionRealTimeStatus_t rt;
		if (n >= max || !l.connected || l.key == 0
			|| SteamNetworkingSockets()->GetConnectionRealTimeStatus( l.conn, &rt, 0, nullptr ) != k_EResultOK)
			continue;
		ZH2NetLinkStats &s = out[n++];
		s.ip = (UnsignedInt)(l.key >> 16);
		s.port = (UnsignedShort)(l.key & 0xffff);
		s.ping = rt.m_nPing;
		s.delivered = rt.m_flConnectionQualityRemote;
		s.sendKBps = rt.m_flOutBytesPerSec / 1024.0f;
		s.recvKBps = rt.m_flInBytesPerSec / 1024.0f;
	}
	return n;
}

AsciiString zh2NetTransportStatus()
{
	if (!s_channels[CHANNEL_MATCH].open)
		return "UDP";
	AsciiString status;
	Int connected = 0;
	AsciiString pings;
	for (const Link &l : s_socket.links)
	{
		if (!l.connected)
			continue;
		++connected;
		SteamNetConnectionRealTimeStatus_t rt;
		if (SteamNetworkingSockets()->GetConnectionRealTimeStatus( l.conn, &rt, 0, nullptr ) == k_EResultOK)
		{
			AsciiString one;
			one.format( "%s%d", pings.isEmpty() ? "" : "/", rt.m_nPing );
			pings.concat( one );
		}
	}
	Int relayed = 0;
	for (const Peer &p : s_channels[CHANNEL_MATCH].peers)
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
		for (const Link &l : s_socket.links)
		{
			AsciiString one;
			const UnsignedInt ip = (UnsignedInt)(l.key >> 16);
			one.format( " [%d.%d.%d.%d:%u conn %u %s pending %u]", PRINTF_IP_AS_4_INTS(ip), (UnsignedInt)(l.key & 0xffff),
				(UnsignedInt)l.conn, l.connected ? "connected" : "waiting", (UnsignedInt)l.pending.size() );
			status.concat( one );
		}
	}
	return status;
}

#else // no GameNetworkingSockets: plain UDP

void zh2NetTransportUseGns( Transport * ) {}
void zh2NetTransportUseGnsForLobby( Transport * ) {}
Bool zh2NetTransportOnGns( Transport * ) { return FALSE; }
Real zh2NetTransportRunAheadLatency( Transport *, Real measured, Int ) { return measured; }
void zh2NetTransportForget( Transport * ) {}
void zh2NetTransportSetHost( Bool, UnsignedInt, UnsignedShort ) {}
void zh2NetLobbySetHost( Bool, UnsignedInt ) {}
Bool zh2NetLobbyOverGns( UnsignedInt ) { return FALSE; }
void zh2NetLobbyRoute( UnsignedInt, UnsignedShort ) {}
UnsignedInt zh2NetLobbyDialedIP( UnsignedInt ip, UnsignedShort *realPort ) { if (realPort) *realPort = 8088; return ip; }
UnsignedInt zh2NetLobbyCanonicalIP( UnsignedInt ip ) { return ip; }
UnsignedInt zh2NetLobbyIdentity() { return 0; }
void zh2NetTransportSetListenPort( UnsignedShort ) {}
Int zh2NetTransportRetryTime( Transport *, Int udpRetryTime ) { return udpRetryTime; }
Int zh2NetTransportBind( Transport *, UDP &udp, UnsignedInt ip, UnsignedShort port ) { return udp.Bind( ip, port ); }
Int zh2NetTransportWrite( Transport *, UDP &udp, const unsigned char *msg, UnsignedInt len, UnsignedInt ip, UnsignedShort port ) { return udp.Write( msg, len, ip, port ); }
Int zh2NetTransportRead( Transport *, UDP &udp, unsigned char *msg, UnsignedInt len, sockaddr_in *from ) { return udp.Read( msg, len, from ); }
void zh2NetTransportClose( Transport * ) {}
Int zh2NetTransportMaxPing() { return -1; }
Int zh2NetTransportLinkStats( ZH2NetLinkStats *, Int ) { return 0; }
void zh2NetTransportFakeLag( Int, Real ) {}
AsciiString zh2NetTransportStatus() { return "UDP"; }

#endif
