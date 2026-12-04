// FILE: ZH2FrameGraph.cpp ////////////////////////////////////////////////////////////////////////
// ZH2: frame-time graph. See ZH2FrameGraph.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2FrameGraph.h"

#include <algorithm>
#include <functional>
#include <vector>

#include "Common/GameEngine.h"
#include "Common/OptionPreferences.h"
#include "GameClient/Color.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/ZH2CutsceneSkip.h"
#include "GameLogic/GameLogic.h"

namespace
{
	enum
	{
		HISTORY = 512,			///< frames kept (a power of two); the graph shows the newest GRAPH_FRAMES
		GRAPH_FRAMES = 480,		///< 4 s at 120 FPS
		FONT_SIZE = 10
	};

	struct Sample
	{
		Real total, client, logic;	///< milliseconds
	};

	Sample s_samples[HISTORY];
	Int s_next = 0;
	Int s_count = 0;
	Int64 s_lastStart = 0;
	Bool s_on = FALSE;
	Bool s_onRead = FALSE;
	const char *const HUD_KEY = "ZH2PerformanceHud";

	// this game's stutters: frames over STUTTER_MS since the game started
	const Real STUTTER_MS = 1000.0f / 30.0f;
	Int s_stutters = 0;
	Sample s_worstStutter = { 0, 0, 0 };
	UnsignedInt s_worstStutterFrame = 0;	///< logic frame
	UnsignedInt s_lastLogicFrame = 0;

	void resetStutters()
	{
		s_stutters = 0;
		s_worstStutter.total = s_worstStutter.client = s_worstStutter.logic = 0;
		s_worstStutterFrame = 0;
		s_lastLogicFrame = 0;
	}

	/// a finished frame: counts it if it was a stutter in a game. Not counted: loading (the first logic
	/// frames), the game in the background, a cutscene skip.
	void noteGameFrame( const Sample& s )
	{
		if (TheGameLogic == nullptr || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
		{
			resetStutters();
			return;
		}
		const UnsignedInt frame = TheGameLogic->getFrame();
		if (frame < s_lastLogicFrame)
			resetStutters();	// a new game
		s_lastLogicFrame = frame;
		if (frame < 2 || s.total <= STUTTER_MS || zh2CutsceneSkipping()
			|| TheGameEngine == nullptr || !TheGameEngine->isActive())
			return;
		++s_stutters;
		if (s.total > s_worstStutter.total)
		{
			s_worstStutter = s;
			s_worstStutterFrame = frame;
		}
	}

	std::vector<DisplayString *> s_texts;
	size_t s_nextText = 0;
	GameFont *s_font = nullptr;

	Real ms( Int64 ticks )
	{
		static Int64 freq = 0;
		if (freq == 0)
		{
			LARGE_INTEGER f;
			QueryPerformanceFrequency( &f );
			freq = f.QuadPart;
		}
		return (Real)((double)ticks * 1000.0 / (double)freq);
	}

	const Sample& sampleBack( Int i )	///< 0 = newest
	{
		return s_samples[(s_next - 1 - i) & (HISTORY - 1)];
	}

	DisplayString *text( const UnicodeString& str )
	{
		if (s_nextText == s_texts.size())
			s_texts.push_back( TheDisplayStringManager->newDisplayString() );
		DisplayString *s = s_texts[s_nextText++];
		if (s->getFont() != s_font)
			s->setFont( s_font );
		s->setText( str );
		return s;
	}
}

//-------------------------------------------------------------------------------------------------
Int64 zh2FrameClock()
{
	LARGE_INTEGER t;
	QueryPerformanceCounter( &t );
	return t.QuadPart;
}

//-------------------------------------------------------------------------------------------------
void zh2NoteFrame( Int64 start, Int64 clientDone, Int64 logicDone )
{
	if (s_lastStart != 0)
	{
		// the previous frame ran from its start to this one's; its parts were noted then
		Sample& prev = s_samples[(s_next - 1) & (HISTORY - 1)];
		prev.total = ms( start - s_lastStart );
		noteGameFrame( prev );
	}
	Sample& cur = s_samples[s_next];
	cur.client = ms( clientDone - start );
	cur.logic = ms( logicDone - clientDone );
	cur.total = cur.client + cur.logic;	// until the next frame starts
	s_next = (s_next + 1) & (HISTORY - 1);
	if (s_count < HISTORY)
		++s_count;
	s_lastStart = start;
}

//-------------------------------------------------------------------------------------------------
Bool zh2PerformanceHudOn()
{
	if (!s_onRead)
	{
		s_onRead = TRUE;
		OptionPreferences pref;
		OptionPreferences::const_iterator it = pref.find( AsciiString( HUD_KEY ) );
		s_on = it != pref.end() && atoi( it->second.str() ) != 0;
	}
	return s_on;
}

void zh2ToggleFrameGraph()
{
	s_on = !zh2PerformanceHudOn();
	OptionPreferences pref;
	pref[AsciiString( HUD_KEY )] = s_on ? "1" : "0";
	pref.write();
}

//-------------------------------------------------------------------------------------------------
Int zh2DrawFrameGraph( Int left, Int top )
{
	if (!zh2PerformanceHudOn() || TheDisplay == nullptr || TheWindowManager == nullptr)
		return 0;
	// the newest sample is the frame being drawn now (its total isn't known yet)
	const Int frames = std::min<Int>( GRAPH_FRAMES, s_count - 1 );
	if (frames < 2)
		return 0;

	Real scale = TheDisplay->getHeight() / 1080.0f;
	if (scale < 1.0f)
		scale = 1.0f;
	s_font = TheWindowManager->winFindFont( "Tahoma", TheGlobalLanguageData->adjustFontSize( FONT_SIZE ), FALSE );
	s_nextText = 0;

	// numbers over the shown frames
	Real sum = 0, worst = 0;
	std::vector<Real> totals;
	totals.reserve( frames );
	for (Int i = 1; i <= frames; ++i)
	{
		const Real t = sampleBack( i ).total;
		sum += t;
		totals.push_back( t );
		if (t > worst)
			worst = t;
	}
	const Int lowCount = std::max<Int>( 1, (frames + 50) / 100 );
	std::nth_element( totals.begin(), totals.begin() + (lowCount - 1), totals.end(), std::greater<Real>() );
	Real lowSum = 0;
	for (Int k = 0; k < lowCount; ++k)
		lowSum += totals[k];
	const Real avgFps = sum > 0 ? 1000.0f * frames / sum : 0;
	const Real lowFps = lowSum > 0 ? 1000.0f * lowCount / lowSum : 0;
	const Sample& last = sampleBack( 1 );

	const Color clientColor = GameMakeColor( 70, 150, 255, 230 );
	const Color logicColor = GameMakeColor( 255, 150, 40, 230 );
	const Color restColor = GameMakeColor( 170, 170, 170, 200 );
	const Color overColor = GameMakeColor( 255, 50, 50, 255 );

	// text first (two lines), so the box can fit it: numbers, then the legend with the logic time
	UnicodeString line;
	line.format( L"%.1f ms   avg %.0f FPS   1%% low %.0f FPS   worst %.1f ms", last.total, avgFps, lowFps, worst );
	DisplayString *head = text( line );
	UnicodeString logicLabel;
	logicLabel.format( L"logic %.1f ms   ", last.logic );
	DisplayString *legend[3] = { text( UnicodeString( L"client+render   " ) ), text( logicLabel ), text( UnicodeString( L"wait" ) ) };
	const Color legendColor[3] = { clientColor, logicColor, restColor };

	// third line, in a game: its stutters, so one that is gone from the graph can still be seen
	DisplayString *stutterText = nullptr;
	if (TheGameLogic != nullptr && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame())
	{
		UnicodeString s;
		if (s_stutters == 0)
			s.format( L"this game: no frames over %.0f ms", STUTTER_MS );
		else
		{
			const UnsignedInt sec = s_worstStutterFrame / LOGICFRAMES_PER_SECOND;
			s.format( L"this game: %d frame%ls over %.0f ms, worst %.1f ms at %u:%02u (logic %.1f ms)",
				s_stutters, s_stutters == 1 ? L"" : L"s", STUTTER_MS, s_worstStutter.total, sec / 60, sec % 60,
				s_worstStutter.logic );
		}
		stutterText = text( s );
	}
	const Int textLines = stutterText ? 3 : 2;
	Int legendWidth = 0;
	for (Int l = 0; l < 3; ++l)
		legendWidth += legend[l]->getWidth();

	const Real maxMs = 1000.0f / 30.0f;		// top of the graph: 33.3 ms (30 FPS)
	const Int pad = REAL_TO_INT( 4 * scale );
	const Int colWidth = std::max<Int>( 1, REAL_TO_INT( scale ) );
	const Int graphWidth = frames * colWidth;
	const Int height = REAL_TO_INT( 110 * scale );
	const Int lineH = s_font ? s_font->height : 14;
	const Int x0 = left + pad;
	const Int textY = top + pad;
	const Int graphTop = textY + textLines * lineH + pad;
	const Int bottom = graphTop + height;
	Int boxWidth = std::max( graphWidth, std::max( head->getWidth(), legendWidth ) ) + 2 * pad;
	if (stutterText)
		boxWidth = std::max( boxWidth, stutterText->getWidth() + 2 * pad );
	TheDisplay->drawFillRect( left, top, boxWidth, bottom + pad - top, GameMakeColor( 0, 0, 0, 140 ) );

	// reference lines: 120, 60 and 30 FPS
	const Real refs[3] = { 1000.0f / 120.0f, 1000.0f / 60.0f, 1000.0f / 30.0f };
	const Color refColor = GameMakeColor( 255, 255, 255, 70 );
	for (Int r = 0; r < 3; ++r)
	{
		const Int y = bottom - REAL_TO_INT( refs[r] / maxMs * height );
		TheDisplay->drawLine( x0, y, x0 + graphWidth, y, 1.0f, refColor );
	}

	// one column per frame, oldest on the left: client (blue), logic (orange), the rest (grey)
	const Real lw = (Real)colWidth;
	for (Int f = 0; f < frames; ++f)
	{
		const Sample& s = sampleBack( frames - f );
		const Int x = x0 + f * colWidth + colWidth / 2;
		const Real total = std::min( s.total, maxMs );
		const Real client = std::min( s.client, total );
		const Real logic = std::min( s.logic, total - client );
		const Int yClient = bottom - REAL_TO_INT( client / maxMs * height );
		const Int yLogic = yClient - REAL_TO_INT( logic / maxMs * height );
		const Int yTotal = bottom - REAL_TO_INT( total / maxMs * height );
		if (yClient < bottom)
			TheDisplay->drawLine( x, bottom, x, yClient, lw, clientColor );
		if (yLogic < yClient)
			TheDisplay->drawLine( x, yClient, x, yLogic, lw, logicColor );
		if (yTotal < yLogic)
			TheDisplay->drawLine( x, yLogic, x, yTotal, lw, s.total > maxMs ? overColor : restColor );
	}

	const Color white = GameMakeColor( 255, 255, 255, 255 );
	const Color drop = GameMakeColor( 0, 0, 0, 255 );
	head->draw( x0, textY, white, drop );
	Int lx = x0;
	for (Int l = 0; l < 3; ++l)
	{
		legend[l]->draw( lx, textY + lineH, legendColor[l], drop );
		lx += legend[l]->getWidth();
	}
	if (stutterText)
		stutterText->draw( x0, textY + 2 * lineH, s_stutters ? overColor : restColor, drop );
	return bottom + pad - top;
}

//-------------------------------------------------------------------------------------------------
void zh2FreeFrameGraph()
{
	for (size_t i = 0; i < s_texts.size(); ++i)
		TheDisplayStringManager->freeDisplayString( s_texts[i] );
	s_texts.clear();
	s_nextText = 0;
	s_font = nullptr;
}
