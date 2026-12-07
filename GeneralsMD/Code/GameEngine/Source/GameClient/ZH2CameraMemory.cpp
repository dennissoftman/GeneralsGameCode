// FILE: ZH2CameraMemory.cpp //////////////////////////////////////////////////////////////////////
// ZH2: remember the player's camera height between games. See ZH2CameraMemory.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2CameraMemory.h"

#include <stdlib.h>

#include "Common/OptionPreferences.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"

namespace
{
	Real s_zoom = 0.0f;		///< fraction of the view's highest height; 0 = nothing remembered
	Bool s_dirty = FALSE;
	const char *const KEY = "ZH2CameraZoom";
}

//-------------------------------------------------------------------------------------------------
void zh2NoteUserZoom( View *view )
{
	if (view == nullptr || TheGameLogic == nullptr || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
		return;
	const Real maxHeight = view->zh2GetMaxHeightAboveGround();
	if (maxHeight <= 0.0f)
		return;
	Real zoom = view->getHeightAboveGround() / maxHeight;
	const Real minZoom = view->zh2GetMinHeightAboveGround() / maxHeight;
	if (zoom < minZoom)
		zoom = minZoom;
	if (zoom > 1.0f)
		zoom = 1.0f;
	s_zoom = zoom;
	s_dirty = TRUE;
}

//-------------------------------------------------------------------------------------------------
void zh2CameraMemoryLoad( OptionPreferences &pref )
{
	OptionPreferences::const_iterator it = pref.find( KEY );
	if (it == pref.end())
		return;
	const Real zoom = (Real)atof( it->second.str() );
	if (zoom > 0.0f && zoom <= 1.0f)
		s_zoom = zoom;
}

//-------------------------------------------------------------------------------------------------
void zh2CameraMemoryApply()
{
	if (s_zoom <= 0.0f || TheTacticalView == nullptr || TheGameLogic == nullptr || TheGameLogic->isInShellGame())
		return;
	TheTacticalView->setZoom( s_zoom );
}

//-------------------------------------------------------------------------------------------------
void zh2CameraMemorySave()
{
	if (!s_dirty)
		return;
	s_dirty = FALSE;
	OptionPreferences pref;
	AsciiString value;
	value.format( "%.4f", s_zoom );
	pref[KEY] = value;
	pref.write();
}
