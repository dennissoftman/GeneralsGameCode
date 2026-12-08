/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: GameNetworkingSockets spike (phase 0). See ZH2Net.h and ZH2/MULTIPLAYER_PLAN.md.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/ZH2Net.h"

#include "GameClient/ClientInstance.h"

#if defined(ZH2_HAS_GNS)
#include <steam/steamnetworkingsockets.h>
#include <steam/isteamnetworkingutils.h>
#endif

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

namespace
{
	Bool s_requested = FALSE;
	std::string s_specText;

	struct NetTestSpec
	{
		Bool host = FALSE;
		Int port = 8090;
		std::string addr;
		Int count = 300;
		Int rate = 30;
		Int lagMs = 0;
		Real lossPercent = 0.0f;
		Int bigKB = 256;
		Int timeoutSec = 60;
	};

	void report(const char *fmt, ...)
	{
		va_list args;
		va_start(args, fmt);
		printf("zh2net: ");
		vprintf(fmt, args);
		printf("\n");
		fflush(stdout);
		va_end(args);
	}

	Bool parseSpec(const std::string &text, NetTestSpec &spec)
	{
		size_t pos = 0;
		while (pos < text.size())
		{
			size_t end = text.find(';', pos);
			if (end == std::string::npos)
				end = text.size();
			const std::string item = text.substr(pos, end - pos);
			pos = end + 1;
			if (item.empty())
				continue;
			const size_t eq = item.find('=');
			if (eq == std::string::npos)
			{
				report("bad spec item '%s'", item.c_str());
				return FALSE;
			}
			const std::string key = item.substr(0, eq);
			const std::string value = item.substr(eq + 1);
			if (key == "role")
			{
				if (value == "host")
					spec.host = TRUE;
				else if (value == "join")
					spec.host = FALSE;
				else
				{
					report("role must be host or join");
					return FALSE;
				}
			}
			else if (key == "port") spec.port = atoi(value.c_str());
			else if (key == "addr") spec.addr = value;
			else if (key == "count") spec.count = atoi(value.c_str());
			else if (key == "rate") spec.rate = atoi(value.c_str());
			else if (key == "lag") spec.lagMs = atoi(value.c_str());
			else if (key == "loss") spec.lossPercent = (Real)atof(value.c_str());
			else if (key == "big") spec.bigKB = atoi(value.c_str());
			else if (key == "timeout") spec.timeoutSec = atoi(value.c_str());
			else
			{
				report("unknown spec key '%s'", key.c_str());
				return FALSE;
			}
		}
		if (!spec.host && spec.addr.empty())
		{
			report("join needs addr=<ip:port>");
			return FALSE;
		}
		if (spec.count < 1 || spec.rate < 1 || spec.bigKB < 1 || spec.timeoutSec < 1)
		{
			report("count, rate, big and timeout must be positive");
			return FALSE;
		}
		return TRUE;
	}

#if defined(ZH2_HAS_GNS)

	enum : UnsignedByte
	{
		MSG_FRAME = 1,	///< reliable, like a lockstep frame's commands
		MSG_PING = 2,	///< unreliable
		MSG_BULK = 3,	///< one large reliable message, like a map transfer
	};

#pragma pack(push, 1)
	struct TestHeader
	{
		UnsignedByte type;
		UnsignedInt seq;
		Int64 sentUs;
	};
#pragma pack(pop)

	constexpr Int FRAME_MESSAGE_SIZE = 96;

	HSteamNetConnection s_conn = k_HSteamNetConnection_Invalid;
	HSteamListenSocket s_listen = k_HSteamListenSocket_Invalid;
	Bool s_connected = FALSE;
	Bool s_closed = FALSE;

	void onDebugOutput(ESteamNetworkingSocketsDebugOutputType type, const char *msg)
	{
		DEBUG_LOG(("ZH2Net GNS: %s", msg));
		if (type <= k_ESteamNetworkingSocketsDebugOutputType_Warning)
			report("gns: %s", msg);
	}

	void onConnectionStatus(SteamNetConnectionStatusChangedCallback_t *info)
	{
		ISteamNetworkingSockets *gns = SteamNetworkingSockets();
		switch (info->m_info.m_eState)
		{
		case k_ESteamNetworkingConnectionState_Connecting:
			// a client knocking on our listen socket: take the first one
			if (info->m_info.m_hListenSocket != k_HSteamListenSocket_Invalid)
			{
				if (s_conn == k_HSteamNetConnection_Invalid && gns->AcceptConnection(info->m_hConn) == k_EResultOK)
					s_conn = info->m_hConn;
				else
					gns->CloseConnection(info->m_hConn, 0, "busy", false);
			}
			break;
		case k_ESteamNetworkingConnectionState_Connected:
			if (info->m_hConn == s_conn)
			{
				s_connected = TRUE;
				report("connected to %s", info->m_info.m_szConnectionDescription);
			}
			break;
		case k_ESteamNetworkingConnectionState_ClosedByPeer:
		case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
			if (info->m_hConn == s_conn)
			{
				if (!s_closed)
					report("connection closed: %s (%d)", info->m_info.m_szEndDebug, info->m_info.m_eEndReason);
				s_closed = TRUE;
			}
			gns->CloseConnection(info->m_hConn, 0, nullptr, false);
			break;
		default:
			break;
		}
	}

	Int64 nowUs()
	{
		return SteamNetworkingUtils()->GetLocalTimestamp();
	}

	Bool sendTo(HSteamNetConnection conn, const void *data, UnsignedInt size, Int flags)
	{
		const EResult result = SteamNetworkingSockets()->SendMessageToConnection(conn, data, size, flags, nullptr);
		if (result != k_EResultOK)
		{
			report("send failed, result %d, size %u", (Int)result, size);
			return FALSE;
		}
		return TRUE;
	}

	Int runHost(const NetTestSpec &spec)
	{
		ISteamNetworkingSockets *gns = SteamNetworkingSockets();
		SteamNetworkingIPAddr addr;
		addr.Clear();
		addr.m_port = (uint16)spec.port;
		SteamNetworkingConfigValue_t opt;
		opt.SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, (void *)onConnectionStatus);
		s_listen = gns->CreateListenSocketIP(addr, 1, &opt);
		if (s_listen == k_HSteamListenSocket_Invalid)
		{
			report("can't listen on port %d", spec.port);
			return 1;
		}
		report("host listening on port %d", spec.port);

		const Int64 deadline = nowUs() + (Int64)spec.timeoutSec * 1000000;
		UnsignedInt echoed = 0;
		while (nowUs() < deadline)
		{
			gns->RunCallbacks();
			if (s_closed)
				break;
			if (s_conn != k_HSteamNetConnection_Invalid)
			{
				SteamNetworkingMessage_t *msgs[64];
				const Int n = gns->ReceiveMessagesOnConnection(s_conn, msgs, 64);
				for (Int i = 0; i < n; ++i)
				{
					const TestHeader *header = (const TestHeader *)msgs[i]->m_pData;
					if (msgs[i]->m_cbSize >= (Int)sizeof(TestHeader))
					{
						const Int flags = header->type == MSG_PING ? k_nSteamNetworkingSend_UnreliableNoDelay : k_nSteamNetworkingSend_Reliable;
						sendTo(s_conn, msgs[i]->m_pData, msgs[i]->m_cbSize, flags);
						++echoed;
					}
					msgs[i]->Release();
				}
			}
			Sleep(1);
		}
		gns->CloseListenSocket(s_listen);
		report("host done: %u messages echoed%s", echoed, s_closed ? "" : " (timed out)");
		return s_closed ? 0 : 1;
	}

	Int runJoin(const NetTestSpec &spec)
	{
		ISteamNetworkingSockets *gns = SteamNetworkingSockets();
		ISteamNetworkingUtils *utils = SteamNetworkingUtils();
		// fake network conditions in both directions of this process
		if (spec.lagMs > 0)
		{
			utils->SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_FakePacketLag_Send, spec.lagMs / 2);
			utils->SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_FakePacketLag_Recv, spec.lagMs - spec.lagMs / 2);
		}
		if (spec.lossPercent > 0.0f)
		{
			utils->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketLoss_Send, spec.lossPercent);
			utils->SetGlobalConfigValueFloat(k_ESteamNetworkingConfig_FakePacketLoss_Recv, spec.lossPercent);
		}

		SteamNetworkingIPAddr addr;
		if (!addr.ParseString(spec.addr.c_str()))
		{
			report("bad address '%s'", spec.addr.c_str());
			return 2;
		}
		SteamNetworkingConfigValue_t opt;
		opt.SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, (void *)onConnectionStatus);
		s_conn = gns->ConnectByIPAddress(addr, 1, &opt);
		if (s_conn == k_HSteamNetConnection_Invalid)
		{
			report("can't connect to %s", spec.addr.c_str());
			return 1;
		}

		const Int64 start = nowUs();
		const Int64 deadline = start + (Int64)spec.timeoutSec * 1000000;
		while (!s_connected && !s_closed && nowUs() < deadline)
		{
			gns->RunCallbacks();
			Sleep(1);
		}
		if (!s_connected)
		{
			report("FAIL: no connection to %s", spec.addr.c_str());
			return 1;
		}
		const Int64 connectUs = nowUs() - start;

		std::vector<Int64> rtts;
		rtts.reserve(spec.count);
		UnsignedInt nextFrameSeq = 0;		///< next reliable echo we expect
		UnsignedInt sent = 0;
		UnsignedInt pingsBack = 0;
		UnsignedInt outOfOrder = 0;
		UnsignedInt duplicates = 0;
		Bool bulkSent = FALSE;
		Bool bulkBack = FALSE;
		Bool bulkIntact = FALSE;
		Int64 bulkStart = 0;
		Int64 bulkUs = 0;
		const Int64 intervalUs = 1000000 / spec.rate;
		Int64 nextSend = nowUs();
		std::vector<UnsignedByte> bulk((size_t)spec.bigKB * 1024);
		for (size_t i = 0; i < bulk.size(); ++i)
			bulk[i] = (UnsignedByte)(i * 31 + 7);

		while (!s_closed && nowUs() < deadline)
		{
			gns->RunCallbacks();
			const Int64 now = nowUs();

			if (sent < (UnsignedInt)spec.count && now >= nextSend)
			{
				UnsignedByte frame[FRAME_MESSAGE_SIZE] = {};
				TestHeader header = { MSG_FRAME, sent, now };
				memcpy(frame, &header, sizeof(header));
				sendTo(s_conn, frame, sizeof(frame), k_nSteamNetworkingSend_Reliable);
				header.type = MSG_PING;
				sendTo(s_conn, &header, sizeof(header), k_nSteamNetworkingSend_UnreliableNoDelay);
				++sent;
				nextSend += intervalUs;
			}
			else if (sent == (UnsignedInt)spec.count && !bulkSent)
			{
				TestHeader header = { MSG_BULK, 0, now };
				memcpy(bulk.data(), &header, sizeof(header));
				bulkStart = now;
				bulkSent = sendTo(s_conn, bulk.data(), (UnsignedInt)bulk.size(), k_nSteamNetworkingSend_Reliable);
				if (!bulkSent)
					break;
			}

			SteamNetworkingMessage_t *msgs[64];
			const Int n = gns->ReceiveMessagesOnConnection(s_conn, msgs, 64);
			for (Int i = 0; i < n; ++i)
			{
				const TestHeader *header = (const TestHeader *)msgs[i]->m_pData;
				if (msgs[i]->m_cbSize >= (Int)sizeof(TestHeader))
				{
					if (header->type == MSG_FRAME)
					{
						if (header->seq == nextFrameSeq)
						{
							rtts.push_back(now - header->sentUs);
							++nextFrameSeq;
						}
						else if (header->seq < nextFrameSeq)
							++duplicates;
						else
							++outOfOrder;
					}
					else if (header->type == MSG_PING)
						++pingsBack;
					else if (header->type == MSG_BULK)
					{
						bulkBack = TRUE;
						bulkUs = now - bulkStart;
						bulkIntact = msgs[i]->m_cbSize == (Int)bulk.size()
							&& memcmp((const UnsignedByte *)msgs[i]->m_pData + sizeof(TestHeader), bulk.data() + sizeof(TestHeader), bulk.size() - sizeof(TestHeader)) == 0;
					}
				}
				msgs[i]->Release();
			}

			if (nextFrameSeq == (UnsignedInt)spec.count && bulkBack)
				break;
			Sleep(1);
		}

		SteamNetConnectionRealTimeStatus_t status;
		const Int gnsPing = gns->GetConnectionRealTimeStatus(s_conn, &status, 0, nullptr) == k_EResultOK ? status.m_nPing : -1;
		gns->CloseConnection(s_conn, 0, "test done", true);
		// let the close reach the host
		for (Int i = 0; i < 100; ++i)
		{
			gns->RunCallbacks();
			Sleep(1);
		}

		Int64 rttMin = 0, rttAvg = 0, rttMax = 0, rtt99 = 0;
		if (!rtts.empty())
		{
			std::vector<Int64> sorted = rtts;
			std::sort(sorted.begin(), sorted.end());
			rttMin = sorted.front();
			rttMax = sorted.back();
			rtt99 = sorted[std::min(sorted.size() - 1, (size_t)(sorted.size() * 0.99))];
			Int64 sum = 0;
			for (Int64 v : sorted)
				sum += v;
			rttAvg = sum / (Int64)sorted.size();
		}

		const Bool passed = nextFrameSeq == (UnsignedInt)spec.count && outOfOrder == 0 && duplicates == 0 && bulkBack && bulkIntact;
		report("%s: reliable %u/%d in order (out of order %u, duplicates %u), round trip ms min %.1f avg %.1f p99 %.1f max %.1f, "
			"unreliable %u/%d back, bulk %d KB %s in %.0f ms, connect %.0f ms, gns ping %d ms, lag %d ms, loss %.1f%%",
			passed ? "PASS" : "FAIL", nextFrameSeq, spec.count, outOfOrder, duplicates,
			rttMin / 1000.0, rttAvg / 1000.0, rtt99 / 1000.0, rttMax / 1000.0,
			pingsBack, spec.count, spec.bigKB, bulkBack ? (bulkIntact ? "intact" : "CORRUPT") : "MISSING", bulkUs / 1000.0,
			connectUs / 1000.0, gnsPing, spec.lagMs, spec.lossPercent);
		return passed ? 0 : 1;
	}

#endif // ZH2_HAS_GNS
}

Bool zh2NetEnsureGns()
{
#if defined(ZH2_HAS_GNS)
	static Bool s_started = FALSE;
	if (s_started)
		return TRUE;
	SteamDatagramErrMsg error;
	if (!GameNetworkingSockets_Init(nullptr, error))
	{
		DEBUG_LOG(("ZH2Net: GameNetworkingSockets_Init failed: %s", error));
		return FALSE;
	}
	SteamNetworkingUtils()->SetDebugOutputFunction(k_ESteamNetworkingSocketsDebugOutputType_Msg, onDebugOutput);
	s_started = TRUE;
	return TRUE;
#else
	return FALSE;
#endif
}

Int parseZH2NetTest(char *args[], int num)
{
	if (num > 1)
	{
		s_requested = TRUE;
		s_specText = args[1];
		// host and clients run side by side on one PC
		rts::ClientInstance::setMultiInstance(TRUE);
		rts::ClientInstance::skipPrimaryInstance();
		return 2;
	}
	return 1;
}

Bool zh2NetTestRequested()
{
	return s_requested;
}

Int zh2RunNetTest()
{
	NetTestSpec spec;
	if (!parseSpec(s_specText, spec))
		return 2;

#if defined(ZH2_HAS_GNS)
	if (!zh2NetEnsureGns())
	{
		report("GameNetworkingSockets_Init failed");
		return 3;
	}
	return spec.host ? runHost(spec) : runJoin(spec);
#else
	report("this build has no GameNetworkingSockets");
	return 3;
#endif
}
