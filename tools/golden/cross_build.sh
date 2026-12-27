#!/bin/bash
# cross_build.sh -- the behaviour golden's cross-build check (architecture audit §8.2 stage 0 item 3): a native_play
# built by another compiler or for another OS records the behaviour items (tools/golden/baseline.sh, the trace and the
# rate runs left out), then they are compared with a reference recording of the same tree (tools/golden/behaviour_compare.sh:
# state, sound, audio, flow, save; the mechanism's items -- RAM, DMA / SIF / RW Audio logs -- may differ by build and
# are not compared).
#
#   tools/golden/cross_build.sh <native_play> <out dir> [<reference recording>]
#
#   native_play   Linux (GCC, clang), macOS (the app's Contents/MacOS/native_play or build/mac's), or from WSL a
#                 Windows native_play.exe (run through tools/golden/winexec.sh: its paths and B3* variables translated;
#                 <out dir> then on a Windows drive, /mnt/c/..., and B3PORT_USER_DIR a scratch folder)
#   reference     a recording of the same tree by the reference build (Linux GCC): baseline.sh's or this script's;
#                 only the behaviour files of the scenarios recorded here are read (a copy of those few files is enough)
#   SCENARIOS     default: race takedown crash roadrage multiplayer carselect (a race of each kind, split screen, a tour)
#   B3_GAME_DIR, SAVES   as race_check.sh (on a Mac: the disc folder and a copy of the test card)
#
# Writes <out dir>/report.txt (the build, the machine, every comparison line) and ends with behaviour_compare's verdict:
# "behaviour_compare: PASS <n> scenarios" or "... FAIL <scenarios>"; without a reference, "cross_build: recorded <out>".
# A Windows .exe (or EFFECTS_SHOT=1; EFFECTS_SHOT=0: never) also checks the effects layer on the real GPU (below).
# Runs on bash 3.2 (a Mac's) with python3 (the Xcode command line tools').
#
# A batch's acceptance across builds (a change to code generation, guest memory, the platform layer or a compiler
# flag; before it is merged and before a release), each against the same tree's Linux GCC build:
#   1. this script with a clang build and with the Windows native_play.exe (and on a Mac, the app's native_play),
#      given a reference recording of the same tree: "behaviour_compare: PASS <n> scenarios"
#   2. tools/golden/replay_library.sh check <native_play> <library> <out dir>: every released version's replays still
#      play to the same behaviour
#   3. optional, on Linux: tools/golden/arm_check.sh <native_play> <library> <out dir> 1.5.2-race -- the same replay
#      on AArch64 (built with the project's clang, played under qemu-aarch64) equal on every behaviour item ("arm_check:
#      PASS 1 replays equal on ARM and x86"); about 10 minutes of qemu after the aarch64 build; leave the entries out
#      for its three default replays (race, crash, split screen) on a bigger change
#   (tools/golden/soak.sh, the long replay soak under load, is a separate and much longer run.)
set -u
cd "$(dirname "$0")/../.." || exit 1
NP=${1:?usage: cross_build.sh <native_play> <out dir> [<reference recording>]}
OUT=${2:?usage: cross_build.sh <native_play> <out dir> [<reference recording>]}
REF=${3:-}
case $NP in /*) ;; *) NP=$PWD/$NP ;; esac
case $OUT in /*) ;; *) OUT=$PWD/$OUT ;; esac
case $NP in *.exe) export RC_WRAP=${RC_WRAP:-$PWD/tools/golden/winexec.sh} ;; esac
export SCENARIOS=${SCENARIOS:-race takedown crash roadrage multiplayer carselect}
mkdir -p "$OUT"
# (TRACE "," : no trace groups -- an empty TRACE takes baseline.sh's default)
TRACE="," RATE_RUNS=0 JOBS=1 tools/golden/baseline.sh "$NP" "$OUT" | tail -1
{
  echo "cross_build $(date -u +%Y-%m-%dT%H:%M:%SZ) on $(uname -s) $(uname -m)"
  cat "$OUT/build.txt" 2>/dev/null
  for s in $SCENARIOS; do gzip -dc "$OUT/$s/native_play.log.gz" 2>/dev/null | head -1; break; done
  for s in $SCENARIOS; do echo "$s: $(cat "$OUT/$s/verdict" 2>/dev/null | cut -c1-120)"; done
} > "$OUT/report.txt"
# effects on a real GPU (after the playerdefaults finding): playerdefaults' shots leave the effects layer out
# because lavapipe (the WSL machines' software Vulkan) draws it differently from identical input, depending on what it
# drew before and on the load; on a real GPU it must not. A Windows .exe (or EFFECTS_SHOT=1; 0: never) runs the
# playerdefaults route with every effect on, twice at once (the load) -- after the golden's shot list and alone -- and
# the pause frame (poll 12100) must be the same image in both.
prc=0
if [ "${EFFECTS_SHOT:-}" = 1 ] || { [ -z "${EFFECTS_SHOT:-}" ] && case $NP in *.exe) true ;; *) false ;; esac; }; then
  pids=""
  for list in 8800,9300,9800,10200,10400,12100 12100; do
    d=$OUT/effects_${list%%,*}
    rm -rf "$d"
    # (the playerdefaults route: its own timeline, as baseline.sh runs it -- on race's the pause pages come after its last
    #  moment and the run stops there, so no pause frame)
    env -u B3_PARTICLES B3NATIVE_EXTRAS= SCENARIO=race MOMENTS_NAME=playerdefaults STRICT=1 SHOTS=$list EXTRA_KEYS=22000:41:1,22010:41:0,22300:41:1,22310:41:0 \
      tools/native/race_check.sh "$NP" "$d" > "$d.txt" 2>&1 &
    pids="$pids $!"
  done
  wait $pids
  ph=""
  for d in "$OUT/effects_8800" "$OUT/effects_12100"; do
    ph="$ph $( (sha256sum "$d/shots/live_12100_0.png" 2>/dev/null || shasum -a 256 "$d/shots/live_12100_0.png" 2>/dev/null) | cut -c1-16)"
  done
  set -- $ph
  if [ $# != 2 ]; then   # (a check that took no picture is no check)
    for d in "$OUT/effects_8800" "$OUT/effects_12100"; do
      [ -f "$d/shots/live_12100_0.png" ] || echo "cross_build: effects on this GPU: FAIL no pause frame (poll 12100) in $(basename "$d"): $(tail -1 "$d.txt" | cut -c1-200)"
    done
    prc=1
  elif [ "$1" = "$2" ]; then echo "cross_build: effects on this GPU: PASS the pause frame the same in both runs at once ($1)"
  else echo "cross_build: effects on this GPU: FAIL the pause frame differs (${ph# }): the GPU's effects output depends on what it drew before or on the load"; prc=1; fi
fi 2>&1 | tee -a "$OUT/report.txt"
grep -q "effects on this GPU: FAIL" "$OUT/report.txt" && prc=1
if [ -z "$REF" ]; then echo "cross_build: recorded $OUT (no reference given)" | tee -a "$OUT/report.txt"; exit "$prc"; fi
tools/golden/behaviour_compare.sh "$OUT" "$REF" | tee -a "$OUT/report.txt" | grep -v ': PASS\|: skip' ; rc=${PIPESTATUS[0]}
tail -1 "$OUT/report.txt"
[ "$prc" = 0 ] || rc=1
exit "$rc"
