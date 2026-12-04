// FILE: ZH2CutsceneSkip.h ////////////////////////////////////////////////////////////////////////
// ZH2: Space skips a scripted cutscene (campaign, Spec Ops): the letterboxed scenes that mission
// scripts play in game time, not the Bink videos.
//
// A skip fast-forwards: the game runs as fast as the machine allows and draws one frame in 30 (the
// replay fast-forward, TiVO mode) until the cutscene is over, so every script runs exactly as it
// would have and the mission ends up in the same state. Client time (scripted camera moves) steps a
// whole logic frame per frame too, so the camera keeps up with the scripts. A cutscene is when the
// scripts have the letterbox on or player input off. Audio is muted during the skip and speech still
// playing at its end is stopped. Single player only (not in network games or replays). Esc keeps
// opening the menu.
//
// Hooks: WindowTranslator (Space, before the filter that lets only Esc through a cutscene),
// FramePacer::isFramesPerSecondLimitEnabled and getActualLogicTimeScaleOverFpsRatio,
// GameEngine::canUpdateRegularGameLogic and W3DDisplay::draw (fast mode), GameClient::update (end),
// InGameUI::postWindowDraw (hint).
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

/// Space was pressed: starts a skip if a cutscene is playing. TRUE = the key was used.
Bool zh2TryStartCutsceneSkip();
/// A skip is running: the game runs in fast mode.
Bool zh2CutsceneSkipping();
/// Once per client frame: ends the skip when the cutscene is over (or the game paused or ended).
void zh2UpdateCutsceneSkip();
/// Draws "Space: skip" during a cutscene, "Skipping..." during a skip (bottom right).
void zh2DrawCutsceneSkipHint();
/// Frees the hint text (InGameUI shutdown).
void zh2FreeCutsceneSkip();
