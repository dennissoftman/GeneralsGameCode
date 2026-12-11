/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the game speed dropdown of the skirmish and LAN game options screens.
**
**	Both screens show the game speed the same way as the Spec Ops screen and the campaign hub: the presets
**	1.0x/1.3x/1.5x/2.0x (30/40/45/60 logic frames per second, ChallengeSpeedPresetFps) in a dropdown left
**	of the starting cash, after a "Game Speed" label (asked for 2026-12-10, so skirmish and LAN look alike).
**	The dropdown is made in code from the starting cash dropdown, so the retail .wnd files stay as they
**	are and UI mods that replace them still work.
**
**	Skirmish: the retail 15-60 slider stays (hidden) and holds the value, so starting the game and the
**	saved "FPS" preference work as before. LAN: see ZH2LanGameSpeed.h.
*/

#pragma once

class GameWindow;

/// a speed dropdown cloned from a combo box (its look and font), at x/y/w/h in its parent, with the presets
GameWindow *zh2MakeGameSpeedCombo( GameWindow *like, const char *name, Int x, Int y, Int w, Int h,
	const UnicodeString& tooltip, Bool enabled );
/// select the preset nearest to fps; returns the selected preset's fps
Int zh2GameSpeedComboShow( GameWindow *combo, Int fps );
/// the selected preset's fps, 0 if none
Int zh2GameSpeedComboFps( GameWindow *combo );
/// a static text cloned from another one (look, font), at x/y/w/h in its parent
GameWindow *zh2CloneStaticText( GameWindow *like, Int x, Int y, Int w, Int h, const UnicodeString& text,
	const UnicodeString& tooltip );
/// the static text label directly left of a control in the same parent (the retail labels have no names)
GameWindow *zh2FindLabelLeftOf( GameWindow *control );

/// lay out the options row from x = left: "Game Speed" and its dropdown, then the starting cash label and dropdown
/// halfway to "Limit superweapons" (the caller places it). Each label is as wide as its text, on one line, next to its control
void zh2LayoutOptionsRow( Int left, GameWindow *speedLabel, GameWindow *speed, GameWindow *cashLabel, GameWindow *cash,
	GameWindow *superweapons );

/// skirmish: put the dropdown over the game speed slider and its number, and hide those
void zh2SkirmishGameSpeedInit( GameWindow *slider, GameWindow *sliderText, GameWindow *startingCash,
	GameWindow *superweapons );
void zh2SkirmishGameSpeedDeinit();
/// skirmish: a GCM_SELECTED; returns TRUE when it was the speed dropdown (the slider then holds the pick)
Bool zh2SkirmishGameSpeedSelected( GameWindow *control );
