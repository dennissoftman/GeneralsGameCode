/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// FILE: CampaignProgress.h ///////////////////////////////////////////////////
// Campaign hub: per profile mission progress (CampaignProgress.ini in the user data folder)
// and the entry points of the campaign hub menu (Menus/CampaignHub.wnd).
///////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/AsciiString.h"

enum { CAMPAIGN_PROGRESS_NONE = -1 };

/// Best difficulty this mission was beaten on (DIFFICULTY_EASY..DIFFICULTY_HARD), or CAMPAIGN_PROGRESS_NONE.
Int campaignProgressGetBest( const AsciiString& campaign, const AsciiString& mission );

/// Record a won mission. Keeps the highest difficulty and, per difficulty, the best in-game time
/// (logic frames). Also prepares the score screen line ("New record: ...").
void campaignProgressRecordVictory( const AsciiString& campaign, const AsciiString& mission, Int difficulty, Int frames );

/// Best in-game time (logic frames) for this mission on this difficulty, or 0 when there is none.
/// The mission's victory script fired at this logic frame. The score screen runs after the game data
/// is cleared (frame 0), so the mission time is taken here. Returns and forgets it.
void campaignProgressNoteVictoryFrame( Int frame );
Int campaignProgressTakeVictoryFrame();

Int campaignProgressGetBestTime( const AsciiString& campaign, const AsciiString& mission, Int difficulty );

class GameWindow;
/// Score screen: show the line prepared by campaignProgressRecordVictory (ScoreScreen.wnd:ZH2RecordText).
void campaignProgressShowRecord( GameWindow *scoreScreenParent );

/// TRUE when the campaign hub screen is installed (Window\Menus\CampaignHub.wnd exists).
Bool campaignHubIsAvailable();

/// The campaign tab the hub opens on (a Campaign.ini name, e.g. "USA" or "GEN_USA").
void campaignHubSetInitialCampaign( const AsciiString& campaign );

/// Main menu: one Campaigns button (the USA button) instead of USA / GLA / China, when the hub is installed.
void campaignHubSetupMainMenu( GameWindow *parentMainMenu );
