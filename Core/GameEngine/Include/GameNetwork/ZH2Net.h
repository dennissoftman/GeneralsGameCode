/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: Valve GameNetworkingSockets (GNS), the multiplayer transport (ZH2/MULTIPLAYER_PLAN.md).
**	Starts the library once per process; the transport is ZH2NetTransport.h.
*/

#pragma once

/// Starts GameNetworkingSockets once per process; FALSE when it can't (or the build has no GNS).
Bool zh2NetEnsureGns();
