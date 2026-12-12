"""ZH 2.0 network match runner: LAN games between several game instances on this PC, over the real network code.

Runs the game's -zh2netgame mode (see Core/GameEngine/Include/GameNetwork/ZH2NetGame.h in the engine): every
game starts <humans> instances, one per human slot, all on 127.0.0.1 with their own ports. The humans observe,
the AIs fight, and every instance simulates the match in lockstep over Network/ConnectionManager/Transport
(GameNetworkingSockets in ZH 2.0), exchanging and comparing CRCs as in a LAN game. It runs in real time, so a
3-minute game takes about 3 minutes. GNS can add fake lag, loss and jitter.

A game passes when every instance played to the end with no CRC mismatch and no 30 s stall. On a mismatch,
each instance writes the state breakdown of the mismatch frame (ZH2_CRC_DUMP_MISMATCH) and the runner prints
the first lines where the players differ. With --check every instance's replay is played back with -replay.

Examples (from the game folder; the exe must be a build with GNS):
  python -I ZH2\\tools\\ZH2_mod\\net_runner.py --exe build\\win32\\GeneralsMD\\Release\\generalszh.exe
  python -I ZH2\\tools\\ZH2_mod\\net_runner.py --exe ... --humans 4 --games 3 --lag 100 --loss 2 --jitter 20 --check
  python -I ZH2\\tools\\ZH2_mod\\net_runner.py --exe ... --games 1 --minutes 1 --force-desync 300   (self-test: must FAIL)

Output goes to <game>\\ZH2_runs\\net_<timestamp>\\: results.jsonl (one line per instance), logs, replays,
dumps and summary.txt. Exit code 0 when every game passed (or, with --force-desync, when every game
caught the desync).
"""

import argparse
import concurrent.futures
import datetime
import difflib
import json
import os
import statistics
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from zh2paths import GAME as GAME_DIR  # noqa: E402  (the Zero Hour install)
DEFAULT_EXE = os.path.join(GAME_DIR, 'generalszh_test.exe')
DEFAULT_MAP = 'Maps\\Tournament Desert\\Tournament Desert.map'
DEFAULT_AI = 'FactionChina:hard,FactionGLA:hard'
JSON_TAG = 'zh2netgame-json: '


def run(cmd, timeout, env=None):
    try:
        p = subprocess.run(cmd, cwd=GAME_DIR, capture_output=True, text=True, timeout=timeout, env=env)
        return p.returncode, p.stdout + p.stderr
    except subprocess.TimeoutExpired as e:
        out = e.stdout.decode(errors='replace') if isinstance(e.stdout, bytes) else (e.stdout or '')
        return -1, out + '\ntimed out'


def play_instance(args, mod, game, me, base_port, out):
    stem = os.path.join(out, f'game{game["seed"]}_p{me}')
    spec = (f'map={game["map"]};humans={args.humans};me={me};ai={game["ai"]};seed={game["seed"]};'
            f'minutes={args.minutes};cash={args.cash};baseport={base_port};replay={stem}.rep')
    for key in ('lag', 'loss', 'jitter', 'speed'):
        if getattr(args, key):
            spec += f';{key}={getattr(args, key)}'
    if args.force_desync:
        spec += f';desync={args.force_desync}'
    if args.host_leaves:
        spec += f';leave={args.host_leaves}'
    if args.trace:
        spec += f';trace={stem}.trace'
    env = dict(os.environ, ZH2_CRC_DUMP_MISMATCH=stem + '.dump')
    if os.path.exists(stem + '.dump'):
        os.remove(stem + '.dump')
    # real time: the game length plus loading, stalls and the 30 s stall limit
    timeout = args.minutes * 60 * 2 + 240
    code, text = run([args.exe, '-useCwd', '-headless', '-mod', mod, '-zh2netgame', spec], timeout, env)
    with open(stem + '.log', 'w', encoding='utf-8') as f:
        f.write(text)
    row = None
    for line in text.splitlines():
        if line.startswith(JSON_TAG):
            row = json.loads(line[len(JSON_TAG):])
    if row is None:
        last = text.strip().splitlines()[-1] if text.strip() else 'no output'
        # exit 2: bad spec, 3: the game didn't start, anything else: a crash or the runner's timeout
        row = {'player': me, 'seed': game['seed'], 'map': game['map'],
               'result': {2: 'bad spec', 3: 'no start'}.get(code, 'crashed'), 'error': last[-200:]}
    row['exit'] = code
    row['ai'] = game['ai']
    row['replay'] = stem + '.rep'
    row['dump'] = stem + '.dump' if os.path.isfile(stem + '.dump') else None
    return row


def play_game(args, mod, game, base_port, out):
    with concurrent.futures.ThreadPoolExecutor(args.humans) as pool:
        futures = [pool.submit(play_instance, args, mod, game, me, base_port, out) for me in range(args.humans)]
        return [f.result() for f in futures]


def dump_diff(rows, limit=12):
    """First lines where a player's mismatch dump differs from player 0's."""
    dumps = [(r['player'], r['dump']) for r in rows if r.get('dump')]
    if len(dumps) < 2:
        return ['  no state dumps to compare']
    lines = []
    with open(dumps[0][1], encoding='utf-8', errors='replace') as f:
        base = f.read().splitlines()
    for player, path in dumps[1:]:
        with open(path, encoding='utf-8', errors='replace') as f:
            other = f.read().splitlines()
        diff = [l for l in difflib.unified_diff(base, other, f'player {dumps[0][0]}', f'player {player}', n=0, lineterm='')
                if not l.startswith('@@')]
        if not diff:
            lines.append(f'  player {player}: state dump identical to player {dumps[0][0]}')
            continue
        lines.append(f'  player {dumps[0][0]} vs {player} ({len(diff) - 2} lines differ):')
        lines += ['    ' + l for l in diff[:limit]]
    return lines


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--exe', default=DEFAULT_EXE, help='game exe built with GNS (default: generalszh_test.exe in the game folder)')
    ap.add_argument('--mod', default='none', help='-mod for the game: a folder whose BIGs are loaded first (default: none)')
    ap.add_argument('--map', action='append', help='map path; repeat for several (default: Tournament Desert)')
    ap.add_argument('--ai', action='append', help='AI line-up "<faction>:<easy|normal|hard>[:<team>],..." (2 or more); '
                    'repeat for several (default: China vs GLA, hard)')
    ap.add_argument('--humans', type=int, default=2, help='game instances per game, 2-8 (default 2); humans + AIs <= 8')
    ap.add_argument('--games', type=int, default=2, help='games per map and line-up, each with its own seed (default 2)')
    ap.add_argument('--seed', type=int, default=1, help='first seed (default 1)')
    ap.add_argument('--minutes', type=int, default=3, help='game length in minutes, played in real time (default 3)')
    ap.add_argument('--cash', type=int, default=10000)
    ap.add_argument('--lag', type=int, default=0, help='fake one-way delay in ms added by GNS (round trip: twice this; default 0)')
    ap.add_argument('--loss', type=float, default=0, help='fake packet loss in percent, each way (default 0)')
    ap.add_argument('--host-leaves', type=int, default=0, metavar='FRAME', help='the host quits at this frame; the others must finish the game with the next packet router')
    ap.add_argument('--speed', type=int, default=0, help='game speed in logic frames per second: 30, 36, 45 or 60 (the LAN lobby setting; default 30)')
    ap.add_argument('--jitter', type=int, default=0, help='fake jitter in ms: mean extra delay per packet, each way (default 0)')
    ap.add_argument('--jobs', type=int, default=1, help='games at once (each runs <humans> instances; default 1)')
    ap.add_argument('--base-port', type=int, default=8100, help='first port; game n uses base + 10*n (default 8100)')
    ap.add_argument('--force-desync', type=int, default=0, metavar='FRAME',
                    help='self-test: the last player draws one extra random number on FRAME; every game must catch it')
    ap.add_argument('--trace', action='store_true', help='each instance writes <game>_p<n>.trace: one line a second with '
                    "run-ahead, the host's measured latency, stalled ms and GNS ping")
    ap.add_argument('--check', action='store_true', help='play every instance\'s replay back with -replay (determinism)')
    ap.add_argument('--out', help='output folder (default: <game>\\ZH2_runs\\net_<timestamp>)')
    args = ap.parse_args()

    args.exe = os.path.abspath(args.exe)
    if not os.path.isfile(args.exe):
        sys.exit(f'exe not found: {args.exe}')
    if not 2 <= args.humans <= 8:
        sys.exit('--humans must be 2-8')
    mod = os.path.abspath(args.mod) if args.mod != 'none' else 'none'
    out = os.path.abspath(args.out or os.path.join(GAME_DIR, 'ZH2_runs', 'net_' + datetime.datetime.now().strftime('%Y%m%d_%H%M%S')))
    os.makedirs(out, exist_ok=True)

    games = []
    seed = args.seed
    for m in args.map or [DEFAULT_MAP]:
        for ai in args.ai or [DEFAULT_AI]:
            if args.humans + len(ai.split(',')) > 8:
                sys.exit(f'too many slots: {args.humans} humans + {ai}')
            for _ in range(args.games):
                games.append({'map': m, 'ai': ai, 'seed': seed})
                seed += 1

    conditions = ', '.join(f'{k} {v}' for k, v in (('lag', args.lag), ('loss', args.loss), ('jitter', args.jitter), ('speed', args.speed)) if v) or 'no fake lag or loss'
    print(f'{len(games)} games of {args.humans} instances, {args.minutes} min each, {conditions}, {args.jobs} at a time -> {out}')
    results = []
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        futures = {pool.submit(play_game, args, mod, g, args.base_port + 10 * (n % 50), out): g for n, g in enumerate(games)}
        for n, f in enumerate(concurrent.futures.as_completed(futures), 1):
            g = futures[f]
            rows = f.result()
            results.append((g, rows))
            with open(os.path.join(out, 'results.jsonl'), 'a', encoding='utf-8') as fp:
                for r in rows:
                    fp.write(json.dumps(r) + '\n')
            print(f'[{n}/{len(games)}] seed {g["seed"]}: ' + ', '.join(
                f'p{r["player"]} {r["result"]}' + (f' stalled {r["stalledSeconds"]}s' if r.get('stalledSeconds') else '') for r in rows))

    replay_fails = []
    if args.check:
        print('replaying every instance\'s replay...')
        replays = [r['replay'] for _, rows in results for r in rows if os.path.isfile(r['replay'])]
        with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 2)) as pool:
            futures = {pool.submit(run, [args.exe, '-useCwd', '-headless', '-mod', mod, '-replay', p], args.minutes * 60 + 300): p for p in replays}
            for f in concurrent.futures.as_completed(futures):
                code, text = f.result()
                if code != 0:
                    mismatch = [l for l in text.splitlines() if 'Mismatch' in l or 'mismatch' in l]
                    replay_fails.append((os.path.basename(futures[f]), mismatch[0] if mismatch else text.strip()[-200:]))

    summary, ok = summarize(args, results, replay_fails)
    with open(os.path.join(out, 'summary.txt'), 'w', encoding='utf-8') as f:
        f.write(summary)
    print()
    print(summary)
    return 0 if ok else 1


def game_passed(rows):
    return all(r['result'] in ('done', 'win', 'left') and r.get('exit') == 0 for r in rows)


def summarize(args, results, replay_fails):
    results.sort(key=lambda gr: gr[0]['seed'])
    lines = []
    passed = [g for g, rows in results if game_passed(rows)]
    caught = [g for g, rows in results if any(r['result'] == 'mismatch' for r in rows)]
    if args.force_desync:
        lines.append(f'Desync self-test: {len(caught)} of {len(results)} games caught the forced desync')
    else:
        lines.append(f'Games passed: {len(passed)} of {len(results)}')
    all_rows = [r for _, rows in results for r in rows if 'frames' in r]
    if all_rows:
        stalls = [r['stalledSeconds'] for r in all_rows]
        lines.append(f'Per instance: stalled {statistics.mean(stalls):.1f} s on average (max {max(stalls):.1f}), '
                     f'run-ahead at the end {statistics.mean(r["runAhead"] for r in all_rows):.1f} frames '
                     f'(max seen {max(r["maxRunAhead"] for r in all_rows)}), '
                     f'out {statistics.mean(r["outBytesPerSecond"] for r in all_rows):.0f} B/s on average')
    lines.append('')
    lines.append(f'{"seed":>5} {"map":30} {"result":10} {"frames":>7} {"wall s":>7} {"stall s":>8} {"run-ahead":>9}  transport')
    for g, rows in results:
        for r in rows:
            if 'frames' in r:
                lines.append(f'{g["seed"]:5} {os.path.basename(g["map"])[:30]:30} p{r["player"]} {r["result"]:7} {r["frames"]:7} '
                             f'{r["wallSeconds"]:7.1f} {r["stalledSeconds"]:8.1f} {r["runAhead"]:4}/{r["maxRunAhead"]:<4}  {r["transport"]}')
            else:
                lines.append(f'{g["seed"]:5} {os.path.basename(g["map"])[:30]:30} p{r["player"]} {r["result"]:7} exit {r["exit"]}: {r.get("error", "")}')
        if any(r['result'] == 'mismatch' for r in rows):
            lines.append(f'  CRC mismatch on frame {max(r.get("frames", 0) for r in rows)}; state at that frame:')
            lines += dump_diff(rows)
    if args.check:
        lines.append('')
        if not any(os.path.isfile(r['replay']) for _, rows in results for r in rows):
            lines.append('Replays: none were saved.')
        elif replay_fails:
            lines.append(f'REPLAYS: {len(replay_fails)} replay(s) did not play back cleanly:')
            lines += [f'  {name}: {what}' for name, what in sorted(replay_fails)]
        else:
            lines.append('Replays: every instance\'s replay played back without a mismatch.')
    ok = (len(caught) == len(results)) if args.force_desync else (len(passed) == len(results) and not replay_fails)
    return '\n'.join(lines) + '\n', ok


if __name__ == '__main__':
    sys.exit(main())
