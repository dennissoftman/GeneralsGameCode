/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: starting GameNetworkingSockets. See ZH2Net.h and ZH2/MULTIPLAYER_PLAN.md.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameNetwork/ZH2Net.h"

#if defined(ZH2_HAS_GNS)
#include <steam/steamnetworkingsockets.h>
#include <steam/isteamnetworkingutils.h>

namespace
{
	void onDebugOutput( ESteamNetworkingSocketsDebugOutputType, const char *msg )
	{
		DEBUG_LOG(("ZH2Net GNS: %s", msg));
	}
}
#endif

Bool zh2NetEnsureGns()
{
#if defined(ZH2_HAS_GNS)
	static Bool s_started = FALSE;
	if (s_started)
		return TRUE;
	SteamDatagramErrMsg error;
	if (!GameNetworkingSockets_Init( nullptr, error ))
	{
		DEBUG_LOG(("ZH2Net: GameNetworkingSockets_Init failed: %s", error));
		return FALSE;
	}
	SteamNetworkingUtils()->SetDebugOutputFunction( k_ESteamNetworkingSocketsDebugOutputType_Msg, onDebugOutput );
	s_started = TRUE;
	return TRUE;
#else
	return FALSE;
#endif
}
