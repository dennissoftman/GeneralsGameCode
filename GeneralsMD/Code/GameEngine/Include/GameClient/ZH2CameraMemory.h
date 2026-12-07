// FILE: ZH2CameraMemory.h ////////////////////////////////////////////////////////////////////////
// ZH2: the camera height the player last zoomed to (mouse wheel or zoom keys) is kept in Options.ini
// (ZH2CameraZoom, a fraction of the map's highest camera) and a new game starts at it, instead of at
// CameraDefaultHeight. Scripted cameras don't change it, and the camera reset key (Num 5) still goes
// to CameraDefaultHeight. Client side only.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

class OptionPreferences;

/// engine start: read ZH2CameraZoom
void zh2CameraMemoryLoad( OptionPreferences &pref );
/// a new game (not the shell map) has set its default camera: go to the remembered height
void zh2CameraMemoryApply();
/// the game ends: write ZH2CameraZoom if the player zoomed
void zh2CameraMemorySave();
