// ZH2: smoother ground unit movement. Hooks live in Locomotor.cpp and AIUpdate.cpp (search for "ZH2:").
#pragma once

class Object;

// True when the ZH2 movement changes apply: every game without a network (campaign, skirmish,
// Spec Ops). Multiplayer keeps the retail logic so it stays CRC compatible.
Bool zh2SmoothMovement();

// Treads: forward speed to aim for while steering towards goalPos.
// Replaces the retail "stop dead beyond 45 degrees" and "x0.6 per frame near the goal" rules.
Real zh2TreadsGoalSpeed(const Object *obj, const Coord3D &goalPos, Real relAngle, Real desiredSpeed, Real turnRate);
