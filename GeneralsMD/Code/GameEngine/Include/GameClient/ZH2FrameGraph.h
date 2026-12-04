// FILE: ZH2FrameGraph.h //////////////////////////////////////////////////////////////////////////
// ZH2: frame-time graph, like Steam's detailed performance overlay. Ctrl+Alt+F shows or hides it
// together with the FPS counter (top left); the choice is saved as Options.ini ZH2PerformanceHud
// (default off, so the FPS counter no longer shows all the time).
//
// Drawn in the top-left HUD column (ZH2HudStack.h), under the FPS counter.
//
// One column per rendered frame (the last few seconds), height = frame time, split into
//   blue:   client update (input, UI, rendering, waiting for the GPU to take the frame),
//   orange: game logic (runs only on the frames where a logic step is due),
//   grey:   the rest (frame pacer waiting for the next frame).
// Lines at 120, 60 and 30 FPS; above it the current frame time, average and 1% low FPS, and the
// worst frame; in a game, the frames over 33 ms since it started (stutters), with the worst one, when
// it was (game time) and its logic part, so a stutter that has scrolled off the graph can still be
// seen (loading, the game in the background and cutscene skips aren't counted). Spikes above the top
// are drawn red. Client side only: it never changes the game.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

/// high-resolution clock for the timings below
Int64 zh2FrameClock();
/// GameEngine::update: start of the frame, after the client update, after the logic update
void zh2NoteFrame( Int64 start, Int64 clientDone, Int64 logicDone );

/// Ctrl+Alt+F (MSG_META_ZH2_TOGGLE_FRAME_GRAPH)
void zh2ToggleFrameGraph();
/// the FPS counter and the graph are shown (InGameUI::postWindowDraw)
Bool zh2PerformanceHudOn();
/// Draws the graph if it is on, its top-left corner at (left, top); returns its height, 0 if off
/// (InGameUI::postWindowDraw, in the HUD column)
Int zh2DrawFrameGraph( Int left, Int top );
/// Frees the graph's text (InGameUI shutdown)
void zh2FreeFrameGraph();
