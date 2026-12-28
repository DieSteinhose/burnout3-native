#!/bin/bash
# replay_library.sh -- the behaviour golden's old-replay library (architecture audit §8.2 stage 0 item 4): replays
# recorded by released builds that a later build must still play to the same game. Each entry is a .b3replay made by a
# release package (its own race_check's scenario, --record-replay) and the expected behaviour recorded by that release
# itself: a build of its tag with only the read-only digest backported (tools/native/state_digest.h,
# behaviour_digest.h; both builds are made by tools/golden/build_release_digest.sh <tag> <work dir>, the recipe) plays the replay -- every checkpoint matched -- and writes the state per tick, the sound requests,
# the pad reads (input), the mixed audio per race window, the flow and the save payload. A later build then plays the replay (B3NATIVE_REPLAY_ANY_RELEASE=1: another release's
# replay played, a test option) and must give the same behaviour items (tools/golden/behaviour_compare.sh). The
# replay's own RAM checkpoints are reported, never failed: the port's pages keep their text in guest memory, so a new
# row's text moves them while the game is the same (1.4.0 / 1.5.2 against 1.6 dev: "Chosen", chooserivals).
#
#   tools/golden/replay_library.sh record <release native_play> <release tree> <digest native_play> <digest tree> <release> <library> [scenarios]
#       per scenario (default race takedown crash roadrage timeattack worldtour multiplayer): the release package
#       records the replay through <release tree>'s race_check (its tag's scripts); the digest build plays it through
#       <digest tree>'s; into <library>/replays/<release>-<scenario>.b3replay and <library>/expected/<release>-<scenario>/
#   tools/golden/replay_library.sh expect <digest native_play> <digest tree> <release> <library>
#       the release's replays already in the library played again by its digest build: the expected files re-made (a
#       change of the digest itself; the replays are kept)
#   tools/golden/replay_library.sh check <native_play> <library> <out dir>
#       every replay of the library played; "behaviour: <entry> state: PASS / FAIL ..." per item (behaviour_compare.sh),
#       "replay_library: <entry> checkpoints: N of M ..." (reported), last line behaviour_compare's verdict; exit 0 / 1;
#       each playback's log kept as <out dir>/<entry>/native_play.log.gz. The caller's environment reaches native_play
#       (race_check passes it on), so a build option under test is set by exporting it: B3_BOUNCE_GUARD=after ... check ...
#
# B3_GAME_DIR, SAVES as race_check.sh (a replay brings its own card; SAVES only for the recording). One native_play at
# a time. The library holds the test card's contents inside the replays: keep it outside git (~/b3/golden/replay_lib).
set -u
cd "$(dirname "$0")/../.." || exit 1
HERE=$PWD
SCEN_DEFAULT="race takedown crash roadrage timeattack worldtour multiplayer"

finish() {   # finish <entry dir> <raw dir> <race_check out dir>: the behaviour files of one playback (<raw dir>: its
  # state.raw, sound.raw, input.raw, audio.raw)
  local d=$1 r=$2
  python3 -I "$HERE/tools/golden/tick_windows.py" state "$r/state.raw" "$d/state.txt" 100
  python3 -I "$HERE/tools/golden/tick_windows.py" sound "$r/sound.raw" "$d/sound.txt" 100
  [ -f "$r/input.raw" ] && python3 -I "$HERE/tools/golden/tick_windows.py" input "$r/input.raw" "$d/input.txt" 100   # (input, batch B)
  [ -f "$r/audio.raw" ] && python3 -I "$HERE/tools/golden/tick_windows.py" audio "$r/state.raw" "$r/audio.raw" "$d/audio.txt" 100   # (batch C)
  rm -f "$r/audio.raw"
  python3 -I "$HERE/tools/golden/tick_windows.py" flow "$r/state.raw" "$d/flow.txt"
  (cd "$3/card" 2>/dev/null && find . -type f -name 'BASLUS-21050' -path '*/BASLUS-21050/*' | sort | xargs -r sha256sum) > "$d/save.txt"
  [ -f "$r/saves.raw" ] && mv "$r/saves.raw" "$d/saves.txt"   # (B3NATIVE_SAVE_DIGEST: each save the game completed, the throwaway card's too)
  grep -h -o 'native_play: replay: [0-9]* of [0-9]* checkpoints.*' "$3/native_play.log" 2>/dev/null | tail -1 | sed 's/^native_play: replay: //' > "$d/checkpoints.txt"   # (-o: the marker wherever it starts -- a renderer line without its newline can sit in front)
  gzip -f "$r/state.raw" "$r/sound.raw" 2>/dev/null; gzip -f "$r/input.raw" 2>/dev/null
}
abs() { case $1 in /*) echo "$1" ;; *) echo "$HERE/$1" ;; esac; }

case ${1:-} in
record)
  RNP=$(abs "${2:?release native_play}"); RT=$(abs "${3:?release tree}"); DNP=$(abs "${4:?digest native_play}"); DT=$(abs "${5:?digest tree}")
  REL=${6:?release}; LIB=$(abs "${7:?library}"); shift 7
  SC=${*:-$SCEN_DEFAULT}
  mkdir -p "$LIB/replays" "$LIB/expected" "$LIB/work"
  for s in $SC; do
    e=$REL-$s; w=$LIB/work/$e; d=$LIB/expected/$e; rp=$LIB/replays/$e.b3replay
    rm -rf "$w" "$d"; mkdir -p "$w" "$d"
    (cd "$RT" && SCENARIO=$s STRICT=1 RECORD_REPLAY=$rp tools/native/race_check.sh "$RNP" "$w/rec" > "$w/rec.txt" 2>&1)
    [ -s "$rp" ] || { echo "replay_library: $e: FAIL no replay recorded ($(tail -1 "$w/rec.txt" | cut -c1-120))"; continue; }
    (cd "$DT" && B3NATIVE_STATE_DIGEST=$w/state.raw B3NATIVE_SOUND_DIGEST=$w/sound.raw B3NATIVE_INPUT_DIGEST=$w/input.raw B3NATIVE_SAVE_DIGEST=$w/saves.raw B3NATIVE_AUDIO_RAW=$w/audio.raw SCENARIO=$s STRICT=1 REPLAY=$rp \
       tools/native/race_check.sh "$DNP" "$w/exp" > "$w/exp.txt" 2>&1)
    tail -1 "$w/exp.txt" > "$d/verdict"
    finish "$d" "$w" "$w/exp"
    case $(cat "$d/checkpoints.txt") in
      *"it played as recorded"*) echo "replay_library: $e recorded ($(cat "$d/checkpoints.txt" | cut -c1-40))"; rm -rf "$w" ;;
      *) echo "replay_library: $e: FAIL the release's digest build did not play its own replay as recorded: $(cat "$d/checkpoints.txt")"; rm -rf "$d" ;;
    esac
  done ;;
expect)
  DNP=$(abs "${2:?digest native_play}"); DT=$(abs "${3:?digest tree}"); REL=${4:?release}; LIB=$(abs "${5:?library}")
  mkdir -p "$LIB/work"
  for rp in "$LIB"/replays/"$REL"-*.b3replay; do
    e=$(basename "$rp" .b3replay); s=${e#*-}; w=$LIB/work/$e; d=$LIB/expected/$e
    rm -rf "$w"; mkdir -p "$w"
    (cd "$DT" && B3NATIVE_STATE_DIGEST=$w/state.raw B3NATIVE_SOUND_DIGEST=$w/sound.raw B3NATIVE_INPUT_DIGEST=$w/input.raw B3NATIVE_SAVE_DIGEST=$w/saves.raw B3NATIVE_AUDIO_RAW=$w/audio.raw SCENARIO=$s STRICT=1 REPLAY=$rp \
       tools/native/race_check.sh "$DNP" "$w/exp" > "$w/exp.txt" 2>&1)
    mkdir -p "$w/new"; tail -1 "$w/exp.txt" > "$w/new/verdict"
    finish "$w/new" "$w" "$w/exp"
    case $(cat "$w/new/checkpoints.txt") in
      *"it played as recorded"*) rm -rf "$d"; mv "$w/new" "$d"; rm -rf "$w"; echo "replay_library: $e expected files re-made ($(cut -c1-40 "$d/checkpoints.txt"))" ;;
      *) echo "replay_library: $e: FAIL the release's digest build did not play its own replay as recorded: $(cat "$w/new/checkpoints.txt"); the old expected files kept" ;;
    esac
  done ;;
check)
  NP=$(abs "${2:?native_play}"); LIB=$(abs "${3:?library}"); OUT=$(abs "${4:?out dir}")
  mkdir -p "$OUT"; rm -f "$OUT/not_played.txt"
  for rp in "$LIB"/replays/*.b3replay; do
    e=$(basename "$rp" .b3replay); s=${e#*-}; d=$OUT/$e
    rm -rf "$d"; mkdir -p "$d"
    B3NATIVE_REPLAY_ANY_RELEASE=1 B3NATIVE_STATE_DIGEST=$d/state.raw B3NATIVE_SOUND_DIGEST=$d/sound.raw B3NATIVE_INPUT_DIGEST=$d/input.raw B3NATIVE_SAVE_DIGEST=$d/saves.raw B3NATIVE_AUDIO_RAW=$d/audio.raw SCENARIO=$s STRICT=1 REPLAY=$rp \
      tools/native/race_check.sh "$NP" "$d/rc" > "$d/race_check.txt" 2>&1
    tail -1 "$d/race_check.txt" > "$d/verdict"
    if [ ! -s "$d/state.raw" ]; then   # (not played: e.g. refused -- another release without B3NATIVE_REPLAY_ANY_RELEASE in this build)
      echo "replay_library: $e: FAIL not played: $(grep -h -m1 'cannot be played\|replay' "$d/rc/native_play.log" 2>/dev/null | cut -c1-160)"
      rm -f "$d/verdict"; echo "$e" >> "$OUT/not_played.txt"; continue
    fi
    finish "$d" "$d" "$d/rc"
    echo "replay_library: $e checkpoints: $(cat "$d/checkpoints.txt" | cut -c1-100) (reported)"
    gzip -c "$d/rc/native_play.log" > "$d/native_play.log.gz" 2>/dev/null   # (kept: a check's own lines, e.g. B3_BOUNCE_GUARD's)
    case $(cat "$d/verdict") in "race_check: PASS"*) rm -rf "$d/rc" ;; esac
  done
  tools/golden/behaviour_compare.sh "$OUT" "$LIB/expected"; rc=$?
  if [ -s "$OUT/not_played.txt" ]; then echo "replay_library: FAIL not played: $(tr '\n' ' ' < "$OUT/not_played.txt")"; rm -f "$OUT/not_played.txt"; exit 1; fi
  exit $rc ;;
*)
  sed -n '2,/^set -u/p' "$0" | sed 's/^# \{0,1\}//' | grep -v '^set -u'; exit 2 ;;
esac
