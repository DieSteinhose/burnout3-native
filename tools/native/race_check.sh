#!/bin/bash
# race_check.sh -- one native_play run through a race start and ~30 s of driving (rt1; part of every head's
# checks). Offscreen, unpaced, scripted keys; the Single Event path: title -> Load profile (the saves-100 card, a
# scratch copy) -> main menu -> Single Event -> Race -> Select options -> Select Car -> the race (accelerate held).
#
#   tools/native/race_check.sh [native_play] [out dir]
#     native_play   default build/native_play (libb3render.so beside it)
#     out dir       default build/race_check (log, shots, the scratch card)
#   Environment: B3_GAME_DIR (the disc folder or the disc image, default data/game; discread: most players' game data is
#   an image (.iso / .bin / .chd) and a file read that only works on a folder passes every folder run, so run `race` and
#   `trafficseries` with B3_GAME_DIR the image too), SAVES (the card to copy, default the perf
#   saves-100), EXPLORE_RETAIL (functions run as retail, empty by default; needs a NATIVE_FALLBACK=1 native_play, as
#   MOVIES=standin does), SHOTS / RENDER_EXTRA (more screenshots /
#   renderer options), MOVIES=standin (the exploration movie
#   stand-ins; default: native movies), VBLANKS (the end, default 23400). The shots draw what the game streamed, culled by
#   its camera (the golden's pictures); B3_SHOT_WHOLE_TRACK=1 (wfwalls) draws them as the window does (DRAW DISTANCE
#   Whole track: every unit, culled by the view), for checks of what players see.
#
# Verdict (last line): "race_check: PASS ..." when native_play exits 0 at the VBlank limit, one track was loaded, and
# the race shots (polls 10700 and 11500) show the race with a route and vehicles; else "race_check: FAIL <why>" (a
# crash prints native_play's crash report -- the native chain and backtrace -- in the log). Exit 0 / 1.
# Timing [C rt1 runs, boot2f + gen1d, 2026-11-07]: the race's countdown begins near VBlank 20300 (poll ~10150), the
# driving at ~20500; the end at 23400 is ~48 s of race, ~45 s of driving.
set -u
cd "$(dirname "$0")/../.." || exit 1
NP=${1:-build/native_play}
OUT=${2:-build/race_check}
GAME=${B3_GAME_DIR:-data/game}
. tools/local_env.sh; b3_local_env .   # the machine's paths (local.env: SAVES, B3_GAME_DIR)
# scenarioname (2026-12-14): an unknown SCENARIO fails at once -- it used to fall through to the plain race and PASS (a
# typo read as a pass). The names known: each one this script tests ("${SCENARIO:-race}" = <name>), the front-end tours'
# case list, and every SCENARIO=<name> its notes document; a new scenario is known as soon as it is written so
RC_SELF=tools/native/race_check.sh
RC_KNOWN=$( { grep -o '"\${SCENARIO:-race}" = [a-z0-9_]*' "$RC_SELF" | awk '{print $NF}'
              grep -o 'SCENARIO=[a-z0-9_]*' "$RC_SELF" | cut -d= -f2
              grep -A1 '^case "\${SCENARIO:-race}" in' "$RC_SELF" | tail -1 | sed 's/).*//; s/^ *//' | tr '|' '\n'; echo race; } | grep -x '[a-z0-9_]\+' | sort -u)
if ! printf '%s\n' "$RC_KNOWN" | grep -qx "${SCENARIO:-race}"; then
  echo "race_check: FAIL SCENARIO=${SCENARIO} is not a scenario of this script (known: $(printf '%s ' $RC_KNOWN))"
  exit 1
fi
race_routes() {   # scencheck: the routes of the race frames' shots, in order, each run of one once (the routes really raced)
  grep -o 'shot poll [0-9]* ([^)]*): tick [0-9]*, race[a-z ()]*, route [^,]*' "$LOG" | sed 's/.*TRACKS\///' | uniq | paste -sd' ' -
}
WANT_ROUTES="${WANT_ROUTES:-}"   # scenetracks: the routes a scenario's check depends on, in order ("" none): the verdict fails by name on others
WANT_WHY="${WANT_WHY:-}"      # (what depends on them, for the failure's text)
if [ -n "$WANT_ROUTES" ] && [ -z "$WANT_WHY" ]; then WANT_WHY="the case the caller named"; fi   # (a caller may name them: the release proof)
SCEN_ASKED=${SCENARIO:-race}   # (the scenario as asked, before any of the blocks below turn it into the one it runs on)
RC_SCEN=${MOMENTS_NAME:-${SCENARIO:-race}}   # moments (below): the timeline's name -- the scenario as asked, or MOMENTS_NAME
                                            # (baseline.sh: its "movie" and "playerdefaults" run SCENARIO=race)
# A scenario with no timeline of its own whose menus and race are another scenario's (only its options, keys in the race
# or after it differ) takes that one's, so its race shots stay on the race (each checked: every moment of the timeline
# seen, the scenario's own verdict PASS with it):
#   race: the race's front end -- photo: and its pause menu's PHOTO MODE -- worldtour: World Tour's first event --
#   carselect: SELECT CAR. (extrascount, finishcam, racetime, replaycams, pausesettings,
#   pausemouse, pausemouseq, crashtraffic have their own: race's / pause's moments, then their results, replay or settings pages
#   re-recorded with tools/golden/moments_rebase.py.)
if [ -z "${MOMENTS_NAME:-}" ]; then
  case ${SCENARIO:-race} in
    blinkers|boosttoggle|camroll|chooserivals|crashbreaker|customrivals|mirror|morerivals|nowplaying|optmouse|orbitcam|party|raceopts|rrparts|steer|trafficboom|trafficcheck)
      RC_SCEN=race ;;
    photodof|photorow) RC_SCEN=photo ;;
    wtnight) RC_SCEN=worldtour ;;
    garagecam) RC_SCEN=carselect ;;   # (SELECT CAR's path)
    nightroutes) RC_SCEN=racetime ;;  # (racetime's two races at night; scencheck)
  esac
  [ "$RC_SCEN" != "${SCENARIO:-race}" ] && echo "race_check: SCENARIO=${SCENARIO} on the $RC_SCEN scenario's timeline (moments)"
fi
# SCENARIO=playerpath (playerpath, 2026-12-22): the eliminator scenario run the way a player's window runs it -- the code
# every player runs and the other checks leave out. On top of eliminator's path (its keys, moments and verdict):
#   B3_SHOT_WHOLE_TRACK=1    the shots drawn as the window draws (DRAW DISTANCE, not the game's culling: live.cpp)
#   B3_SHOT_PLAYER_PATH=1    the window's workers: a crash's sparks, the paint maps and the routes built on workers
#   B3NATIVE_CARD_ASYNC=1    the save worker (a settled save written on a worker, as native_play sets in a window)
#   B3NATIVE_RTC             the console clock at today's date (PLAYERPATH_RTC=<unix seconds>,<UTC offset>: another date;
#                            every other check runs on the game's fixed 2004 clock)
#   B3NATIVE_MUSIC_LIVE=1    the music's scan and loudness on workers, not waited for
#   B3NATIVE_EXTRAS unset    the player's own extras: a new player's pc_settings.ini (build/default_settings: the
#                            defaults as the game writes them) through the renderer's --settings, as a window reads its own
#   PACE_FROM=0              real time from the start (paced, not as fast as the machine runs)
# Verdict: eliminator's, and each of those seen in the log. PLAYERPATH_PACE=0: unpaced (quicker, for a first look).
PLAYERPATH=0
if [ "${SCENARIO:-race}" = playerpath ]; then
  PLAYERPATH=1
  SCENARIO=eliminator
  [ -z "${MOMENTS_NAME:-}" ] && RC_SCEN=eliminator
  [ "${PLAYERPATH_PACE:-1}" = 1 ] && PACE_FROM=${PACE_FROM:-0}
  mkdir -p "$OUT"
  DS="$(dirname "$NP")/default_settings"
  [ -x "$DS" ] || make -s "$DS" >/dev/null 2>&1 || make -s build/default_settings >/dev/null 2>&1
  [ -x "$DS" ] || DS=build/default_settings
  "$DS" "$OUT/pc_settings.ini" || { echo "race_check: FAIL no default pc_settings.ini ($DS)"; exit 1; }
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
  if [ -z "${PLAYERPATH_RTC:-}" ]; then
    z=$(date +%z); zs=$(( (10#${z:1:2} * 3600 + 10#${z:3:2} * 60) * (${z:0:1}1) ))
    PLAYERPATH_RTC="$(date +%s),$zs"
  fi
fi
# SCENARIO=lanewalk (aicrash, 2026-12-22): the eliminator scenario on EU/P2_V1 (the track list's 26th, through
# B3NATIVE_MORE_RIVALS_TEST_TRACK), where the player falls far behind and a leading AI car's lane walk
# (CB3AICar::UpdateOutOfRange) runs off a lane's end onto a lane slot with no road (tools/native/lane_null_road.h; it
# stopped the game with signal 11 before). Verdict: eliminator's, and the rule seen deciding in the log.
# SCENARIO=lanewalk_p1v2 / SCENARIO=lanewalk_p2v1 (aicrash3): the same on US/P1_V2 (track 9, console clock 1750000000,3600) and
# US/P2_V1 (track 10, 1650000000,19800), where a car's stored segment far past its lane's records reached the avoidance
# map's FindSideLane (a garbage road, ~VBlank 32400) / GetTotalWidth (a null road, ~33000) before the rule covered them.
# SCENARIO=lanewalk_t25: the same on track 25 (EU/P1_V2, 1650000000,19800; GetTotalWidth ~VBlank 30000).
LANEWALK=0
case "${SCENARIO:-race}" in
  lanewalk|lanewalk_p1v2|lanewalk_p2v1|lanewalk_t25)
    LANEWALK=1
    # (scenetracks: the tracks the lane faults were found on, by name: a track list in another order must not pass on another)
    if [ -z "${B3NATIVE_MORE_RIVALS_TEST_TRACK:-}" ]; then
      case "$SCENARIO" in lanewalk_p1v2) WANT_ROUTES="US/P1_V2" ;; lanewalk_p2v1) WANT_ROUTES="US/P2_V1" ;; lanewalk_t25) WANT_ROUTES="EU/P1_V2" ;; *) WANT_ROUTES="EU/P2_V1" ;; esac
      WANT_WHY="the lane fault's track"
    fi
    case "$SCENARIO" in
      lanewalk_p1v2) export B3NATIVE_MORE_RIVALS_TEST_TRACK=${B3NATIVE_MORE_RIVALS_TEST_TRACK:-9} B3NATIVE_RTC=${B3NATIVE_RTC:-1750000000,3600} ;;
      lanewalk_p2v1) export B3NATIVE_MORE_RIVALS_TEST_TRACK=${B3NATIVE_MORE_RIVALS_TEST_TRACK:-10} B3NATIVE_RTC=${B3NATIVE_RTC:-1650000000,19800} ;;
      lanewalk_t25) export B3NATIVE_MORE_RIVALS_TEST_TRACK=${B3NATIVE_MORE_RIVALS_TEST_TRACK:-25} B3NATIVE_RTC=${B3NATIVE_RTC:-1650000000,19800} ;;
      *) export B3NATIVE_MORE_RIVALS_TEST_TRACK=${B3NATIVE_MORE_RIVALS_TEST_TRACK:-26} ;;
    esac
    SCENARIO=eliminator
    [ -z "${MOMENTS_NAME:-}" ] && RC_SCEN=eliminator ;;
esac
SAVES=${SAVES:-}
# blinkers1 / rrparts1 (tools/native/turn_signals.h, road_rage_parts.h): two scenarios on top of others.
# SCENARIO=blinkers: the race with TURN SIGNALS on (BLINK_INI, default `turn_signals = 1`; the renderer's --settings) and
# B3_TURN_SIGNALS_TEST_PLAYER=1 (player 1's car takes them too, to see up close; B3_TURN_SIGNALS_LOG=1: its sides by
# VBlank). Shots 11493 / 11535 (US/C2_V2's right-hand bend: the right indicators), 11830 / 11871 (the left-hand one).
# The log must show a racer's indicator (none with turn_signals = 0).
# SCENARIO=rrparts: the roadrage scenario (to VBlank 27000) with ROAD RAGE PARTS on (RR_INI, default
# `road_rage_parts = 1`). The log must show the Road Rage taken with its records kept apart (the records word's bit 25,
# "-loose-parts"; none of it with road_rage_parts = 0).
XROWS=""
# SCENARIO=nightroutes (nightlights6, a reported crash): the racetime scenario's two races (US/C2_V2, then C2_V1: a second
# track load) at night (B3_NIGHT=1) with a lights file of every kind of texture line (window rects, signs, lamp heads,
# night opacity) and `generated off`, written into the run's folder. A track load clears the device's resources; the
# windows' tables kept from the first route named the second route's textures (a null sampler, a crash on its first
# frame). The verdict: both loads, the file read on each, the second race drawn at night, no crash.
# SCENARIO=nightround (nightout): one route of the night / rain round of shots -- NR_ROUTE=<area>/<route> (e.g. EU/M2_V1;
# raced through the track list's index, more_rivals.h B3NATIVE_MORE_RIVALS_TEST_TRACK), NR_COND=day | night | nightrain |
# rain (B3_NIGHT / B3_WEATHER), the party modes' AI DRIVER driving player 1 from the start (B3NATIVE_GAME_OPTIONS 1024, its
# key at 20700) so the mid-lap shot is somewhere on the route; shots at the start (11050, just after GO) and mid-lap
# (NR_MID, candidates 11350, 12300, 12600, 12900; the round's sheets take the first not in a crash).
# tools/native/night_round.sh runs every route and condition and makes the contact sheets. The verdict: the race on that
# route with those conditions
NIGHTROUND=0
if [ "${SCENARIO:-race}" = nightround ]; then
  NIGHTROUND=1; SCENARIO=race
  [ -n "${NR_ROUTE:-}" ] || { echo "race_check: FAIL SCENARIO=nightround needs NR_ROUTE=<area>/<route> (e.g. EU/M2_V1; tools/native/night_round.sh gives each route)"; exit 1; }
  NR_LIST="US/C1_V1 US/C1_V2 US/C2_V1 US/C2_V2 US/C3_V1 US/C3_V2 US/M1_V1 US/M1_V2 US/P1_V1 US/P1_V2 US/P2_V1 US/P2_V2 EU/C1_V1 EU/C1_V2 EU/C2_V1 EU/C2_V2 EU/C3_V1 EU/C3_V2 EU/C4_V1 EU/C4_V2 EU/M1_V1 EU/M1_V2 EU/M2_V1 EU/M2_V2 EU/P1_V1 EU/P1_V2 EU/P2_V1 EU/P2_V2 AS/C1_V1 AS/C1_V2 AS/C2_V1 AS/C2_V2 AS/C3_V1 AS/C3_V2 AS/M1_V1 AS/M1_V2"
  NR_IDX=$(echo $NR_LIST | tr ' ' '\n' | grep -n -x "$NR_ROUTE" | cut -d: -f1)
  [ -n "$NR_IDX" ] || { echo "race_check: FAIL NR_ROUTE ${NR_ROUTE:-} is not one of the 36 routes"; exit 1; }
  export B3NATIVE_MORE_RIVALS_TEST_TRACK=$((NR_IDX - 1)) B3NATIVE_GAME_OPTIONS=1024
  case "${NR_COND:-day}" in
    night) export B3_NIGHT=1 B3_WEATHER=0 ;;
    nightrain) export B3_NIGHT=1 B3_WEATHER=1 ;;
    rain) export B3_NIGHT=0 B3_WEATHER=1 ;;
    *) export B3_NIGHT=0 B3_WEATHER=0 ;;
  esac
  EXTRA_KEYS="20700:35:1,20710:35:0${EXTRA_KEYS:+,$EXTRA_KEYS}"
  SHOTS=${SHOTS:-11050,${NR_MID:-11350,12300,12600,12900}}; VBLANKS=${VBLANKS:-23300}
  # lightsbake: its keys and shots tied to the game's moments (tools/native/moments.h), on the race scenario's
  # timeline -- the same front end (the route is chosen by the test's track, not in the menus) -- so a shorter front end
  # (B1's instant saves) or any later timing change cannot move its race shots into the loading screen. NR_MOMENTS=0: as
  # written (absolute VBlanks)
  if [ "${NR_MOMENTS:-1}" != 0 ]; then
    MOMENTS_DIR=${MOMENTS_DIR:-tools/native/moments}   # (the script runs from the repository root)
    RC_SCEN=${MOMENTS_NAME:-race}
  fi
fi
NIGHTROUTES=0
if [ "${SCENARIO:-race}" = nightroutes ]; then
  NIGHTROUTES=1; SCENARIO=racetime
  mkdir -p "$OUT/nightlights/US"
  printf '%s\n' '# b3lights 1' 'generated off' \
    'texture Chgo_UpT_04_Frame = windows rects=0.1,0.1,0.3,0.3;0.5,0.1,0.7,0.3:e;0.1,0.5,0.3,0.7:a signs=0.5,0.5,0.9,0.9' \
    'texture Chgo_words = neon rects=none signs=0,0,1,1 night_alpha=opaque' \
    'texture Chgo_GrnLpst_03 = default heads=0.215,0.234,0.405,0.371 lampcolour=sodium' \
    'texture Chgo_TunLght = default heads=0.14,0.34,0.88,0.66 light=beam' > "$OUT/nightlights/US/C2.lights"
  export B3_NIGHT=1 B3_NIGHT_LIGHT_FILES_DIR="$OUT/nightlights"
fi
if [ "${SCENARIO:-race}" = blinkers ]; then XROWS=blinkers; SCENARIO=race; export B3_TURN_SIGNALS_TEST_PLAYER=1 B3_TURN_SIGNALS_LOG=1
  # (scenetracks: its race pinned to US/C2_V2, the track its shots' bends are on -- the race scenario's menus reach EU/M1_V1
  #  on the logical schedule; BLINK_TRACK=<index> another, unchecked)
  if [ -z "${BLINK_TRACK:-}" ]; then export B3NATIVE_MORE_RIVALS_TEST_TRACK=3; WANT_ROUTES="US/C2_V2"; WANT_WHY="its shots' bends"
  else export B3NATIVE_MORE_RIVALS_TEST_TRACK=$BLINK_TRACK; fi
fi
if [ "${SCENARIO:-race}" = rrparts ]; then XROWS=rrparts; SCENARIO=roadrage; VBLANKS=${VBLANKS:-27000}; fi
# SCENARIO=trafficcheck (checkfix, tools/native/traffic_check.h): raceopts' path with TRAFFIC Extreme (Down x3, Right x3),
# TRAFFIC CHECK TC_MODE (default 2 Extreme; 1 Revenge) through $B3NATIVE_TRAFFIC_CHECK, the party modes' AI DRIVER pressed
# at 20600 with the test-only B3_TRAFFIC_CHECK_TEST_AI=1 (the AI drives player 1's car through the traffic, and its hits
# check), to VBlank 27000 (TRAFFIC Extreme's memory growth reaches the 10 GB cap below near 27650), the trace on. The log must show checks (both modes); Extreme: no crash of the player's on traffic or a wreck
# (the run's summary: "player crashes on traffic 0, on wrecks 0"; walls still crash it)
# SCENARIO=trafficboom (trafficboom, tools/native/traffic_explosions.h): the trafficcheck run (TRAFFIC Extreme, TRAFFIC CHECK
# Extreme, the AI driving player 1 through the traffic) with EXTRAS > GAMEPLAY's CRASHING MASS Revenge, TRAFFIC EXPLOSIONS
# BOOM_WHICH (default 3 Both; 1 Checked cars, 2 Hard hits) and BLAST CATCHES RIVALS BOOM_RIVALS (default 1 Always; 0 As
# Crashbreaker, 2 Never) through $B3NATIVE_GAME_OPTIONS. The verdict: wrecks made heavier, blasts (a checked car's among
# them), with Always a rival caught and credited as its checker's takedown (Never: none caught), the race's records apart
# (-crashing-mass-traffic-explosions), and trafficcheck's own (no crash of the player's on traffic or a wreck). Shots just after
# the race's first blasts (the run is deterministic)
BOOM=0
if [ "${SCENARIO:-race}" = trafficboom ]; then
  BOOM=1; SCENARIO=trafficcheck
  VBLANKS=${VBLANKS:-26000}   # (TRAFFIC Extreme's memory growth: Checked cars leaves more wrecks standing, the 10 GB cap near 26700)
  export B3NATIVE_GAME_OPTIONS=$(( 1920 | 1 << 15 | ${BOOM_WHICH:-3} << 16 | ${BOOM_RIVALS:-1} << 18 ))
  # BOOM_NEAREST=in|out (readfix): the rivals' reach at each blast held just past / just short of the nearest rival that
  # could be caught (B3_TRAFFIC_BOOM_TEST_NEAREST, --strict only): in, one is caught and thrown (the wreck list's race
  # cars, R16 / N8); out, none -- the drive need not bring a rival within the blast's own 20 / 30 m
  # (default in: the run need not hope for a rival near a blast; BOOM_NEAREST= the blast's own reach alone)
  BOOM_NEAREST=${BOOM_NEAREST-in}
  [ -n "${BOOM_NEAREST:-}" ] && export B3_TRAFFIC_BOOM_TEST_NEAREST=$BOOM_NEAREST B3_TRAFFIC_BOOM_TRACE=1
  SHOTS=${SHOTS:-11302,11318,11528,11556,12178,13182,13254,13412}   # (the first blasts' polls: VBlank - 108 in this run)
fi
if [ "${SCENARIO:-race}" = trafficcheck ]; then
  XROWS=trafficcheck; SCENARIO=raceopts; VBLANKS=${VBLANKS:-27000}
  RACEOPTS_KEYS=${RACEOPTS_KEYS:-19500:81 19550:81 19600:81 19650:79 19700:79 19750:79}; RACEOPTS_WANT=${RACEOPTS_WANT:-t5 l0 r0 d0}
  EXTRA_KEYS="20600:35:1,20610:35:0${EXTRA_KEYS:+,$EXTRA_KEYS}"
  export B3NATIVE_GAME_OPTIONS=${B3NATIVE_GAME_OPTIONS:-1920} B3_TRAFFIC_CHECK_TEST_AI=1 B3_TRAFFIC_CHECK_TRACE=1
  export B3NATIVE_TRAFFIC_CHECK=${TC_MODE:-2}
fi
# SCENARIO=unlockall (unlockall, tools/native/unlock_all.h): EXTRAS > PROGRESS > UNLOCK EVERYTHING on a card with a new
# profile (UL_CARD: e.g. SCENARIO=profilename's OUT/card, a fresh card with "Ben 30" made by mouse and typing), the switch
# from $OUT/pc_settings.ini. UL_ROUTE=worldtour (the default): worldtour's path, the event finished by the test
# (B3_RACEOPTS_TEST_FINISH), shots of CRASH NAV's regions and events; the verdict: the switch on, every car open to the
# RIVAL rows (67 of 67), the race not counted for the profile (no progress, medal or achievement) and its records apart
# (records word ...-unlock-everything), and the card's profile file byte for byte as it was. UL_ROUTE=race: Single
# Event's path, shots of SELECT OPTIONS and SELECT CAR. UL_OFF=1: the same with the switch off (the before: the new
# profile's own unlocks; the World Tour race counts and the profile is saved)
ULK=0
if [ "${SCENARIO:-race}" = unlockall ]; then
  ULK=1
  [ -n "${UL_CARD:-}" ] && [ -d "$UL_CARD" ] || { echo "race_check: FAIL unlockall needs UL_CARD (a card with a new profile: SCENARIO=profilename's OUT/card)"; exit 1; }
  SAVES=$UL_CARD; mkdir -p "$OUT"
  printf 'unlock_everything = %s\n' "$([ "${UL_OFF:-0}" = 1 ] && echo 0 || echo 1)" > "$OUT/pc_settings.ini"
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
  if [ "${UL_ROUTE:-worldtour}" = worldtour ]; then
    SCENARIO=worldtour
    export B3_RACEOPTS_TEST_FINISH=${B3_RACEOPTS_TEST_FINISH:-400} B3_TEST_FINISH_ANY=1
    VBLANKS=${VBLANKS:-30000}; SHOTS=${SHOTS:-9200,9600}
  else
    # (a new profile's first race: RACE TRAINING's pages after SELECT CAR -- Cross released and pressed again four times)
    # SELECT CAR: three Downs (the fourth Compact; locked on a new profile); on, it is raced; off, back Up to the first
    SCENARIO=race; SHOTS=${SHOTS:-9700,10100,10200,12000}; VBLANKS=${VBLANKS:-27000}
    EXTRA_KEYS="20800:29:0,20810:29:1,21200:29:0,21210:29:1,21600:29:0,21610:29:1,22000:29:0,22010:29:1${EXTRA_KEYS:+,$EXTRA_KEYS}"
  fi
fi
# SCENARIO=profilename (mac5): a fresh card (an empty folder under OUT), see below
if [ "${SCENARIO:-race}" = profilename ]; then SAVES=$OUT/emptycard; rm -rf "$SAVES"; mkdir -p "$SAVES"; fi
VBL=${VBLANKS:-23400}
mkdir -p "$OUT/shots" "$OUT/card"
rm -f "$OUT"/shots/live_*.png   # vu0n: this run's shots only (their hashes are printed)
# SCENARIO=wttraffic (wttraffic): EXTRAS > WORLD TOUR's TRAFFIC IN WORLD TOUR / TRAFFIC CHECK IN WORLD TOUR through
# B3NATIVE_WT_TRAFFIC (default "5,2": Extreme, Extreme) on worldtour's path, the race finished by the test: the verdict
# needs the event's latch ("this event's traffic Extreme, traffic check Extreme"), the traffic check on with World Tour's
# counting, the race shots fuller than the game's traffic (more than 20 vehicles; plain worldtour: 15), no records kept
# apart, no records or profile counts skipped, and the profile saved (World Tour's progress and records count)
WTT=0
if [ "${SCENARIO:-race}" = wttraffic ]; then
  WTT=1; SCENARIO=worldtour
  export B3NATIVE_WT_TRAFFIC=${B3NATIVE_WT_TRAFFIC:-5,2} B3_RACEOPTS_TEST_FINISH=${B3_RACEOPTS_TEST_FINISH:-400} B3_TEST_FINISH_ANY=1
  VBLANKS=${VBLANKS:-30000}; VBL=$VBLANKS
fi
# SCENARIO=wtextra (wtextra, tools/native/extra_cars.h): EXTRAS > EXTRA CARS IN WORLD TOUR. worldtour's path (its first
# event: a Compact race on the saves-100 card) with a CUSTOM car of COMP donor (WTX_CARS, else a copy of the disc's own
# PVEH/COMP/CAR7.BGV as COMP/CAR7: a disc folder needed), B3NATIVE_EXTRAS ELIMINATOR + CUSTOM CARS + the row (0x20110000);
# on SELECT CAR WT_CAR_DOWNS (10: past the class's own driveable cars) to it, the race taken with it and finished by the
# test (B3_RACEOPTS_TEST_FINISH, B3_TEST_FINISH_ANY): the verdict needs the class's list joined with it, the race's car
# XCUS/CAR1, its records kept apart (no records, options-extracars), the event counted for the profile, the profile saved,
# and the card without the extra car's id (either byte order) or "XCUS"
# WTX_JUNCTION=1 (the review of wtextra): then on through the results and the map to Waterfront's first Crash junction
# (Marina Mayhem, VBlank ~27500), which never opens SELECT CAR (its car from GetDriverCarID): the junction must load as
# the game's own race though XCUS/CAR1 is still the remembered car -- one extra car's race in the log, not two (keys
# timed for WT_CAR_DOWNS=10; to VBlank 29000)
# SCENARIO=wtnight (nightout): worldtour's path (its first event, a Compact race on the saves-100 card) with EXTRAS' NIGHT
# and RAIN on and NIGHT / RAIN IN WORLD TOUR Always as WT_COND asks (night, rain, nightrain; default nightrain), through
# B3NATIVE_EXTRAS (settings.h: NIGHT bit 23, RAIN 24, NIGHT IN WORLD TOUR 25-26, RAIN IN WORLD TOUR 27-28; 1 Always): the
# verdict needs the event's own choice ("a World Tour event Night rain (NIGHT Always, RAIN Always)"), the race taking it,
# and the race drawn at night / in the rain
WTN=0
if [ "${SCENARIO:-race}" = wtnight ]; then
  WTN=1; SCENARIO=worldtour
  case "${WT_COND:-nightrain}" in
    night) WTN_NAME="Night"; WTN_EXTRAS=$(( 1 << 23 | 1 << 25 )) ;;
    rain) WTN_NAME="Rain"; WTN_EXTRAS=$(( 1 << 24 | 1 << 27 )) ;;
    *) WTN_NAME="Night rain"; WTN_EXTRAS=$(( 1 << 23 | 1 << 24 | 1 << 25 | 1 << 27 )) ;;
  esac
  export B3NATIVE_EXTRAS=$(printf "0x%08X" $(( WTN_EXTRAS | 1 << 16 )))   # (ELIMINATOR: on by default)
fi
# SCENARIO=trackstart (seamless): the seamless race start from the track showroom, on trackroom's path drawn every frame
# (the bench: the room is made and the transition runs only on drawn frames). TRACKSTART picks the path: plain (Select
# on the first track), backquick (Back to SELECT OPTIONS and Continue 200 VBlanks on: a new random track), backlong (the
# same 600 VBlanks on: the prefetch dropped as the car page is left), ab (Back, REGION Right, Continue: another track).
# The verdict: the transition logged and the race's prefetch taken; with Back, the first prefetch dropped
# (Its race is the event its menus reach -- US/P2_V2, 1 lap, on the logical schedule (2026-12-23): it checks the seamless start from the showroom, not a track.)
TSTART=""
if [ "${SCENARIO:-race}" = trackstart ]; then
  TSTART=${TRACKSTART:-plain}; SCENARIO=trackroom
  ts_h="17900:81 18300:29 19100:29 19900:29"; ts_t="23700:29 24500:29 24600:29:1"
  case $TSTART in
    plain) TRACKROOM_KEYS="$ts_h $ts_t" ;;
    backquick) TRACKROOM_KEYS="$ts_h 21000:42 21200:29 $ts_t" ;;
    backlong) TRACKROOM_KEYS="$ts_h 21000:42 21600:29 $ts_t" ;;
    ab) TRACKROOM_KEYS="$ts_h 21000:42 21200:79 21400:29 $ts_t" ;;
    *) echo "race_check: FAIL TRACKSTART=$TSTART (plain, backquick, backlong or ab)"; exit 1 ;;
  esac
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--bench 640x360"; FE_SHOTS=${FE_SHOTS:-9800,11000,13150}
fi
# SCENARIO=customrivals (customrivals, tools/native/extra_cars.h draw_rivals): EXTRAS > RIVALS USE CUSTOM CARS on
# raceopts' path with RACE's RIVALS' CARS Mixed (Down x7, Left x2: Your class wraps to Chosen, then Mixed; CR_MIXED=0: the race scenario,
# the game's own pick of your class), B3NATIVE_EXTRAS "all" with the row (0x7F3FF7), and a CUSTOM car of each racing class
# (CR_CARS: a folder laid out <CLS>/CARn.BGV, else copies of the disc's own COMP/CAR7, MSCL/CAR2, CUPE/CAR3, SPRT/CAR4,
# SUPR/CAR5, HEVY/CAR2 under those names: a disc folder needed). CR_EVERY=1: every rival slot that can takes one
# (B3_CUSTOM_RIVALS_TEST=every: the five-custom-rivals memory check). The verdict: the draw logged with at least one custom
# rival, each in a slot of its donor's class, each such car one of the race's, the records word "-custom-rivals"
# SCENARIO=wtrivals (customrivals): wtextra's path (World Tour's first event, a Compact race) with the player's own car
# (WT_CAR_DOWNS 0), RIVALS USE CUSTOM CARS on with EXTRA CARS IN WORLD TOUR (0x20112000) and CR_CARS' cars: the event's AI
# cars drawn (at least one custom: a Compact one is offered), the race's extra cars those, "-custom-rivals"
CR=0; WTR=0
cr_cars() {
  if [ -n "${CR_CARS:-}" ]; then export B3_CUSTOM_CARS=$CR_CARS; return; fi
  for c in COMP/CAR7 MSCL/CAR2 CUPE/CAR3 SPRT/CAR4 SUPR/CAR5 HEVY/CAR2; do
    [ -f "$GAME/PVEH/$c.BGV" ] || { echo "race_check: FAIL SCENARIO=$1 needs a disc folder or CR_CARS (a cars folder)"; exit 1; }
    mkdir -p "$OUT/crcars/${c%/*}"; cp "$GAME/PVEH/$c.BGV" "$OUT/crcars/$c.BGV"
  done
  export B3_CUSTOM_CARS=$OUT/crcars
}
if [ "${SCENARIO:-race}" = customrivals ]; then
  CR=1; cr_cars customrivals
  export B3NATIVE_EXTRAS=${B3NATIVE_EXTRAS:-0x7F3FF7}
  [ "${CR_EVERY:-0}" = 1 ] && export B3_CUSTOM_RIVALS_TEST=every
  if [ "${CR_MIXED:-1}" = 1 ]; then
    SCENARIO=raceopts
    # (Left twice: the row's first value wraps to Chosen, then Mixed -- chooserivals added Chosen after Mixed)
    RACEOPTS_KEYS=${RACEOPTS_KEYS:-19450:81 19500:81 19550:81 19600:81 19650:81 19700:81 19750:81 19820:80 19870:80}; RACEOPTS_WANT=${RACEOPTS_WANT:-t2 l0 r0 d0 c8}
  else
    SCENARIO=race
  fi
fi
if [ "${SCENARIO:-race}" = wtrivals ]; then
  WTR=1; SCENARIO=wtextra; cr_cars wtrivals; WTX_CARS=$B3_CUSTOM_CARS
  export B3NATIVE_EXTRAS=${B3NATIVE_EXTRAS:-0x20112000}
  [ "${CR_EVERY:-0}" = 1 ] && export B3_CUSTOM_RIVALS_TEST=every
  WT_CAR_DOWNS=${WT_CAR_DOWNS:-0}
fi
WTX=0
if [ "${SCENARIO:-race}" = wtextra ]; then
  WTX=1; SCENARIO=worldtour
  if [ -z "${WTX_CARS:-}" ]; then
    [ -f "$GAME/PVEH/COMP/CAR7.BGV" ] || { echo "race_check: FAIL SCENARIO=wtextra needs a disc folder or WTX_CARS (a cars folder)"; exit 1; }
    mkdir -p "$OUT/wtcars/COMP"; cp "$GAME/PVEH/COMP/CAR7.BGV" "$OUT/wtcars/COMP/CAR7.BGV"
  fi
  export B3_CUSTOM_CARS=${WTX_CARS:-$OUT/wtcars} B3NATIVE_EXTRAS=${B3NATIVE_EXTRAS:-0x20110000}
  export B3_RACEOPTS_TEST_FINISH=${B3_RACEOPTS_TEST_FINISH:-400} B3_TEST_FINISH_ANY=1
  WT_CAR_DOWNS=${WT_CAR_DOWNS:-10}; VBLANKS=${VBLANKS:-$([ "${WTX_JUNCTION:-0}" = 1 ] && echo 29000 || echo 34000)}; VBL=$VBLANKS
  SHOTS=${SHOTS:-10306,11100}
fi
# SCENARIO=soundguard (carsound, 1.4.1: the 1.4.0 race-start crashes of issue #38 and a report with a community car
# pack): car files whose engine sound models name waves their banks lack, made here from the disc folder's own files
# (nothing kept in the tree), on customseries' path. Two CUSTOM cars of donor SUPR/CAR10, each SUPR/CAR4's file by
# car.ini: "sg-a" with no banks of its own (#38: extra_cars.h gives it its donor's engine sound models in place of its
# own) and "sg-b" with copies of the donor's banks as its own (its models kept: sound_guard.h repairs the high model as
# the race starts); SG_CAR=1 (default) races sg-a, 2 sg-b. And a mod (MODS_DIR $OUT/sgmods) giving each SUPR/CAR1..9 the
# next one's .BGV (the donor's own left as it is): the rivals' (the donor's class) low models, repaired by sound_guard.
# The verdict adds those repairs. SG_OFF=1 (with SG_CAR=2 only): the guard off (B3NATIVE_SOUND_GUARD=0, 1.4.0's behaviour):
# PASS only when the race's start crashes in CGtSoundRealVoice::Start (#38's fault; EXPECT_CRASH below)
# (Its race is the event its menus reach -- US/P2_V2, 1 lap, on the logical schedule (2026-12-23): it checks the sound guard's repairs, not a track.)
SG=0
if [ "${SCENARIO:-race}" = soundguard ]; then
  SG=1; SCENARIO=customseries
  [ -f "$GAME/PVEH/SUPR/CAR10.BGV" ] || { echo "race_check: FAIL SCENARIO=soundguard needs a disc folder (B3_GAME_DIR, not an image)"; exit 1; }
  rm -rf "$OUT/sgcars" "$OUT/sgmods"
  mkdir -p "$OUT/sgcars/sg-a" "$OUT/sgcars/sg-b" "$OUT/sgmods/sg-mismatch/data/PVEH/SUPR"
  for c in sg-a sg-b; do
    cp "$GAME/PVEH/SUPR/CAR4.BGV" "$OUT/sgcars/$c/car.bgv"
    printf 'name = %s\ndonor = SUPR/CAR10\nmodel = car.bgv\n' "$c" > "$OUT/sgcars/$c/car.ini"
  done
  cp "$GAME/PVEH/SUPR/CAR10.HWD" "$OUT/sgcars/sg-b/car.hwd"; cp "$GAME/PVEH/SUPR/CAR10.LWD" "$OUT/sgcars/sg-b/car.lwd"
  printf 'hwd = car.hwd\nlwd = car.lwd\n' >> "$OUT/sgcars/sg-b/car.ini"
  printf '[mod]\nid = sg-mismatch\nname = sound_guard check\nversion = 1\napi = 1\n' > "$OUT/sgmods/sg-mismatch/mod.ini"
  for n in $(seq 1 9); do cp "$GAME/PVEH/SUPR/CAR$((n % 9 + 1)).BGV" "$OUT/sgmods/sg-mismatch/data/PVEH/SUPR/CAR$n.BGV"; done
  export B3_CUSTOM_CARS=$OUT/sgcars
  MODS=sg-mismatch; MODS_DIR=$OUT/sgmods; CUSTOM_CAR_DOWNS=$(( ${SG_CAR:-1} - 1 ))
  # readfix (R11): SG_NOCACHE=1 (with SG_CAR=1): a user folder whose cache cannot be written (a file named cache) -- sg-a's
  # model with its donor's engine sound cannot be made, so it must race as its donor; the load had waited for ever
  if [ "${SG_NOCACHE:-0}" = 1 ]; then
    [ "${SG_CAR:-1}" = 1 ] || { echo "race_check: FAIL SG_NOCACHE=1 is for SG_CAR=1 (sg-a: the car that needs its donor's sound cached)"; exit 1; }
    rm -rf "$OUT/nocache-user"; mkdir -p "$OUT/nocache-user"; echo "not a folder" > "$OUT/nocache-user/cache"
    export B3PORT_USER_DIR="$(realpath "$OUT/nocache-user")"
  fi
  if [ "${SG_OFF:-0}" = 1 ]; then   # (the high model's fault, at the race's start: sg-b's; the rivals' is not certain to fault)
    [ "${SG_CAR:-1}" = 2 ] || { echo "race_check: FAIL SG_OFF=1 is for SG_CAR=2 (sg-b, whose high model faults at the race's start)"; exit 1; }
    export B3NATIVE_SOUND_GUARD=0 EXPECT_CRASH=${EXPECT_CRASH:-Start__17CGtSoundRealVoice}
  fi
fi
# SCENARIO=customseries CUSTOM_IN_SERIES=1 (custcars): EXTRAS > CUSTOM CARS IN THEIR SERIES on ("all+0x4000": native_play's
# "all", settings.h kExtrasAll, and the row's bit 14, unless B3NATIVE_EXTRAS is given). Without B3_CUSTOM_CARS a folder made here from the disc folder's own files (links in $OUT,
# nothing kept in the tree): 25 Compacts (COMP/CAR7: COMPACT's page holds 10, its SERIES 2 the other 15), 2 Heavyweights
# (HEVY/CAR1), 1 Special (HSPC/CAR20). CUSTOM_RIGHTS counts the layout's series: COMPACT, COMPACT 2, MUSCLE, ...
# The verdict adds the layout's line and SELECT CAR on a CUSTOM car in a class's series (or one of its later pages);
# CIS_OPENS=<series>,<row>: SELECT CAR must open there (a remembered car: B3_EXTRA_CARS=seed=...)
if [ "${CUSTOM_IN_SERIES:-0}" = 1 ]; then
  export B3NATIVE_EXTRAS=${B3NATIVE_EXTRAS:-all+0x4000}
  if [ -z "${B3_CUSTOM_CARS:-}" ]; then
    [ -f "$GAME/PVEH/COMP/CAR7.BGV" ] || { echo "race_check: FAIL CUSTOM_IN_SERIES=1 needs a disc folder or B3_CUSTOM_CARS"; exit 1; }
    rm -rf "$OUT/iscars"
    is_car() { mkdir -p "$OUT/iscars/$1"; ln -s "$GAME/PVEH/$2.BGV" "$OUT/iscars/$1/car.bgv"; printf 'name = %s\ndonor = %s\n' "$3" "$2" > "$OUT/iscars/$1/car.ini"; }
    for n in $(seq -w 1 25); do is_car "c$n" COMP/CAR7 "COMPACT MOD $n"; done
    is_car h1 HEVY/CAR1 "HEAVY MOD 1"; is_car h2 HEVY/CAR1 "HEAVY MOD 2"; is_car s1 HSPC/CAR20 "SPECIAL MOD 1"
    export B3_CUSTOM_CARS=$OUT/iscars
  fi
fi
[ -x "$NP" ] || { echo "race_check: FAIL no $NP"; exit 1; }
# iso1: GAME may be the disc image itself (.iso / .bin / .chd, read in place: include/b3asset/discfs.h)
[ -f "$GAME/SLUS_210.50" ] || [ -f "$GAME" ] || { echo "race_check: FAIL no disc folder or image ($GAME)"; exit 1; }
[ -n "$SAVES" ] && [ -d "$SAVES" ] || { echo "race_check: FAIL no card folder (SAVES=$SAVES: a memory card folder with a profile, e.g. the 100 % save; set it in local.env)"; exit 1; }
rsync -a --delete "$SAVES/" "$OUT/card/"   # a scratch copy: the game writes to it
# records3: SCENARIO=ddboards on a card with no records board (the standard saves-100): one made by the port from the
# card's own records (save_tool board: its game save's tables, tools/native/records_board.h), on the copy only, so the
# check always switches to a board (the save_tool beside native_play, else make's)
if [ "${SCENARIO:-race}" = ddboards ] && ! ls "$OUT"/card/records/*/*.b3rec >/dev/null 2>&1; then
  ST="$(dirname "$NP")/save_tool"
  [ -x "$ST" ] || make -s "$ST" >/dev/null 2>&1 || make -s save_tool >/dev/null 2>&1
  [ -x "$ST" ] || ST=build/save_tool
  "$ST" board options-check --saves "$OUT/card" || { echo "race_check: FAIL no records board made for ddboards ($ST)"; exit 1; }
fi
# Start at 9000 (title), Cross at 15500 and 16300 (LOAD PROFILE, PROFILE 1; save1: its "Load successful" is answered
# by tools/native/card_silence.h, so no CONTINUE), Down + Cross (Single Event),
# Cross every 800 (Race, Select options, Select Car), then Cross held from 20400 (accelerate). Keys (mac4's layout,
# docs/mac.md §5): Escape (41) = Start, Z (29) = Cross everywhere, Down (81) = D-pad down in menus.
K="9000:41:1,9010:41:0"
for v in $(seq 15500 800 16300); do K="$K,$v:29:1,$((v+10)):29:0"; done
K="$K,17900:81:1,17910:81:0,18300:29:1,18310:29:0"
for v in $(seq 19100 800 19900); do K="$K,$v:29:1,$((v+10)):29:0"; done
K="$K,20400:29:1"
if [ "$ULK" = 1 ]; then   # unlockall's race route (above): SELECT CAR's Downs (and Ups, off) before its Cross
  for v in 20000 20060 20120; do K="$K,$v:81:1,$((v+10)):81:0"; done
  [ "${UL_OFF:-0}" = 1 ] && for v in 20250 20300 20350; do K="$K,$v:82:1,$((v+10)):82:0"; done
  K="$(echo "$K" | tr ',' '\n' | sort -t: -k1,1n | paste -sd, -)"
fi
# TITLE_START_AT=<VBlank> (titlefast, tools/native/title_fast.h): the title's Start there instead of at 9000 (the title
# takes input at VBlank 4680; the game's own wait would ignore Start until 4746). Its race then starts that much sooner:
# VBLANKS short of the race only (the verdict then fails on the race shots: read the log's title lines)
if [ -n "${TITLE_START_AT:-}" ]; then K="$TITLE_START_AT:41:1,$((TITLE_START_AT+10)):41:0${K#9000:41:1,9010:41:0}"; fi
# SKIP_MOVIE_AT=<VBlank> (mac4): Space (Cross in menus) there, during the front-end movie (Titles30 plays from ~2100 to
# 5522): the port's movie skip (tools/native/movie_skip.h) must end it and the rest of the script still reach the race
# (the title then comes ~100 VBlanks later, and its attract replay of Titles30 ~5500 after that: so the title's Start
# moves to SKIP_MOVIE_AT + 400)
if [ -n "${SKIP_MOVIE_AT:-}" ]; then
  K="$SKIP_MOVIE_AT:44:1,$((SKIP_MOVIE_AT+10)):44:0,$((SKIP_MOVIE_AT+400)):41:1,$((SKIP_MOVIE_AT+410)):41:0${K#9000:41:1,9010:41:0}"
fi
# SCENARIO=nowplaying (musicskip): the music skip (1 = L2) pressed in the race at NP_SKIP_AT (default 22000): with the
# other app playing it goes to the app (the file reader appends "next" to $OUT/now_playing.txt.commands), not the game
if [ "${SCENARIO:-race}" = nowplaying ]; then
  K="$K,${NP_SKIP_AT:-22000}:30:1,$(( ${NP_SKIP_AT:-22000} + 10 )):30:0"
fi
# SCENARIO=takedown (mac4): also boost (Left Shift = R1) held from 20500 and a weave left / right every 4 s, to ram
# rivals into the scenery for a takedown (the Mac crash of 2026-11-08 came at the first takedown); VBLANKS default 27000
if [ "${SCENARIO:-race}" = takedown ]; then
  VBL=${VBLANKS:-27000}
  K="$K,20500:225:1"
  for v in $(seq 20700 240 $((VBL - 200))); do K="$K,$v:80:1,$((v+50)):80:0,$((v+120)):79:1,$((v+170)):79:0"; done
fi
if [ "$XROWS" = blinkers ]; then
  SHOTS=${SHOTS:-11493,11535,11830,11871}
  printf '%s\n' "${BLINK_INI:-turn_signals = 1}" > "$OUT/pc_settings.ini"
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
  PACE_FROM=${PACE_FROM:-21300}
fi
if [ "$XROWS" = rrparts ]; then
  printf '%s\n' "${RR_INI:-road_rage_parts = 1}" > "$OUT/pc_settings.ini"
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
fi
# SCENARIO=chooserivals (chooserivals, tools/native/race_options.h pick_rival_cars): the race with RIVALS' CARS Chosen
# (B3NATIVE_TEST_RIVAL_CARS=9: the SELECT OPTIONS row without its keys) and PC SETTINGS' RIVAL rows from $OUT/pc_settings.ini:
# rival 1 Tuned Muscle (13) in paint 5 (4), rival 2 Compact Type 1 (0), rival 3 Trash Truck (66), 4 and 5 Random. The log
# must show each slot so (the game's pick kept for 4 and 5). CR_INI: more lines for the file (eightcol: "eight_colours = 1",
# "rival4_paint = 7": rival 4, the game's car, in paint 8, its slot kept from RIVAL EXTRA PAINTS)
if [ "${SCENARIO:-race}" = chooserivals ]; then
  printf 'extra_rivals_cars = 1\nrival1_car = 13\nrival1_paint = 4\nrival2_car = 0\nrival3_car = 66\n%s\n' "${CR_INI:-}" > "$OUT/pc_settings.ini"
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
fi
# SCENARIO=crashbreaker (gameopts, tools/native/game_options.h): the takedown scenario's driving with CRASHBREAKER IN EVERY
# MODE on ($B3NATIVE_GAME_OPTIONS bit 1) and E (the keyboard's Crashbreaker, R2) tapped every 20 VBlanks: a crash of the player's
# car is armed and fired in a RACE (the verdict: the log's "Crashbreaker fired" and its races kept apart).
# SCENARIO=mirror: the race with MIRROR MODE on (bit 0) and the takedown's weave (the steering negated;
# the verdict: the race latched MIRROR MODE, records kept apart)
# (MIRROR_INI=1: the row through the settings file instead of $B3NATIVE_GAME_OPTIONS, below)
if [ "${SCENARIO:-race}" = crashbreaker ] || [ "${SCENARIO:-race}" = mirror ]; then
  VBL=${VBLANKS:-27000}
  # (the scenario's option added to any asked for: the golden's baseline.sh exports 0)
  # (CB_PLAIN=1: the crashbreaker drive without the option, to compare with)
  if [ "$SCENARIO" = crashbreaker ] && [ "${CB_PLAIN:-0}" = 1 ]; then export B3NATIVE_GAME_OPTIONS=0
  # (CB_CARS=0..3: CRASHBREAKER AFTER, the vehicles the crash must hit first; default 0, ready at once)
  elif [ "$SCENARIO" = crashbreaker ]; then export B3NATIVE_GAME_OPTIONS=$(( ${B3NATIVE_GAME_OPTIONS:-0} | 2 | ${CB_CARS:-0} << 2 | ${CB_TIERS:-0} << 20 )); else export B3NATIVE_GAME_OPTIONS=$(( ${B3NATIVE_GAME_OPTIONS:-0} | 1 )); fi
  # (trafficboom: CB_TIERS=1 adds CRASHBREAKER TIERS: the verdict then wants its line at each Crashbreaker)
  # gameoptsfix (pre4.2): MIRROR_INI=1 takes MIRROR MODE (and MIRROR_INI_ROWS, e.g. "party_kamikaze_traffic = true") from
  # the renderer's --settings, as a player's run does, with no $B3NATIVE_GAME_OPTIONS: the path every build from gameopts
  # to pre4.2 left at 0 (native_play's g_game_options copied before its lookup) while the env path passed every check
  if [ "$SCENARIO" = mirror ] && [ "${MIRROR_INI:-0}" = 1 ]; then
    unset B3NATIVE_GAME_OPTIONS
    printf 'mirror_mode = true\n%s\n' "${MIRROR_INI_ROWS:-}" > "$OUT/pc_settings.ini"
    RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
  fi
  E=""
  # (CB_NOBOOST=1: no boost held: boost held in a crash is Impact Time's slow motion, so the crash never ends)
  # (CB_BOOST_UNTIL=<VBlank>: boost released there, so a crash under way can end)
  [ "${CB_NOBOOST:-0}" = 1 ] || K="$K,20500:225:1"
  [ -n "${CB_BOOST_UNTIL:-}" ] && E="$E ${CB_BOOST_UNTIL}:225:0"
  for v in $(seq 20700 240 $((VBL - 200))); do E="$E $v:80:1 $((v+50)):80:0 $((v+120)):79:1 $((v+170)):79:0"; done
  if [ "$SCENARIO" = crashbreaker ]; then for v in $(seq 20705 20 $((VBL - 100))); do E="$E $v:8:1 $((v+6)):8:0"; done; fi
  # (the crash the check needs, supplied: the nearest rival takes player 1 down at CB_CRASH_AT -- nemesis.h's test
  #  takedown, B3_NEMESIS_TEST y; the scripted drive itself no longer crashes on the logical schedule; CB_CRASH_AT= off)
  if [ "$SCENARIO" = crashbreaker ] && [ -n "${CB_CRASH_AT-21400}" ]; then export B3_NEMESIS_TEST=${B3_NEMESIS_TEST:-${CB_CRASH_AT-21400}:y}; fi
  # CB_MODE=timeattack|roadrage: that mode instead of RACE (SELECT MODE's Downs, as those scenarios do)
  if [ "$SCENARIO" = crashbreaker ] && [ -n "${CB_MODE:-}" ]; then
    n=1; [ "$CB_MODE" = roadrage ] && n=2
    D=""; for k in $(seq 1 $n); do v=$((18700 + 100 * k)); D="$D,$v:81:1,$((v+10)):81:0"; done
    K="${K/,19100:29:1/$D,19100:29:1}"
  fi
  K="$K,$(echo $E | tr ' ' '\n' | sort -t: -k1,1n | paste -sd, -)"   # (the keys in VBlank order)
fi
# SCENARIO=party (party1, tools/native/party_modes.h): the race with GAME > PARTY MODES' buttons on ($B3NATIVE_GAME_OPTIONS,
# default 1920: MOON JUMP High, CRASH ON DEMAND, AI DRIVER BUTTON; PARTY_OPTS adds others, e.g. 2048 KAMIKAZE TRAFFIC): MOON JUMP
# (4) held 21100-21160, CRASH (5) at 21500, AI DRIVER (6) at 22200 and 22800. The verdict: each acted (the log's lines).
# The finished car (the AI keeps it): B3_RACEOPTS_TEST_FINISH=400 PARTY_AI_AT="21000 22400" VBLANKS=24000 (the laps done
# by 22268; the second press refused)
if [ "${SCENARIO:-race}" = party ]; then
  VBL=${VBLANKS:-23400}
  export B3NATIVE_GAME_OPTIONS=${B3NATIVE_GAME_OPTIONS:-$(( 1920 | ${PARTY_OPTS:-0} ))}
  # (PARTY_AI_AT="<VBlank> <VBlank> ...": the AI DRIVER presses there instead; with B3_RACEOPTS_TEST_FINISH a press after the
  # finish must be refused: the verdict then wants the log's "has finished: it stays the AI's")
  AI=""; for v in ${PARTY_AI_AT:-22200 22800}; do AI="$AI,$v:35:1,$((v+10)):35:0"; done
  K="$K,21100:33:1,21160:33:0,21500:34:1,21510:34:0$AI"
fi
# SCENARIO=steer (gameopts' proof that MIRROR MODE steers by the screen): the race with one steering input held from 21000 to
# 21300, STEER=left|right, STEER_DEV=key (the arrow keys: the D-pad and the stick together, as the keyboard steers) | dpad |
# stick (a scripted Xbox pad, B3NATIVE_TEST_PAD as padlayout's: the D-pad alone, or the left stick alone: codes 38 / 39),
# and the RAM
# hashed every 200 VBlanks from 21000 (B3NATIVE_RAM_HASH). Mirrored + right must leave the game exactly as plain + left
# (the same hashes), and plain left / right must differ.
if [ "${SCENARIO:-race}" = steer ]; then
  VBL=${VBLANKS:-22400}
  export B3NATIVE_RAM_HASH=${B3NATIVE_RAM_HASH:-21000-22400:200}
  if [ "${STEER_DEV:-key}" = key ]; then
    c=80; [ "${STEER:-left}" = right ] && c=79
    K="$K,21000:$c:1,21300:$c:0"
  else
    export B3NATIVE_TEST_PAD=xbox
    P=1024; S=$P; ST=$((P+6)); DD=$((P+12)); RT=$((P+33))
    if [ "$STEER_DEV" = dpad ]; then c=$((P+13)); [ "${STEER:-left}" = right ] && c=$((P+14)); else c=$((P+38)); [ "${STEER:-left}" = right ] && c=$((P+39)); fi
    K="9000:$ST:1,9010:$ST:0"
    for v in $(seq 15500 800 16300); do K="$K,$v:$S:1,$((v+10)):$S:0"; done
    K="$K,17900:$DD:1,17910:$DD:0,18300:$S:1,18310:$S:0"
    for v in $(seq 19100 800 19900); do K="$K,$v:$S:1,$((v+10)):$S:0"; done
    K="$K,20400:$S:1,20410:$S:0,20410:$RT:1,21000:$c:1,21300:$c:0"
  fi
fi
# SCENARIO=orbitcam (orbitcam1, src/b3replay/orbitcam.h): the race with a scripted Xbox pad (B3NATIVE_TEST_PAD=$PAD,
# default xbox; none of its buttons used, the keys drive) and the mouse, once the race is driven (VBlank ~21071; in the
# race a poll a VBlank, poll = VBlank - 10108): the game's view (shot 10990); a right-button mouse drag to the right
# 21105-21125 (11020: looking right; back by ~21200); the stick left 21220-21250 (11145: looking left), left again
# 21270-21300 (11195, 11230: behind, held), then at rest (11252: easing back, 11285: the game's view again); the stick
# down 21440-21460 (11355: the eye up, looking down); back by the race shot 11500. That is ORBIT STYLE Swing
# (ORBIT_INI='orbit_style = 1'); with Look (orbitcam2, the default) the stick's direction is where the view looks: left
# 21220-21250, down 21270-21300 (behind), right 21440-21460, each eased back after the stick is let go. Paced from VBlank 21000 (PACE_FROM;
# the run takes ~40 s more: unpaced, the shots this close together hold the renderer back past the feed it keeps). ORBIT_INI: rows for the renderer's --settings (e.g. orbit_camera = 0: no orbit). The log must
# show the view taken by the stick and by the mouse, eased back after each (none of it with orbit_camera = 0; PAD=ps:
# the mouse's only)
if [ "${SCENARIO:-race}" = orbitcam ]; then
  export B3NATIVE_TEST_PAD=${PAD:-xbox}
  if printf '%s' "${ORBIT_INI:-}" | grep -q 'orbit_style *= *1'; then   # SWING (orbitcam1's): left, left again (behind), down
    K="$K,21220:1059:1,21250:1059:0,21270:1059:1,21300:1059:0,21440:1061:1,21460:1061:0"
  else   # LOOK (orbitcam2, the default): left, down (behind), right
    K="$K,21220:1059:1,21250:1059:0,21270:1061:1,21300:1061:0,21440:1060:1,21460:1060:0"
  fi
  MOUSE=${MOUSE:-21100:move:0.5:0.5,21105:down:3,21110:move:0.55:0.5,21115:move:0.6:0.5,21120:move:0.65:0.5,21125:up:3}
  SHOTS=${SHOTS:-10990,11020,11145,11195,11230,11252,11285,11355}
  PACE_FROM=${PACE_FROM:-21000}
  if [ -n "${ORBIT_INI:-}" ]; then
    printf '%s\n' "$ORBIT_INI" > "$OUT/pc_settings.ini"
    RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
  fi
fi
# SCENARIO=replaycams (replaycams, src/b3replay/replaycams.h; RACE REPLAY: tools/native/replay_view.h): the race with
# RACE REPLAY on ($B3_REPLAYS=1), boost and a weave as the takedown scenario's, the laps completed by the test
# (B3_RACEOPTS_TEST_FINISH=600), then REPLAY (F6, 63) on the results at 23600. The race: EU/M1_V1, 2 laps (the race
# scenario's front end; checked -- 2026-12-22: the logical schedule's menus reach it, where the cycle clock's had reached
# US/C3_V1's 3 laps, whose longer replay the keys were first written for); the replay plays from ~23730 (poll 13589) to
# ~25330 (poll 15197). In it the viewer's keys: ] (48) five times (GAME -> CHASE, FAR CHASE, BUMPER, ORBIT, TV), . (55:
# the next car, a rival: CHASE), ] again (TV), I (12) twice (the free camera on and off). Shots: each angle, the rival's
# two, the free camera, and the results after it (the cameras off). REPLAYCAMS_INI:
# rows for the renderer's --settings (e.g. replay_camera_stay = 1). The log must show each angle, the rival, the free
# camera on and off, and the cameras off once the replay is over
if [ "${SCENARIO:-race}" = replaycams ]; then
  export B3_REPLAYS=1 B3_RACEOPTS_TEST_FINISH=${B3_RACEOPTS_TEST_FINISH:-600}
  VBL=${VBLANKS:-26600}
  K="$K,20500:225:1"
  for v in $(seq 20700 240 22380); do K="$K,$v:80:1,$((v+50)):80:0,$((v+120)):79:1,$((v+170)):79:0"; done
  K="$K,22700:225:0,22800:29:0,23600:63:1,23610:63:0"
  for v in 23900 24050 24200 24350 24500; do K="$K,$v:48:1,$((v+10)):48:0"; done
  K="$K,24650:55:1,24660:55:0,24800:48:1,24810:48:0,24950:12:1,24960:12:0,25100:12:1,25110:12:0"
  # a scripted Xbox pad: D-pad up in the replay (25200: the viewer's, the game gets nothing), D-pad down on the results
  # page just after the replay leaves (~25330; 25450: the game's)
  export B3NATIVE_TEST_PAD=${B3NATIVE_TEST_PAD:-xbox}
  K="$K,25200:1035:1,25220:1035:0,25450:1036:1,25470:1036:0"
  SHOTS=${SHOTS:-13860,14010,14160,14310,14460,14610,14760,14910,15050,15400}
  # readfix (R8): REPLAY_RETRY=1 -- after the replay, on to RETRY (REPLAY_RETRY_KEYS) and the race again: achievements'
  # "the race again" exactly once (the replay's own clock never counts, the RETRY's does)
  if [ "${REPLAY_RETRY:-0}" = 1 ]; then
    VBL=${VBLANKS:-29000}
    # (Continue on the first results page; the second's CONTINUE / RETRY: Down, Cross; Up, Cross for a box on NO, if any;
    #  then the race again, accelerating)
    K="$K,${REPLAY_RETRY_KEYS:-25700:29:1,25710:29:0,26000:81:1,26010:81:0,26200:29:1,26210:29:0,26500:82:1,26510:82:0,26700:29:1,26710:29:0,27200:29:1}"
    SHOTS="$SHOTS,${REPLAY_RETRY_SHOTS:-15800,16000,16300,16600,17200,18000}"
    export RACE_AGAIN_OK=1
  fi
  if [ -n "${REPLAYCAMS_INI:-}" ]; then
    printf '%s\n' "$REPLAYCAMS_INI" > "$OUT/pc_settings.ini"
    RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
  fi
fi
# SCENARIO=camroll (camroll1, src/b3replay/orbitcam.h ChaseRoll): the race as it is (accelerator held: US/C2_V2 from the
# saves-100 card), with CAMERA ROLL from ROLL_INI (default `camera_roll = 2`, Strong; `camera_roll = 0`: off) through the
# renderer's --settings. Shots: 11300 (a straight: level), 11517, 11667 (the right-hand bend: about +5 and +7 degrees),
# 11917 (the left-hand one: about -5). The log must show the chase camera lean into a corner (none of it with
# camera_roll = 0); B3_ORBITCAM_LOG=1 logs the roll every tick.
if [ "${SCENARIO:-race}" = camroll ]; then
  # (scenetracks: pinned to US/C2_V2, the track of its straight and two bends; ROLL_TRACK=<index> another, unchecked)
  if [ -z "${ROLL_TRACK:-}" ]; then export B3NATIVE_MORE_RIVALS_TEST_TRACK=3; WANT_ROUTES="US/C2_V2"; WANT_WHY="its shots' straight and bends"
  else export B3NATIVE_MORE_RIVALS_TEST_TRACK=$ROLL_TRACK; fi
  SHOTS=${SHOTS:-11300,11517,11667,11917}
  printf '%s\n' "${ROLL_INI:-camera_roll = 2}" > "$OUT/pc_settings.ini"
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
fi
# SCENARIO=worldtour (mac5): World Tour (the main menu's first item) instead of Single Event, then Cross every 400 to
# 21600 (the globe, the event, its intro) and accelerate (the Mac crash of 2026-11-08 entering a World Tour race)
# WT_CAR_DOWNS=n (wtextra): on World Tour's SELECT CAR (up at ~19130) n Downs 60 VBlanks apart from 19700 before its
# Cross, everything after moved on by the same (the race's car the class's row n: past its own cars, an extra car)
if [ "${SCENARIO:-race}" = worldtour ]; then
  K="9000:41:1,9010:41:0"
  for v in $(seq 15500 800 16300); do K="$K,$v:29:1,$((v+10)):29:0"; done
  WTD=0
  if [ -n "${WT_CAR_DOWNS:-}" ]; then
    WTD=$((600 + 60 * WT_CAR_DOWNS))
    for k in $(seq 1 "$WT_CAR_DOWNS"); do v=$((19640 + 60 * k)); K="$K,$v:81:1,$((v+10)):81:0"; done
    VBL=${VBLANKS:-$((23400 + WTD))}
  fi
  for v in $(seq 17900 400 21600); do [ "$v" -gt 19100 ] && v=$((v + WTD)); K="$K,$v:29:1,$((v+10)):29:0"; done
  if [ "$WTX" = 1 ] && [ "${WTX_JUNCTION:-0}" = 1 ]; then   # (no accelerator: the results, the points, the map)
    K="$K,24400:29:1,24410:29:0,26000:29:1,26010:29:0"
    for v in 26300 26450 26600 26750; do K="$K,$v:79:1,$((v+10)):79:0"; done   # (Right x4: Waterfront)
    K="$K,27000:29:1,27010:29:0,27500:29:1,27510:29:0"   # (Waterfront; its first event, Marina Mayhem)
  else
    K="$K,$((22000 + WTD)):29:1"
  fi
  K="$(echo "$K" | tr ',' '\n' | sort -t: -k1,1n | paste -sd, -)"   # (the keys in VBlank order)
fi
# unlockall's World Tour route: UL_REGION_DOWNS=n Downs on CRASH NAV's SELECT REGION (1 Europe, 2 Far East) before its
# Cross at 18300; UL_MAP_KEYS=<scancode>,... on the region's SELECT LOCATION map (open, past its welcome, from ~18700): its
# Cross moved from 18700 to after them, the keys 60 VBlanks apart from 18700 (81 Down, 82 Up, 79 Right, 80 Left)
if [ "$ULK" = 1 ] && [ "${SCENARIO:-race}" = worldtour ]; then
  for k in $(seq 1 "${UL_REGION_DOWNS:-0}"); do v=$((18050 + 60 * k)); K="$K,$v:81:1,$((v+10)):81:0"; done
  if [ -n "${UL_MAP_KEYS:-}" ]; then
    K="${K/,18700:29:1,18710:29:0/}"
    v=18700; for c in ${UL_MAP_KEYS//,/ }; do K="$K,$v:$c:1,$((v+10)):$c:0"; v=$((v + 60)); done
    K="$K,$((v + 40)):29:1,$((v + 50)):29:0"
  fi
  K="$(echo "$K" | tr ',' '\n' | sort -t: -k1,1n | paste -sd, -)"
fi
# SCENARIO=timeattack / roadrage / eliminator / crash (mac5; elim1): SINGLE EVENT > SELECT MODE (RACE, TIME ATTACK, ROAD RAGE,
# ELIMINATOR, CRASH) with one / two / three / four Downs before the mode's Cross at 19100 (four: 80 VBlanks apart from
# 18760), then the same Crosses and the accelerator (the other modes under STRICT=1)
# SCENARIO=crashtraffic (crashramfix): the Crash junction AS/C2_V2 (pinned below: the crash scenario's menus reach AS/C1_V1
# today), steered left (VBlank 22060-22140)
# into its traffic instead of the wall: an articulated lorry (cab 8000 kg, trailer 10000 kg), a 5000 kg lorry and cars
# wreck, the lorry and a car among those the junction sends to ram the player. Passes with crash_ram_fix's log of a
# vehicle without a trailer that rammed (its roll kick left armed as retail: tools/native/crash_ram_fix.h); with
# B3NATIVE_CRASH_RAM_FIX=0 the scenario runs without that check. To VBlank 23400 (the junction's first attempt).
if [ "${SCENARIO:-race}" = roadrage ] || [ "${SCENARIO:-race}" = crash ] || [ "${SCENARIO:-race}" = crashtraffic ] || [ "${SCENARIO:-race}" = timeattack ] || [ "${SCENARIO:-race}" = eliminator ]; then
  n=2; [ "$SCENARIO" = crash ] && n=4; [ "$SCENARIO" = crashtraffic ] && n=4; [ "$SCENARIO" = timeattack ] && n=1; [ "$SCENARIO" = eliminator ] && n=3
  D=""; for k in $(seq 1 $n); do v=$((18700 + 100 * k)); [ "$n" -gt 3 ] && v=$((18680 + 80 * k)); D="$D,$v:81:1,$((v+10)):81:0"; done
  K="${K/,19100:29:1/$D,19100:29:1}"
  # crash mode: its intro takes a fresh Cross (Continue) while the accelerator is held: release / press again a few
  # times, and run longer (the junction, the crash, the score)
  # elim1: the Eliminator held at full throttle: the player hits the scenery and is out at the end of lap 1 (~VBlank
  # 27000, when the last rival starts lap 2), then ELIMINATOR RESULTS; Cross released and Continue at 28000
  # ELIM_RIVALS0=1: on SELECT OPTIONS two Downs to RIVALS (TRACK is the second row) and Right (5 wraps to 0: raised to 1, one lap). The results' two
  # Continues (28000, 28700) lead to the autosave (the card's profile written: the scenario's profile check)
  # B1: to 32000 -- with the instant card the game's random first track (SELECT TRACK's highlight follows the frame
  # count) is US/C3_V1, whose race ends ~1500 VBlanks later; the Continues wait for their moments (MOMENTS_DIR)
  # logsched (1.6.0, the logical schedule): to 38200 -- its shorter boot moves that frame count again, to EU/M1_V1, where
  # the player is out ~6200 VBlanks later (the results at ~33250, the autosave's last page ~35400; 2800 after it as before)
  if [ "$SCENARIO" = eliminator ]; then
    VBL=${VBLANKS:-38200}
    [ "${ELIM_RIVALS0:-0}" = 1 ] && K="${K/,19900:29:1/,19550:81:1,19560:81:0,19650:81:1,19660:81:0,19780:79:1,19790:79:0,19900:29:1}"
    K="$K,27800:29:0,28000:29:1,28010:29:0,28700:29:1,28710:29:0"
    # ELIM_EXIT=1: then Back to the main menu (29400) and SINGLE EVENT again (29900): SELECT MODE opens on RACE
    [ "${ELIM_EXIT:-0}" = 1 ] && { VBL=${VBLANKS:-31000}; K="$K,29400:42:1,29410:42:0,29900:29:1,29910:29:0"; }
  fi
  if [ "$SCENARIO" = crash ]; then
    VBL=${VBLANKS:-27000}
    # (scenetracks: its timeline's junction, AS/C1_V1 -- the one its menus reach; a test stage, another, unchecked)
    [ -z "${B3NATIVE_CRASH_TEST_STAGE:-}" ] && { WANT_ROUTES="AS/C1_V1"; WANT_WHY="its timeline's junction and results"; }
    for v in 21000 21600 22200; do K="$K,$v:29:0,$((v+10)):29:1"; done
  fi
  if [ "$SCENARIO" = crashtraffic ]; then
    VBL=${VBLANKS:-23400}
    # (its junction pinned, AS/C2_V2's with the lorries: the hard-coded crash stage list's 56th -- SELECT TRACK's first
    #  highlight follows the frame count; checks only, more_rivals.h B3NATIVE_CRASH_TEST_STAGE)
    export B3NATIVE_CRASH_TEST_STAGE=${CT_STAGE:-56}
    [ -z "${CT_STAGE:-}" ] && { WANT_ROUTES="AS/C2_V2"; WANT_WHY="the junction's lorries"; }
    for v in 21000 21600; do K="$K,$v:29:0,$((v+10)):29:1"; done
    K="$K,22060:80:1,22140:80:0"
    SHOTS=${SHOTS:-12100,12450,12600,12700}   # (the pile-up; 10700 and 11500 are every scenario's)
  fi
fi
# SCENARIO=raceopts (raceopts, tools/native/race_options.h): SELECT OPTIONS' own rows set before Continue. RACEOPTS_MODE
# (0 RACE, 1 TIME ATTACK, 2 ROAD RAGE, 3 ELIMINATOR (elim1: no LAPS row); the Downs before the mode's Cross) and RACEOPTS_KEYS ("<VBlank>:<scancode> ..."
# between 19400 and 19880, the page's; default RACE: Down x3 to TRAFFIC, Left x2 = Off, Down, Left x2 = LAPS 1).
# (gearbox: RACE's TRANSMISSION is the sixth row: RACEOPTS_KEYS="19450:81 19500:81 19550:81 19600:81 19650:81 19750:79",
# RACEOPTS_WANT="t2 l0 r0 d0 m1"; SHIFT UP is U, scancode 24, e.g. EXTRA_KEYS="21000:24:1,21010:24:0")
# RACEOPTS_WANT: the options the race must take (default "t0 l1 r0 d0"); the verdict also needs the stage's lap count
# given, the profile and records left alone, and (Traffic Off) the race shots with the six race cars only.
# SCENARIO=extrascount (extrascount, records_guard.h extras_count): raceopts' race (TRAFFIC Off, LAPS 1: kept apart by
# default) with EXTRAS COUNT FOR PROGRESS on ($B3NATIVE_EXTRAS_COUNT, default 1), finished by the test, then Crosses to the
# front end's autosave: the records word counted, no record kinds held back, the profile's totals left to the game, the
# profile saved. B3NATIVE_EXTRAS_COUNT=0: the race's records kept apart, its progress counted all the same (records1,
# records_router.h: the router's "it counts for the profile"), the profile saved
# SCENARIO=achievements (records5, tools/native/achievements.h): the race (the game's own options) finished by the test
# (B3_RACEOPTS_TEST_FINISH), its results page shot, with the popup ($B3NATIVE_ACH_TOAST=1; every other scenario, the
# golden's too, judges and writes the achievements to its card copy, without the popup): the lap a new record on the card's own records (Record Breaker) and a win without a crash
# (Clean Sweep) unlocked, written to card/achievements/<slot>-p<n>.json, their popup drawn
# SCENARIO=nemesisach (records6): the same race with NEMESIS on (pc_settings.ini `nemesis = 1`), the card's nemesis.txt
# seeded with the race's first rival (slot 2, the 100 % card's race: NEM_SEED, its profile "Dwarf" in save file 1) as the
# profile's nemesis and its achievements file with a run of 2 (ACH_SEED, default 1-p0.json), player 1 taking that rival
# down through the game's own path (B3_NEMESIS_TEST, the rival 9 m away): Payback and Grudge Match unlocked, their popups
# drawn
ACH=0; NEMACH=0
if [ "${SCENARIO:-race}" = nemesisach ]; then
  NEMACH=1; SCENARIO=achievements
  # (scencheck: the seeded nemesis moved onto the rival really in slot 2 as the race loads (B3_NEMESIS_TEST_SEED), the
  #  takedown aimed at the nemesis's car (n); NEM_OTHER=1: at the nearest rival that is not the nemesis (o): PAYBACK and
  #  GRUDGE MATCH must then stay locked)
  export B3_NEMESIS_TEST=${B3_NEMESIS_TEST:-21150:$([ "${NEM_OTHER:-0}" = 1 ] && echo o || echo n)} B3_NEMESIS_LOG=1 B3_NEMESIS_TEST_SEED=${NEM_SEED_SLOT:-2}
  printf '%s\n' "${NEM_SEED:-d 1 5b55839b96d5a000 2 Dwarf}" "${NEM_SEED_N:-n 1 5b55839b96d5a000 0 Dwarf}" > "$OUT/card/nemesis.txt"
  printf 'nemesis = 1\n' > "$OUT/pc_settings.ini"
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
  mkdir -p "$OUT/card/achievements"
  printf '{\n  "version": 1,\n  "unlocked": {},\n  "traffic_takedowns": 0,\n  "nemesis_streak": 2,\n  "boards": []\n}\n' \
    > "$OUT/card/achievements/${ACH_SEED:-1-p0.json}"
  VBLANKS=${VBLANKS:-29000}   # (up to six popups, one after another: Payback and Grudge Match among the last)
  SHOTS=${SHOTS:-10700,11500,12200,12280,12360,12440,12520,12600,12800}   # (the popups after the shorter race: Payback ~12200, Grudge Match next)
fi
if [ "${SCENARIO:-race}" = achievements ]; then
  ACH=1; SCENARIO=race; VBLANKS=${VBLANKS:-24600}
  VBL=$VBLANKS   # (scencheck: VBL is set above from VBLANKS; this scenario's own length, nemesisach's too, took no effect)
  # (120 racing updates a lap: the race over before the player's first crash -- Clean Sweep is a win without one; on the
  #  logical schedule the scripted driving first crashes at race clock 7.57 s, the race now ends at ~6 s; the log names
  #  a crash: "achievements: player 1's car crashed (race clock N s)")
  export B3NATIVE_ACH_TOAST=1 B3_RACEOPTS_TEST_FINISH=${B3_RACEOPTS_TEST_FINISH:-120} B3_TEST_FINISH_ANY=1
  # (scencheck: its race pinned -- EU/C4_V2, 3 laps, the race it was written on -- by the test's track, not by keys; the last
  #  lap completed with the player first (B3_TEST_FINISH_LEAD: 2, the default here, the place set to 1 at that update, said in
  #  the log -- the scripted driving does not lead on the logical schedule; 1: held until it leads). ACH_CRASH=1: a rival
  #  takes player 1 down at ACH_CRASH_AT (B3_NEMESIS_TEST y): CLEAN SWEEP must then stay locked)
  export B3NATIVE_MORE_RIVALS_TEST_TRACK=${ACH_TRACK:-19} B3_TEST_FINISH_LEAD=${ACH_LEAD:-2}
  if [ "${ACH_CRASH:-0}" = 1 ] || [ "${ACH_RESTART:-0}" = 1 ]; then export B3_NEMESIS_TEST=${B3_NEMESIS_TEST:-${ACH_CRASH_AT:-21150}:y}; fi
  SHOTS=${SHOTS:-10700,11500,11800,11880,11960,12040,12120,12200,12280,12360}
  # readfix (R8): ACH_RESTART=1 -- the crash variant's crash (VBlank 21150, absolute), then the pause menu's RESTART
  # (Escape, Down, Enter, Up to YES, Enter: written 21275 .., tied to the race's moment, so ~21180 in today's runs) and
  # the race again, accelerating from written 21800, without a crash: CLEAN SWEEP must unlock (a restart is a race of its own; it had
  # kept the first attempt's crash). The timeline up to the race (MOM_UNTIL below); shots of the pause menu and after
  if [ "${ACH_RESTART:-0}" = 1 ]; then
    VBLANKS=${ACH_RESTART_VBLANKS:-26000}; VBL=$VBLANKS
    # (RESTART asks "Are you sure you want to restart?" on NO: Up to YES, Enter)
    EXTRA_KEYS="21270:29:0,21275:41:1,21285:41:0,21340:81:1,21350:81:0,21400:40:1,21410:40:0,21470:82:1,21480:82:0,21530:40:1,21540:40:0,21800:29:1${EXTRA_KEYS:+,$EXTRA_KEYS}"
    SHOTS=11240,11300,11380,11500,11800,12100,12400,12700
  fi
fi
EC=0
if [ "${SCENARIO:-race}" = extrascount ]; then
  EC=1; SCENARIO=raceopts; VBLANKS=${VBLANKS:-27600}; VBL=$VBLANKS
  export B3NATIVE_EXTRAS_COUNT=${B3NATIVE_EXTRAS_COUNT:-1} B3_RACEOPTS_TEST_FINISH=${B3_RACEOPTS_TEST_FINISH:-400} B3_TEST_FINISH_ANY=1
  ECK=""; for v in $(seq 25000 400 26600); do ECK="$ECK,$v:29:1,$((v+10)):29:0"; done
  EXTRA_KEYS="${ECK#,}${EXTRA_KEYS:+,$EXTRA_KEYS}"
fi
# SCENARIO=optmouse (optmouse, tools/native/menu_mouse.h): the mouse on an options page -- raceopts' path, the page's keys
# out of the way, the mouse at 1280 x 720 (B3NATIVE_MENU_TRACE): hover RIVALS (19400), a click on its value's right arrow
# (19455), a hover on the greyed TRACK (19550: no jump), hover LAPS (19600), a click on its left arrow (19655). The verdict:
# the hovers jumped to rows 2 and 4 (never to TRACK, row 1), the arrows pressed Right (00000020) and Left (00000080) and no
# Cross, and the race took LAPS 2 (Left from the track's 3)
OPTM=0
if [ "${SCENARIO:-race}" = optmouse ]; then
  OPTM=1; SCENARIO=raceopts
  export B3NATIVE_MENU_TRACE=1
  RACEOPTS_KEYS=${RACEOPTS_KEYS:-19870:0}; RACEOPTS_WANT=${RACEOPTS_WANT:-t2 l2 r0 d0}
  PACE_FROM=${PACE_FROM:-19300}   # (as pausemouse)
  MOUSE=${MOUSE:-19400:move:0.65:0.335,19450:move:0.816:0.335,19455:click:1,19550:move:0.3:0.268,19600:move:0.3:0.469,19650:move:0.487:0.469,19655:click:1}
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--size 1280x720"
fi
if [ "${SCENARIO:-race}" = raceopts ]; then
  # raceoptkeys: raceopts and extrascount press SELECT OPTIONS' LAPS row, which starts from the menus' track's own lap
  # count (which track SELECT TRACK's highlight gives follows the frame count): the menus' track set to US/C2_V2 -- 3
  # laps, the keys' Left x2 to 1 as written -- as the page prepares (B3NATIVE_RACE_TEST_MENU_TRACK, --strict only),
  # and named; RACEOPTS_TRACK=<index> another, unchecked. (trafficcheck / trafficboom take this path for TRAFFIC only:
  # a row with no per-track start, their menus' track left as it is)
  case "$SCEN_ASKED" in raceopts|extrascount|optmouse)   # (optmouse: its Left on LAPS from the track's 3 to 2)
    # (the page's track, which its rows start from, and the race request's -- more_rivals.h's test track -- the same)
    if [ -z "${RACEOPTS_TRACK:-}" ]; then export B3NATIVE_RACE_TEST_MENU_TRACK=3 B3NATIVE_MORE_RIVALS_TEST_TRACK=3; WANT_ROUTES="US/C2_V2"; WANT_WHY="the LAPS keys' starting count"
    else export B3NATIVE_RACE_TEST_MENU_TRACK=$RACEOPTS_TRACK B3NATIVE_MORE_RIVALS_TEST_TRACK=$RACEOPTS_TRACK; fi ;;
  esac
  n=${RACEOPTS_MODE:-0}
  D=""; for k in $(seq 1 $n); do [ "$n" = 0 ] && break; v=$((18700 + 100 * k)); D="$D,$v:81:1,$((v+10)):81:0"; done
  P=""; for t in ${RACEOPTS_KEYS:-19500:81 19550:81 19600:81 19650:80 19700:80 19750:81 19800:80 19850:80}; do
    v=${t%%:*}; c=${t#*:}; P="$P,$v:$c:1,$((v+10)):$c:0"; done
  K="${K/,19100:29:1/$D,19100:29:1}"
  K="${K/,19900:29:1/$P,19900:29:1}"
fi
# SCENARIO=morerivals (MORE RIVALS, tools/native/more_rivals.h): on SELECT OPTIONS two Downs to the game's own RIVALS row,
# then Right (MR_RIVALS - 5) times (5 -> 6 -> 7; default 7) before Continue: the race with MR_RIVALS + 1 cars, its
# records apart (options-rivals-N), the start grid checked (the TEST grid check: every car on the road and apart);
# MR_TRAFFIC_OFF=1 below: the renderer's race shots hold all of the race cars
if [ "${SCENARIO:-race}" = morerivals ]; then
  P=",19500:81:1,19510:81:0,19560:81:1,19570:81:0"
  for k in $(seq 1 $(( ${MR_RIVALS:-7} - 5 ))); do v=$((19620 + 60 * k)); P="$P,$v:79:1,$((v+10)):79:0"; done
  # MR_TRAFFIC_OFF=1: then Down to TRAFFIC and Left x2 (Normal -> Light -> Off): the race shots hold the race cars only,
  # so the renderer's vehicle count is the cars it was given (all of them: the capture's cars 7 and 8)
  [ "${MR_TRAFFIC_OFF:-0}" = 1 ] && P="$P,19780:81:1,19790:81:0,19820:80:1,19830:80:0,19860:80:1,19870:80:0"
  # MR_TRAFFIC_RIGHTS=<n> (jpdisc's heap check): then Down to TRAFFIC and Right n times from Normal (2: Busy, 3: Extreme)
  if [ "${MR_TRAFFIC_RIGHTS:-0}" -gt 0 ]; then
    P="$P,19780:81:1,19790:81:0"
    for k in $(seq 1 "$MR_TRAFFIC_RIGHTS"); do v=$((19800 + 30 * k)); P="$P,$v:79:1,$((v+10)):79:0"; done
  fi
  K="${K/,19900:29:1/$P,19900:29:1}"
  export B3NATIVE_MORE_RIVALS_TEST_GRID=1
fi
# SCENARIO=morerivalselim (MORE RIVALS with elim1): RACE's SELECT OPTIONS with RIVALS 7 (Down x2, Right x2), Back to SELECT
# MODE, ELIMINATOR (Down x3), its SELECT OPTIONS' Continue, SELECT CAR, the race: an Eliminator keeps the game's frame
# (no AI car past the game's 5: more_rivals.h takes a stale RIVALS above 5 as 5)
if [ "${SCENARIO:-race}" = morerivalselim ]; then
  VBL=${VBLANKS:-27000}
  K="${K%%,19100:29:1*},19100:29:1,19110:29:0,19500:81:1,19510:81:0,19560:81:1,19570:81:0,19680:79:1,19690:79:0,19740:79:1,19750:79:0"
  K="$K,19950:42:1,19960:42:0,20400:81:1,20410:81:0,20500:81:1,20510:81:0,20600:81:1,20610:81:0,20800:29:1,20810:29:0"
  K="$K,21600:29:1,21610:29:0,22400:29:1,22410:29:0,22900:29:1"
  SHOTS=${SHOTS:-12000,12400}
fi
# SCENARIO=finishcam (finishcam1, src/b3replay/finishcam.h): a race of one lap to its finish line: SELECT OPTIONS as
# raceopts' default (TRAFFIC Off, LAPS 1), the accelerator held; US/C2_V2 from the saves-100 card finishes near VBlank
# 28030 (poll 17923: the camera manager enters the finish state), the set pieces from there; to VBlank 31000. FINISH
# CAMERA from FINISH_INI (default `finish_camera = 1`; `finish_camera = 0`: the game's shot) through the renderer's
# --settings. Shots through set pieces 1-9: 17960 18100 18250 18360 18460 18560 18700 18850 19000 19150 19450 19750
# 20050 20350. The log must show the set pieces start at the finish (none of it with finish_camera = 0).
if [ "${SCENARIO:-race}" = finishcam ]; then
  P=""; for t in 19500:81 19550:81 19600:81 19650:80 19700:80 19750:81 19800:80 19850:80; do
    v=${t%%:*}; c=${t#*:}; P="$P,$v:$c:1,$((v+10)):$c:0"; done
  K="${K/,19900:29:1/$P,19900:29:1}"
  VBL=${VBLANKS:-31000}
  # (scenetracks: on US/C2_V2, the race whose finish its timing and shots were written for; raceoptkeys: the menus' own
  #  track set as SELECT OPTIONS prepares (B3NATIVE_RACE_TEST_MENU_TRACK, --strict only), so its LAPS keys (Left x2) go
  #  from US/C2_V2's 3 to 1 -- from the menus' EU/M1_V1 (2) they had wrapped to 8, a race that never finished by 31000;
  #  FINISH_TRACK=<index> another, unchecked)
  if [ -z "${FINISH_TRACK:-}" ]; then export B3NATIVE_RACE_TEST_MENU_TRACK=3 B3NATIVE_MORE_RIVALS_TEST_TRACK=3; WANT_ROUTES="US/C2_V2"; WANT_WHY="its finish's timing and set-piece shots"
  else export B3NATIVE_RACE_TEST_MENU_TRACK=$FINISH_TRACK B3NATIVE_MORE_RIVALS_TEST_TRACK=$FINISH_TRACK; fi
  SHOTS=${SHOTS:-17960,18100,18250,18360,18460,18560,18700,18850,19000,19150,19450,19750,20050,20350}
  printf '%s\n' "${FINISH_INI:-finish_camera = 1}" > "$OUT/pc_settings.ini"
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
fi
# SCENARIO=pause (mac5): Start (Escape) at 21600 opens the pause menu, Start again at 22200 resumes (the Mac report of
# 2026-11-08: a FOV blip and the options sliding in on open, a clunky resume, the music looping after it); shots with
# SHOTS around 10800 / 11100
if [ "${SCENARIO:-race}" = pause ]; then
  K="$K,21600:41:1,21610:41:0,22200:41:1,22210:41:0"
fi
# SCENARIO=pausesettings (mac5, 2026-11-09: settings in a race): the pause menu at 21600, Cross released, Down x4
# to its SETTINGS row (RESUME RESTART AUDIO CONTROLLERS SETTINGS QUIT), Cross: the log must show the page opened
if [ "${SCENARIO:-race}" = pausesettings ]; then
  VBL=${VBLANKS:-22800}
  K="$K,21600:41:1,21610:41:0,21900:29:0"
  for v in 22000 22100 22200 22300; do K="$K,$v:81:1,$((v+10)):81:0"; done
  K="$K,22400:29:1,22410:29:0"
fi
# fe1 (2026-11-10, goal: every front-end path under STRICT): the front-end tours. Each starts at the title as the race
# scenario does (Start at 9000, LOAD PROFILE / PROFILE 1 at 15500 / 16300: the main menu from ~17900) and drives one part
# of the menu tree with a fixed key timeline, a shot on each page (FE_SHOTS, polls; front-end polls run at ~VBlank / 2):
#   multiplayer   MULTIPLAYER (with a second controller, native_play --keys2): the setup pages of ROAD RAGE, TEAM CRUSH,
#                 DOUBLE IMPACT and PARTY CRASH, CHANGE NAMES, then RACE: options, G1 / G2 SELECT CAR (each player's
#                 Cross), the split-screen race start (both accelerating)
#                 MP_RESULTS=1 (gh40): both players' laps completed by the test (B3_RACEOPTS_TEST_FINISH with
#                 B3_TEST_FINISH_P2), on to RACE RESULTS (shot 18500): the results' car name read as retail
#                 (results_name_fix.h), no guest read outside RAM, the run to its VBlank limit
#   partycrash    MULTIPLAYER > PARTY CRASH (one controller, passed round): setup, car, the junction, a crash
#   teamcrush     issue #28: MULTIPLAYER > TEAM CRUSH (two controllers): Trailer Trash, G1 / G2 SELECT CAR, then every
#                 round 1: both players' Continue, Cross and boost held 900 VBlanks (player 2 from 120 VBlanks later) and
#                 the CRASHBREAKER (E, R2) tapped by both: player 2's goes off and its pop-up is taken down (1.4.0: a fatal guest
#                 pointer in func_003A3250, the draft's scene stride). The log must show crash_style_fix's line for
#                 player 2 and no crash. B3NATIVE_CRASH_STYLE_FIX=0 (the draft's): PASS only when it crashes in
#                 func_003A3250 (EXPECT_CRASH)
#   online        ONLINE: the no-adapter message box (string 105; native: no PS2 network adapter, platform_sif.cpp
#                 sceSifLoadModule) with the port's "Online play is coming soon." (online_message.h), OK; then the main
#                 menu's SETTINGS row: the PC SETTINGS page opened and closed
#   onlinecfg     online 0b (native_play --online, docs/online-native.md 4.1): ONLINE > the region notice > NETWORK CONFIGURATION
#                 ("1- PC Network") > ACCESSING NETWORK / CONNECTING TO EA SERVER > the game's own DISCONNECTED box (the lobby
#                 session refused: "The EA server connection has timed out"), NO
#   padreopen     issue #16: SETTINGS > CONTROLS > TRIGGER RUMBLE On then Off: the controllers opened again each time, at once
#   textfit       textfit (1.4.1): the online tour's way to PC SETTINGS with B3_TEXT_AUDIT=$OUT/textfit.tsv: every tab, row,
#                 value and description of the page, the paint panel and the next-start question, in English and every
#                 imported language, measured with the game's fonts against their boxes; PASS: 0 wider (the file lists them)
#   ddrewards     DRIVER DETAILS > PROGRESS (4 views), REWARDS (TROPHIES with an award presentation, YOUR GARAGE's car
#                 pages, SIGNATURE TAKEDOWNS, SPECIAL EVENTS, CRASH HEADLINES)
#   ddrecords     DRIVER DETAILS > RECORDS (RACING / CRASH / TEAM CRUSH tables), PROFILE (LOAD PROFILE from the card,
#                 SAVE PROFILE to it)
#   ddsettings    DRIVER DETAILS > SETTINGS (GAMEPLAY, AUDIO, VIDEO, CONTROLLERS, EA GAMES TRAX), TRAINING (a video),
#                 EXTRAS (a series video, the credits)
#   eatrax        eatrax1 (remaster-features §6.3): DRIVER DETAILS > SETTINGS > EA GAMES TRAX with a music folder of
#                 synthetic tones made here ($OUT/music: 4 tagged by file name, a long one and a non-Latin-1 one; or
#                 EATRAX_FILL=<n> more short ones, the cap of 2000), PLAYLIST Mixed: down to the first custom row (45),
#                 its mode to RACE, down three, OFF, confirm; the page again, down to row 45, a change and Back. The log
#                 must show the list (44 + n), a custom row's preview played, the modes saved ($OUT/music_modes.ini:
#                 races / off lines) and Back's restore
#   crashnav      WORLD TOUR's Crash Nav: the regions, a location, its event list, an ELIMINATOR event driven to its
#                 end (crashes, eliminated), the results, the BURNOUT POINTS page
#   crashicons    i19: Crash Nav's SELECT LOCATION with the cursor stepped across the Far East's locations (a shot each),
#                 then into Dockside (a Crash location): its SELECT EVENT page's map shows the junction's camera icon
#                 (CRASHICONS_STEPS, default 8)
#   carselect     SINGLE EVENT > RACE: the car select's series / car pages and the paint (Square: Color), then the race
#   garagecam     garagecam1 (src/b3replay/garagecam.h): the carselect path's SELECT CAR with a scripted pad
#                 (B3NATIVE_TEST_PAD=$PAD, default xbox; no buttons of it used: the keys drive the menus): the game's
#                 spin (shots 10560, 10600), the right stick left 21100-21140 (10670: the view turning), at rest (10690,
#                 10700: the view held), the spin back a second after (10740, 10780); the stick down 21500-21560 (the
#                 view up to its height cap: 10896), then left for ~90 degrees three times (10936, 10986, 11036: the
#                 highest view at four angles round the car); a mouse drag on the car 22300-22350 (11300: turned,
#                 nothing pressed; GARAGECAM_MOUSE=0: no mouse, so the shots keep the pad's prompts); then the race.
#                 (Front-end polls here: VBlank / 2 + 106.) The log must show no orbit before the stick, the view taken
#                 by the stick (and by the mouse), the spin resumed after each, no mouse press; the shots at rest within
#                 the second the same picture, the spin's shots before and after different
#   trackroom     trackroom: the carselect path with EXTRAS > SELECT CAR > TRACK SHOWROOM On ($OUT/pc_settings.ini
#                 track_showroom = 1; TRACKROOM_INI more rows): SELECT CAR on the chosen track at its start spot (the log's
#                 "track showroom <route>: the car on the route"; B3_TRACKROOM_TEST_ROUTE=<area>/<route> shows another
#                 route); the same shots as carselect, to set beside its garage
#                 (Its race is the event its menus reach -- US/P2_V2, 1 lap, on the logical schedule (2026-12-23): it checks the track showroom, not a track.)
#   carseries     carsel1: the carselect path with PC SETTINGS > CAR SERIES ON L1 / R1 On ($OUT/pc_settings.ini
#                 series_shoulders = 1): on the car select R1 (R) twice, L1 (Q) once, then Right (the D-pad, as before), a
#                 car down, the race. The log must show each shoulder press given to the game as Right / Right / Left and
#                 the carousel's series following them (1, 2, 1, 2); shots of the page with the L1 / R1 glyphs
#                 (Its race is the event its menus reach -- US/P2_V2, 1 lap, on the logical schedule (2026-12-23): it checks the car select's shoulders, not a track.)
#   racetime      todrace (tools/native/race_time.h): SINGLE EVENT > RACE with PC SETTINGS > TIME OF DAY Day ($OUT/
#                 pc_settings.ini): on SELECT OPTIONS T (the TIME OF DAY action) twice (Default > Day > Night), the race
#                 (at night), the pause menu's QUIT (B3_PHOTO_ROW=0: six rows), YES, Back to the main menu (the choice
#                 back to Default), SINGLE EVENT > RACE again: the label reads Default, the race by day. The log must show
#                 the two presses, the choice Night, the race taking Night, the main menu's reset, the next race taking
#                 Default; shots of the page with the label (RACETIME_DEVICE: the prompts' device, default keyboard)
#                 RACETIME_ROWS=night | rain | both (B3_RACE_TIME_ROW=1: night): the choice through SELECT OPTIONS' TIME OF
#                 DAY / WEATHER rows (EXTRAS' NIGHT / RAIN alone on), the race must take Night / Rain / Night rain and its
#                 shots be drawn so ("drawn at night", "drawn in the rain"), the next race Default and by day
#   trafficseries trafficseries (tools/native/traffic_cars.h): heavyseries' path to TRAFFIC (TRAFFIC_RIGHTS=7; 8:
#                 TRAFFIC SPECIAL), TRAFFIC_CAR_DOWNS (default 7: the tuk tuk), TRAFFIC_MODE (as HEAVY_MODE). The log must show
#                 SELECT CAR on TRAFFIC and the race a traffic vehicle's (records kept apart)
#                 (Its race is the event its menus reach -- US/P2_V2, 1 lap, on the logical schedule (2026-12-23): it checks the TRAFFIC series and its cars, not a track.)
#   customseries  customseries (tools/native/extra_cars.h): trafficseries' path on to CUSTOM (CUSTOM_RIGHTS=9 from the first
#                 series: TRAFFIC, TRAFFIC SPECIAL, CUSTOM), CUSTOM_CAR_DOWNS (default 1: the second car), B3_CUSTOM_CARS (the
#                 cars folder, needed: e.g. COMP/CAR2.BGV). The log must show SELECT CAR on CUSTOM and an extra car's race
#                 (records kept apart, its tuning its donor's); CUSTOM_VLIST=<file>: that PVEH/VLIST.BIN as the game's list
#                 (carlist: a pack's, through a mod in $OUT); CUSTOM_RIGHTS past 11 (a far page) moves the later keys and
#                 shots on. SCENARIO=soundguard (above) is this tour with car files
#                 whose engine sound models name waves their banks lack (made from the disc folder's own files)
#   heavyseries   heavyseries (tools/native/heavy_race.h): SINGLE EVENT > RACE (HEAVY_MODE=timeattack / roadrage / eliminator:
#                 one / two / three Downs on SELECT MODE) with Right x7 on SELECT CAR (to the last series, HEAVYWEIGHTS: the 100 % card
#                 has them unlocked), HEAVY_CAR_DOWNS (default 10: the City Bus) Downs to a car, the race driven with boost
#                 and a weave (rivals near, to HEAVY_WEAVE_END, default the end); ROAD RAGE runs to its end and its results. The log must show the series
#                 offered, SELECT CAR on it, the race a heavyweight race (records kept apart)
#                 (Its race is the event its menus reach -- US/P2_V2, 1 lap, on the logical schedule (2026-12-23): it checks the HEAVYWEIGHTS series and its cars, not a track.)
#   paintsel      paintsel (tools/native/paint_select.h): SINGLE EVENT > RACE's SELECT CAR with the PAINT prompt: P (CAR
#                 PAINT PANEL) opens the panel, Right (CAR PAINT Custom), Down to COLOUR and Left six times (Blue), Down four
#                 times to FINISH and Right (Metallic), Back closes it (saved to $OUT/pc_settings.ini); then Square (the
#                 game's own colour): CAR PAINT back to Game; then the race. The log must show the panel opened and closed
#                 with CAR PAINT Custom, the colour change setting it back to Game, the prompt and the panel drawn; shots of
#                 each step (PAINTSEL_DEVICE: the prompts' device, default keyboard; xbox, playstation, nintendo).
#                 PAINTSEL_P2=1: MULTIPLAYER's path (the multiplayer tour's) to player 2's SELECT CAR (G2): P opens player 2's
#                 panel there (the keyboard drives it), Right (P2 CAR PAINT Custom), COLOUR Left four times (Pink), Back;
#                 then the split-screen race (player 2's car pink)
#                 (Its race is the event its menus reach -- US/P2_V2, 1 lap, on the logical schedule (2026-12-23): it checks the paint panel, not a track.)
#   crashresults  SINGLE EVENT > CRASH (the 5th row, elim1): the junction, the crash, CRASH RESULTS, CRASH $ and back to SELECT MODE
#   nfsdemo       nfsrow (1.6.0): DRIVER DETAILS > EXTRAS has no PLAY NFS:UNDERGROUND 2 DEMO row (pc_menu.h): Cross on the
#                 first row plays the Compact series video (OVID\COMPLOCK.M2V); the game never hands over (no LoadExecPS2)
#                 (LoadExecPS2); the port ends there (platform.cpp load_exec_ps2), exit 0
# Keys: Down 81, Up 82, Left 80, Right 79, Cross Z 29, Triangle (back) Backspace 42, Square V 25. The verdict (below):
# native_play's end (the VBlank limit), no crash, the VU0 counts, every FE_SHOTS shot taken, and
# each tour's own log evidence.
fe_keys() {   # fe_keys <vblank>:<scancode> (a 10-VBlank tap) or <vblank>:<scancode>:<0|1> (down / up) ...
  local t v c
  for t in "$@"; do
    v=${t%%:*}; c=${t#*:}
    case $c in *:*) K="$K,$t" ;; *) K="$K,$v:$c:1,$((v + 10)):$c:0" ;; esac
  done
}
FE=""
case "${SCENARIO:-race}" in
  restart|padreopen|multiplayer|partycrash|teamcrush|online|onlinehub|onlinecfg|textfit|ddrewards|ddrecords|ddboards|ddsettings|eatrax|crashnav|crashicons|carselect|trackroom|thumbsweep|carseries|garagecam|crashresults|nfsdemo|racetime|paintsel|heavyseries|trafficseries|customseries|retail) FE=$SCENARIO ;;
esac
# (scensweep: the tours that race twice -- racetime's two races, nightroutes' (racetime's at night), crashnav's two
#  junctions, each from the menus -- log achievements' "the race again" for the second: wanted, not a fault)
case ${FE:-} in racetime|crashnav) RACE_AGAIN_OK=1 ;;
esac
if [ -n "$FE" ]; then
  K="9000:41:1,9010:41:0,15500:29:1,15510:29:0,16300:29:1,16310:29:0"
  DN=81 UP=82 RT=79 X=29 BK=42 SQ=25
  DD="17900:$DN 18000:$DN 18100:$DN 18200:$DN 18500:$X"   # the main menu's DRIVER DETAILS
  case $FE in
  multiplayer)
    VBL=${VBLANKS:-34000}
    fe_keys 17900:$DN 18000:$DN 18300:$X \
      18800:$DN 19200:$X 20000:$BK 20400:$DN 20800:$X 21600:$BK 22000:$DN 22400:$X 23200:$BK 23600:$DN 24000:$X 24800:$BK \
      25200:$SQ 26000:$BK 26400:$UP 26500:$UP 26600:$UP 26700:$UP 27100:$X 27900:$X 28700:$X 30500:$X 31000:$X:1
    KEYS2=${KEYS2:-29500:29:1,29510:29:0,31000:29:1}
    if [ "${MP_RESULTS:-0}" = 1 ]; then   # gh40: both players finish, RACE RESULTS (poll 18500)
      VBL=${VBLANKS:-36000}
      export B3_RACEOPTS_TEST_FINISH=${B3_RACEOPTS_TEST_FINISH:-200} B3_TEST_FINISH_ANY=1 B3_TEST_FINISH_P2=1
      FE_SHOTS=${FE_SHOTS:-9400,9800,10600,11400,12200,12750,13750,14250,14500,15500,16000,17000,18500}
    fi
    FE_SHOTS=${FE_SHOTS:-9400,9800,10600,11400,12200,12750,13750,14250,14500,15500,16000,17000}
    ;;
  teamcrush)   # issue #28 (see the list above); the keys timed from the multiplayer tour's front end
    # (2026-12-20: one round. Player 2 drives off 120 VBlanks after player 1 -- side by side the two cars crashed into each
    #  other off the line, too small a crash for either's Crashbreaker to arm (CB3Score::Update arms it once the crash's
    #  count, func_003CC910, is down to 0); apart, each crashes into the junction's traffic, both arm at ~24640 and player
    #  2's taps set it off. The rounds after were keyed every 1500 VBlanks, a round takes ~2900: they pressed into the
    #  results)
    VBL=${VBLANKS:-27000}
    fe_keys 17900:$DN 18000:$DN 18300:$X 18800:$DN 18900:$DN 19300:$X 19800:$DN 20200:$X 20800:$X 21400:$X 22000:$X
    TC2="22600:$X:1,22610:$X:0,23200:$X:1,23210:$X:0"; TCK=""
    r=23600; d=120   # a round: Continue (both, twice), drive with boost, the breaker tapped; player 2 d VBlanks later
    TCK="$TCK $r:$X:1 $((r+10)):$X:0 $((r+200)):$X:1 $((r+210)):$X:0 $((r+400)):$X:1 $((r+450)):225:1 $((r+1300)):$X:0 $((r+1300)):225:0"
    TC2="$TC2,$((r+3)):$X:1,$((r+13)):$X:0,$((r+203)):$X:1,$((r+213)):$X:0,$((r+400+d)):$X:1,$((r+450+d)):225:1,$((r+1300+d)):$X:0,$((r+1300+d)):225:0"
    for v in $(seq $((r+500)) 24 $((r+1400))); do TCK="$TCK $v:8:1 $((v+10)):8:0"; done
    for v in $(seq $((r+500+d)) 24 $((r+1400+d))); do TC2="$TC2,$((v+12)):8:1,$((v+22)):8:0"; done
    K="$K,$(echo $TCK | tr ' ' '\n' | sort -t: -k1,1n -s | paste -sd, -)"
    KEYS2=${KEYS2:-$(echo "$TC2" | tr ',' '\n' | sort -t: -k1,1n -s | paste -sd, -)}
    FE_SHOTS=${FE_SHOTS:-9900,10450,10750,11950}
    [ "${B3NATIVE_CRASH_STYLE_FIX:-1}" = 0 ] && export EXPECT_CRASH=${EXPECT_CRASH:-func_003A3250}   # (1.4.0's fault: see the list)
    ;;
  partycrash)
    VBL=${VBLANKS:-30000}
    fe_keys 17900:$DN 18000:$DN 18300:$X 18800:$DN 18900:$DN 19000:$DN 19100:$DN 19500:$X 20300:$X 21100:$X 21900:$X \
      22700:$X 23500:$X 24000:$X:1
    FE_SHOTS=${FE_SHOTS:-9900,10400,11150,11650,13900,14900}
    ;;
  restart)   # nextstart (tools/native/relaunch.h): the main menu's SETTINGS (five Downs), GRAPHICS (R: R1), Down to
    # ANTI-ALIASING, Right (a next-start row changed), Back: the question box (KEEP focused), Down to APPLY AND RESTART,
    # Cross: the run ends as QUIT GAME's and the game starts again (the same arguments but the keys: the second run plays
    # no script and stays on the title; START AT at least the title). The log must show the box, the answer and a second start.
    VBL=${VBLANKS:-22500}
    PACE_FROM=${PACE_FROM:-18600}   # (the PC SETTINGS page is the renderer's, in wall time: its keys taken at the game's pace)
    RS_ANSWER=${RS_ANSWER-20800:$DN}   # (RS_ANSWER= : KEEP, no restart: the box in the shots)
    # (ANTI-ALIASING Left, 20000: its default is the highest value offered offscreen, MSAA 4x, where Right changes nothing)
    fe_keys 17900:$DN 18000:$DN 18100:$DN 18200:$DN 18300:$DN 18700:$X 19200:21 19600:$DN 20000:80 20400:$BK $RS_ANSWER 21200:$X
    FE_SHOTS=${FE_SHOTS:-9800,10100,10300}
    ;;
  padreopen)   # issue #16 (1.6.0): restart's way to SETTINGS, CONTROLS (R four times), Down twice to TRIGGER RUMBLE, Right
    # (On), Left (Off), Back: each change opens the controllers again at once (nativepad.cpp set_trigger_path; on Linux
    # through B3NATIVE_PAD_REOPEN_TEST=1, the Windows path's steps with SDL's own drivers); no question box
    VBL=${VBLANKS:-21600}
    PACE_FROM=${PACE_FROM:-18600}   # (as restart: the page's keys at the game's pace)
    export B3NATIVE_PAD_REOPEN_TEST=1
    # (RUMBLE turned On first, 19950: its default is Off since 1.5, and TRIGGER RUMBLE is greyed while it is)
    fe_keys 17900:$DN 18000:$DN 18100:$DN 18200:$DN 18300:$DN 18700:$X 19200:21 19400:21 19600:21 19800:21 19950:$RT 20000:$DN 20100:$DN \
      20300:$RT 20600:80 20900:$BK
    FE_SHOTS=${FE_SHOTS:-10100}
    ;;
  textfit)   # textfit (1.4.1): the online tour's way to PC SETTINGS with B3_TEXT_AUDIT: every text of the page in every
    # language against its box (pcpage.cpp text_audit); the page closed late (the check holds its first frame)
    VBL=${VBLANKS:-24000}
    export B3_TEXT_AUDIT=$OUT/textfit.tsv
    fe_keys 17900:$DN 18000:$DN 18100:$DN 18300:$X 19100:$X 19500:$DN 19600:$DN 20000:$X 23000:$BK
    FE_SHOTS=${FE_SHOTS:-10400}
    ;;
  online)
    VBL=${VBLANKS:-21600}
    fe_keys 17900:$DN 18000:$DN 18100:$DN 18300:$X 19100:$X 19500:$DN 19600:$DN 20000:$X 20400:$DN 21000:$BK
    FE_SHOTS=${FE_SHOTS:-9200,9400,10400,10800}
    ;;
  onlinecfg)   # online 0b / phase 1: native_play --online-host (docs/online-native.md 4.1, 4.2): the configuration, the lobby's
    # redirector and slave, then CREATE NEW ACCOUNT typed in (Right opens the on-screen keyboard on a field).
    # ONLINE_LOGIN=1 goes on: step 2 submitted, the account saved, the persona chosen, the buddy login, ONLINE > LOBBY SELECT >
    # the room > CREATE GAME (two pages) > SELECT CAR > the game's own WAITING FOR PLAYERS page (docs/online-native.md 4.2).
    VBL=${VBLANKS:-37500}
    fe_keys 17900:$DN 18000:$DN 18100:$DN 18300:$X 19100:$X 20000:$X 29000:$DN 29400:$X \
      30200:$RT 31200:$DN 31400:$RT 32400:$DN 32600:$RT 33600:$DN 33800:$RT 34800:$DN 35000:$DN 35100:$DN 35200:$DN 35500:$X
    TEXT=${TEXT:-30600:b3player;30900:<ENTER>;31800:b3pass;32100:<ENTER>;33000:b3pass;33300:<ENTER>;34200:b3@example.com;34500:<ENTER>}
    FE_SHOTS=${FE_SHOTS:-9800,10100,10500,11500,14500,15200,16500,17000,17800,18600}
    if [ "${ONLINE_LOGIN:-0}" = 1 ]; then
      VBL=${VBLANKS:-84000}
      fe_keys 36500:$DN 36600:$DN 36700:$DN 36800:$DN 36900:$DN 37000:$DN 37100:$DN 37300:$RT 37500:$DN 37700:$X \
        38800:$RT 39800:$DN 40000:$X 42500:$X 48500:$X 52500:$DN 52600:$DN 52800:$X 56500:$X \
        60000:$X 64500:$X 69500:$X \
        73000:$X
      TEXT="$TEXT;39200:parent@example.com;39500:<ENTER>"
      FE_SHOTS=${FE_SHOTS},19000,22200,24600,26200,28600,30500,33000,35300,36000,37000,37500,38500,39500,40500,41500
    fi
    ;;
  onlinehub)   # online redesign: main menu ONLINE straight to the ONLINE page (tools/native/online_ui.h): no notice, no
    # network settings, account or persona pages; the player's name and key (B3NATIVE_ONLINE_NAME; the key in OUT)
    VBL=${VBLANKS:-26000}
    if [ "${ONLINE_NONAME:-0}" = 1 ]; then unset B3NATIVE_ONLINE_NAME; else export B3NATIVE_ONLINE_NAME=${B3NATIVE_ONLINE_NAME:-Ben}; fi
    export B3NATIVE_ONLINE_CHECK=${B3NATIVE_ONLINE_CHECK:-0}   # (MY PROFILE's check: no STUN, no router in the checks)
    export B3NATIVE_ONLINE_MAP_ALLOWED=${B3NATIVE_ONLINE_MAP_ALLOWED:-0}   # (Router port: Off in the checks: no NAT-PMP / UPnP; =1 for a router test)
    export B3NATIVE_ONLINE_DHT=${B3NATIVE_ONLINE_DHT:-0}   # (no public DHT in the checks)
    fe_keys 17900:$DN 18000:$DN 18100:$DN 18300:$X ${ONLINE_HUB_KEYS:-}
    # ONLINE_SCREENS=1: the second form -- from the HUB each of our screens opened and closed in turn (FIND GAMES, JOIN WITH
    # CODE's keypad, FRIENDS, MY PROFILE, RECORDS, TWO-PLAYER MODES, OPTIONS, QUICK MATCH's question answered No): the HUB
    # again after each, nothing of the ONLINE page left behind (each row reached from the top: Up first, then Down)
    if [ "${ONLINE_SCREENS:-0}" = 1 ]; then
      export PACE_FROM=${PACE_FROM:-17000}
      export B3NATIVE_KEYS_ON=${B3NATIVE_KEYS_ON:-hub:600:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+30:81,+30:81,+60:29,find:200:6,hub:200:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+30:81,+30:81,+30:81,+60:29,+200:41,hub:200:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+30:81,+30:81,+30:81,+30:81,+60:29,friends:200:6,hub:200:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+30:81,+30:81,+30:81,+30:81,+30:81,+60:29,options:200:6,hub:200:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+30:81,+30:81,+30:81,+30:81,+30:81,+30:81,+60:29,records:200:6,hub:200:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+30:81,+30:81,+30:81,+30:81,+30:81,+30:81,+30:81,+60:29,twoplayer:200:6,hub:200:27,options:200:6,hub:200:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+60:29,ask:90:41,hub:200:82}
    fi
    if [ -z "${FE_SHOTS:-}" ]; then   # (polls: about half the VBlank count; the defaults past a short run's end left out)
      FE_SHOTS=$(for q in 9200 9300 9500 9700 10000 10400 12800; do [ $((q * 2 + 200)) -le "$VBL" ] && printf '%s,' "$q"; done)
      FE_SHOTS=${FE_SHOTS%,}
    fi
    ;;
  ddrewards)
    VBL=${VBLANKS:-33000}
    fe_keys $DD 19000:$X 19500:$DN 19900:$DN 20300:$DN 20700:$BK \
      21100:$DN 21500:$X 22000:$X 22500:$X 23300:$X 24100:$BK \
      24900:$DN 25300:$X 25800:$RT 26100:$RT 26400:$DN 26800:$BK \
      27200:$DN 27600:$X 28400:$BK 28800:$DN 29200:$X 30000:$BK 30400:$DN 30800:$X 31600:$BK 32000:$BK
    FE_SHOTS=${FE_SHOTS:-9600,9800,10000,10300,10900,11200,11500,13000,13300,14200,14800,15700}
    ;;
  ddrecords)
    VBL=${VBLANKS:-35500}
    fe_keys $DD 19000:$DN 19100:$DN 19500:$X 20000:$X 20500:$X 21000:$RT 21500:$BK 21900:$BK \
      22300:$DN 22700:$X 23200:$X 23700:$BK 24100:$BK 24500:$DN 24900:$X 25400:$X 25900:$BK 26300:$BK 26700:$BK \
      27100:$DN 27500:$X 28000:$X 28400:$UP 28800:$X 29400:$X 30200:$DN 30600:$X 31100:$X 31500:$UP 31900:$X 32700:$X
    FE_SHOTS=${FE_SHOTS:-10600,11800,13000,14500,14800,16000,16300,17200}
    ;;
  ddboards)   # records3 (tools/native/records_view.h): ddrecords' way to RACE RECORDS, RECORDS BOARD (F7, 64) four times
    # around a track change (Right), then three more tracks on the board shown: your records -> each board of the card's
    # slot -> your records ...; the card's boards are its records/<slot>/*.b3rec (SAVES: a card with boards; a card with
    # none gets one: options-check, save_tool board from its own records, on the copy only)
    VBL=${VBLANKS:-22600}
    fe_keys $DD 19000:$DN 19100:$DN 19500:$X 20000:$X 20500:$X 20650:64 20800:64 21000:$RT 21150:64 21300:64 \
      21450:$RT 21600:$RT 21750:$RT 22000:$BK 22200:$BK
    FE_SHOTS=${FE_SHOTS:-10600,10700,10760,10960,11030,11110}
    ;;
  ddsettings)
    VBL=${VBLANKS:-38500}
    fe_keys $DD 19000:$DN 19100:$DN 19200:$DN 19300:$DN 19700:$X \
      20200:$X 21000:$BK 21400:$DN 21800:$X 22600:$BK 23000:$DN 23100:$DN 23500:$X 24300:$BK \
      24700:$DN 24800:$DN 24900:$DN 25300:$X 26100:$BK 26500:$DN 26600:$DN 26700:$DN 26800:$DN 27200:$X 28000:$BK 28400:$BK \
      28800:$DN 29200:$X 29700:$X 31100:$X 31600:$BK \
      32000:$DN 32400:$X 33300:$X 34100:$X 34600:$DN 34700:$DN 34800:$DN 34900:$DN 35000:$DN 35100:$DN 35200:$DN \
      35600:$X
    FE_SHOTS=${FE_SHOTS:-10300,10900,11800,12700,14000,15200,16400,17000,18200}
    ;;
  eatrax)   # eatrax1: SETTINGS (4 down), EA GAMES TRAX (4 down), then the page's rows (a Down every 40 VBlanks)
    VBL=${VBLANKS:-32600}
    fe_keys $DD 19000:$DN 19100:$DN 19200:$DN 19300:$DN 19700:$X 20200:$DN 20300:$DN 20400:$DN 20500:$DN 20900:$X
    if [ -n "${EATRAX_HOLD:-}" ]; then   # songs2000 (a look only: the verdict's row 45 is not checked): Down held that long
      fe_keys 21500:$DN:1 $((21500 + EATRAX_HOLD)):$DN:0
    elif [ -n "${EATRAX_UP:-}" ]; then   # (Ups from the first row: the page does not wrap)
      for k in $(seq 1 "$EATRAX_UP"); do fe_keys $((21500 + 40 * k)):82; done
    else
      for k in $(seq 0 43); do fe_keys $((21500 + 40 * k)):$DN; done
    fi
    if [ -z "${EATRAX_HOLD:-}" ]; then
      fe_keys 24000:$RT 24500:$DN 24900:$DN 25300:$DN 25600:$RT 25800:$RT 26000:$RT 26600:$X   # (back on SETTINGS' first row)
      fe_keys 27400:$DN 27500:$DN 27600:$DN 27700:$DN 28000:$X
      for k in $(seq 0 43); do fe_keys $((28500 + 40 * k)):$DN; done
      fe_keys 30600:$RT 31000:$BK
    fi
    FE_SHOTS=${FE_SHOTS:-10600,11800,12100,12350,12750,13250,14100,15200,15400,16200}
    ;;
  crashicons)   # i19: Crash Nav's SELECT LOCATION, the cursor stepped right over the locations (a shot after each step),
    # then ENTER (CRASHICONS_STEPS steps, default 8) and the location's SELECT EVENT page
    VBL=${VBLANKS:-25500}
    KS="17900:$X"; v=18800; for k in $(seq 1 ${CRASHICONS_DOWNS:-2}); do KS="$KS $v:$DN"; v=$((v + 200)); done   # (the region: 2 FAR EAST, 0 USA)
    KS="$KS 19400:$X"; v=19900; SH=",$(( 19800 / 2 ))"
    for k in $(seq 1 ${CRASHICONS_STEPS:-8}); do KS="$KS $v:$RT"; SH="$SH,$(( (v + 200) / 2 ))"; v=$((v + 300)); done
    KS="$KS $((v + 200)):$X"; SH="$SH,$(( (v + 900) / 2 )),$(( (v + 1600) / 2 ))"
    fe_keys $KS
    FE_SHOTS=${FE_SHOTS:-${SH#,}}
    ;;
  crashnav)
    VBL=${VBLANKS:-37000}
    fe_keys 17900:$X 18800:$DN 19000:$DN 19400:$X 20000:$X 20500:$DN 20700:$DN 20900:$DN 21300:$X 22300:$X 22900:$X \
      23500:$X 23600:$X:1 29000:$X:0 29500:$X 30200:$X 30900:$X 31600:$X 32300:$X 33000:$X 33700:$X 34400:$X
    FE_SHOTS=${FE_SHOTS:-9500,9800,10100,10700,11000,12500,13100,17300,18800,19700}
    ;;
  # (thumbsweep races nothing; the event its menus reach is US/P2_V2, 1 lap, on the logical schedule (2026-12-23): it checks the carousels, not a track)
  thumbsweep)   # paint3: every series' carousel scrolled (SWEEP_DOWNS rows each), one shot at the end; with B3_THUMB_SEARCH=1
    # B3_THUMB_SEARCH_MIN=60 (and paint on) the thumbnails' view measured against all the game's car pictures (docs/pc-settings.md §7.31.1)
    VBL=${VBLANKS:-28500}
    KS="17900:$DN 18300:$X 19100:$X 19900:$X"; v=20900
    for sr in 0 1 2 3 4 5 6; do for k in $(seq 1 ${SWEEP_DOWNS:-11}); do KS="$KS $v:$DN"; v=$((v + 60)); done; KS="$KS $v:$RT"; v=$((v + 400)); done
    fe_keys $KS
    FE_SHOTS=${FE_SHOTS:-14000}
    ;;
  retail)   # extras: the game as it shipped (B3NATIVE_EXTRAS=0: every EXTRAS row off, ELIMINATOR too): SINGLE EVENT's SELECT MODE
    # (shot), RACE's SELECT OPTIONS (shot: the game's own page), SELECT CAR, Right eight times (the game's series only)
    VBL=${VBLANKS:-24000}
    fe_keys 17900:$DN 18300:$X 19100:$X 19900:$X 20500:$RT 20800:$RT 21100:$RT 21400:$RT 21700:$RT 22000:$RT 22300:$RT 22600:$RT
    FE_SHOTS=${FE_SHOTS:-9500,9800,10200,11500}
    ;;
  carselect)   # (CARSELECT_KEYS: the keys instead, e.g. eightcol's Square x8)
    VBL=${VBLANKS:-27000}
    fe_keys ${CARSELECT_KEYS:-17900:$DN 18300:$X 19100:$X 19900:$X 20900:$RT 21300:$RT 21700:$DN 22100:$DN 22500:$SQ 22900:$SQ 23300:$UP \
      23700:$X 24500:$X 24600:$X:1}
    FE_SHOTS=${FE_SHOTS:-9800,10150,10650,10900,11400,11650,11900,12400,13150}
    ;;
  trackroom)   # trackroom: carselect's path and shots with TRACK SHOWROOM on (through the renderer's --settings)
    VBL=${VBLANKS:-27000}
    printf 'track_showroom = 1\n%s' "${TRACKROOM_INI:-}" > "$OUT/pc_settings.ini"
    RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
    fe_keys ${TRACKROOM_KEYS:-17900:$DN 18300:$X 19100:$X 19900:$X 20900:$RT 21300:$RT 21700:$DN 22100:$DN 22500:$SQ 22900:$SQ 23300:$UP \
      23700:$X 24500:$X 24600:$X:1}
    FE_SHOTS=${FE_SHOTS:-9800,10150,10650,10900,11400,11650,11900,12400,13150}
    ;;
  garagecam)   # garagecam1: the scripted pad's right stick (nativepad.h kTestPadCode + 35 left, + 37 down)
    VBL=${VBLANKS:-27000}
    export B3NATIVE_TEST_PAD=${PAD:-xbox}
    fe_keys 17900:$DN 18300:$X 19100:$X 19900:$X 21100:1059:1 21140:1059:0 21500:1061:1 21560:1061:0 \
      21600:1059:1 21643:1059:0 21700:1059:1 21743:1059:0 21800:1059:1 21843:1059:0 23700:$X 24500:$X 24600:$X:1
    [ "${GARAGECAM_MOUSE:-1}" = 1 ] && MOUSE=${MOUSE:-22290:move:0.5:0.5,22300:down:1,22310:move:0.53:0.5,22320:move:0.57:0.51,22330:move:0.62:0.52,22350:up:1}
    FE_SHOTS=${FE_SHOTS:-10560,10600,10670,10690,10700,10740,10780,10896,10936,10986,11036,11300,13150}
    ;;
  carseries)   # carsel1: R = R1, Q = L1 (docs/mac.md §5); the row on through the renderer's --settings
    VBL=${VBLANKS:-27000}
    printf 'series_shoulders = 1\n%s' "${CARSERIES_INI:-}" > "$OUT/pc_settings.ini"   # (CARSERIES_INI: more rows, e.g. button_prompts = 2)
    RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
    fe_keys 17900:$DN 18300:$X 19100:$X 19900:$X 20900:21 21300:21 21700:20 22100:$RT 22500:$DN 23300:$UP \
      23700:$X 24500:$X 24600:$X:1
    FE_SHOTS=${FE_SHOTS:-10150,10650,10850,11050,11250,11400,13150}
    ;;
  racetime)   # todrace: T = TIME OF DAY (scancode 23); the race's Cross held 20400-23000; the pause menu's QUIT is row 6
    VBL=${VBLANKS:-${RACETIME_VBL:-34000}}
    # (scencheck: its two races pinned -- US/C2_V2, then US/C2_V1 -- by the test's track (more_rivals.h), not by keys: the
    #  SELECT TRACK highlight follows the frame count, so the keys alone reached other tracks on the logical schedule)
    export B3NATIVE_MORE_RIVALS_TEST_TRACK=${RACETIME_TRACKS:-3,2}
    printf 'time_of_day = 0\n%s' "${RACETIME_INI:-}" > "$OUT/pc_settings.ini"
    RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
    export B3_PHOTO_ROW=0 B3_PROMPT_DEVICE=${RACETIME_DEVICE:-keyboard} B3_RACE_TIME_LABEL=1   # (the label on, golden pin or not)
    # 1.3.x: the per-race label is held back (input_bindings.h kRaceTimeThisRelease): the T presses must be ignored and
    # nothing drawn at night. RACETIME_ROWS=night | rain | both (condrows; B3_RACE_TIME_ROW=1 is night): the choice through
    # SELECT OPTIONS' rows instead, with EXTRAS' ELIMINATOR and only those EXPERIMENTAL rows on (B3NATIVE_EXTRAS), so the
    # page is REGION, TRACK, RIVALS, then TIME OF DAY (Day / Night) and / or WEATHER (Clear / Rain) whatever the other
    # rows' layout (racetimefix: the Downs to the old TIME OF DAY row went stale with the two pages): Down x3, Right
    # (Night, or Rain); both: Down x3, Right (Night), Down, Right (Night rain). The verdict needs the race to take it.
    RTR=${RACETIME_ROWS:-}; [ -z "$RTR" ] && [ "${B3_RACE_TIME_ROW:-0}" = 1 ] && RTR=night
    case "$RTR" in
      night) B3NATIVE_EXTRAS=0x810000; RTK="19400:$DN 19450:$DN 19500:$DN 19700:$RT" ;;
      rain)  B3NATIVE_EXTRAS=0x1010000; RTK="19400:$DN 19450:$DN 19500:$DN 19700:$RT" ;;
      both)  B3NATIVE_EXTRAS=0x1810000; RTK="19400:$DN 19450:$DN 19500:$DN 19600:$RT 19700:$DN 19800:$RT" ;;
      "")    RTK="19400:23 19600:23" ;;
      *)     echo "race_check: FAIL RACETIME_ROWS=$RTR (night, rain or both)"; exit 1 ;;
    esac
    fe_keys 17900:$DN 18300:$X 19100:$X $RTK 19900:$X 20400:$X:1 23000:$X:0 \
      ${RACETIME_KEYS:-23200:41 23500:$DN 23600:$DN 23700:$DN 23800:$DN 23900:$DN 24200:$X 24600:$UP 24900:$X 26000:$BK 27600:$X 28400:$X 29200:$X 30000:$X:1}
    # shots: the page before the presses (Default (Day)), after them (Night), the race (night), the page again after the
    # main menu (Default (Day)), the second race (day). (Polls: VBlank / 2 + 106 in the first front end, VBlank - 10108 in
    # the first race, VBlank / 2 + 2437 after it, VBlank - 12577 in the second race.)
    # 17300: SELECT CAR's showroom after the night race (the race's value is still Night until the next load: drawn by day)
    FE_SHOTS=${FE_SHOTS:-9800,9956,10700,11500,17000,17300,18300,18900}
    ;;
  heavyseries|trafficseries|customseries)
    VBL=${VBLANKS:-30000}
    # customseries: Rights on past the traffic series to CUSTOM, the car Downs after the last step's move
    CDB=22500
    if [ "$FE" = customseries ]; then
      [ -n "${B3_CUSTOM_CARS:-}" ] || { echo "race_check: FAIL SCENARIO=customseries needs B3_CUSTOM_CARS (a cars folder)"; exit 1; }
      FE=trafficseries; CUSTOM=1; TRAFFIC_RIGHTS=${CUSTOM_RIGHTS:-9}; TRAFFIC_CAR_DOWNS=${CUSTOM_CAR_DOWNS:-1}
      # carlist: CUSTOM_VLIST=<a PVEH/VLIST.BIN> (e.g. a car pack's, with more vehicles than the disc's 107) as the game's
      # list, through a mod in $OUT (the game folder untouched)
      if [ -n "${CUSTOM_VLIST:-}" ]; then
        [ -f "$CUSTOM_VLIST" ] && [ -z "${MODS:-}" ] || { echo "race_check: FAIL CUSTOM_VLIST needs a file and no MODS"; exit 1; }
        mkdir -p "$OUT/vlmods/vlist/data/PVEH"
        cp "$CUSTOM_VLIST" "$OUT/vlmods/vlist/data/PVEH/VLIST.BIN"
        printf '[mod]\nid = vlist\nname = a vehicle list (CUSTOM_VLIST)\nversion = 1\napi = 1\n' > "$OUT/vlmods/vlist/mod.ini"
        MODS=vlist; MODS_DIR=$OUT/vlmods
      fi
      # extrarivals (1.4.1): the race finished by the test (B3_RACEOPTS_TEST_FINISH) and Crosses through the results to the
      # front end's autosave (the profile update counts the race now; the card is scanned for the car below)
      export B3_RACEOPTS_TEST_FINISH=${B3_RACEOPTS_TEST_FINISH:-400} B3_TEST_FINISH_ANY=1; HEAVY_WEAVE_END=${HEAVY_WEAVE_END:-25600}
      CDB=$((20700 + 200 * TRAFFIC_RIGHTS + 300))   # (carpacks: CUSTOM 2, 3, ... are more Rights)
    fi
    # trafficseries: Rights to TRAFFIC (TRAFFIC_RIGHTS, default 7 from the first series; 8: TRAFFIC SPECIAL) and TRAFFIC_CAR_DOWNS (default 7: the tuk tuk)
    if [ "$FE" = trafficseries ]; then HEAVY_MODE=${TRAFFIC_MODE:-race}; HEAVY_CAR_DOWNS=${TRAFFIC_CAR_DOWNS:-7}; fi
    # (heavyseries: six Rights from the first series to HEAVYWEIGHTS, the last of the game's: a seventh goes on to TRAFFIC)
    RTS=""; for k in $(seq 1 "$([ "$FE" = trafficseries ] && echo "${TRAFFIC_RIGHTS:-7}" || echo 6)"); do RTS="$RTS $((20700 + 200 * k)):$RT"; done
    MD=""; [ "${HEAVY_MODE:-race}" = timeattack ] && MD="18800:$DN"; [ "${HEAVY_MODE:-race}" = roadrage ] && MD="18800:$DN 18900:$DN"
    [ "${HEAVY_MODE:-race}" = eliminator ] && MD="18800:$DN 18900:$DN 19000:$DN"
    [ "${HEAVY_MODE:-race}" = crash ] && MD="18760:$DN 18840:$DN 18920:$DN 19000:$DN"   # (tallcam: the game's own heavyweights in a Crash junction)
    CD=""; for k in $(seq 1 "${HEAVY_CAR_DOWNS:-10}"); do CD="$CD $((CDB + ${CUSTOM_DOWN_GAP:-60} * k)):$DN"; done   # (carpacks: CUSTOM_DOWN_GAP, down a page of 20)
    # carlist: a far CUSTOM page (CUSTOM_RIGHTS past 11: 2000 cars are 106 pages) moves everything after the car's Downs
    # later by SH VBlanks (0 for the usual paths: their keys as before)
    SH=0
    if [ "${CUSTOM:-0}" = 1 ]; then
      SH=$((CDB + ${CUSTOM_DOWN_GAP:-60} * ${HEAVY_CAR_DOWNS:-10} + 100 - 23700)); [ "$SH" -gt 0 ] || SH=0
      [ "$SH" = 0 ] || { VBL=$((VBL + SH)); HEAVY_WEAVE_END=$((HEAVY_WEAVE_END + SH)); }
    fi
    # HEAVY_OPTS_KEYS: SELECT OPTIONS keys before its Continue at 19900 (raceopts' rows), e.g. TRAFFIC Off:
    # "19500:81 19550:81 19600:81 19650:80 19700:80"
    fe_keys 17900:$DN 18300:$X $MD 19100:$X ${HEAVY_OPTS_KEYS:-} 19900:$X $RTS \
      $CD $((23700 + SH)):$X $((24500 + SH)):$X $((24600 + SH)):$X:1 $((25200 + SH)):225:1
    for v in $(seq $((25400 + SH)) 300 $((${HEAVY_WEAVE_END:-$VBL} - 300))); do K="$K,$v:80:1,$((v+40)):80:0,$((v+150)):79:1,$((v+190)):79:0"; done
    if [ "${CUSTOM:-0}" = 1 ]; then for v in $(seq $((26000 + SH)) 400 $((26800 + SH))); do K="$K,$v:$X:1,$((v+10)):$X:0"; done; fi   # (extrarivals)
    FE_SHOTS=${FE_SHOTS:-$((11000 + SH / 2)),$((11250 + SH / 2)),$((11800 + SH / 2)),$((13000 + SH / 2)),$((14000 + SH / 2))}
    ;;
  paintsel)   # paintsel: P = CAR PAINT PANEL (scancode 19); Backspace closes the panel (Back); V = Square (the game's colour)
    VBL=${VBLANKS:-34000}
    printf 'car_paint = 0\n%s' "${PAINTSEL_INI:-}" > "$OUT/pc_settings.ini"
    RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
    export B3_PROMPT_DEVICE=${PAINTSEL_DEVICE:-keyboard}
    # the panel takes the pad's reports on the VBlank grid (NativePad::panel_feed); its picture and the car's paint in a
    # shot are as the renderer has them when it takes the shot (as the PC SETTINGS page's), so each step has a long gap
    # (the offscreen renderer runs hundreds of VBlanks behind around a shot)
    # paint2: the panel's rows: LAYER, COLOUR (Game, ready colours, Custom), COLOUR PICKER, RED, GREEN, BLUE, FINISH,
    # DECALS, FACTORY COLOURS. R = R1, Q = L1 (the picker's hue); Left Shift = boost (R1) in the race
    if [ "${PAINTSEL_P2:-0}" = 1 ]; then   # player 2's: the multiplayer tour's path to G2 SELECT CAR (from VBlank 28755)
      VBL=${VBLANKS:-40000}
      printf 'p2_car_paint = 0\n%s' "${PAINTSEL_INI:-}" > "$OUT/pc_settings.ini"
      # COLOUR Right x7 (Pink), LAYER Wheels, COLOUR Right (Red), Back
      fe_keys 17900:$DN 18000:$DN 18300:$X \
        18800:$DN 19200:$X 20000:$BK 20400:$DN 20800:$X 21600:$BK 22000:$DN 22400:$X 23200:$BK 23600:$DN 24000:$X 24800:$BK \
        25200:$SQ 26000:$BK 26400:$UP 26500:$UP 26600:$UP 26700:$UP 27100:$X 27900:$X 28700:$X \
        30000:19 30800:$DN 30900:$RT 31000:$RT 31100:$RT 31200:$RT 31300:$RT 31400:$RT 31500:$RT 31700:$UP 31800:$RT 31900:$RT \
        32000:$DN 32100:$RT 33000:$BK 36000:$X 36500:$X:1
      KEYS2=${KEYS2:-35000:29:1,35010:29:0,36500:29:1}
      # shots: player 2's page with the prompt, the panel (Pink, red wheels), closed (the car and its thumbnails), the race
      FE_SHOTS=${FE_SHOTS:-14600,16300,17300,${PAINTSEL_RACE_SHOT:-22000}}
    else
    VBL=${VBLANKS:-38000}
    # P opens the panel; COLOUR Right x5 (Blue); COLOUR PICKER: Cross, R1 held (the hue on), Down held (darker), Cross;
    # LAYER Decals, COLOUR Right x3 (Yellow); LAYER Wheels, COLOUR Right (Red); LAYER Boost glow, COLOUR Right x4 (Green);
    # Back (saved). Then the race with the boost held
    K1="17900:$DN 18300:$X 19100:$X 19900:$X 21500:19 22400:$DN 22600:$RT 22700:$RT 22800:$RT 22900:$RT 23000:$RT 23300:$DN 23500:$X \
      23800:21:1 23860:21:0 24000:$DN:1 24030:$DN:0 25000:$X 25300:$UP 25400:$UP 25600:$RT 25800:$DN 26000:$RT 26100:$RT 26200:$RT \
      26500:$UP 26700:$RT 26900:$DN 27100:$RT 27400:$UP 27600:$RT 27800:$DN 28000:$RT 28100:$RT 28200:$RT 28300:$RT 28700:$BK"
    if [ "${PAINTSEL_RESET:-0}" = 1 ]; then   # then Square (the body back to Game), the panel again: FACTORY COLOURS (all Game)
      fe_keys $K1 31000:$SQ 32500:19 33000:$DN 33100:$DN 33200:$DN 33300:$DN 33400:$DN 33500:$DN 33600:$DN 33700:$DN 34800:$X 35800:$BK \
        37500:$X 38300:$X 38400:$X:1
      VBL=${VBLANKS:-43000}
      # shots: the car with every layer (thumbnails too), after Square (body Game, the rest kept), after FACTORY (all Game)
      FE_SHOTS=${FE_SHOTS:-15056,16056,18356,${PAINTSEL_RACE_SHOT:-22000}}
    else
      fe_keys $K1 31000:$X 31800:$X 31900:$X:1 33000:225:1
      # shots (polls: VBlank / 2 + 106 here): the page with the prompt, the panel (Game), the picker, the car with every
      # layer (and the carousel's thumbnails), then the race (boosting)
      FE_SHOTS=${FE_SHOTS:-10110,11256,12456,15056,${PAINTSEL_RACE_SHOT:-19000}}
    fi
    fi
    ;;
  crashresults)
    VBL=${VBLANKS:-33000}
    fe_keys 17900:$DN 18300:$X 18760:$DN 18840:$DN 18920:$DN 19000:$DN 19100:$X 19900:$X 20400:$X:1 21000:$X:0 21010:$X:1 \
      21600:$X:0 21610:$X:1 22200:$X:0 22210:$X:1 27000:$X:0 27500:$X 28200:$X 28900:$X 29600:$X
    FE_SHOTS=${FE_SHOTS:-9800,13300,17200,17500,17800}
    ;;
  nfsdemo)
    VBL=${VBLANKS:-24000}
    fe_keys $DD 19000:$DN 19100:$DN 19200:$DN 19300:$DN 19400:$DN 19500:$DN 19900:$X 20400:$X
    FE_SHOTS=${FE_SHOTS:-10200,10400}
    ;;
  esac
  SHOTS=${SHOTS:+$SHOTS,}$FE_SHOTS
  [ "$FE" = online ] || [ "$FE" = onlinecfg ] && export B3NATIVE_STRING_LOG=${B3NATIVE_STRING_LOG:-105}
  [ "$FE" = onlinecfg ] || [ "$FE" = onlinehub ] && export B3NATIVE_STUBLOG=$OUT/stub.log
  [ "$FE" = onlinecfg ] && export B3NATIVE_ONLINE_UI=${B3NATIVE_ONLINE_UI:-0}   # (their keys walk the game's own account pages)
  # online M7: each copy's player key in its own output folder (never the user data folder's)
  [ "$FE" = onlinecfg ] || [ "$FE" = onlinehub ] && export B3NATIVE_ONLINE_KEY_DIR=${B3NATIVE_ONLINE_KEY_DIR:-$OUT/playerkey} && mkdir -p "$B3NATIVE_ONLINE_KEY_DIR"   # (there: a Windows path for an .exe)
fi
# EXTRA_KEYS=<vblank>:<scancode>:<0|1>,... (save1): more keys after the scenario's (later VBlanks than its last), e.g. a
# results page's Continue to reach the autosave
[ -n "${EXTRA_KEYS:-}" ] && K="$K,$EXTRA_KEYS"
# SCENARIO=pausemouse (mac5, remaster-features §8): the pause menu at 21600 (Cross released at 21700) driven by the mouse
# (tools/native/menu_mouse.h): hover AUDIO, the wheel down to CONTROLLERS, a click on SETTINGS (the PC SETTINGS page opens),
# a right click (it closes), a click on the prompt bar's START Resume (the race goes on); positions for the wide layout
# at RENDER_EXTRA's size (1280 x 720 or any 16:9; pinned here: at 4:3 the START prompt is at x 0.25-0.40, so the click
# at 0.5 misses it) with the PHOTO MODE row on (pinned: without it the menu has six rows and they move); each point is
# its row's centre (AUDIO 0.40-0.47, SETTINGS 0.54-0.60). The log must show the presses, the page opened and closed,
# and the race driven again.
if [ "${SCENARIO:-race}" = pausemouse ]; then
  VBL=${VBLANKS:-24000}
  K="$K,21600:41:1,21610:41:0,21700:29:0"
  export B3_PHOTO_ROW=1
  RENDER_EXTRA="${RENDER_EXTRA:---size 1280x720}"
  PACE_FROM=${PACE_FROM:-21500}   # (the renderer in step with the game: see the note below)
  MOUSE=${MOUSE:-21800:move:0.15:0.44,21900:wheel:-1,22000:move:0.15:0.57,22010:click:1,22400:move:0.5:0.5,22600:click:3,23300:move:0.5:0.93,23310:click:1}
fi
# pausefix (2026-12-14): the scripted mouse events are timed in the game's VBlanks but taken by the renderer against the
# newest frame it has; unpaced (--no-pace) the game ran ~1000 VBlanks ahead of the offscreen renderer in the race, so the
# events came in one batch and the right click's cancel dropped the click on SETTINGS (a test's timing, not the window's:
# there the renderer is paced and the events are its own). The mouse scenarios run in real time from before their
# events (PACE_FROM), as the orbit and garage camera checks do.
# SCENARIO=pausemouseq (mac5): the pause menu's confirmation popup by mouse. Hover jumps straight to the row (no stepping
# presses): hover QUIT and click it ("Are you sure you want to quit?", the game's message box), hover YES (the highlight
# moves from NO to YES with no press) and click it. The log must show the message box as a mouse target, its row 0 (YES)
# hovered and two presses (the two clicks' Cross).
if [ "${SCENARIO:-race}" = pausemouseq ]; then
  VBL=${VBLANKS:-24000}
  K="$K,21600:41:1,21610:41:0,21700:29:0"
  export B3NATIVE_MENU_TRACE=1
  RENDER_EXTRA="${RENDER_EXTRA:---size 1280x720}"
  PACE_FROM=${PACE_FROM:-21500}   # (as pausemouse)
  MOUSE=${MOUSE:-21800:move:0.13:0.70,21900:click:1,22800:move:0.51:0.60,23000:click:1}
fi
# SCENARIO=profilename (mac5, remaster-features §8): a fresh card; after the title the game asks for a profile (the
# dialog LOAD PROFILE / NEW PROFILE): hover NEW PROFILE and click it, type "Ben 3", Backspace, "0" and Enter on the name
# keyboard (the window's text, menu_mouse.h), hover YES on "save your profile?" and click it, click on the slot page
# (Cross: PROFILE 1). The log must show the keyboard taking text, the 8 characters typed, and the save written.
if [ "${SCENARIO:-race}" = profilename ]; then
  VBL=${VBLANKS:-19600}
  K="9000:41:1,9010:41:0"
  MOUSE=${MOUSE:-15200:move:0.5:0.635,15400:click:1,17100:move:0.5:0.503,17300:click:1,18300:click:1}
  TEXT=${TEXT:-16000:Ben 3<BS>0;16300:<ENTER>}
fi
# SCENARIO=photo (photo mode, src/b3replay/photomode.h): after the two race shots, the pause menu at 23400 (Cross
# released at 23500), P at 23900 (photo mode on), then Right 24200-24230 (turn), W 24200-24290 (forward), E
# 24250-24280 (up), C 24700-24730 (roll), - 24730-24800 (narrower), H at 24850 (the help box off), Escape at 25100
# (photo mode off). Shots (polls; poll = VBlank - 10108 in the race and its pause menu, B3NATIVE_POLL_LOG): A 13592
# paused, B 14050 photo mode as entered, C 14492 moved, D 14842 rolled and zoomed, E 15292 after it. The verdict: B, C,
# D drawn from the free camera (the log), A and E not, E the same picture as A (the game's camera and the pause menu
# back exactly; the keys withheld: W / Escape would have moved / closed the menu), B differs from A (no HUD), C from B
# (the camera moved). The free camera follows the game's polls, not the renderer's (photomode.h "Game time", 2026-11-11):
# entry at poll 13792, exit at 14992, and shots B-D the same pictures in every run however far the game runs ahead.
# SCENARIO=photodof (photo2: photo mode's depth of field, photomode.h / b3gfx FrameParams::Dof): the photo scenario
# with F (the depth of field on: focus on the car, blur 4) at 23950 and F again (off) at 24170, before the camera
# moves; two more shots, B0 13820 (photo mode, the depth of field not on yet) and B1 14080 (off again, the same camera).
# The verdict also: shot B (14050) drawn with the depth of field (the log) and different from B0, B1 = B0. With
# PHOTO_GOLDEN=<the photo scenario's shots folder>: B0 equals its shot B, and A, C, D, E its A, C, D, E (the effect off:
# the frames as before).
# SCENARIO=photorow (photorow1, tools/native/pc_menu.h): the photo scenario, entered THROUGH the pause menu's PHOTO MODE row
# (B3_PHOTO_ROW=1 whatever the setting): Down x$PHOTO_ROW_DOWNS (default 5: RESUME, RESTART, AUDIO, CONTROLLERS, SETTINGS,
# then PHOTO MODE) at 23720.. and Enter at 23900 instead of P; after Escape leaves photo mode, Up x5 at 25150.. back to RESUME,
# so shot E (25400) equals shot A (taken with the cursor on RESUME before the Downs): the pause menu is back as it was.
# The log must show the row confirmed and photo mode on from the pause menu, never from P.
if [ "${SCENARIO:-race}" = photo ] || [ "${SCENARIO:-race}" = photodof ] || [ "${SCENARIO:-race}" = photorow ]; then
  VBL=${VBLANKS:-25700}
  K="$K,23400:41:1,23410:41:0,23500:29:0"
  if [ "${SCENARIO:-race}" = photorow ]; then
    export B3_PHOTO_ROW=1
    for i in $(seq 0 $(( ${PHOTO_ROW_DOWNS:-5} - 1 ))); do K="$K,$((23720 + 30 * i)):81:1,$((23730 + 30 * i)):81:0"; done
    K="$K,23900:40:1,23910:40:0"
  else
    K="$K,23900:19:1,23910:19:0"
  fi
  # (native_play takes the script in its order: the keys go in VBlank order)
  [ "${SCENARIO:-race}" = photodof ] && K="$K,23950:9:1,23960:9:0,24170:9:1,24180:9:0"
  K="$K,24200:79:1,24200:26:1,24230:79:0,24250:8:1,24280:8:0,24290:26:0,24700:6:1,24730:6:0,24730:45:1,24800:45:0"
  K="$K,24850:11:1,24860:11:0,25100:41:1,25110:41:0"
  if [ "${SCENARIO:-race}" = photorow ]; then
    for i in $(seq 0 $(( ${PHOTO_ROW_DOWNS:-5} - 1 ))); do K="$K,$((25150 + 30 * i)):82:1,$((25160 + 30 * i)):82:0"; done
  fi
  PHOTO_SHOTS=${PHOTO_SHOTS:-13592,14050,14492,14842,15292}
  SHOTS=${SHOTS:+$SHOTS,}$PHOTO_SHOTS
  if [ "${SCENARIO:-race}" = photodof ]; then
    DOF_SHOTS=${DOF_SHOTS:-13820,14080}
    SHOTS=$SHOTS,$DOF_SHOTS
  fi
fi
# SCENARIO=boosttoggle (accessibility: PC SETTINGS > CONTROLS > DRIVING > BOOST Toggle; opt-in, it changes the
# input): the race scenario with $OUT/pc_settings.ini `boost_mode = 1` (the renderer's --settings), Left Shift (R1, boost)
# tapped for 10 VBlanks at 21400 and again at 22800 (the driving context begins near 21070; a tap in the countdown is
# passed as it is). The log must show the latch taken and dropped, and the pad recording R1 held from the first tap to
# the second (~1400 VBlanks; Hold would give 2 x 10)
if [ "${SCENARIO:-race}" = boosttoggle ]; then
  printf 'boost_mode = 1\n' > "$OUT/pc_settings.ini"
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
  K="$K,21400:225:1,21410:225:0,22800:225:1,22810:225:0"
fi
# SCENARIO=padlayout (1.2.1 CONTROLLER LAYOUT, docs/pc-settings.md §7.25; 2026-12-20: its own timeline, moments/padlayout.txt --
# the race's moments, then its pause page, by tools/golden/moments_rebase.py -- so its presses and race shots come where the
# game's moments put them; the verdict reads each press at its VBlank as moved, from the log's "moments: drift" lines): the
# race scenario driven by a scripted pad
# of PAD=xbox (default) or ps (B3NATIVE_TEST_PAD: player 1's pad, through the bindings as a window pad; no keys): its
# Start on the title, its A / Cross (South) for every confirm, its D-pad down; the throttle held from 20400 (Xbox: A
# tapped there, the confirm the keyboard's held Cross gives, then the right trigger, the analog pedal, which drives the
# right stick and so confirms nothing; PS: Cross), then while driving (from ~21070) B / Circle (East) tapped at 21150 (PS:
# 21130, and R3 at 21170; before the drive's crash near 21330, moved), boost held 21200-21400 (Xbox: A; PS: R1), Start at 21600 (the pause menu) and the back button at 21800 (Xbox: B; PS:
# Triangle; the throttle let go at 21700 as the keyboard scenarios do), A / Cross at 22000 (RESUME if still paused; PS:
# held on as the throttle; Xbox: the right trigger again). The verdict reads the pad recording (the reports the game
# read): Cross from South in the menus; R1 (not Cross) from A while driving with the Xbox layout; R2 from B while
# driving, Triangle from B in the pause menu (Xbox); Circle while driving, R2 from R3, Triangle in the pause menu (PS).
# PAD=switch (padpaint): a Switch Pro pad with CONTROLLER LAYOUT Nintendo ($OUT/controls.ini `layout = nintendo`, the
# renderer's --controls): the Xbox script with South and East swapped (A, the right button, confirms and boosts; B, the
# bottom one, is the Crashbreaker and goes back) and the same verdict, plus the log's "controller layout: player 1 nintendo"
if [ "${SCENARIO:-race}" = padlayout ]; then
  PADT=${PAD:-xbox}
  export B3NATIVE_TEST_PAD=$PADT
  P=1024; S=$P; E=$((P+1)); N=$((P+3)); ST=$((P+6)); R3=$((P+8)); RB=$((P+10)); DD=$((P+12)); RT=$((P+33))
  if [ "$PADT" = switch ]; then
    printf 'version = 3\n[player1.gamepad]\nlayout = nintendo\n' > "$OUT/controls.ini"
    RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--controls $OUT/controls.ini"
    S=$((P+1)); E=$P   # the labels: A (the confirm and boost) is East, B South
  fi
  K="9000:$ST:1,9010:$ST:0"
  for v in $(seq 15500 800 16300); do K="$K,$v:$S:1,$((v+10)):$S:0"; done
  K="$K,17900:$DD:1,17910:$DD:0,18300:$S:1,18310:$S:0"
  for v in $(seq 19100 800 19900); do K="$K,$v:$S:1,$((v+10)):$S:0"; done
  if [ "$PADT" = ps ]; then
    # (scensweep: East / R3 while driving at 21130 / 21170, before the boost -- on the logical schedule the drive crashes
    #  near 21330 (moved), and a press in the crash is read as the menus': Triangle, not the driving button)
    K="$K,20400:$S:1,21130:$E:1,21140:$E:0,21170:$R3:1,21180:$R3:0,21200:$RB:1,21400:$RB:0,21600:$ST:1,21610:$ST:0,21700:$S:0,21800:$N:1,21810:$N:0,22000:$S:1"
  else
    K="$K,20400:$S:1,20410:$S:0,20410:$RT:1,21150:$E:1,21160:$E:0,21200:$S:1,21400:$S:0,21600:$ST:1,21610:$ST:0,21700:$RT:0,21800:$E:1,21810:$E:0,22000:$S:1,22010:$S:0,22020:$RT:1"
  fi
fi
# RUMBLE=1 (rumble1, src/native/pad_actuator.h; any scenario): PC SETTINGS > RUMBLE On ($OUT/pc_settings.ini `rumble = 1`,
# the renderer's --settings) and B3NATIVE_RUMBLE_LOG=1 (each acknowledged request's motors in the log). The verdict also
# needs rumble on in the log and native_play's end-of-run rumble line; the PASS line gives the requests and the motors'
# peaks (no physical pad needed: the values are the ones the game sent)
if [ "${RUMBLE:-0}" = 1 ]; then
  [ "${SCENARIO:-race}" = boosttoggle ] || [ "${SCENARIO:-race}" = carseries ] || : > "$OUT/pc_settings.ini"
  printf 'rumble = 1\n' >> "$OUT/pc_settings.ini"
  case "${RENDER_EXTRA:-}" in *--settings*) ;; *) RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini" ;; esac
  export B3NATIVE_RUMBLE_LOG=1
fi
# MOUSE / TEXT (mac5, tools/native/menu_mouse.h): scripted mouse events / typing (native_play --mouse / --text);
# KEYS replaces the key script above
K=${KEYS:-$K}
# NET=host|join (online1, docs/online.md; tools/native/net_check.sh runs both): this run is one side of an online
# session -- the host keeps the scenario's keys (port 1), the joiner plays the scenario's second controller (KEYS2) as
# its own pad (port 2 over the network); neither has --keys2. NET_ARGS: native_play's --net-* options (--net-host /
# --net-join <address>, --net-port, --net-delay, --net-check-every, --net-sim, ...)
if [ -n "${NET:-}" ]; then
  [ "$NET" = join ] && K=${KEYS2:-}
  KEYS2=""
fi
# STRICT=1 (mac5): native_play --strict, a fallback to retail code halts the run (vu0n: so does a VU0 launch that no
# generated program covers; the end-of-run vu0 line is checked below).
# SHOTS=<poll,...> (mac5): extra screenshots besides the two race shots; RENDER_EXTRA: more renderer options (e.g. --size 1600x900)
# batch B 6.2 (tools/native/moments.h, checks only): MOMENTS_REC_DIR=<dir> writes this run's moments (the menu page's
# changes, read only) to <dir>/<scenario>.txt; MOMENTS_DIR=<dir> (tools/native/moments: today's build's timelines) ties the
# scenario's keys, mouse, text and shots to the moments of <dir>/<scenario>.txt when it has one -- each event that many
# VBlanks (shots: polls) after the same moment of this run. A moment out of order, or one that never comes, fails the run
# (no fallback to the written VBlank); a moment that comes at another VBlank is reported ("moments: drift").
# RC_LANGUAGE=<code> [RC_VOICES=0|1] (twoplayer's tplang): the run's own settings file with that LANGUAGE and VOICES
if [ -n "${RC_LANGUAGE:-}" ]; then
  mkdir -p "$OUT"
  printf 'language = %s\nvoices = %s\n' "$RC_LANGUAGE" "${RC_VOICES:-0}" >> "$OUT/pc_settings.ini"
  RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini"
fi
# PC_INI=<ini lines, ';' between them, e.g. extra_particles=1> (tidy160): rows of the run's own settings file -- with no
# spaces, so one side of a two-copy run takes it (net_check HOST_EXTRA / JOIN_EXTRA)
if [ -n "${PC_INI:-}" ]; then
  mkdir -p "$OUT"
  printf '%s\n' "${PC_INI//;/$'\n'}" >> "$OUT/pc_settings.ini"
  case "${RENDER_EXTRA:-}" in *"--settings $OUT/pc_settings.ini"*) ;; *) RENDER_EXTRA="${RENDER_EXTRA:+$RENDER_EXTRA }--settings $OUT/pc_settings.ini" ;; esac
fi
# MOMENTS_DIR's default (after B1): tools/native/moments, as baseline.sh -- every scripted scenario with a
# timeline there is tied to it, so a shorter front end (B1's instant saves, 1.6.0's logical schedule) cannot move its
# keys or shots off their pages; MOMENTS_DIR= (set and empty) turns it off: the keys at their written VBlanks. Not for a
# replay (REPLAY, REPLAY_PAD: their own inputs) or a two-player copy (NET): their events are not the scenario's script.
# (RC_WINDOW: off unless asked for -- the window is closed before the script's end, so later moments would never come
# and abort the run at its end)
[ "${RC_WINDOW:-0}" = 1 ] && MOMENTS_DIR=${MOMENTS_DIR-}
if [ -z "${REPLAY:-}" ] && [ -z "${REPLAY_PAD:-}" ] && [ -z "${NET:-}" ]; then MOMENTS_DIR=${MOMENTS_DIR-tools/native/moments}; fi
RC_SHOTS="10700,11500${SHOTS:+,$SHOTS}"
MOM_ENVS=()
if [ -n "${MOMENTS_DIR:-}" ] && [ -f "$MOMENTS_DIR/$RC_SCEN.txt" ]; then
  MOM_REF="$(realpath "$MOMENTS_DIR/$RC_SCEN.txt")"
  # crashshots: a Crash test stage (B3NATIVE_CRASH_TEST_STAGE, another junction than the timeline's) has its own results
  # pages, so it takes the crash timeline up to the race shots (its moments before poll 11500, every one still checked)
  # and the run's later moments unfollowed (B3NATIVE_MOMENTS_OPEN_END, moments.h: set here only); its keys after the race
  # keep the last moment's shift, as with fixed VBlanks
  # readfix (R8): an achievements run with the pause menu's RESTART (ACH_RESTART) has pages of its own after the race's
  # start (the pause menu, the race again): its timeline up to the race (poll 11000), the same way
  MOM_UNTIL=""
  [ "$RC_SCEN" = crash ] && [ -n "${B3NATIVE_CRASH_TEST_STAGE:-}" ] && MOM_UNTIL=11500
  [ "$RC_SCEN" = achievements ] && [ "${ACH_RESTART:-0}" = 1 ] && MOM_UNTIL=11000
  [ "$RC_SCEN" = replaycams ] && [ "${REPLAY_RETRY:-0}" = 1 ] && MOM_UNTIL=15500   # (readfix R8: the results' pages after it its own)
  if [ -n "$MOM_UNTIL" ]; then
    mkdir -p "$OUT"
    awk -v u="$MOM_UNTIL" '/^#/ || $2 < u' "$MOM_REF" > "$OUT/${RC_SCEN}_to_race.txt"
    MOM_REF="$(realpath "$OUT/${RC_SCEN}_to_race.txt")"
    MOM_ENVS+=(B3NATIVE_MOMENTS_OPEN_END=1)
  fi
  MOM_ENVS+=(B3NATIVE_MOMENTS_ANCHOR="$MOM_REF" B3NATIVE_MOMENTS_SHOTS="$RC_SHOTS")
  RC_SHOT_ARG="--shots-later"
else
  RC_SHOT_ARG="--shots $RC_SHOTS"
fi
if [ -n "${MOMENTS_REC_DIR:-}" ]; then mkdir -p "$MOMENTS_REC_DIR"; MOM_ENVS+=(B3NATIVE_MOMENTS_OUT="$(realpath "$MOMENTS_REC_DIR")/$RC_SCEN.txt"); fi
# MOMENTS_REBASE=1 (re-recording a timeline only, tools/native/moments.h): the run notes a departure from its timeline
# instead of failing -- and fails its verdict ("moments: REBASE" below). B3NATIVE_MOMENTS_REBASE from the caller's
# environment never reaches a check: only this explicit option sets it.
unset B3NATIVE_MOMENTS_REBASE B3NATIVE_MOMENTS_OPEN_END   # (OPEN_END: only a Crash test stage or ACH_RESTART, above)
[ "${MOMENTS_REBASE:-0}" = 1 ] && MOM_ENVS+=(B3NATIVE_MOMENTS_REBASE=1)
ARGS=(--game "$GAME" --offscreen --no-pace --keys "$K" --render-args "--offscreen-live $OUT/shots $RC_SHOT_ARG${RENDER_EXTRA:+ $RENDER_EXTRA}")
# RC_WINDOW=1 (twoplayer's window check on a real GPU): a real window, paced, no offscreen renderer; its shots F12's
# (B3_WINDOW_SHOTS: the scenario's polls as the window's ticks, race frames only; in the user data folder's screenshots)
# (the window closed as a player closes it, before the VBlank limit: B3_WINDOW_CLOSE_AFTER, by default 10 s short of
# VBLANKS at 59.94 a second, so no window run is left open)
if [ "${RC_WINDOW:-0}" = 1 ]; then
  ARGS=(--game "$GAME" --keys "$K"); export B3_WINDOW_SHOTS="$RC_SHOTS"
  export B3_WINDOW_CLOSE_AFTER=${B3_WINDOW_CLOSE_AFTER:-$(( ${VBL:-${VBLANKS:-0}} * 100 / 5994 - 10 ))}
fi
# PACE_FROM=<VBlank> (autosave1): real time from there instead of unpaced (the pacing and FAST LOADING / SAVE SCREENS skips are
# then in play; the run takes (VBLANKS - PACE_FROM) / 59.94 s)
if [ -n "${PACE_FROM:-}" ]; then
  for i in "${!ARGS[@]}"; do [ "${ARGS[$i]}" = "--no-pace" ] && ARGS[$i]="--pace-from" && ARGS=("${ARGS[@]:0:$((i+1))}" "$PACE_FROM" "${ARGS[@]:$((i+1))}") && break; done
fi
[ -n "${EXPLORE_RETAIL:-}" ] && ARGS+=(--explore-retail "$EXPLORE_RETAIL")
# NATIVE_EXTRA (onlinelag): more native_play options, comma-separated (one word for online_link_check's HOST_ENV / JOIN_ENV),
# e.g. NATIVE_EXTRA=--hz,59.80: a copy whose VBlank clock runs a little slow, as another machine's
if [ -n "${NATIVE_EXTRA:-}" ]; then IFS=, read -r -a NE <<< "$NATIVE_EXTRA"; ARGS+=("${NE[@]}"); fi
ARGS+=(--record-pad "$OUT/pads.txt")   # mac4: the reports given (replayable: native_play --replay-pad)
[ "${STRICT:-0}" = 1 ] && ARGS+=(--strict)   # mac5: STRICT=1 -- a retail fallback halts the run (the 100%-native check)
[ "${FE:-}" = onlinecfg ] && ARGS+=(--online-host)   # online 0b: a PS2 with a network adaptor
[ "${FE:-}" = onlinehub ] && ARGS+=(--online-ready)   # online on demand (the launcher's Play): on at the main menu's ONLINE
[ -n "${MOUSE:-}" ] && ARGS+=(--mouse "$MOUSE")   # mac5
[ -n "${TEXT:-}" ] && ARGS+=(--text "$TEXT")
[ -n "${KEYS2:-}" ] && ARGS+=(--keys2 "$KEYS2")   # fe1: a second controller's scripted keys (native_play --keys2)
if [ -n "${NET:-}" ]; then read -r -a NA <<< "${NET_ARGS:-}"; ARGS+=("${NA[@]}"); fi   # online1
# MODS=<ids> / MODS_DIR=<folder> (modkit1, docs/modding/DESIGN.md §1): native_play --mods / --mods-dir. Unset: no mods
# (an offscreen run never reads the user's mods.ini)
[ -n "${MODS:-}" ] && ARGS+=(--mods "$MODS")
[ -n "${MODS_DIR:-}" ] && ARGS+=(--mods-dir "$MODS_DIR")
# replay1 (src/native/replay_file.h): RECORD_REPLAY=<file> writes the run as a replay file (native_play --record-replay);
# REPLAY=<file> plays one (native_play --replay: its pads, card and options replace the scenario's; the keys are ignored).
# tools/native/replay_check.sh runs a scenario both ways and compares the two runs' logs
[ -n "${RECORD_REPLAY:-}" ] && ARGS+=(--record-replay "$RECORD_REPLAY")
[ -n "${REPLAY:-}" ] && ARGS+=(--replay "$REPLAY")
# tune4: REPLAY_PAD=<pads.txt> plays a pad recording (native_play --replay-pad: its reports, and its tuning edits, replace
# the scenario's keys); the run still records its own pads.txt
[ -n "${REPLAY_PAD:-}" ] && ARGS+=(--replay-pad "$REPLAY_PAD")
ENVS=(B3NATIVE_MAX_VBLANKS="$VBL" B3HOST_FATAL_ABORT=1 B3NATIVE_SAVES_ROOT="$OUT/card" B3NATIVE_CARD_PRESENT_VBLANK=270
      B3NATIVE_ACH_TOAST="${B3NATIVE_ACH_TOAST:-0}"   # records5: the achievements judged and written (to this card), no popup unless the scenario asks
      B3_FIBERS_CHECK="${B3_FIBERS_CHECK:-1}")   # tidy160: a fiber switch inside a catch handler halts the run (platform_threads.cpp; the recorded items as without it)
# extras (PC SETTINGS > EXTRAS): the scenarios walk the port's rows, modes and series, so every extra is on unless the
# caller says otherwise (B3NATIVE_EXTRAS=all by default: every extra but the EXPERIMENTAL one; set but empty: the player's
# defaults, ELIMINATOR alone; SCENARIO=retail: 0, every extra off, ELIMINATOR too: the game as it shipped).
# While a replay is recorded or played (RECORD_REPLAY / REPLAY) only B3NATIVE_EXTRAS and the settings count: a feature's
# own switch (B3NATIVE_ELIMINATOR=1 and the like) is ignored then
if [ "${SCENARIO:-race}" = retail ]; then ENVS+=(B3NATIVE_EXTRAS=0); else ENVS+=(B3NATIVE_EXTRAS="${B3NATIVE_EXTRAS-all}"); fi
ENVS+=(${MOM_ENVS[@]+"${MOM_ENVS[@]}"})   # moments (above)
if [ "$PLAYERPATH" = 1 ]; then   # playerpath (above): the window's switches; the player's own extras (their settings file)
  for i in "${!ENVS[@]}"; do case ${ENVS[$i]} in B3NATIVE_EXTRAS=*) unset 'ENVS[i]' ;; esac; done
  ENVS+=(B3_SHOT_WHOLE_TRACK=1 B3_SHOT_PLAYER_PATH=1 B3NATIVE_CARD_ASYNC=1 B3NATIVE_RTC="$PLAYERPATH_RTC" B3NATIVE_MUSIC_LIVE=1)
  echo "race_check: playerpath: the console clock $PLAYERPATH_RTC ($(date -u -d "@${PLAYERPATH_RTC%%,*}" +%Y-%m-%d)), paced from ${PACE_FROM:-none}"
fi
if [ "${MOVIES:-native}" = standin ]; then ARGS+=(--explore-movies); ENVS+=(B3NATIVE_IPU_STANDIN=1); fi
# SCENARIO=music (custom soundtrack, remaster-features §6; tools/native/custom_soundtrack.h): the race scenario with a
# music folder of synthetic tones made here ($OUT/music: two WAVs, 40 s and 25 s, tagged by their file names) or
# MUSIC_DIR (read only), in MUSIC_MODE (default 1 = custom only; 2 = mixed). The log must show a custom song decoded and
# played through the music stream, its popup text given to the game's EA TRAX display, and samples mixed (SHOTS for the
# popup: it shows ~5 s after a song starts, the log's "popup:" VBlank / 2 = the poll)
if [ "${SCENARIO:-race}" = music ]; then
  MDIR=${MUSIC_DIR:-$OUT/music}
  if [ -z "${MUSIC_DIR:-}" ]; then
    rm -rf "$MDIR"; mkdir -p "$MDIR/Test Album"
    python3 -I - "$MDIR" <<'PY'
import math, struct, sys, wave
def tone(path, hz, seconds, rate=44100):
    with wave.open(path, 'wb') as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(rate)
        n = int(rate * seconds)
        w.writeframes(b''.join(struct.pack('<hh', int(8000 * math.sin(2 * math.pi * hz * k / rate)),
                                           int(8000 * math.sin(2 * math.pi * hz * 1.5 * k / rate))) for k in range(n)))
tone(sys.argv[1] + '/Test Album/01 Synthetic Band - First Tone.wav', 440.0, 40.0)
tone(sys.argv[1] + '/Test Album/02 Synthetic Band - Second Tone.wav', 330.0, 25.0)
PY
  fi
  export B3NATIVE_MUSIC_DIR="$MDIR" B3NATIVE_MUSIC_MODE="${MUSIC_MODE:-1}" B3NATIVE_MUSIC_MODES_FILE="$OUT/music_modes.ini"
  export B3NATIVE_MUSIC_LOUDNESS_FILE="$OUT/music_loudness.txt"   # musicloud: the measured songs, never the user's cache
  rm -f "$OUT/music_loudness.txt"
  # tagcache: the scan's results in $OUT (MUSIC_TAGS_KEEP=1: kept from the last run, the second scan from the cache)
  export B3NATIVE_MUSIC_TAGS_FILE="$OUT/music_tags.txt"
  [ "${MUSIC_TAGS_KEEP:-0}" = 1 ] || rm -f "$OUT/music_tags.txt"
fi
# (playerpath: a player's music folder too, the EA Trax and their songs mixed: MUSIC_MODE 2 (Mixed), on the live path's workers)
[ "$PLAYERPATH" = 1 ] && MUSIC_MODE=${MUSIC_MODE:-2}
if [ "${SCENARIO:-race}" = eatrax ] || [ "$PLAYERPATH" = 1 ]; then   # eatrax1: the tour's music folder (synthetic tones, tagged by file name)
  MDIR=$OUT/music
  rm -rf "$MDIR" "$OUT/music_modes.ini"; mkdir -p "$MDIR/Test Album"
  python3 -I - "$MDIR" "${EATRAX_FILL:-0}" <<'PY'
import math, struct, sys, wave
def tone(path, hz, seconds, rate=22050):
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
        w.writeframes(b''.join(struct.pack('<h', int(6000 * math.sin(2 * math.pi * hz * k / rate))) for k in range(int(rate * seconds))))
d = sys.argv[1] + '/Test Album/'
tone(d + '01 Synthetic Band - First Tone.wav', 440.0, 30.0)
tone(d + '02 Synthetic Band - Second Tone.wav', 330.0, 20.0)
tone(d + '03 An Artist Name Long Enough To Test The Rows - A Title Much Longer Than Any Of The Game\'s Own.wav', 550.0, 10.0)
tone(d + '04 \u03a9mega \u00dcn\u00efcode - Caf\u00e9 \u00d1o\u00f1o \u266a.wav', 660.0, 10.0)
import os
if int(sys.argv[2]): os.makedirs(d + 'zz Fill', exist_ok=True)
for k in range(int(sys.argv[2])):   # (after the four by path)
    tone(d + 'zz Fill/%03d Fill Band - Fill Song %03d.wav' % (k + 5, k + 5), 220.0 + k, 0.5)
PY
  export B3NATIVE_MUSIC_DIR="$MDIR" B3NATIVE_MUSIC_MODE="${MUSIC_MODE:-2}" B3NATIVE_MUSIC_MODES_FILE="$OUT/music_modes.ini"
  export B3NATIVE_MUSIC_LOUDNESS_FILE="$OUT/music_loudness.txt"   # musicloud
  rm -f "$OUT/music_loudness.txt"
  export B3NATIVE_MUSIC_TAGS_FILE="$OUT/music_tags.txt"   # tagcache
  [ "${MUSIC_TAGS_KEEP:-0}" = 1 ] || rm -f "$OUT/music_tags.txt"
fi
# SCENARIO=nowplaying (nowplaying1, remaster-features §6.2; tools/native/now_playing_popup.h): the race scenario with
# OTHER MUSIC APPS on and a file in place of the system's reader ($OUT/now_playing.txt: a song, latched from VBlank
# NP_AT (default 16900: the main menu, the popup in SHOTS=8600), then a second one -- unicode, no album -- written once
# the log shows the first popup). The log must show both popups given to the game's EA TRAX display (SHOTS for them: the
# log's "popup:" VBlank / 2 = the poll; the text fades in once the panel has slid in)
NP_WRITER=""
if [ "${SCENARIO:-race}" = nowplaying ]; then
  NPF=$OUT/now_playing.txt
  rm -f "$OUT/native_play.log" "$NPF.commands"   # the writer below waits for this run's first popup
  printf 'status=playing\ntitle=First Song\nartist=Some Band\nalbum=Some Album\napp=Test Player\n' > "$NPF"
  ( for _ in $(seq 600); do grep -q 'now_playing: VBlank [0-9]*: popup: "First Song"' "$OUT/native_play.log" 2>/dev/null && break; sleep 1; done
    printf 'status=playing\ntitle=Caf\303\251 \342\200\224 Second Song\nartist=Another Band\napp=Test Player\n' > "$NPF.tmp" && mv "$NPF.tmp" "$NPF" ) &
  NP_WRITER=$!
  ENVS+=(B3NATIVE_NOW_PLAYING=1 B3NATIVE_NOW_PLAYING_FILE="$NPF" B3NATIVE_NOW_PLAYING_AT="${NP_AT:-16900}")
fi
[ "${SCENARIO:-race}" = chooserivals ] && ENVS+=(B3NATIVE_TEST_RIVAL_CARS=9)   # chooserivals (above)
[ "${SCENARIO:-race}" = chooserivals ] && [ "${CR_FRESH:-0}" = 1 ] && ENVS+=(B3NATIVE_TEST_LOCK_CARS=13,66)   # (13 and 66 locked)
LOG=$OUT/native_play.log
# (a 10 GB address-space cap where prlimit exists, Linux; macOS has none: tools/release/package_mac.sh's smoke test)
LIMIT=(prlimit --as=10737418240)
command -v prlimit > /dev/null 2>&1 || LIMIT=()
# RC_AS_LIMIT=0 (cardraws, a ThreadSanitizer run: its runtime needs the whole address space): no cap
[ "${RC_AS_LIMIT:-1}" = 0 ] && LIMIT=()
# a Windows .exe run from WSL: a data folder of its own unless one is given (its settings, logs and cache would go to the
# player's own folder in AppData otherwise: --saves moves the saves only)
case $NP in *.exe)
  if [ -z "${B3PORT_USER_DIR:-}" ]; then mkdir -p "$OUT/user"; export B3PORT_USER_DIR="$(realpath "$OUT/user")"; fi ;;
esac
# (the behaviour golden's cross-build check: RC_WRAP, e.g. tools/golden/winexec.sh, starts the binary -- a Windows .exe
# from WSL; unset: as always)
if [ -n "${RC_WRAP:-}" ]; then
  case $NP in *.exe) LIMIT=() ;; esac
  env "${ENVS[@]}" ${LIMIT[@]+"${LIMIT[@]}"} ${RC_WRAP:+"$RC_WRAP"} "$NP" "${ARGS[@]}" > "$LOG" 2>&1
else
case "$NP" in
  *.exe)   # M5 prep: a Windows native_play.exe through WSL interop (OUT on a Windows drive). Every path in its arguments
    # and in the environment it reads (ENVS and the exported B3* variables) as a Windows path; the environment passed
    # over by WSLENV. No address-space cap (prlimit is Linux's).
    OUTABS=$(realpath "$OUT")
    case "$OUTABS" in /mnt/[a-z]/*) ;; *) echo "race_check: FAIL a Windows native_play needs OUT on a Windows drive (/mnt/c/...), not $OUTABS"; exit 1 ;; esac
    OUTWIN=$(wslpath -w "$OUTABS")
    WARGS=()
    for a in "${ARGS[@]}"; do
      a=${a//$OUTABS/$OUTWIN}; a=${a//$OUT/$OUTWIN}
      [ "$a" = "$GAME" ] && a=$(wslpath -w "$GAME")
      WARGS+=("$a")
    done
    WENV=() WNAMES=""
    for kv in "${ENVS[@]}" $(env | grep -E '^B3[A-Z0-9_]*=' | cut -d= -f1 | sed 's/.*/&=/'); do
      n=${kv%%=*}; v=${kv#*=}
      [ -z "$v" ] && v=${!n:-}
      case "$v" in /*) v=$(wslpath -w "$v" 2>/dev/null || echo "$v") ;; esac
      WENV+=("$n=$v"); WNAMES="$WNAMES${WNAMES:+:}$n"
    done
    env "${WENV[@]}" WSLENV="$WNAMES" "$NP" "${WARGS[@]}" > "$LOG" 2>&1 ;;
  *) env "${ENVS[@]}" ${LIMIT[@]+"${LIMIT[@]}"} "$NP" "${ARGS[@]}" > "$LOG" 2>&1 ;;
esac
fi
RC=$?
# (a Windows .exe's log: a route's folder written as the checks below read it, TRACKS/EU/M1_V1)
case $NP in *.exe) sed -i -E 's#[/\\]TRACKS\\(US|EU|AS)\\([A-Z0-9]+_V[0-9])#/TRACKS/\1/\2#g' "$LOG" ;; esac
[ -n "$NP_WRITER" ] && kill "$NP_WRITER" 2>/dev/null; [ -n "$NP_WRITER" ] && wait "$NP_WRITER" 2>/dev/null
# batch B (B1): with MOMENTS_DIR a shot is taken when its moment comes, which a faster card moves ("native_play: moments:
# shot <written> taken at poll <taken>"); the verdicts below name the written polls, so the log's shot lines and the shot
# files are given those (in one pass; the log as written kept as native_play.moments-raw.log)
if [ -n "${MOMENTS_DIR:-}" ] && grep -q '^native_play: moments: shot [0-9]* taken at poll [0-9]*'$'\r''\?$' "$LOG"; then   # (\r: a Windows .exe's log)
  cp "$LOG" "${LOG%.log}.moments-raw.log"
  python3 -I - "$LOG" "$OUT/shots" <<'PYEOF'
import os, re, sys
log, shots = sys.argv[1], sys.argv[2]
text = open(log, encoding='utf-8', errors='surrogateescape').read()
m = {}
for w, t in re.findall(r'^native_play: moments: shot (\d+) taken at poll (\d+)\r?$', text, re.M):
    if w != t: m[t] = w
if m:
    pat = re.compile(r'(shot poll |live_)(\d+)\b')
    text = pat.sub(lambda g: g.group(1) + m.get(g.group(2), g.group(2)), text)
    open(log, 'w', encoding='utf-8', errors='surrogateescape').write(text)
    names = [n for n in os.listdir(shots) if re.match(r'live_\d+_', n)] if os.path.isdir(shots) else []
    moves = []
    for n in names:
        p = n.split('_')
        if p[1] in m: moves.append((n, '_'.join([p[0], m[p[1]]] + p[2:])))
    for i, (a, b) in enumerate(moves): os.rename(os.path.join(shots, a), os.path.join(shots, '.mv%d' % i))
    for i, (a, b) in enumerate(moves): os.rename(os.path.join(shots, '.mv%d' % i), os.path.join(shots, b))
PYEOF
fi
why=""
[ "$RC" = 0 ] || why="native_play exit $RC"
grep -q '^crash:' "$LOG" && why="${why:+$why; }crash: $(grep -m1 '^crash: \(signal\|exception\|uncaught\)' "$LOG" | cut -c1-200)"
# poolfix: the menus' 2D pools (tools/native/scene_pool.h: the objects, the frames) leak nothing -- neither free count on
# arriving at the main menu, the ONLINE page or the ROOM below the same page's count the visit before, neither ever empty
# (the arrival straight after a race -- the page reached by "ONLINE at once (after a race)" -- holds fewer objects than a
#  usual visit: it is compared with the post-race arrivals only, the usual visits with the usual ones; the ROOM as its
#  host holds one more than as a joiner: each compared with its own; a count read while our screen was changing -- a row
#  chosen, a message opened, a screen closed in the 12 VBlanks before it -- is not a visit's own and is left out)
POOL_LEAK=$(awk '/ONLINE at once \(after a race\)/ { post = 1; postv = -1 }
  /screen closed|a message opened|row [0-9]+ chosen|QUICK MATCH: looking|CREATE GAME:/ { if (match($0, /VBlank [0-9]+/)) lc = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
  match($0, /the network.s host id -?[0-9]+, this player.s id -?[0-9]+/) { split(substr($0, RSTART, RLENGTH), q, /[^0-9-]+/); role = (q[2] + 0 >= 0 && q[2] == q[3]) ? "host" : "joiner" }
  match($0, /the menus. (object|frame) pool: [0-9]+ of [0-9]+ free on arriving at .*/) {
    v = ""; if (match($0, /VBlank [0-9]+/)) v = substr($0, RSTART + 7, RLENGTH - 7)
    if (post && postv == -1) postv = v; else if (post && v != postv) post = 0
    match($0, /the menus. (object|frame) pool: [0-9]+ of [0-9]+ free on arriving at .*/)
    s = substr($0, RSTART, RLENGTH); split(s, t, " "); n = t[5] + 0; k = t[3]; sub(/.* free on arriving at /, "", s)
    if (post) s = s " (after a race)"
    if (s ~ /^the ROOM/) s = s " as " role
    if (lc && v + 0 - lc <= 12 && v + 0 >= lc) next
    if ((k s in last) && n < last[k s]) { printf "%s pool, on arriving at %s: %d free, %d the visit before", k, s, n, last[k s]; exit }
    last[k s] = n }' "$LOG")
[ -n "$POOL_LEAK" ] && why="${why:+$why; }the menus' 2D pools leak ($POOL_LEAK)"
grep -q 'CGt2dScene::ConstructObject: the 2D scene .* has no free object left' "$LOG" && why="${why:+$why; }$(grep -m1 -o 'CGt2dScene::ConstructObject: the 2D scene .* has no free object left ([^)]*)' "$LOG")"
grep -q 'CGt2dFrame::ConstructChild: the frame .* has no free frame left' "$LOG" && why="${why:+$why; }$(grep -m1 -o 'CGt2dFrame::ConstructChild: the frame .* has no free frame left ([^)]*)' "$LOG")"
# EXPECT_CRASH=<grep pattern> (a check's own proof that it reaches a fault a fix removes: SCENARIO=soundguard with SG_OFF=1,
# SCENARIO=teamcrush with B3NATIVE_CRASH_STYLE_FIX=0 set it): PASS when the run crashed and its crash lines match the
# pattern, FAIL when it did not crash or crashed elsewhere
if [ -n "${EXPECT_CRASH:-}" ]; then
  if grep -q '^crash:' "$LOG" && grep '^crash: \|^fatal' "$LOG" | grep -q -- "$EXPECT_CRASH"; then
    echo "race_check: PASS the expected crash ($EXPECT_CRASH): $(grep -m1 '^crash: \(signal\|exception\)' "$LOG" | cut -c1-160) (log $LOG)"
    exit 0
  fi
  echo "race_check: FAIL expected a crash matching $EXPECT_CRASH: ${why:-the run did not crash} (log $LOG)"
  exit 1
fi
# nofallback1: a function with no native version (no fallback in this build, or STRICT=1) stopped the game
grep -q '^native_play: STOPPED:' "$LOG" && why="${why:+$why; }stopped: no native code for $(sed -n 's/^native_play: STOPPED: the game called \(.*\), which has no native code.*/\1/p' "$LOG" | head -1 | cut -c1-160)"
grep -q 'ended after .* virtual VBlanks\|VBlank limit' "$LOG" || why="${why:+$why; }no VBlank limit reached"
# vu0n (2026-11-10): VU0 fully native -- native_play's end-of-run line "native_play: vu0: N launches: G generated,
# I interpreted, U without a generated program; aot on|check|off, ...". Always: no launch without a generated program,
# no difference in B3_VU0_AOT=check; with STRICT=1 also: the line is there, and with aot on nothing was interpreted.
VU0=$(grep -m1 -o 'native_play: vu0: .*' "$LOG" | sed 's/^native_play: //')
if [ -n "$VU0" ]; then
  read -r V_N V_G V_I V_U <<< "$(echo "$VU0" | sed -E 's/^vu0: ([0-9]+) launches: ([0-9]+) generated, ([0-9]+) interpreted, ([0-9]+) without.*/\1 \2 \3 \4/')"
  V_D=$(echo "$VU0" | sed -nE 's/.* ([0-9]+) differences.*/\1/p')
  [ "${V_U:-x}" = 0 ] || why="${why:+$why; }vu0: ${V_U:-?} launches without a generated program"
  [ "${V_D:-0}" = 0 ] || why="${why:+$why; }vu0: $V_D differences between the generated programs and the interpreter"
  if [ "${STRICT:-0}" = 1 ] && echo "$VU0" | grep -q 'aot on' && [ "${V_I:-x}" != 0 ]; then why="${why:+$why; }vu0: ${V_I:-?} launches interpreted"; fi
  if [ "${STRICT:-0}" = 1 ] && [ "${V_N:-0}" = 0 ]; then why="${why:+$why; }vu0: no launch at all"; fi
elif [ "${STRICT:-0}" = 1 ]; then
  why="${why:+$why; }no vu0 line in the log (native_play: vu0: ...)"
fi
# logsched (1.6.0, the logical schedule): the spin guard -- guest code that ran 4 VBlanks' work (the bound, x the work
# scale) with no wait: a runaway poll, the clock moved as in a wait (src/native/platform_time.cpp spin_bound). Every
# such run is named in the log ("logsched: a run of ... at VBlank V (in FN)"); any one fails the run, but those listed in
# SPIN_KNOWN ("<scenario>:<VBlank>:<function> ...", empty: none known). (The longest real run with no wait, nfsdemo's
# CGtSoundVoiceManager::Update at VBlank 21357, is just over one VBlank: under the bound.)
# Listed (each tied to its VBlank and function: a move, or a second one, is still reported):
# - crashicons:22626:00130D50 -- retail's wait for the old preview movie to wind down: Crash Nav's location pages
#   (0x3AC170, 0x3AD3E0, 0x3AEC70) stop the old movie, then loop on 0x130D50 until the decoder is prepared (state 0x17),
#   with no wait -- on the PS2 the decoder's interrupt ends it in a few ms, here only the guard. Not harmless: bounded at
#   4 VBlanks of work, about 17 ms on the test PC, proportionally longer on a slower one; it comes on a location change
#   when the old movie has not stopped yet (timing: crashnav passes the same pages without it). Left as retail has it.
SPIN_KNOWN=${SPIN_KNOWN-crashicons:22626:00130D50}
SP_N=$(sed -n 's/^logsched: the logical schedule: \([0-9]*\) spin(s).*/\1/p' "$LOG" | tail -1)
if [ -n "$SP_N" ] && [ "$SP_N" != 0 ]; then
  SP_BAD=""
  while read -r v fn; do
    case " $SPIN_KNOWN " in *" $RC_SCEN:$v:$fn "*) ;; *) SP_BAD="${SP_BAD:+$SP_BAD, }VBlank $v in $fn" ;; esac
  done < <(sed -n 's/^logsched: a run of [0-9]* cost with no wait at VBlank \([0-9]*\) (in \([0-9A-F]*\)).*/\1 \2/p' "$LOG")
  SP_LISTED=$(grep -c '^logsched: a run of ' "$LOG")
  [ "$SP_LISTED" = "$SP_N" ] || SP_BAD="${SP_BAD:+$SP_BAD, }$SP_N spins, $SP_LISTED named"
  [ -z "$SP_BAD" ] || why="${why:+$why; }logsched: the spin guard fired outside the known ($SP_BAD)"
fi
# scenetracks: a scenario whose check depends on its track (WANT_ROUTES, set above) fails by name on another -- the menus'
# track follows the frame count, so a scenario can quietly reach another than its comments say
if [ -n "$WANT_ROUTES" ]; then
  RGOT=$(race_routes)
  [ "$RGOT" = "$WANT_ROUTES" ] || why="${why:+$why; }raced ${RGOT:-no race frame}, expected $WANT_ROUTES (${WANT_WHY:-the check} depends on it)"
fi
# a check's switch set without STRICT=1: native_play drops it ("<name> ignored (a check's switch: --strict runs only)"), so
# the run is not the one asked for -- a pinned track or crash stage, a key group, an AI driver gone without a word
if grep -q "ignored (a check's switch: --strict runs only)" "$LOG"; then
  why="${why:+$why; }a check's switch set without STRICT=1, dropped: $(grep -o 'native_play: [A-Z0-9_]* ignored (a check' "$LOG" | sed 's/native_play: //; s/ ignored.*//' | sort -u | tr '\n' ' ')"
fi
# readfix (R8): a scenario runs each race once -- never "the race again" (achievements.h's new attempt: player 1's race
# clock run, then started again; a lap's or a finish's clock never does), but ACH_RESTART (its RESTART: once, above);
# RACE_AGAIN_OK=1 for a scenario that does run a race again (a RETRY, an event's next race)
if [ "${ACH_RESTART:-0}" != 1 ] && [ "${RACE_AGAIN_OK:-0}" != 1 ] && grep -q 'achievements: the race again' "$LOG"; then
  why="${why:+$why; }\"the race again\" logged in a run whose races run once"
fi
grep -q 'moments: REBASE' "$LOG" && why="${why:+$why; }moments: REBASE (a re-recording run, not a check)"
# the shots' SHA-256 (the race shots first; compare runs of two builds with these)
for f in "$OUT"/shots/live_*_0.png; do
  [ -f "$f" ] && echo "race_check: shot $(basename "$f") $({ sha256sum "$f" 2>/dev/null || shasum -a 256 "$f"; } | cut -c1-64)"
done | sort -t_ -k2,2n
GOPT=""
if [ "${SCENARIO:-race}" = party ]; then   # party1: each button acted
  W=$B3NATIVE_GAME_OPTIONS
  if [ $(( W >> 7 & 3 )) != 0 ]; then grep -q 'party_modes: MOON JUMP: player 1.s car lifted' "$LOG" || why="${why:+$why; }MOON JUMP did not lift the car"; fi
  if [ $(( W >> 9 & 1 )) = 1 ]; then grep -q 'party_modes: CRASH ON DEMAND: player 1.s car crashed' "$LOG" || why="${why:+$why; }no crash on demand"; fi
  if [ $(( W >> 10 & 1 )) = 1 ]; then
    grep -q 'party_modes: AI DRIVER: player 1.s car driven by the AI' "$LOG" || why="${why:+$why; }the AI never took the car"
    if [ -n "${B3_RACEOPTS_TEST_FINISH:-}" ]; then
      grep -q 'party_modes: AI DRIVER: player 1.s car has finished: it stays the AI.s' "$LOG" || why="${why:+$why; }a finished car's AI DRIVER press not refused"
      ! grep -q 'party_modes: AI DRIVER: player 1.s car back to the player' "$LOG" || why="${why:+$why; }a car came back to the player"
    else
      grep -q 'party_modes: AI DRIVER: player 1.s car back to the player' "$LOG" || why="${why:+$why; }the car never came back"
    fi
  fi
  GOPT="; $(grep -m1 -o "native_play: party_modes: .*" "$LOG" | sed "s/^native_play: //")"
fi
if [ "${SCENARIO:-race}" = crashbreaker ] || [ "${SCENARIO:-race}" = mirror ]; then   # gameopts (game_options.h)
  want="MIRROR MODE"; [ "$SCENARIO" = crashbreaker ] && want="CRASHBREAKER IN EVERY MODE"
  [ "${CB_PLAIN:-0}" = 1 ] || grep -q "native_play: VBlank [0-9]*: game_options: $want\( (\(traffic\|Full\), after [0-9] vehicles*)\)*\( + PARTY MODES ([^)]*)\)*\( + CRASHBREAKER TIERS\)* (records kept apart)" "$LOG" || why="${why:+$why; }the race did not take $want"
  FIRED=$(grep -c 'game_options: Crashbreaker fired outside Crash mode' "$LOG")
  ARMED=$(grep -c 'game_options: Crashbreaker armed outside Crash mode' "$LOG")
  if [ "$SCENARIO" = crashbreaker ] && [ "${CB_PLAIN:-0}" = 1 ]; then
    [ "$FIRED$ARMED" = 00 ] || why="${why:+$why; }a Crashbreaker without its option"
  elif [ "$SCENARIO" = crashbreaker ]; then
    [ "$FIRED" -ge 1 ] || why="${why:+$why; }no Crashbreaker fired (armed: $ARMED)"
    GOPT="; Crashbreaker armed $ARMED, fired $FIRED"
    if [ "${CB_TIERS:-0}" = 1 ]; then   # trafficboom: each fired Crashbreaker's tier, its records apart
      TIERS=$(grep -c 'traffic_explosions: CRASHBREAKER TIERS: [0-9]* vehicles* in the crash' "$LOG")
      [ "$TIERS" = "$FIRED" ] || why="${why:+$why; }CRASHBREAKER TIERS judged $TIERS of $FIRED Crashbreakers"
      grep -q 'records word [0-9A-Fa-f]* (options[a-z0-9-]*-crashbreaker-tiers' "$LOG" || why="${why:+$why; }CRASHBREAKER TIERS' records not kept apart"
      GOPT="$GOPT; tiers: $(grep -o 'CRASHBREAKER TIERS: [0-9]* vehicles* in the crash: the [a-z]*' "$LOG" | sed 's/CRASHBREAKER TIERS: //; s/ in the crash: the /: /' | paste -sd, -)"
    fi
  else
    [ "$FIRED$ARMED" = 00 ] || why="${why:+$why; }a Crashbreaker without its option"
    GOPT="; MIRROR MODE latched ($(grep -m1 -o 'VBlank [0-9]*: game_options: MIRROR MODE' "$LOG"))"
    if [ "${MIRROR_INI:-0}" = 1 ]; then   # gameoptsfix: from the settings file; a PARTY MODES row there must act too
      GOPT="$GOPT, from the settings file"
      case "${MIRROR_INI_ROWS:-}" in *party_kamikaze_traffic*true*)
        grep -q 'game_options: MIRROR MODE + PARTY MODES ([^)]*KAMIKAZE' "$LOG" || why="${why:+$why; }the race did not latch KAMIKAZE TRAFFIC"
        KC=$(grep -o 'kamikaze traffic calls [0-9]*' "$LOG" | tail -1 | awk '{print $4}')
        [ "${KC:-0}" -gt 0 ] || why="${why:+$why; }KAMIKAZE TRAFFIC never acted (calls ${KC:-none})"
        GOPT="$GOPT; KAMIKAZE TRAFFIC calls $KC" ;;
      esac
    fi
  fi
fi
if [ "$WTT" = 1 ]; then   # wttraffic (above)
  grep -q "World Tour: this event's traffic Extreme, traffic check Extreme" "$LOG" || why="${why:+$why; }the event did not take its traffic / traffic check"
  grep -q 'traffic_check: TRAFFIC CHECKING in this race: Extreme (World Tour: its records and progress count)' "$LOG" || why="${why:+$why; }no World Tour traffic check"
  NV=$(grep -oE 'shot poll (10700|11500) .* race, route .*, [0-9]+ vehicles' "$LOG" | grep -oE '[0-9]+ vehicles' | awk '{print $1}' | sort -n | tail -1)
  [ "${NV:-0}" -gt 20 ] || why="${why:+$why; }the race's traffic not Extreme (${NV:-no} vehicles in a race shot)"
  grep -q 'records word [0-9A-Fa-f]* (options' "$LOG" && why="${why:+$why; }records kept apart"
  grep -qE 'not written|left as they were' "$LOG" && why="${why:+$why; }records or the profile's counts skipped"
  grep -q '\[save\] profile 1 saved' "$LOG" || why="${why:+$why; }the profile not saved after the event"
  GOPT="${GOPT:-}; TRAFFIC / TRAFFIC CHECK IN WORLD TOUR: Extreme / Extreme, ${NV:-?} vehicles, records and progress counted"
fi
if [ "$WTN" = 1 ]; then   # nightout (wtnight above): the event's night / rain taken and drawn
  grep -q "time of day: a World Tour event $WTN_NAME (NIGHT [A-Za-z]*, RAIN [A-Za-z]*)" "$LOG" || why="${why:+$why; }the event did not choose $WTN_NAME"
  grep -q "time of day: the race takes $WTN_NAME" "$LOG" || why="${why:+$why; }the race did not take $WTN_NAME"
  case "${WT_COND:-nightrain}" in night|nightrain) grep -q '\[b3night\] street lights' "$LOG" || why="${why:+$why; }no night drawn" ;; esac
  # lightsbake: the night drawn with the port's night lights (the built-in ones, or a folder's: the log names the layer)
  case "${WT_COND:-nightrain}" in night|nightrain) grep -q '\[b3night\] lights file ' "$LOG" || why="${why:+$why; }no lights file read (the port's night lights missing)" ;; esac
  case "${WT_COND:-nightrain}" in rain|nightrain) grep -q '\[b3rain\] dry draws' "$LOG" || why="${why:+$why; }no rain drawn" ;; esac
  GOPT="${GOPT:-}; World Tour event: $WTN_NAME"
fi
if [ "$CR" = 1 ] || [ "$WTR" = 1 ]; then   # customrivals (above)
  CRW=$([ "$WTR" = 1 ] && echo "World Tour" || echo "SINGLE EVENT")
  CRS=$(grep -m1 -o "extra_cars: RIVALS USE CUSTOM CARS ($CRW): [0-9]* of [0-9]* rivals custom" "$LOG")
  CRN=$(echo "$CRS" | sed -n 's/.*: \([0-9]*\) of \([0-9]*\) rivals custom/\1/p')
  [ "${CRN:-0}" -ge 1 ] || why="${why:+$why; }no custom rival drawn (${CRS:-no draw logged})"
  if [ "${CR_EVERY:-0}" = 1 ]; then
    echo "$CRS" | grep -qE ': ([0-9]*) of \1 rivals custom' || why="${why:+$why; }CR_EVERY: not every rival custom ($CRS)"
  fi
  # each custom rival in a slot of its donor's class (the log: "rival n (class c, ...): XCUS/CARk, <CLS>/CARm.BGV")
  while read -r c src; do
    case "${src%%/*}" in COMP) d=0 ;; MSCL) d=1 ;; CUPE) d=2 ;; SPRT) d=3 ;; SUPR) d=4 ;; HEVY) d=6 ;; *) d=x ;; esac
    [ "$d" = "$c" ] || why="${why:+$why; }a custom rival of $src in a class $c slot"
  done < <(grep -o 'RIVALS USE CUSTOM CARS: rival [0-9]* (class [0-9]*, [^)]*): XCUS/CAR[0-9]*, [A-Z]*/CAR[0-9]*' "$LOG" | sed 's/.*(class \([0-9]*\),.*: XCUS\/CAR[0-9]*, \(.*\)/\1 \2/')
  for x in $(grep -o 'RIVALS USE CUSTOM CARS: rival [0-9]* ([^)]*): XCUS/CAR[0-9]*' "$LOG" | grep -o 'XCUS/CAR[0-9]*$' | sort -u); do
    grep -qE "extra_cars: (World Tour: )?car [1-9] of the race: $x," "$LOG" || why="${why:+$why; }$x drawn but not one of the race's cars"
  done
  grep -qE 'records word [0-9A-Fa-f]* \(options[-a-z0-9]*-custom-rivals' "$LOG" || why="${why:+$why; }the records word without -custom-rivals"
  GOPT="${GOPT:-}; RIVALS USE CUSTOM CARS ($CRW): $CRN custom rival(s), each in its donor's class, records apart"
fi
if [ "$WTX" = 1 ] && [ "$WTR" = 0 ]; then   # wtextra (above)
  grep -q 'extra_cars: the vehicle list: [0-9]* entries (the disc.s [0-9]* and [0-9]* extra: XCUS/CAR1' "$LOG" || why="${why:+$why; }World Tour's SELECT CAR did not join the class's extra car"
  grep -q 'extra_cars: World Tour: car 0 of the race: XCUS/CAR1' "$LOG" || why="${why:+$why; }the race did not take the extra car"
  grep -q 'records word [0-9a-f]* (options-extracars)' "$LOG" || why="${why:+$why; }its records not kept apart (options-extracars)"
  grep -q "extra_cars: an extra car's race: no records kept" "$LOG" || why="${why:+$why; }the game's records not left alone"
  grep -q "extra_cars: World Tour: an extra car's event counts for the profile" "$LOG" || why="${why:+$why; }the event did not count for the profile"
  grep -q '\[save\] profile 1 saved' "$LOG" || why="${why:+$why; }the profile not saved after the event"
  if ! python3 -I - "$OUT/card" <<'PY'
import os, struct, sys
ids = [struct.pack(o, 0xd3da702d78eb4000) for o in ('<Q', '>Q')] + [b'XCUS', b'xcus']   # XCUS/CAR1's GtID
# (the saves root's records/: an extra car's race kept apart there by design, records.h options_folder "-extracars" /
# "-custom-rivals" -- those files only; any other record with the car in it is caught)
top = os.path.join(sys.argv[1], 'records')
def apart(d, f):
    rel = os.path.relpath(os.path.join(d, f), top)
    return not rel.startswith('..') and any(k in part for part in rel.split(os.sep) for k in ('-extracars', '-custom-rivals'))
bad = [os.path.join(d, f) for d, _, fs in os.walk(sys.argv[1]) for f in fs
       if not apart(d, f) and any(p in open(os.path.join(d, f), 'rb').read() for p in ids)]
print("\n".join(bad))
sys.exit(1 if bad else 0)
PY
  then why="${why:+$why; }the extra car's id is on the card"; fi
  GOPT="${GOPT:-}; EXTRA CARS IN WORLD TOUR: XCUS/CAR1 raced in a Compact event, records apart, the event counted, the card clean"
  if [ "${WTX_JUNCTION:-0}" = 1 ]; then
    grep -q 'movie tracks.Waterfr3.m2v' "$LOG" || why="${why:+$why; }Waterfront not reached"
    [ "$(grep -c 'loading screen up (kind 2)' "$LOG")" -ge 2 ] || why="${why:+$why; }the Crash junction not loaded"
    [ "$(grep -c "extra_cars: an extra car's race: records kept apart" "$LOG")" = 1 ] || why="${why:+$why; }the Crash junction taken as an extra car's race"
    [ "$(grep -c 'extra_cars: World Tour: car 0 of the race' "$LOG")" = 1 ] || why="${why:+$why; }the extra car joined the Crash junction"
    GOPT="$GOPT; then Waterfront's Crash junction as the game's (its own car)"
  fi
fi
RUMB=""
if [ "${RUMBLE:-0}" = 1 ]; then   # rumble1: acknowledging from the start, the requests counted at the end
  grep -q 'native_play: VBlank [0-9]*: rumble on' "$LOG" || why="${why:+$why; }rumble not on"
  RL=$(grep -m1 -o 'native_play: rumble: [0-9]* actuator requests acknowledged, [0-9]* found the channel busy' "$LOG")
  [ -n "$RL" ] || why="${why:+$why; }no rumble line at the end"
  PEAK=$(grep -o 'platform: rumble: VBlank [0-9]* cycles [0-9]* port [12] small [01] large [0-9]*' "$LOG" | awk '{s[$8] += $10; if ($12 > l[$8]) l[$8] = $12} END {for (p in l) printf "%sport %s large peak %d, small on in %d requests", (n++ ? "; " : ""), p, l[p], s[p]}')
  RUMB="; rumble: ${RL#native_play: rumble: }${PEAK:+ ($PEAK)}"
fi
if [ -n "$FE" ]; then   # fe1: the front-end tours' verdict (no race needed)
  if [ "$FE" = nfsdemo ]; then   # nfsrow: the page without the demo's row; its first row is the Compact series video
    grep -q 'pc_menu: EXTRAS: 8 rows, PLAY NFS:UNDERGROUND 2 DEMO not among them' "$LOG" || why="${why:+$why; }EXTRAS still has the demo's row"
    grep -qi 'movie ovid\\complock.m2v' "$LOG" || why="${why:+$why; }the first row did not play the Compact series video"
    grep -q 'platform: LoadExecPS2' "$LOG" && why="${why:+$why; }the game handed over to another program"
  fi
  why=${why//vu0: no launch at all/}; why=${why#; }; why=${why%; }   # (a front-end tour may launch no VU0 program)
  IFS=, read -r -a FS <<< "$FE_SHOTS"
  for q in "${FS[@]}"; do [ -f "$OUT/shots/live_${q}_0.png" ] || why="${why:+$why; }no shot $q"; done
  TL=$(grep -m1 -o ' [0-9]* track loads' "$LOG" | tr -dc 0-9)
  RACE=$(grep -cE 'b3live\] shot poll [0-9]+ .* race, (split screen, )?route .*[1-9][0-9]* vehicles' "$LOG")
  SPLIT=$(grep -c 'b3live\] shot poll [0-9]* .* race, split screen, route' "$LOG")
  case $FE in
  padreopen)   # issue #16: TRIGGER RUMBLE on, then off, each at once
    grep -q "\[b3pad\] TRIGGER RUMBLE: SDL's RawInput controller path (the trigger motors of Xbox pads); controllers opened again" "$LOG" ||
      why="${why:+$why; }TRIGGER RUMBLE On did not open the controllers again"
    grep -q "\[b3pad\] TRIGGER RUMBLE: SDL's default controller path; controllers opened again" "$LOG" ||
      why="${why:+$why; }TRIGGER RUMBLE Off did not open the controllers again"
    grep -q 'joystick drivers were still held' "$LOG" && why="${why:+$why; }SDL's joystick drivers did not restart"
    grep -q 'PC SETTINGS: settings for the next start changed' "$LOG" && why="${why:+$why; }a next-start question for TRIGGER RUMBLE" ;;
  teamcrush)   # issue #28: player 2's Crashbreaker pop-up taken down in its own scene, no crash
    grep -q 'a second controller (port 2)' "$LOG" || why="${why:+$why; }no second controller"
    [ "$SPLIT" -ge 1 ] || why="${why:+$why; }no split-screen shot"
    TCF=$(grep -c "crash_style_fix: player 2's CRASHBREAKER pop-up taken down" "$LOG")
    [ "$TCF" -ge 1 ] || why="${why:+$why; }player 2's Crashbreaker pop-up never taken down (no crash_style_fix line)"
    EATX="; player 2's pop-up taken down $TCF time(s)" ;;
  multiplayer)
    grep -q 'a second controller (port 2)' "$LOG" || why="${why:+$why; }no second controller"
    [ "${TL:-0}" = 1 ] || why="${why:+$why; }track loads ${TL:-0}, not 1"
    [ "$SPLIT" -ge 2 ] || why="${why:+$why; }split-screen race shots $SPLIT, not 2 or more"
    if [ "${MP_RESULTS:-0}" = 1 ]; then   # gh40
      for w in "the player's" "player 2's"; do
        grep -q "race_options: TEST: $w lap [0-9]* completed by the test (laps [0-9]*, finish state 1)" "$LOG" || why="${why:+$why; }$w race not finished"
      done
      grep -q 'results_name_fix: the results. car name of player [12] read as retail' "$LOG" || why="${why:+$why; }the results' car name not read as retail"
      grep -q 'outside RAM' "$LOG" && why="${why:+$why; }a guest read outside RAM"
      EATX="; both players finished, RACE RESULTS shown (the car name read as retail)"
    fi ;;
  trafficseries)   # trafficseries: SELECT CAR on TRAFFIC, a traffic vehicle's race with its records kept apart
    if [ "${SG_NOCACHE:-0}" = 1 ]; then   # readfix (R11): sg-a's model with its donor's sound cannot be written: its donor races
    [ "${TL:-0}" -ge 1 ] || why="${why:+$why; }no track load (the race's load waited for ever on the car's file)"
    [ "$RACE" -ge 1 ] || why="${why:+$why; }no race shot"
    grep -q "extra_cars: sg-a/car.ini: its model with SUPRCAR10's engine sound cannot be written" "$LOG" || why="${why:+$why; }the cache's refusal not logged"
    grep -q 'extra_cars: XCUS/CAR1 (sg-a/car.ini) cannot be driven now (its model file, above): car 0 of the race is its donor SUPRCAR10' "$LOG" ||
      why="${why:+$why; }sg-a not sent to its donor"
    EATX="; sg-a not driveable now (no cache): $(grep -m1 -o 'car 0 of the race is its donor [A-Z0-9]*' "$LOG")"
    elif [ "${CUSTOM:-0}" = 1 ]; then   # customseries: SELECT CAR on CUSTOM, an extra car's race (records apart, the donor's tuning)
    [ "${TL:-0}" -ge 1 ] || why="${why:+$why; }no track load"
    [ "$RACE" -ge 1 ] || why="${why:+$why; }no race shot"
    grep -Eq 'extra_cars: SELECT CAR shows (CUSTOM|BETA)' "$LOG" || why="${why:+$why; }SELECT CAR never on CUSTOM"
    grep -q 'extra_cars: an extra car.s race: records kept apart' "$LOG" || why="${why:+$why; }no extra car's race"
    grep -Eq 'extra_cars: ../Export/ValueDB/VehiclePhysics/X(CUS|BET)CAR[0-9]*.cfg registers as' "$LOG" || why="${why:+$why; }its tuning not its donor's"
    # extrarivals: the rivals of the donor's class (1.4.0: always Compacts), the race counted for the profile, the profile
    # saved, and the card without the car's GtID (either byte order) or its "XCUS" / "XBET" name
    RV=$(grep -m1 -Eo 'the rivals of an extra car: race cars of class [0-9]+ \([A-Z]+/CAR[0-9]+, donor [A-Z]+' "$LOG")
    DC=$(echo "$RV" | grep -Eo 'donor [A-Z]{4}' | cut -c7-); RC=$(echo "$RV" | grep -Eo 'class [0-9]+' | cut -c7-)
    WANT=$(echo "COMP MSCL CUPE SPRT SUPR HSPC HEVY" | tr ' ' '\n' | grep -nx "${DC:-none}" | cut -d: -f1)
    [ -n "$RV" ] && [ -n "$WANT" ] && [ "$RC" = $((WANT - 1)) ] || why="${why:+$why; }the rivals not of the donor's class (${RV:-no rivals line})"
    grep -q "extra_cars: SINGLE EVENT: an extra car's race counts for the profile" "$LOG" || why="${why:+$why; }the race did not count for the profile"
    grep -q '\[save\] profile 1 saved' "$LOG" || why="${why:+$why; }the profile not saved after the race"
    XID=$(grep -m1 -Eo "an extra car's race: records kept apart \(car [0-9a-f]+" "$LOG" | grep -Eo '[0-9a-f]+$')
    if [ -n "$XID" ] && ! python3 -I - "$OUT/card" "$XID" <<'PY'
import os, struct, sys
x = int(sys.argv[2], 16)
ids = [struct.pack(o, x) for o in ('<Q', '>Q')] + [b'XCUS', b'xcus', b'XBET', b'xbet']
# (the saves root's records/: an extra car's race kept apart there by design, records.h options_folder "-extracars" /
# "-custom-rivals" -- those files only; any other record with the car in it is caught)
top = os.path.join(sys.argv[1], 'records')
def apart(d, f):
    rel = os.path.relpath(os.path.join(d, f), top)
    return not rel.startswith('..') and any(k in part for part in rel.split(os.sep) for k in ('-extracars', '-custom-rivals'))
bad = [os.path.join(d, f) for d, _, fs in os.walk(sys.argv[1]) for f in fs
       if not apart(d, f) and any(p in open(os.path.join(d, f), 'rb').read() for p in ids)]
print("\n".join(bad))
sys.exit(1 if bad else 0)
PY
    then why="${why:+$why; }the extra car's id is on the card"; fi
    EATX="; $(grep -Eo 'SELECT CAR shows (CUSTOM|BETA), car [0-9]* \([^)]*\)' "$LOG" | tail -1), $(grep -m1 -Eo 'car 0 of the race: X(CUS|BET)/CAR[0-9]*, [^ ]*' "$LOG"); rivals of class ${RC:-?} (donor ${DC:-?}), counted, card clean"
    if [ "${CUSTOM_IN_SERIES:-0}" = 1 ]; then   # custcars: the layout, SELECT CAR on a CUSTOM car in a class's series
      grep -q 'extra_cars: CUSTOM CARS IN THEIR SERIES (the last class' "$LOG" || why="${why:+$why; }no CUSTOM CARS IN THEIR SERIES layout"
      grep -q 'extra_cars: SELECT CAR shows CUSTOM car in class' "$LOG" || why="${why:+$why; }SELECT CAR never on a CUSTOM car in a class's series"
      if [ -n "${CIS_OPENS:-}" ]; then
        grep -q "SELECT CAR opens on series ${CIS_OPENS%,*}, row ${CIS_OPENS#*,} (an extra car remembered)" "$LOG" ||
          why="${why:+$why; }SELECT CAR did not open on series ${CIS_OPENS%,*}, row ${CIS_OPENS#*,}"
      fi
      EATX="$EATX; $(grep -m1 -o 'CUSTOM CARS IN THEIR SERIES (the last class [0-9]*):.*' "$LOG"); $(grep -m1 -o 'SELECT CAR opens on series [0-9]*, row [0-9-]*[^)]*)*' "$LOG"); $(grep -o 'SELECT CAR shows CUSTOM car in [^,]*, car [0-9]* ([^)]*)' "$LOG" | tail -1)"
    fi
    if [ "$SG" = 1 ]; then   # soundguard: the player's car's engine models (swapped or repaired), a rival's low model repaired
      SGH=$(grep -c 'sound_guard: car XCUSCAR[0-9]*: engine wave .* not in its high bank' "$LOG")
      SGL=$(grep -c 'sound_guard: car SUPRCAR[0-9]*: engine wave .* not in its low bank' "$LOG")
      SGV=$(grep -c 'sound_guard: a .* voice started with no wave' "$LOG")
      SGS=$(grep -c "extra_cars: sg-a/car.ini: SUPRCAR10's engine sound models in place of its own" "$LOG")   # (also on sg-b's way)
      if [ "${SG_CAR:-1}" = 1 ]; then
        [ "$SGS" -ge 1 ] || why="${why:+$why; }sg-a not given its donor's engine sound models"
        [ "$SGH" = 0 ] || why="${why:+$why; }sg-a's high model still repaired by the guard ($SGH waves)"
      else
        ! grep -q "extra_cars: sg-b/car.ini: SUPRCAR10's engine sound models in place" "$LOG" || why="${why:+$why; }sg-b's own models swapped though it has banks"
        [ "$SGH" -ge 1 ] || why="${why:+$why; }sg-b's high model not repaired (no sound_guard line for its car)"
      fi
      [ "$SGL" -ge 1 ] || why="${why:+$why; }no rival's low model repaired (no sound_guard line for a SUPR car)"
      EATX="$EATX; carsound: donor's models in place $SGS, sound_guard $SGH high / $SGL low waves replaced, $SGV voices without a wave"
    fi
    else
    [ "${TL:-0}" -ge 1 ] || why="${why:+$why; }no track load"
    [ "$RACE" -ge 1 ] || why="${why:+$why; }no race shot"
    grep -q 'traffic_cars: SELECT CAR shows TRAFFIC' "$LOG" || why="${why:+$why; }SELECT CAR never on TRAFFIC"
    grep -q 'traffic_cars: a traffic vehicle.s race: records kept apart' "$LOG" || why="${why:+$why; }no traffic vehicle's race"
    EATX="; $(grep -o 'SELECT CAR shows TRAFFIC[A-Z ]*, car [0-9]* ([A-Z0-9]*)' "$LOG" | tail -1), $(grep -m1 -o 'car 0 of the race: [A-Z0-9]* ([A-Z0-9]*.s' "$LOG")"
    fi ;;
  heavyseries)   # heavyseries: the series offered, SELECT CAR on it, a heavyweight race with its records kept apart
    [ "${TL:-0}" -ge 1 ] || why="${why:+$why; }no track load"
    [ "$RACE" -ge 1 ] || why="${why:+$why; }no race shot"
    grep -q 'heavy_series: SELECT CAR (mode [0-2]): HEAVYWEIGHTS offered' "$LOG" || why="${why:+$why; }the series not offered"
    grep -q 'heavy_series: SELECT CAR shows HEAVYWEIGHTS' "$LOG" || why="${why:+$why; }SELECT CAR never on HEAVYWEIGHTS"
    grep -q 'heavy_series: a heavyweight race: records kept apart' "$LOG" || why="${why:+$why; }no heavyweight race"
    EATX="; $(grep -m1 -o 'HEAVYWEIGHTS offered ([0-9]* of [0-9]* unlocked[^)]*)' "$LOG"), $(grep -m1 -o 'a heavyweight race: records kept apart (car [0-9a-f]*, mode [0-9]*, [0-9]* AI cars)' "$LOG")" ;;
  partycrash|carselect|trackroom|crashnav|crashresults)   # (the garage showroom's backdrop counts as a load too)
    [ "${TL:-0}" -ge 1 ] || why="${why:+$why; }no track load"
    [ "$RACE" -ge 1 ] || why="${why:+$why; }no race shot" ;;
  paintsel)   # paintsel / paint2: the panel opened, the layers chosen and saved at Back (the reset variant: Square, FACTORY)
    [ "${TL:-0}" -ge 1 ] || why="${why:+$why; }no track load"
    if [ "${PAINTSEL_P2:-0}" = 1 ]; then
    [ "$SPLIT" -ge 1 ] || why="${why:+$why; }no split-screen race shot"
    grep -q 'native_play: VBlank [0-9]*: SELECT CAR takes input (player 2.s)' "$LOG" || why="${why:+$why; }player 2's SELECT CAR not seen"
    grep -q '\[b3settings\] car paint panel opened (player 2)' "$LOG" || why="${why:+$why; }player 2's panel did not open"
    grep -q '\[b3settings\] car paint panel closed (Back; player 2, [1-9][0-9]* edits): CAR PAINT Game, P2 CAR PAINT Custom, FINISH 0, saved' "$LOG" ||
      why="${why:+$why; }player 2's panel not closed by Back with P2 CAR PAINT Custom, saved"
    grep -q '^p2_car_paint = 1' "$OUT/pc_settings.ini" || why="${why:+$why; }the ini lacks player 2's custom paint"
    grep -q '^p2_wheel_paint = 1' "$OUT/pc_settings.ini" || why="${why:+$why; }the ini lacks player 2's wheel colour"
    grep -q "shot poll 14600: PAINT prompt drawn (player 2" "$LOG" || why="${why:+$why; }no PAINT prompt at 14600"
    grep -q "shot poll 16300: car paint panel drawn" "$LOG" || why="${why:+$why; }no panel at 16300"
    EATX="; player 2's car paint panel: opened, Pink and red wheels saved"
    else
    [ "$RACE" -ge 1 ] || why="${why:+$why; }no race shot"
    grep -q 'native_play: VBlank [0-9]*: SELECT CAR takes input (player 1.s)' "$LOG" || why="${why:+$why; }SELECT CAR not seen taking input"
    grep -q '\[b3pad\] car paint panel: a press (key (script)) on SELECT CAR' "$LOG" || why="${why:+$why; }no CAR PAINT PANEL press"
    grep -q '\[b3settings\] car paint panel opened (player 1)' "$LOG" || why="${why:+$why; }the panel did not open"
    grep -q '\[b3settings\] car paint panel: colour picker opened (player 1, layer 0)' "$LOG" || why="${why:+$why; }the picker did not open"
    grep -q '\[b3settings\] car paint panel: colour picker kept (player 1, layer 0' "$LOG" || why="${why:+$why; }the picker's colour not kept"
    grep -q '\[b3settings\] car paint panel closed (Back; player 1, [1-9][0-9]* edits): CAR PAINT Custom, P2 CAR PAINT Game, FINISH 0, saved' "$LOG" ||
      why="${why:+$why; }the panel not closed by Back with CAR PAINT Custom, saved"
    for k in decal_paint wheel_paint flame_paint; do
      if [ "${PAINTSEL_RESET:-0}" = 1 ]; then grep -q "^$k = 1" "$OUT/pc_settings.ini" && why="${why:+$why; }$k still custom after FACTORY COLOURS"
      else grep -q "^$k = 1" "$OUT/pc_settings.ini" || why="${why:+$why; }the ini lacks $k = 1"; fi
    done
    grep -q '^decal_red = 255' "$OUT/pc_settings.ini" && grep -q '^decal_green = 210' "$OUT/pc_settings.ini" || why="${why:+$why; }the decals not Yellow"
    grep -q "shot poll 15056: PAINT prompt drawn (player 1" "$LOG" || why="${why:+$why; }no PAINT prompt at 15056"
    if [ "${PAINTSEL_RESET:-0}" = 1 ]; then
      grep -q '\[b3settings\] SELECT CAR: the game.s colour changed (player 1): CAR PAINT back to Game (saved' "$LOG" ||
        why="${why:+$why; }CAR PAINT not set back to Game (and saved)"
      grep -q '\[b3settings\] car paint panel: factory colours (player 1)' "$LOG" || why="${why:+$why; }FACTORY COLOURS not chosen"
      grep -q '^car_paint = 1' "$OUT/pc_settings.ini" && why="${why:+$why; }the body still custom"
      EATX="; car paint panel: every layer, then Square (body Game) and FACTORY COLOURS (all Game)"
    else
      grep -q "shot poll 12456: car paint panel drawn" "$LOG" || why="${why:+$why; }no picker at 12456"
      EATX="; car paint panel: body Blue (picker), decals Yellow, wheels Red, boost glow Green, saved"
    fi
    fi ;;
  garagecam)   # garagecam1: the view taken by the stick (not before it) and by a drag, the spin back after each, no press
    [ "${TL:-0}" -ge 1 ] || why="${why:+$why; }no track load"
    [ "$RACE" -ge 1 ] || why="${why:+$why; }no race shot"
    GT=$(grep -m1 -o 'garagecam\] poll [0-9]*: the view taken (right stick)' "$LOG" | awk '{print $3}' | tr -dc 0-9)
    [ -n "$GT" ] || why="${why:+$why; }the right stick did not take the view"
    [ -n "$GT" ] && [ "$GT" -lt 10500 ] && why="${why:+$why; }the view taken at poll $GT, before the stick (VBlank 21100)"
    [ "${GARAGECAM_MOUSE:-1}" = 1 ] && ! grep -q 'garagecam\] poll [0-9]*: the view taken (mouse)' "$LOG" && why="${why:+$why; }the mouse drag did not take the view"
    GR=$(grep -c 'garagecam\] poll [0-9]*: the stick at rest .* the game.s spin resumes' "$LOG")
    [ "$GR" -ge 2 ] || why="${why:+$why; }the spin resumed $GR times, not 2 or more"
    grep -q 'menu mouse press' "$LOG" && why="${why:+$why; }the drag pressed a button"
    # the share of pixels two shots differ in (held: rounding only, under 1 %; turning: most of the car and the room)
    pxdiff() {
      python3 -I - "$OUT/shots/live_$1_0.png" "$OUT/shots/live_$2_0.png" <<'PY'
import struct, sys, zlib
def png(p):
    b = open(p, 'rb').read(); i = 8; idat = b''
    while i < len(b):
        n = struct.unpack('>I', b[i:i + 4])[0]; t = b[i + 4:i + 8]; d = b[i + 8:i + 8 + n]
        if t == b'IHDR': w, h, _, ct = struct.unpack('>IIBB', d[:10])
        if t == b'IDAT': idat += d
        i += 12 + n
    raw = zlib.decompress(idat); bpp = {2: 3, 6: 4}[ct]; st = w * bpp; out = []; prev = bytearray(st); q = 0
    for _ in range(h):
        f = raw[q]; ln = bytearray(raw[q + 1:q + 1 + st]); q += 1 + st
        for x in range(st):
            a = ln[x - bpp] if x >= bpp else 0; c = prev[x - bpp] if x >= bpp else 0; u = prev[x]
            if f == 1: ln[x] = (ln[x] + a) & 255
            elif f == 2: ln[x] = (ln[x] + u) & 255
            elif f == 3: ln[x] = (ln[x] + (a + u) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(u - c), abs(a - c), abs(a + u - 2 * c)
                ln[x] = (ln[x] + (a if pa <= pb and pa <= pc else u if pb <= pc else c)) & 255
        out.append(bytes(ln[k] for k in range(st) if k % bpp < 3)); prev = ln
    return out
try:
    A, B = png(sys.argv[1]), png(sys.argv[2])
    n = sum(1 for ra, rb in zip(A, B) for k in range(0, len(ra), 3) if ra[k:k + 3] != rb[k:k + 3])
    print(int(1000 * n / (len(A) * len(A[0]) // 3)))
except Exception:
    print(-1)
PY
    }
    D_HELD=$(pxdiff 10690 10700); D_BACK=$(pxdiff 10740 10780); D_SPIN=$(pxdiff 10560 10600)
    { [ "$D_HELD" -ge 0 ] && [ "$D_HELD" -lt 10 ]; } || why="${why:+$why; }the view moved at rest within the second (10690 / 10700: ${D_HELD} per mille differ)"
    [ "$D_BACK" -ge 100 ] || why="${why:+$why; }the spin did not resume (10740 / 10780: ${D_BACK} per mille differ)"
    [ "$D_SPIN" -ge 100 ] || why="${why:+$why; }no spin before the stick (10560 / 10600: ${D_SPIN} per mille differ)"
    EATX="; the view taken at poll $GT, the spin resumed $GR times; shots differ (per mille): spinning $D_SPIN, held $D_HELD, resumed $D_BACK" ;;
  racetime)   # todrace: held back (1.3.x): no label, the presses ignored, the races by day; the row (B3_RACE_TIME_ROW=1):
    # Night on SELECT OPTIONS, the race at night, the main menu's reset, the next race by day -- no label either way
    [ "${TL:-0}" -ge 2 ] || why="${why:+$why; }track loads ${TL:-0}, not 2"
    RTT=$(race_routes)
    [ "$NIGHTROUTES" = 1 ] || printf '%s' "$RTT" | grep -q 'US/C2_V2.*US/C2_V1' || why="${why:+$why; }racetime: raced ${RTT:-no track logged}, expected US/C2_V2 then US/C2_V1"
    if [ "$NIGHTROUTES" = 1 ]; then   # (nightroutes: the lights file on both loads, the second race at night; its own verdict)
      # (its two races first, by name: racetime's US/C2_V2 then US/C2_V1)
      NRT=$(race_routes)
      printf '%s' "$NRT" | grep -q 'US/C2_V2.*US/C2_V1' || why="${why:+$why; }nightroutes: raced ${NRT:-no track logged}, expected US/C2_V2 then US/C2_V1"
      # (the file on each load; since lightsbake the generated lights' count is said on the first layer that turns them off,
      #  the built-in one, so "generated off" is checked on any layer of the load)
      LF=$(grep -c '\[b3night\] lights file .*nightlights/US/C2.lights: [0-9]* added' "$LOG")
      [ "$LF" -ge 2 ] || why="${why:+$why; }the lights file read $LF times, not 2"
      GO=$(grep -c '\[b3night\] lights file .*: [0-9]* added, .* generated lights off' "$LOG")
      [ "$GO" -ge 2 ] || why="${why:+$why; }generated lights off on $GO loads, not 2"
      grep -q '\[b3night\] lamp heads Chgo_TunLght: [1-9]' "$LOG" || why="${why:+$why; }no lamp heads on Chgo_TunLght"
      grep -q "shot poll 18300: drawn at night" "$LOG" || why="${why:+$why; }the second race's shot 18300 not at night"
      [ -z "$why" ] && { echo "race_check: PASS nightroutes: two night routes with a lights file ($LF reads), no crash"; exit 0; }
      echo "race_check: FAIL nightroutes: $why"; exit 1
    fi
    [ "$RACE" -ge 4 ] || why="${why:+$why; }race shots $RACE, not 4"
    TP=$(grep -c '\[b3pad\] time of day: a press' "$LOG")
    [ "$TP" = 0 ] || why="${why:+$why; }$TP time of day presses taken, not 0"
    TL_N=$(grep -c 'time of day label drawn' "$LOG")
    [ "$TL_N" = 0 ] || why="${why:+$why; }$TL_N time of day labels drawn, not 0"
    TSEQ=$(grep -o 'native_play: VBlank [0-9]*: time of day: .*' "$LOG" | sed 's/^native_play: VBlank [0-9]*: time of day: //' |
           tr '\n' '|')
    RTR=${RACETIME_ROWS:-}; [ -z "$RTR" ] && [ "${B3_RACE_TIME_ROW:-0}" = 1 ] && RTR=night
    if [ -n "$RTR" ]; then
      # (the page's values are reset on the way back -- SELECT MODE -- or on the main menu, whichever comes first)
      # (a replay played: the choice is the recording's, "the replay's")
      ROW="(SELECT OPTIONS' row|the replay's)"
      case "$RTR" in
        night) WANT=Night; STEPS="Night \\($ROW\\)\\|" ;;
        rain)  WANT=Rain; STEPS="Rain \\($ROW\\)\\|" ;;
        both)  WANT="Night rain"; STEPS="Night \\($ROW\\)\\|Night rain \\($ROW\\)\\|" ;;
      esac
      echo "$TSEQ" | grep -qE "^${STEPS}the race takes ${WANT}\|Default \((reset with SELECT OPTIONS|the main menu: back to the setting|the replay's)\)\|the race takes Default\|$" ||
        why="${why:+$why; }the choice's steps '${TSEQ}' (wanted ${WANT} taken by the race, then Default)"
      for q in 10700 11500; do
        case "$RTR" in rain) grep -q "shot poll $q: drawn at night" "$LOG" && why="${why:+$why; }race shot $q at night" ;;
          *) grep -q "shot poll $q: drawn at night (the race's own choice)" "$LOG" || why="${why:+$why; }race shot $q not at night" ;; esac
        case "$RTR" in night) grep -q "shot poll $q: drawn in the rain" "$LOG" && why="${why:+$why; }race shot $q in the rain" ;;
          *) grep -q "shot poll $q: drawn in the rain (the race's own choice)" "$LOG" || why="${why:+$why; }race shot $q not in the rain" ;; esac
      done
      EATX="; SELECT OPTIONS' rows ($RTR): $WANT taken by the race, Default after leaving the page, no label"
    else
      [ -z "$TSEQ" ] || why="${why:+$why; }the choice moved while held back: '${TSEQ}'"
      for q in 10700 11500; do grep -q "shot poll $q: drawn at night" "$LOG" && why="${why:+$why; }race shot $q at night"; done
      EATX="; time of day held back: no label, the presses ignored, the races by day"
    fi
    for q in 18300 18900; do
      grep -q "shot poll $q: drawn at night" "$LOG" && why="${why:+$why; }race shot $q at night"
      grep -q "shot poll $q: drawn in the rain" "$LOG" && why="${why:+$why; }race shot $q in the rain"
    done
    grep -q 'shot poll 17300 .* front end' "$LOG" || why="${why:+$why; }17300 not the front end's showroom"
    grep -q 'keys: driving' "$LOG" || why="${why:+$why; }never driving" ;;
  retail)   # extras: with every EXTRAS row off the front end is the game's: no ELIMINATOR, SELECT OPTIONS its own, no extra series
    grep -q '^native_play: extras 00000000 ' "$LOG" || why="${why:+$why; }extras not all off"
    grep -q 'single_eliminator: SELECT MODE shown with ELIMINATOR' "$LOG" && why="${why:+$why; }SELECT MODE had ELIMINATOR"
    # (the golden runs leave the rows out altogether, B3NATIVE_RACE_OPTS=0: then the page is the game's without them)
    if grep -q 'race_options: SELECT OPTIONS rows ' "$LOG"; then
      grep -q 'race_options: SELECT OPTIONS (mode 0) as the game.s own' "$LOG" || why="${why:+$why; }SELECT OPTIONS not the game's own"
    fi
    grep -q 'race_options: SELECT OPTIONS (mode [0-9]) with' "$LOG" && why="${why:+$why; }SELECT OPTIONS had rows of ours"
    grep -q 'heavy_series: SELECT CAR shows\|traffic_series: SELECT CAR' "$LOG" && why="${why:+$why; }an extra series on SELECT CAR"
    SMAX=$(grep -o 'car series: series [0-9]*' "$LOG" | awk '{print $4}' | sort -n | tail -1)
    [ -n "$SMAX" ] && [ "$SMAX" -le 5 ] || why="${why:+$why; }SELECT CAR's last series ${SMAX:-none}, not the game's (5 at most)"
    EATX="; the game's own front end: SELECT MODE 4 rows, SELECT OPTIONS its own, SELECT CAR series 0..$SMAX" ;;
  trackroom)   # trackroom: the car on the chosen track, at its start spot, under its sky
    grep -q 'track showroom .*: the car on the route' "$LOG" || why="${why:+$why; }no track showroom on the route (the garage or its sky only)"
    if [ -n "$TSTART" ]; then   # seamless (SCENARIO=trackstart): the transition and the prefetch taken (dropped first with Back)
      grep -q "seamless: SELECT CAR's track room kept through the loading screen" "$LOG" || why="${why:+$why; }no seamless transition"
      grep -q "seamless: the race's route .* prefetched at SELECT CAR, taken" "$LOG" || why="${why:+$why; }the prefetch not taken"
      [ "$TSTART" = plain ] || grep -q "seamless: the prefetch of .* dropped" "$LOG" || why="${why:+$why; }the first track's prefetch not dropped"
    fi
    ;;
  carseries)   # carsel1: three shoulder presses translated, the series after each (and the D-pad's Right after them)
    [ "${TL:-0}" -ge 1 ] || why="${why:+$why; }no track load"
    [ "$RACE" -ge 1 ] || why="${why:+$why; }no race shot"
    grep -q 'native_play: VBlank [0-9]*: car series on L1 / R1 on' "$LOG" || why="${why:+$why; }the row not on"
    SEQ=$(grep -o 'car series: port 1 [LR]1 given to the game as [A-Za-z]*' "$LOG" | awk '{print $5 ">" $11}' | tr '\n' ' ')
    [ "$SEQ" = "R1>Right R1>Right L1>Left " ] || why="${why:+$why; }shoulder presses translated: '${SEQ}', not R1 R1 L1"
    SER=$(grep -o 'car series: series [0-9]* car [0-9]*' "$LOG" | awk '{print $4}' | uniq | tr '\n' ' ')
    # (the page opens on the profile's last series s: then s+1, s+2 (R1 R1), s+1 (L1), s+2 (Right); the 100 % card: 0)
    echo "$SER" | awk '{ok = 0; for (i = 1; i + 4 <= NF; ++i) if ($(i+1) == $i + 1 && $(i+2) == $i + 2 && $(i+3) == $i + 1 && $(i+4) == $i + 2) ok = 1; exit !ok}' ||
      why="${why:+$why; }the carousel's series '${SER}', not s s+1 s+2 s+1 s+2"
    grep -q '\[prompts\] car series: .* L1 / R1 drawn beside the series arrows' "$LOG" || why="${why:+$why; }no glyphs drawn" ;;
  textfit)   # every text fits its box in English and at least one imported language (TEXTFIT_LANGS, default 2)
    tl=$(grep -o '\[textfit\] [0-9]* texts checked in [0-9]* languages: [0-9]* wider' "$LOG" | head -1)
    if [ -z "$tl" ]; then why="${why:+$why; }the text check did not run (no PC SETTINGS page drawn)"
    else
      nl=$(echo "$tl" | sed 's/.* in \([0-9]*\) languages.*/\1/'); nw=$(echo "$tl" | sed 's/.*: \([0-9]*\) wider/\1/')
      [ "$nl" -ge "${TEXTFIT_LANGS:-2}" ] || why="${why:+$why; }only $nl language(s) checked (import the languages: the launcher's IMPORT LANGUAGES)"
      [ "$nw" = 0 ] || why="${why:+$why; }$nw texts wider than their box ($OUT/textfit.tsv)"
      # jpdisc: and no text with a character its font lacks (the Japanese disc's font has 787)
      nm=$(grep -o '\[textfit\] [0-9]* texts checked.*, [0-9]* with characters the font lacks' "$LOG" | head -1 | sed 's/.*, \([0-9]*\) with characters.*/\1/')
      [ -z "$nm" ] || [ "$nm" = 0 ] || why="${why:+$why; }$nm texts with characters their font lacks ($OUT/textfit.tsv)"
    fi ;;
  online)
    grep -q 'string_log: VBlank [0-9]*: string 105 ' "$LOG" || why="${why:+$why; }the no-adapter message (string 105) not shown"
    [ "${B3NATIVE_ONLINE_MESSAGE:-1}" = 0 ] || grep -q "online_message: string 105 (no network adapter) answered with the port's text" "$LOG" ||
      why="${why:+$why; }the ONLINE dialog not given the port's text"
    grep -q 'native_play: VBlank [0-9]*: SETTINGS opened' "$LOG" || why="${why:+$why; }SETTINGS not opened"
    grep -q 'PC SETTINGS closed' "$LOG" || why="${why:+$why; }SETTINGS not closed" ;;
  onlinecfg)   # online 0b: the adaptor's configuration flow ran, the interface came up, the lobby's session was refused
    grep -q 'string_log: VBlank [0-9]*: string 105 ' "$LOG" && why="${why:+$why; }the no-adapter message (string 105) was shown"
    grep -q '\[guest\] ezNetCnfGetCombinationList>' "$LOG" || why="${why:+$why; }no configuration list asked"
    grep -q '\[guest\] ezNetCtlSetProperties>' "$LOG" || why="${why:+$why; }the interface's properties not set"
    grep -q 'sceSifBindRpc.*ezNetCtl server bound' "$OUT/stub.log" 2>/dev/null || why="${why:+$why; }ezNetCtl not bound"
    grep -q 'sess conn.*taken' "$OUT/stub.log" 2>/dev/null || why="${why:+$why; }the lobby's session never connected"
    # online phase 1: the embedded lobby got the game through the redirector (@tic, @dir) to the slave (addr, skey, news, sele)
    # and the game's own account pages (SELECT EA ACCOUNT, CREATE NEW ACCOUNT steps 1 and 2: shots) took typed text
    grep -q '^\[online-host\] stage: sele' "$LOG" || why="${why:+$why; }the lobby was not reached to the sele step ($(grep -o 'stage: [a-z]*' "$LOG" | tail -1))"
    grep -q '^\[online-host\] htps get ' "$LOG" || why="${why:+$why; }no page asked over htps (the agreement)"
    NCH=38; [ "${ONLINE_LOGIN:-0}" = 1 ] && NCH=57
    grep -q "menu mouse: .* $NCH characters typed" "$LOG" || why="${why:+$why; }the account forms did not take their $NCH characters ($(grep -o '[0-9]* characters typed' "$LOG"))"
    if [ "${ONLINE_LOGIN:-0}" = 1 ]; then   # the account made, the login, the persona, the buddy server, the room
      for F in 'acct' 'auth' 'pers' 'AUTH' 'move' 'gcre' 'gset'; do
        grep -q "^\[online-host\] [0-9]* <- $F " "$LOG" || why="${why:+$why; }the game never sent '$F'"
      done
      grep -q '^\[online-host\] stage: buddy' "$LOG" || why="${why:+$why; }the buddy login was not reached"
    fi
    OH=$(grep -o '^\[online-host\] stage: [a-z]*' "$LOG" | tail -1 | sed 's/.*stage: //')
    [ -n "$OH" ] && echo "race_check: onlinecfg: the game reached the lobby stage '$OH'" ;;
  onlinehub)   # online redesign: the ONLINE page reached from the main menu, no account or persona page on the way;
    # ONLINE_NONAME=1: no name: the message, no login; ONLINE_BACK=1: Back on the ONLINE page returns to the main menu
    if [ "${ONLINE_NONAME:-0}" = 1 ]; then
      grep -q 'no player name: the message to set one' "$LOG" || why="${why:+$why; }no no-name message"
      grep -qE '<- auth |\] VBlank [0-9]+: the ONLINE page$' "$LOG" && why="${why:+$why; }it signed in with no name"
      echo "race_check: onlinehub: no name: $(grep -o 'no player name: the message.*' "$LOG" | head -1)"
    else
    grep -q '^\[online-ui\] VBlank [0-9]*: the ONLINE page' "$LOG" || why="${why:+$why; }the ONLINE page was not reached"
    # online on demand: nothing opened before the main menu's ONLINE turned it on
    awk '/online turned on/{on=1} !on && /link: open|game socket [0-9]+ .*open/{bad=1} END{exit bad}' "$LOG" || why="${why:+$why; }a socket opened before ONLINE"
    grep -q 'online turned on (main menu ONLINE)' "$LOG" || why="${why:+$why; }online was not turned on by ONLINE"
    grep -q 'stage: persona' "$LOG" || why="${why:+$why; }the lobby login did not reach the persona"
    grep -q '<- acct ' "$LOG" && why="${why:+$why; }an account was made on the way (its pages were shown)"
    if [ "${ONLINE_BACK:-0}" = 1 ]; then
      grep -q '\[online-ui\] VBlank [0-9]*: back to the main menu' "$LOG" || why="${why:+$why; }Back did not return to the main menu"
      grep -q 'out of ONLINE$' "$LOG" && grep -q 'link: closed (out of ONLINE)' "$LOG" || why="${why:+$why; }not out of ONLINE (the link still open)"
    fi
    if [ "${ONLINE_SCREENS:-0}" = 1 ]; then
      for w in 'FIND GAMES (screen)' 'the code keypad' 'FRIENDS (screen)' 'QUICK OPTIONS' 'RECORDS (screen)' 'TWO-PLAYER MODES'; do
        grep -qF "] VBlank" "$LOG" && grep -aq "VBlank [0-9]*: $w opened" "$LOG" || why="${why:+$why; }$w never opened"
      done
      grep -aq 'a message (a question): "No public games' "$LOG" || why="${why:+$why; }QUICK MATCH's question never asked"
      # (every screen of ours closed over the hub: the HUB open again within 30 VBlanks)
      SC_BAD=$(awk '/\] VBlank [0-9]+: (FIND GAMES \(screen\)|the code keypad|FRIENDS \(screen\)|QUICK OPTIONS|RECORDS \(screen\)|TWO-PLAYER MODES|a message) closed$/ {
                   match($0, /VBlank [0-9]+/); c = substr($0, RSTART + 7, RLENGTH - 7) + 0; what = $0; sub(/.*VBlank [0-9]+: /, "", what); open = 1; next }
                 open && /the HUB screen opened|a message opened|\(screen\) opened|QUICK OPTIONS opened|keypad opened|TWO-PLAYER MODES opened/ {
                   match($0, /VBlank [0-9]+/); v = substr($0, RSTART + 7, RLENGTH - 7) + 0; if (v - c > 30 && bad == "") bad = what " -> " v - c " VBlanks"; open = 0 }
                 END { if (open && bad == "") bad = what " -> nothing after it"; print bad }' "$LOG")
      [ -n "$SC_BAD" ] && why="${why:+$why; }the HUB not back at once after a screen closed ($SC_BAD)"
      grep -aqE 'left behind under a closed screen|held 600 VBlanks with no screen of ours|the safety net' "$LOG" && why="${why:+$why; }$(grep -aE -m1 'left behind under a closed screen|held 600 VBlanks with no screen of ours|the safety net' "$LOG" | sed 's/.*VBlank [0-9]*: //' | cut -c1-100)"
      echo "race_check: onlinehub: the screens' tour: $(grep -ac 'the HUB screen opened' "$LOG") HUB openings"
    fi
    echo "race_check: onlinehub: $(grep -o '\[online-ui\] VBlank [0-9]*: the ONLINE page' "$LOG" | head -1)"
    fi ;;
  ddrecords)
    grep -q '\[save\] profile [0-9]* saved to' "$LOG" || why="${why:+$why; }SAVE PROFILE wrote nothing" ;;
  ddboards)   # records3: four RECORDS BOARD presses taken on the page, a board shown when the card has one, the label drawn
    NB=$(ls "$OUT"/card/records/*/*.b3rec 2>/dev/null | wc -l)
    NP=$(grep -c 'records_view: RECORDS: ' "$LOG")
    [ "$NP" = 4 ] || why="${why:+$why; }$NP RECORDS BOARD presses taken, not 4"
    if [ "$NB" -gt 0 ]; then
      grep -q 'records_view: RECORDS: the board ' "$LOG" || why="${why:+$why; }no board shown ($NB on the card)"
      grep -q 'records board label drawn' "$LOG" || why="${why:+$why; }no board label drawn"
    else   # (none on the card: the page as the game's, no label)
      grep -q 'records board label drawn' "$LOG" && why="${why:+$why; }a board label drawn with no board on the card"
    fi
    EATX="; $NB board(s) on the card: $(grep -o 'records_view: RECORDS: .*' "$LOG" | sed 's/records_view: RECORDS: //' | paste -sd '>' -)" ;;
  eatrax)   # eatrax1: the list, a custom row previewed, the modes kept on confirm and put back on Back
    NL=$(grep -m1 -o 'custom_music: VBlank [0-9]*: EA TRAX lists [0-9]* songs' "$LOG" | awk '{print $7}')
    WANT=$((44 + 4 + ${EATRAX_FILL:-0})); [ "$WANT" -gt 2044 ] && WANT=2044   # (songs2000: 44 + 2000)
    [ "${NL:-0}" = "$WANT" ] || why="${why:+$why; }EA TRAX lists ${NL:-no} songs, not $WANT"
    grep -q 'custom_music: VBlank [0-9]*: song 44 is custom 1 of' "$LOG" || why="${why:+$why; }row 45 not previewed as custom 1"
    grep -q 'custom_music: VBlank [0-9]*: stream [0-9A-F]* plays .*First Tone' "$LOG" || why="${why:+$why; }the first custom song not played"
    grep -q 'custom_music: VBlank [0-9]*: the custom songs. modes saved' "$LOG" || why="${why:+$why; }the modes not saved"
    grep -q '^races=Test Album/01 Synthetic Band - First Tone.wav$' "$OUT/music_modes.ini" 2>/dev/null || why="${why:+$why; }no races line for row 45"
    grep -q '^off=Test Album/04 ' "$OUT/music_modes.ini" 2>/dev/null || why="${why:+$why; }no off line for row 48"
    grep -q 'custom_music: VBlank [0-9]*: the custom songs. modes put back' "$LOG" || why="${why:+$why; }Back did not put the modes back"
    EATX="; $(grep -m1 -o 'EA TRAX lists [0-9]* songs' "$LOG"), modes saved and put back" ;;
  esac
  FB=$(grep -m1 -o 'fallback: [0-9]* functions ran retail in the mini ([0-9]* calls)\|fallback: none (compiled out)' "$LOG")   # nofallback1: the default build's line
  if [ -z "$why" ]; then
    echo "race_check: PASS front-end tour $FE: ${#FS[@]} pages shot, $RACE race shots, ${TL:-0} track loads${EATX:-}${FB:+; $FB}$RUMB${VU0:+; $VU0} (log $LOG)"
    exit 0
  fi
  echo "race_check: FAIL $why (log $LOG)"; exit 1
fi
if [ "${SCENARIO:-race}" = profilename ]; then   # mac5: no race in this one
  why=${why//vu0: no launch at all/}; why=${why#; }; why=${why%; }   # (the front end only: no VU0 program, as the tours)
  grep -q 'the on-screen keyboard takes typed text' "$LOG" || why="${why:+$why; }the name keyboard did not come up"
  grep -q 'menu mouse: .* 8 characters typed' "$LOG" || why="${why:+$why; }not 8 characters typed ($(grep -o '[0-9]* characters typed' "$LOG"))"
  # (a fresh card: written to its image; save1: the profile's .sav written back)
  grep -q "\[save-card\] write pages\|\[save\] profile [0-9]* saved to" "$LOG" || why="${why:+$why; }nothing saved to the card"
  if [ -z "$why" ]; then echo "race_check: PASS profile created on a fresh card by mouse and typing${VU0:+; $VU0} (log $LOG)"; exit 0; fi
  echo "race_check: FAIL $why (log $LOG)"; exit 1
fi
NTL=1; [ "$WTX" = 1 ] && [ "${WTX_JUNCTION:-0}" = 1 ] && NTL=2   # (wtextra's junction: the race's and the junction's)
grep -q " $NTL track loads" "$LOG" || why="${why:+$why; }no track load"
RACE=$(grep -cE 'b3live\] shot poll (10700|11500) .* race, route .*[1-9][0-9]* vehicles' "$LOG")   # mac5: the two race shots only (SHOTS adds others)
# morerivalselim: its race starts ~2600 VBlanks later (RACE's page, Back, ELIMINATOR's page): its own shots (MR_SHOTS)
[ "${SCENARIO:-race}" = morerivalselim ] && RACE=$(grep -cE 'b3live\] shot poll (12000|12400) .* race, route .*[1-9][0-9]* vehicles' "$LOG")
# wtextra: its race later (SELECT CAR's Downs) and shorter (the test's finish): 11100 and 11500
[ "$WTX" = 1 ] && RACE=$(grep -cE 'b3live\] shot poll (11100|11500) .* race, route .*[1-9][0-9]* vehicles' "$LOG")
# wtrivals: wtextra's without the Downs (its own car, WT_CAR_DOWNS 0): the race ~400 polls sooner, its finish before
# 11500 -- 10700 and 11100 (its own timeline, tools/native/moments/wtrivals.txt)
[ "$WTR" = 1 ] && RACE=$(grep -cE 'b3live\] shot poll (10700|11100) .* race, route .*[1-9][0-9]* vehicles' "$LOG")
# unlockall's race route: a new profile's RACE TRAINING pages first: 11500 and 12000
[ "$ULK" = 1 ] && [ "${SCENARIO:-race}" = race ] && RACE=$(grep -cE 'b3live\] shot poll (11500|12000) .* race, route .*[1-9][0-9]* vehicles' "$LOG")
[ "$RACE" = 2 ] || [ "$ACH" = 1 ] || [ "$BOOM" = 1 ] || why="${why:+$why; }race shots $RACE of 2"   # (records5: achievements shoots its results page; trafficboom: its blasts)
RATE=$(grep -E 'native_play: VBlank [0-9]+:' "$LOG" | tail -3 | awk '{s+=$4} END {if (NR) printf "%.1f", s/NR}')
ROUTE=$(grep -m1 -o 'race, route [^,]*' "$LOG" | sed 's|.*TRACKS/||')
FB=$(grep -m1 -o 'fallback: [0-9]* functions ran retail in the mini ([0-9]* calls)\|fallback: none (compiled out)' "$LOG")   # nofallback1: the default build's line
if [ -n "${SKIP_MOVIE_AT:-}" ] && ! grep -q 'movie skipped' "$LOG"; then why="${why:+$why; }no movie skipped at $SKIP_MOVIE_AT"; fi
if [ "${SCENARIO:-race}" = pausemouseq ]; then   # mac5: QUIT clicked, the popup's YES hovered (direct) and clicked
  grep -q 'a message box at 01E898E8' "$LOG" || why="${why:+$why; }the confirmation popup was not a mouse target"
  grep -q 'menu_mouse: VBlank [0-9]*: record [0-9]*: 1 lists \[01E898E8 row 0 of 2' "$LOG" || why="${why:+$why; }YES not hovered in the popup"
  [ "$(grep -c 'menu mouse press' "$LOG")" -ge 2 ] || why="${why:+$why; }fewer than two clicks reached the game"
  grep -qE 'menu mouse press 0000(0040|0010)' "$LOG" && why="${why:+$why; }stepping presses (Down / Up) were used for a hover"
fi
if [ "${SCENARIO:-race}" = pausemouse ]; then   # mac5: the mouse opened SETTINGS from the pause menu, closed it, resumed
  grep -q 'native_play: VBlank [0-9]*: SETTINGS opened' "$LOG" || why="${why:+$why; }SETTINGS not opened by the mouse"
  grep -q 'PC SETTINGS closed' "$LOG" || why="${why:+$why; }SETTINGS not closed by the right click"
  # (scensweep: driving again after the START prompt's click itself -- the press 00000008 -- not after a written VBlank,
  #  which the timeline's moments move: on today's front end the resume is ~90 VBlanks earlier)
  SPV=$(grep -oE 'native_play: VBlank [0-9]+: menu mouse press 00000008' "$LOG" | tail -1 | awk -F'[ :]+' '{print $3}')
  { [ -n "$SPV" ] && grep -E 'native_play: VBlank [0-9]+: keys: driving' "$LOG" | awk -F'[ :]+' -v s="$SPV" '$3 > s {f=1} END {exit !f}'; } ||
    why="${why:+$why; }the race did not resume (START prompt click${SPV:+ at $SPV}${SPV:- not seen})"
fi
if [ "${SCENARIO:-race}" = restart ]; then   # nextstart: the question box, APPLY AND RESTART, the game started again
  grep -q 'PC SETTINGS: settings for the next start changed (ANTI-ALIASING' "$LOG" || why="${why:+$why; }no question box for ANTI-ALIASING"
  grep -q 'PC SETTINGS: the next-start settings: applied: the game starts again' "$LOG" || why="${why:+$why; }APPLY AND RESTART not chosen"
  grep -q 'native_play: VBlank [0-9]*: APPLY AND RESTART: the game ends' "$LOG" || why="${why:+$why; }native_play did not take the restart"
  grep -q 'native_play: restart: the game started again' "$LOG" || why="${why:+$why; }the game not started again"
  [ "$(grep -c '^native_play: started ' "$LOG")" -ge 2 ] || why="${why:+$why; }no second run in the log"
fi
if [ "${SCENARIO:-race}" = eliminator ]; then   # elim1 (tools/native/single_eliminator.h): the row, the logic, a car out, no records
  grep -q 'single_eliminator: SELECT MODE: ELIMINATOR' "$LOG" || why="${why:+$why; }ELIMINATOR not confirmed on SELECT MODE"
  grep -q 'single_eliminator: the race is an ELIMINATOR: logic 0051B2F0' "$LOG" || why="${why:+$why; }the race did not get the Eliminator's logic"
  grep -q 'single_eliminator: lap [0-9]*: car [0-9]* (.*) is out' "$LOG" || why="${why:+$why; }no car eliminated"
  grep -q 'single_eliminator: results: the record kinds' "$LOG" || why="${why:+$why; }the results did not reach the records"
elif grep -q 'single_eliminator: the race is an ELIMINATOR' "$LOG" && ! { [ "${SCENARIO:-race}" = raceopts ] && [ "${RACEOPTS_MODE:-0}" = 3 ]; } &&
     [ "${SCENARIO:-race}" != morerivalselim ]; then
  # every other mode stays the game's own (raceopts with RACEOPTS_MODE=3 is an Eliminator with race options)
  why="${why:+$why; }an Eliminator race in scenario ${SCENARIO:-race}"
fi
if [ "${SCENARIO:-race}" = photo ] || [ "${SCENARIO:-race}" = photodof ] || [ "${SCENARIO:-race}" = photorow ]; then   # photo mode: entered and left from the pause menu, the scene photographed
  IFS=, read -r PA PB PC PD PE <<< "$PHOTO_SHOTS"
  grep -q 'native_play: VBlank [0-9]*: pause menu up' "$LOG" || why="${why:+$why; }the pause menu was not seen"
  if [ "${SCENARIO:-race}" = photorow ]; then
    grep -q '\[b3photo\] photo mode on (pause menu)' "$LOG" || why="${why:+$why; }photo mode not entered from the pause menu's row"
    grep -q 'PHOTO MODE row confirmed: photo mode on' "$LOG" || why="${why:+$why; }the PHOTO MODE row was not confirmed"
    grep -q '\[b3photo\] photo mode on (P)' "$LOG" && why="${why:+$why; }photo mode entered with P"
  else
    grep -q '\[b3photo\] photo mode on (P)' "$LOG" || why="${why:+$why; }photo mode not entered with P"
  fi
  grep -q '\[b3photo\] photo mode off (Escape)' "$LOG" || why="${why:+$why; }photo mode not left with Escape"
  for q in $PB $PC $PD; do
    grep -q "b3live\] shot poll $q .* race (photo mode), " "$LOG" || why="${why:+$why; }shot $q not from the free camera"
  done
  for q in $PA $PE; do
    grep -q "b3live\] shot poll $q .* race, route" "$LOG" || why="${why:+$why; }shot $q not the game's race picture"
  done
  S=$OUT/shots
  cmp -s "$S/live_${PA}_0.png" "$S/live_${PE}_0.png" || why="${why:+$why; }the picture after photo mode ($PE) differs from the one before ($PA)"
  cmp -s "$S/live_${PA}_0.png" "$S/live_${PB}_0.png" && why="${why:+$why; }photo mode's first picture ($PB) is the paused one (HUD not hidden?)"
  cmp -s "$S/live_${PB}_0.png" "$S/live_${PC}_0.png" && why="${why:+$why; }the free camera did not move ($PB = $PC)"
  DOF=""
  if [ "${SCENARIO:-race}" = photodof ]; then   # photo2: the depth of field on for shot B only
    IFS=, read -r P0 P1 <<< "$DOF_SHOTS"
    grep -q "\[b3photo\] shot poll $PB: depth of field" "$LOG" || why="${why:+$why; }shot $PB not drawn with the depth of field"
    for q in $P0 $P1; do
      grep -q "b3live\] shot poll $q .* race (photo mode), " "$LOG" || why="${why:+$why; }shot $q not from the free camera"
      grep -q "\[b3photo\] shot poll $q: depth of field" "$LOG" && why="${why:+$why; }shot $q drawn with the depth of field"
    done
    cmp -s "$S/live_${P0}_0.png" "$S/live_${P1}_0.png" || why="${why:+$why; }the depth of field off again ($P1) differs from before it was on ($P0)"
    cmp -s "$S/live_${P0}_0.png" "$S/live_${PB}_0.png" && why="${why:+$why; }the depth of field changed nothing ($PB = $P0)"
    if [ -n "${PHOTO_GOLDEN:-}" ]; then
      cmp -s "$PHOTO_GOLDEN/live_${PB}_0.png" "$S/live_${P0}_0.png" || why="${why:+$why; }shot $P0 differs from the photo scenario's $PB ($PHOTO_GOLDEN)"
      for q in $PA $PC $PD $PE; do
        cmp -s "$PHOTO_GOLDEN/live_${q}_0.png" "$S/live_${q}_0.png" || why="${why:+$why; }shot $q differs from the photo scenario's ($PHOTO_GOLDEN)"
      done
    fi
    DOF="; the depth of field: shot $PB blurred, $P0 = $P1 without it"
    [ -n "${PHOTO_GOLDEN:-}" ] && DOF="$DOF = shot $PB of the photo scenario, and $PA $PC $PD $PE equal to its own"
  fi
  if [ -z "$why" ]; then
    echo "race_check: PASS photo mode entered from the pause menu, the camera moved (shots $PB $PC $PD), left: shot $PE = shot $PA$DOF${VU0:+; $VU0} (log $LOG)"
    exit 0
  fi
fi
BOOST=""
if [ "${SCENARIO:-race}" = orbitcam ]; then   # orbitcam1: the stick and the mouse took the view, it came back after each
  if printf '%s' "${ORBIT_INI:-}" | grep -q 'orbit_camera *= *0'; then
    grep -q '\[orbitcam\] poll [0-9]*: player 1: the view taken' "$LOG" && why="${why:+$why; }the view was taken with ORBIT CAMERA off"
  elif [ "${PAD:-xbox}" = ps ]; then   # the PlayStation layout: the right stick is the game's (the throttle), the mouse still turns it
    grep -q '\[orbitcam\] poll [0-9]*: player 1: the view taken (right stick)' "$LOG" && why="${why:+$why; }the stick took the view on the PlayStation layout"
    grep -q '\[orbitcam\] poll [0-9]*: player 1: the view taken (mouse)' "$LOG" || why="${why:+$why; }the mouse did not take the view"
  else
    grep -q '\[orbitcam\] poll [0-9]*: player 1: the view taken (right stick)' "$LOG" || why="${why:+$why; }the right stick did not take the view"
    grep -q '\[orbitcam\] poll [0-9]*: player 1: the view taken (mouse)' "$LOG" || why="${why:+$why; }the mouse did not take the view"
    [ "$(grep -c '\[orbitcam\] poll [0-9]*: player 1: back to the game.s chase view' "$LOG")" -ge 3 ] || why="${why:+$why; }the view did not come back after each look (stick, mouse, stick)"
  fi
fi
if [ "${SCENARIO:-race}" = replaycams ]; then   # replaycams: each angle, a rival, the free camera, off after the replay
  if [ "${REPLAY_RETRY:-0}" = 1 ]; then   # (readfix R8: the replay's clock never a new attempt, the RETRY's once)
    RRA=$(grep -c 'achievements: the race again' "$LOG")
    [ "$RRA" = 1 ] || why="${why:+$why; }the race again seen $RRA times, not once (the RETRY after the replay)"
    grep -q 'replay_view: the replay left (its end' "$LOG" || why="${why:+$why; }the replay not watched to its end"
  fi
  # (its track first: a shift in the menus shows here, not later as a key outside the replay)
  RCT=$(grep -m1 -o 'race_options: track [0-9a-f]* (tracks/[A-Z0-9_/]*/Gamedata.bgd): [0-9]* laps' "$LOG" | sed 's/.*(tracks\/\(.*\)\/Gamedata.bgd): \([0-9]*\) laps/\1, \2 laps/')
  [ "$RCT" = "EU/M1_V1, 2 laps" ] || why="${why:+$why; }replaycams: raced ${RCT:-no track logged}, expected EU/M1_V1, 2 laps"
  grep -q 'replay_view: the replay starts' "$LOG" || why="${why:+$why; }the replay did not start"
  grep -q '\[replaycams\] poll [0-9]*: the replay plays' "$LOG" || why="${why:+$why; }the cameras never came on"
  for a in CHASE "FAR CHASE" BUMPER ORBIT TV; do
    grep -q "\[replaycams\] poll [0-9]*: $a, .* (car [0-9A-F]*, 1 of " "$LOG" || why="${why:+$why; }no $a on the player's car"
  done
  grep -q '\[replaycams\] poll [0-9]*: TV, .* (car [0-9A-F]*, 2 of ' "$LOG" || why="${why:+$why; }no rival's TV angle"
  grep -q '\[b3photo\] photo mode on (REPLAY FREE CAMERA)' "$LOG" || why="${why:+$why; }the free camera did not open"
  grep -q '\[b3photo\] photo mode off (I)' "$LOG" || why="${why:+$why; }the free camera did not close on its key"
  grep -q '\[replaycams\] poll [0-9]*: the replay stopped' "$LOG" || why="${why:+$why; }the cameras did not stop after the replay"
  grep -q '\[replaycams\] camera next (test pad)' "$LOG" || why="${why:+$why; }the pad's D-pad up did not change the camera in the replay"
  grep -q '\[replaycams\] camera previous (test pad)' "$LOG" && why="${why:+$why; }the pad's D-pad down after the replay went to the viewer"
  # (the test pad's own lines: the press's VBlank follows its moment, not the script's number)
  grep -q '\[b3pad\] test pad: input 11 down (menus): the game gets [A-Z]' "$LOG" && why="${why:+$why; }the game got the D-pad in the replay"
  grep -q '\[b3pad\] test pad: input 12 down (menus): the game gets DOWN' "$LOG" || why="${why:+$why; }the game did not get the D-pad on the results page after the replay"
  GOPT="; $(grep -c '\[replaycams\] poll [0-9]*: [A-Z ]*, ' "$LOG") camera changes"
fi
if [ "$XROWS" = blinkers ]; then   # blinkers1: a racer's indicator before a bend (not with the row off)
  if printf '%s' "${BLINK_INI:-turn_signals = 1}" | grep -q 'turn_signals *= *0'; then
    grep -q '\[*turn_signals: a racer' "$LOG" && why="${why:+$why; }indicators with TURN SIGNALS off"
  else
    grep -q "turn_signals: a racer's indicator before a bend" "$LOG" || why="${why:+$why; }no racer's indicator"
  fi
fi
if [ "$XROWS" = rrparts ]; then   # rrparts1: the Road Rage taken, its records apart (not with the row off)
  if printf '%s' "${RR_INI:-road_rage_parts = 1}" | grep -q 'road_rage_parts *= *0'; then
    grep -q 'road_rage_parts: an offline Road Rage' "$LOG" && why="${why:+$why; }the Road Rage taken with ROAD RAGE PARTS off"
  else
    grep -q 'road_rage_parts: an offline Road Rage with every loose part let go' "$LOG" || why="${why:+$why; }the Road Rage not taken"
    grep -q 'records word [0-9A-F]* (options[a-z0-9-]*-loose-parts' "$LOG" || why="${why:+$why; }its records not kept apart (bit 25)"
  fi
fi
if [ "$XROWS" = trafficcheck ]; then   # checkfix: checks made; Extreme: no player crash on traffic or a wreck
  TCS=$(grep -o 'native_play: traffic_check: [0-9]* checks.*' "$LOG" | tail -1)
  [ -n "$TCS" ] || TCS="native_play: traffic_check: 0 checks (0 of them wrecks, 0 shunts), player crashes on traffic ?, on wrecks ?"
  grep -q 'traffic_check: TRAFFIC CHECKING in this race' "$LOG" || why="${why:+$why; }the option not taken"
  grep -q 'party_modes: AI DRIVER: player 1.s car driven by the AI' "$LOG" || why="${why:+$why; }the AI never drove"
  printf '%s' "$TCS" | grep -q 'traffic_check: [1-9][0-9]* checks' || why="${why:+$why; }no check"
  if [ "${TC_MODE:-2}" = 2 ]; then
    printf '%s' "$TCS" | grep -q 'player crashes on traffic 0, on wrecks 0' || why="${why:+$why; }the player crashed on traffic (Extreme): $(printf '%s' "$TCS" | grep -o 'player crashes.*')"
  fi
  GOPT="; $(printf '%s' "$TCS" | grep -o '[0-9]* checks ([^)]*)'), $(printf '%s' "$TCS" | grep -o '[0-9]* wrecks of checked cars. chains'), $(grep -c 'TRACE spared' "$LOG") own / chain touches spared, $(printf '%s' "$TCS" | grep -o 'player crashes.*')"
fi
if [ "$NIGHTROUND" = 1 ]; then   # nightout: the route asked for, at night / in the rain as asked
  [ "${ROUTE:-}" = "$NR_ROUTE" ] || why="${why:+$why; }the race's route ${ROUTE:-none}, not $NR_ROUTE"
  case "${NR_COND:-day}" in
    night|nightrain) grep -q '\[b3night\] street lights' "$LOG" || why="${why:+$why; }no night"
                     # lightsbake: the port's night lights read (built in, or a folder's: the log names the layer)
                     grep -q '\[b3night\] lights file ' "$LOG" || why="${why:+$why; }no lights file read (the port's night lights missing)" ;;
  esac
  case "${NR_COND:-day}" in
    rain|nightrain) grep -q '\[b3rain\] dry draws' "$LOG" || why="${why:+$why; }no rain" ;;
  esac
  GOPT="${GOPT:-}; ${NR_COND:-day}"
fi
if [ "$BOOM" = 1 ]; then   # trafficboom: heavier wrecks, blasts, the rivals rule, the records apart
  grep -q 'game_options: .*CRASHING MASS Revenge + TRAFFIC EXPLOSIONS' "$LOG" || why="${why:+$why; }the options not taken"
  BS=$(grep -o 'native_play: traffic_explosions: [0-9]* wrecks made heavier.*' "$LOG" | tail -1)
  [ -n "$BS" ] || BS="native_play: traffic_explosions: 0 wrecks made heavier; 0 blasts (0 big) of 0 queued, 0 capped; 0 race cars caught, 0 takedowns"
  printf '%s' "$BS" | grep -q ': [1-9][0-9]* wrecks made heavier' || why="${why:+$why; }no wreck made heavier"
  printf '%s' "$BS" | grep -q '; [1-9][0-9]* blasts' || why="${why:+$why; }no blast"
  if [ "${BOOM_WHICH:-3}" != 2 ]; then grep -q 'traffic_explosions: a checked car exploded' "$LOG" || why="${why:+$why; }no checked car exploded"; fi
  if [ "${BOOM_WHICH:-3}" = 1 ]; then grep -q 'traffic_explosions: a wreck exploded' "$LOG" && why="${why:+$why; }a wreck no one checked exploded (Checked cars)"; fi
  if [ -n "${BOOM_NEAREST:-}" ]; then   # (the test reach: held within, or just outside, at every blast)
    NT=$(grep -c 'traffic_explosions: TEST: the race cars. reach' "$LOG")
    [ "$NT" -ge 1 ] || why="${why:+$why; }the test reach never set (no rival that could be caught at a blast)"
  fi
  if [ "${BOOM_NEAREST:-}" = out ]; then   # (just outside: no one caught)
    printf '%s' "$BS" | grep -q '; 0 race cars caught' || why="${why:+$why; }a rival caught though held just outside the reach"
  else
  case "${BOOM_RIVALS:-1}" in
    1) # Always: a rival caught; credited when the blast was a checked car's (a wreck no one checked has no checker)
       printf '%s' "$BS" | grep -q '; [1-9][0-9]* race cars caught' || why="${why:+$why; }no rival caught (Always)"
       if grep -q 'traffic_explosions: a checked car exploded .*, [1-9][0-9]* race cars* caught' "$LOG"; then
         printf '%s' "$BS" | grep -q ', [1-9][0-9]* takedowns' || why="${why:+$why; }a rival caught in a checked car's blast not credited"
       fi ;;
    2) printf '%s' "$BS" | grep -q '; 0 race cars caught' || why="${why:+$why; }a rival caught (Never)" ;;
  esac
  fi
  grep -q 'records word [0-9A-Fa-f]* (options[a-z0-9-]*-crashing-mass-traffic-explosions' "$LOG" || why="${why:+$why; }its records not kept apart"
  GOPT="${GOPT:-}; $(printf '%s' "$BS" | sed 's/native_play: traffic_explosions: //')"
fi
if [ "${SCENARIO:-race}" = camroll ]; then   # camroll1: the chase camera leaned into the turn (not with the row off)
  if printf '%s' "${ROLL_INI:-camera_roll = 2}" | grep -q 'camera_roll *= *0'; then
    grep -q '\[camroll\]' "$LOG" && why="${why:+$why; }the camera rolled with CAMERA ROLL off"
  else
    grep -q '\[camroll\] poll [0-9]*: player 1: the chase camera leans into a corner' "$LOG" || why="${why:+$why; }the chase camera did not lean into the turns"
  fi
fi
if [ "${SCENARIO:-race}" = finishcam ]; then   # finishcam1: the set pieces from the finish (not with the row on Game)
  if printf '%s' "${FINISH_INI:-finish_camera = 1}" | grep -q 'finish_camera *= *0'; then
    grep -q '\[finishcam\] poll [0-9]*: set piece' "$LOG" && why="${why:+$why; }the set pieces ran with FINISH CAMERA on Game"
  else
    grep -q '\[finishcam\] VDB.XML: 36 of 36 set-piece shots' "$LOG" || why="${why:+$why; }the set-piece shots not read from VDB.XML"
    grep -q '\[finishcam\] poll [0-9]*: set piece 1 shot 1 ' "$LOG" || why="${why:+$why; }no set piece at the finish"
    grep -q '\[finishcam\] poll [0-9]*: set piece 2 shot 3 ' "$LOG" || why="${why:+$why; }the set pieces did not move on"
  fi
fi
if [ "${SCENARIO:-race}" = boosttoggle ]; then   # the latch held R1 between the two taps (the reports the game got)
  grep -q '\[b3pad\] boost toggle: latched' "$LOG" || why="${why:+$why; }no boost latch"
  grep -q '\[b3pad\] boost toggle: released' "$LOG" || why="${why:+$why; }the boost latch not released"
  # (the first span R1 was held: from the first tap to the second, ~1400 VBlanks; or, when the race leaves the driving
  # context between them -- a crash's keys are the menus' -- to that VBlank, where the latch lets go by design: the
  # log's "keys: menus" there. Hold would give 10.)
  HELD=$(python3 -I - "$OUT/pads.txt" "$LOG" <<'PY'
import re, sys
spans, held, since = [], False, 0
for line in open(sys.argv[1]).read().split('\n')[1:]:
    f = line.split()
    if len(f) < 2 or not f[0].isdigit():
        continue
    v, b1 = int(f[0]), int(f[1][2:4], 16)
    if held:
        spans.append((since, v))
    held, since = (b1 & 8) == 0, v
menus = {int(m) for m in re.findall(r'native_play: VBlank (\d+): keys: menus', open(sys.argv[2], errors='replace').read())}
if not spans:
    print("0 none")
else:
    a, b = spans[0]
    print("%d %s" % (b - a, "context" if any(abs(b - m) <= 2 for m in menus) else "tap"))
PY
)
  HV=${HELD%% *}; HW=${HELD#* }
  if [ "$HW" = context ]; then
    [ "${HV:-0}" -ge 300 ] || why="${why:+$why; }R1 held for ${HV:-?} VBlanks before the driving context ended, not a latch"
  else
    [ "${HV:-0}" -ge 1300 ] && [ "${HV:-0}" -le 1500 ] || why="${why:+$why; }R1 held for ${HV:-?} VBlanks, not ~1400"
  fi
  HELD="$HV (until $([ "$HW" = context ] && echo "the driving context ended" || echo "the second tap"))"
  BOOST="; boost toggle: R1 held $HELD VBlanks from two 10-VBlank taps"
fi
PADL=""
if [ "${SCENARIO:-race}" = padlayout ]; then   # the reports the game read at each of the pad's presses
  grep -q "\[b3pad\] test pad: ${PAD:-xbox} " "$LOG" || why="${why:+$why; }no test pad"
  if [ "${PAD:-xbox}" = switch ]; then
    grep -q "\[b3controls\] .*(controller layout: player 1 nintendo," "$LOG" || why="${why:+$why; }no Nintendo layout in the log"
  fi
  PADV=$(python3 -I - "$OUT/pads.txt" "${PAD:-xbox}" "$LOG" <<'PY'
import re, sys
# (2026-12-20: on the race scenario's timeline, its presses come where the game's moments put them -- each
#  "moments: drift" line's shift from the moment it follows -- so a press scripted at v is read at v + that shift)
drift = []
for l in open(sys.argv[3], errors='replace'):
    m = re.search(r'moments: drift #\d+ \S+: VBlank (\d+) \(reference (\d+), ([+-]?\d+)\)', l)
    if m: drift.append((int(m.group(2)), int(m.group(3))))
drift.sort()
def shifted(v):
    d = 0
    for ref, dv in drift:
        if ref <= v: d = dv
    return v + d
rows = []
for line in open(sys.argv[1]).read().split('\n')[1:]:
    f = line.split()
    if len(f) >= 2 and f[0].isdigit():
        rows.append((int(f[0]), bytes.fromhex(f[1])))
def at(v):
    r = None
    for w, b in rows:
        if w <= v: r = b
    return r
NAMES = ["SELECT", "L3", "R3", "START", "UP", "RIGHT", "DOWN", "LEFT", "L2", "R2", "L1", "R1", "TRIANGLE", "CIRCLE", "CROSS", "SQUARE"]
def held(v):
    b = at(shifted(v))
    if b is None: return set(), 0x7F
    w = ~(b[0] | b[1] << 8) & 0xFFFF
    return {NAMES[i] for i in range(16) if w >> i & 1}, b[3]
xbox = sys.argv[2] != 'ps'
nin = sys.argv[2] == 'switch'   # the Nintendo layout: A (East) and B (South) by label
A, B = ("A (East)", "B (South)") if nin else ("A", "B")
want = [(15505, {"CROSS"}, "menus: East (A) confirms" if nin else "menus: South confirms")]
if xbox:
    want += [(21300, {"R1"}, "driving: %s boosts (not Cross; the throttle on the right stick)" % A),
             (21155, {"R2"}, "driving: %s is the Crashbreaker" % B),
             (21805, {"TRIANGLE"}, "pause menu: %s goes back" % B)]
else:
    want += [(21300, {"R1", "CROSS"}, "driving: R1 boosts, Cross accelerates"),
             (21135, {"CIRCLE", "CROSS"}, "driving: Circle the horn"),
             (21175, {"R2", "CROSS"}, "driving: R3 is the Crashbreaker"),
             (21805, {"TRIANGLE"}, "pause menu: Triangle goes back")]
bad, ok = [], []
for v, w, what in want:
    h, ry = held(v)
    if h != w: bad.append("%s at %d: %s, not %s" % (what, v, " ".join(sorted(h)) or "nothing", " ".join(sorted(w))))
    else: ok.append("%s (%d: %s)" % (what, v, " ".join(sorted(h))))
h, ry = held(21300)
if xbox and not ry < 0x7F: bad.append("driving: no throttle from the right trigger at 21300 (right stick y %02X)" % ry)
print(("FAIL " + "; ".join(bad)) if bad else ("PASS " + "; ".join(ok) + ("; RT throttle %02X" % ry if xbox else "")))
PY
)
  case "$PADV" in PASS*) PADL="; controller layout ${PAD:-xbox}: ${PADV#PASS }" ;; *) why="${why:+$why; }pad layout: ${PADV#FAIL }" ;; esac
fi
MUSIC=""
if [ "${SCENARIO:-race}" = music ]; then   # a custom song decoded, played by the music stream, its popup, samples mixed
  grep -q 'custom_music: VBlank [0-9]*: stream [0-9A-F]* plays' "$LOG" || why="${why:+$why; }no custom song played"
  grep -q 'custom_music: VBlank [0-9]*: popup: "' "$LOG" || why="${why:+$why; }no custom popup"
  S=$(grep -m1 -o 'custom_music: [0-9]* custom songs started, [0-9]* popups, [0-9]* frames mixed ([0-9.]* s), peak [0-9]*' "$LOG")
  echo "$S" | grep -q ' [1-9][0-9]* frames mixed .*peak [1-9]' || why="${why:+$why; }no custom samples mixed ($S)"
  MUSIC="; ${S#custom_music: }"
fi
if [ "${SCENARIO:-race}" = crashtraffic ] && [ "${B3NATIVE_CRASH_RAM_FIX:-1}" != 0 ]; then   # crashramfix
  grep -q 'crash_ram_fix: VBlank [0-9]*: vehicle [0-9A-F]* ([0-9]* kg) rammed on its own' "$LOG" ||
    why="${why:+$why; }no vehicle without a trailer rammed in the Crash junction (crash_ram_fix)"
fi
if [ "$ACH" = 1 ]; then   # records5 (above)
  # (its race first, by name: the race scenario's -- a shift in the menus shows here, not as an achievement not won)
  RCT=$(race_routes); RCL=$(grep -o 'laps [0-9]*, finish state' "$LOG" | tail -1 | awk '{print $2}' | tr -d ,)
  [ "$RCT" = "EU/C4_V2" ] && [ "$RCL" = 3 ] || why="${why:+$why; }$([ "$NEMACH" = 1 ] && echo nemesisach || echo achievements): raced ${RCT:-no race frame} (${RCL:-?} laps), expected EU/C4_V2, 3 laps"
  AF=$(ls "$OUT"/card/achievements/*.json 2>/dev/null | head -1)
  [ -n "$AF" ] || why="${why:+$why; }no achievements file written"
  ids="record_breaker clean_sweep"; [ "$NEMACH" = 1 ] && ids="payback grudge_match"   # (records6)
  locked=""   # (scencheck: the negative variants -- what must stay locked)
  [ "$NEMACH" = 0 ] && [ "${ACH_CRASH:-0}" = 1 ] && { ids="record_breaker"; locked="clean_sweep"; }
  if [ "$NEMACH" = 0 ] && [ "${ACH_RESTART:-0}" = 1 ]; then   # readfix (R8)
    ids="clean_sweep"
    grep -q 'achievements: player 1.s car crashed' "$LOG" || why="${why:+$why; }no crash before the restart (the variant's premise)"
    AGN=$(grep -c 'achievements: the race again' "$LOG")
    [ "$AGN" = 1 ] || why="${why:+$why; }the race again seen $AGN times, not once (the restart)"
  fi
  [ "$NEMACH" = 1 ] && [ "${NEM_OTHER:-0}" = 1 ] && { ids=""; locked="payback grudge_match"; }
  [ "$NEMACH" = 1 ] && ! grep -q 'nemesis: test seed: the nemesis moved\|nemesis: test seed: .* to slot' "$LOG" && why="${why:+$why; }the nemesis not seeded from the race's slot"
  # (the win the race's own, the crash variant's too: CLEAN SWEEP locked must come from the crash, not from a lost race)
  grep -q 'race_options: TEST: the last lap completed with the player first' "$LOG" || why="${why:+$why; }the last lap not completed with the player first (the race not finished in first place)"
  for id in $ids; do
    grep -q "achievements:   $id " "$LOG" || why="${why:+$why; }$id not unlocked"
    [ -n "$AF" ] && ! grep -q "\"$id\": \"[0-9-]*\"" "$AF" && why="${why:+$why; }$id not in $(basename "$AF")"
  done
  for id in $locked; do
    grep -q "achievements:   $id " "$LOG" && why="${why:+$why; }$id unlocked although it must not be ($([ "$NEMACH" = 1 ] && echo "another rival taken down" || echo "a crash in the race"))"
  done
  [ -n "$ids" ] && ! grep -q 'achievement popup drawn' "$LOG" && why="${why:+$why; }no achievement popup drawn"
  if [ "$NEMACH" = 1 ] && [ "${NEM_OTHER:-0}" != 1 ]; then
    grep -q 'achievement popup drawn (Payback)' "$LOG" || why="${why:+$why; }Payback's popup not drawn"
    grep -q 'achievement popup drawn (Grudge Match)' "$LOG" || why="${why:+$why; }Grudge Match's popup not drawn"
  fi
  ACHX="; achievements: $(grep -o 'achievements:   [a-z_]* "[^"]*"' "$LOG" | sed 's/achievements:   //' | paste -sd ',' -) in ${AF#$OUT/}"
fi
ROPT=""
if [ "$OPTM" = 1 ]; then   # optmouse (above)
  J=$(grep -a -o 'hover jump [0-9A-F]* row [0-9]* -> [0-9]*' "$LOG" | awk '{print $NF}' | tr '\n' ' ')
  [ "$J" = "2 4 " ] || why="${why:+$why; }the hovers jumped to rows '${J}', not 2 then 4 (TRACK, greyed, never)"
  P=$(grep -a -o 'menu mouse press [0-9A-F]*' "$LOG" | awk '{print $NF}' | tr '\n' ' ')
  [ "$P" = "00000020 00000080 " ] || why="${why:+$why; }the arrows pressed '${P}', not Right then Left alone"
  GOPT="${GOPT:-}; the mouse on SELECT OPTIONS: hover rows 2 and 4 (not the greyed TRACK), the value arrows Right and Left"
fi
if [ "${SCENARIO:-race}" = raceopts ]; then   # raceopts: the page's options taken by the race
  W=${RACEOPTS_WANT:-t0 l1 r0 d0}
  # (RACEOPTS_WANT may give the code's first fields only: options3's longer codes after them)
  grep -qE "native_play: VBlank [0-9]*: race options: the race takes $W[ a-z0-9]*: (records kept apart|counted \(EXTRAS COUNT FOR PROGRESS\))" "$LOG" || why="${why:+$why; }the race did not take $W"
  if [ "$EC" = 1 ]; then   # extrascount (above)
    if [ "$B3NATIVE_EXTRAS_COUNT" = 1 ]; then
      grep -q 'records word 8[0-9A-F]*8[0-9A-F]* (counted as the game.s own: EXTRAS COUNT FOR PROGRESS)' "$LOG" || why="${why:+$why; }the records word not counted"
      grep -qE 'not written|left as they were' "$LOG" && why="${why:+$why; }records or the profile's counts held back"
      grep -q '\[save\] profile 1 saved' "$LOG" || why="${why:+$why; }the profile not saved (the race did not count)"
      ROPT_EC="; EXTRAS COUNT FOR PROGRESS on: the race counted, records written, the profile saved"
    else
      grep -q "the record kinds [0-9]* not written" "$LOG" || why="${why:+$why; }the records not held back with the row off"
      grep -q 'records_router: a race with its records kept apart: it counts for the profile' "$LOG" || why="${why:+$why; }the race did not count for the profile (records1)"
      grep -q 'left as they were' "$LOG" && why="${why:+$why; }the profile's counts held back (records1)"
      grep -q '\[save\] profile 1 saved' "$LOG" || why="${why:+$why; }the profile not saved (the race did not count: records1)"
      ROPT_EC="; EXTRAS COUNT FOR PROGRESS off: records kept apart, progress counted, the profile saved"
    fi
  fi
  SE=$(grep -m1 -o 'race options: a SINGLE EVENT stage (mode [0-9], [0-9]* AI cars, options [^)]*)' "$LOG")
  [ -n "$SE" ] || why="${why:+$why; }no Single Event stage logged"
  L=$(echo "$W" | sed 's/.* l\([0-9]*\) .*/\1/')
  if [ "$L" != 0 ]; then
    grep -q "race_options: the race's laps $L (the track's [0-9]*)" "$LOG" || why="${why:+$why; }the stage's laps not $L"
  fi
  case "$W" in t0*)   # Traffic Off: the race cars only (the player and the stage's AI cars)
    NC=$(( $(echo "$SE" | sed -n 's/.*, \([0-9]*\) AI cars,.*/\1/p') + 1 ))
    for q in 10700 11500; do
      grep -q "shot poll $q .* race, route .*, $NC vehicles" "$LOG" || why="${why:+$why; }traffic in race shot $q (Off: not $NC vehicles)"
    done ;;
  esac
  case "$W" in *m1*)   # gearbox: TRANSMISSION Manual: the player's car in manual; a SHIFT key press reached the game
    grep -q "gearbox: TRANSMISSION Manual: the player's car [0-9A-F]* in manual" "$LOG" || why="${why:+$why; }the player's car not in manual"
    if grep -q '\[b3pad\] shift up' "$LOG"; then
      grep -q 'gearbox: shift up (gear' "$LOG" || why="${why:+$why; }a SHIFT UP press did not reach the game"
    fi ;;
  esac
  case "$W" in *e1*)   # elim1: TIMED ELIMINATION On (RACEOPTS_MODE=3): the timer put the last car out at 24 s
    grep -q 'single_eliminator: TIMED ELIMINATION at 24.00 s of race time' "$LOG" || why="${why:+$why; }no timed elimination at 24 s"
    grep -q 'single_eliminator: timed elimination 1: car' "$LOG" || why="${why:+$why; }no car put out by the timer" ;;
  esac
  ROPT="; race options $W (${SE#race options: })$(grep -m1 -o "the race's laps [0-9]* (the track's [0-9]*)" "$LOG" | sed 's/^/; /')${ROPT_EC:-}"
fi
if [ "${SCENARIO:-race}" = morerivalselim ]; then   # an Eliminator after RACE's RIVALS 7: the game's frame
  grep -q 'single_eliminator: the race is an ELIMINATOR' "$LOG" || why="${why:+$why; }no ELIMINATOR race"
  grep -q 'more_rivals: AI car [0-9]*: car id' "$LOG" && why="${why:+$why; }AI cars past the game's 5 in an Eliminator"
  ROPT="; an ELIMINATOR after RIVALS 7: $(grep -m1 -o 'more_rivals: an ELIMINATOR keeps[^(]*' "$LOG" || echo 'RIVALS reset by the page')"
fi
if [ "${SCENARIO:-race}" = morerivals ]; then   # MORE RIVALS: the cars, the records word, the grid
  R=${MR_RIVALS:-7}
  [ "$(grep -c 'more_rivals: AI car [0-9]*: car id' "$LOG")" = $((R - 5)) ] || why="${why:+$why; }not $((R - 5)) AI cars past the game's"
  grep -qE "records word [0-9A-F]* \(options(-[a-z0-9]+)*-rivals-$R\)" "$LOG" || why="${why:+$why; }records word not options-...-rivals-$R"
  G=$(grep -m1 'more_rivals: grid check' "$LOG")
  echo "$G" | grep -q ": PASS ($((R + 1)) cars)" || why="${why:+$why; }grid check: ${G:-none}"
  if [ "${MR_TRAFFIC_OFF:-0}" = 1 ]; then   # the renderer drew every race car (and no traffic)
    for q in 10700 11500; do
      grep -q "shot poll $q .* race, route .*, $((R + 1)) vehicles" "$LOG" || why="${why:+$why; }race shot $q: not $((R + 1)) vehicles ($(grep -o "shot poll $q [^)]*vehicles" "$LOG" | head -1))"
    done
  fi
  ROPT="; $((R + 1)) cars (RIVALS $R), ${G#more_rivals: }"
fi
NOWP=""
if [ "${SCENARIO:-race}" = nowplaying ]; then   # both songs' popups given to the display, in order
  grep -q 'now_playing: VBlank [0-9]*: popup: "First Song" / "Some Band" / "Some Album"' "$LOG" || why="${why:+$why; }no popup of the first song"
  grep -q 'now_playing: VBlank [0-9]*: popup: "Caf.* Second Song" / "Another Band" / "Test Player"' "$LOG" || why="${why:+$why; }no popup of the second song"
  # musicskip: the race's music skip went to the other app (the file reader's commands), the game's song kept
  grep -q 'now_playing: VBlank [0-9]*: the music skip goes to the other music app: next song' "$LOG" || why="${why:+$why; }the music skip did not go to the other app"
  grep -q 'now_playing: VBlank [0-9]*: the player took the skip' "$LOG" || why="${why:+$why; }the player was not told (no command done)"
  [ "$(cat "$OUT/now_playing.txt.commands" 2>/dev/null)" = next ] || why="${why:+$why; }the commands file does not say next once"
  NOWP="; other music apps: skip sent ($(grep -o 'the music skip goes to the other music app' "$LOG" | wc -l) press); $(grep -c 'now_playing: VBlank [0-9]*: popup:' "$LOG") popups (VBlanks $(grep -o 'now_playing: VBlank [0-9]*: popup' "$LOG" | grep -o '[0-9]*' | paste -sd, -))"
fi
if [ "$ULK" = 1 ]; then   # unlockall (above)
  RC=$(grep -o "the RIVAL rows' cars: [0-9]* of 67 unlocked" "$LOG" | tail -1 | grep -o '[0-9]* of 67')
  if [ "${UL_OFF:-0}" = 1 ]; then
    grep -q 'unlock_all: UNLOCK EVERYTHING on' "$LOG" && why="${why:+$why; }UNLOCK EVERYTHING on with the switch off"
    [ "${RC%% *}" -lt 67 ] 2>/dev/null || why="${why:+$why; }the new profile's own cars not locked (${RC:-no list})"
    ULX="; UNLOCK EVERYTHING off (the before): the new profile's own unlocks, cars $RC"
  else
    grep -q 'unlock_all: UNLOCK EVERYTHING on' "$LOG" || why="${why:+$why; }UNLOCK EVERYTHING never on"
    [ "$RC" = "67 of 67" ] || why="${why:+$why; }not every car open to the RIVAL rows (${RC:-no list})"
    ULX="; UNLOCK EVERYTHING on: cars $RC"
    UM=$(grep -o 'unlock_all: a race with UNLOCK EVERYTHING: an\{0,1\} [A-Za-z][A-Za-z ]*$' "$LOG" | head -1 | sed 's/.*EVERYTHING: //')
    # (UL_EXPECT_EVENT: the event's kind, e.g. "a Crash junction" picked from a region's event list)
    [ -n "${UL_EXPECT_EVENT:-}" ] && [ "$UM" != "$UL_EXPECT_EVENT" ] && why="${why:+$why; }the event ${UM:-unknown}, not $UL_EXPECT_EVENT"
    ULX="$ULX; ${UM:-event kind unknown} on $(grep -a -o 'race, route [^,]*' "$LOG" | head -1 | sed 's|.*TRACKS/||')"
  fi
  if [ "${UL_ROUTE:-worldtour}" = worldtour ]; then
    if [ "${UL_OFF:-0}" = 1 ]; then
      grep -q '\[save\] profile 1 saved' "$LOG" || why="${why:+$why; }the profile not saved after the event (switch off)"
      ULX="$ULX; the event counted and the profile saved"
    else
      grep -q 'unlock_all: a race with UNLOCK EVERYTHING: the profile.s progress, medals and unlocks left as they were' "$LOG" || why="${why:+$why; }the race counted for the profile"
      grep -q 'records word [0-9A-F]* (options[^)]*-unlock-everything' "$LOG" || why="${why:+$why; }the records word without -unlock-everything"
      grep -q 'achievements:   [a-z_]* "' "$LOG" && why="${why:+$why; }an achievement unlocked"
      if cmp -s "$UL_CARD/profile-1.sav" "$OUT/card/profile-1.sav"; then ULX="$ULX; the card's profile file unchanged (cmp)"
      else why="${why:+$why; }the card's profile file changed"; fi
      MD=$(grep -c 'unlock_all: a race with UNLOCK EVERYTHING: its medal' "$LOG")
      ULX="$ULX; the race not counted (no progress / medal / achievements; medal calls held: $MD), records $(grep -o 'records word [0-9A-F]* ([^)]*-unlock-everything[^)]*)' "$LOG" | tail -1)"
    fi
  fi
  ROPT="${ROPT:-}$ULX"
fi
if [ "${SCENARIO:-race}" = chooserivals ]; then   # each slot as PC SETTINGS chose it (4 and 5: the game's pick)
  CR=$(grep -o "race_options: RIVALS' CARS Chosen: .*" "$LOG" | head -1)
  # (CR_FRESH=1: Tuned Muscle and the Trash Truck locked in the profile's unlock table, as a new profile has them
  # (B3NATIVE_TEST_LOCK_CARS=13,66): their slots the game's pick, and the RIVAL rows offered neither; Compact Type 1 chosen)
  WANTS=("1 chosen car 13 paint 4 -> [0-9a-f]*/4" "2 chosen car 0 paint -1" "3 chosen car 66 paint -1" "4 the game's car -1" "5 the game's car -1")
  [ "${CR_FRESH:-0}" = 1 ] && WANTS=("1 the game's (not unlocked) car 13 paint 4" "2 chosen car 0 paint -1" "3 the game's (not unlocked) car 66" "4 the game's car -1" "5 the game's car -1")
  for want in "${WANTS[@]}"; do
    printf '%s' "$CR" | grep -q "$want" || why="${why:+$why; }RIVALS' CARS Chosen: no \"$want\" (${CR:-no Chosen line})"
  done
  if [ "${CR_FRESH:-0}" = 1 ]; then
    UL=$(grep -o "the RIVAL rows' cars: [0-9]* of 67 unlocked ([0-9 ]*)" "$LOG" | tail -1)
    [ -n "$UL" ] || why="${why:+$why; }no unlocked list given to the RIVAL rows"
    for locked in 13 66; do printf '%s' "$UL" | grep -qw "$locked" && why="${why:+$why; }car $locked offered by the RIVAL rows on a new card"; done
    printf '%s' "$UL" | grep -qw 0 || why="${why:+$why; }car 0 not offered on a new card"
    ROPT="${ROPT:-}; RIVALS' CARS Chosen (13 and 66 locked as a new profile has them) (the game's pick, not offered), 0 chosen; $UL"
  else
    ROPT="${ROPT:-}; RIVALS' CARS Chosen: slots 1-3 as chosen, 4-5 the game's"
  fi
fi
# aicrash3: STRICT=1 -- a hook set the hook table refused (a feature or port fix left out of the game) fails the check
if [ "${STRICT:-0}" = 1 ] && grep -q '^hook_table: REFUSED' "$LOG"; then
  why="${why:+$why; }a hook set was refused: $(grep -m1 '^hook_table: REFUSED' "$LOG" | cut -c21-200)"
fi
# ... and so does a feature that gave up before installing because a row it needs is not native
if [ "${STRICT:-0}" = 1 ] && grep -q '^hook_table: NOT INSTALLED' "$LOG"; then
  why="${why:+$why; }a feature was not installed: $(grep -m1 '^hook_table: NOT INSTALLED' "$LOG" | cut -c34-200)"
fi
if [ "$LANEWALK" = 1 ]; then   # lanewalk (above): the AI lane walk's rule decided at least once
  grep -q 'lane_null_road: .*not drivable' "$LOG" || why="${why:+$why; }lanewalk: the lane walk never reached a lane with no road"
fi
if [ "$PLAYERPATH" = 1 ]; then   # playerpath (above): each window switch seen, and the save dated by the console clock given
  grep -q "\[b3live\] offscreen: the window's workers on" "$LOG" || why="${why:+$why; }playerpath: the window's workers not on"
  grep -q 'native_play: extras [0-9A-F]* ' "$LOG" || why="${why:+$why; }playerpath: no extras word from the settings file"
  grep -q 'custom_music: ' "$LOG" || why="${why:+$why; }playerpath: the music folder not read"
  ST="$(dirname "$NP")/save_tool"; [ -x "$ST" ] || ST=build/save_tool
  [ -x "$ST" ] || make -s build/save_tool >/dev/null 2>&1
  if [ -f "$OUT/card/profile-1.sav" ] && "$ST" info "$OUT/card/profile-1.sav" > "$OUT/sav.txt" 2>&1; then
    # (the card keeps the console's time; the date shown may be a day either side of the clock's UTC date)
    u=${PLAYERPATH_RTC%%,*}
    d=$(grep -o '^BASLUS-21050  ([0-9-]*' "$OUT/sav.txt" | grep -o '[0-9-]*$')
    ok=0; for k in -1 0 1; do [ "$d" = "$(date -u -d "@$((u + 86400 * k))" +%Y-%m-%d)" ] && ok=1; done
    [ "$ok" = 1 ] || why="${why:+$why; }playerpath: the save dated ${d:-none}, not the console clock's $(date -u -d "@$u" +%Y-%m-%d)"
    PPSAVE=" save dated $d"
  else
    why="${why:+$why; }playerpath: no readable profile-1.sav"
  fi
  PPW=$(grep -c 'written on a worker' "$LOG")
  echo "race_check: playerpath: saves on the save worker: $PPW (card_service: $(grep -c 'card_service: VBlank [0-9]*: the save' "$LOG")), crashes' sparks on the worker, music live;${PPSAVE:-}"
fi
if [ -z "$why" ]; then
  echo "race_check: PASS race $ROUTE reached and driven to VBlank $VBL; last windows ${RATE} VBlanks/s; $FB$MUSIC$NOWP$ROPT$BOOST$PADL$RUMB$GOPT${ACHX:-}${VU0:+; $VU0} (log $LOG)"
  exit 0
fi
echo "race_check: FAIL $why (log $LOG)"
exit 1
