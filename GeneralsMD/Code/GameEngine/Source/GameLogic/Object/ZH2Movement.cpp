// ZH2: smoother ground unit movement. See ZH2Movement.h.
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameLogic/ZH2Movement.h"
#include "GameLogic/Object.h"
#include "GameNetwork/NetworkInterface.h"

//-------------------------------------------------------------------------------------------------
Bool zh2SmoothMovement()
{
	return TheNetwork == nullptr;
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
