// ZH2: Shift+click order queue, the logic side. See ZH2OrderQueue.h.

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine
#include "GameLogic/ZH2OrderQueue.h"

#include <deque>
#include <map>
#include <set>

#include "Common/ActionManager.h"
#include "Common/BuildAssistant.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "GameClient/InGameUI.h"
#include "GameLogic/AI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/DozerAIUpdate.h"

namespace
{

struct StoredArg
{
	GameMessageArgumentDataType type;
	GameMessageArgumentType value;
};

struct QueuedOrder
{
	UnsignedInt serial = 0;
	GameMessage::Type type = GameMessage::MSG_INVALID;
	Int playerIndex = 0;
	Bool claim = FALSE;		///< enter a vehicle that had no driver when ordered: one unit claims it
	std::vector<StoredArg> args;

	const GameMessageArgumentType *arg(size_t i) const { return i < args.size() ? &args[i].value : nullptr; }
};

enum BuildPhase
{
	BUILD_NONE,
	BUILD_WALKING,		///< walking to the site of a queued building
	BUILD_NO_MONEY,		///< at the site, waiting until the player can pay for it
	BUILD_BLOCKED			///< at the site, something is in the way: try again for a while
};

struct UnitQueue
{
	std::deque<QueuedOrder> pending;
	Bool hasCurrent = FALSE;
	QueuedOrder current;
	UnsignedInt startFrame = 0;
	BuildPhase buildPhase = BUILD_NONE;
	UnsignedInt nextBuildTry = 0;
	Bool toldNoMoney = FALSE;
	UnsignedInt blockedSince = 0;		///< BUILD_BLOCKED: since when
	// Patrol (P): attack-moves to these points in a round, for ever. Orders in pending go first.
	std::vector<QueuedOrder> patrol;
	size_t patrolNext = 0;
	UnsignedInt patrolNotBefore = 0;	///< a point it can't get to doesn't make it turn every frame
};

// Ordered by ObjectID: the same order on every machine.
std::map<ObjectID, UnitQueue> s_queues;
std::set<ObjectID> s_hijackedVehicles;			///< driven by a hijacker: keep the queue when it dies
std::map<ObjectID, UnitQueue> s_wreckQueues;	///< queues of hijacked vehicles that died, by vehicle
Bool s_queueNext[MAX_PLAYER_COUNT];
Bool s_patrolNext[MAX_PLAYER_COUNT];
UnsignedInt s_nextSerial = 1;

// A unit that has just been given an order is not "done" for this many frames, so an order that
// only takes effect a frame later is not mistaken for one that finished at once.
const UnsignedInt MIN_ORDER_FRAMES = 3;

// Patrol points closer than this to the start make no patrol (a plain attack-move).
const Real MIN_PATROL_DISTANCE = 30.0f;
// A patrol leg lasts at least this long before the next one starts.
const UnsignedInt MIN_PATROL_LEG_FRAMES = LOGICFRAMES_PER_SECOND;
// A queued building whose site is taken when the builder gets there (a unit passing, a worker
// docking) is tried again for this long before it is given up.
const UnsignedInt MAX_BUILD_BLOCKED_FRAMES = 10 * LOGICFRAMES_PER_SECOND;
const UnsignedInt MAX_OWN_BUSY_FRAMES = 120 * LOGICFRAMES_PER_SECOND;	///< own busy units in the way: they finish

// Dozers repairing because their player told them to (unit -> frame of the order). A dozer that has
// stood idle a while repairs damaged buildings nearby on its own; that is no order, and the queue
// does not wait for it (it could go on for ever under fire).
std::map<ObjectID, UnsignedInt> s_playerRepairs;

void notePlayerOrder(ObjectID id, GameMessage::Type type, UnsignedInt now)
{
	if (type == GameMessage::MSG_DO_REPAIR || type == GameMessage::MSG_RESUME_CONSTRUCTION)
		s_playerRepairs[id] = now;
	else
		s_playerRepairs.erase(id);
}

void prunePlayerRepairs(UnsignedInt now)
{
	for (std::map<ObjectID, UnsignedInt>::iterator it = s_playerRepairs.begin(); it != s_playerRepairs.end(); )
	{
		if (now < it->second + MIN_ORDER_FRAMES)
		{
			++it;
			continue;
		}
		Object *obj = TheGameLogic->findObjectByID(it->first);
		AIUpdateInterface *ai = obj ? obj->getAI() : nullptr;
		DozerAIInterface *dozer = ai ? ai->getDozerAIInterface() : nullptr;
		if (!dozer || (dozer->getCurrentTask() != DOZER_TASK_REPAIR && !dozer->isTaskPending(DOZER_TASK_REPAIR)))
			it = s_playerRepairs.erase(it);
		else
			++it;
	}
}

// Orders that can be queued.
Bool isQueueableOrder(GameMessage::Type t)
{
	switch (t)
	{
		case GameMessage::MSG_DO_MOVETO:
		case GameMessage::MSG_DO_ATTACKMOVETO:
		case GameMessage::MSG_DO_FORCEMOVETO:
		case GameMessage::MSG_DO_SALVAGE:
		case GameMessage::MSG_DO_GUARD_POSITION:
		case GameMessage::MSG_DO_GUARD_OBJECT:
		case GameMessage::MSG_ENTER:
		case GameMessage::MSG_GET_REPAIRED:
		case GameMessage::MSG_DOCK:
		case GameMessage::MSG_GET_HEALED:
		case GameMessage::MSG_DO_REPAIR:
		case GameMessage::MSG_RESUME_CONSTRUCTION:
		case GameMessage::MSG_DO_ATTACK_OBJECT:
		case GameMessage::MSG_DO_FORCE_ATTACK_OBJECT:
		case GameMessage::MSG_DO_FORCE_ATTACK_GROUND:
		case GameMessage::MSG_DO_WEAPON_AT_LOCATION:
		case GameMessage::MSG_DO_WEAPON_AT_OBJECT:
		case GameMessage::MSG_DOZER_CONSTRUCT:
		case GameMessage::MSG_DOZER_CONSTRUCT_LINE:
		case GameMessage::MSG_DO_SPECIAL_POWER_AT_LOCATION:
		case GameMessage::MSG_DO_SPECIAL_POWER_AT_OBJECT:
			return TRUE;
		default:
			return FALSE;
	}
}

// Other orders to units: given without Shift they replace the queue, like any unqueued order.
Bool isOtherUnitOrder(GameMessage::Type t)
{
	switch (t)
	{
		case GameMessage::MSG_ADD_WAYPOINT:
		case GameMessage::MSG_DO_STOP:
		case GameMessage::MSG_DO_SCATTER:
		case GameMessage::MSG_EXIT:
		case GameMessage::MSG_EVACUATE:
		case GameMessage::MSG_INTERNET_HACK:
		case GameMessage::MSG_COMBATDROP_AT_OBJECT:
		case GameMessage::MSG_COMBATDROP_AT_LOCATION:
		case GameMessage::MSG_DO_SPECIAL_POWER:
		case GameMessage::MSG_SELL:
			return TRUE;
		default:
			return FALSE;
	}
}

Bool isBuildOrder(GameMessage::Type t)
{
	return t == GameMessage::MSG_DOZER_CONSTRUCT || t == GameMessage::MSG_DOZER_CONSTRUCT_LINE;
}

// Special powers can name the unit that uses them ("source"); then the selection doesn't matter.
ObjectID explicitSource(const GameMessage *msg)
{
	switch (msg->getType())
	{
		case GameMessage::MSG_DO_SPECIAL_POWER_AT_LOCATION:
			// id, location, [angle], object in way, options, source
			return msg->getArgumentCount() >= 6 ? msg->getArgument(5)->objectID
				: (msg->getArgumentCount() >= 5 ? msg->getArgument(4)->objectID : INVALID_ID);
		case GameMessage::MSG_DO_SPECIAL_POWER_AT_OBJECT:
			return msg->getArgumentCount() >= 4 ? msg->getArgument(3)->objectID : INVALID_ID;
		default:
			return INVALID_ID;
	}
}

// Units whose queue an order goes to: mobile, AI-driven, owned by the player.
Bool canHaveQueue(const Object *obj, const Player *player)
{
	return obj && !obj->isEffectivelyDead() && obj->getAI() != nullptr
		&& !obj->isKindOf(KINDOF_STRUCTURE) && !obj->isKindOf(KINDOF_IMMOBILE)
		&& obj->getControllingPlayer() == player;
}

void collectUnits(GameMessage *msg, Player *player, AIGroupPtr &group, std::vector<Object *> &out)
{
	const ObjectID source = explicitSource(msg);
	if (source != INVALID_ID)
	{
		Object *obj = TheGameLogic->findObjectByID(source);
		if (canHaveQueue(obj, player))
			out.push_back(obj);
		return;
	}
	if (!group)
		return;
	const VecObjectID &ids = group->getAllIDs();
	for (VecObjectID::const_iterator it = ids.begin(); it != ids.end(); ++it)
	{
		Object *obj = TheGameLogic->findObjectByID(*it);
		if (!canHaveQueue(obj, player))
			continue;
		if (isBuildOrder(msg->getType()))
		{
			// One builder: the first selected, like the unqueued order (getSingleObjectFromSelection).
			if (obj->getAI()->getDozerAIInterface() != nullptr)
				out.push_back(obj);
			return;
		}
		out.push_back(obj);
	}
}

void clearQueue(ObjectID id)
{
	s_queues.erase(id);
}

QueuedOrder storeOrder(const GameMessage *msg, UnsignedInt serial)
{
	QueuedOrder o;
	o.serial = serial;
	o.type = msg->getType();
	o.playerIndex = msg->getPlayerIndex();
	for (Int i = 0; i < msg->getArgumentCount(); ++i)
	{
		StoredArg a;
		a.type = msg->getArgumentDataType(i);
		a.value = *msg->getArgument(i);
		o.args.push_back(a);
	}
	return o;
}

void appendArg(GameMessage *msg, GameMessageArgumentDataType type, const GameMessageArgumentType &v)
{
		switch (type)
		{
			case ARGUMENTDATATYPE_INTEGER:			msg->appendIntegerArgument(v.integer); break;
			case ARGUMENTDATATYPE_REAL:					msg->appendRealArgument(v.real); break;
			case ARGUMENTDATATYPE_BOOLEAN:			msg->appendBooleanArgument(v.boolean); break;
			case ARGUMENTDATATYPE_OBJECTID:			msg->appendObjectIDArgument(v.objectID); break;
			case ARGUMENTDATATYPE_DRAWABLEID:		msg->appendDrawableIDArgument(v.drawableID); break;
			case ARGUMENTDATATYPE_TEAMID:				msg->appendTeamIDArgument(v.teamID); break;
			case ARGUMENTDATATYPE_LOCATION:			msg->appendLocationArgument(v.location); break;
			case ARGUMENTDATATYPE_PIXEL:				msg->appendPixelArgument(v.pixel); break;
			case ARGUMENTDATATYPE_PIXELREGION:	msg->appendPixelRegionArgument(v.pixelRegion); break;
			case ARGUMENTDATATYPE_TIMESTAMP:		msg->appendTimestampArgument(v.timestamp); break;
			case ARGUMENTDATATYPE_WIDECHAR:			msg->appendWideCharArgument(v.wChar); break;
			default: break;
		}
}

GameMessage *makeMessage(const QueuedOrder &o)
{
	GameMessage *msg = newInstance(GameMessage)(o.type);
	msg->friend_setPlayerIndex(o.playerIndex);
	for (size_t i = 0; i < o.args.size(); ++i)
		appendArg(msg, o.args[i].type, o.args[i].value);
	return msg;
}

Bool isLocalPlayerIndex(Int index)
{
	const Player *local = ThePlayerList ? ThePlayerList->getLocalPlayer() : nullptr;
	return local && local->getPlayerIndex() == index;
}

// Is the unit done with what it was doing (its queued order, or whatever it did before)?
Bool isUnitFree(Object *obj, const UnitQueue &q, UnsignedInt now)
{
	if (q.hasCurrent && now < q.startFrame + MIN_ORDER_FRAMES)
		return FALSE;
	AIUpdateInterface *ai = obj->getAI();
	if (!ai)
		return FALSE;
	if (obj->testStatus(OBJECT_STATUS_IS_USING_ABILITY) || obj->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION) || obj->isDisabled())
		return FALSE;
	DozerAIInterface *dozer = ai->getDozerAIInterface();
	if (dozer && (dozer->getCurrentTask() != DOZER_TASK_INVALID || dozer->isAnyTaskPending()))
	{
		// Its own repair of a building nearby gives way; tasks the player gave it do not.
		const Bool ownRepair = dozer->getCurrentTask() == DOZER_TASK_REPAIR
			&& !dozer->isTaskPending(DOZER_TASK_BUILD)
			&& s_playerRepairs.find(obj->getID()) == s_playerRepairs.end();
		return ownRepair;
	}
	if (ai->isIdle())
		return TRUE;
	// Busy with something it picked itself (shooting what came close, moving aside): no player
	// order under way, so the queue goes on.
	return ai->getLastCommandSource() == CMD_FROM_AI;
}

// The object an order goes to, if any.
ObjectID orderTargetObject(const QueuedOrder &o)
{
	switch (o.type)
	{
		case GameMessage::MSG_ENTER:
			return o.arg(1) ? o.arg(1)->objectID : INVALID_ID;
		case GameMessage::MSG_DO_GUARD_OBJECT:
		case GameMessage::MSG_GET_REPAIRED:
		case GameMessage::MSG_DOCK:
		case GameMessage::MSG_GET_HEALED:
		case GameMessage::MSG_DO_REPAIR:
		case GameMessage::MSG_RESUME_CONSTRUCTION:
		case GameMessage::MSG_DO_ATTACK_OBJECT:
		case GameMessage::MSG_DO_FORCE_ATTACK_OBJECT:
			return o.arg(0) ? o.arg(0)->objectID : INVALID_ID;
		case GameMessage::MSG_DO_WEAPON_AT_OBJECT:
		case GameMessage::MSG_DO_SPECIAL_POWER_AT_OBJECT:
			return o.arg(1) ? o.arg(1)->objectID : INVALID_ID;
		default:
			return INVALID_ID;
	}
}

// Where an order leads, for the queue lines.
Bool orderPoint(const QueuedOrder &o, ZH2QueuedPoint &p)
{
	const ObjectID target = orderTargetObject(o);
	if (target != INVALID_ID)
	{
		const Object *obj = TheGameLogic->findObjectByID(target);
		if (!obj)
			return FALSE;
		p.pos = *obj->getPosition();
		const Bool attack = o.type == GameMessage::MSG_DO_ATTACK_OBJECT || o.type == GameMessage::MSG_DO_FORCE_ATTACK_OBJECT
			|| o.type == GameMessage::MSG_DO_WEAPON_AT_OBJECT;
		p.kind = attack ? ZH2QP_ATTACK : ZH2QP_OTHER;
		return TRUE;
	}
	switch (o.type)
	{
		case GameMessage::MSG_DO_MOVETO:
		case GameMessage::MSG_DO_FORCEMOVETO:
		case GameMessage::MSG_DO_SALVAGE:
			p.kind = ZH2QP_MOVE;
			break;
		case GameMessage::MSG_DO_ATTACKMOVETO:
		case GameMessage::MSG_DO_FORCE_ATTACK_GROUND:
			p.kind = ZH2QP_ATTACK;
			break;
		case GameMessage::MSG_DO_GUARD_POSITION:
			p.kind = ZH2QP_OTHER;
			break;
		case GameMessage::MSG_DO_WEAPON_AT_LOCATION:
			if (!o.arg(1)) return FALSE;
			p.pos = o.arg(1)->location;
			p.kind = ZH2QP_ATTACK;
			return TRUE;
		case GameMessage::MSG_DOZER_CONSTRUCT:
		case GameMessage::MSG_DOZER_CONSTRUCT_LINE:
		case GameMessage::MSG_DO_SPECIAL_POWER_AT_LOCATION:
			if (!o.arg(1)) return FALSE;
			p.pos = o.arg(1)->location;
			p.kind = isBuildOrder(o.type) ? ZH2QP_BUILD : ZH2QP_OTHER;
			return TRUE;
		default:
			return FALSE;
	}
	if (!o.arg(0))
		return FALSE;
	p.pos = o.arg(0)->location;
	return TRUE;
}

// Free transport/garrison slots of a container, minus the units already sent to it by queues.
Int freeSlots(Object *container, ObjectID ignoreUnit)
{
	ContainModuleInterface *contain = container->getContain();
	if (!contain)
		return 0;
	const Int max = contain->getContainMax();
	if (max < 0)
		return 1 << 20;	// "don't care": no limit
	Int used = (Int)contain->getContainCount() + contain->getExtraSlotsInUse();
	for (std::map<ObjectID, UnitQueue>::const_iterator it = s_queues.begin(); it != s_queues.end(); ++it)
	{
		if (it->first == ignoreUnit || !it->second.hasCurrent || it->second.current.type != GameMessage::MSG_ENTER)
			continue;
		if (orderTargetObject(it->second.current) != container->getID())
			continue;
		const Object *unit = TheGameLogic->findObjectByID(it->first);
		if (unit && unit->getContainedBy() == nullptr)
			used += unit->getTransportSlotCount();
	}
	return max - used;
}

// A queued enter order that this unit can't use (target gone, wrong kind, or full with the units
// already on their way): skip it and go on with the next order.
// Vehicles to take over (driverless ones, and enemy ones for a hijacker): one unit claims each.
// Once it is taken, or a unit is on its way to it, the others go on to the next vehicle in their
// queue instead of filling its seats.
Bool shouldSkipEnter(Object *unit, const QueuedOrder &o)
{
	Object *target = TheGameLogic->findObjectByID(orderTargetObject(o));
	if (!target || target->isEffectivelyDead())
		return TRUE;
	if (o.claim)
	{
		const Bool driverless = target->isDisabledByType(DISABLED_UNMANNED);
		const Bool hijack = !driverless && unit->getRelationship(target) == ENEMIES
			&& TheActionManager->canHijackVehicle(unit, target, CMD_FROM_PLAYER);
		if (!driverless && !hijack)
			return TRUE;	// taken already (or this unit can't take it)
		for (std::map<ObjectID, UnitQueue>::const_iterator it = s_queues.begin(); it != s_queues.end(); ++it)
		{
			if (it->first != unit->getID() && it->second.hasCurrent && it->second.current.type == GameMessage::MSG_ENTER
				&& orderTargetObject(it->second.current) == target->getID())
				return TRUE;	// another unit is on its way to claim it
		}
		return FALSE;
	}
	ContainModuleInterface *contain = target->getContain();
	if (!contain)
		return FALSE;	// not a container (e.g. a building to capture): let the order decide
	if (!contain->isValidContainerFor(unit, FALSE))
		return TRUE;
	return freeSlots(target, unit->getID()) < unit->getTransportSlotCount();
}

void runOrder(const QueuedOrder &o, const std::vector<Object *> &units);

Bool s_runningQueuedBuild = FALSE;

// Queued building: walk to the site first; the construction site is made when the builder gets there.
void updateBuild(Object *obj, UnitQueue &q, UnsignedInt now)
{
	const QueuedOrder &o = q.current;
	const ThingTemplate *what = o.arg(0) ? TheThingFactory->findByTemplateID(o.arg(0)->integer) : nullptr;
	if (!what || !o.arg(1) || !o.arg(2))
	{
		q.hasCurrent = FALSE;
		q.buildPhase = BUILD_NONE;
		return;
	}
	const Coord3D site = o.arg(1)->location;
	const Real angle = o.arg(2)->real;
	AIUpdateInterface *ai = obj->getAI();

	if (q.buildPhase == BUILD_WALKING)
	{
		Coord3D d = *obj->getPosition();
		d.sub(site);
		d.z = 0;
		const Real reach = what->getTemplateGeometryInfo().getBoundingCircleRadius() + 40.0f;
		const Bool arrived = d.length() <= reach;
		if (!arrived && !(now >= q.startFrame + MIN_ORDER_FRAMES && ai->isIdle()))
			return;	// still on the way (an idle builder that hasn't arrived tries from where it is)
	}
	else if ((q.buildPhase == BUILD_NO_MONEY || q.buildPhase == BUILD_BLOCKED) && now < q.nextBuildTry)
	{
		return;
	}

	Player *player = obj->getControllingPlayer();
	const Bool local = isLocalPlayerIndex(o.playerIndex);
	// The same rules as when the building was placed (PlaceEventTranslator), so a site accepted then
	// is built now unless something new is in the way. Not the terrain: it passed then, and only our
	// own construction can have changed it since (a neighbouring building flattens the ground under
	// it, which can leave a tightly placed site "not flat enough").
	const UnsignedInt options = BuildAssistant::NO_OBJECT_OVERLAP |
		BuildAssistant::IGNORE_STEALTHED | BuildAssistant::FAIL_STEALTHED_WITHOUT_FEEDBACK;
	LegalBuildCode lbc = TheBuildAssistant->isLocationLegalToBuild(&site, what, angle,
		options | BuildAssistant::ZH2_QUEUED_PLACEMENT, obj, player);
	// Placement ignored our own units that can move; a busy one (a builder working next door) can't
	// be moved off the site yet, so wait for it as long as it takes.
	Bool ownUnitBusy = FALSE;
	if (lbc == LBC_OK)
	{
		const LegalBuildCode strict = TheBuildAssistant->isLocationLegalToBuild(&site, what, angle, options, obj, player);
		if (strict == LBC_OBJECTS_IN_THE_WAY || strict == LBC_GENERIC_FAILURE)
		{
			lbc = strict;
			ownUnitBusy = TRUE;
		}
	}
	if ((lbc == LBC_OBJECTS_IN_THE_WAY || lbc == LBC_GENERIC_FAILURE)
		&& (q.buildPhase != BUILD_BLOCKED || now < q.blockedSince + MAX_BUILD_BLOCKED_FRAMES
			|| (ownUnitBusy && now < q.blockedSince + MAX_OWN_BUSY_FRAMES)))
	{
		// Something is in the way (often a unit of ours that is busy): wait for it to go.
		if (q.buildPhase != BUILD_BLOCKED)
			q.blockedSince = now;
		q.buildPhase = BUILD_BLOCKED;
		q.nextBuildTry = now + LOGICFRAMES_PER_SECOND / 2;
		return;
	}
	if (lbc != LBC_OK)
	{
		if (local)
			TheInGameUI->message("GUI:ZH2QueuedBuildBlocked");
		q.hasCurrent = FALSE;
		q.buildPhase = BUILD_NONE;
		return;
	}
	const CanMakeType cmt = TheBuildAssistant->canMakeUnit(obj, what);
	if (cmt == CANMAKE_NO_MONEY)
	{
		// Wait at the site until the money is there.
		if (local && !q.toldNoMoney)
			TheInGameUI->message("GUI:ZH2QueuedBuildNoMoney");
		q.toldNoMoney = TRUE;
		q.buildPhase = BUILD_NO_MONEY;
		q.nextBuildTry = now + LOGICFRAMES_PER_SECOND / 2;
		return;
	}
	if (cmt != CANMAKE_OK)
	{
		if (local)
			TheInGameUI->message("GUI:ZH2QueuedBuildBlocked");
		q.hasCurrent = FALSE;
		q.buildPhase = BUILD_NONE;
		return;
	}

	q.buildPhase = BUILD_NONE;
	q.startFrame = now;
	std::vector<Object *> units(1, obj);
	s_runningQueuedBuild = TRUE;
	runOrder(o, units);
	s_runningQueuedBuild = FALSE;
}

// The middle of the units (in ObjectID order of the group, the same on every machine).
Coord3D unitsCenter(const std::vector<Object *> &units)
{
	Coord3D c;
	c.zero();
	for (size_t i = 0; i < units.size(); ++i)
		c.add(*units[i]->getPosition());
	c.scale(1.0f / (Real)units.size());
	return c;
}

Bool farEnough(const Coord3D &a, const Coord3D &b)
{
	Coord3D d = a;
	d.sub(b);
	d.z = 0;
	return d.length() >= MIN_PATROL_DISTANCE;
}

QueuedOrder patrolOrderAt(const QueuedOrder &like, const Coord3D &where, UnsignedInt serial)
{
	QueuedOrder o = like;
	o.serial = serial;
	o.args[0].value.location = where;
	return o;
}

// P + click: the units attack-move there now (the message runs as usual) and come back to where
// they were, and so on.
void startPatrol(const GameMessage *msg, const std::vector<Object *> &units)
{
	if (units.empty())
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	const QueuedOrder target = storeOrder(msg, s_nextSerial++);
	const Coord3D home = unitsCenter(units);
	if (!farEnough(home, target.args[0].value.location))
		return;
	const QueuedOrder back = patrolOrderAt(target, home, s_nextSerial++);
	for (size_t i = 0; i < units.size(); ++i)
	{
		UnitQueue &q = s_queues[units[i]->getID()];
		q.patrol.clear();
		q.patrol.push_back(back);
		q.patrol.push_back(target);
		q.patrolNext = 0;
		q.hasCurrent = TRUE;
		q.current = target;
		q.startFrame = now;
		q.patrolNotBefore = now + MIN_PATROL_LEG_FRAMES;
	}
}

// Where a unit will be when its queue so far is done: the last point of it, or where it is.
Coord3D queueEnd(const Object *obj, const UnitQueue *q, UnsignedInt *serialOut)
{
	*serialOut = 0;
	ZH2QueuedPoint p;
	if (q)
	{
		for (size_t i = q->pending.size(); i > 0; --i)
			if (orderPoint(q->pending[i - 1], p))
			{
				*serialOut = q->pending[i - 1].serial;
				return p.pos;
			}
		if (q->hasCurrent && orderPoint(q->current, p))
		{
			*serialOut = q->current.serial;
			return p.pos;
		}
	}
	return *obj->getPosition();
}

// P + Shift+click: one more point in the round. Units that don't patrol yet start a patrol from
// where their queue ends, once the queue is done.
void addPatrolPoint(const GameMessage *msg, const std::vector<Object *> &units)
{
	const QueuedOrder target = storeOrder(msg, s_nextSerial++);
	const Coord3D center = unitsCenter(units);
	UnsignedInt centerSerial = 0;
	std::map<UnsignedInt, UnsignedInt> startSerials;	// the order a start comes from -> serial of the way back
	for (size_t i = 0; i < units.size(); ++i)
	{
		UnitQueue &q = s_queues[units[i]->getID()];
		if (!q.patrol.empty())
		{
			q.patrol.push_back(target);
			continue;
		}
		UnsignedInt from = 0;
		Coord3D start = queueEnd(units[i], &q, &from);
		UnsignedInt serial;
		if (from == 0)
		{
			start = center;	// idle: together, from the middle of the group
			if (centerSerial == 0)
				centerSerial = s_nextSerial++;
			serial = centerSerial;
		}
		else
		{
			std::map<UnsignedInt, UnsignedInt>::iterator it = startSerials.find(from);
			if (it == startSerials.end())
				it = startSerials.insert(std::make_pair(from, s_nextSerial++)).first;
			serial = it->second;
		}
		if (!farEnough(start, target.args[0].value.location))
		{
			q.pending.push_back(target);	// too close for a round: a plain attack-move
			continue;
		}
		q.patrol.push_back(patrolOrderAt(target, start, serial));
		q.patrol.push_back(target);
		q.patrolNext = 1;
	}
}

// Runs a stored order for the given units only, through the normal handler.
void runOrder(const QueuedOrder &o, const std::vector<Object *> &units)
{
	AIGroupPtr group = TheAI->createGroup();
	for (size_t i = 0; i < units.size(); ++i)
		group->add(units[i]);
	GameMessage *msg = makeMessage(o);
	ZH2OrderQueueDispatch::run(msg, group);
	deleteInstance(msg);
#if RETAIL_COMPATIBLE_AIGROUP
	TheAI->destroyGroup(group);
#else
	group->removeAll();
#endif
}

}	// namespace

// ------------------------------------------------------------------------------------------------
Bool zh2IsQueueableOrder(GameMessage::Type type)
{
	return isQueueableOrder(type);
}

void zh2CopyMessageArgs(const GameMessage *from, GameMessage *to)
{
	for (Int i = 0; i < from->getArgumentCount(); ++i)
		appendArg(to, from->getArgumentDataType(i), *from->getArgument(i));
}

// ------------------------------------------------------------------------------------------------
void ZH2OrderQueueDispatch::run(GameMessage *msg, AIGroupPtr &group)
{
	GameLogic *gl = TheGameLogic;
	switch (msg->getType())
	{
		case GameMessage::MSG_DO_MOVETO:
		case GameMessage::MSG_DO_SALVAGE:						gl->onDoMoveto(msg, group); break;
		case GameMessage::MSG_DO_ATTACKMOVETO:			gl->onDoAttackmoveto(msg, group); break;
		case GameMessage::MSG_DO_FORCEMOVETO:				gl->onDoForcemoveto(msg, group); break;
		case GameMessage::MSG_DO_GUARD_POSITION:		gl->onDoGuardPosition(msg, group); break;
		case GameMessage::MSG_DO_GUARD_OBJECT:			gl->onDoGuardObject(msg, group); break;
		case GameMessage::MSG_ENTER:								gl->onEnter(msg, group); break;
		case GameMessage::MSG_GET_REPAIRED:					gl->onGetRepaired(msg, group); break;
		case GameMessage::MSG_DOCK:									gl->onDock(msg, group); break;
		case GameMessage::MSG_GET_HEALED:						gl->onGetHealed(msg, group); break;
		case GameMessage::MSG_DO_REPAIR:						gl->onDoRepair(msg, group); break;
		case GameMessage::MSG_RESUME_CONSTRUCTION:	gl->onResumeConstruction(msg, group); break;
		case GameMessage::MSG_DO_ATTACK_OBJECT:			gl->onDoAttackObject(msg, group); break;
		case GameMessage::MSG_DO_FORCE_ATTACK_OBJECT:	gl->onDoForceAttackObject(msg, group); break;
		case GameMessage::MSG_DO_FORCE_ATTACK_GROUND:	gl->onDoForceAttackGround(msg, group); break;
		case GameMessage::MSG_DO_WEAPON_AT_LOCATION:	gl->onDoWeaponAtLocation(msg, group); break;
		case GameMessage::MSG_DO_WEAPON_AT_OBJECT:	gl->onDoWeaponAtObject(msg, group); break;
		case GameMessage::MSG_DOZER_CONSTRUCT:
		case GameMessage::MSG_DOZER_CONSTRUCT_LINE:	gl->onDozerConstruct(msg, group); break;
		case GameMessage::MSG_DO_SPECIAL_POWER_AT_LOCATION:	gl->onDoSpecialPowerAtLocation(msg, group); break;
		case GameMessage::MSG_DO_SPECIAL_POWER_AT_OBJECT:		gl->onDoSpecialPowerAtObject(msg, group); break;
		default: break;
	}
}

// ------------------------------------------------------------------------------------------------
Bool zh2OrderQueueIntercept(GameMessage *msg, Player *player, AIGroupPtr &selectedGroup)
{
	const GameMessage::Type type = msg->getType();
	const Int index = player ? player->getPlayerIndex() : -1;
	if (index < 0 || index >= MAX_PLAYER_COUNT)
		return FALSE;

	if (type == GameMessage::MSG_ZH2_QUEUE_ORDER)
	{
		s_queueNext[index] = TRUE;
		return TRUE;
	}
	if (type == GameMessage::MSG_ZH2_PATROL)
	{
		s_patrolNext[index] = TRUE;
		return TRUE;
	}
	if (type == GameMessage::MSG_LOGIC_CRC || type == GameMessage::MSG_SET_REPLAY_CAMERA)
		return FALSE;

	// The markers count for the message right after them only.
	const Bool queued = s_queueNext[index];
	const Bool patrol = s_patrolNext[index] && type == GameMessage::MSG_DO_ATTACKMOVETO && msg->getArgumentCount() >= 1;
	s_queueNext[index] = FALSE;
	s_patrolNext[index] = FALSE;

	const Bool queueable = isQueueableOrder(type);
	if (!queueable && !isOtherUnitOrder(type))
		return FALSE;
	if (!TheGameLogic->isInGame())
		return FALSE;

	std::vector<Object *> units;
	collectUnits(msg, player, selectedGroup, units);

	if (!queued || !queueable)
	{
		// An order without Shift replaces whatever the units had queued.
		for (size_t i = 0; i < units.size(); ++i)
		{
			clearQueue(units[i]->getID());
			notePlayerOrder(units[i]->getID(), type, TheGameLogic->getFrame());
		}
		if (!queueable && selectedGroup)
		{
			// (STOP and friends: the units come from the selection even when collectUnits found none.)
			const VecObjectID &ids = selectedGroup->getAllIDs();
			for (VecObjectID::const_iterator it = ids.begin(); it != ids.end(); ++it)
			{
				clearQueue(*it);
				notePlayerOrder(*it, type, TheGameLogic->getFrame());
			}
		}
		if (patrol)
			startPatrol(msg, units);	// the attack-move runs now, the way back is queued
		return FALSE;
	}
	if (units.empty())
		return FALSE;	// nothing that can queue (a building's power, ...): do it now
	if (patrol)
	{
		addPatrolPoint(msg, units);
		return TRUE;
	}

	QueuedOrder order = storeOrder(msg, s_nextSerial++);
	if (type == GameMessage::MSG_ENTER)
	{
		const Object *target = TheGameLogic->findObjectByID(orderTargetObject(order));
		order.claim = target && (target->isDisabledByType(DISABLED_UNMANNED)
			|| (target->isKindOf(KINDOF_VEHICLE) && player && player->getRelationship(target->getTeam()) == ENEMIES));
	}
	for (size_t i = 0; i < units.size(); ++i)
		s_queues[units[i]->getID()].pending.push_back(order);
	return TRUE;
}

// ------------------------------------------------------------------------------------------------
void zh2UpdateOrderQueues()
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (!s_playerRepairs.empty())
		prunePlayerRepairs(now);
	if (s_queues.empty())
		return;

	// Orders to start this frame, by order: units that start the same order together get it as one
	// group (formation, group pathing), like an unqueued order.
	std::map<UnsignedInt, std::vector<Object *> > starts;
	std::map<UnsignedInt, const QueuedOrder *> startOrders;

	for (std::map<ObjectID, UnitQueue>::iterator it = s_queues.begin(); it != s_queues.end(); )
	{
		Object *obj = TheGameLogic->findObjectByID(it->first);
		UnitQueue &q = it->second;
		if ((!obj || obj->isEffectivelyDead()) && s_hijackedVehicles.count(it->first))
		{
			// The hijacker will want these orders when it gets out (zh2InheritOrderQueue).
			s_wreckQueues[it->first] = q;
			s_hijackedVehicles.erase(it->first);
			it = s_queues.erase(it);
			continue;
		}
		if (!obj || obj->isEffectivelyDead() || obj->getAI() == nullptr
			|| (q.hasCurrent && obj->getControllingPlayer() != ThePlayerList->getNthPlayer(q.current.playerIndex))
			|| (!q.hasCurrent && !q.pending.empty() && obj->getControllingPlayer() != ThePlayerList->getNthPlayer(q.pending.front().playerIndex))
			|| (!q.patrol.empty() && obj->getControllingPlayer() != ThePlayerList->getNthPlayer(q.patrol.front().playerIndex))
			|| obj->getContainedBy() != nullptr)	// got in (a transport, a building): the queue ends there
		{
			it = s_queues.erase(it);
			continue;
		}

		if (q.hasCurrent && isBuildOrder(q.current.type) && q.buildPhase != BUILD_NONE)
		{
			updateBuild(obj, q, now);
		}
		else if (isUnitFree(obj, q, now))
		{
			q.hasCurrent = FALSE;
			while (!q.pending.empty())
			{
				q.current = q.pending.front();
				q.pending.pop_front();
				if (q.current.type == GameMessage::MSG_ENTER && shouldSkipEnter(obj, q.current))
					continue;
				q.hasCurrent = TRUE;
				q.startFrame = now;
				q.toldNoMoney = FALSE;
				notePlayerOrder(obj->getID(), q.current.type, now);
				if (q.current.type == GameMessage::MSG_DOZER_CONSTRUCT)
				{
					// Walk there first; the site is placed on arrival (updateBuild).
					q.buildPhase = BUILD_WALKING;
					const Coord3D site = q.current.arg(1) ? q.current.arg(1)->location : *obj->getPosition();
					obj->getAI()->aiMoveToPosition(&site, CMD_FROM_PLAYER);
				}
				else
				{
					starts[q.current.serial].push_back(obj);
					startOrders[q.current.serial] = &q.current;
				}
				break;
			}
			if (!q.hasCurrent && !q.patrol.empty() && now >= q.patrolNotBefore)
			{
				// Patrol: the next point of the round.
				q.current = q.patrol[q.patrolNext];
				q.patrolNext = (q.patrolNext + 1) % q.patrol.size();
				q.hasCurrent = TRUE;
				q.startFrame = now;
				q.patrolNotBefore = now + MIN_PATROL_LEG_FRAMES;
				notePlayerOrder(obj->getID(), q.current.type, now);
				starts[q.current.serial].push_back(obj);
				startOrders[q.current.serial] = &q.current;
			}
		}

		if (!q.hasCurrent && q.pending.empty() && q.patrol.empty())
			it = s_queues.erase(it);
		else
			++it;
	}

	for (std::map<UnsignedInt, std::vector<Object *> >::iterator it = starts.begin(); it != starts.end(); ++it)
	{
		// Copy: running the order may change s_queues (an order without Shift clears queues).
		const QueuedOrder order = *startOrders[it->first];
		runOrder(order, it->second);
	}
}

// ------------------------------------------------------------------------------------------------
void zh2ResetOrderQueues()
{
	s_queues.clear();
	s_hijackedVehicles.clear();
	s_wreckQueues.clear();
	s_playerRepairs.clear();
	for (Int i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		s_queueNext[i] = FALSE;
		s_patrolNext[i] = FALSE;
	}
	s_nextSerial = 1;
}

// ------------------------------------------------------------------------------------------------
void zh2NoteHijackedVehicle(ObjectID vehicle)
{
	s_hijackedVehicles.insert(vehicle);
}

// ------------------------------------------------------------------------------------------------
Bool zh2InheritOrderQueue(Object *heir, ObjectID vehicle)
{
	s_hijackedVehicles.erase(vehicle);
	UnitQueue q;
	std::map<ObjectID, UnitQueue>::iterator it = s_queues.find(vehicle);
	if (it != s_queues.end())
	{
		q = it->second;
		s_queues.erase(it);
	}
	else
	{
		it = s_wreckQueues.find(vehicle);
		if (it == s_wreckQueues.end())
			return FALSE;
		q = it->second;
		s_wreckQueues.erase(it);
	}
	if (q.hasCurrent && !isBuildOrder(q.current.type))
		q.pending.push_front(q.current);
	q.hasCurrent = FALSE;
	q.buildPhase = BUILD_NONE;
	q.patrolNotBefore = 0;
	if (q.pending.empty() && q.patrol.empty())
		return FALSE;
	s_queues[heir->getID()] = q;
	return TRUE;
}

// ------------------------------------------------------------------------------------------------
void zh2GetOrderQueuePoints(const Object *obj, std::vector<ZH2QueuedPoint> &out)
{
	out.clear();
	if (!obj)
		return;
	std::map<ObjectID, UnitQueue>::const_iterator it = s_queues.find(obj->getID());
	if (it == s_queues.end())
		return;
	const UnitQueue &q = it->second;
	ZH2QueuedPoint p;
	if (q.hasCurrent)
	{
		if (orderPoint(q.current, p))
			out.push_back(p);
	}
	else
	{
		// Still on an order given before the queue: start the line where it is going.
		const AIUpdateInterface *ai = obj->getAI();
		if (ai && ai->isMoving())
		{
			const Coord3D *goal = ai->getGoalPosition();
			if (goal && goal->length() > 1.0f)
			{
				p.pos = *goal;
				p.kind = ZH2QP_MOVE;
				out.push_back(p);
			}
		}
	}
	for (size_t i = 0; i < q.pending.size(); ++i)
		if (orderPoint(q.pending[i], p))
			out.push_back(p);
	// The patrol round, from the next point on (it ends where the current leg goes: a loop).
	for (size_t i = 0; i < q.patrol.size(); ++i)
		if (orderPoint(q.patrol[(q.patrolNext + i) % q.patrol.size()], p))
		{
			p.kind = ZH2QP_PATROL;
			out.push_back(p);
		}
}

// ------------------------------------------------------------------------------------------------
void zh2GetQueuedBuilds(const Player *player, std::vector<ZH2QueuedBuild> &out)
{
	out.clear();
	if (!player)
		return;
	for (std::map<ObjectID, UnitQueue>::const_iterator it = s_queues.begin(); it != s_queues.end(); ++it)
	{
		const UnitQueue &q = it->second;
		const Object *obj = TheGameLogic->findObjectByID(it->first);
		if (!obj || obj->getControllingPlayer() != player)
			continue;
		for (size_t i = 0; i <= q.pending.size(); ++i)
		{
			const QueuedOrder *o;
			if (i == 0)
			{
				if (!q.hasCurrent || q.buildPhase == BUILD_NONE)
					continue;
				o = &q.current;
			}
			else
				o = &q.pending[i - 1];
			if (o->type != GameMessage::MSG_DOZER_CONSTRUCT || !o->arg(0) || !o->arg(1) || !o->arg(2))
				continue;
			ZH2QueuedBuild b;
			b.builder = it->first;
			b.serial = o->serial;
			b.what = TheThingFactory->findByTemplateID(o->arg(0)->integer);
			b.pos = o->arg(1)->location;
			b.angle = o->arg(2)->real;
			if (b.what)
				out.push_back(b);
		}
	}
}

// ------------------------------------------------------------------------------------------------
Bool zh2RunningQueuedBuild()
{
	return s_runningQueuedBuild;
}
