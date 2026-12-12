"""ZH 2.0 fork rule check (ZH2/FORK_GUIDELINES.md): upstream files only get short hooks tagged ZH2.

Lists every changed hunk in a file that also exists upstream whose added lines don't mention ZH2
(a `// ZH2:` tag, a zh2 function, a ZH2 type) anywhere in the hunk. It compares against the merge
base with the upstream branch.

Usage: python -I ZH2/tools/ci/check_hooks.py [--upstream origin/main] [--strict]
  --strict  exit 1 when something is listed (CI reports only, by default)
"""
import argparse
import re
import subprocess
import sys

SKIP = re.compile(r'^(ZH2/|\.github/README\.md$|\.github/workflows/zh2-|\.github/dependabot\.yml$|\.gitignore$|CLAUDE\.md$)')


def git(*args):
    return subprocess.run(('git',) + args, capture_output=True, text=True, encoding='utf-8', errors='replace', check=True).stdout


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--upstream', default='origin/main')
    ap.add_argument('--strict', action='store_true')
    a = ap.parse_args()
    base = git('merge-base', 'HEAD', a.upstream).strip()
    upstream_files = set(git('ls-tree', '-r', '--name-only', a.upstream).split('\n'))
    changed = [f for f in git('diff', '--name-only', '--diff-filter=M', base, 'HEAD').split('\n') if f]
    found = 0
    for f in changed:
        if SKIP.match(f) or f not in upstream_files:
            continue
        diff = git('diff', '-U0', base, 'HEAD', '--', f)
        for hunk in re.split(r'\n(?=@@ )', diff):
            if not hunk.startswith('@@'):
                continue
            added = [l[1:] for l in hunk.split('\n')[1:] if l.startswith('+')]
            if added and not any(re.search(r'zh2|ZH2|TheSuperHackers', l) for l in added):
                found += 1
                print('%s %s' % (f, hunk.split('\n')[0]))
    print('%d hunk(s) in upstream files without a ZH2 tag' % found)
    return 1 if (found and a.strict) else 0


if __name__ == '__main__':
    sys.exit(main())
