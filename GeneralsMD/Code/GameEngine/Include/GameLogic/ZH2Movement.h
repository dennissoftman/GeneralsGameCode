// ZH2: smoother ground unit movement. Hooks live in Locomotor.cpp, AIUpdate.cpp and AIGroup.cpp (search for "ZH2:").
#pragma once

class Object;
class AIGroup;
enum CommandSourceType CPP_11(: Int);

// True when the ZH2 movement changes apply: every game, multiplayer included. ZH 2.0 is not
// compatible with retail in multiplayer; LAN games only list identical builds (ZH2NetworkTag.h).
Bool zh2SmoothMovement();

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
