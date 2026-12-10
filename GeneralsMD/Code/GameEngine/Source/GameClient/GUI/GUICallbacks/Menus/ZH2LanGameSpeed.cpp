/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: game speed in the LAN game lobby (ZH2LanGameSpeed.h).
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2LanGameSpeed.h"

#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "Common/UserPreferences.h"
#include "GameClient/ChallengeGenerals.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/ZH2GameSpeedCombo.h"
#include "GameNetwork/GameInfo.h"

static const char *const SPEED_COMBO_NAME = "LanGameOptionsMenu.wnd:ZH2ComboBoxGameSpeed";
static const char *const SPEED_PREF_KEY = "ZH2GameSpeedFPS";

static GameWindow *s_combo = nullptr;

static UnicodeString speedText( const char *label, const WideChar *fallback )
{
	Bool exists = FALSE;
	UnicodeString s = TheGameText->fetch( label, &exists );
	return exists ? s : UnicodeString( fallback );
}

void zh2LanGameSpeedInit( GameWindow *cash, GameWindow *superweapons, Bool isHost )
{
	s_combo = nullptr;
	if (cash == nullptr || superweapons == nullptr || cash->winGetParent() == nullptr
		|| cash->winGetParent() != superweapons->winGetParent())
		return;	// not the retail lobby layout

	const UnicodeString tip = speedText( "TOOLTIP:ZH2GameSpeed",
		L"Game speed for everyone. A slow PC slows the game down for all players." );
	Int cx, cy, cw, ch, sx, sy, sw, sh;
	cash->winGetPosition( &cx, &cy );
	cash->winGetSize( &cw, &ch );
	superweapons->winGetPosition( &sx, &sy );
	superweapons->winGetSize( &sw, &sh );

	// the options row as on the skirmish screen (ZH2GameSpeedCombo.h), starting under the player column
	GameWindow *parent = cash->winGetParent();
	GameWindow *cashLabel = zh2FindLabelLeftOf( cash );
	GameWindow *player = TheWindowManager->winGetWindowFromId( parent,
		TheNameKeyGenerator->nameToKey( "LanGameOptionsMenu.wnd:ComboBoxPlayer0" ) );
	if (cashLabel != nullptr && player != nullptr && player->winGetParent() == parent)
	{
		Int lx, ly, lw, lh, px, py;
		cashLabel->winGetPosition( &lx, &ly );
		cashLabel->winGetSize( &lw, &lh );
		player->winGetPosition( &px, &py );
		// "Limit superweapons" under the map, as on the skirmish screen
		GameWindow *map = TheWindowManager->winGetWindowFromId( parent,
			TheNameKeyGenerator->nameToKey( "LanGameOptionsMenu.wnd:MapWindow" ) );
		if (map != nullptr && map->winGetParent() == parent)
		{
			Int mx, my;
			map->winGetPosition( &mx, &my );
			superweapons->winSetPosition( mx, sy );
		}
		GameWindow *label = zh2CloneStaticText( cashLabel, px, ly, lw, lh, TheGameText->fetch( "GUI:GameSpeed" ), tip );
		s_combo = zh2MakeGameSpeedCombo( cash, SPEED_COMBO_NAME, px, cy, cw, ch, tip, isHost );
		zh2LayoutOptionsRow( px, label, s_combo, cashLabel, cash, superweapons );
		return;
	}

	// some other layout: right of "Limit superweapons", if there is room
	Int pw, ph;
	cash->winGetParent()->winGetSize( &pw, &ph );
	const Int gap = cw / 16;
	const Int x = sx + sw + gap;
	const Int w = min( cw, pw - gap - x );
	if (w >= cw * 3 / 4)
		s_combo = zh2MakeGameSpeedCombo( cash, SPEED_COMBO_NAME, x, cy, w, ch, tip, isHost );
	// clients see the host's pick but can't change it
}

void zh2LanGameSpeedDeinit()
{
	s_combo = nullptr;	// the lobby layout destroys it
}

Int zh2LanGameSpeedWindowId()
{
	return s_combo ? s_combo->winGetWindowId() : (Int)NAMEKEY_INVALID;
}

Int zh2LanGameSpeedSelected( GameInfo *game )
{
	if (s_combo == nullptr || game == nullptr)
		return 0;
	const Int fps = zh2GameSpeedComboFps( s_combo );
	if (fps <= 0)
		return 0;
	game->setZH2GameSpeed( fps );

	LANPreferences pref;
	pref.setInt( SPEED_PREF_KEY, fps );
	pref.write();
	return fps;
}

void zh2LanGameSpeedShow( const GameInfo *game )
{
	if (s_combo == nullptr || game == nullptr)
		return;
	zh2GameSpeedComboShow( s_combo, zh2GameSpeedFps( game ) );
}

Int zh2LanGameSpeedPreferred()
{
	LANPreferences pref;
	return zh2NearestSpeedPreset( pref.getInt( SPEED_PREF_KEY, TheGlobalData->m_framesPerSecondLimit ) );
}
