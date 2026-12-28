#!/bin/bash
# regen_check.sh -- genorder's check: in a build that generates the native code from the decomp (NATIVE_FROM=decomp, the
# default when the decomp snapshot is there), a generation that changes a unit's text must compile that unit's object
# again and link native_play with it in ONE make run. Before genorder make read the units' dates before the generation
# rewrote them (the objects' order-only prerequisite), counted the old objects as up to date and linked them: wt-dev's
# dev ca4dfaad native_play held the code of 107 units from before 40fae02e (the golden's MB 31 "environment" finding).
#
#   tools/native/regen_check.sh [build dir]     (default build/regen_check: a decomp-mode build of its own)
#
# 1. native_play built (an existing build dir: only what is out of date);
# 2. a generation forced (the build's own native/select.txt touched: no tracked file changes) with REGEN_CHECK_MARK
#    (the Makefile appends `// regen check: <mark>` to REGEN_CHECK_UNIT, default rwa_rwastreamcontai) and ONE make run:
#    the unit must hold the mark, its object must be newer than the unit, native_play newer than the object;
# 3. the same without the mark (the unit as generated again), checked the same way.
# B3SLOT: each make through "$B3SLOT build"; JOBS (default 8); MAKEFILE (default Makefile: another to check an older one).
# Last line: "regen_check: PASS ..." or "regen_check: FAIL ..."; exit 0 / 1.
set -u
cd "$(dirname "$0")/../.." || exit 1
B=${1:-build/regen_check}
U=${REGEN_CHECK_UNIT:-rwa_rwastreamcontai}
MF=${MAKEFILE:-Makefile}
mk() { if [ -n "${B3SLOT:-}" ]; then "$B3SLOT" build make -f "$MF" -j"${JOBS:-8}" NATIVE_FROM=decomp BUILD="$B" "$@"; else make -f "$MF" -j"${JOBS:-8}" NATIVE_FROM=decomp BUILD="$B" "$@"; fi; }
unit=$B/gen_native/units/$U.cpp obj=$B/gen_native_ps2/$U.o np=$B/native_play
step() {   # step <name> <mark or ""> : one forced generation, one make run, then the checks
  local name=$1 mark=$2 log=$B/regen_check.$1.log
  touch "$B/native/select.txt"
  mk ${mark:+REGEN_CHECK_MARK="$mark"} "$np" > "$log" 2>&1 || { echo "regen_check: FAIL $name: make failed ($log)"; exit 1; }
  grep -q '^gen_native: ' "$log" || { echo "regen_check: FAIL $name: no generation ran ($log)"; exit 1; }
  if [ -n "$mark" ]; then grep -qF "// regen check: $mark" "$unit" || { echo "regen_check: FAIL $name: $unit lacks the mark"; exit 1; }
  else ! grep -q '// regen check:' "$unit" || { echo "regen_check: FAIL $name: $unit still holds a mark"; exit 1; }; fi
  [ "$obj" -nt "$unit" ] || { echo "regen_check: FAIL $name: $obj is not newer than $unit (the old object counted as up to date)"; exit 1; }
  [ "$np" -nt "$obj" ] || { echo "regen_check: FAIL $name: $np was not linked after $obj"; exit 1; }
  echo "regen_check: $name: $U regenerated, compiled and linked in one make run"
}
echo "regen_check: building $np (NATIVE_FROM=decomp)"
mk "$np" > "$B.build.log" 2>&1 || { echo "regen_check: FAIL the first build ($B.build.log)"; exit 1; }
[ -f "$B/native/select.txt" ] && [ -f "$unit" ] || { echo "regen_check: FAIL $B has no decomp-mode generation (no $B/native/select.txt or $unit)"; exit 1; }
step marked "$(date +%s)-$$"
step restored ""
echo "regen_check: PASS a generation that changes a unit is compiled and linked in the same make run ($U, $B)"
