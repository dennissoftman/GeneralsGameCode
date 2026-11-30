// ZH2: visible terrain area that follows the camera's real footprint. Hook in W3DView.cpp ("ZH2:").
#pragma once

class CameraClass;
class Vector3;
class WorldHeightMap;
struct ICoord2D;

// The terrain is only built inside a window of heightmap cells around the camera (129 x 129 by
// default). Wide screens see more to the sides and a higher camera sees farther, so the window was
// too small and the terrain ended in a black edge. Enlarges dims (in cells) to cover the ground the
// camera actually sees, rounded up to whole vertex buffer tiles. It only grows during a map, so
// zooming in and out does not rebuild the terrain buffers every time.
void zh2FitTerrainDrawSize( CameraClass *camera, const Vector3 &pivot, const WorldHeightMap *map, ICoord2D &dims );
