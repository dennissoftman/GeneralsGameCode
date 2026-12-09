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
#include "GameClient/Gadget.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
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

/// the images of one part of the starting cash dropdown on the same part of ours
static void copyLook( GameWindow *dst, GameWindow *src )
{
	if (dst == nullptr || src == nullptr)
		return;
	WinInstanceData *d = dst->winGetInstanceData();
	const WinInstanceData *s = src->winGetInstanceData();
	for (Int i = 0; i < MAX_DRAW_DATA; ++i)
	{
		d->m_enabledDrawData[i] = s->m_enabledDrawData[i];
		d->m_disabledDrawData[i] = s->m_disabledDrawData[i];
		d->m_hiliteDrawData[i] = s->m_hiliteDrawData[i];
	}
	d->m_imageOffset = s->m_imageOffset;
}

static void setTip( GameWindow *w, const UnicodeString& tip )
{
	if (w != nullptr)
		w->winSetTooltip( tip );
}

void zh2LanGameSpeedInit( GameWindow *cash, GameWindow *superweapons, Bool isHost )
{
	s_combo = nullptr;
	if (cash == nullptr || superweapons == nullptr || cash->winGetParent() == nullptr
		|| cash->winGetParent() != superweapons->winGetParent())
		return;	// not the retail lobby layout

	// right of "Limit superweapons", in the starting cash row, a bit wider than the cash dropdown
	GameWindow *parent = cash->winGetParent();
	Int cx, cy, cw, ch, sx, sy, sw, sh, pw, ph;
	cash->winGetPosition( &cx, &cy );
	cash->winGetSize( &cw, &ch );
	superweapons->winGetPosition( &sx, &sy );
	superweapons->winGetSize( &sw, &sh );
	parent->winGetSize( &pw, &ph );
	const Int gap = cw / 16;
	const Int x = sx + sw + gap;
	Int w = cw * 5 / 4;
	if (x + w > pw - gap)
		w = pw - gap - x;
	if (w < cw * 3 / 4)
		return;	// no room

	const NameKeyType id = TheNameKeyGenerator->nameToKey( SPEED_COMBO_NAME );
	const WinInstanceData *src = cash->winGetInstanceData();
	WinInstanceData inst;
	inst.init();
	inst.m_style = src->m_style;
	inst.m_status = src->m_status;
	for (Int i = 0; i < MAX_DRAW_DATA; ++i)
	{
		inst.m_enabledDrawData[i] = src->m_enabledDrawData[i];
		inst.m_disabledDrawData[i] = src->m_disabledDrawData[i];
		inst.m_hiliteDrawData[i] = src->m_hiliteDrawData[i];
	}
	inst.m_enabledText = src->m_enabledText;
	inst.m_disabledText = src->m_disabledText;
	inst.m_hiliteText = src->m_hiliteText;
	inst.m_imeCompositeText = src->m_imeCompositeText;
	inst.m_imageOffset = src->m_imageOffset;
	inst.m_font = src->m_font;
	inst.m_headerTemplateName = src->m_headerTemplateName;
	inst.m_tooltipDelay = src->m_tooltipDelay;
	inst.m_decoratedNameString = SPEED_COMBO_NAME;
	inst.m_id = (Int)id;

	// as GameWindowManagerScript does for a COMBOBOX; the combo box takes over entryData and listboxData
	const ComboBoxData *srcData = (const ComboBoxData *)cash->winGetUserData();
	ComboBoxData data;
	memset( &data, 0, sizeof(data) );
	data.isEditable = FALSE;
	data.maxDisplay = (srcData && srcData->maxDisplay > 0) ? srcData->maxDisplay : 8;
	data.maxChars = 32;
	data.entryData = NEW EntryData;
	memset( data.entryData, 0, sizeof(EntryData) );
	data.entryData->maxTextLen = data.maxChars;
	data.listboxData = NEW ListboxData;
	memset( data.listboxData, 0, sizeof(ListboxData) );
	data.listboxData->listLength = CHALLENGE_SPEED_PRESET_COUNT;
	data.listboxData->scrollBar = 1;
	data.listboxData->forceSelect = 1;
	data.listboxData->columns = 1;

	s_combo = TheWindowManager->gogoGadgetComboBox( parent, cash->winGetStatus(), x, cy, w, ch, &inst, &data,
		cash->winGetFont(), FALSE );
	if (s_combo == nullptr)
		return;
	s_combo->winSetWindowId( (Int)id );

	copyLook( GadgetComboBoxGetDropDownButton( s_combo ), GadgetComboBoxGetDropDownButton( cash ) );
	copyLook( GadgetComboBoxGetEditBox( s_combo ), GadgetComboBoxGetEditBox( cash ) );
	GameWindow *list = GadgetComboBoxGetListBox( s_combo );
	GameWindow *cashList = GadgetComboBoxGetListBox( cash );
	if (list != nullptr && cashList != nullptr)
	{
		copyLook( list, cashList );
		copyLook( GadgetListBoxGetUpButton( list ), GadgetListBoxGetUpButton( cashList ) );
		copyLook( GadgetListBoxGetDownButton( list ), GadgetListBoxGetDownButton( cashList ) );
		GameWindow *slider = GadgetListBoxGetSlider( list );
		GameWindow *cashSlider = GadgetListBoxGetSlider( cashList );
		copyLook( slider, cashSlider );
		if (slider != nullptr && cashSlider != nullptr)
			copyLook( slider->winGetChild(), cashSlider->winGetChild() );
	}

	const UnicodeString tip = speedText( "TOOLTIP:ZH2GameSpeed",
		L"Game speed for everyone. A slow PC slows the game down for all players." );
	setTip( s_combo, tip );
	setTip( GadgetComboBoxGetDropDownButton( s_combo ), tip );
	setTip( GadgetComboBoxGetEditBox( s_combo ), tip );
	setTip( list, tip );

	s_combo->winEnable( isHost );	// clients see the host's pick but can't change it
	// the skirmish and campaign speed presets: 1.0x, 1.2x, 1.5x, 2.0x (30/36/45/60 logic frames per second)
	const UnicodeString item = speedText( "GUI:ZH2GameSpeedItem", L"Speed: %ls" );
	const Color color = isHost ? s_combo->winGetEnabledTextColor() : s_combo->winGetDisabledTextColor();
	for (Int i = 0; i < CHALLENGE_SPEED_PRESET_COUNT; ++i)
	{
		const Int fps = ChallengeSpeedPresetFps[i];
		const Int tenths = (fps * 10 + LOGICFRAMES_PER_SECOND / 2) / LOGICFRAMES_PER_SECOND;
		UnicodeString factor, text;
		factor.format( L"%d.%d\x00D7", tenths / 10, tenths % 10 );
		text.format( item.str(), factor.str() );
		const Int index = GadgetComboBoxAddEntry( s_combo, text, color );
		GadgetComboBoxSetItemData( s_combo, index, (void *)(intptr_t)fps );
	}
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
	Int index = -1;
	GadgetComboBoxGetSelectedPos( s_combo, &index );
	if (index < 0)
		return 0;
	const Int fps = (Int)(intptr_t)GadgetComboBoxGetItemData( s_combo, index );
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
	const Int fps = zh2GameSpeedFps( game );
	const Int count = GadgetComboBoxGetLength( s_combo );
	for (Int i = 0; i < count; ++i)
	{
		if ((Int)(intptr_t)GadgetComboBoxGetItemData( s_combo, i ) == fps)
		{
			GadgetComboBoxSetSelectedPos( s_combo, i, TRUE );
			return;
		}
	}
}

Int zh2LanGameSpeedPreferred()
{
	LANPreferences pref;
	const Int fps = pref.getInt( SPEED_PREF_KEY, TheGlobalData->m_framesPerSecondLimit );
	for (Int i = 0; i < CHALLENGE_SPEED_PRESET_COUNT; ++i)
		if (ChallengeSpeedPresetFps[i] == fps)
			return fps;
	return TheGlobalData->m_framesPerSecondLimit;
}
