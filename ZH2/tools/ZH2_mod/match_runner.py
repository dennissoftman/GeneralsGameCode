"""ZH 2.0 match runner: headless AI-vs-AI skirmish matches, results and a determinism check.

Runs the game's -zh2match mode (see Core/GameEngine/Include/Common/ZH2MatchRunner.h in the engine) for a
set of maps, line-ups and seeds, several processes at a time, then sums up who won. With --check, each
match's replay is simulated again with -replay: the game compares its state checksum every 100 frames and
fails at the first difference, which means the game logic isn't deterministic (a multiplayer desync).

Examples (from the game folder):
  python -I ZH2\\tools\\ZH2_mod\\match_runner.py --matches 20
  python -I ZH2\\tools\\ZH2_mod\\match_runner.py --players FactionChina:hard,FactionAmericaAirForceGeneral:hard --matches 40 --check
  python -I ZH2\\tools\\ZH2_mod\\match_runner.py --map "Maps\\Tournament Desert\\Tournament Desert.map" --map "Maps\\Twilight Flame\\Twilight Flame.map" --minutes 45
  python -I ZH2\\tools\\ZH2_mod\\match_runner.py --exe build\\win32\\GeneralsMD\\Release\\generalszh.exe --matches 4

Output goes to <game>\\ZH2_runs\\<timestamp>\\: results.jsonl (one line per match), replays, summary.txt.
"""

import argparse
import collections
import concurrent.futures
import datetime
import json
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from zh2paths import GAME as GAME_DIR  # noqa: E402  (the Zero Hour install)
DEFAULT_EXE = os.path.join(GAME_DIR, 'generalszh_test.exe')
DEFAULT_MAP = 'Maps\\Tournament Desert\\Tournament Desert.map'
DEFAULT_PLAYERS = 'FactionAmerica:hard,FactionChina:hard'
MOD = 'none'	# --mod: a folder with data to test (e.g. the staged ZH2 archives copied as .big)


def run(cmd, timeout):
    try:
        p = subprocess.run(cmd, cwd=GAME_DIR, capture_output=True, text=True, timeout=timeout)
        return p.returncode, p.stdout + p.stderr
    except subprocess.TimeoutExpired:
        return -1, 'timed out'


def play(exe, spec, timeout):
    return run([exe, '-useCwd', '-headless', '-mod', MOD, '-zh2match', spec], timeout)


def check(exe, replay, timeout):
    return run([exe, '-useCwd', '-headless', '-mod', MOD, '-replay', replay], timeout)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--exe', default=DEFAULT_EXE, help='game exe (default: generalszh_test.exe in the game folder)')
    ap.add_argument('--mod', default='none', help='-mod for the game: a folder whose BIGs are loaded first, '
                    'e.g. one holding the staged !ZH2.big to test data before installing (default: none)')
    ap.add_argument('--map', action='append', help='map path; repeat for several (default: Tournament Desert)')
    ap.add_argument('--players', action='append',
                    help='line-up "<faction>:<easy|normal|hard>[:<team>],..."; repeat for several (default: USA vs China, hard)')
    ap.add_argument('--matches', type=int, default=8, help='matches per map and line-up, each with its own seed (default 8)')
    ap.add_argument('--seed', type=int, default=1, help='first seed (default 1)')
    ap.add_argument('--minutes', type=int, default=60, help='game-time limit per match (default 60)')
    ap.add_argument('--cash', type=int, default=10000)
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) - 2), help='matches at once')
    ap.add_argument('--trace', action='store_true', help='write trace.jsonl: per AI player and game minute, money, debt, income, power and objects owned')
    ap.add_argument('--check', action='store_true', help='replay every match and compare checksums (determinism)')
    ap.add_argument('--out', help='output folder (default: <game>\\ZH2_runs\\<timestamp>)')
    args = ap.parse_args()
    global MOD
    MOD = os.path.abspath(args.mod) if args.mod != 'none' else 'none'

    exe = os.path.abspath(args.exe)
    if not os.path.isfile(exe):
        sys.exit(f'exe not found: {exe}')
    maps = args.map or [DEFAULT_MAP]
    lineups = args.players or [DEFAULT_PLAYERS]
    # absolute: the game resolves a relative replay path against its own replay folder
    out = os.path.abspath(args.out or os.path.join(GAME_DIR, 'ZH2_runs', datetime.datetime.now().strftime('%Y%m%d_%H%M%S')))
    os.makedirs(out, exist_ok=True)
    results_path = os.path.join(out, 'results.jsonl')
    trace_path = os.path.join(out, 'trace.jsonl')

    jobs = []
    seed = args.seed
    for m in maps:
        for lineup in lineups:
            for _ in range(args.matches):
                replay = os.path.join(out, f'match_{seed}.rep')
                spec = (f'map={m};players={lineup};seed={seed};minutes={args.minutes};cash={args.cash};'
                        f'out={results_path};replay={replay}' + (f';trace={trace_path}' if args.trace else ''))
                jobs.append((seed, m, lineup, spec, replay))
                seed += 1

    # a match runs at ~100x game speed; allow plenty
    timeout = max(300, args.minutes * 60)
    print(f'{len(jobs)} matches, {args.jobs} at a time -> {out}')
    failed = []
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        futures = {pool.submit(play, exe, spec, timeout): (seed, m, lineup) for seed, m, lineup, spec, _ in jobs}
        for n, f in enumerate(concurrent.futures.as_completed(futures), 1):
            seed, m, lineup = futures[f]
            code, text = f.result()
            last = text.strip().splitlines()[-1] if text.strip() else ''
            print(f'[{n}/{len(jobs)}] seed {seed}: {last}')
            if code != 0:
                failed.append((seed, code, text))

    desyncs = []
    if args.check:
        print('determinism check (replaying every match)...')
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            futures = {pool.submit(check, exe, replay, timeout): seed
                       for seed, _, _, _, replay in jobs if os.path.isfile(replay)}
            for f in concurrent.futures.as_completed(futures):
                code, text = f.result()
                if code != 0:
                    mismatch = [l for l in text.splitlines() if 'Mismatch' in l]
                    desyncs.append((futures[f], mismatch[0] if mismatch else text.strip()[-200:]))

    summary = summarize(results_path, failed, desyncs, args.check)
    with open(os.path.join(out, 'summary.txt'), 'w', encoding='utf-8') as f:
        f.write(summary)
    print()
    print(summary)
    return 1 if failed or desyncs else 0


def summarize(results_path, failed, desyncs, checked):
    rows = []
    if os.path.isfile(results_path):
        with open(results_path, encoding='utf-8') as f:
            rows = [json.loads(l) for l in f if l.strip()]
    lines = [f'Matches finished: {len(rows)}   failed to run: {len(failed)}']
    if rows:
        wins = collections.Counter()
        games = collections.Counter()
        stats = collections.defaultdict(lambda: collections.Counter())
        timeouts = 0
        minutes = []
        for r in rows:
            minutes.append(r['gameMinutes'])
            if r['result'] == 'timeout':
                timeouts += 1
            for p in r['players']:
                key = f"{p['faction']} ({p['difficulty']})"
                games[key] += 1
                if p['won']:
                    wins[key] += 1
                for k in ('unitsBuilt', 'unitsLost', 'unitsKilled', 'buildingsKilled', 'moneyEarned', 'moneySpent',
                          'buildingsCaptured', 'techCaptured'):
                    stats[key][k] += p[k]
        lines.append(f'Timeouts: {timeouts}   average length: {sum(minutes) / len(minutes):.1f} game minutes')
        lines.append('')
        lines.append(f"{'side':44} {'games':>5} {'wins':>5} {'win%':>6} {'built':>7} {'lost':>7} {'killed':>7} "
                     f"{'bldKill':>7} {'earned':>8} {'captured':>8}")
        for key in sorted(games, key=lambda k: -wins[k] / games[k]):
            g = games[key]
            s = stats[key]
            lines.append(f'{key:44} {g:5} {wins[key]:5} {100 * wins[key] / g:5.0f}% {s["unitsBuilt"] / g:7.0f} '
                         f'{s["unitsLost"] / g:7.0f} {s["unitsKilled"] / g:7.0f} {s["buildingsKilled"] / g:7.1f} '
                         f'{s["moneyEarned"] / g:8.0f} {s["buildingsCaptured"] / g:8.1f}')
        lines.append('(per-game averages)')
    for seed, code, text in failed:
        lines.append(f'FAILED seed {seed} (exit {code}): {text.strip()[-300:]}')
    if checked:
        lines.append('')
        if desyncs:
            lines.append(f'DETERMINISM: {len(desyncs)} replay(s) desynced:')
            for seed, what in sorted(desyncs):
                lines.append(f'  seed {seed}: {what}')
        else:
            lines.append('Determinism: every replay matched its recorded checksums.')
    return '\n'.join(lines) + '\n'


if __name__ == '__main__':
    sys.exit(main())
