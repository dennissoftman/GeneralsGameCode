r"""ZH 2.0: LAN lobby test on one PC (multiplayer plan phase 4, MULTIPLAYER_PLAN.md section 13).

Starts several windowed instances with -zh2lanip 127.0.0.N and -zh2lantest (GameClient/ZH2LanTest.h):
the host creates a game in the real LAN lobby, the others join and accept, the host starts, everyone
plays the given game time. With --rounds 2 or more, everyone then quits to the score screen, presses OK
and must get back into the same room by itself for the next match.

The game needs its DLLs next to the exe, so the exe is copied into the game folder as
generalszh_lantest.exe for the run and deleted afterwards.

  python -I ZH2\tools\ZH2_mod\lan_runner.py --exe <dev>\GGC-net\build\win32\GeneralsMD\Release\generalszh.exe --humans 4 --seconds 30 --rounds 2

--direct: a direct IP game (phase 5). The host plays as 127.0.0.2, which listens on 127.0.0.1:8089; the
others type "127.0.0.1:8089", an address that isn't the one the host plays under, like a public IP.
"""
import argparse, json, os, shlex, shutil, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from zh2paths import GAME  # noqa: E402  (the Zero Hour install)
TEST_EXE = os.path.join(GAME, 'generalszh_lantest.exe')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--exe', required=True, help='the build to test')
    ap.add_argument('--humans', type=int, default=2)
    ap.add_argument('--seconds', type=int, default=30, help='game seconds per match')
    ap.add_argument('--rounds', type=int, default=1)
    ap.add_argument('--direct', action='store_true', help='join by IP instead of the game list')
    ap.add_argument('--host-args', default='', help='extra command line for the host (say "-mod <path>")')
    ap.add_argument('--join-args', default='', help='extra command line for the others')
    ap.add_argument('--spec', default='', help='more -zh2lantest keys for every instance, say "lag=150" (fake round-trip ms)')
    ap.add_argument('--expect-refused', choices=['joiner', 'host'],
                    help='another build or mod: pass when the joiner (or, with skipcheck, the host) refuses the join')
    ap.add_argument('--out', default=os.path.join(GAME, 'ZH2_runs', time.strftime('lan_%Y%m%d_%H%M%S')))
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    shutil.copyfile(a.exe, TEST_EXE)
    procs = []
    try:
        for i in range(a.humans):
            res = os.path.join(a.out, 'p%d.json' % i)
            spec = 'role=%s;humans=%d;name=P%d;seconds=%d;rounds=%d;result=%s' % (
                'host' if i == 0 else 'join', a.humans, i, a.seconds, a.rounds, res)
            spec += ';trace=%s' % os.path.join(a.out, 'p%d.trace' % i)
            if a.spec:
                spec += ';' + a.spec
            ip = '127.0.0.%d' % (i + 1)
            if a.direct:
                ip = '127.0.0.%d' % (i + 2)
                spec += ';direct=1' if i == 0 else ';connect=127.0.0.1:8089'
            if a.expect_refused:
                spec += ';timeout=40'
                if a.expect_refused == 'host' and i > 0:
                    spec += ';skipcheck=1'
            cmd = [TEST_EXE, '-win', '-xres', '800', '-yres', '600', '-noshellmap', '-nologo', '-noaudio',
                   '-zh2lanip', ip, '-zh2lantest', spec] + shlex.split(a.host_args if i == 0 else a.join_args, posix=False)
            procs.append(subprocess.Popen(cmd, cwd=GAME, stdout=open(os.path.join(a.out, 'p%d.out' % i), 'w'),
                                          stderr=subprocess.STDOUT, env=dict(os.environ, ZH2_NET_VERBOSE='1')))
            time.sleep(2 if i == 0 else 1)
        deadline = time.time() + (a.seconds + 200) * a.rounds + 200
        for p in procs:
            try:
                p.wait(timeout=max(1, deadline - time.time()))
            except subprocess.TimeoutExpired:
                p.kill()
    finally:
        for p in procs:
            if p.poll() is None:
                p.kill()
                p.wait()
        try:
            os.remove(TEST_EXE)
        except OSError:
            pass
    ok = True
    for i in range(a.humans):
        res = os.path.join(a.out, 'p%d.json' % i)
        r = json.load(open(res)) if os.path.exists(res) else {'result': 'no result'}
        ok = ok and r.get('result') == 'pass' and r.get('round') == a.rounds
        print('p%d %-5s round %s, %s frames, lobby %ss, %s %s' % (i, r.get('result'), r.get('round'), r.get('frames'),
              r.get('lobbySeconds'), r.get('transport', ''), r.get('detail', '')))
    if a.expect_refused:
        def traced(i, what):
            f = os.path.join(a.out, 'p%d.trace' % i)
            return os.path.exists(f) and what in open(f, errors='replace').read()
        if a.expect_refused == 'joiner':
            ok = all(traced(i, 'refused: other build') for i in range(1, a.humans))
        else:
            ok = traced(0, 'refused a join')
        print('refused as expected' if ok else 'NOT refused')
    print('PASS' if ok else 'FAIL', '-', a.out)
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
