/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the main menu's Multiplayer drop-down without the Online (GameSpy) button
**	(multiplayer plan phase 4). GameSpy is gone and ZH 2.0 plays over GameNetworkingSockets, so
**	the drop-down shows Network and Back; the frame around it gets one button shorter.
**	The button is moved off the screen as well as hidden: the menu's transitions (WindowTransitions.ini)
**	flash it, which shows it again.
*/

#pragma once

class GameWindow;

/// After the main menu's windows are found.
void zh2MultiplayerMenuSetup( GameWindow *parentMainMenu );
