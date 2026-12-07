// FILE: ZH2MultiBuilder.h ////////////////////////////////////////////////////////////////////////
// ZH2: several builders selected (StarCraft style). When every selected unit is a builder with the
// same command set (USA Dozers, China Dozers, GLA Workers: never a mix of sides or generals), the
// control bar shows their build buttons. Each building placed goes to the best one of them: an idle
// builder first, then a GLA worker on a supply run, then a busy one (its building is queued), the
// nearest in each group. With Shift held the buildings go into one builder's queue, as with one
// builder. The choice is made on the client and sent as a reordered selection (the logic builds with
// the first selected unit), so replays and network games stay in step.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Lib/BaseType.h"
#include "Common/GameType.h"

class Drawable;
class Object;
class ThingTemplate;

/// ControlBar multi-select: every selected unit is a builder of one command set (2 or more of them)
Bool zh2SelectionIsSameBuilders();
/// ControlBar multi-select build button: the builder that drives the placement preview
Drawable *zh2FirstSelectedBuilder();
/// PlaceEventTranslator, right before MSG_DOZER_CONSTRUCT(_LINE): picks the builder for this building
/// and, with several builders selected, sends the selection with it first. Returns the builder.
Object *zh2PickBuilderForPlacement( Object *previewBuilder, const Coord3D *pos );
/// the builder picked for the building placed this frame (INVALID_ID: none, use the first selected)
ObjectID zh2PlacementBuilder();
