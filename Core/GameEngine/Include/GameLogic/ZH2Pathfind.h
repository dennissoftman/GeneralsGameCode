// ZH2: pathfinding tweaks for games without a network (multiplayer keeps retail pathing).
// Hooks in AIPathfind.cpp (search for "ZH2:").
#pragma once

#include "GameLogic/Object.h"
#include "GameNetwork/NetworkInterface.h"

// Retail let a ground vehicle drive past a friendly soldier only if the soldier was idle and agreed
// to step aside; soldiers that were walking, shooting or busy blocked tanks for good. Units can
// already overlap (only the pathfinder's cell check keeps them apart), so here a ground vehicle
// simply ignores friendly infantry when it checks a cell, the way infantry ignore infantry.
inline Bool zh2VehicleIgnoresFriendlyInfantry( const Object *mover, const Object *other )
{
	return TheNetwork == nullptr
		&& mover->isKindOf( KINDOF_VEHICLE )
		&& !mover->isKindOf( KINDOF_INFANTRY )
		&& !mover->isKindOf( KINDOF_AIRCRAFT )
		&& other->isKindOf( KINDOF_INFANTRY );
}
