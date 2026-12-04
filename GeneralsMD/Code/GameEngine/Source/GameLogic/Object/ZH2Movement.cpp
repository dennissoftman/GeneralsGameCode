// ZH2: smoother ground unit movement. See ZH2Movement.h.
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2Movement.h"
#include "GameLogic/Object.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Module/AIUpdate.h"

#include <algorithm>
#include <map>
#include <vector>

//-------------------------------------------------------------------------------------------------
Bool zh2SmoothMovement()
{
	return TRUE;	// every game, multiplayer too (LAN only between identical builds: ZH2NetworkTag.h)
}

//-------------------------------------------------------------------------------------------------
// last frame each object was allowed a quick repath; looked up by ID only (deterministic)
typedef std::map<ObjectID, UnsignedInt> ZH2RepathMap;
static ZH2RepathMap *s_quickRepaths = nullptr;

Bool zh2AllowQuickRepath(const Object *obj)
{
	if (!zh2SmoothMovement() || obj == nullptr)
		return FALSE;
	if (s_quickRepaths == nullptr)
		s_quickRepaths = new ZH2RepathMap;
	const UnsignedInt now = TheGameLogic->getFrame();
	ZH2RepathMap::iterator it = s_quickRepaths->find(obj->getID());
	if (it != s_quickRepaths->end() && now - it->second < ZH2_QUICK_REPATH_FRAMES)
		return FALSE;
	(*s_quickRepaths)[obj->getID()] = now;
	return TRUE;
}

void zh2ResetQuickRepaths()
{
	delete s_quickRepaths;
	s_quickRepaths = nullptr;
}

//-------------------------------------------------------------------------------------------------
// Retail treads logic: speed = (1 - angle/45deg) * desired, and while the goal is within 2 cells
// and more than 2.25 degrees off the nose, speed = currentSpeed * 0.6 every frame. A stopped tank
// then can't start until it faces the next path node almost exactly, and a moving one brakes to a
// near stop at every short path segment, turning one way and then the other (very visible on the
// Overlord, which has Acceleration 15).
//
// Here: taper the speed over 90 degrees, so only real U-turns spin in place, and cap it so the
// turning circle still passes through the goal. The circle tangent to our heading through a point
// at distance d and angle a has radius d / (2 sin a); our turning radius is speed / turnRate
// (both per frame). That keeps the retail "don't orbit the goal" guarantee without stopping.
//-------------------------------------------------------------------------------------------------
Real zh2TreadsGoalSpeed(const Object *obj, const Coord3D &goalPos, Real relAngle, Real desiredSpeed, Real turnRate)
{
	const Real HALFPI = PI / 2.0f;
	const Real absAngle = (Real)WWMath::Fabs( relAngle );
	Real coeff = absAngle / HALFPI;
	if (coeff > 1.0f)
		coeff = 1.0f;
	Real goalSpeed = (1.0f - coeff) * desiredSpeed;

	const Real sinAngle = (Real)WWMath::Fabs( WWMath::Sin( relAngle ) );
	if (sinAngle > 0.01f)
	{
		const Real dx = goalPos.x - obj->getPosition()->x;
		const Real dy = goalPos.y - obj->getPosition()->y;
		const Real dist = WWMath::Sqrt( dx*dx + dy*dy );
		const Real arcSpeed = 0.9f * turnRate * dist / (2.0f * sinAngle);
		if (goalSpeed > arcSpeed)
			goalSpeed = arcSpeed;
	}
	return goalSpeed;
}

//-------------------------------------------------------------------------------------------------
static Real largestGroundRadius(AIGroup *group, Int *count)
{
	Real maxRadius = 0.0f;
	*count = 0;
	const VecObjectID &ids = group->getAllIDs();
	for (VecObjectID::const_iterator it = ids.begin(); it != ids.end(); ++it)
	{
		Object *obj = TheGameLogic->findObjectByID(*it);
		if (!obj || !obj->getAI() || !obj->getAI()->isDoingGroundMovement())
			continue;
		++(*count);
		const Real r = obj->getGeometryInfo().getBoundingCircleRadius();
		if (r > maxRadius)
			maxRadius = r;
	}
	return maxRadius;
}

//-------------------------------------------------------------------------------------------------
// The shared group path is VehiclePathfindDiameter (6) cells wide, and every lane point also gets
// +-0.5 cell of stagger, so lanes at up to 2.4 cells stay inside it. Two tanks side by side need
// about one bounding diameter between their centres.
//-------------------------------------------------------------------------------------------------
Real zh2GroupLaneSpacing(AIGroup *group)
{
	if (!zh2SmoothMovement())
		return 0.0f;
	Int count;
	const Real wanted = 2.0f * largestGroundRadius(group, &count);
	const Real lo = PATHFIND_CELL_SIZE_F * 1.5f;
	const Real hi = PATHFIND_CELL_SIZE_F * 2.4f;
	return wanted < lo ? lo : (wanted > hi ? hi : wanted);
}

//-------------------------------------------------------------------------------------------------
struct ZH2Slot
{
	Object *obj;
	Real forward;	// along the move direction: bigger is closer to the goal
	Real lateral;	// across it
};

static bool zh2SlotFrontFirst(const ZH2Slot &a, const ZH2Slot &b)
{
	if (a.forward != b.forward)
		return a.forward > b.forward;
	return a.obj->getID() < b.obj->getID();
}

static bool zh2SlotLeftFirst(const ZH2Slot &a, const ZH2Slot &b)
{
	if (a.lateral != b.lateral)
		return a.lateral < b.lateral;
	return a.obj->getID() < b.obj->getID();
}

//-------------------------------------------------------------------------------------------------
// Slots: a block facing the move direction, about twice as wide as deep (10 tanks: 5 x 2). Units
// keep their left-to-right order and the ones in front stay in front, so nobody crosses the group.
// Different goals give different paths wherever the ground allows, instead of one shared line.
//-------------------------------------------------------------------------------------------------
Bool zh2GroupAttackMove(AIGroup *group, const Coord3D *pos, Int maxShotsToFire, CommandSourceType cmdSource)
{
	if (!zh2SmoothMovement())
		return FALSE;

	std::vector<ZH2Slot> slots;
	Coord3D center;
	center.zero();
	Real maxRadius = 0.0f;
	const VecObjectID &ids = group->getAllIDs();
	for (VecObjectID::const_iterator it = ids.begin(); it != ids.end(); ++it)
	{
		Object *obj = TheGameLogic->findObjectByID(*it);
		if (!obj || !obj->getAI() || !obj->getAI()->isDoingGroundMovement() || obj->isKindOf(KINDOF_IMMOBILE))
			continue;
		ZH2Slot s;
		s.obj = obj;
		s.forward = s.lateral = 0.0f;
		slots.push_back(s);
		center.x += obj->getPosition()->x;
		center.y += obj->getPosition()->y;
		const Real r = obj->getGeometryInfo().getBoundingCircleRadius();
		if (r > maxRadius)
			maxRadius = r;
	}
	const Int n = (Int)slots.size();
	if (n < 2)
		return FALSE;
	center.x /= n;
	center.y /= n;

	Coord2D dir;
	dir.x = pos->x - center.x;
	dir.y = pos->y - center.y;
	if (dir.length() < PATHFIND_CELL_SIZE_F)
		return FALSE;	// already there: nothing to spread
	dir.normalize();
	Coord2D normal;
	normal.x = -dir.y;
	normal.y = dir.x;

	for (Int k = 0; k < n; ++k)
	{
		const Real dx = slots[k].obj->getPosition()->x - center.x;
		const Real dy = slots[k].obj->getPosition()->y - center.y;
		slots[k].forward = dx * dir.x + dy * dir.y;
		slots[k].lateral = dx * normal.x + dy * normal.y;
	}

	Int cols = n <= 3 ? n : (Int)ceilf(sqrtf(2.0f * n));
	if (cols > 6)
		cols = 6;
	Real spacing = 2.0f * maxRadius + PATHFIND_CELL_SIZE_F * 0.5f;
	if (spacing < PATHFIND_CELL_SIZE_F * 2.0f)
		spacing = PATHFIND_CELL_SIZE_F * 2.0f;

	Region3D extent;
	TheTerrainLogic->getExtent(&extent);
	const Real margin = PATHFIND_CELL_SIZE_F * 2.0f;
	const PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(pos);

	std::sort(slots.begin(), slots.end(), zh2SlotFrontFirst);
	for (Int rowStart = 0, row = 0; rowStart < n; rowStart += cols, ++row)
	{
		const Int rowEnd = rowStart + cols < n ? rowStart + cols : n;
		std::sort(slots.begin() + rowStart, slots.begin() + rowEnd, zh2SlotLeftFirst);
		const Real half = (rowEnd - rowStart - 1) * 0.5f;
		for (Int k = rowStart; k < rowEnd; ++k)
		{
			Object *obj = slots[k].obj;
			AIUpdateInterface *ai = obj->getAIUpdateInterface();
			const Real across = (k - rowStart - half) * spacing;
			const Real back = row * spacing;
			Coord3D dest;
			dest.x = pos->x + normal.x * across - dir.x * back;
			dest.y = pos->y + normal.y * across - dir.y * back;
			if (dest.x < extent.lo.x + margin) dest.x = extent.lo.x + margin;
			if (dest.y < extent.lo.y + margin) dest.y = extent.lo.y + margin;
			if (dest.x > extent.hi.x - margin) dest.x = extent.hi.x - margin;
			if (dest.y > extent.hi.y - margin) dest.y = extent.hi.y - margin;
			dest.z = TheTerrainLogic->getLayerHeight(dest.x, dest.y, layer);

			TheAI->pathfinder()->removeGoal(obj);
			TheAI->pathfinder()->adjustDestination(obj, ai->getLocomotorSet(), &dest, pos);
			TheAI->pathfinder()->updateGoal(obj, &dest, LAYER_GROUND);
			if (obj->isAbleToAttack())
				ai->aiAttackMoveToPosition(&dest, maxShotsToFire, cmdSource);
			else
				ai->aiMoveToPosition(&dest, cmdSource);
		}
	}

	// everyone else (aircraft, units in the air) keeps the retail order
	for (VecObjectID::const_iterator it2 = ids.begin(); it2 != ids.end(); ++it2)
	{
		Object *obj = TheGameLogic->findObjectByID(*it2);
		if (!obj || !obj->getAIUpdateInterface())
			continue;
		if (obj->getAI()->isDoingGroundMovement() && !obj->isKindOf(KINDOF_IMMOBILE))
			continue;
		if (obj->isAbleToAttack())
			obj->getAIUpdateInterface()->aiAttackMoveToPosition(pos, maxShotsToFire, cmdSource);
		else
			obj->getAIUpdateInterface()->aiMoveToPosition(pos, cmdSource);
	}
	return TRUE;
}
