// ZH2: Shift+click order queue, the client side (see GameLogic/ZH2OrderQueue.h):
// - a message translator that marks orders given with Shift held as queued;
// - Shift keeps building placement going after a building is placed;
// - see-through ghost models where the local player's queued buildings will go.

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine
#include "GameLogic/ZH2OrderQueue.h"

#include <map>
#include <set>

#include "Common/GameUtility.h"
#include "Common/GlobalData.h"
#include "Common/Player.h"
#include "Common/Recorder.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Keyboard.h"
#include "GameClient/ZH2MultiBuilder.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/DozerAIUpdate.h"

namespace
{

Bool isBuildForBusyDozer(const GameMessage *msg);

class ZH2OrderQueueTranslator : public GameMessageTranslator
{
public:
	virtual GameMessageDisposition translateGameMessage(const GameMessage *constMsg) override
	{
		GameMessage *msg = const_cast<GameMessage *>(constMsg);
		if (!zh2IsQueueableOrder(msg->getType()))
			return KEEP_MESSAGE;
		const Bool shift = TheKeyboard && TheKeyboard->isShift();
		if (!shift && !isBuildForBusyDozer(msg))
			return KEEP_MESSAGE;
		if (!TheGameLogic || !TheGameLogic->isInGame() || (TheRecorder && TheRecorder->isPlaybackMode()))
			return KEEP_MESSAGE;

		GameMessage *prev = msg->prev();
		if (prev && prev->getType() == GameMessage::MSG_ZH2_QUEUE_ORDER)
			return KEEP_MESSAGE;	// already marked
		if (prev)
		{
			TheMessageStream->insertMessage(GameMessage::MSG_ZH2_QUEUE_ORDER, prev);
			return KEEP_MESSAGE;
		}
		// First in the stream (nothing to insert after): send the marker and a copy at the end.
		TheMessageStream->appendMessage(GameMessage::MSG_ZH2_QUEUE_ORDER);
		GameMessage *copy = TheMessageStream->appendMessage(msg->getType());
		zh2CopyMessageArgs(msg, copy);
		return DESTROY_MESSAGE;
	}
};

// A building placed for a dozer that is already building: retail allowed no order there (the
// buttons were greyed), so it goes into the queue without Shift too.
Bool isBuildForBusyDozer(const GameMessage *msg)
{
	if (msg->getType() != GameMessage::MSG_DOZER_CONSTRUCT && msg->getType() != GameMessage::MSG_DOZER_CONSTRUCT_LINE)
		return FALSE;
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	if (!selected || selected->empty())
		return FALSE;
	Object *builder = selected->front()->getObject();	// the logic builds with the first selected (getSingleObjectFromSelection)
	if (zh2PlacementBuilder() != INVALID_ID)	// several builders: the one picked for this building goes first
		builder = TheGameLogic->findObjectByID(zh2PlacementBuilder());
	AIUpdateInterface *ai = builder ? builder->getAI() : nullptr;
	DozerAIInterface *dozer = ai ? ai->getDozerAIInterface() : nullptr;
	return dozer && dozer->isTaskPending(DOZER_TASK_BUILD);
}

// Ghosts of queued buildings: (builder, order serial) -> drawable.
typedef std::pair<ObjectID, UnsignedInt> GhostKey;
std::map<GhostKey, DrawableID> s_ghosts;

const Real GHOST_OPACITY = 0.45f;

Drawable *findGhost(DrawableID id, const ThingTemplate *what)
{
	Drawable *draw = TheGameClient->findDrawableByID(id);
	// Only ours: a drawable without an object, of the right building.
	if (draw && draw->getObject() == nullptr && draw->getTemplate() == what)
		return draw;
	return nullptr;
}

}	// namespace

// ------------------------------------------------------------------------------------------------
GameMessageTranslator *zh2NewOrderQueueTranslator()
{
	return MSGNEW("GameClientSubsystem") ZH2OrderQueueTranslator;
}

// ------------------------------------------------------------------------------------------------
void zh2KeepPlacingAfterQueuedBuild(const ThingTemplate *build, Object *builder, Real angle)
{
	if (!build || !builder || !TheKeyboard || !TheKeyboard->isShift())
		return;
	Drawable *draw = builder->getDrawable();
	if (draw)
	{
		TheInGameUI->placeBuildAvailable(build, draw);
		TheInGameUI->zh2SetPlacementAngle(angle);	// keep the rotation the player gave the last one
	}
}

// ------------------------------------------------------------------------------------------------
Bool zh2PlacementWillQueue(const Object *builder)
{
	if (!builder || !TheGameLogic || !TheGameLogic->isInGame() || (TheRecorder && TheRecorder->isPlaybackMode()))
		return FALSE;
	if (TheKeyboard && TheKeyboard->isShift())
		return TRUE;
	AIUpdateInterface *ai = const_cast<Object *>(builder)->getAI();
	DozerAIInterface *dozer = ai ? ai->getDozerAIInterface() : nullptr;
	return dozer && dozer->isTaskPending(DOZER_TASK_BUILD);
}

// ------------------------------------------------------------------------------------------------
Bool zh2QueuedBuildInTheWay(const Coord3D *pos, const ThingTemplate *what, Real angle, const Object *builder)
{
	if (!pos || !what || !builder || !builder->getControllingPlayer())
		return FALSE;
	std::vector<ZH2QueuedBuild> builds;
	zh2GetQueuedBuilds(builder->getControllingPlayer(), builds);
	for (size_t i = 0; i < builds.size(); ++i)
	{
		const ZH2QueuedBuild &b = builds[i];
		Coord3D other = b.pos;
		other.z = pos->z;
		if (ThePartitionManager->geomCollidesWithGeom(pos, what->getTemplateGeometryInfo(), angle,
				&other, b.what->getTemplateGeometryInfo(), b.angle))
			return TRUE;
	}
	return FALSE;
}

// ------------------------------------------------------------------------------------------------
Bool zh2BusyDozerQueuesBuilds()
{
	return TRUE;
}

// ------------------------------------------------------------------------------------------------
Bool zh2OrderQueueWantsCommandOnOwnUnit()
{
	// Shift is also "prefer selection" (Shift+click adds to the selection). With the alternate mouse
	// setup the left button selects and the right button orders, so a Shift+right-click on an own unit
	// (a transport to fill, a building to repair) is a queued order, not a selection.
	return TheGlobalData->m_useAlternateMouse;
}

// ------------------------------------------------------------------------------------------------
void zh2UpdateQueuedBuildGhosts()
{
	if (!TheGameLogic || !TheGameLogic->isInGame() || !TheGameClient)
	{
		s_ghosts.clear();	// the drawables went with the game
		return;
	}

	std::vector<ZH2QueuedBuild> builds;
	zh2GetQueuedBuilds(rts::getObservedOrLocalPlayer_Safe(), builds);

	std::set<GhostKey> wanted;
	for (size_t i = 0; i < builds.size(); ++i)
	{
		const ZH2QueuedBuild &b = builds[i];
		const GhostKey key(b.builder, b.serial);
		wanted.insert(key);

		std::map<GhostKey, DrawableID>::iterator it = s_ghosts.find(key);
		if (it != s_ghosts.end() && findGhost(it->second, b.what))
			continue;

		Drawable *draw = TheThingFactory->newDrawable(b.what, DRAWABLE_STATUS_NO_STATE_PARTICLES);
		if (!draw)
			continue;
		Coord3D pos = b.pos;
		pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
		draw->setPosition(&pos);
		draw->setOrientation(b.angle);
		draw->setDrawableOpacity(GHOST_OPACITY);
		const Object *builder = TheGameLogic->findObjectByID(b.builder);
		if (builder && builder->getControllingPlayer())
		{
			const Player *owner = builder->getControllingPlayer();
			draw->setIndicatorColor(TheGlobalData->m_timeOfDay == TIME_OF_DAY_NIGHT ? owner->getPlayerNightColor() : owner->getPlayerColor());
		}
		s_ghosts[key] = draw->getID();
	}

	for (std::map<GhostKey, DrawableID>::iterator it = s_ghosts.begin(); it != s_ghosts.end(); )
	{
		if (wanted.count(it->first))
		{
			++it;
			continue;
		}
		Drawable *draw = TheGameClient->findDrawableByID(it->second);
		if (draw && draw->getObject() == nullptr)
			TheGameClient->destroyDrawable(draw);
		it = s_ghosts.erase(it);
	}
}
