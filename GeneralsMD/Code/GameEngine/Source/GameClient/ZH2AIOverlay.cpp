// FILE: ZH2AIOverlay.cpp /////////////////////////////////////////////////////////////////////////
// ZH2: AI debug overlay. See ZH2AIOverlay.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/ZH2AIOverlay.h"

#include <vector>

#include "Common/Money.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "GameClient/Color.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/ZH2AI.h"
#include "GameLogic/ZH2AIAttacks.h"
#include "GameLogic/ZH2AICounters.h"
#include "GameLogic/ZH2AIRetreat.h"
#include "GameLogic/ZH2MapAnalysis.h"
#include "GameNetwork/NetworkDefs.h"

namespace
{
	Bool s_on = FALSE;

	// text: a pool of display strings handed out in the same order every frame, so a string's text
	// usually doesn't change (re-rendering text is the expensive part)
	std::vector<DisplayString *> s_texts;
	size_t s_nextText = 0;
	GameFont *s_font = nullptr;

	Real s_scale = 1.0f;	///< screen height / 1080: line widths and spacing

	enum
	{
		AREA_STEP = 40,			///< world units between the points an area edge is drawn through (follows the ground)
		FONT_SIZE = 11
	};

	Bool overlayAllowed()
	{
		// not over the menus: the map behind the main menu is a game too (isInShellGame)
		if (TheGameLogic == nullptr || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame()
			|| ThePlayerList == nullptr || TheTacticalView == nullptr)
			return FALSE;
		if (TheNetwork == nullptr)
			return TRUE;	// skirmish, campaign, replay
		const Player *local = ThePlayerList->getLocalPlayer();
		return local != nullptr && !local->isPlayerActive();	// observing a multiplayer game
	}

	Color withAlpha( Color c, UnsignedByte alpha )
	{
		return (Color)(((UnsignedInt)c & 0x00ffffff) | ((UnsignedInt)alpha << 24));
	}

	DisplayString *text( const UnicodeString& str )
	{
		if (s_nextText == s_texts.size())
		{
			DisplayString *s = TheDisplayStringManager->newDisplayString();
			s->setFont( s_font );
			s_texts.push_back( s );
		}
		DisplayString *s = s_texts[s_nextText++];
		if (s->getFont() != s_font)
			s->setFont( s_font );
		s->setText( str );
		return s;
	}

	void drawText( const UnicodeString& str, Int x, Int y, Color color, Bool centred )
	{
		DisplayString *s = text( str );
		if (centred)
			x -= s->getWidth() / 2;
		s->draw( x, y, color, GameMakeColor( 0, 0, 0, 255 ) );
	}

	Coord3D onGround( Real x, Real y )
	{
		Coord3D p;
		p.x = x;
		p.y = y;
		p.z = TheTerrainLogic->getGroundHeight( x, y );
		return p;
	}

	Bool toScreen( const Coord3D& w, ICoord2D *s )
	{
		return TheTacticalView->worldToScreenTriReturn( &w, s ) != View::WTS_INVALID;
	}

	void worldLine( const Coord3D& a, const Coord3D& b, Real width, Color color )
	{
		ICoord2D sa, sb;
		if (toScreen( a, &sa ) && toScreen( b, &sb ))
			TheDisplay->drawLine( sa.x, sa.y, sb.x, sb.y, width, color );
	}

	/// a line along the ground, split so it follows hills
	void groundLine( Real x0, Real y0, Real x1, Real y1, Real width, Color color )
	{
		const Real dx = x1 - x0, dy = y1 - y0;
		Int steps = REAL_TO_INT_CEIL( sqrtf( dx * dx + dy * dy ) / AREA_STEP );
		if (steps < 1)
			steps = 1;
		Coord3D prev = onGround( x0, y0 );
		for (Int s = 1; s <= steps; ++s)
		{
			const Real t = (Real)s / steps;
			const Coord3D cur = onGround( x0 + dx * t, y0 + dy * t );
			worldLine( prev, cur, width, color );
			prev = cur;
		}
	}

	void worldText( const UnicodeString& str, const Coord3D& w, Color color )
	{
		ICoord2D s;
		if (TheTacticalView->worldToScreen( &w, &s ))
			drawText( str, s.x, s.y, color, TRUE );
	}

	//---------------------------------------------------------------------------------------------
	void drawAreas()
	{
		for (PolygonTrigger *t = PolygonTrigger::getFirstPolygonTrigger(); t; t = t->getNext())
		{
			const AsciiString& name = t->getTriggerName();
			Color color;
			if (name.startsWith( "InnerPerimeter" ))
				color = GameMakeColor( 255, 255, 255, 200 );
			else if (name.startsWith( "OuterPerimeter" ))
				color = GameMakeColor( 255, 150, 40, 200 );
			else if (name.compare( "CombatZone" ) == 0)
				color = GameMakeColor( 200, 90, 255, 200 );
			else
				continue;
			const Int n = t->getNumPoints();
			if (n < 2)
				continue;
			Real cx = 0, cy = 0;
			for (Int p = 0; p < n; ++p)
			{
				const ICoord3D *a = t->getPoint( p );
				const ICoord3D *b = t->getPoint( (p + 1) % n );
				groundLine( (Real)a->x, (Real)a->y, (Real)b->x, (Real)b->y, 2.0f * s_scale, color );
				cx += a->x;
				cy += a->y;
			}
			UnicodeString label;
			label.translate( name );
			worldText( label, onGround( cx / n, cy / n ), color );
		}
	}

	Bool isAttackPathLabel( const AsciiString& label )
	{
		return label.startsWith( "Center" ) || label.startsWith( "Flank" ) || label.startsWith( "Backdoor" );
	}

	Bool isAttackPathPoint( const Waypoint *w )
	{
		return isAttackPathLabel( w->getPathLabel1() ) || isAttackPathLabel( w->getPathLabel2() )
			|| isAttackPathLabel( w->getPathLabel3() );
	}

	void drawPaths()
	{
		// the map's attack paths
		const Color pathColor = GameMakeColor( 255, 230, 60, 220 );
		for (Waypoint *w = TheTerrainLogic->getFirstWaypoint(); w; w = w->getNext())
		{
			if (!isAttackPathPoint( w ))
				continue;
			for (Int k = 0; k < w->getNumLinks(); ++k)
			{
				const Waypoint *to = w->getLink( k );
				if (to && isAttackPathPoint( to ))
				{
					const Coord3D *a = w->getLocation(), *b = to->getLocation();
					groundLine( a->x, a->y, b->x, b->y, 2.0f * s_scale, pathColor );
				}
			}
		}

		// the lanes worked out so far (computes nothing new)
		static std::vector<ZH2CachedLane> lanes;
		zh2PeekCachedLanes( lanes );
		const Color laneColors[3] = { GameMakeColor( 60, 230, 255, 200 ), GameMakeColor( 80, 255, 120, 200 ),
			GameMakeColor( 90, 120, 255, 200 ) };
		for (size_t i = 0; i < lanes.size(); ++i)
		{
			const std::vector<Coord3D>& pts = *lanes[i].points;
			const Color c = laneColors[lanes[i].index % 3];
			for (size_t p = 1; p < pts.size(); ++p)
				groundLine( pts[p - 1].x, pts[p - 1].y, pts[p].x, pts[p].y, 1.5f * s_scale, c );
		}
	}

	//---------------------------------------------------------------------------------------------
	UnicodeString unitName( const ThingTemplate *t )
	{
		if (!t->getDisplayName().isEmpty())
			return t->getDisplayName();
		UnicodeString n;
		n.translate( t->getName() );
		return n;
	}

	struct PlayerSummary
	{
		Player *player;
		Int teams;
	};
	std::vector<PlayerSummary> s_panelPlayers;	///< noted by zh2DrawAIOverlay, drawn by zh2DrawAIOverlayPanel
	Bool s_panelDue = FALSE;

	Int drawTeams( Player *player )
	{
		const Color color = withAlpha( player->getPlayerColor(), 255 );
		const Color goalColor = withAlpha( player->getPlayerColor(), 150 );
		const Team *defaultTeam = player->getDefaultTeam();
		const AsciiString playerName = TheNameKeyGenerator->keyToName( player->getPlayerNameKey() );
		Int teams = 0;
		const Player::PlayerTeamList *protos = player->getPlayerTeams();
		for (Player::PlayerTeamList::const_iterator it = protos->begin(); it != protos->end(); ++it)
		{
			for (DLINK_ITERATOR<Team> ti = (*it)->iterate_TeamInstanceList(); !ti.done(); ti.advance())
			{
				Team *team = ti.cur();
				if (team == defaultTeam)
					continue;
				Int members = 0;
				Coord3D centre;
				centre.zero();
				const Coord3D *goal = nullptr;
				for (DLINK_ITERATOR<Object> oi = team->iterate_TeamMemberList(); !oi.done(); oi.advance())
				{
					Object *obj = oi.cur();
					if (obj->isEffectivelyDead())
						continue;
					const Coord3D *pos = obj->getPosition();
					centre.x += pos->x;
					centre.y += pos->y;
					++members;
					const AIUpdateInterface *ai = obj->getAIUpdateInterface();
					if (goal == nullptr && ai)
					{
						const Coord3D *g = ai->getGoalPosition();
						if (g && (g->x != 0 || g->y != 0))
							goal = g;
					}
				}
				if (members == 0)
					continue;
				++teams;
				const Coord3D c = onGround( centre.x / members, centre.y / members );
				if (goal)
					groundLine( c.x, c.y, goal->x, goal->y, 1.5f * s_scale, goalColor );
				// a small diamond on the team
				const Real r = 15.0f;
				groundLine( c.x - r, c.y, c.x, c.y - r, 2.0f * s_scale, color );
				groundLine( c.x, c.y - r, c.x + r, c.y, 2.0f * s_scale, color );
				groundLine( c.x + r, c.y, c.x, c.y + r, 2.0f * s_scale, color );
				groundLine( c.x, c.y + r, c.x - r, c.y, 2.0f * s_scale, color );

				AsciiString name = team->getName();
				if (name.startsWith( playerName ) && name.getLength() > playerName.getLength())
				{
					AsciiString rest( name.str() + playerName.getLength() );
					rest.trim();
					name = rest;
				}
				UnicodeString label;
				label.translate( name );
				UnicodeString count;
				count.format( L" (%d)", members );
				label.concat( count );
				if (zh2IsTeamRetreating( team ))
					label.concat( L" - retreating" );
				worldText( label, c, color );
			}
		}
		return teams;
	}

	//---------------------------------------------------------------------------------------------
	/// the panel with its top-left corner at (left, top); returns its height
	Int drawPanel( const std::vector<PlayerSummary>& players, Int left, Int top )
	{
		const Int pad = REAL_TO_INT( 6 * s_scale );
		const Int x = left + pad;
		Int y = top + pad;
		const Int lineHeight = s_font ? s_font->height + REAL_TO_INT( 3 * s_scale ) : 16;
		const Color white = GameMakeColor( 255, 255, 255, 255 );

		// the strings first (their widths size the background), then draw
		std::vector<DisplayString *> lines;
		std::vector<Color> colors;
		lines.push_back( text( UnicodeString( L"ZH2 AI overlay (Ctrl+Alt+O)" ) ) );
		colors.push_back( white );
		for (size_t i = 0; i < players.size(); ++i)
		{
			Player *p = players[i].player;
			UnicodeString line = p->getPlayerDisplayName();
			UnicodeString part;
			part.format( L"   $%u", p->getMoney()->countMoney() );
			line.concat( part );
			const UnsignedInt debt = zh2GetAIDebt( p->getPlayerIndex() );
			if (debt)
			{
				part.format( L"   debt $%u", debt );
				line.concat( part );
			}
			if (const Player *enemy = p->zh2PeekCurrentEnemy())
			{
				line.concat( L"   enemy: " );
				line.concat( ((Player *)enemy)->getPlayerDisplayName() );
			}
			if (const ThingTemplate *saving = zh2AISavingFor( p->getPlayerIndex() ))
			{
				line.concat( L"   saving for: " );
				if (saving->getDisplayName().isEmpty())
				{
					UnicodeString n;
					n.translate( saving->getName() );
					line.concat( n );
				}
				else
					line.concat( saving->getDisplayName() );
			}
			part.format( L"   teams: %d", players[i].teams );
			line.concat( part );
			// the last counter swap, for 3 minutes
			const ThingTemplate *from = nullptr, *to = nullptr;
			Int swapped = 0;
			UnsignedInt swapFrame = 0;
			if (zh2AILastCounter( p->getPlayerIndex(), &from, &to, &swapped, &swapFrame )
				&& TheGameLogic->getFrame() - swapFrame < 3 * 60 * LOGICFRAMES_PER_SECOND)
			{
				part.format( L"   counter: %d ", swapped );
				line.concat( part );
				line.concat( unitName( from ) );
				line.concat( L" -> " );
				line.concat( unitName( to ) );
			}
			// failure scores of its attack routes (ZH2AIAttacks.h), once it has any
			Int routes[3];
			if (zh2AIRouteScores( p->getPlayerIndex(), routes ))
			{
				part.format( L"   routes failing: C %d.%d F %d.%d B %d.%d", routes[0] / 10, routes[0] % 10,
					routes[1] / 10, routes[1] % 10, routes[2] / 10, routes[2] % 10 );
				line.concat( part );
			}
			lines.push_back( text( line ) );
			colors.push_back( withAlpha( p->getPlayerColor(), 255 ) );
		}

		// legend: one string per colour
		struct LegendItem { const WideChar *label; Color color; };
		const LegendItem legend[] =
		{
			{ L"inner perimeter", GameMakeColor( 255, 255, 255, 255 ) },
			{ L"outer perimeter", GameMakeColor( 255, 150, 40, 255 ) },
			{ L"combat zone", GameMakeColor( 200, 90, 255, 255 ) },
			{ L"map path", GameMakeColor( 255, 230, 60, 255 ) },
			{ L"lane 1", GameMakeColor( 60, 230, 255, 255 ) },
			{ L"lane 2", GameMakeColor( 80, 255, 120, 255 ) },
			{ L"lane 3", GameMakeColor( 90, 120, 255, 255 ) },
		};
		const Int numLegend = sizeof( legend ) / sizeof( legend[0] );
		std::vector<DisplayString *> legendStrings;
		const Int gap = REAL_TO_INT( 12 * s_scale );
		Int legendWidth = 0;
		for (Int l = 0; l < numLegend; ++l)
		{
			legendStrings.push_back( text( UnicodeString( legend[l].label ) ) );
			legendWidth += legendStrings.back()->getWidth() + (l ? gap : 0);
		}

		Int width = legendWidth;
		for (size_t w = 0; w < lines.size(); ++w)
			if (lines[w]->getWidth() > width)
				width = lines[w]->getWidth();
		const Int height = lineHeight * ((Int)lines.size() + 1);
		TheDisplay->drawFillRect( x - pad, y - pad, width + 2 * pad, height + 2 * pad, GameMakeColor( 0, 0, 0, 150 ) );

		const Color drop = GameMakeColor( 0, 0, 0, 255 );
		for (size_t d = 0; d < lines.size(); ++d)
		{
			lines[d]->draw( x, y, colors[d], drop );
			y += lineHeight;
		}
		Int lx = x;
		for (Int m = 0; m < numLegend; ++m)
		{
			legendStrings[m]->draw( lx, y, legend[m].color, drop );
			lx += legendStrings[m]->getWidth() + gap;
		}
		return height + 2 * pad;
	}
}

//-------------------------------------------------------------------------------------------------
void zh2ToggleAIOverlay()
{
	if (overlayAllowed())
		s_on = !s_on;
}

//-------------------------------------------------------------------------------------------------
void zh2DrawAIOverlay()
{
	if (!s_on || !overlayAllowed() || TheDisplay == nullptr || TheTerrainLogic == nullptr)
		return;

	s_scale = TheDisplay->getHeight() / 1080.0f;
	if (s_scale < 1.0f)
		s_scale = 1.0f;
	s_font = TheWindowManager->winFindFont( "Tahoma", TheGlobalLanguageData->adjustFontSize( FONT_SIZE ), FALSE );
	s_nextText = 0;

	drawAreas();
	drawPaths();

	std::vector<PlayerSummary> players;
	for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		if (p == nullptr || p == ThePlayerList->getNeutralPlayer() || p->getPlayerType() != PLAYER_COMPUTER
			|| !p->isPlayerActive() || p->getSide().compareNoCase( "Civilian" ) == 0)
			continue;
		PlayerSummary s;
		s.player = p;
		s.teams = drawTeams( p );
		players.push_back( s );
	}
	s_panelPlayers.swap( players );
	s_panelDue = TRUE;
}

//-------------------------------------------------------------------------------------------------
Int zh2DrawAIOverlayPanel( Int left, Int top )
{
	if (!s_panelDue)
		return 0;
	s_panelDue = FALSE;
	Int height = 0;
	if (s_on && overlayAllowed() && TheDisplay != nullptr)
		height = drawPanel( s_panelPlayers, left, top );
	s_panelPlayers.clear();
	return height;
}

//-------------------------------------------------------------------------------------------------
void zh2FreeAIOverlay()
{
	for (size_t i = 0; i < s_texts.size(); ++i)
		TheDisplayStringManager->freeDisplayString( s_texts[i] );
	s_texts.clear();
	s_nextText = 0;
	s_font = nullptr;
	s_panelPlayers.clear();
	s_panelDue = FALSE;
}
