#!/bin/bash
# unclean_check.sh -- robust: a run that does not end cleanly is counted as such, whichever way it ends, so the launcher
# and the next start offer safe mode after b3settings::kSafeModeAfter (2) of them in a row; and a slow way out is no hang.
# Offscreen runs of native_play --strict with B3NATIVE_TEST_STOP (native_play.cpp: the stop paths' test switches) and a
# settings file of their own (--settings: run_state.ini beside it, kept as a window run keeps it). From a clean state,
# for each way:
#   throw   an exception out of the game's code (VBlank 300): "the game stopped on an error", the run marked unclean
#   hang    the window closed and the game's thread stopped (VBlank 300): "NOT RESPONDING" after 20 s without a VBlank,
#           the run marked unclean, the process ended (exit 3)
#   early   a mod's files stop the program before the renderer starts (an exception nothing catches: the crash path)
# two runs of it in a row, then a third start: its start must say it is a safe one, and the launcher's "Last run" line
# (b3launcher --last-run) must say the next start uses safe mode. Then:
#   slowquit  the game ends, its window closed, and its way out takes 30 s (more than the hang's 20): a clean end
#
#   tools/native/unclean_check.sh [native_play] [out dir]      (default build/native_play, build/unclean_check)
#   Environment: B3_GAME_DIR (the disc folder, default data/game); LAUNCHER (default: b3launcher beside native_play).
# Last line: "unclean_check: PASS ..." or "unclean_check: FAIL <why>"; exit 0 / 1. One native_play at a time.
set -u
NP=${1:-build/native_play}
OUT=${2:-build/unclean_check}
GAME=${B3_GAME_DIR:-data/game}
LAUNCHER=${LAUNCHER:-$(dirname "$NP")/b3launcher}
case $OUT in /*) ;; *) OUT=$PWD/$OUT ;; esac
fail() { echo "unclean_check: FAIL $*"; exit 1; }
[ -x "$NP" ] || fail "no $NP"
[ -x "$LAUNCHER" ] || fail "no $LAUNCHER"
rm -rf "$OUT"
mkdir -p "$OUT/mods/check-mod/data"
printf '[mod]\nid = check-mod\nversion = 1\napi = 3\nname = Check mod\n' > "$OUT/mods/check-mod/mod.ini"
printf 'check\n' > "$OUT/mods/check-mod/data/CHECK.TXT"
why=""
n=0
# run <name> <B3NATIVE_TEST_STOP> [mods]: one start; its exit code in $OUT/<name>.rc, its log in $OUT/<name>.log
run() {
  local name=$1 stop=$2 mods=${3:-}
  n=$((n + 1))
  local MODARGS=()
  [ -n "$mods" ] && MODARGS=(--mods check-mod --mods-dir "$OUT/mods")
  env -u B3NATIVE_MODS B3NATIVE_TEST_STOP="$stop" B3NATIVE_SAVES_ROOT="$OUT/card" B3NATIVE_CARD_PRESENT_VBLANK=0 \
    B3NATIVE_MAX_VBLANKS=600 B3NATIVE_STALL_S=0 \
    "$NP" --game "$GAME" --offscreen --no-pace --strict "${MODARGS[@]}" \
    --render-args "--offscreen-live $OUT/shots --settings $OUT/pc_settings.ini" > "$OUT/$name.log" 2>&1
  echo $? > "$OUT/$name.rc"
}
state() { tr '\n' ' ' < "$OUT/run_state.ini" | grep -o 'running = [0-9]* unclean = [0-9]*'; }
last_run() { "$LAUNCHER" --last-run "$OUT/run_state.ini" 2>&1 | grep -o 'last run: .*'; }
clean_state() { printf 'running = 0\nunclean = 0\n' > "$OUT/run_state.ini"; }
mkdir -p "$OUT/card" "$OUT/shots"
printf 'version = 4\n' > "$OUT/pc_settings.ini"

for way in throw hang early; do
  clean_state
  for k in 1 2; do
    case $way in
      throw) run "$way$k" throw:300 ;;
      hang)  run "$way$k" hang:300 ;;
      early) run "$way$k" early mods ;;
    esac
    L=$OUT/$way$k.log
    rc=$(cat "$OUT/$way$k.rc")
    st=$(state)
    case $way in
      throw) grep -q '^native_play: the game stopped on an error: test (B3NATIVE_TEST_STOP=throw)' "$L" || why="$why; $way$k: no error line" ;;
      hang)  grep -q '^native_play: NOT RESPONDING: the game did not end after the renderer ended (no VBlank for 20 s)' "$L" || why="$why; $way$k: no NOT RESPONDING line"
             [ "$rc" = 3 ] || why="$why; $way$k: exit $rc, not 3" ;;
      early) grep -q 'test (B3NATIVE_TEST_STOP=early)' "$L" || why="$why; $way$k: the early stop did not happen"
             grep -q 'native_play: renderer ended' "$L" && why="$why; $way$k: the renderer ran" ;;
    esac
    [ "$st" = "running = 1 unclean = $((k - 1))" ] || why="$why; $way$k: run_state.ini says '$st', not 'running = 1 unclean = $((k - 1))'"
    echo "unclean_check: $way$k: exit $rc; run state: $st; $(last_run)"
  done
  lr=$(last_run)
  case $lr in "last run: safe-next "*) ;; *) why="$why; after two $way runs the launcher says '$lr', not safe mode next" ;; esac
  run "$way-next" slowquit:0
  grep -q 'native_play: TEST: run state .*: 2 unclean runs before this one: this start is a safe one (safe mode)' "$OUT/$way-next.log" ||
    why="$why; the start after two $way runs is not a safe one ($(grep -o '[0-9]* unclean runs before this one: .*' "$OUT/$way-next.log"))"
  echo "unclean_check: $way: the next start: $(grep -o '[0-9]* unclean runs before this one: .*' "$OUT/$way-next.log")"
done

# a slow way out after the window closed is no hang
clean_state
run slowquit slowquit:30000
L=$OUT/slowquit.log
rc=$(cat "$OUT/slowquit.rc")
grep -q 'NOT RESPONDING' "$L" && why="$why; slowquit: taken for a hang"
grep -q 'native_play: TEST: run state: this run ended cleanly' "$L" || why="$why; slowquit: not ended cleanly"
[ "$rc" = 0 ] || why="$why; slowquit: exit $rc"
[ "$(state)" = "running = 0 unclean = 0" ] || why="$why; slowquit: run_state.ini says '$(state)'"
echo "unclean_check: slowquit (30 s on the way out): exit $rc; run state: $(state); $(last_run)"

if [ -n "$why" ]; then echo "unclean_check: FAIL ${why#; } (logs in $OUT)"; exit 1; fi
echo "unclean_check: PASS an error, a hang after the window closed and a stop before the renderer each counted unclean; after two in a row the launcher and the next start take safe mode; a 30 s way out is a clean end ($n runs; logs in $OUT)"
