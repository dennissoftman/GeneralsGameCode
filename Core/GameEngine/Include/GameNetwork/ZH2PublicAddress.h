/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: this PC's address on the internet, for direct IP games (multiplayer plan phase 5).
**	To host over the internet the others need the router's public address, and the router must pass
**	UDP 8088 (the game port, GameNetworkingSockets) to this PC. When the Direct Connect screen opens, a
**	background thread:
**	- asks the router over UPnP (miniupnpc) to forward UDP 8088 to this PC's address on the router's
**	  network, and for the router's public address;
**	- asks a web service (api.ipify.org, one HTTPS request) which address our traffic comes from, for
**	  routers without UPnP.
**	When the router's public address is a private or shared one (100.64/10), or isn't the one the web
**	sees, the internet provider shares one address among many customers (carrier-grade NAT): nobody can
**	connect in, whatever is forwarded, so the screen says to use a VPN. The forward is removed when the
**	game exits.
*/

#pragma once

/// The Direct Connect screen opened: look up the public address and open the game port (once per run;
/// later calls only look again if the last lookup found nothing).
void zh2PublicAddressStart();
/// One line for the Direct Connect screen; empty before the first start.
UnicodeString zh2PublicAddressText();
/// The game exits: remove the router forward we added.
void zh2PublicAddressShutdown();
