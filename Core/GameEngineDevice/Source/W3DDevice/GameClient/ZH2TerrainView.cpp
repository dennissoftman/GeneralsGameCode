// ZH2: visible terrain area that follows the camera's real footprint. See ZH2TerrainView.h.
#include <stdlib.h>
#include <windows.h>

#include "Lib/BaseType.h"
#include "Common/MapObject.h"
#include "W3DDevice/GameClient/ZH2TerrainView.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "WW3D2/camera.h"

static const WorldHeightMap *s_lastMap = nullptr;
static Int s_grownSize = 0;

void zh2FitTerrainDrawSize( CameraClass *camera, const Vector3 &pivot, const WorldHeightMap *map, ICoord2D &dims )
{
	if (camera == nullptr || map == nullptr)
		return;
	if (map != s_lastMap)
	{
		s_lastMap = map;
		s_grownSize = 0;
	}

	const Matrix3D &m = camera->Get_Transform();
	const Vector3 eye = camera->Get_Position();
	Vector2 vmin, vmax;
	camera->Get_View_Plane( vmin, vmax );
	float znear, zfar;
	camera->Get_Clip_Planes( znear, zfar );

	// the ground under the camera; valleys a bit below it are covered by the margin
	const Real groundZ = pivot.Z;

	Real minX = eye.X, maxX = eye.X, minY = eye.Y, maxY = eye.Y;
	for (Int i = 0; i < 2; ++i)
	{
		for (Int j = 0; j < 2; ++j)
		{
			// a corner of the view plane at distance 1, camera space (looking down -Z)
			const Real cx = i ? vmax.X : vmin.X;
			const Real cy = j ? vmax.Y : vmin.Y;
			const Real dx = m[0][0] * cx + m[0][1] * cy - m[0][2];
			const Real dy = m[1][0] * cx + m[1][1] * cy - m[1][2];
			const Real dz = m[2][0] * cx + m[2][1] * cy - m[2][2];
			// t is the camera-space depth along this ray; nothing past the far plane is drawn
			Real t = zfar;
			if (dz < -0.0001f)
			{
				const Real hit = (groundZ - eye.Z) / dz;
				if (hit > 0.0f && hit < t)
					t = hit;
			}
			const Real x = eye.X + dx * t;
			const Real y = eye.Y + dy * t;
			if (x < minX) minX = x;
			if (x > maxX) maxX = x;
			if (y < minY) minY = y;
			if (y > maxY) maxY = y;
		}
	}

	// the camera can rotate, so cover the larger side both ways; plus half a tile of slack for the
	// window centring and for terrain lower than the pivot
	Real extent = maxX - minX;
	if (maxY - minY > extent)
		extent = maxY - minY;
	const Int cells = (Int)(extent / MAP_XY_FACTOR) + VERTEX_BUFFER_TILE_LENGTH / 2;
	const Int tiles = (cells + VERTEX_BUFFER_TILE_LENGTH - 1) / VERTEX_BUFFER_TILE_LENGTH;
	Int size = 1 + tiles * VERTEX_BUFFER_TILE_LENGTH;

	if (size < s_grownSize)
		size = s_grownSize;
	s_grownSize = size;

	if (dims.x < size)
		dims.x = size;
	if (dims.y < size)
		dims.y = size;
}
