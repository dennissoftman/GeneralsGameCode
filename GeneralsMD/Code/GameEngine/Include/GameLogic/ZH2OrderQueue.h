// ZH2: Shift+click order queue (StarCraft 2 / C&C 3 style).
//
// Holding Shift while giving an order appends it to each selected unit's queue instead of replacing
// what the unit is doing; the unit carries its orders out one after another.
//
// How it travels: the client (ZH2OrderQueueClient.cpp) sends MSG_ZH2_QUEUE_ORDER right before the
// order message. The logic dispatcher (GameLogicDispatch.cpp hook) then stores the order for the
// selected units instead of running it, and zh2UpdateOrderQueues() (after the command list, every
// logic frame) starts each unit's next order once it is done with the current one, by dispatching
// the stored message to that unit alone. So it is all logic and replays/network games stay in step.
// Any order given without Shift clears the queues of the units it goes to.
//
// Patrol (P, see GameClient/ZH2Patrol.h) lives here too: MSG_ZH2_PATROL before an attack-move makes
// it a round between where the units were and the point; with Shift, the point is added to the round.
// A unit on patrol still does Shift-queued orders first, then goes on with the round.
//
// Not saved with the game: after loading a save the queues are empty.

#pragma once

#include "Common/GameType.h"
#include "Common/MessageStream.h"
#include "GameLogic/AI.h"

#include <vector>

class Player;
class Object;
class ThingTemplate;

// ---- logic ----

/// Called for every message before GameLogic::logicMessageDispatcher handles it. TRUE: the message
/// was taken (a queue marker, or an order that went into the queues) and must not run now.
Bool zh2OrderQueueIntercept(GameMessage *msg, Player *player, AIGroupPtr &selectedGroup);

/// Once per logic frame, after the command list: start each unit's next order when it is ready.
void zh2UpdateOrderQueues();

/// Orders that Shift can queue.
Bool zh2IsQueueableOrder(GameMessage::Type type);

/// Appends copies of from's arguments to to.
void zh2CopyMessageArgs(const GameMessage *from, GameMessage *to);

/// New game / game loaded: forget all queues.
void zh2ResetOrderQueues();

/// A hijacker drives this vehicle (called while it does): if the vehicle dies, its queue is kept
/// for the hijacker.
void zh2NoteHijackedVehicle(ObjectID vehicle);

/// The hijacker got out of a wrecked vehicle: it takes over the vehicle's queued orders and patrol
/// (the order under way starts again). FALSE when the vehicle had none.
Bool zh2InheritOrderQueue(Object *heir, ObjectID vehicle);

/// Runs a stored order through GameLogic's own handler for that message (a friend of GameLogic).
class ZH2OrderQueueDispatch
{
public:
	static void run(GameMessage *msg, AIGroupPtr &group);
};

// ---- read-only views for the client (drawing) ----

enum ZH2QueuedPointKind
{
	ZH2QP_MOVE,			///< move, waypoint-like orders
	ZH2QP_ATTACK,		///< attack object / ground, attack-move
	ZH2QP_OTHER,		///< enter, repair, dock, guard, special powers ...
	ZH2QP_BUILD,		///< a queued building
	ZH2QP_PATROL		///< a point of a patrol round (P)
};

struct ZH2QueuedPoint
{
	Coord3D pos;
	ZH2QueuedPointKind kind;
};

/// The places the unit's queued orders lead to, in order (the one under way first). Empty when the
/// unit has no queue.
void zh2GetOrderQueuePoints(const Object *obj, std::vector<ZH2QueuedPoint> &out);

struct ZH2QueuedBuild
{
	ObjectID builder;
	UnsignedInt serial;			///< unique per queued order in this game
	const ThingTemplate *what;
	Coord3D pos;
	Real angle;
};

/// Every queued building of the given player that is not started yet (no construction site).
void zh2GetQueuedBuilds(const Player *player, std::vector<ZH2QueuedBuild> &out);

// ---- client ----

/// The translator that marks orders given with Shift held as queued (priority after CommandTranslator).
GameMessageTranslator *zh2NewOrderQueueTranslator();

/// PlaceEventTranslator: after a building was placed with Shift held, keep placing the same building,
/// turned the way the last one was.
void zh2KeepPlacingAfterQueuedBuild(const ThingTemplate *build, Object *builder, Real angle);

/// Building placement: the building will be queued (Shift held, or the builder is already building).
/// Then BuildAssistant::ZH2_QUEUED_PLACEMENT: own units in the way don't count, they will have moved.
Bool zh2PlacementWillQueue(const Object *builder);

/// Every client frame (InGameUI::preDraw): ghost models of the local player's queued buildings.
void zh2UpdateQueuedBuildGhosts();

/// Building placement: TRUE when the building would overlap one of the builder's player's queued
/// buildings (their ghosts are not objects, so the normal check does not see them).
Bool zh2QueuedBuildInTheWay(const Coord3D *pos, const ThingTemplate *what, Real angle, const Object *builder);

/// TRUE while a queued building's construct order runs (DozerAIUpdate / WorkerAIUpdate::construct): the
/// site passed the terrain check when it was placed, and since then only our own construction can have
/// changed the ground (a neighbour's flattening), so construct doesn't check the terrain again.
Bool zh2RunningQueuedBuild();

/// ControlBar: a dozer that is building keeps its build buttons (new buildings are queued).
Bool zh2BusyDozerQueuesBuilds();

/// Shift held: prefer-selection mode must not swallow right-click orders in alternate mouse mode.
Bool zh2OrderQueueWantsCommandOnOwnUnit();
