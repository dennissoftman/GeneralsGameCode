/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the LAN lobby on GameNetworkingSockets (multiplayer plan phase 4, section 13).
**
**	Retail's LAN lobby broadcast every message (UDP port 8086) and every game read what concerned it.
**	Now LANAPI's transport sends to the game port over GNS (ZH2NetTransport's lobby channel, the same
**	connection the match then uses) and only discovery goes out as a UDP beacon:
**	- beacon: lobby and game announcements, location requests, leaving the lobby, lobby chat, and the
**	  host's leave (so the game list drops the game at once);
**	- GNS: everything to one player; in a game lobby, what retail broadcast goes to each human in the
**	  game (clients through the host); a join request goes to the game's host.
**	Over the beacon, messages of the other types are ignored, so nobody on the LAN can fake a start or
**	a slot change with a broadcast. LANAPI still identifies players by IP.
**
**	Back to the room: when a LAN match ends (or we drop out of it), the LAN lobby screen opens as in
**	retail, then the game's host creates a room again with the same AI slots, and the others join the
**	room of that host as soon as it shows up (for 2 minutes; Back or joining another game stops it).
**
**	Direct IP (phase 5): the joining player types the host's address, with a port if it isn't 8088. The
**	lobby dials exactly that; the host answers with the address it plays under (its LAN address), and
**	from then on that address stands for the typed one (ZH2NetTransport's hello). After a match the host
**	makes the room again and the others ask the host they dialed for it.
**	Tests on one PC: -zh2lanip 127.0.0.N gives the instance that LAN address (the beacon then goes to
**	127.0.0.1-8 instead of the broadcast address; ZH2NetTransport maps the GNS side to 127.0.0.1 and
**	a port of its own). Several instances may run at once.
*/

#pragma once

/// Command line parser for -zh2lanip <a.b.c.d>.
Int parseZH2LanIP( char *args[], int num );

/// The LAN address to use: -zh2lanip's if given, else the chosen one.
UnsignedInt zh2LanLocalIP( UnsignedInt chosen );

/// Command line parser for -zh2lantest <spec> (the lobby driven without clicks, see GameClient/ZH2LanTest.h).
Int parseZH2LanTest( char *args[], int num );

/// -zh2lantest's spec, empty without it.
AsciiString zh2LanTestSpec();

/// The LAN lobby screen opens: remember the room of the match we come from (before TheLAN->reset()).
void zh2LanRoomRemember();
/// Every LAN lobby screen update: the host makes the room again, the others join it.
void zh2LanRoomUpdate();
/// The player left the LAN lobby screen (Back): don't go back to the room.
void zh2LanRoomForget();

/// Direct IP: "a.b.c.d", "a.b.c.d:port" or the history's "a.b.c.d[:port]:host name". Returns the address
/// (0 if it isn't one) and sets the port (8088 when none is given); tells the lobby how to reach it.
UnsignedInt zh2DirectConnectParse( const AsciiString &entry, UnsignedShort *port );
/// How the player reached the host at ip ("a.b.c.d" or "a.b.c.d:port"), for the direct IP history.
AsciiString zh2DirectConnectAddress( UnsignedInt ip );
/// What the host gives to the players who join by IP: "a.b.c.d:8088" (its address on this PC's network;
/// over the internet they use the router's public address, with UDP 8088 forwarded to this PC).
UnicodeString zh2DirectConnectHostText( UnsignedInt localIP );
