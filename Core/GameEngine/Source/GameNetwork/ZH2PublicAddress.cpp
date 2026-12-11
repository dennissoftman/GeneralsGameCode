/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: this PC's address on the internet. See ZH2PublicAddress.h.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/ZH2PublicAddress.h"

#include "GameClient/GameText.h"
#include "GameNetwork/NetworkDefs.h"

#include <winhttp.h>
#include <stdio.h>
#include <string.h>

#if defined(ZH2_HAS_MINIUPNPC)
#include <miniupnpc/miniupnpc.h>
#include <miniupnpc/upnpcommands.h>
#endif

#pragma comment(lib, "winhttp.lib")

namespace
{
	enum State { IDLE, LOOKING, DONE };

	CRITICAL_SECTION s_lock;
	Bool s_lockReady = FALSE;
	State s_state = IDLE;
	char s_routerIP[64] = {};	///< the router's public address (UPnP), empty if unknown
	char s_webIP[64] = {};		///< the address the web sees, empty if unknown
	Bool s_routerPrivate = FALSE;	///< UPnP: the router itself has a private address
	Bool s_mapped = FALSE;		///< we forwarded the game port
	char s_controlURL[512] = {};
	char s_serviceType[256] = {};
	char s_port[8] = {};

	void lock() { EnterCriticalSection( &s_lock ); }
	void unlock() { LeaveCriticalSection( &s_lock ); }

	Bool parseIPv4( const char *s, UnsignedInt *ip )
	{
		UnsignedInt a, b, c, d;
		char rest = 0;
		if (sscanf( s, " %u.%u.%u.%u%c", &a, &b, &c, &d, &rest ) < 4 || a > 255 || b > 255 || c > 255 || d > 255)
			return FALSE;
		if (rest != 0 && rest != '\n' && rest != '\r' && rest != ' ')
			return FALSE;
		*ip = (a << 24) | (b << 16) | (c << 8) | d;
		return TRUE;
	}

	/// not reachable from the internet: private, shared (carrier-grade NAT), loopback, link-local
	Bool isNonPublic( UnsignedInt ip )
	{
		return (ip >> 24) == 10 || (ip >> 24) == 127 || (ip & 0xfff00000u) == 0xac100000u || (ip & 0xffff0000u) == 0xc0a80000u
			|| (ip & 0xffc00000u) == 0x64400000u || (ip & 0xffff0000u) == 0xa9fe0000u || ip == 0;
	}

	/// One HTTPS GET of api.ipify.org (plain text: the address)
	void askWeb()
	{
		HINTERNET session = WinHttpOpen( L"ZH2", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0 );
		if (session == nullptr)
			return;
		WinHttpSetTimeouts( session, 4000, 4000, 4000, 4000 );
		char body[64] = {};
		HINTERNET connect = WinHttpConnect( session, L"api.ipify.org", INTERNET_DEFAULT_HTTPS_PORT, 0 );
		HINTERNET request = connect ? WinHttpOpenRequest( connect, L"GET", L"/", nullptr, WINHTTP_NO_REFERER,
			WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE ) : nullptr;
		if (request != nullptr && WinHttpSendRequest( request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0 )
			&& WinHttpReceiveResponse( request, nullptr ))
		{
			DWORD got = 0;
			WinHttpReadData( request, body, sizeof(body) - 1, &got );
			body[got < sizeof(body) ? got : sizeof(body) - 1] = 0;
		}
		if (request) WinHttpCloseHandle( request );
		if (connect) WinHttpCloseHandle( connect );
		WinHttpCloseHandle( session );
		UnsignedInt ip;
		if (parseIPv4( body, &ip ))
		{
			lock();
			snprintf( s_webIP, sizeof(s_webIP), "%u.%u.%u.%u", PRINTF_IP_AS_4_INTS(ip) );
			unlock();
		}
	}

	/// UPnP: forward the game port to this PC, read the router's public address
	void askRouter()
	{
#if defined(ZH2_HAS_MINIUPNPC)
		int error = 0;
		UPNPDev *devices = upnpDiscover( 2000, nullptr, nullptr, UPNP_LOCAL_PORT_ANY, 0, 2, &error );
		if (devices == nullptr)
			return;
		UPNPUrls urls;
		IGDdatas data;
		char lanAddr[64] = {};
		char wanAddr[64] = {};
		const int igd = UPNP_GetValidIGD( devices, &urls, &data, lanAddr, sizeof(lanAddr), wanAddr, sizeof(wanAddr) );
		freeUPNPDevlist( devices );
		if (igd == UPNP_NO_IGD)
			return;
		if (igd == UPNP_CONNECTED_IGD || igd == UPNP_PRIVATEIP_IGD)
		{
			char external[64] = {};
			if (UPNP_GetExternalIPAddress( urls.controlURL, data.first.servicetype, external ) != UPNPCOMMAND_SUCCESS)
				strlcpy( external, wanAddr, sizeof(external) );
			char port[8];
			snprintf( port, sizeof(port), "%d", (Int)NETWORK_BASE_PORT_NUMBER );
			// a forward without end (removed at exit); some routers only take a lease
			Int r = UPNP_AddPortMapping( urls.controlURL, data.first.servicetype, port, port, lanAddr, "Zero Hour 2.0",
				"UDP", nullptr, "0" );
			if (r != UPNPCOMMAND_SUCCESS)
				r = UPNP_AddPortMapping( urls.controlURL, data.first.servicetype, port, port, lanAddr, "Zero Hour 2.0",
					"UDP", nullptr, "86400" );
			lock();
			UnsignedInt ip;
			if (parseIPv4( external, &ip ))
			{
				strlcpy( s_routerIP, external, sizeof(s_routerIP) );
				s_routerPrivate = igd == UPNP_PRIVATEIP_IGD || isNonPublic( ip );
			}
			if (r == UPNPCOMMAND_SUCCESS)
			{
				s_mapped = TRUE;
				strlcpy( s_controlURL, urls.controlURL, sizeof(s_controlURL) );
				strlcpy( s_serviceType, data.first.servicetype, sizeof(s_serviceType) );
				strlcpy( s_port, port, sizeof(s_port) );
			}
			unlock();
			DEBUG_LOG(("ZH2PublicAddress: UPnP router %s, we are %s, forward %s", external, lanAddr, r == UPNPCOMMAND_SUCCESS ? "added" : "refused"));
		}
		FreeUPNPUrls( &urls );
#endif
	}

	/// a string from the tables, or English if the data package lacks it
	UnicodeString text( const char *label, const wchar_t *english )
	{
		UnicodeString s = TheGameText->fetch( label );
		if (s.isEmpty() || wcsncmp( s.str(), L"MISSING", 7 ) == 0)
			s = english;
		return s;
	}

	DWORD WINAPI lookup( LPVOID )
	{
		askRouter();
		askWeb();
		lock();
		s_state = DONE;
		unlock();
		return 0;
	}
}

void zh2PublicAddressStart()
{
	if (!s_lockReady)
	{
		InitializeCriticalSection( &s_lock );
		s_lockReady = TRUE;
	}
	lock();
	const Bool again = s_state == IDLE || (s_state == DONE && s_webIP[0] == 0 && s_routerIP[0] == 0);
	if (again)
		s_state = LOOKING;
	unlock();
	if (!again)
		return;
	HANDLE thread = CreateThread( nullptr, 0, lookup, nullptr, 0, nullptr );
	if (thread != nullptr)
		CloseHandle( thread );
	else
	{
		lock();
		s_state = DONE;
		unlock();
	}
}

UnicodeString zh2PublicAddressText()
{
	if (!s_lockReady)
		return UnicodeString::TheEmptyString;
	lock();
	const State state = s_state;
	AsciiString router = s_routerIP;
	AsciiString web = s_webIP;
	const Bool routerPrivate = s_routerPrivate;
	const Bool mapped = s_mapped;
	unlock();

	if (state == LOOKING)
		return text( "GUI:ZH2PublicLooking", L"Public address: looking..." );
	if (state != DONE)
		return UnicodeString::TheEmptyString;
	// the provider's shared address (carrier-grade NAT): no forward helps
	if (router.isNotEmpty() && (routerPrivate || (web.isNotEmpty() && web.compare( router ) != 0)))
		return text( "GUI:ZH2PublicSharedIP", L"Shared provider IP: play over a VPN" );
	const AsciiString ip = web.isNotEmpty() ? web : router;
	if (ip.isEmpty())
		return text( "GUI:ZH2PublicUnknown", L"Public address not found" );
	UnicodeString address;
	address.format( L"%hs:%d", ip.str(), (Int)NETWORK_BASE_PORT_NUMBER );
	UnicodeString line;
	line.format( (mapped ? text( "GUI:ZH2PublicOpen", L"Public: %ls (UPnP)" )
		: text( "GUI:ZH2PublicForward", L"Public: %ls, forward UDP %d" )).str(), address.str(), (Int)NETWORK_BASE_PORT_NUMBER );
	return line;
}

void zh2PublicAddressShutdown()
{
#if defined(ZH2_HAS_MINIUPNPC)
	if (!s_lockReady)
		return;
	lock();
	const Bool mapped = s_mapped;
	s_mapped = FALSE;
	unlock();
	if (mapped)
		UPNP_DeletePortMapping( s_controlURL, s_serviceType, s_port, "UDP", nullptr );
#endif
}
