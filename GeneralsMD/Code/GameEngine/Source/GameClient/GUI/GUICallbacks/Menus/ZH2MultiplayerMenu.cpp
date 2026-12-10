/*
**	Command & Conquer Generals Zero Hour(tm)
**	ZH 2.0 fork: the Multiplayer drop-down without the Online button. See ZH2MultiplayerMenu.h.
*/

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2MultiplayerMenu.h"

#include "Common/NameKeyGenerator.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"

void zh2MultiplayerMenuSetup( GameWindow *parentMainMenu )
{
	GameWindow *online = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonOnline" ) );
	GameWindow *network = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonNetwork" ) );
	GameWindow *back = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( "MainMenu.wnd:ButtonMultiBack" ) );
	GameWindow *border = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( "MainMenu.wnd:MapBorder1" ) );
	if (online == nullptr || network == nullptr || back == nullptr || border == nullptr)
		return;
	Int onlineX, onlineY, networkX, networkY, backX, backY;
	online->winGetPosition( &onlineX, &onlineY );
	network->winGetPosition( &networkX, &networkY );
	back->winGetPosition( &backX, &backY );
	if (networkY <= onlineY)
		return;	// already done (the menu was set up again) or another layout
	const Int step = networkY - onlineY;
	network->winSetPosition( networkX, onlineY );
	back->winSetPosition( backX, backY - step );
	online->winSetPosition( -10000, -10000 );
	online->winHide( TRUE );
	online->winEnable( FALSE );
	Int width, height;
	border->winGetSize( &width, &height );
	border->winSetSize( width, height - step );
}
