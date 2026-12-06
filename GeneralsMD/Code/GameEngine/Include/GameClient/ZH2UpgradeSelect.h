// FILE: ZH2UpgradeSelect.h ///////////////////////////////////////////////////////////////////////
// ZH2: keys that jump to what can be upgraded right now (as in Cossacks). Ctrl+W selects the next of
// your buildings, Ctrl+Q the next of your units, that has an upgrade button available this moment
// (researchable, affordable, not owned or queued yet: the control bar's own test) and moves the camera
// to it. Pressed again, it goes on to the next one, in a fixed order. A player-wide upgrade offered by
// several buildings (a Barracks upgrade with two Barracks) counts once, at the first of them. Nothing
// to upgrade: a message says so. Client side only: selecting sends the usual selection message.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

/// MSG_META_ZH2_SELECT_NEXT_UPGRADABLE_BUILDING (buildings) / _UNIT (everything else)
void zh2SelectNextUpgradable( Bool buildings );
