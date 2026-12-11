// FILE: ZH2NetGraph.h ////////////////////////////////////////////////////////////////////////////
// ZH2: network panel of the performance overlay (Ctrl+Alt+F, ZH2FrameGraph.h), in multiplayer games.
// Drawn under the frame graph in the top-left HUD column:
//   - the input delay (run-ahead frames and their time at the game's speed);
//   - one line per GameNetworkingSockets connection: clients have one, to the host, which relays the
//     others; the host has one per client. Ping, the share of our packets it got lately, traffic;
//   - a graph of the last minute: the highest ping (green, yellow over 150 ms, red over 300 ms) and
//     the input delay in ms (orange), so a lag spike or a delay change can be seen after the fact.
// Client side only: it never changes the game.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

/// Draws the panel if the overlay is on and a network game runs, top-left corner at (left, top);
/// returns its height, 0 if not drawn (InGameUI::postWindowDraw, in the HUD column)
Int zh2DrawNetGraph( Int left, Int top );
/// Frees the panel's text (InGameUI shutdown)
void zh2FreeNetGraph();
