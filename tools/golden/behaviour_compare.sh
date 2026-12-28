#!/bin/bash
# behaviour_compare.sh -- the behaviour golden's cross-build check (architecture audit §4.2): two recordings of
# tools/golden/baseline.sh made by different builds (GCC and Clang, -O2 and -O1, Linux / Windows / macOS) compared on
# the behaviour items only -- the game-state digest per race frame (tools/golden/state_compare.py) -- never on the
# mechanism's (the trace, DMA / SIF / RW Audio logs, RAM, which a different compiler or OS may change without the game
# changing). Durations are reported, never failed.
#
#   tools/golden/behaviour_compare.sh <recording A> <recording B>
#
# One line per scenario ("behaviour: <s> state: PASS / FAIL / skip ..."), then "behaviour_compare: PASS <n> scenarios"
# or "behaviour_compare: FAIL <scenarios>"; exit 0 / 1. A scenario recorded in only one of the two is a FAIL.
set -u
A=${1:?usage: behaviour_compare.sh <recording A> <recording B>}
B=${2:?usage: behaviour_compare.sh <recording A> <recording B>}
here=$(dirname "$0")
fail="" n=0
for d in "$A"/*/; do
  s=$(basename "$d")
  [ -f "$d/verdict" ] || continue
  if [ ! -d "$B/$s" ]; then echo "behaviour: $s: FAIL not recorded in $B"; fail="$fail $s"; continue; fi
  r=$(python3 -I "$here/state_compare.py" "$A/$s" "$B/$s")
  echo "behaviour: $s state: $r"
  case $r in FAIL*) fail="$fail $s" ;; PASS*) n=$((n + 1)) ;; esac
  for it in sound audio flow input; do
    r=$(python3 -I "$here/state_compare.py" "$A/$s" "$B/$s" "$it")
    echo "behaviour: $s $it: $r"; case $r in FAIL*) fail="$fail $s:$it" ;; esac
  done
  if [ -f "$A/$s/save.txt" ] && [ -f "$B/$s/save.txt" ]; then
    if cmp -s "$A/$s/save.txt" "$B/$s/save.txt"; then echo "behaviour: $s save: PASS"; else echo "behaviour: $s save: FAIL"; fail="$fail $s:save"; fi
  fi
  if [ -f "$A/$s/saves.txt" ] && [ -f "$B/$s/saves.txt" ]; then   # (B3NATIVE_SAVE_DIGEST: each save completed, a replay's included)
    if cmp -s "$A/$s/saves.txt" "$B/$s/saves.txt"; then echo "behaviour: $s saves: PASS $(wc -l < "$A/$s/saves.txt") saves"
    else echo "behaviour: $s saves: FAIL"; fail="$fail $s:saves"; fi
  fi
  if [ -f "$A/$s/durations.txt" ] && [ -f "$B/$s/durations.txt" ] && ! cmp -s "$A/$s/durations.txt" "$B/$s/durations.txt"; then
    echo "behaviour: $s durations: differ (reported, not failed)"
  fi
done
if [ -n "$fail" ]; then echo "behaviour_compare: FAIL$fail"; exit 1; fi
echo "behaviour_compare: PASS $n scenarios' state digests equal"
