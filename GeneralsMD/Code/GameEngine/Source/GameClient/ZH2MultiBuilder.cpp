// FILE: ZH2MultiBuilder.cpp //////////////////////////////////////////////////////////////////////
// ZH2: build menu and building placement for several selected builders. See ZH2MultiBuilder.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2MultiBuilder.h"

#include <algorithm>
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
	/// Builders given buildings lately: the logic takes the orders a moment later (network), so until
	/// then they count with what they were given.
	struct RecentGive
	{
		UnsignedInt msec;	///< timeGetTime() of the last building given
		Int load;			///< its load counting the buildings given
	};
	std::map<ObjectID, RecentGive> s_recentlyGiven;
	const UnsignedInt RECENT_MSEC = 1500;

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

	/// The buildings this builder has to put up: the one under way and the queued ones.
	Int logicLoad( Object *obj, Coord3D *lastPoint )
	{
		AIUpdateInterface *ai = obj->getAI();
		DozerAIInterface *dozer = ai->getDozerAIInterface();
		*lastPoint = *obj->getPosition();
		Int load = 0;
		if (dozer->isTaskPending( DOZER_TASK_BUILD ) || dozer->getCurrentTask() == DOZER_TASK_BUILD)
			++load;
		std::vector<ZH2QueuedPoint> queue;
		zh2GetOrderQueuePoints( obj, queue );
		for (size_t i = 0; i < queue.size(); ++i)
		{
			if (queue[i].kind == ZH2QP_BUILD)
				++load;
			*lastPoint = queue[i].pos;	// where it will be when it gets to a new building
		}
		return load;
	}

	Int load( Object *obj, Coord3D *lastPoint )
	{
		const Int fromLogic = logicLoad( obj, lastPoint );
		std::map<ObjectID, RecentGive>::const_iterator it = s_recentlyGiven.find( obj->getID() );
		if (it != s_recentlyGiven.end() && timeGetTime() - it->second.msec < RECENT_MSEC)
			return std::max( fromLogic, it->second.load );
		return fromLogic;
	}

	/// 0 idle, 1 GLA worker on a supply run, 2 has something else to do
	Int busyness( Object *obj )
	{
		AIUpdateInterface *ai = obj->getAI();
		if (!ai->isIdle())
		{
			const WorkerAIInterface *worker = ai->getWorkerAIInterface();
			return (worker && worker->zh2IsFerryingSupplies()) ? 1 : 2;
		}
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
		return previewBuilder;
	}

	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	std::vector<Object *> builders;
	for (DrawableListCIt it = selected->begin(); it != selected->end(); ++it)
		if (isUsable( *it ))
			builders.push_back( (*it)->getObject() );

	// Only builders near the site take it (2026-12-12, user: a far idle worker in the selection, e.g.
	// one sabotaging across the map, ran back to build): those whose free point (where they will be
	// when free) is at most ZH2_BUILDER_REACH farther than the nearest builder's. Among them, each
	// building goes to the builder with the fewest buildings to put up (with Shift too, so a
	// Shift-placed grid is shared out), then an idle one before a GLA worker on a supply run before a
	// busy one, then the nearest to where it will be when it is free.
	const Real ZH2_BUILDER_REACH = 300.0f;
	std::vector<Real> dists( builders.size() );
	Real nearest = -1.0f;
	for (size_t i = 0; i < builders.size(); ++i)
	{
		Coord3D from;
		load( builders[i], &from );
		const Real dx = from.x - pos->x;
		const Real dy = from.y - pos->y;
		dists[i] = sqrtf( dx * dx + dy * dy );
		if (nearest < 0.0f || dists[i] < nearest)
			nearest = dists[i];
	}
	Object *pick = nullptr;
	Int bestLoad = 0;
	Int bestBusy = 0;
	Real bestDist = 0.0f;
	for (size_t i = 0; i < builders.size(); ++i)
	{
		if (dists[i] > nearest + ZH2_BUILDER_REACH)
			continue;
		Object *obj = builders[i];
		Coord3D from;
		const Int l = load( obj, &from );
		const Int busy = busyness( obj );
		const Real dx = from.x - pos->x;
		const Real dy = from.y - pos->y;
		const Real dist = dx * dx + dy * dy;
		if (pick == nullptr || l < bestLoad || (l == bestLoad && (busy < bestBusy || (busy == bestBusy && (dist < bestDist
			|| (dist == bestDist && obj->getID() < pick->getID()))))))
		{
			pick = obj;
			bestLoad = l;
			bestBusy = busy;
			bestDist = dist;
		}
	}
	if (pick == nullptr)
		return previewBuilder;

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
	for (std::map<ObjectID, RecentGive>::iterator it = s_recentlyGiven.begin(); it != s_recentlyGiven.end(); )
	{
		if (now - it->second.msec >= RECENT_MSEC)
			s_recentlyGiven.erase( it++ );
		else
			++it;
	}
	RecentGive given;
	given.msec = now;
	given.load = bestLoad + 1;
	s_recentlyGiven[pick->getID()] = given;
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
