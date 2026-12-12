// FILE: ZH2Perf.cpp //////////////////////////////////////////////////////////////////////////////
// ZH2: built-in profiler. See ZH2Perf.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/ZH2Perf.h"

#include <algorithm>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>

#include "Common/GlobalData.h"
#include "GameLogic/GameLogic.h"

namespace
{
	const char *const SECTION_NAMES[ZH2PERF_COUNT] =
	{
		"logic", "scripts", "terrain", "crc", "commands", "update modules", "pathfinding", "players",
		"zh2 ai knowledge", "build assistant", "partition", "destroy list", "stores", "disabled checks",
		"  ai base building", "  ai ready teams", "  ai queued teams", "  ai team building", "  ai upgrades",
		"  team scripts",
		"client", "drawables", "particles", "render", "windows",
	};
	const char *const JSON_NAMES[ZH2PERF_COUNT] =
	{
		"logic", "scripts", "terrain", "crc", "commands", "modules", "pathfind", "players",
		"aiKnowledge", "build", "partition", "destroy", "stores", "disabled",
		"aiBase", "aiReadyTeams", "aiQueuedTeams", "aiTeamBuild", "aiUpgrades", "teamScripts",
		"client", "drawables", "particles", "render", "windows",
	};

	std::string s_path;
	Bool s_active = TRUE;			///< FALSE on the shell map
	Int64 s_frame[ZH2PERF_COUNT];	///< this frame so far
	Int64 s_total[ZH2PERF_COUNT];
	std::vector<float> s_perFrame[ZH2PERF_COUNT];	///< ms per frame
	std::vector<Int64> s_moduleTicks;	///< by module class name key
	std::vector<UnsignedInt> s_moduleCalls;
	std::vector<Int64> s_moduleMax;		///< slowest single call
	UnsignedInt s_logicFrames = 0;
	UnsignedInt s_clientFrames = 0;
	Int64 s_start = 0;

	double freq()
	{
		static double f = 0;
		if (f == 0)
		{
			LARGE_INTEGER li;
			QueryPerformanceFrequency( &li );
			f = (double)li.QuadPart;
		}
		return f;
	}

	double toMs( Int64 ticks )
	{
		return (double)ticks * 1000.0 / freq();
	}

	Bool readSwitch()
	{
		const char *path = getenv( "ZH2_PERF" );
		if (path == nullptr || *path == 0)
			return FALSE;
		s_path = path;
		return TRUE;
	}

	void frameDone( Int first, Int end, UnsignedInt &frames )
	{
		if (!s_active)
		{
			for (Int s = first; s < end; ++s)
				s_frame[s] = 0;
			return;
		}
		if (s_start == 0)
			s_start = zh2PerfClock();
		for (Int s = first; s < end; ++s)
		{
			s_total[s] += s_frame[s];
			s_perFrame[s].push_back( (float)toMs( s_frame[s] ) );
			s_frame[s] = 0;
		}
		++frames;
	}

	struct Stats
	{
		double total, avg, p99, max;
	};

	Stats stats( Int s )
	{
		Stats st = { toMs( s_total[s] ), 0, 0, 0 };
		std::vector<float> v = s_perFrame[s];
		if (v.empty())
			return st;
		st.avg = st.total / v.size();
		st.max = *std::max_element( v.begin(), v.end() );
		const size_t k = std::min( v.size() - 1, (size_t)(v.size() * 0.99) );
		std::nth_element( v.begin(), v.begin() + k, v.end() );
		st.p99 = v[k];
		return st;
	}

	struct ModuleTime
	{
		NameKeyType key;
		Int64 ticks;
		UnsignedInt calls;
		Int64 max;
		bool operator<( const ModuleTime& o ) const { return ticks > o.ticks; }
	};

	void writeReport()
	{
		const double wall = s_start != 0 ? toMs( zh2PerfClock() - s_start ) / 1000.0 : 0;
		const char *map = TheGlobalData ? TheGlobalData->m_mapName.str() : "";

		std::vector<ModuleTime> modules;
		for (size_t k = 0; k < s_moduleTicks.size(); ++k)
			if (s_moduleCalls[k] > 0)
			{
				ModuleTime m = { (NameKeyType)k, s_moduleTicks[k], s_moduleCalls[k], s_moduleMax[k] };
				modules.push_back( m );
			}
		std::sort( modules.begin(), modules.end() );

		FILE *f = fopen( s_path.c_str(), "a" );
		if (f != nullptr)
		{
			fprintf( f, "ZH2 performance: %s\n%u logic frames (%.1f game minutes), %u render frames, %.1f s\n\n",
				map, s_logicFrames, s_logicFrames / 30.0 / 60.0, s_clientFrames, wall );
			const double logicTotal = toMs( s_total[ZH2PERF_LOGIC] );
			const double clientTotal = toMs( s_total[ZH2PERF_CLIENT] );
			for (Int part = 0; part < 2; ++part)
			{
				const Int first = part == 0 ? ZH2PERF_LOGIC : ZH2PERF_CLIENT;
				const Int end = part == 0 ? ZH2PERF_LOGIC_COUNT : ZH2PERF_COUNT;
				const double whole = part == 0 ? logicTotal : clientTotal;
				if ((part == 0 ? s_logicFrames : s_clientFrames) == 0)
					continue;
				fprintf( f, "%-18s %10s %8s %8s %8s %7s\n", part == 0 ? "per logic frame" : "per render frame",
					"total ms", "avg ms", "p99 ms", "max ms", "share" );
				double parts = 0;
				for (Int s = first; s < end; ++s)
				{
					const Stats st = stats( s );
					if (s != first && !(s >= ZH2PERF_DETAIL_FIRST && s < ZH2PERF_LOGIC_COUNT))
						parts += st.total;
					fprintf( f, "%-18s %10.0f %8.3f %8.3f %8.2f %6.1f%%\n", SECTION_NAMES[s], st.total, st.avg, st.p99, st.max,
						whole > 0 ? 100.0 * st.total / whole : 0.0 );
				}
				fprintf( f, "%-18s %10.0f %8s %8s %8s %6.1f%%\n\n", "(rest)", whole - parts, "", "", "",
					whole > 0 ? 100.0 * (whole - parts) / whole : 0.0 );
			}
			// the worst frames, with the sections that took more than 0.5 ms: the spikes behind the 1% lows
			for (Int part = 0; part < 2; ++part)
			{
				const Int first = part == 0 ? ZH2PERF_LOGIC : ZH2PERF_CLIENT;
				const Int end = part == 0 ? ZH2PERF_LOGIC_COUNT : ZH2PERF_COUNT;
				const std::vector<float>& whole = s_perFrame[first];
				if (whole.empty())
					continue;
				std::vector<size_t> order( whole.size() );
				for (size_t i = 0; i < order.size(); ++i)
					order[i] = i;
				const size_t worst = std::min<size_t>( 10, order.size() );
				std::partial_sort( order.begin(), order.begin() + worst, order.end(),
					[&whole]( size_t a, size_t b ) { return whole[a] > whole[b]; } );
				fprintf( f, "worst %s frames\n", part == 0 ? "logic" : "render" );
				for (size_t w = 0; w < worst; ++w)
				{
					const size_t i = order[w];
					if (part == 0)
						fprintf( f, "  frame %6u (%2u:%02u) %8.2f ms:", (UnsignedInt)i, (UnsignedInt)(i / 1800), (UnsignedInt)(i / 30 % 60), whole[i] );
					else
						fprintf( f, "  render frame %6u %8.2f ms:", (UnsignedInt)i, whole[i] );
					for (Int s = first + 1; s < end; ++s)
						if (s_perFrame[s][i] >= 0.5f)
						{
							const char *name = SECTION_NAMES[s];
							while (*name == ' ')
								++name;
							fprintf( f, "  %s %.1f", name, s_perFrame[s][i] );
						}
					fprintf( f, "\n" );
				}
				fprintf( f, "\n" );
			}

			if (!modules.empty())
			{
				fprintf( f, "%-34s %10s %10s %8s %8s %7s\n", "update modules by class", "total ms", "calls", "us/call", "max ms", "logic" );
				for (size_t i = 0; i < modules.size() && i < 40; ++i)
				{
					const double ms = toMs( modules[i].ticks );
					fprintf( f, "%-34s %10.0f %10u %8.2f %8.2f %6.1f%%\n", TheNameKeyGenerator->keyToName( modules[i].key ).str(),
						ms, modules[i].calls, 1000.0 * ms / modules[i].calls, toMs( modules[i].max ),
						logicTotal > 0 ? 100.0 * ms / logicTotal : 0.0 );
				}
			}
			fprintf( f, "\n\n" );
			fclose( f );
		}

		const std::string jsonPath = s_path + ".jsonl";
		f = fopen( jsonPath.c_str(), "a" );
		if (f != nullptr)
		{
			fprintf( f, "{\"map\":\"" );
			for (const char *c = map; *c; ++c)
				fprintf( f, (*c == '\\' || *c == '"') ? "\\%c" : "%c", *c );
			fprintf( f, "\",\"logicFrames\":%u,\"renderFrames\":%u,\"wallSeconds\":%.2f,\"sections\":{", s_logicFrames, s_clientFrames, wall );
			for (Int s = 0; s < ZH2PERF_COUNT; ++s)
			{
				const Stats st = stats( s );
				fprintf( f, "%s\"%s\":{\"total\":%.2f,\"avg\":%.4f,\"p99\":%.4f,\"max\":%.3f}", s ? "," : "", JSON_NAMES[s],
					st.total, st.avg, st.p99, st.max );
			}
			fprintf( f, "},\"modules\":{" );
			for (size_t i = 0; i < modules.size(); ++i)
				fprintf( f, "%s\"%s\":{\"ms\":%.2f,\"calls\":%u,\"max\":%.3f}", i ? "," : "", TheNameKeyGenerator->keyToName( modules[i].key ).str(),
					toMs( modules[i].ticks ), modules[i].calls, toMs( modules[i].max ) );
			fprintf( f, "}}\n" );
			fclose( f );
		}
	}
}

Bool g_zh2PerfOn = readSwitch();

//-------------------------------------------------------------------------------------------------
Int64 zh2PerfClock()
{
	LARGE_INTEGER t;
	QueryPerformanceCounter( &t );
	return t.QuadPart;
}

void zh2PerfAdd( ZH2PerfSection section, Int64 ticks )
{
	s_frame[section] += ticks;
}

void zh2PerfAddModule( NameKeyType moduleClass, Int64 ticks )
{
	if (!s_active)
		return;
	const size_t k = (size_t)moduleClass;
	if (k >= s_moduleTicks.size())
	{
		s_moduleTicks.resize( k + 64, 0 );
		s_moduleCalls.resize( k + 64, 0 );
		s_moduleMax.resize( k + 64, 0 );
	}
	s_moduleTicks[k] += ticks;
	++s_moduleCalls[k];
	if (ticks > s_moduleMax[k])
		s_moduleMax[k] = ticks;
}

//-------------------------------------------------------------------------------------------------
void zh2PerfLogicFrameDone()
{
	if (!g_zh2PerfOn)
		return;
	frameDone( ZH2PERF_LOGIC, ZH2PERF_LOGIC_COUNT, s_logicFrames );
	s_active = TheGameLogic == nullptr || !TheGameLogic->isInShellGame() || getenv( "ZH2_PERF_SHELL" ) != nullptr;	// ZH2_PERF_SHELL: the shell map too
	// ZH2_PERF_SHELL=<logic frames>: report once that many have run (the shell map never ends)
	static Int s_shellReportAt = getenv( "ZH2_PERF_SHELL" ) ? atoi( getenv( "ZH2_PERF_SHELL" ) ) : 0;
	if (s_shellReportAt > 0 && s_logicFrames >= (UnsignedInt)s_shellReportAt)
	{
		s_shellReportAt = 0;
		zh2PerfGameEnded();
	}
}

void zh2PerfClientFrameDone()
{
	if (!g_zh2PerfOn)
		return;
	frameDone( ZH2PERF_CLIENT, ZH2PERF_COUNT, s_clientFrames );
	s_active = TheGameLogic == nullptr || !TheGameLogic->isInShellGame() || getenv( "ZH2_PERF_SHELL" ) != nullptr;	// ZH2_PERF_SHELL: the shell map too
}

//-------------------------------------------------------------------------------------------------
void zh2PerfGameEnded()
{
	if (!g_zh2PerfOn)
		return;
	if (s_logicFrames > 0)
		writeReport();
	for (Int s = 0; s < ZH2PERF_COUNT; ++s)
	{
		s_frame[s] = 0;
		s_total[s] = 0;
		s_perFrame[s].clear();
	}
	std::fill( s_moduleTicks.begin(), s_moduleTicks.end(), 0 );
	std::fill( s_moduleCalls.begin(), s_moduleCalls.end(), 0 );
	std::fill( s_moduleMax.begin(), s_moduleMax.end(), 0 );
	s_logicFrames = 0;
	s_clientFrames = 0;
	s_start = 0;
}
