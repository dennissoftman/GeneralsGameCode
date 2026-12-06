// FILE: ZH2UpgradeSelect.cpp /////////////////////////////////////////////////////////////////////
// ZH2: keys that jump to what can be upgraded right now. See ZH2UpgradeSelect.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2UpgradeSelect.h"

#include <algorithm>
#include <set>
#include <vector>

#include "Common/MessageStream.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Upgrade.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameText.h"
#include "GameClient/InGameUI.h"
#include "GameClient/View.h"
#include "GameLogic/Object.h"

namespace
{
	struct Collect
	{
		Bool buildings;
		std::vector<Object *> objects;
	};

	void collectObject( Object *obj, void *userData )
	{
		Collect *c = (Collect *)userData;
		if (obj->isEffectivelyDead() || obj->getContainedBy() != nullptr || obj->getDrawable() == nullptr
			|| obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || obj->testStatus( OBJECT_STATUS_SOLD ))
			return;
		if ((obj->isKindOf( KINDOF_STRUCTURE ) != FALSE) != (c->buildings != FALSE))
			return;
		c->objects.push_back( obj );
	}

	Bool byID( const Object *a, const Object *b )
	{
		return a->getID() < b->getID();
	}

	/// the object has an upgrade button available now; a player-wide upgrade counts only the first time
	Bool hasUpgradeNow( Object *obj, std::set<AsciiString> *playerUpgradesSeen )
	{
		const CommandSet *set = TheControlBar->findCommandSet( obj->getCommandSetString() );
		if (set == nullptr)
			return FALSE;
		Bool any = FALSE;
		for (Int i = 0; i < MAX_COMMANDS_PER_SET; ++i)
		{
			const CommandButton *button = set->getCommandButton( i );
			if (button == nullptr || button->getUpgradeTemplate() == nullptr)
				continue;
			const GUICommandType type = button->getCommandType();
			if (type != GUI_COMMAND_PLAYER_UPGRADE && type != GUI_COMMAND_OBJECT_UPGRADE)
				continue;
			if (TheControlBar->zh2CommandAvailability( button, obj ) != COMMAND_AVAILABLE)
				continue;
			if (type == GUI_COMMAND_PLAYER_UPGRADE)
			{
				if (!playerUpgradesSeen->insert( button->getUpgradeTemplate()->getUpgradeName() ).second)
					continue;	// offered by an earlier building already
			}
			any = TRUE;
		}
		return any;
	}
}

//-------------------------------------------------------------------------------------------------
void zh2SelectNextUpgradable( Bool buildings )
{
	Player *player = ThePlayerList ? ThePlayerList->getLocalPlayer() : nullptr;
	if (player == nullptr || !player->isPlayerActive() || TheControlBar == nullptr || TheInGameUI == nullptr)
		return;

	Collect c;
	c.buildings = buildings;
	player->iterateObjects( collectObject, &c );
	std::sort( c.objects.begin(), c.objects.end(), byID );

	std::vector<Object *> candidates;
	std::set<AsciiString> playerUpgradesSeen;
	for (size_t i = 0; i < c.objects.size(); ++i)
		if (hasUpgradeNow( c.objects[i], &playerUpgradesSeen ))
			candidates.push_back( c.objects[i] );

	if (candidates.empty())
	{
		TheInGameUI->message( TheGameText->fetch( buildings ? "GUI:ZH2NoBuildingUpgrades" : "GUI:ZH2NoUnitUpgrades" ) );
		return;
	}

	// the one after the selected one, in ID order (the first when nothing of the list is selected)
	Object *pick = candidates.front();
	if (TheInGameUI->getSelectCount() == 1)
	{
		const Drawable *selected = TheInGameUI->getFirstSelectedDrawable();
		const Object *current = selected ? selected->getObject() : nullptr;
		if (current)
			for (size_t i = 0; i < candidates.size(); ++i)
				if (candidates[i]->getID() > current->getID())
				{
					pick = candidates[i];
					break;
				}
	}

	TheInGameUI->deselectAllDrawables();
	GameMessage *teamMsg = TheMessageStream->appendMessage( GameMessage::MSG_CREATE_SELECTED_GROUP );
	teamMsg->appendBooleanArgument( TRUE );	// a new group
	teamMsg->appendObjectIDArgument( pick->getID() );
	TheInGameUI->selectDrawable( pick->getDrawable() );
	TheTacticalView->userLookAt( pick->getPosition() );
}
