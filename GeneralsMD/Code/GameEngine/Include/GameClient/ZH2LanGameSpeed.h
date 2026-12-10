/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: game speed in the LAN game lobby.
**
**	The host picks the game speed (1.0x/1.3x/1.5x/2.0x = 30/40/45/60 logic frames per second, the skirmish
**	and campaign presets) in a dropdown made in code (ZH2GameSpeedCombo.h) where the skirmish screen has it: the
**	options row is laid out as in skirmish (game speed, starting cash, limit superweapons), so
**	LanGameOptionsMenu.wnd stays retail and UI mods that replace it still get the dropdown. The pick travels in the game options ("GS=",
**	GameInfo::getZH2GameSpeed), so clients see it and replays play at it. The network runs the game at
**	it (ConnectionManager::updateRunAhead); a slow PC still pulls everyone down, as before.
*/

#pragma once

class GameWindow;
class GameInfo;

/// make the dropdown and lay out the options row as in skirmish; with another layout, right of the checkbox if it fits
void zh2LanGameSpeedInit( GameWindow *startingCashComboBox, GameWindow *limitSuperweaponsCheckBox, Bool isHost );
void zh2LanGameSpeedDeinit();
/// the window ID of the dropdown (GCM_SELECTED), NAMEKEY_INVALID if there is none
Int zh2LanGameSpeedWindowId();
/// the host picked a speed in the dropdown: store it in the game; returns the speed (0 = no dropdown)
Int zh2LanGameSpeedSelected( GameInfo *game );
/// show the game's speed in the dropdown
void zh2LanGameSpeedShow( const GameInfo *game );
/// the host's last pick (LAN preferences), 30 if none
Int zh2LanGameSpeedPreferred();
