#!/bin/bash
# mutation_check.sh -- the behaviour golden proves it notices (architecture audit §4.2; review): the race scenario
# recorded three times with the game-state digest (tools/native/state_digest.h) -- untouched, with one extra steering
# press for KEY_VBLANKS VBlanks at KEY_AT, and with one bit of the game's random state flipped after race 1's tick
# NUDGE_AT (native_play B3NATIVE_TEST_NUDGE_RANDOM) -- and each disturbed digest must part from the untouched one within
# WITHIN ticks of its disturbance (the key: of the tick the untouched run had reached at that VBlank). A digest that does
# not part is not covering what the list says.
#
#   tools/golden/mutation_check.sh <native_play> <out dir>
#
# KEY_AT (22000: mid-race -- the race scenario races from VBlank ~20800 to 23400), KEY_SCANCODE (80: left arrow), KEY_VBLANKS (4), NUDGE_AT (1000: race 1's tick), WITHIN (2).
# Environment as race_check.sh (B3_GAME_DIR, SAVES). Last line: "mutation_check: PASS ..." or "mutation_check: FAIL ...".
set -u
cd "$(dirname "$0")/../.." || exit 1
NP=${1:?usage: mutation_check.sh <native_play> <out dir>}
OUT=${2:?usage: mutation_check.sh <native_play> <out dir>}
case $NP in /*) ;; *) NP=$PWD/$NP ;; esac
case $OUT in /*) ;; *) OUT=$PWD/$OUT ;; esac
KEY_AT=${KEY_AT:-22000} KEY_SCANCODE=${KEY_SCANCODE:-80} KEY_VBLANKS=${KEY_VBLANKS:-4} NUDGE_AT=${NUDGE_AT:-1000} WITHIN=${WITHIN:-2}
mkdir -p "$OUT"
run() {   # run <name> <env words...>
  local d=$OUT/$1; shift
  rm -rf "$d"; mkdir -p "$d"
  env "$@" SCENARIO=race STRICT=1 B3NATIVE_STATE_DIGEST="$d/state.raw" B3NATIVE_INPUT_DIGEST="$d/input.raw" tools/native/race_check.sh "$NP" "$d/rc" > "$d/rc.txt" 2>&1
  echo "mutation_check: $(basename "$d"): $(tail -1 "$d/rc.txt" | cut -c1-100)"
}
run base
run key EXTRA_KEYS="$KEY_AT:$KEY_SCANCODE:1,$((KEY_AT + KEY_VBLANKS)):$KEY_SCANCODE:0"
run nudge B3NATIVE_TEST_NUDGE_RANDOM="1:$NUDGE_AT"
python3 -I - "$OUT" "$KEY_AT" "$NUDGE_AT" "$WITHIN" <<'PY'
import sys
out, key_at, nudge_at, within = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
def lines(name):
    r = []
    for l in open('%s/%s/state.raw' % (out, name)):
        w = l.split()
        if len(w) >= 4 and w[1].startswith('t') and w[2].startswith('v'):
            r.append(((w[0], int(w[1][1:])), int(w[2][1:]), dict(x.split('=', 1) for x in w[3:] if '=' in x)))   # (the p<frames> word: not an item)
    return r
base = lines('base')
fail = []
# (scensweep: the race scenario's keys -- EXTRA_KEYS too -- are tied to its timeline's moments, each moved by the shift of
#  the moment before it: the key lands at KEY_AT plus the key run's shift there, ~90 VBlanks earlier on the logical
#  schedule's front end; the base run's tick is looked up at that VBlank)
import re
shift = 0
try:
    drift = []
    for l in open('%s/key/rc/native_play.log' % out, errors='replace'):
        m = re.search(r'moments: drift #\d+ \S+: VBlank (\d+) \(reference (\d+), ([+-]?\d+)\)', l)
        if m: drift.append((int(m.group(2)), int(m.group(3))))
    for ref, dv in sorted(drift):
        if ref <= key_at: shift = dv
except OSError:
    pass
key_tick = next((k for k, v, _ in base if v >= key_at + shift), None)
print('mutation_check: key: KEY_AT %d, moved %+d by the timeline: VBlank %d' % (key_at, shift, key_at + shift))
for name, at in (('key', key_tick), ('nudge', ('r1', nudge_at))):
    other = lines(name)
    idx = {k: i for i, (k, v, _) in enumerate(base)}
    first, items = None, []
    for x, y in zip(base, other):
        if x[0] != y[0] or x[2] != y[2]:
            first, items = x[0], [k for k in x[2] if k != 'all' and x[2].get(k) != y[2].get(k)]
            break
    ok = first is not None and at in idx and first in idx and 0 <= idx[first] - idx[at] <= within
    print('mutation_check: %s: disturbed at %s, the digest parts at %s (%s): %s' %
          (name, '%s t%d' % at if at else None, '%s t%d' % first if first else None, ' '.join(items) or '-', 'ok' if ok else 'NOT WITHIN %d TICKS' % within))
    if not ok:
        fail.append(name)
    # (input, batch B: the key must show in the pad reads within the same ticks; the nudge -- the game's random state,
    # not a pad -- must leave them equal)
    def reads(n):
        try:
            return [(l.split()[0], int(l.split()[1][1:]), l.split()[2:]) for l in open('%s/%s/input.raw' % (out, n)) if l.split()[1:2] and l.split()[1].startswith('t')]
        except OSError:
            return None
    ra, rb = reads('base'), reads(name)
    if ra is None or rb is None:
        print('mutation_check: %s: input: no pad reads recorded' % name); fail.append(name + ':input'); continue
    fi = next(((x[0], x[1]) for x, y in zip(ra, rb) if x != y), None) or (None if len(ra) == len(rb) else ('end', 0))
    if name == 'key':
        iok = fi is not None and fi in idx and at in idx and 0 <= idx[fi] - idx[at] <= within
        print('mutation_check: key: input: the pad reads part at %s: %s' % ('%s t%d' % fi if fi else None, 'ok' if iok else 'NOT WITHIN %d TICKS' % within))
    else:
        iok = fi is None
        print('mutation_check: nudge: input: %s' % ('the pad reads equal: ok' if iok else 'the pad reads part at %s t%d: NOT EXPECTED' % fi))
    if not iok:
        fail.append(name + ':input')
print('mutation_check: %s' % ('FAIL ' + ' '.join(fail) if fail else 'PASS both disturbances seen within %d ticks' % within))
PY
