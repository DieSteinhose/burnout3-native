#!/bin/bash
# soak.sh -- the replay soak (architecture audit §3.6 / §8.4 batch D: "plan a long replay soak"): the old-replay library
# (tools/golden/replay_library.sh) played again and again while the machine around the game changes, every pass compared
# with the library's expected files. The game runs on virtual time, so none of these may change a behaviour item; a pass
# that parts is a nondeterminism (a host-timing dependence) and names its first differing tick and item.
#
#   tools/golden/soak.sh <native_play> <library> <out dir> [passes]      (passes: of every mode, default 1)
#
# Modes (SOAK_MODES, default all, in this order):
#   plain    the library as replay_library.sh check plays it
#   pair     two checks at once (two copies of the game competing for the machine)
#   hog      a check beside SOAK_HOG (default 2) busy threads at nice 19 (bounded: the other users of the machine first)
#   narrow   a check pinned to two CPUs (taskset -c 0,1) with B3_AUTO_CAP_THREADS=2: the port's automatic choices taken
#            as on a two-thread machine (the sound mix on the game's thread, the frame threads ...)
#   lp1      a check with LP_NUM_THREADS=1 (the software Vulkan driver on one thread: the renderer's timing moved)
# SOAK_ONLY="<pattern> ...": only the library entries matching (shell patterns on "<release>-<scenario>", e.g. "1.5.2-*"
# or "*-race *-crash"), through a library of links made in <out dir>/lib.
# SOAK_INJECT=1 (the harness's own check): one pass of plain gets B3NATIVE_TEST_NUDGE_RANDOM at a random tick of race 1
# -- that pass must FAIL its state in the race window holding that tick; the soak then reports "FAIL (injected ...)",
# as expected.
# B3SLOT (e.g. local.env's machine slot tool): each check started through "$B3SLOT run" (pair: two of them at once);
# unset: run directly. B3_GAME_DIR as race_check.sh. One line per check ("soak: pass <n> <mode>: PASS ... / FAIL ..."),
# then "soak: PASS <n> checks of <m> replays" or "soak: FAIL <checks>"; exit 0 / 1.
set -u
cd "$(dirname "$0")/../.." || exit 1
NP=${1:?usage: soak.sh <native_play> <library> <out dir> [passes]}
LIB=${2:?usage: soak.sh <native_play> <library> <out dir> [passes]}
OUT=${3:?usage: soak.sh <native_play> <library> <out dir> [passes]}
PASSES=${4:-1}
MODES=${SOAK_MODES:-plain pair hog narrow lp1}
case $NP in /*) ;; *) NP=$PWD/$NP ;; esac
case $OUT in /*) ;; *) OUT=$PWD/$OUT ;; esac
mkdir -p "$OUT"
case $LIB in /*) ;; *) LIB=$PWD/$LIB ;; esac
if [ -n "${SOAK_ONLY:-}" ]; then   # (a library of links to the matching entries)
  sub=$OUT/lib; rm -rf "$sub"; mkdir -p "$sub/replays" "$sub/expected"
  for rp in "$LIB"/replays/*.b3replay; do
    e=$(basename "$rp" .b3replay)
    set -f   # (the patterns split, not expanded against the current folder)
    for pat in $SOAK_ONLY; do
      # shellcheck disable=SC2254
      case $e in $pat) ln -s "$rp" "$sub/replays/" && ln -s "$LIB/expected/$e" "$sub/expected/$e"; break ;; esac
    done
    set +f
  done
  LIB=$sub
fi
n_rep=$(ls "$LIB"/replays/*.b3replay 2>/dev/null | wc -l)
[ "$n_rep" -gt 0 ] || { echo "soak: FAIL no replays in $LIB"; exit 1; }
slot() { if [ -n "${B3SLOT:-}" ]; then "$B3SLOT" run "$@"; else "$@"; fi; }
check() {   # check <out dir> [env ...]: one library check, its verdict line printed
  local d=$1; shift
  slot env "$@" tools/golden/replay_library.sh check "$NP" "$LIB" "$d" > "$d.log" 2>&1
  local v; v=$(tail -1 "$d.log")
  case $v in "behaviour_compare: PASS"*) echo "PASS ${v#behaviour_compare: PASS }" ;;
    *) echo "FAIL $(grep -m1 ': FAIL' "$d.log" | cut -c1-160)" ;; esac
}
fail="" n=0 injected=""
for p in $(seq 1 "$PASSES"); do
  for m in $MODES; do
    d=$OUT/p$p-$m; rm -rf "$d" "$d"-b
    case $m in
      plain)
        if [ "${SOAK_INJECT:-0}" = 1 ] && [ -z "$injected" ]; then
          t=$((RANDOM % 1000 + 300)); injected="p$p tick $t"
          r=$(check "$d" B3NATIVE_TEST_NUDGE_RANDOM="1:$t")
        else r=$(check "$d"); fi ;;
      pair)
        check "$d" > "$d.r1" & a=$!
        check "$d-b" > "$d.r2" & b=$!
        wait "$a" "$b"
        r="$(cat "$d.r1") | second copy: $(cat "$d.r2")"
        case $(cat "$d.r2") in FAIL*) r="FAIL $r" ;; esac ;;
      hog)
        hogs=()
        for _ in $(seq 1 "${SOAK_HOG:-2}"); do nice -n 19 bash -c 'while :; do :; done' & hogs+=($!); done
        r=$(check "$d")
        kill "${hogs[@]}" 2>/dev/null; wait "${hogs[@]}" 2>/dev/null ;;
      narrow) r=$(check "$d" B3_AUTO_CAP_THREADS=2 taskset -c 0,1) ;;
      lp1) r=$(check "$d" LP_NUM_THREADS=1) ;;
      *) r="FAIL unknown mode $m" ;;
    esac
    n=$((n + 1))
    echo "soak: pass $p $m: $r"
    case $r in FAIL*) fail="$fail p$p-$m" ;; esac
  done
done
if [ -n "$injected" ]; then   # (the pass must FAIL its state in the race window holding the injected tick)
  t=${injected##* }; w=$((t / 100 * 100))
  if grep -q "state: FAIL.*first differing window r1:t$w-" "$OUT"/p*-plain.log 2>/dev/null; then
    echo "soak: FAIL (injected at $injected, as expected: the harness saw the part in window r1:t$w)"; exit 1
  fi
  echo "soak: FAIL the injected part ($injected) was NOT seen in window r1:t$w: the harness is blind"; exit 2
fi
if [ -n "$fail" ]; then echo "soak: FAIL$fail"; exit 1; fi
echo "soak: PASS $n checks of $n_rep replays"
