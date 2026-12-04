// FILE: ZH2AIOverlay.h ///////////////////////////////////////////////////////////////////////////
// ZH2: AI debug overlay (AI roadmap, phase 1). Ctrl+Alt+O shows or hides it.
//
// Draws what the skirmish AI works with on top of the map:
// - the areas the skirmish scripts use: "InnerPerimeter<n>" (white), "OuterPerimeter<n>" (orange) and
//   "CombatZone" (purple), the map's own or the ones ZH2 added;
// - the map's attack paths ("Center<n>", "Flank<n>", "Backdoor<n>" waypoints, yellow) and the ground lanes
//   ZH2 worked out for maps without them (cyan = most direct, green = second, blue = third), once an AI
//   has asked for them;
// - every computer player's teams (in the player's colour): where the team is, its name and size, and a
//   line to where its units are heading;
// - a panel with a line per computer player: money, debt, current enemy, the building it saves for,
//   number of teams, the last counter swap (ZH2AICounters.h, for 3 minutes), the failure scores of its attack routes (ZH2AIAttacks.h) (top left, in the HUD column under the frame graph: ZH2HudStack.h).
//
// Only reads game state (client side, nothing that could change the game), and only where it can't be a
// cheat: single player (skirmish, campaign, replays) or a multiplayer game you are observing.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

/// Ctrl+Alt+O (MSG_META_ZH2_TOGGLE_AI_OVERLAY)
void zh2ToggleAIOverlay();
/// Draws the overlay on the map if it is on (InGameUI::preDraw, under the windows)
void zh2DrawAIOverlay();
/// Draws the panel noted by zh2DrawAIOverlay this frame at (left, top); returns its height, 0 if off
/// (InGameUI::postWindowDraw, in the HUD column)
Int zh2DrawAIOverlayPanel( Int left, Int top );
/// Frees the overlay's text (InGameUI shutdown)
void zh2FreeAIOverlay();
