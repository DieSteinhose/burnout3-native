#!/bin/bash
# baseline.sh -- the golden recording (docs/specs/): everything one native_play
# build does that a platform change must keep, recorded so that tools/golden/compare.sh can compare two builds.
#
#   tools/golden/baseline.sh <native_play> <out dir>
#
# Per scenario (tools/native/race_check.sh SCENARIO=<s> STRICT=1, libb3render.so beside native_play), into <out>/<s>:
#   verdict       race_check's last line (must be PASS)
#   shots.txt     race_check's shot hashes (SHA-256 of each screenshot); photo.txt the polls shot in photo mode (the
#                 free camera moves by host time: never compared)
#   trace.txt     B3NATIVE_TIME_TRACE over the EE kernel rows (docs/specs/ee-kernel.md §12), digested: per window
#                 of TRACE_WINDOW VBlanks the number of calls and the SHA-1 of their lines (VBlank, virtual cycles at
#                 entry and exit, arguments, result), then per address the number of calls. The raw trace (tens of
#                 millions of lines in a race) is kept gzipped (trace.raw.gz, a few MB) for compare.sh's flake net,
#                 which deletes it where the logs are equal; KEEP_TRACE=0: deleted after digesting.
#   dma.log       B3NATIVE_DMA_LOG (per VBlank the DMA completions and DMAC callbacks, hashed with their clock)
#   sif.log       B3NATIVE_SIF_LOG (the EE<->IOP traffic, stamped with the VBlank and the EE cycles), gzipped
#   rwa.log       B3NATIVE_RWA_LOG (RW Audio's commands and replies), gzipped
#   ram.txt       B3NATIVE_RAM_HASH=$RAM_GRID: an FNV-1a hash of each MB of guest RAM at those VBlanks
#   state.txt     the behaviour golden (architecture audit §4.2; tools/native/state_digest.h): B3NATIVE_STATE_DIGEST's
#                 line per game tick (the named game structures' hashes), keyed by race and tick within it
#                 ("r<race> t<tick>"; between races "s<segment> t<tick>"), digested per window of STATE_WINDOW ticks of
#                 a segment (tools/golden/tick_windows.py: the count and the SHA-1 without the VBlank); the raw lines kept gzipped
#                 (state.raw.gz) for compare.sh's first differing tick and item. Compared only where both recordings
#                 have it, on its own "behaviour:" lines (today's items and their count unchanged)
#   sound.txt     the behaviour golden: the game's sound requests (tools/native/behaviour_digest.h: what it asked to play,
#                 keyed as state.txt is), per window of STATE_WINDOW ticks the count and SHA-1; the raw lines kept gzipped
#   audio.txt     the behaviour golden: the mixed PCM (B3NATIVE_AUDIO_RAW, s16 stereo 48 kHz) cut at the state's race
#                 windows (tools/golden/tick_windows.py audio: each window's frames and SHA-1; between races only
#                 counted); the raw PCM is not kept (75 MB a race)
#   flow.txt      the behaviour golden: the front end's course -- the state lines' flow item (the stage, its logic, the
#                 menu page, a message box) in the order the run went through it, each value once (menus' tick counts
#                 may change with a load's length: their order does not)
#   save.txt      the behaviour golden: the game's save payload as the scenario left it (the card's BASLUS-21050 file,
#                 61,772 bytes: its path and SHA-256; a test run's card clock is fixed); card.txt the card's other files
#                 (the directory, icons, the port's profile / records / achievements files) -- reported, never failed
#   durations.txt the loads' and transits' lengths in VBlanks as native_play logs them: reported, never failed (a
#                 native mechanism may make them shorter)
#   tail.log      the last 40 lines of native_play's log
#   native_play.log.gz   determ1: the whole log (each 600 VBlanks' wall rate, the loads: a run that differs from the
#                 reference can be told apart by its timing). The rest of rc/ is deleted unless the verdict is not
#                 PASS; a recording compare.sh fails is kept apart by compare.sh (KEEP_FAILED). A passing run's shot
#                 PNGs are kept in shot_png/ (shotkeep: compare.sh then deletes those equal to the reference's and keeps
#                 any that differ, so a one-off can be diffed; KEEP_SHOTS=1: all kept, replay_check's SHOT_TOL)
# and <out>/rate.txt: RATE_RUNS unpaced runs of the plain race scenario (no trace, no logs) -- race_check's "last
# windows N VBlanks/s", one per line; <out>/build.txt: the binary's path, SHA-256 and the tree's git description.
#
# The reference look: rec_det was recorded before CAR REFLECTIONS existed, i.e. with the game's own car env pass. The
# renderer's default is now Enhanced, so this script exports B3_CAR_REFLECTIONS=original (the PS2 ORIGINAL preset's value,
# `car_reflections = 1` in the settings ini) unless it is already set; tools/golden/compare.sh against the reference then
# needs nothing else. Run it with B3_CAR_REFLECTIONS=enhanced to see which items the new default changes.
#
# Environment:
#   SCENARIOS     default: the scenarios and tours of CONTRIBUTING.md ("Checks a change must pass") plus layer_check's "movie" (the race with the movie skip); "eliminator" (batch B: a session that saves -- its results lead to the autosave -- so the save item sees a save); "replaycams" (RACE REPLAY: its cameras, free camera and the pad in a replay; SELECT OPTIONS on for it)
#   TRACE         the traced row addresses, comma separated (default: the 41 kernel rows of ee-kernel.md §12). A build
#                 whose time_trace.h has fewer slots than addresses (32 in older builds) is traced in groups:
#                 TRACE_SLOTS=32 runs one extra trace-only run per further group (trace2.txt, ...)
#   TRACE_SLOTS   default 64
#   TRACE_WINDOW  default 100 (VBlanks per digest line)
#   RAM_GRID      default 1-100000:100
#   RATE_RUNS     default 3 (0: none)
#   JOBS          native_play runs at once, default 2 (at most 2 for this tool on a typical desktop)
#   MOMENTS_DIR   default tools/native/moments: each scenario's keys and shots tied to its named moments (batch B 6.2;
#                 rec_det since the B1 re-record is recorded so, and a golden compared with it must be too); MOMENTS_DIR=
#                 (set and empty) turns it off: the keys at their written VBlanks, as before B1
#   B3_GAME_DIR, SAVES   as race_check.sh (local.env)
#   B3_PHOTO_ROW=0 is exported (photorow1: no PHOTO MODE row in the pause menu, so the pause menu frames stay the game's own),
#   and B3_RACE_TIME_LABEL=0 (todrace: no "Time of day" prompt on the track pages; the choice itself still works),
#   B3NATIVE_CAR_STATS=0 (carstats1: SELECT CAR's own two stats, the hooks not installed), and
#   B3NATIVE_RACE_OPTS=0 unless set (raceopts: SELECT OPTIONS without the port's rows: the game drawing two more rows
#   costs EE time, which moves every later VBlank's work; the record is the game's own page; to be re-recorded with the
#   rows on at the next release, then this pin goes)
# Last line: "baseline: PASS recorded <n> scenarios in <out>" or "baseline: FAIL <scenarios>" (a run that did not PASS
# is still recorded: compare.sh then reports it).
set -u
cd "$(dirname "$0")/../.." || exit 1
NP=${1:?usage: baseline.sh <native_play> <out dir>}
OUT=${2:?usage: baseline.sh <native_play> <out dir>}
case $NP in /*) ;; *) NP=$PWD/$NP ;; esac
case $OUT in /*) ;; *) OUT=$PWD/$OUT ;; esac
[ -x "$NP" ] || { echo "baseline: FAIL no $NP"; exit 1; }
. tools/local_env.sh; b3_local_env .
export B3_GAME_DIR=${B3_GAME_DIR:-${GAME:-data/game}}
export MOMENTS_DIR=${MOMENTS_DIR-$PWD/tools/native/moments}   # (above: set and empty = off)
unset B3NATIVE_MOMENTS_REBASE   # (re-recording a timeline is race_check's MOMENTS_REBASE=1, asked for by name; never a golden's)
export SAVES=${SAVES:-}
. tools/golden/pins.sh   # the reference's pins (also tuning_check.sh's runs compared with it); PINS: their names
export B3_FIBERS_CHECK=${B3_FIBERS_CHECK:-1}   # tidy160: a fiber switch inside a catch handler halts the run (race_check.sh sets it too); nothing recorded changes
SCEN=${SCENARIOS:-race pause photo music takedown timeattack roadrage crash worldtour eliminator movie multiplayer partycrash online ddrewards ddrecords ddsettings crashnav carselect crashresults nfsdemo retail playerdefaults replaycams}
# playerdefaults (architecture audit §8.2): the race route as a fresh install plays it -- none of the pins
# above (PINS: unset for it) but the effects layer (below), the player's EXTRAS (B3NATIVE_EXTRAS set but empty: race_check's "the player's defaults",
# ELIMINATOR alone, so SELECT OPTIONS is the game's page as a new player sees it), the pause menu opened once in the race
# (Escape at VBlank 22000, closed at 22300: its PHOTO MODE row), shots of the pages a player sees on the way (polls 8800
# main menu, 9300 SELECT MODE, 9800 SELECT OPTIONS, 10200 SELECT CAR with GRIP / ACCELERATION, 10400 the loading tips,
# 12100 the pause menu: in the race poll = VBlank - 10108, VBlank 22208). compare.sh fails its behaviour items and shots, and reports its mechanism items only.
KERNEL_ROWS=10BB00,10BB20,10BB30,10BB40,10BB50,10CA38,10C9D0,10C968,10C900,10BA20,10C160,10BE20,10BE30,10BE40,10BE50,10BE60,10BE70,10BE80,10BC20,10BC30,10BC40,10BC50,10BC60,10BC70,10BC80,10BCB0,10BD10,10BD20,10BD30,10BD40,10BD50,10CCD0,10BBA0,10BBB0,10BC00,10BC10,114E60,114EB8,10BED0,10C130,2372F0
TRACE=${TRACE:-$KERNEL_ROWS}
TRACE_SLOTS=${TRACE_SLOTS:-64}
TRACE_WINDOW=${TRACE_WINDOW:-100}
RAM_GRID=${RAM_GRID:-1-100000:100}
STATE_WINDOW=${STATE_WINDOW:-100}
RATE_RUNS=${RATE_RUNS:-3}
JOBS=${JOBS:-2}
mkdir -p "$OUT"
# the trace groups: TRACE split into runs of at most TRACE_SLOTS addresses
TGROUPS=(); while IFS= read -r g; do TGROUPS+=("$g"); done < <(echo "$TRACE" | tr ',' '\n' | grep -v '^$' | awk -v n="$TRACE_SLOTS" '{g = int((NR - 1) / n); a[g] = a[g] (a[g] == "" ? "" : ",") $0} END {for (k = 0; k in a; ++k) print a[k]}')   # (crossbuild: no mapfile, bash 3.2 on a Mac)
SHA="sha256sum"; command -v sha256sum > /dev/null 2>&1 || SHA="shasum -a 256"   # (crossbuild: a Mac has shasum; the same output)
SB=""   # native_play's stdout line-buffered (a RAM-hash line is never split by another thread's output)
for f in /usr/libexec/coreutils/libstdbuf.so /usr/lib/coreutils/libstdbuf.so; do [ -f "$f" ] && SB=$f && break; done
{
  echo "native_play $NP"
  echo "sha256 $($SHA "$NP" | cut -c1-64)"
  echo "tree $(git -C "$(dirname "$NP")" describe --always --dirty 2>/dev/null || echo '?')"
  echo "recorded $(date -u +%Y-%m-%dT%H:%M:%SZ) scenarios: $SCEN; trace: $TRACE; ram grid $RAM_GRID"
} > "$OUT/build.txt"

state_digest() {   # state_digest <raw lines> <out>: per window of ticks within a segment the count and the SHA-1 (VBlank left out)
  python3 -I "$(dirname "$0")/tick_windows.py" state "$1" "$2" "$STATE_WINDOW"
}
sound_digest() {   # sound_digest <raw request lines> <out>: likewise
  python3 -I "$(dirname "$0")/tick_windows.py" sound "$1" "$2" "$STATE_WINDOW"
}
digest() {   # digest <raw trace> <out>: per window the call count and SHA-1, then per address the count
  python3 -I - "$1" "$2" "$TRACE_WINDOW" <<'PY'
import hashlib, sys
raw, out, win = sys.argv[1], sys.argv[2], int(sys.argv[3])
wins, per, total = {}, {}, 0
try:
    f = open(raw, 'rb')
except OSError:
    f = []
for line in f:
    p = line.split(b' ', 2)
    if len(p) < 3 or not p[1].startswith(b'v'):
        continue
    w = int(p[1][1:]) // win
    e = wins.get(w)
    if e is None:
        e = wins[w] = [0, hashlib.sha1()]
    e[0] += 1
    e[1].update(line)
    per[p[0]] = per.get(p[0], 0) + 1
    total += 1
with open(out, 'w') as o:
    o.write('calls %d\n' % total)
    for w in sorted(wins):
        o.write('window v%d-%d %d %s\n' % (w * win, w * win + win - 1, wins[w][0], wins[w][1].hexdigest()))
    for a in sorted(per):
        o.write('address %s %d\n' % (a.decode(), per[a]))
PY
}

record() {   # record <scenario>
  local s=$1 d=$OUT/$1 sc=$1 skip="" t0 g k pd=() mn=""
  [ "$s" = movie ] && { sc=race; skip=${MOVIE_SKIP_AT:-3000}; }
  if [ "$s" = playerdefaults ]; then   # (see PINS above)
    sc=race
    for k in $PINS; do pd+=(-u "$k"); done
    # (RENDER_EXTRA=--no-effects: the one default it does not keep -- the effects layer (particles, sparks, popcorn,
    # trails) drawn by lavapipe, the WSL machines' software Vulkan, differs from identical input depending on what it drew
    # before and on the machine's load (the pause frame: 6+ variants, on 1 thread too; the particles alone off still 2
    # variants under load); on a real GPU it is the same image every time (an RTX, the Windows build: 4 of 4 alone, 6 of
    # 6 two at once under load). Renderer only: the behaviour items are untouched; the other scenarios' shots keep the
    # effects, and cross_build.sh checks them on a Windows run's real GPU under load.)
    pd+=(RENDER_EXTRA=--no-effects B3NATIVE_EXTRAS= SHOTS=8800,9300,9800,10200,10400,12100 EXTRA_KEYS=22000:41:1,22010:41:0,22300:41:1,22310:41:0)
  fi
  # replaycams (RACE REPLAY's cover, 2026-12-22): its race is finished by SELECT OPTIONS' test finish, so the port's page
  # stays on for it (B3NATIVE_RACE_OPTS above is the golden's reference flow, retail's page, for the rest)
  [ "$s" = replaycams ] && pd+=(B3NATIVE_RACE_OPTS=1)
  # the timeline: a scenario run under another's SCENARIO (movie, playerdefaults: race) names its own; the rest take
  # race_check's (its own, or the one race_check maps it to: trafficcheck -> race's, said in its log)
  [ "$sc" != "$s" ] && mn=$s
  t0=$(date +%s)
  rm -rf "$d"; mkdir -p "$d"
  env ${pd[@]+"${pd[@]}"} ${SB:+LD_PRELOAD=$SB _STDBUF_O=L} SCENARIO="$sc" ${mn:+MOMENTS_NAME="$mn"} ${skip:+SKIP_MOVIE_AT=$skip} STRICT=1 \
    B3NATIVE_RAM_HASH="$RAM_GRID" B3NATIVE_SIF_LOG="$d/sif.log" B3NATIVE_RWA_LOG="$d/rwa.log" B3NATIVE_DMA_LOG="$d/dma.log" \
    B3NATIVE_STATE_DIGEST="$d/state.raw" B3NATIVE_SOUND_DIGEST="$d/sound.raw" B3NATIVE_INPUT_DIGEST="$d/input.raw" B3NATIVE_SAVE_DIGEST="$d/saves.txt" B3NATIVE_AUDIO_RAW="$d/audio.raw" \
    ${TGROUPS[0]:+B3NATIVE_TIME_TRACE=${TGROUPS[0]} B3NATIVE_TIME_TRACE_FILE=$d/trace.raw} \
    tools/native/race_check.sh "$NP" "$d/rc" > "$d/race_check.txt" 2>&1
  tail -1 "$d/race_check.txt" > "$d/verdict"
  grep '^race_check: shot ' "$d/race_check.txt" | awk '{print $3, $4}' > "$d/shots.txt"
  grep -o 'b3live\] shot poll [0-9]* .* race (photo mode)' "$d/rc/native_play.log" | awk '{print $4}' | sort -u > "$d/photo.txt"
  # (the marker wherever it starts in a line: a renderer line written without its newline can sit in front of it --
  #  menus' multiplayer 339 / 340 RAM lines; the game thread writes each RAM line whole)
  grep -o 'native_play: VBlank [0-9]*: ram\( [0-9a-f]\{8\}\)*' "$d/rc/native_play.log" | sed 's/^native_play: //' > "$d/ram.txt"
  grep -m1 -o 'time_trace: [0-9]* functions traced\|time_trace: .*' "$d/rc/native_play.log" > "$d/trace_status.txt"
  tail -40 "$d/rc/native_play.log" > "$d/tail.log"
  state_digest "$d/state.raw" "$d/state.txt"   # (the behaviour golden: a scenario without a race has no race windows)
  python3 -I "$(dirname "$0")/tick_windows.py" audio "$d/state.raw" "$d/audio.raw" "$d/audio.txt" "$STATE_WINDOW"; rm -f "$d/audio.raw"
  python3 -I "$(dirname "$0")/tick_windows.py" flow "$d/state.raw" "$d/flow.txt"
  gzip -f "$d/state.raw" 2>/dev/null
  sound_digest "$d/sound.raw" "$d/sound.txt"; gzip -f "$d/sound.raw" 2>/dev/null
  python3 -I "$(dirname "$0")/tick_windows.py" input "$d/input.raw" "$d/input.txt" "$STATE_WINDOW"; gzip -f "$d/input.raw" 2>/dev/null   # (input, batch B)

  if [ -d "$d/rc/card" ]; then   # (f, review: the game's save payload alone the behaviour item; the other card files reported)
    (cd "$d/rc/card" && find . -type f -name 'BASLUS-21050' -path '*/BASLUS-21050/*' -print0 | sort -z | xargs -0 -r $SHA) > "$d/save.txt"
    (cd "$d/rc/card" && find . -type f ! -name 'BASLUS-21050' -print0 | sort -z | xargs -0 -r $SHA) > "$d/card.txt"
  fi
  grep -o 'VBlank [0-9]*: [a-z][a-z ]* gone after [0-9]* VBlanks\|the transit.s stages.*' "$d/rc/native_play.log" | sed 's/^VBlank [0-9]*: //' > "$d/durations.txt"
  if [ -n "${TGROUPS[0]:-}" ]; then
    digest "$d/trace.raw" "$d/trace.txt"
    if [ "${KEEP_TRACE:-1}" != 0 ]; then gzip -f "$d/trace.raw"; else rm -f "$d/trace.raw"; fi
  fi
  gzip -f "$d/sif.log" "$d/rwa.log" 2>/dev/null
  gzip -c "$d/rc/native_play.log" > "$d/native_play.log.gz" 2>/dev/null
  case $(cat "$d/verdict") in "race_check: PASS"*)   # determ1: a failing run keeps its shots
    if [ -d "$d/rc/shots" ]; then mv "$d/rc/shots" "$d/shot_png"; fi   # (shotkeep: compare.sh prunes the equal ones)
    rm -rf "$d/rc" ;;
  esac
  # further trace groups: trace-only runs (a build with fewer time_trace slots than addresses)
  for ((g = 1; g < ${#TGROUPS[@]}; ++g)); do
    k=$((g + 1))
    env ${pd[@]+"${pd[@]}"} SCENARIO="$sc" ${mn:+MOMENTS_NAME="$mn"} ${skip:+SKIP_MOVIE_AT=$skip} STRICT=1 B3NATIVE_TIME_TRACE="${TGROUPS[$g]}" B3NATIVE_TIME_TRACE_FILE="$d/trace$k.raw" \
      tools/native/race_check.sh "$NP" "$d/rc$k" > "$d/race_check$k.txt" 2>&1
    tail -1 "$d/race_check$k.txt" > "$d/verdict$k"
    grep -m1 -o 'time_trace: .*' "$d/rc$k/native_play.log" > "$d/trace${k}_status.txt"
    digest "$d/trace$k.raw" "$d/trace$k.txt"
    if [ "${KEEP_TRACE:-1}" != 0 ]; then gzip -f "$d/trace$k.raw"; else rm -f "$d/trace$k.raw"; fi
    rm -rf "$d/rc$k"
  done
  echo "baseline: $s ($(( $(date +%s) - t0 )) s): $(cut -c1-100 "$d/verdict"); $(head -1 "$d/trace.txt" 2>/dev/null) traced ($(cat "$d/trace_status.txt")), $(wc -l < "$d/ram.txt") RAM hashes, $(wc -l < "$d/dma.log" 2>/dev/null || echo 0) DMA lines, $(wc -l < "$d/shots.txt") shots"
}

rate() {   # rate <k>: one plain race run, its VBlanks/s
  local d=$OUT/rate_$1
  rm -rf "$d"
  STRICT=1 tools/native/race_check.sh "$NP" "$d" > "$d.txt" 2>&1
  local r
  r=$(grep -o 'last windows [0-9.]* VBlanks/s' "$d.txt" | awk '{print $3}')
  echo "${r:-FAIL}" >> "$OUT/rate.txt"
  echo "baseline: rate run $1: ${r:-FAIL ($(tail -1 "$d.txt" | cut -c1-120))} VBlanks/s"
  rm -rf "$d" "$d.txt"
}

for s in $SCEN; do
  while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n; done
  record "$s" &
done
wait
# the rate runs one at a time (another native_play beside them would slow them)
rm -f "$OUT/rate.txt"
for ((k = 1; k <= RATE_RUNS; ++k)); do rate "$k"; done
fail=""
for s in $SCEN; do
  case $(cat "$OUT/$s/verdict" 2>/dev/null) in "race_check: PASS"*) ;; *) fail="$fail $s" ;; esac
done
if [ -n "$fail" ]; then echo "baseline: FAIL (recorded anyway; these did not PASS):$fail"; exit 1; fi
rates=""; [ "$RATE_RUNS" -gt 0 ] && rates="; rates (VBlanks/s): $(tr '\n' ' ' < "$OUT/rate.txt")"
echo "baseline: PASS recorded $(echo $SCEN | wc -w) scenarios in $OUT$rates"
exit 0
