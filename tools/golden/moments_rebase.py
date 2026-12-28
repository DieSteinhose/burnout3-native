#!/usr/bin/env python3
"""moments_rebase.py -- a timeline re-recorded where the flow departs from it (tools/native/moments.h, REBASE).

  tools/golden/moments_rebase.py <reference timeline> <run's moments> <run's log> <out>

The run: race_check with MOMENTS_REBASE=1 and MOMENTS_REC_DIR, anchored to <reference timeline>; <run's moments> is the
file it wrote, <run's log> its native_play log ("moments: REBASE: departs after moment #m", and one "held to the
departure" line per event whose moment never came). The new timeline: the reference's first m moments as they are, then
the run's moments from its (m+1)th on, moved by moment #m's shift (its VBlank / poll in the run minus the reference's)
-- the frame the scripts' VBlanks are written in.

Exit 0: no moment re-recorded (the timeline is the reference's first m) and no event held: a strict run on <out>
repeats the rebase run. Exit 3: moments re-recorded or events held (listed): <out> is provisional -- an event written
after a re-recorded moment is tied to it on <out> (in the rebase run, to moment #m), so the strict run on <out> is
mandatory, and if it departs, rebase again from <out> (its own REBASE run and this tool) until it does not. Exit 1:
refused (the reason).
"""
import re
import sys


def read(path):
    out = []
    for line in open(path):
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        v, p, name = line.split()
        out.append((int(v), int(p), name))
    return out


def main():
    if len(sys.argv) != 5:
        print(__doc__, file=sys.stderr)
        sys.exit(1)
    ref, run, outp = read(sys.argv[1]), read(sys.argv[2]), sys.argv[4]
    log = open(sys.argv[3], errors='replace').read()
    d = re.search(r'moments: REBASE: departs after moment #(\d+)', log)
    if not d:
        sys.exit("moments_rebase: the log has no departure (moments: REBASE: departs ...): the timeline needs no rebase")
    m = int(d.group(1))
    held = re.findall(r'moments: REBASE: held to the departure: (.*)', log)
    if m > len(ref) or m > len(run):
        sys.exit(f"moments_rebase: m {m} beyond the reference ({len(ref)}) or the run ({len(run)})")
    for k in range(m):
        if ref[k][2] != run[k][2]:
            sys.exit(f"moments_rebase: moment #{k + 1} differs ({ref[k][2]} / {run[k][2]}): not the run of this reference")
    dv, dp = (run[m - 1][0] - ref[m - 1][0], run[m - 1][1] - ref[m - 1][1]) if m > 0 else (0, 0)
    new = ref[:m] + [(v - dv, p - dp, n) for v, p, n in run[m:]]
    for v, p, n in new:
        if v < 0 or p < 0:
            sys.exit(f"moments_rebase: {n} would come at VBlank {v}, poll {p}: before the boot")
    for a, b in zip(new, new[1:]):
        if b[0] < a[0] or b[1] < a[1]:
            sys.exit(f"moments_rebase: {b[2]} would come before {a[2]}")
    with open(outp, 'w') as f:
        f.write("# b3moments 1 (tools/native/moments.h): <vblank> <poll> <name>\n")
        for v, p, n in new:
            f.write(f"{v} {p} {n}\n")
    print(f"moments_rebase: {outp}: {m} moments kept, {len(run) - m} re-recorded (shift {dv:+d} VBlanks, {dp:+d} polls)")
    for h in held:
        print(f"moments_rebase: held: {h}")
    if held or len(run) > m:
        print(f"moments_rebase: {len(held)} event(s) held to the departure, {len(run) - m} moment(s) re-recorded: {outp} is "
              f"provisional -- run the strict check on it (mandatory); if it departs, rebase again from {outp}")
        sys.exit(3)


if __name__ == '__main__':
    main()
