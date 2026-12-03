// FILE: ZH2SkirmishSides.h ///////////////////////////////////////////////////////////////////////
// ZH2: skirmish AI on maps that lack the skirmish AI sides.
//
// A skirmish map normally carries one "Skirmish<faction>" side per AI faction (WorldBuilder adds them),
// and the skirmish AI script library is loaded into those sides. Some downloaded maps have none (only
// the civilian side, or "Plyr<faction>" sides left over from the editor). Player::initFromDict then
// quietly turns every AI slot of such a faction into a human player without an AI: the AI never built
// anything. Here a side is made for each "Skirmish<X>" side the library has scripts for and the map lacks
// (player template "Faction<X>"; it replaces a same-faction side of the map that isn't a skirmish side,
// such as "PlyrChina", which would otherwise be picked for the AI and own its starting buildings), and
// the library's scripts and teams are loaded into the sides made here only, so a map's own AI scripts
// stay as they are. Maps that have all the skirmish sides are not changed.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

class SidesList;

/// Called while the skirmish sides are prepared (SidesList::prepareForMP_or_Skirmish). Adopts the
/// library sides the map lacks; returns TRUE if it adopted any (the library then has to be loaded).
Bool zh2AdoptMissingSkirmishSides( SidesList *sides );

/// TRUE if this skirmish side was adopted from the library for the current map.
Bool zh2IsAdoptedSkirmishSide( const AsciiString& playerName );
