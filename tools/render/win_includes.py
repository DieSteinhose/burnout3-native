#!/usr/bin/env python3
# win_includes.py -- the repo files the Windows render programs' sources include (tools/render/build_win.sh stages them;
# winstage: its stage was by hand, and a header a launcher file newly included from outside the staged folders --
# tools/native/records_board.h -- broke a fresh stage's build).
#
#   win_includes.py [--check] [-I<dir>]... <source>...    (paths relative to the repo root, the current directory)
#
# Prints, one per line, every repo file reachable from the sources by #include (the sources themselves too): "..."
# first beside the including file, then in the -I folders; <...> in the -I folders only. Every #include is followed,
# whatever #if it is under (a superset: staging a header a branch never reads costs nothing). A file outside the repo
# (SDL's headers, the system's) is not printed.
# --check: also fails when a "..." include resolves nowhere (the scan would stage too little) or an #include names a
# macro (the scan cannot follow it); make test runs it on the render programs' sources.
import os
import re
import sys

INC = re.compile(r'^\s*#\s*include\s*(?:"([^"]+)"|<([^>]+)>|(\S+))', re.M)


def main(argv):
    check = False
    dirs, srcs = [], []
    for a in argv:
        if a == '--check':
            check = True
        elif a.startswith('-I'):
            dirs.append(a[2:])
        else:
            srcs.append(a)
    root = os.path.realpath('.')

    def inside(p):
        r = os.path.realpath(p)
        return r == root or r.startswith(root + os.sep)

    seen, out, bad = set(), [], []
    todo = [os.path.normpath(s) for s in srcs]
    for s in todo:
        if not os.path.isfile(s):
            print(f'win_includes: no source {s}', file=sys.stderr)
            return 1
    while todo:
        f = todo.pop()
        if f in seen:
            continue
        seen.add(f)
        out.append(f)
        try:
            text = open(f, encoding='utf-8', errors='replace').read()
        except OSError as e:
            print(f'win_includes: {f}: {e}', file=sys.stderr)
            return 1
        for q, a, m in INC.findall(text):
            if m:
                bad.append(f'{f}: #include {m} (a macro: not followed)')
                continue
            name = q or a
            cands = ([os.path.join(os.path.dirname(f), name)] if q else []) + [os.path.join(d, name) for d in dirs]
            hit = next((os.path.normpath(c) for c in cands if os.path.isfile(c)), None)
            if hit is None:
                if q:
                    bad.append(f'{f}: #include "{name}" found nowhere')
                continue
            if inside(hit):
                todo.append(os.path.relpath(os.path.realpath(hit), root))
    for p in sorted(out):
        print(p)
    if check and bad:
        for b in bad:
            print('win_includes: ' + b, file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
