// FILE: ZH2HudStack.h ////////////////////////////////////////////////////////////////////////////
// ZH2: the top-left HUD column. The panels there are drawn one under another instead of on top of
// each other, each taking only the room it needs this frame (a panel that is off takes none):
//   the HUD row (network latency, FPS counter, clock), the frame-time graph (Ctrl+Alt+F), the AI
//   overlay panel (Ctrl+Alt+O), then the UI messages ("Unit lost", "Under attack", ...).
//
// InGameUI::postWindowDraw starts the column every frame and draws the panels in that order; a panel
// draws at (zh2HudLeft(), zh2HudNextTop()) and reports its height with zh2HudAdd. InGameUI::postDraw
// starts the messages at zh2HudBottom() (it runs first, so that is the previous frame's column).
// A new panel only needs a draw call that returns its height.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

/// starts the column for this frame, its top-left corner at (left, top)
void zh2HudBegin( Int left, Int top );
/// left edge of the column
Int zh2HudLeft();
/// where the next panel starts
Int zh2HudNextTop();
/// the next panel took `height` pixels (0 = not shown, takes no room)
void zh2HudAdd( Int height );
/// under the last panel shown this frame (the column's top if none)
Int zh2HudBottom();
