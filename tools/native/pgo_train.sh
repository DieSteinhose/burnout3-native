#!/bin/bash
# pgo_train.sh -- r7 (2026-12-21): the training run of the profile-guided package build (docs/pgo.md). An instrumented
# native_play (make PGO=gen ...) plays the training scenarios offscreen with the release defaults -- the Crash event's
# gameplay, a race's gameplay and the car select tour's menus (tools/native/race_check.sh's own scripts) -- and the
# profile it writes lands in the PGO_DIR it was built with: GCC one .gcda per object (counts add up over the runs);
# clang .profraw files, merged here into <pgo dir>/b3.profdata (llvm-profdata: $LLVM_PROFDATA, else xcrun's or PATH's).
#
#   tools/native/pgo_train.sh <instrumented native_play> <pgo dir> [out dir]
#
# Needs B3_GAME_DIR and SAVES (race_check's). The profile is made from the game's own data: it stays outside git, as the
# golden does. Each scenario must PASS (an instrumented build runs the same code, only slower); exit 1 otherwise.
set -u
cd "$(dirname "$0")/../.." || exit 1
NP=${1:?usage: pgo_train.sh <instrumented native_play> <pgo dir> [out dir]}
PGO_DIR=${2:?usage: pgo_train.sh <instrumented native_play> <pgo dir> [out dir]}
OUT=${3:-build/pgo_train}
mkdir -p "$PGO_DIR" "$OUT"
export MOMENTS_DIR=${MOMENTS_DIR:-$PWD/tools/native/moments}   # (the scenarios' moments, as the golden plays them)
fail=0
for sc in crash race carselect; do
    line=$(env -u B3PORT_RENDER SCENARIO=$sc tools/native/race_check.sh "$NP" "$OUT/$sc" | tail -1)
    echo "pgo_train: $sc: ${line:0:100}"
    case $line in "race_check: PASS"*) ;; *) fail=1 ;; esac
done
if ls "$PGO_DIR"/*.profraw > /dev/null 2>&1; then   # clang: merge the raw profiles
    PD=${LLVM_PROFDATA:-}
    [ -z "$PD" ] && command -v xcrun > /dev/null && PD="xcrun llvm-profdata"
    [ -z "$PD" ] && PD=llvm-profdata
    $PD merge -o "$PGO_DIR/b3.profdata" "$PGO_DIR"/*.profraw || fail=1
fi
n=$(find "$PGO_DIR" \( -name '*.gcda' -o -name 'b3.profdata' \) | wc -l)
if [ "$fail" = 0 ] && [ "$n" -gt 0 ]; then
    echo "pgo_train: PASS profile in $PGO_DIR ($n files)"
else
    echo "pgo_train: FAIL (a scenario failed or no profile written: $n files in $PGO_DIR)"; exit 1
fi
