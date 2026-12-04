// ZH2: smoother ground unit movement. Hooks live in Locomotor.cpp, AIUpdate.cpp and AIGroup.cpp (search for "ZH2:").
#pragma once

class Object;
class AIGroup;
enum CommandSourceType CPP_11(: Int);

// True when the ZH2 movement changes apply: every game, multiplayer included. ZH 2.0 is not
// compatible with retail in multiplayer; LAN games only list identical builds (ZH2NetworkTag.h).
Bool zh2SmoothMovement();

// Retail waits 1-2 seconds before computing a path a unit asks for within 3 frames of its last one
// ("Can cause a spin"). That delay also slowed down every quick new order, so ZH2 dropped it, but it
// also stopped units that ask again every frame for a path they can't get (an enemy across water):
// each one ran a failed search over its whole side of the map every frame (13-18 FPS). Now a unit
// gets one quick repath per ZH2_QUICK_REPATH_FRAMES; asking again within that time gets the retail
// delay. True: compute this quick request now.
Bool zh2AllowQuickRepath(const Object *obj);
enum { ZH2_QUICK_REPATH_FRAMES = LOGICFRAMES_PER_SECOND / 2 };
// forget the quick repaths (new or loaded game)
void zh2ResetQuickRepaths();

// Treads: forward speed to aim for while steering towards goalPos.
// Replaces the retail "stop dead beyond 45 degrees" and "x0.6 per frame near the goal" rules.
Real zh2TreadsGoalSpeed(const Object *obj, const Coord3D &goalPos, Real relAngle, Real desiredSpeed, Real turnRate);

// Group moves split vehicles into lanes along a shared path. Lane spacing for this group, sized to
// its largest vehicle (retail used 1.5 cells, narrower than a tank, so the lanes collapsed into one
// file), or 0 when the retail rules apply.
Real zh2GroupLaneSpacing(AIGroup *group);
// Groups this big use three lanes instead of two.
enum { ZH2_THREE_LANE_UNITS = 6 };

// Attack-move: retail sent every unit to the same point, so they all took the same path in one
// file. Here they get slots in a wide front at the goal. Returns false when the retail rules apply.
Bool zh2GroupAttackMove(AIGroup *group, const Coord3D *pos, Int maxShotsToFire, CommandSourceType cmdSource);
