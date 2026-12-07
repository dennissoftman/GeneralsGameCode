// FILE: ZH2Patrol.h //////////////////////////////////////////////////////////////////////////////
// ZH 2.0: patrol, like StarCraft. Press P (the ZH2_PATROL key), then click: the selected units
// attack-move to the point and back to where they were, over and over, fighting what they meet on
// the way. Shift+click adds more points to the round (the mode stays on while Shift is held).
// Any order given without Shift ends the patrol.
//
// The client side only picks the point: P starts the attack-move targeting (same cursor), and the
// attack-move that click sends gets an MSG_ZH2_PATROL marker in front. The patrol itself is in the
// logic order queue (GameLogic/ZH2OrderQueue.cpp), so it stays in step in replays and network games.
//
// P is also a key on some control bar buttons (Particle Cannon, Paradrop, ...): when such a button
// is shown, P presses the button, as before.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Lib/BaseType.h"

/// MSG_META_ZH2_PATROL: start patrol targeting for the selected units (or press the shown P button)
void zh2PatrolKey();
/// GUICommandTranslator, attack-move click: TRUE when this attack-move is a patrol (then send the marker)
Bool zh2PatrolArmed();
/// InGameUI::setGUICommand: any other command (or none) ends patrol targeting
void zh2PatrolGUICommandChanged();
