// FILE: ZH2Perf.h ////////////////////////////////////////////////////////////////////////////////
// ZH2: built-in profiler for the performance work. Off unless the environment variable ZH2_PERF names
// a report file, e.g.
//
//   set ZH2_PERF=C:\runs\perf.txt
//   generalszh_test.exe -headless -replay match_1.rep        (logic only, the same work every run)
//   generalszh_test.exe                                       (a normal game: logic and rendering)
//
// When a game ends (GameLogic reset) it appends a report to that file: per section of the logic frame
// and of the render frame, the total, the average, the 99th percentile and the worst frame, and the
// update modules (per object behaviour: physics, AI, weapons, ...) by class, sorted by time. A JSON
// line with the same numbers goes to <file>.jsonl, for comparing runs. The shell map is not measured.
//
// Off, each timed spot costs a test of one global flag. Timing only: it never changes the game.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/NameKeyGenerator.h"

enum ZH2PerfSection
{
	// logic, per logic frame
	ZH2PERF_LOGIC,				///< GameLogic::update, all of it
	ZH2PERF_SCRIPTS,			///< script engine
	ZH2PERF_TERRAIN,			///< terrain logic (bridges, water)
	ZH2PERF_CRC,				///< state checksum (every 100 frames in solo games and replays)
	ZH2PERF_COMMANDS,			///< player commands
	ZH2PERF_MODULES,			///< update modules of all objects (broken down by class in the report)
	ZH2PERF_PATHFIND,			///< pathfinding queue
	ZH2PERF_PLAYERS,			///< player updates (AI players, energy, upgrades)
	ZH2PERF_AI_KNOWLEDGE,		///< ZH2 AI knowledge, retreats
	ZH2PERF_BUILD,				///< build assistant
	ZH2PERF_PARTITION,			///< partition manager (spatial grid, shroud)
	ZH2PERF_DESTROY,			///< destroy list
	ZH2PERF_STORES,				///< weapon and locomotor stores, victory conditions
	ZH2PERF_DISABLED,			///< disabled-status checks
	// details, inside the sections above (not added to the logic total)
	ZH2PERF_DETAIL_FIRST,
	ZH2PERF_AI_BASE = ZH2PERF_DETAIL_FIRST,	///< players: AI base building
	ZH2PERF_AI_READY_TEAMS,		///< players: AI teams ready to start
	ZH2PERF_AI_QUEUED_TEAMS,	///< players: AI teams being built
	ZH2PERF_AI_TEAM_BUILD,		///< players: AI picking the next team
	ZH2PERF_AI_UPGRADES,		///< players: AI upgrades and skills
	ZH2PERF_TEAM_SCRIPTS,		///< players: teams' generic scripts
	ZH2PERF_LOGIC_COUNT,

	// client, per render frame
	ZH2PERF_CLIENT = ZH2PERF_LOGIC_COUNT,	///< GameClient::update, all of it
	ZH2PERF_DRAWABLES,			///< drawable updates (animation, model state)
	ZH2PERF_PARTICLES,			///< particle system update
	ZH2PERF_RENDER,				///< TheDisplay->DRAW(): the scene, UI and present
	ZH2PERF_WINDOWS,			///< window manager update
	ZH2PERF_COUNT
};

extern Bool g_zh2PerfOn;

/// QueryPerformanceCounter ticks
Int64 zh2PerfClock();
void zh2PerfAdd( ZH2PerfSection section, Int64 ticks );
void zh2PerfAddModule( NameKeyType moduleClass, Int64 ticks );
/// GameLogic::update / GameClient::update finished a frame
void zh2PerfLogicFrameDone();
void zh2PerfClientFrameDone();
/// GameLogic reset: write the report of the game that ended, start over
void zh2PerfGameEnded();

/// Times a block into a section.
class ZH2PerfScope
{
public:
	explicit ZH2PerfScope( ZH2PerfSection section ) : m_section( section ), m_start( g_zh2PerfOn ? zh2PerfClock() : 0 ) {}
	~ZH2PerfScope() { if (m_start != 0) zh2PerfAdd( m_section, zh2PerfClock() - m_start ); }
private:
	ZH2PerfSection m_section;
	Int64 m_start;
};

#define ZH2_PERF_SCOPE( section ) ZH2PerfScope zh2PerfScope_##section( section )
