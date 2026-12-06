// FILE: ZH2HotkeysMenu.h /////////////////////////////////////////////////////////////////////////
// ZH 2.0: the Hotkeys list, opened from the Options menu (main menu and in game). It shows the keys the
// game really uses (read from the key map, so a changed CommandMap.ini shows its own keys), grouped and
// described, plus the mouse combinations and the ZH 2.0 keys.
//
// Data (ZH2 data package):
//   Window\Menus\ZH2Hotkeys.wnd              the popup; without it the Options menu has no Hotkeys button
//   Data\<lang>\Strings\ZH2Hotkeys.txt       HOTKEYS:* labels
// The button is the Options menu's own hidden Keyboard button (its retail screen was never shipped),
// moved next to the title and relabelled.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "GameClient/GameWindow.h"
class WindowLayout;

#define ZH2_HOTKEYS_SCREEN "Menus/ZH2Hotkeys.wnd"

/// OptionsMenuInit: show and place the Hotkeys button (hidden when the ZH2 data is missing)
void zh2HotkeysSetupOptionsMenu( GameWindow *optionsParent );
/// the Hotkeys button was pressed: open the list on top of the Options menu
void zh2HotkeysOpen();
/// close the list (also when the Options menu goes away)
void zh2HotkeysClose();

void ZH2HotkeysMenuInit( WindowLayout *layout, void *userData );
void ZH2HotkeysMenuUpdate( WindowLayout *layout, void *userData );
void ZH2HotkeysMenuShutdown( WindowLayout *layout, void *userData );
WindowMsgHandledType ZH2HotkeysMenuInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 );
WindowMsgHandledType ZH2HotkeysMenuSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 );
