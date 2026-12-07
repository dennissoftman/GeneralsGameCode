// FILE: ZH2Patrol.cpp ////////////////////////////////////////////////////////////////////////////
// ZH2: patrol, the client side. See ZH2Patrol.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2Patrol.h"

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Recorder.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/HotKey.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Keyboard.h"
#include "GameClient/MetaEvent.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"

namespace
{
	Bool s_armed = FALSE;
	Bool s_settingCommand = FALSE;

	const CommandButton *attackMoveButton()
	{
		return TheControlBar ? TheControlBar->findCommandButton( "Command_AttackMove" ) : nullptr;
	}

	/// the key the patrol is bound to, as the control bar writes button keys ("p")
	AsciiString patrolKeyName()
	{
		AsciiString name;
		if (TheMetaMap == nullptr || TheKeyboard == nullptr)
			return name;
		for (const MetaMapRec *map = TheMetaMap->getFirstMetaMapRec(); map; map = map->m_next)
		{
			if (map->m_meta != GameMessage::MSG_META_ZH2_PATROL || map->m_key == MK_NONE)
				continue;
			UnicodeString u;
			u.concat( TheKeyboard->getPrintableKey( (KeyDefType)map->m_key, 0 ) );
			name.translate( u );
			name.toLower();
			break;
		}
		return name;
	}

	/// a selected unit of the local player that can walk (patrol makes no sense for buildings)
	Bool selectionCanPatrol()
	{
		const Player *local = ThePlayerList ? ThePlayerList->getLocalPlayer() : nullptr;
		const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
		if (local == nullptr || selected == nullptr)
			return FALSE;
		for (DrawableListCIt it = selected->begin(); it != selected->end(); ++it)
		{
			const Object *obj = (*it)->getObject();
			if (obj && !obj->isEffectivelyDead() && obj->getAI() != nullptr && obj->getControllingPlayer() == local
				&& !obj->isKindOf( KINDOF_STRUCTURE ) && !obj->isKindOf( KINDOF_IMMOBILE ))
				return TRUE;
		}
		return FALSE;
	}
}

//-------------------------------------------------------------------------------------------------
void zh2PatrolKey()
{
	if (TheInGameUI == nullptr || TheGameLogic == nullptr || !TheGameLogic->isInGame()
		|| (TheRecorder && TheRecorder->isPlaybackMode()))
		return;

	// A shown control bar button with the same key keeps it.
	const AsciiString key = patrolKeyName();
	if (!key.isEmpty() && TheHotKeyManager && TheHotKeyManager->zh2IsHotKeyShown( key ))
	{
		TheHotKeyManager->executeHotKey( key );
		return;
	}

	const CommandButton *button = attackMoveButton();
	if (button == nullptr || !selectionCanPatrol())
		return;
	s_settingCommand = TRUE;
	TheInGameUI->setGUICommand( button );
	s_settingCommand = FALSE;
	s_armed = TheInGameUI->getGUICommand() == button;
}

//-------------------------------------------------------------------------------------------------
Bool zh2PatrolArmed()
{
	return s_armed && TheInGameUI && TheInGameUI->getGUICommand() == attackMoveButton();
}

//-------------------------------------------------------------------------------------------------
void zh2PatrolGUICommandChanged()
{
	if (!s_settingCommand)
		s_armed = FALSE;
}
