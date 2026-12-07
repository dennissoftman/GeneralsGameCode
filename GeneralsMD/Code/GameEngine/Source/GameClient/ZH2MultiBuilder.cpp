// FILE: ZH2MultiBuilder.cpp //////////////////////////////////////////////////////////////////////
// ZH2: build menu and building placement for several selected builders. See ZH2MultiBuilder.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2MultiBuilder.h"

#include <map>
#include <vector>

#include "Common/MessageStream.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Keyboard.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/ZH2OrderQueue.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/DozerAIUpdate.h"
#include "GameLogic/Module/WorkerAIUpdate.h"

namespace
{
	/// builders given a building lately: the logic hasn't taken the order yet, so they count as busy
	std::map<ObjectID, UnsignedInt> s_recentlyGiven;	///< id -> timeGetTime() when given
	const UnsignedInt RECENT_MSEC = 1500;

	ObjectID s_shiftChainBuilder = INVALID_ID;	///< Shift-placed buildings all go to this one
	ObjectID s_pickedBuilder = INVALID_ID;
	UnsignedInt s_pickedFrame = 0;

	Bool isUsable( const Drawable *draw )
	{
		const Object *obj = draw ? draw->getObject() : nullptr;
		return obj != nullptr && !obj->isKindOf( KINDOF_IGNORED_IN_GUI ) && !obj->testStatus( OBJECT_STATUS_SOLD );
	}

	Bool isBuilder( const Object *obj )
	{
		const AIUpdateInterface *ai = obj ? obj->getAI() : nullptr;
		return obj->isKindOf( KINDOF_DOZER ) && ai != nullptr && ai->getDozerAIInterface() != nullptr
			&& !obj->isEffectivelyDead() && obj->getContainedBy() == nullptr;
	}

	/// 0 idle, 1 GLA worker on a supply run, 2 building / queued / just given a building
	Int busyness( Object *obj )
	{
		AIUpdateInterface *ai = obj->getAI();
		DozerAIInterface *dozer = ai->getDozerAIInterface();
		std::map<ObjectID, UnsignedInt>::const_iterator it = s_recentlyGiven.find( obj->getID() );
		if (it != s_recentlyGiven.end() && timeGetTime() - it->second < RECENT_MSEC)
			return 2;
		if (dozer->isTaskPending( DOZER_TASK_BUILD ) || dozer->getCurrentTask() == DOZER_TASK_BUILD)
			return 2;
		std::vector<ZH2QueuedPoint> queue;
		zh2GetOrderQueuePoints( obj, queue );
		if (!queue.empty())
			return 2;
		const WorkerAIInterface *worker = ai->getWorkerAIInterface();
		if (worker && worker->zh2IsFerryingSupplies())
			return 1;
		return 0;
	}
}

//-------------------------------------------------------------------------------------------------
Bool zh2SelectionIsSameBuilders()
{
	if (TheInGameUI == nullptr)
		return FALSE;
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	if (selected == nullptr)
		return FALSE;
	AsciiString commandSet;
	Int builders = 0;
	for (DrawableListCIt it = selected->begin(); it != selected->end(); ++it)
	{
		if (!isUsable( *it ))
			continue;
		const Object *obj = (*it)->getObject();
		if (!isBuilder( obj ) || !obj->isLocallyControlled())
			return FALSE;
		if (builders == 0)
			commandSet = obj->getCommandSetString();
		else if (commandSet.compare( obj->getCommandSetString() ) != 0)
			return FALSE;	// another side, another general or another upgrade state
		++builders;
	}
	return builders >= 2;
}

//-------------------------------------------------------------------------------------------------
Drawable *zh2FirstSelectedBuilder()
{
	const DrawableList *selected = TheInGameUI ? TheInGameUI->getAllSelectedDrawables() : nullptr;
	if (selected == nullptr)
		return nullptr;
	for (DrawableListCIt it = selected->begin(); it != selected->end(); ++it)
		if (isUsable( *it ) && isBuilder( (*it)->getObject() ))
			return *it;
	return nullptr;
}

//-------------------------------------------------------------------------------------------------
Object *zh2PickBuilderForPlacement( Object *previewBuilder, const Coord3D *pos )
{
	s_pickedBuilder = INVALID_ID;
	if (!zh2SelectionIsSameBuilders() || pos == nullptr)
	{
		s_shiftChainBuilder = INVALID_ID;
		return previewBuilder;
	}

	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	std::vector<Object *> builders;
	for (DrawableListCIt it = selected->begin(); it != selected->end(); ++it)
		if (isUsable( *it ))
			builders.push_back( (*it)->getObject() );

	const Bool shift = TheKeyboard != nullptr && TheKeyboard->isShift();
	Object *pick = nullptr;
	if (shift && s_shiftChainBuilder != INVALID_ID)
	{
		for (size_t i = 0; i < builders.size(); ++i)
			if (builders[i]->getID() == s_shiftChainBuilder)
				pick = builders[i];
	}
	if (pick == nullptr)
	{
		Int bestBusy = 0;
		Real bestDist = 0.0f;
		for (size_t i = 0; i < builders.size(); ++i)
		{
			Object *obj = builders[i];
			const Int busy = busyness( obj );
			const Real dx = obj->getPosition()->x - pos->x;
			const Real dy = obj->getPosition()->y - pos->y;
			const Real dist = dx * dx + dy * dy;
			if (pick == nullptr || busy < bestBusy || (busy == bestBusy && (dist < bestDist
				|| (dist == bestDist && obj->getID() < pick->getID()))))
			{
				pick = obj;
				bestBusy = busy;
				bestDist = dist;
			}
		}
	}
	if (pick == nullptr)
		return previewBuilder;
	s_shiftChainBuilder = shift ? pick->getID() : INVALID_ID;

	// the logic builds with the first unit of the selected group: send the selection with the pick first
	GameMessage *group = TheMessageStream->appendMessage( GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND );
	group->appendBooleanArgument( TRUE );
	group->appendObjectIDArgument( pick->getID() );
	for (DrawableListCIt it = selected->begin(); it != selected->end(); ++it)
	{
		const Object *obj = (*it)->getObject();
		if (obj != nullptr && obj != pick)
			group->appendObjectIDArgument( obj->getID() );
	}

	// forget old entries, remember this one
	const UnsignedInt now = timeGetTime();
	for (std::map<ObjectID, UnsignedInt>::iterator it = s_recentlyGiven.begin(); it != s_recentlyGiven.end(); )
	{
		if (now - it->second >= RECENT_MSEC)
			s_recentlyGiven.erase( it++ );
		else
			++it;
	}
	s_recentlyGiven[pick->getID()] = now;
	s_pickedBuilder = pick->getID();
	s_pickedFrame = TheGameClient ? TheGameClient->getFrame() : 0;
	return pick;
}

//-------------------------------------------------------------------------------------------------
ObjectID zh2PlacementBuilder()
{
	if (s_pickedBuilder == INVALID_ID || TheGameClient == nullptr || TheGameClient->getFrame() != s_pickedFrame)
		return INVALID_ID;
	return s_pickedBuilder;
}
