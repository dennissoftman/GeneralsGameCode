/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the Mods screen and the main menu's Mods button. Mod loading is in Common/ZH2Mods.h.
**
**	The button is made in code from the Credits button (above it), so it also appears with a mod's own
**	MainMenu.wnd. It follows the Credits button's visibility, so it needs no WindowTransitions.ini entry.
**	Without Window\Menus\ZH2Mods.wnd (ZH2 data not installed) there is no button.
*/

#pragma once

#include "GameClient/GameWindow.h"

class WindowLayout;

/// MainMenuInit: adds the Mods button (once) and shows a note if a saved mod was skipped
void zh2ModsSetupMainMenu( GameWindow *parentMainMenu );
/// MainMenuUpdate: the Mods button shows and hides with the Credits button
void zh2ModsMainMenuUpdate( GameWindow *parentMainMenu );
/// MainMenuSystem: is this the Mods button?
Bool zh2ModsIsMainMenuButton( GameWindow *control );

#define ZH2_MODS_SCREEN "Menus/ZH2Mods.wnd"

void ZH2ModsMenuInit( WindowLayout *layout, void *userData );
void ZH2ModsMenuUpdate( WindowLayout *layout, void *userData );
void ZH2ModsMenuShutdown( WindowLayout *layout, void *userData );
WindowMsgHandledType ZH2ModsMenuSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 );
WindowMsgHandledType ZH2ModsMenuInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 );
