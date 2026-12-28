#!/bin/bash
# determinism_check.sh -- does this computer play the game exactly as the reference PC did? (the rollback study's
# measurement 4 on another machine: two-player sessions in lockstep need every copy to give the same game from the same
# inputs). It plays a replay recorded on the reference PC (the two-player race: its inputs, memory card and game-side
# options are all in the file) and reads native_play's own verdict: every checkpoint (a hash of guest RAM every few
# VBlanks) must match the recording's.
#
#   ./determinism_check.sh [replay file] [game folder or disc image]
#
# The replay: the first argument, else the one *.b3replay file beside this script. The game: the second argument, else
# the launcher's choice (game_dir in its launcher.ini). native_play: $NATIVE_PLAY, else beside this script, else in
# "Burnout 3 Native.app" (/Applications or ~/Applications). Nothing of the player's is touched: the run uses a throwaway
# user folder (removed at the end) and the replay's own copy of its memory card.
#
# Last line: "determinism_check: PASS ..." or "determinism_check: FAIL <why>". A result file
# determinism-result-<date>.txt is written beside this script (the verdict and the run's log): send that one back.
# Exit 0 PASS, 1 FAIL. Runs with macOS's own bash 3.2 (no GNU-only options).
set -u
here=$(cd "$(dirname "$0")" && pwd)
stamp=$(date +%Y%m%d-%H%M%S)
result="$here/determinism-result-$stamp.txt"
verdict() {   # verdict <PASS|FAIL> <text>: the last line, and the result file's head
  {
    echo "determinism_check: $1 $2"
    echo "computer: $(uname -sm); $(sw_vers -productVersion 2>/dev/null || uname -r)"
    echo "native_play: $NP"
    echo "replay: $replay"
    echo "game: $game"
    echo "----- the run's log -----"
    [ -f "$log" ] && cat "$log"
  } > "$result"
  echo "determinism_check: $1 $2"
  echo "(the result: $result -- send this file back)"
  [ -n "${tmp:-}" ] && rm -rf "$tmp"
  [ "$1" = PASS ] && exit 0 || exit 1
}
log=""; NP=""; replay=""; game=""; tmp=""

# the replay
replay=${1:-}
if [ -z "$replay" ]; then
  n=0
  for f in "$here"/*.b3replay; do [ -f "$f" ] && { replay=$f; n=$((n + 1)); }; done
  [ $n -eq 1 ] || verdict FAIL "give the replay file: none or more than one *.b3replay beside this script"
fi
[ -f "$replay" ] || verdict FAIL "no replay file at $replay"

# the game: the argument, else the launcher's game_dir (a leading ~ is the home folder)
game=${2:-}
if [ -z "$game" ]; then
  for ini in "$HOME/Library/Application Support/b3port/launcher.ini" "$HOME/Library/Application Support/b3port/native/launcher.ini" \
             "$HOME/.local/share/b3port/launcher.ini" "$HOME/.local/share/b3port/native/launcher.ini"; do
    [ -f "$ini" ] || continue
    g=$(sed -n 's/^[[:space:]]*game_dir[[:space:]]*=[[:space:]]*//p' "$ini" | head -1)
    [ -n "$g" ] && { game=$g; break; }
  done
fi
case "$game" in "~"*) game="$HOME${game#\~}" ;; esac
[ -n "$game" ] || verdict FAIL "give the game folder or disc image (the launcher's choice was not found)"
[ -e "$game" ] || verdict FAIL "no game at $game"

# native_play
for c in "${NATIVE_PLAY:-}" "$here/native_play" "/Applications/Burnout 3 Native.app/Contents/MacOS/native_play" \
         "$HOME/Applications/Burnout 3 Native.app/Contents/MacOS/native_play"; do
  [ -n "$c" ] && [ -x "$c" ] && { NP=$c; break; }
done
[ -n "$NP" ] || verdict FAIL "native_play not found (set NATIVE_PLAY=<path>, or put this script beside it)"

# the run: offscreen, unpaced, strict, in a throwaway user folder; at most LIMIT seconds (default 1800)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/b3det.XXXXXX") || verdict FAIL "no temporary folder"
log="$tmp/native_play.log"
echo "determinism_check: playing $(basename "$replay") with $NP (a few minutes; nothing is shown)"
B3PORT_USER_DIR="$tmp/user" "$NP" --game "$game" --offscreen --no-pace --strict --replay "$replay" > "$log" 2>&1 &
pid=$!
limit=${LIMIT:-1800}; t=0
while kill -0 "$pid" 2>/dev/null; do
  sleep 5; t=$((t + 5))
  if [ $t -ge "$limit" ]; then kill "$pid" 2>/dev/null; sleep 2; kill -9 "$pid" 2>/dev/null; verdict FAIL "the run took more than $limit s (stopped)"; fi
done
wait "$pid" 2>/dev/null

# the verdict: native_play's checkpoint line
line=$(grep -a 'native_play: replay: [0-9]* of [0-9]* checkpoints matched' "$log" | tail -1)
if [ -z "$line" ]; then   # (its reason: native_play's own replay line -- damaged, another disc or release -- else a fatal one)
  why=$(grep -a 'native_play: replay: ' "$log" | grep -av 'throwaway\|records board' | tail -1 | sed 's/^native_play: replay: //')
  [ -n "$why" ] || why=$(grep -a -i -m1 'fatal\|error' "$log" | head -1)
  verdict FAIL "the replay did not finish: ${why:-see the log}"
fi
ok=$(printf '%s\n' "$line" | sed -n 's/.*replay: \([0-9]*\) of \([0-9]*\) checkpoints.*/\1/p')
all=$(printf '%s\n' "$line" | sed -n 's/.*replay: \([0-9]*\) of \([0-9]*\) checkpoints.*/\2/p')
case "$line" in
  *"played as recorded"*) [ "$ok" = "$all" ] && [ "${all:-0}" -gt 0 ] && verdict PASS "all $all checkpoints matched: this computer plays the race exactly as the reference PC" ;;
esac
verdict FAIL "${line#native_play: replay: }"
