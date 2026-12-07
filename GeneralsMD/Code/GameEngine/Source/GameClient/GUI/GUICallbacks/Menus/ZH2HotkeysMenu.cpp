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

// FILE: ZH2HotkeysMenu.cpp ///////////////////////////////////////////////////
// ZH 2.0: the Hotkeys list of the Options menu. See ZH2HotkeysMenu.h.
///////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2HotkeysMenu.h"

#include "Common/FileSystem.h"
#include "Common/MessageStream.h"
#include "Common/NameKeyGenerator.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/MetaEvent.h"
#include "GameClient/WindowLayout.h"

//-------------------------------------------------------------------------------------------------
// Strings
//-------------------------------------------------------------------------------------------------
static UnicodeString hotkeysText( const char *label, const WideChar *fallback )
{
	Bool exists = FALSE;
	UnicodeString s = TheGameText->fetch( label, &exists );
	return exists ? s : UnicodeString( fallback );
}

//-------------------------------------------------------------------------------------------------
// Key names
//-------------------------------------------------------------------------------------------------
// Characters outside ASCII as numbers: the compiler reads source files in the ANSI code page, so a
// literal arrow or dash in the source comes out garbled.
static const WideChar ARROW_LEFT[] = { 0x2190, 0 };
static const WideChar ARROW_RIGHT[] = { 0x2192, 0 };
static const WideChar ARROW_UP[] = { 0x2191, 0 };
static const WideChar ARROW_DOWN[] = { 0x2193, 0 };
static const WideChar RANGE_DIGITS[] = { '0', 0x2013, '9', 0 };	// 0-9 with an en dash
static const WideChar RANGE_F_KEYS[] = { 'F', '1', 0x2013, 'F', '8', 0 };	// F1-F8

struct KeyText
{
	MappableKeyType key;
	const char *label;			///< translated name (nullptr: the text is the same in every language)
	const WideChar *text;
};

static const KeyText KEY_TEXTS[] =
{
	{ MK_SPACE, "HOTKEYS:KeySpace", L"Space" },
	{ MK_ENTER, "HOTKEYS:KeyEnter", L"Enter" },
	{ MK_TAB, nullptr, L"Tab" },
	{ MK_ESC, nullptr, L"Esc" },
	{ MK_DEL, nullptr, L"Delete" },
	{ MK_INS, nullptr, L"Insert" },
	{ MK_BACKSPACE, nullptr, L"Backspace" },
	{ MK_HOME, nullptr, L"Home" },
	{ MK_END, nullptr, L"End" },
	{ MK_PGUP, nullptr, L"Page Up" },
	{ MK_PGDN, nullptr, L"Page Down" },
	{ MK_LEFT, nullptr, ARROW_LEFT },
	{ MK_RIGHT, nullptr, ARROW_RIGHT },
	{ MK_UP, nullptr, ARROW_UP },
	{ MK_DOWN, nullptr, ARROW_DOWN },
	{ MK_TICK, nullptr, L"`" },
	{ MK_MINUS, nullptr, L"-" },
	{ MK_EQUAL, nullptr, L"=" },
	{ MK_LBRACKET, nullptr, L"[" },
	{ MK_RBRACKET, nullptr, L"]" },
	{ MK_SEMICOLON, nullptr, L";" },
	{ MK_APOSTROPHE, nullptr, L"'" },
	{ MK_BACKSLASH, nullptr, L"\\" },
	{ MK_COMMA, nullptr, L"," },
	{ MK_PERIOD, nullptr, L"." },
	{ MK_SLASH, nullptr, L"/" },
	{ MK_KP0, nullptr, L"Num 0" },
	{ MK_KP1, nullptr, L"Num 1" },
	{ MK_KP2, nullptr, L"Num 2" },
	{ MK_KP3, nullptr, L"Num 3" },
	{ MK_KP4, nullptr, L"Num 4" },
	{ MK_KP5, nullptr, L"Num 5" },
	{ MK_KP6, nullptr, L"Num 6" },
	{ MK_KP7, nullptr, L"Num 7" },
	{ MK_KP8, nullptr, L"Num 8" },
	{ MK_KP9, nullptr, L"Num 9" },
	{ MK_KPDEL, nullptr, L"Num Del" },
	{ MK_KPSTAR, nullptr, L"Num *" },
	{ MK_KPMINUS, nullptr, L"Num -" },
	{ MK_KPPLUS, nullptr, L"Num +" },
	{ MK_KPENTER, nullptr, L"Num Enter" },
	{ MK_KPSLASH, nullptr, L"Num /" },
};

static UnicodeString keyName( MappableKeyType key )
{
	for (Int i = 0; i < ARRAY_SIZE(KEY_TEXTS); ++i)
	{
		if (KEY_TEXTS[i].key == key)
			return KEY_TEXTS[i].label ? hotkeysText( KEY_TEXTS[i].label, KEY_TEXTS[i].text ) : UnicodeString( KEY_TEXTS[i].text );
	}
	// letters, digits and F-keys: the key map's own name without "KEY_"
	for (const LookupListRec *rec = KeyNames; rec->name; ++rec)
	{
		if (rec->value == key)
		{
			AsciiString name( rec->name );
			if (name.startsWith( "KEY_" ))
				name = AsciiString( rec->name + 4 );
			UnicodeString u;
			u.translate( name );
			return u;
		}
	}
	return UnicodeString( L"?" );
}

static UnicodeString modifiersText( MappableKeyModState mods )
{
	UnicodeString s;
	if (mods & CTRL)
		s.concat( L"Ctrl+" );
	if (mods & ALT)
		s.concat( L"Alt+" );
	if (mods & SHIFT)
		s.concat( L"Shift+" );
	return s;
}

/// the key that sends this command in a game (nullptr: none)
static const MetaMapRec *bindingOf( GameMessage::Type meta )
{
	if (TheMetaMap == nullptr)
		return nullptr;
	for (const MetaMapRec *rec = TheMetaMap->getFirstMetaMapRec(); rec; rec = rec->m_next)
	{
		if (rec->m_meta == meta && rec->m_key != MK_NONE && rec->m_transition == DOWN && (rec->m_usableIn & COMMANDUSABLE_GAME))
			return rec;
	}
	return nullptr;
}

static Bool keyText( GameMessage::Type meta, UnicodeString *out )
{
	const MetaMapRec *rec = bindingOf( meta );
	if (rec == nullptr)
		return FALSE;
	*out = modifiersText( rec->m_modState );
	out->concat( keyName( rec->m_key ) );
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
// The list
//-------------------------------------------------------------------------------------------------
enum RowKind
{
	ROW_HEADER,		///< a group title
	ROW_KEY,			///< the key of 'meta' (and " / " the key of 'meta2'); left out when 'meta' has no key
	ROW_RANGE,		///< the modifiers of 'meta' + keyFallback ("Ctrl+" "0-9"); left out when 'meta' has no key
	ROW_TEXT,			///< a mouse combination or a key the key map doesn't have: keyLabel / keyFallback
};

struct Row
{
	RowKind kind;
	GameMessage::Type meta;
	GameMessage::Type meta2;
	const char *keyLabel;
	const WideChar *keyFallback;
	const char *label;
	const WideChar *fallback;
};

#define NO_META GameMessage::MSG_INVALID
#define META( m ) GameMessage::MSG_META_##m
#define R_HEADER( label, text ) { ROW_HEADER, NO_META, NO_META, nullptr, nullptr, label, text }
#define R_KEY( m, label, text ) { ROW_KEY, META( m ), NO_META, nullptr, nullptr, label, text }
#define R_KEY2( m, m2, label, text ) { ROW_KEY, META( m ), META( m2 ), nullptr, nullptr, label, text }
#define R_RANGE( m, range, label, text ) { ROW_RANGE, META( m ), NO_META, nullptr, range, label, text }
#define R_TEXT( keyLabel, keyText, label, text ) { ROW_TEXT, NO_META, NO_META, keyLabel, keyText, label, text }

static const Row ROWS[] =
{
	R_HEADER( "HOTKEYS:GroupSelect", L"Selecting" ),
	R_KEY( SELECT_ALL, "HOTKEYS:SelectAll", L"All combat units on screen; press again: on the whole map" ),
	R_KEY( SELECT_ALL_AIRCRAFT, "HOTKEYS:SelectAllAircraft", L"All aircraft" ),
	R_KEY( SELECT_MATCHING_UNITS, "HOTKEYS:SelectMatching", L"Units of the selected types on screen; press again: on the whole map" ),
	R_KEY( ZH2_SELECT_NEXT_UPGRADABLE_UNIT, "HOTKEYS:NextUpgradableUnit", L"Next unit with an upgrade you can buy now (ZH 2.0)" ),
	R_KEY( ZH2_SELECT_NEXT_UPGRADABLE_BUILDING, "HOTKEYS:NextUpgradableBuilding", L"Next building with an upgrade you can buy now (ZH 2.0)" ),
	R_KEY2( SELECT_NEXT_UNIT, SELECT_PREV_UNIT, "HOTKEYS:NextUnit", L"Next / previous unit" ),
	R_KEY2( SELECT_NEXT_WORKER, SELECT_PREV_WORKER, "HOTKEYS:NextWorker", L"Next / previous worker" ),
	R_KEY( SELECT_NEXT_IDLE_WORKER, "HOTKEYS:NextIdleWorker", L"Next idle worker" ),
	R_KEY( SELECT_HERO, "HOTKEYS:SelectHero", L"Hero" ),
	R_TEXT( "HOTKEYS:KeyDoubleClick", L"Double-click", "HOTKEYS:DoubleClick", L"All units of that type on screen" ),
	R_TEXT( "HOTKEYS:KeyShiftClick", L"Shift+click", "HOTKEYS:ShiftClick", L"Add a unit to the selection or take it out" ),

	R_HEADER( "HOTKEYS:GroupTeams", L"Groups" ),
	R_RANGE( CREATE_TEAM1, RANGE_DIGITS, "HOTKEYS:CreateTeam", L"Make a group of the selected units" ),
	R_RANGE( SELECT_TEAM1, RANGE_DIGITS, "HOTKEYS:SelectTeam", L"Select a group; press twice: camera to it" ),
	R_RANGE( ADD_TEAM1, RANGE_DIGITS, "HOTKEYS:AddTeam", L"Add the selected units to a group" ),
	R_RANGE( VIEW_TEAM1, RANGE_DIGITS, "HOTKEYS:ViewTeam", L"Camera to a group" ),

	R_HEADER( "HOTKEYS:GroupOrders", L"Orders" ),
	R_TEXT( "HOTKEYS:KeyShiftOrder", L"Shift+order", "HOTKEYS:ShiftOrder", L"Queue the order: it starts when the earlier ones are done (ZH 2.0)" ),
	R_TEXT( "HOTKEYS:KeyCtrlClick", L"Ctrl+click", "HOTKEYS:CtrlClick", L"Force attack: fire at the ground or at any unit" ),
	R_TEXT( "HOTKEYS:KeyAltClick", L"Alt+click", "HOTKEYS:AltClick", L"Waypoints: hold Alt and click the route" ),
	R_KEY( STOP, "HOTKEYS:Stop", L"Stop" ),
	R_KEY( ZH2_PATROL, "HOTKEYS:Patrol", L"Patrol: to the clicked point and back, fighting; Shift+click adds points (ZH 2.0)" ),
	R_KEY( ALL_CHEER, "HOTKEYS:Cheer", L"Cheer" ),
	R_KEY2( PLACE_BEACON, REMOVE_BEACON, "HOTKEYS:Beacon", L"Place a beacon / delete the selected one" ),

	R_HEADER( "HOTKEYS:GroupCamera", L"Camera" ),
	R_KEY( VIEW_COMMAND_CENTER, "HOTKEYS:CommandCenter", L"To your command center" ),
	R_KEY( VIEW_LAST_RADAR_EVENT, "HOTKEYS:RadarEvent", L"To the last radar event" ),
	R_RANGE( VIEW_VIEW1, RANGE_F_KEYS, "HOTKEYS:ViewView", L"To a saved camera position" ),
	R_RANGE( SAVE_VIEW1, RANGE_F_KEYS, "HOTKEYS:SaveView", L"Save the camera position" ),
	R_KEY2( BEGIN_CAMERA_ROTATE_LEFT, BEGIN_CAMERA_ROTATE_RIGHT, "HOTKEYS:Rotate", L"Turn left / right (hold)" ),
	R_KEY2( BEGIN_CAMERA_ZOOM_IN, BEGIN_CAMERA_ZOOM_OUT, "HOTKEYS:Zoom", L"Zoom in / out (hold)" ),
	R_KEY( CAMERA_RESET, "HOTKEYS:CameraReset", L"Reset turn and zoom" ),

	R_HEADER( "HOTKEYS:GroupInterface", L"Interface" ),
	R_KEY( OPTIONS, "HOTKEYS:Options", L"Menu" ),
	R_KEY( DIPLOMACY, "HOTKEYS:Diplomacy", L"Diplomacy" ),
	R_KEY( CHAT_EVERYONE, "HOTKEYS:Chat", L"Chat" ),
	R_KEY( CHAT_ALLIES, "HOTKEYS:ChatAllies", L"Chat to allies" ),
	R_KEY( TOGGLE_CONTROL_BAR, "HOTKEYS:ControlBar", L"Hide or show the control bar" ),
	R_KEY( TOGGLE_LOWER_DETAILS, "HOTKEYS:LowerDetails", L"Low detail on or off (shadows, clouds, effects)" ),
	R_KEY2( TAKE_SCREENSHOT, TAKE_SCREENSHOT_PNG, "HOTKEYS:Screenshot", L"Screenshot (JPEG / PNG)" ),
	R_KEY2( INCREASE_MAX_RENDER_FPS, DECREASE_MAX_RENDER_FPS, "HOTKEYS:RenderFps", L"Raise / lower the frame-rate limit" ),

	R_HEADER( "HOTKEYS:GroupSolo", L"Single player and replays" ),
	R_TEXT( "HOTKEYS:KeySpace", L"Space", "HOTKEYS:SkipCutscene", L"Skip a cutscene (ZH 2.0)" ),
	R_KEY( TOGGLE_PAUSE, "HOTKEYS:Pause", L"Pause (not in multiplayer)" ),
	R_KEY( STEP_FRAME, "HOTKEYS:StepFrame", L"One frame forward while paused" ),
	R_KEY2( INCREASE_LOGIC_TIME_SCALE, DECREASE_LOGIC_TIME_SCALE, "HOTKEYS:GameSpeed", L"Game faster / slower (not in multiplayer)" ),
	R_KEY( TOGGLE_FAST_FORWARD_REPLAY, "HOTKEYS:FastForward", L"Fast forward (replays)" ),

	R_HEADER( "HOTKEYS:GroupZH2", L"ZH 2.0 tools" ),
	R_KEY( ZH2_TOGGLE_FRAME_GRAPH, "HOTKEYS:FrameGraph", L"Frame-time graph" ),
	R_KEY( ZH2_TOGGLE_AI_OVERLAY, "HOTKEYS:AIOverlay", L"AI overlay: what each AI is doing" ),
};

#undef NO_META
#undef META
#undef R_HEADER
#undef R_KEY
#undef R_KEY2
#undef R_RANGE
#undef R_TEXT

static const Color COLOR_HEADER = GameMakeColor( 255, 200, 64, 255 );
static const Color COLOR_KEY = GameMakeColor( 255, 255, 255, 255 );
static const Color COLOR_INFO = GameMakeColor( 200, 220, 255, 255 );

static Bool rowKeyText( const Row& row, UnicodeString *out )
{
	switch (row.kind)
	{
		case ROW_KEY:
		{
			if (!keyText( row.meta, out ))
				return FALSE;
			UnicodeString second;
			if (row.meta2 != GameMessage::MSG_INVALID && keyText( row.meta2, &second ))
			{
				out->concat( L" / " );
				out->concat( second );
			}
			return TRUE;
		}
		case ROW_RANGE:
		{
			const MetaMapRec *rec = bindingOf( row.meta );
			if (rec == nullptr)
				return FALSE;
			*out = modifiersText( rec->m_modState );
			out->concat( row.keyFallback );
			return TRUE;
		}
		case ROW_TEXT:
			*out = hotkeysText( row.keyLabel, row.keyFallback );
			return TRUE;
		default:
			return FALSE;
	}
}

static void fillList( GameWindow *list )
{
	GadgetListBoxReset( list );
	for (Int i = 0; i < ARRAY_SIZE(ROWS); ++i)
	{
		const Row& row = ROWS[i];
		if (row.kind == ROW_HEADER)
		{
			if (i > 0)
				GadgetListBoxAddEntryText( list, UnicodeString::TheEmptyString, COLOR_INFO, -1, 0 );
			GadgetListBoxAddEntryText( list, hotkeysText( row.label, row.fallback ), COLOR_HEADER, -1, 0 );
			continue;
		}
		UnicodeString key;
		if (!rowKeyText( row, &key ))
			continue;	// not bound (a mod's key map may leave it out)
		const Int line = GadgetListBoxAddEntryText( list, key, COLOR_KEY, -1, 0 );
		GadgetListBoxAddEntryText( list, hotkeysText( row.label, row.fallback ), COLOR_INFO, line, 1 );
	}
	GadgetListBoxSetTopVisibleEntry( list, 0 );
}

//-------------------------------------------------------------------------------------------------
// The Options menu's button
//-------------------------------------------------------------------------------------------------
static const char *const OPTIONS_HOTKEYS_BUTTON = "OptionsMenu.wnd:ButtonKeyboardOptions";

static GameWindow *findOptionsWindow( GameWindow *parent, const char *name )
{
	return TheWindowManager->winGetWindowFromId( parent, TheNameKeyGenerator->nameToKey( name ) );
}

void zh2HotkeysSetupOptionsMenu( GameWindow *optionsParent )
{
	if (optionsParent == nullptr)
		return;
	GameWindow *button = findOptionsWindow( optionsParent, OPTIONS_HOTKEYS_BUTTON );
	if (button == nullptr)
		return;
	button->winHide( TRUE );
	if (!TheFileSystem->doesFileExist( "Window\\Menus\\ZH2Hotkeys.wnd" ))
		return;	// ZH2 data not installed: nothing to open

	// right of the title, above the line under it, as wide as Back
	GameWindow *back = findOptionsWindow( optionsParent, "OptionsMenu.wnd:ButtonBack" );
	GameWindow *line = findOptionsWindow( optionsParent, "OptionsMenu.wnd:Line" );
	GameWindow *frame = findOptionsWindow( optionsParent, "OptionsMenu.wnd:OptionsMenuParentOld" );
	if (back == nullptr || line == nullptr || frame == nullptr)
		return;	// not the retail layout
	Int bx, by, bw, bh, lx, ly, fx, fy;
	back->winGetScreenPosition( &bx, &by );
	back->winGetSize( &bw, &bh );
	line->winGetScreenPosition( &lx, &ly );
	frame->winGetScreenPosition( &fx, &fy );
	const Int gap = bh / 8;
	Int top = fy + gap;
	Int height = ly - gap - top;
	if (height > bh)
	{
		top += height - bh;
		height = bh;
	}
	if (height < bh / 2)
		return;
	Int px = 0, py = 0;
	if (button->winGetParent())
		button->winGetParent()->winGetScreenPosition( &px, &py );
	button->winSetPosition( bx - px, top - py );
	button->winSetSize( bw, height );
	// the retail Keyboard button had a small font and plain images: dress it like Back
	{
		const WinInstanceData *src = back->winGetInstanceData();
		WinInstanceData *dst = button->winGetInstanceData();
		for (Int i = 0; i < MAX_DRAW_DATA; ++i)
		{
			dst->m_enabledDrawData[i] = src->m_enabledDrawData[i];
			dst->m_disabledDrawData[i] = src->m_disabledDrawData[i];
			dst->m_hiliteDrawData[i] = src->m_hiliteDrawData[i];
		}
		dst->m_enabledText = src->m_enabledText;
		dst->m_disabledText = src->m_disabledText;
		dst->m_hiliteText = src->m_hiliteText;
		button->winSetFont( back->winGetFont() );
	}
	GadgetButtonSetText( button, hotkeysText( "HOTKEYS:Button", L"HOTKEYS" ) );
	button->winSetTooltip( hotkeysText( "HOTKEYS:ButtonTip", L"All keys of the game in one list" ) );
	button->winHide( FALSE );
}

//-------------------------------------------------------------------------------------------------
// The popup
//-------------------------------------------------------------------------------------------------
static WindowLayout *s_layout = nullptr;
static NameKeyType s_buttonCloseID = NAMEKEY_INVALID;

void zh2HotkeysOpen()
{
	if (s_layout != nullptr)
		return;
	if (!TheFileSystem->doesFileExist( "Window\\Menus\\ZH2Hotkeys.wnd" ))
		return;
	s_layout = TheWindowManager->winCreateLayout( ZH2_HOTKEYS_SCREEN );
	if (s_layout == nullptr)
		return;
	s_layout->runInit();
	s_layout->hide( FALSE );
	s_layout->bringForward();
	GameWindow *parent = s_layout->getFirstWindow();
	if (parent)
	{
		TheWindowManager->winSetModal( parent );
		TheWindowManager->winSetFocus( parent );
	}
}

void zh2HotkeysClose()
{
	if (s_layout == nullptr)
		return;
	WindowLayout *layout = s_layout;
	s_layout = nullptr;
	GameWindow *parent = layout->getFirstWindow();
	if (parent)
		TheWindowManager->winUnsetModal( parent );
	layout->runShutdown();
	layout->destroyWindows();
	deleteInstance( layout );
}

void ZH2HotkeysMenuInit( WindowLayout *layout, void *userData )
{
	s_buttonCloseID = TheNameKeyGenerator->nameToKey( "ZH2Hotkeys.wnd:ButtonClose" );
	GameWindow *parent = layout->getFirstWindow();
	GameWindow *list = TheWindowManager->winGetWindowFromId( parent, TheNameKeyGenerator->nameToKey( "ZH2Hotkeys.wnd:ListKeys" ) );
	if (list)
		fillList( list );
}

void ZH2HotkeysMenuUpdate( WindowLayout *layout, void *userData )
{
}

void ZH2HotkeysMenuShutdown( WindowLayout *layout, void *userData )
{
}

WindowMsgHandledType ZH2HotkeysMenuInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	if (msg == GWM_CHAR)
	{
		const UnsignedByte key = mData1;
		const UnsignedByte state = mData2;
		if (key == KEY_ESC)
		{
			if (BitIsSet( state, KEY_STATE_UP ))
				zh2HotkeysClose();
			return MSG_HANDLED;
		}
	}
	return MSG_IGNORED;
}

WindowMsgHandledType ZH2HotkeysMenuSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	switch (msg)
	{
		case GWM_CREATE:
			break;

		case GWM_DESTROY:
		{
			// destroyed from outside (the game ended under the menu): forget the layout, its windows are gone
			if (s_layout != nullptr && window == s_layout->getFirstWindow())
				s_layout = nullptr;
			break;
		}

		case GWM_INPUT_FOCUS:
		{
			if (mData1 == TRUE)
				*(Bool *)mData2 = TRUE;
			return MSG_HANDLED;
		}

		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			if (control && control->winGetWindowId() == s_buttonCloseID)
			{
				zh2HotkeysClose();
				return MSG_HANDLED;
			}
			break;
		}

		default:
			return MSG_IGNORED;
	}
	return MSG_HANDLED;
}
