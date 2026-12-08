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

// FILE: ZH2ModsMenu.cpp //////////////////////////////////////////////////////
// ZH 2.0: the Mods screen (pick a mod, the game restarts with it) and the main menu's Mods button.
//
// Data (ZH2 data package):
//   Window\Menus\ZH2Mods.wnd                 the screen; without it there is no Mods button
//   Data\<lang>\Strings\ZH2Mods.txt          MODS:* labels
// Mod discovery, loading and the restart are in Common/ZH2Mods.cpp.
///////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2ModsMenu.h"

#include "Common/FileSystem.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "Common/ZH2Mods.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Shell.h"
#include "GameClient/WindowLayout.h"

#include <shellapi.h>

//-------------------------------------------------------------------------------------------------
// Strings
//-------------------------------------------------------------------------------------------------
static UnicodeString modsText( const char *label, const WideChar *fallback )
{
	Bool exists = FALSE;
	UnicodeString s = TheGameText->fetch( label, &exists );
	return exists ? s : UnicodeString( fallback );
}

/// file names and paths are in the ANSI code page (a Cyrillic folder name must survive)
static UnicodeString ansiToUnicode( const AsciiString& s )
{
	WideChar buf[1024];
	const Int n = MultiByteToWideChar( CP_ACP, 0, s.str(), -1, buf, ARRAY_SIZE(buf) );
	if (n <= 0)
	{
		UnicodeString u;
		u.translate( s );
		return u;
	}
	buf[ARRAY_SIZE(buf) - 1] = 0;
	return UnicodeString( buf );
}

/// "%s" in a translated string -> value (labels may put it anywhere)
static UnicodeString withValue( const UnicodeString& format, const UnicodeString& value )
{
	UnicodeString out;
	const WideChar *s = format.str();
	const WideChar *p = wcsstr( s, L"%s" );
	if (p == nullptr)
	{
		out = format;
		out.concat( L" " );
		out.concat( value );
		return out;
	}
	for (const WideChar *c = s; c < p; ++c)
		out.concat( *c );
	out.concat( value );
	out.concat( p + 2 );
	return out;
}

static UnicodeString withNumbers( const UnicodeString& format, Int a, Int b )
{
	// "%d" twice, in order
	UnicodeString out;
	const Int values[2] = { a, b };
	Int used = 0;
	for (const WideChar *c = format.str(); *c; ++c)
	{
		if (c[0] == L'%' && c[1] == L'd' && used < 2)
		{
			UnicodeString n;
			n.format( L"%d", values[used++] );
			out.concat( n );
			++c;
		}
		else
		{
			out.concat( *c );
		}
	}
	return out;
}

//-------------------------------------------------------------------------------------------------
// Main menu button
//-------------------------------------------------------------------------------------------------
static const char *const MAIN_MENU_MODS_BUTTON = "MainMenu.wnd:ButtonMods";

static GameWindow *findMainMenuWindow( GameWindow *parent, const char *name )
{
	return TheWindowManager->winGetWindowFromId( parent, TheNameKeyGenerator->nameToKey( name ) );
}

static void growWindow( GameWindow *parent, const char *name, Int dy )
{
	GameWindow *win = findMainMenuWindow( parent, name );
	if (win)
	{
		Int w, h;
		win->winGetSize( &w, &h );
		win->winSetSize( w, h + dy );
	}
}

static void skippedModNoteClosed()
{
}

static Bool s_modsButtonAnimated = FALSE;	// the button has its own entries in the menu's transitions

static void syncModsButtonWithCredits( GameWindow *parent )
{
	if (parent == nullptr)
		return;
	GameWindow *mods = findMainMenuWindow( parent, MAIN_MENU_MODS_BUTTON );
	GameWindow *credits = findMainMenuWindow( parent, "MainMenu.wnd:ButtonCredits" );
	if (mods == nullptr || credits == nullptr)
		return;
	const Bool hidden = credits->winIsHidden();
	if (mods->winIsHidden() != hidden)
		mods->winHide( hidden );
}

void zh2ModsSetupMainMenu( GameWindow *parent )
{
	if (parent == nullptr)
		return;
	zh2ModsMainMenuReached();

	// a saved mod that didn't reach the main menu last time was skipped: say so once
	static Bool s_skipNoteShown = FALSE;
	if (!s_skipNoteShown && zh2ModSkippedAfterFailedStart().isNotEmpty())
	{
		s_skipNoteShown = TRUE;
		MessageBoxOk( modsText( "MODS:Title", L"MODS" ),
			withValue( modsText( "MODS:Skipped", L"The mod \"%s\" did not reach the main menu last time, so the game started without it." ),
				ansiToUnicode( zh2ModSkippedAfterFailedStart() ) ),
			skippedModNoteClosed );
	}

	if (!TheFileSystem->doesFileExist( "Window\\Menus\\ZH2Mods.wnd" ))
		return;	// ZH2 data not installed: no screen to open

	GameWindow *credits = findMainMenuWindow( parent, "MainMenu.wnd:ButtonCredits" );
	GameWindow *options = findMainMenuWindow( parent, "MainMenu.wnd:ButtonOptions" );
	GameWindow *exitButton = findMainMenuWindow( parent, "MainMenu.wnd:ButtonExit" );
	if (credits == nullptr || options == nullptr || exitButton == nullptr || credits->winGetParent() != exitButton->winGetParent())
		return;

	const NameKeyType modsID = TheNameKeyGenerator->nameToKey( MAIN_MENU_MODS_BUTTON );
	GameWindow *mods = TheWindowManager->winGetWindowFromId( parent, modsID );
	if (mods == nullptr)
	{
		Int cx, cy, ox, oy, ex, ey, w, h;
		credits->winGetPosition( &cx, &cy );
		options->winGetPosition( &ox, &oy );
		exitButton->winGetPosition( &ex, &ey );
		credits->winGetSize( &w, &h );
		// one row: from the nearest button above Credits in its column. Not from Options: mods such as Rise of
		// the Reds and Project Raptor have a World Builder button between them, which made the row two rows
		// tall and left an empty row between Mods and Credits.
		Int aboveY = oy;
		for (GameWindow *sib = credits->winGetParent()->winGetChild(); sib; sib = sib->winGetNext())
		{
			Int sx, sy;
			if (sib == credits || !(sib->winGetStyle() & GWS_PUSH_BUTTON))
				continue;
			sib->winGetPosition( &sx, &sy );
			if (sy < cy && sy > aboveY && abs( sx - cx ) <= w / 4)
				aboveY = sy;
		}
		const Int row = cy - aboveY;
		if (row <= 0 || ey <= cy)
			return;	// not the retail layout

		// a copy of the Credits button in its row; Credits and Exit move one row down, the frame grows by a row
		WinInstanceData *src = credits->winGetInstanceData();
		WinInstanceData inst;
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
		inst.m_decoratedNameString = MAIN_MENU_MODS_BUTTON;
		inst.m_id = (Int)modsID;

		mods = TheWindowManager->gogoGadgetPushButton( credits->winGetParent(), credits->winGetStatus(), cx, cy, w, h,
			&inst, credits->winGetFont(), FALSE );
		if (mods == nullptr)
			return;
		mods->winSetWindowId( (Int)modsID );
		credits->winSetPosition( cx, cy + row );
		exitButton->winSetPosition( ex, ey + row );
		growWindow( parent, "MainMenu.wnd:MapBorder2", row );
		growWindow( parent, "MainMenu.wnd:EarthMap2", row );
	}

	GadgetButtonSetText( mods, modsText( "MODS:MenuButton", L"MODS" ) );
	if (zh2ModIsActive())
		mods->winSetTooltip( withValue( modsText( "MODS:MenuButtonTipActive", L"Running mod: %s" ), ansiToUnicode( zh2ModActive().name ) ) );
	else
		mods->winSetTooltip( modsText( "MODS:MenuButtonTip", L"Play Zero Hour mods such as Project Raptor" ) );

	// the menu's transitions (WindowTransitions.ini) flash Credits in and out; Mods takes Credits' slot in each
	// of them, so it animates like the other buttons whatever WindowTransitions.ini is loaded
	s_modsButtonAnimated = TheTransitionHandler != nullptr
		&& TheTransitionHandler->zh2AddWindowLike( "MainMenu.wnd:ButtonCredits", MAIN_MENU_MODS_BUTTON ) > 0;
	syncModsButtonWithCredits( parent );
}

void zh2ModsMainMenuUpdate( GameWindow *parent )
{
	// with its own transitions the button shows and hides itself; follow Credits only when no transition knows it
	if (!s_modsButtonAnimated)
		syncModsButtonWithCredits( parent );
}

Bool zh2ModsIsMainMenuButton( GameWindow *control )
{
	return control != nullptr && control->winGetWindowId() == (Int)TheNameKeyGenerator->nameToKey( MAIN_MENU_MODS_BUTTON );
}

//-------------------------------------------------------------------------------------------------
// Mods screen
//-------------------------------------------------------------------------------------------------
static std::vector<ZH2ModInfo> s_mods;	// row 0 is "no mod", row i is s_mods[i - 1]
static Int s_selected = 0;
static Int s_activeRow = 0;

static GameWindow *parentMenu = nullptr;
static GameWindow *listMods = nullptr;
static GameWindow *listInfo = nullptr;
static GameWindow *buttonRestart = nullptr;
static GameWindow *buttonFolder = nullptr;
static GameWindow *buttonBack = nullptr;
static GameWindow *textHint = nullptr;
static NameKeyType listModsID = NAMEKEY_INVALID;
static NameKeyType buttonRestartID = NAMEKEY_INVALID;
static NameKeyType buttonFolderID = NAMEKEY_INVALID;
static NameKeyType buttonBackID = NAMEKEY_INVALID;

static const Color COLOR_NAME = GameMakeColor( 255, 255, 255, 255 );
static const Color COLOR_ACTIVE = GameMakeColor( 96, 255, 96, 255 );
static const Color COLOR_INFO = GameMakeColor( 200, 220, 255, 255 );
static const Color COLOR_DIM = GameMakeColor( 150, 160, 190, 255 );
static const Color COLOR_WARN = GameMakeColor( 255, 200, 64, 255 );

static GameWindow *findChild( const char *name, NameKeyType *idOut = nullptr )
{
	AsciiString full;
	full.format( "ZH2Mods.wnd:%s", name );
	NameKeyType id = TheNameKeyGenerator->nameToKey( full );
	if (idOut)
		*idOut = id;
	return TheWindowManager->winGetWindowFromId( parentMenu, id );
}

static Bool sameMod( const ZH2ModInfo& a, const ZH2ModInfo& b )
{
	return a.path.compareNoCase( b.path ) == 0;
}

/// in neither Mods folder: a -mod path from the command line
static Bool isElsewhere( const ZH2ModInfo& mod )
{
	return !mod.path.startsWithNoCase( zh2ModsUserModsDir() ) && !mod.path.startsWithNoCase( zh2ModsGameModsDir() );
}

static UnicodeString locationText( const ZH2ModInfo& mod )
{
	if (isElsewhere( mod ))
		return modsText( "MODS:LocationOther", L"In another folder" );
	return mod.inUserData ? modsText( "MODS:LocationDocuments", L"Documents folder" )
		: modsText( "MODS:LocationGame", L"Game folder" );
}

static void updateDetails()
{
	if (listInfo == nullptr)
		return;
	GadgetListBoxReset( listInfo );
	const Bool isActive = (s_selected == s_activeRow);
	if (s_selected <= 0)
	{
		GadgetListBoxAddEntryText( listInfo, modsText( "MODS:None", L"Zero Hour 2.0 (no mod)" ), COLOR_NAME, -1, 0 );
		GadgetListBoxAddEntryText( listInfo, modsText( "MODS:NoneDesc", L"The standard game with every ZH 2.0 improvement." ), COLOR_INFO, -1, 0 );
	}
	else
	{
		const ZH2ModInfo& mod = s_mods[s_selected - 1];
		GadgetListBoxAddEntryText( listInfo, ansiToUnicode( mod.name ), COLOR_NAME, -1, 0 );
		GadgetListBoxAddEntryText( listInfo, locationText( mod ), COLOR_INFO, -1, 0 );
		if (isElsewhere( mod ))
			GadgetListBoxAddEntryText( listInfo, ansiToUnicode( mod.path ), COLOR_DIM, -1, 0 );
		if (mod.isFolder)
			GadgetListBoxAddEntryText( listInfo, withNumbers( modsText( "MODS:Contents", L"%d .big archives, %d other files" ), mod.bigCount, mod.looseCount ), COLOR_INFO, -1, 0 );
		else
			GadgetListBoxAddEntryText( listInfo, modsText( "MODS:SingleBig", L"One .big archive" ), COLOR_INFO, -1, 0 );
		if (zh2ModSkippedAfterFailedStart().isNotEmpty() && zh2ModSkippedAfterFailedStart().compareNoCase( mod.name ) == 0)
			GadgetListBoxAddEntryText( listInfo, withValue( modsText( "MODS:Skipped", L"The mod \"%s\" did not reach the main menu last time, so the game started without it." ), ansiToUnicode( mod.name ) ), COLOR_WARN, -1, 0 );
	}
	GadgetListBoxAddEntryText( listInfo, UnicodeString::TheEmptyString, COLOR_INFO, -1, 0 );
	if (isActive)
		GadgetListBoxAddEntryText( listInfo, modsText( "MODS:IsActive", L"Running now." ), COLOR_ACTIVE, -1, 0 );
	else if (s_selected <= 0)
		GadgetListBoxAddEntryText( listInfo, modsText( "MODS:RestartNeededNone", L"Press Restart: the game closes and starts again without a mod." ), COLOR_WARN, -1, 0 );
	else
		GadgetListBoxAddEntryText( listInfo, modsText( "MODS:RestartNeeded", L"Press Restart to play it. The game closes and starts again." ), COLOR_WARN, -1, 0 );
	if (isActive && zh2ModActiveFromCommandLine())
		GadgetListBoxAddEntryText( listInfo, modsText( "MODS:FromCommandLine", L"The running mod was chosen on the command line (-mod)." ), COLOR_DIM, -1, 0 );

	if (buttonRestart)
		buttonRestart->winEnable( !isActive );
}

static void fillList()
{
	zh2ModsScan( s_mods );
	s_activeRow = 0;
	if (zh2ModIsActive())
	{
		Int i;
		for (i = 0; i < (Int)s_mods.size(); ++i)
		{
			if (sameMod( s_mods[i], zh2ModActive() ))
				break;
		}
		if (i == (Int)s_mods.size())
			s_mods.push_back( zh2ModActive() );	// from the command line, outside the Mods folders
		s_activeRow = i + 1;
	}

	if (listMods == nullptr)
		return;
	GadgetListBoxReset( listMods );
	// the string table trims values, so the gap comes from here
	UnicodeString activeSuffix = L"  ";
	activeSuffix.concat( modsText( "MODS:ActiveSuffix", L"(running)" ) );
	UnicodeString none = modsText( "MODS:None", L"Zero Hour 2.0 (no mod)" );
	if (s_activeRow == 0)
		none.concat( activeSuffix );
	GadgetListBoxAddEntryText( listMods, none, s_activeRow == 0 ? COLOR_ACTIVE : COLOR_NAME, -1, 0 );
	for (Int m = 0; m < (Int)s_mods.size(); ++m)
	{
		UnicodeString name = ansiToUnicode( s_mods[m].name );
		// the same name in both Mods folders: say which one
		for (Int k = 0; k < (Int)s_mods.size(); ++k)
		{
			if (k != m && s_mods[k].name.compareNoCase( s_mods[m].name ) == 0)
			{
				name.concat( L" (" );
				name.concat( locationText( s_mods[m] ) );
				name.concat( L")" );
				break;
			}
		}
		if (m + 1 == s_activeRow)
			name.concat( activeSuffix );
		GadgetListBoxAddEntryText( listMods, name, m + 1 == s_activeRow ? COLOR_ACTIVE : COLOR_NAME, -1, 0 );
	}
	s_selected = s_activeRow;
	GadgetListBoxSetSelected( listMods, s_selected );
	updateDetails();
}

static void restartFailedClosed()
{
}

static void restartWithSelection()
{
	if (s_selected == s_activeRow)
		return;
	AsciiString path;
	if (s_selected > 0 && s_selected <= (Int)s_mods.size())
		path = s_mods[s_selected - 1].path;
	if (!zh2ModsRestartWith( path ))
	{
		MessageBoxOk( modsText( "MODS:Title", L"MODS" ), modsText( "MODS:RestartFailed", L"Could not restart the game. Start it again yourself to switch the mod." ), restartFailedClosed );
		return;
	}
	// the new process waits for this one to exit
	TheShell->pop();
	TheGameEngine->setQuitting( TRUE );
}

static void openModsFolder()
{
	const AsciiString dir = zh2ModsUserModsDir();
	ShellExecute( nullptr, "open", dir.str(), nullptr, nullptr, SW_SHOWNORMAL );
}

void ZH2ModsMenuInit( WindowLayout *layout, void *userData )
{
	TheShell->showShellMap( TRUE );

	parentMenu = TheWindowManager->winGetWindowFromId( nullptr, TheNameKeyGenerator->nameToKey( "ZH2Mods.wnd:ParentZH2Mods" ) );
	listMods = findChild( "ListMods", &listModsID );
	listInfo = findChild( "ListInfo" );
	buttonRestart = findChild( "ButtonRestart", &buttonRestartID );
	buttonFolder = findChild( "ButtonFolder", &buttonFolderID );
	buttonBack = findChild( "ButtonBack", &buttonBackID );
	textHint = findChild( "TextHint" );

	if (textHint)
		GadgetStaticTextSetText( textHint, withValue( modsText( "MODS:Hint", L"Put a mod folder (its .big files) into %s or into the game's Mods folder." ),
			ansiToUnicode( zh2ModsUserModsDir() ) ) );

	fillList();

	layout->hide( FALSE );
	if (parentMenu)
		TheWindowManager->winSetFocus( parentMenu );
}

void ZH2ModsMenuUpdate( WindowLayout *layout, void *userData )
{
}

void ZH2ModsMenuShutdown( WindowLayout *layout, void *userData )
{
	layout->hide( TRUE );
	TheShell->shutdownComplete( layout );
}

WindowMsgHandledType ZH2ModsMenuInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	if (msg == GWM_CHAR)
	{
		UnsignedByte key = mData1;
		UnsignedByte state = mData2;
		if (key == KEY_ESC)
		{
			if (BitIsSet( state, KEY_STATE_UP ) && buttonBack)
				TheWindowManager->winSendSystemMsg( window, GBM_SELECTED, (WindowMsgData)buttonBack, buttonBackID );
			return MSG_HANDLED;
		}
	}
	return MSG_IGNORED;
}

WindowMsgHandledType ZH2ModsMenuSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	switch (msg)
	{
		case GWM_CREATE:
		case GWM_DESTROY:
			break;

		case GWM_INPUT_FOCUS:
		{
			if (mData1 == TRUE)
				*(Bool *)mData2 = TRUE;
			return MSG_HANDLED;
		}

		case GLM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			if (control && control->winGetWindowId() == listModsID)
			{
				const Int row = (Int)mData2;
				if (row >= 0 && row <= (Int)s_mods.size() && row != s_selected)
				{
					s_selected = row;
					updateDetails();
				}
			}
			break;
		}

		case GLM_DOUBLE_CLICKED:
		{
			GameWindow *control = (GameWindow *)mData1;
			if (control && control->winGetWindowId() == listModsID)
			{
				const Int row = (Int)mData2;
				if (row >= 0 && row <= (Int)s_mods.size())
				{
					s_selected = row;
					updateDetails();
					restartWithSelection();
				}
			}
			break;
		}

		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			const Int controlID = control->winGetWindowId();
			if (controlID == buttonBackID)
			{
				TheShell->pop();
				return MSG_HANDLED;
			}
			if (controlID == buttonRestartID)
			{
				restartWithSelection();
				return MSG_HANDLED;
			}
			if (controlID == buttonFolderID)
			{
				openModsFolder();
				return MSG_HANDLED;
			}
			break;
		}

		default:
			return MSG_IGNORED;
	}
	return MSG_HANDLED;
}
