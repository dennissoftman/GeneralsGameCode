// FILE: ZH2NetGraph.cpp //////////////////////////////////////////////////////////////////////////
// ZH2: network panel of the performance overlay. See ZH2NetGraph.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2NetGraph.h"

#include <algorithm>
#include <vector>

#include "GameClient/Color.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/ZH2FrameGraph.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/NetworkInterface.h"
#include "GameNetwork/ZH2NetTransport.h"

namespace
{
	enum
	{
		HISTORY = 240,			///< samples kept and shown: one a quarter second, a minute
		SAMPLE_MS = 250,
		MAX_LINKS = 8,
		FONT_SIZE = 10
	};

	struct Sample
	{
		Int ping;		///< the highest ping, ms; -1 if none
		Int delay;		///< input delay, ms
	};

	Sample s_samples[HISTORY];
	Int s_next = 0;
	Int s_count = 0;
	UnsignedInt s_lastSampleTime = 0;
	UnsignedInt s_lastLogicFrame = 0;

	std::vector<DisplayString *> s_texts;
	size_t s_nextText = 0;
	GameFont *s_font = nullptr;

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

	const Sample& sampleBack( Int i )	///< 0 = newest
	{
		return s_samples[(s_next - 1 - i + HISTORY) % HISTORY];
	}

	/// the player who plays under ip:port, else the address
	UnicodeString playerName( UnsignedInt ip, UnsignedShort port )
	{
		if (TheGameInfo != nullptr)
		{
			for (Int i = 0; i < MAX_SLOTS; ++i)
			{
				const GameSlot *slot = TheGameInfo->getConstSlot( i );
				if (slot != nullptr && slot->isHuman() && slot->getIP() == ip && (slot->getPort() == port || port == 0))
					return slot->getName();
			}
			for (Int i = 0; i < MAX_SLOTS; ++i)	// the port may differ (tests on one PC)
			{
				const GameSlot *slot = TheGameInfo->getConstSlot( i );
				if (slot != nullptr && slot->isHuman() && slot->getIP() == ip)
					return slot->getName();
			}
		}
		UnicodeString s;
		s.format( L"%d.%d.%d.%d", PRINTF_IP_AS_4_INTS(ip) );
		return s;
	}

	Color pingColor( Int ping )
	{
		if (ping > 300)
			return GameMakeColor( 255, 60, 60, 240 );
		if (ping > 150)
			return GameMakeColor( 255, 220, 60, 240 );
		return GameMakeColor( 80, 220, 100, 240 );
	}
}

//-------------------------------------------------------------------------------------------------
Int zh2DrawNetGraph( Int left, Int top )
{
	if (!zh2PerformanceHudOn() || TheDisplay == nullptr || TheWindowManager == nullptr || TheNetwork == nullptr
		|| TheGameLogic == nullptr || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
		return 0;

	ZH2NetLinkStats links[MAX_LINKS];
	const Int linkCount = zh2NetTransportLinkStats( links, MAX_LINKS );
	const Int fps = std::max<Int>( 1, (Int)TheNetwork->getFrameRate() );
	const Int runAhead = (Int)TheNetwork->getRunAhead();
	const Int delayMs = runAhead * 1000 / fps;
	Int maxPing = -1;
	for (Int i = 0; i < linkCount; ++i)
		maxPing = std::max( maxPing, links[i].ping );

	// a sample every quarter second; a new game starts a new history
	const UnsignedInt frame = TheGameLogic->getFrame();
	if (frame < s_lastLogicFrame)
		s_count = s_next = 0;
	s_lastLogicFrame = frame;
	const UnsignedInt now = timeGetTime();
	if (s_count == 0 || now - s_lastSampleTime >= SAMPLE_MS)
	{
		s_lastSampleTime = now;
		s_samples[s_next].ping = maxPing;
		s_samples[s_next].delay = delayMs;
		s_next = (s_next + 1) % HISTORY;
		s_count = std::min<Int>( s_count + 1, HISTORY );
	}

	Real scale = TheDisplay->getHeight() / 1080.0f;
	if (scale < 1.0f)
		scale = 1.0f;
	s_font = TheWindowManager->winFindFont( "Tahoma", TheGlobalLanguageData->adjustFontSize( FONT_SIZE ), FALSE );
	s_nextText = 0;

	const Color white = GameMakeColor( 255, 255, 255, 255 );
	const Color grey = GameMakeColor( 170, 170, 170, 220 );
	const Color delayColor = GameMakeColor( 255, 150, 40, 230 );
	const Color drop = GameMakeColor( 0, 0, 0, 255 );

	std::vector<DisplayString *> lines;
	std::vector<Color> colors;
	UnicodeString s;
	s.format( L"network: input delay %d frames = %d ms at %d FPS", runAhead, delayMs, fps );
	lines.push_back( text( s ) );
	colors.push_back( delayColor );
	if (linkCount == 0)
	{
		lines.push_back( text( UnicodeString( L"no GameNetworkingSockets connection (plain UDP): no ping" ) ) );
		colors.push_back( grey );
	}
	for (Int i = 0; i < linkCount; ++i)
	{
		const ZH2NetLinkStats &l = links[i];
		UnicodeString got;
		if (l.delivered >= 0)
			got.format( L"%.0f%% delivered   ", l.delivered * 100.0f );
		s.format( L"%ls: ping %d ms   %lsup %.1f / down %.1f KB/s", playerName( l.ip, l.port ).str(), l.ping, got.str(),
			l.sendKBps, l.recvKBps );
		lines.push_back( text( s ) );
		colors.push_back( pingColor( l.ping ) );
	}

	// graph: the last minute, top at 200 ms or the next 100 above the highest value
	Int topMs = 200;
	for (Int i = 0; i < s_count; ++i)
		topMs = std::max( topMs, std::max( sampleBack( i ).ping, sampleBack( i ).delay ) );
	topMs = (topMs + 99) / 100 * 100;

	const Int pad = REAL_TO_INT( 4 * scale );
	const Int colWidth = std::max<Int>( 1, REAL_TO_INT( 2 * scale ) );
	const Int graphWidth = HISTORY * colWidth;
	const Int height = REAL_TO_INT( 70 * scale );
	const Int lineH = s_font ? s_font->height : 14;
	const Int x0 = left + pad;
	const Int textY = top + pad;
	const Int graphTop = textY + (Int)lines.size() * lineH + pad;
	const Int bottom = graphTop + height;
	Int boxWidth = graphWidth;
	for (size_t i = 0; i < lines.size(); ++i)
		boxWidth = std::max( boxWidth, lines[i]->getWidth() );
	boxWidth += 2 * pad;
	TheDisplay->drawFillRect( left, top, boxWidth, bottom + pad - top, GameMakeColor( 0, 0, 0, 140 ) );

	// a line every 100 ms, labelled at the top
	const Color refColor = GameMakeColor( 255, 255, 255, 70 );
	for (Int ms = 100; ms <= topMs; ms += 100)
	{
		const Int y = bottom - ms * height / topMs;
		TheDisplay->drawLine( x0, y, x0 + graphWidth, y, 1.0f, refColor );
	}
	s.format( L"%d ms", topMs );
	DisplayString *topLabel = text( s );

	// newest on the right: ping as columns, the input delay as a line over them
	const Real lw = (Real)colWidth;
	const Int first = HISTORY - s_count;
	for (Int i = 0; i < s_count; ++i)
	{
		const Sample &smp = sampleBack( s_count - 1 - i );
		const Int x = x0 + (first + i) * colWidth + colWidth / 2;
		if (smp.ping > 0)
			TheDisplay->drawLine( x, bottom, x, bottom - std::max( 1, smp.ping * height / topMs ), lw, pingColor( smp.ping ) );
	}
	for (Int i = 1; i < s_count; ++i)
	{
		const Sample &a = sampleBack( s_count - i );
		const Sample &b = sampleBack( s_count - 1 - i );
		const Int xa = x0 + (first + i - 1) * colWidth + colWidth / 2;
		TheDisplay->drawLine( xa, bottom - a.delay * height / topMs, xa + colWidth, bottom - b.delay * height / topMs,
			2.0f * scale, delayColor );
	}

	for (size_t i = 0; i < lines.size(); ++i)
		lines[i]->draw( x0, textY + (Int)i * lineH, colors[i], drop );
	topLabel->draw( x0 + graphWidth - topLabel->getWidth(), graphTop, white, drop );
	return bottom + pad - top;
}

//-------------------------------------------------------------------------------------------------
void zh2FreeNetGraph()
{
	for (size_t i = 0; i < s_texts.size(); ++i)
		TheDisplayStringManager->freeDisplayString( s_texts[i] );
	s_texts.clear();
	s_nextText = 0;
	s_font = nullptr;
}
