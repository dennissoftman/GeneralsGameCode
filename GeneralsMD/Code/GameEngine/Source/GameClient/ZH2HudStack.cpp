// FILE: ZH2HudStack.cpp //////////////////////////////////////////////////////////////////////////
// ZH2: the top-left HUD column. See ZH2HudStack.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2HudStack.h"

#include "GameClient/Display.h"

namespace
{
	Int s_left = 0;
	Int s_top = 0;
	Int s_bottom = 0;	///< under the last panel
	Bool s_any = FALSE;

	Int gap()
	{
		const Real scale = TheDisplay ? TheDisplay->getHeight() / 1080.0f : 1.0f;
		return REAL_TO_INT( 4 * (scale < 1.0f ? 1.0f : scale) );
	}
}

void zh2HudBegin( Int left, Int top )
{
	s_left = left;
	s_top = top;
	s_bottom = top;
	s_any = FALSE;
}

Int zh2HudLeft()
{
	return s_left;
}

Int zh2HudNextTop()
{
	return s_any ? s_bottom + gap() : s_top;
}

void zh2HudAdd( Int height )
{
	if (height <= 0)
		return;
	s_bottom = zh2HudNextTop() + height;
	s_any = TRUE;
}

Int zh2HudBottom()
{
	return s_bottom;
}
