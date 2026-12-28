#!/bin/bash
# online_press_check.sh -- the online screens pressed the way players press them: a button twice at once, two buttons in
# a row, a seeded random masher. Two copies (Ben hosts and invites Ann, as online_pkgcheck.sh's step 7, whose race it
# runs: its RACE_HOLD -- both copies -- and RACE_HOLD_BEN -- the host's -- carry the presses). Not a pass/fail of step 7
# (the presses change its flow): each case is judged from the copies' logs.
#
# Usage: B3_GAME_DIR=<game> SAVES=<saves> [LD_LIBRARY_PATH=...] tools/native/online_press_check.sh <native_play> <out> <case>...
#   ROOT=<a tree whose tools/ the run uses> (default: this one); SEED=<n> (the masher's; default: the case's number)
#   cases:
#     results2     RESULTS: Cross twice, 3 VBlanks apart (both copies)
#     resultsback  RESULTS: Cross, then Triangle 2 VBlanks later
#     score2       the Crash score page (MODE=2 Team Crush, 3, 4): Cross twice, 3 apart (the host)
#     scoreback    the Crash score page: Back, then Cross
#     mash-results the masher from RESULTS on (both copies, the same sequence: RACE_HOLD is both copies')
#     mash-score   the masher from the Crash score page on (MODE as above)
#     mash-band    the masher from the pre-race band on, through the race's load (MODE: 0 Race)
#     mash-band1   the same, the host's masher without Leave (no Esc, no Triangle), the joiner's with it (its seed + 100)
#     mash-band0   the same, both copies' without Leave
#     scorereplay  the Crash score page: Triangle (Replay, in Double Impact), then Cross three times 15 s later (the host)
#     (mash-results takes MODE too: 0 Race by default, 1 Road Rage; the Crash kinds, MODE 2+, hold Cross from the band)
#     mash-room-noleave / mash-roomhost-noleave: the ROOM's masher without Esc and Triangle (no leave question): the
#                  joiner's ROOM, the host's rematch ROOM, kept up under the presses
#     mash-results-ann: the joiner's RESULTS alone mashed, the host pressing nothing (his RESULTS up to its countdown)
#     mash-band-noleave / mash-band-noleave-ann: the band's masher without Esc and Triangle on the host / the joiner, the
#                  other copy held 8 s as its race load begins (SLOW_OTHER) so the band stays up
#     mash-room    the masher in the ROOM (both copies: from the ROOM screen up, before the host starts; the host's own
#                  group comes after step 7's start presses, so in effect the joiner's ROOM)
#     mash-roomhost the masher in the host's ROOM: his group armed after the race's start, so his rematch ROOM, Ann joining
#     results-stay / score-stay / room-stay (the joiner's) / roomhost-stay (the host's rematch ROOM) / hub-stay: the masher
#                  without the keys that leave its screen for its first 1800 VBlanks, then the whole set (in addition to
#                  the cases above, whose leaving keys found the most)
#     open-options / open-create / open-friends / open-card (one copy; FRIEND_PUB) / open-roomopts / open-gamesettings
#                  (the host's rematch ROOM) / open-roomopts-ann (hers): fixed keys open the sub-screen, then the masher
#                  without Back for 1800 VBlanks, then every key
#     pause-host / pause-joiner: the masher from 1200 VBlanks after the band (in the race: Esc, the pause menu), MODE
#     results-countdown: Ann still driving (no AI); Ben's Cross on RESULTS, YES (the countdown), Cross (Cancel), Cross and YES
#                  again (online_pkgcheck's q_cancel), then the stay masher on his RESULTS
#     chat-room / chat-roomkbd-paste / chat-results: the chat opened and typed into (a pad's chat keyboard; the keyboard with
#                  paste) while the screen under it goes on (the race found, RESULTS closing)
#     mash-hub-noleave: one copy, the HUB and every screen it opens mashed about 3 minutes with every key, the HUB's own
#                  Back held (B3NATIVE_TEST_HUB_NO_BACK), three made-up friends (one hosting): our screens up throughout
#     mash-hub     one copy (race_check's onlinehub, local only): the masher from the HUB screen on, in HUB_ROUNDS short
#                  runs (default 6) from the main menu, each with the next seed (HUB_PRESSES a round, default 150;
#                  HUB_VBLANKS, default 26000); once a round leaves ONLINE its presses go on wherever it is
# The ports: online_pkgcheck.sh's own free block (its lock), or PKG_PORT_BASE from the caller.
# FAIL lines: a copy crashed or ended before its VBlank limit; a transit "given up" (its 1800 VBlanks out); a copy that
# joined the race making "the same game made again" after its RESULTS (two-copy runs only); YES to the game's "Are you
# sure you want to quit?" (312) and then "the same game made again" before the next race; a question asked again within 5
# VBlanks of its answer; a results or score page still up 30 s after a press made with everyone finished. A "cover" /
# "NOT COVERED" line a masher case: how long it pressed on its own screen (under 600 VBlanks: not covered, neither ok
# nor FAIL; the last line counts them with their numbers); a 60 s window (3600 VBlanks) with three presses or more in
# the menus (not while driving: "keys: driving"; not once the masher has left ONLINE, where the offline menus log
# nothing) and no reaction at all (no line of the online UI, no page, no sound);
# each case's presses and seed are in <out>/<case>/presses.txt (native_play logs each press: "key N down (on an event)").
set -u
NP=$1; OUT=$2; shift 2
ROOT=${ROOT:-$(cd "$(dirname "$0")/../.." && pwd)}
NP=$(realpath "$NP"); mkdir -p "$OUT"; OUT=$(realpath "$OUT")
HERE=$(cd "$(dirname "$0")" && pwd)

# keys (SDL scancodes, the default bindings: input_keys.cpp): Z Cross, C Triangle, X Circle, V Square, arrows, Esc Start,
# Enter (Cross), T (the ROOM's chat)
mash() {   # mash <event> <seed> <presses> [wait] [noleave] [stay keys] [stay VBlanks]: one key group, armed on <event>
  # noleave=1: never Esc or Triangle (the band's Leave); stay keys (e.g. 29,40,6,41): left out for the first stay VBlanks
  # (a "stay" variant: the screen kept up), then the whole set
  python3 - "$1" "$2" "$3" "${4:-120}" "${5:-0}" "${6:-}" "${7:-0}" <<'EOF'
import random, sys
ev, seed, n, wait, noleave = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]), sys.argv[5] == "1"
stay_keys = {int(k) for k in sys.argv[6].split(",") if k}
stay = int(sys.argv[7])
r = random.Random(seed)
keys = [29, 6, 27, 25, 82, 81, 80, 79, 41, 40, 23, 29, 29, 6, 81, 82]   # (Cross, Triangle and the d-pad weighted)
if noleave: keys = [k for k in keys if k not in (41, 6)]   # (the band's Leave: Esc; Triangle too, to be sure)
kept = [k for k in keys if k not in stay_keys] or keys
t = wait
out, last = [f"{ev}:{wait}:{r.choice(kept if stay_keys else keys)}"], None
for i in range(1, n):
    staying = bool(stay_keys) and t < stay
    if i % 45 == 0 and not noleave and not staying:   # (a stuck corner -- options, chat, a keyboard -- left: Triangle, Triangle, Esc's pause answered by Triangle)
        out += ["+40:6", "+40:6", "+40:6"]
        t += 120
        continue
    pool = kept if staying else keys
    k = last if last is not None and last in pool and r.random() < 0.15 else r.choice(pool)   # (the same button again, sometimes)
    gap = r.choice([2, 3, 4, 6, 8, 12, 20, 30, 45, 60, 90]) if r.random() < 0.6 else r.randint(2, 90)
    out.append(f"+{gap}:{k}")
    t += gap
    last = k
print(",".join(out))
EOF
}

chat() {   # chat <event> <seed> <presses> <wait> pad|kbd: the chat opened and typed into while the screen under it goes on
  # pad (B3NATIVE_TEST_PAD=xbox on that copy): R1 the chat keyboard, its d-pad and A, Start sends, Y gives up, R1 again;
  # kbd: T, Ctrl+V (B3NATIVE_TEST_CLIPBOARD's text), Backspace, Enter sends, Esc cancels, T again
  python3 - "$1" "$2" "$3" "$4" "$5" <<'EOF'
import random, sys
ev, seed, n, wait, kind = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
r = random.Random(seed)
if kind == "pad":
    out = [f"{ev}:{wait}:1034"]
    pool = [1035, 1036, 1037, 1038] * 5 + [1024] * 5 + [1030] * 2 + [1027] * 2 + [1034] * 2
    gaps = (4, 40)
else:
    out = [f"{ev}:{wait}:23"]
    pool = ["paste"] * 5 + [40] * 3 + [41] * 2 + [23] * 3 + [42] * 2 + [82, 81, 80, 79]
    gaps = (6, 60)
for i in range(1, n):
    k = r.choice(pool)
    g = r.randint(*gaps)
    out += [f"+{g}:224:1", "+10:25", "+20:224:0"] if k == "paste" else [f"+{g}:{k}"]
print(",".join(out))
EOF
}

# cover <log> <copy> <screen>: how long the masher pressed on the screen its case is named for (from its first press to its
# last, the screen up); under 600 VBlanks: NOT COVERED
cover() {
  local up down
  case $3 in
    results) up='RESULTS up'; down='RESULTS closed' ;;
    score)   up='the Crash score page: the game.s own, drawn'; down='loading screen up|RESULTS up|the pre-race band up' ;;
    band)    up='the pre-race band up'; down='the pre-race band closed|leave mid-load: out of the race' ;;   # (not "keys: driving": this copy's own load ends with the band still up, waiting for the others)
    room)    up='the ROOM screen up'; down='the ROOM screen closed' ;;
    hub)     up='the HUB screen opened'; down='\\] VBlank [0-9]+: out of ONLINE' ;;   # (the hub and the screens it opens)
    options) up='QUICK OPTIONS opened'; down='QUICK OPTIONS closed' ;;
    create)  up='CREATE GAME opened'; down='CREATE GAME closed' ;;
    friends) up='FRIENDS \\(screen\\) opened'; down='FRIENDS \\(screen\\) closed' ;;
    card)    up='the event "friend-options"'; down='FRIENDS \\(screen\\) (opened|closed)|the HUB screen opened' ;;
    roomopts) up='the room.s OPTIONS opened'; down='the room.s OPTIONS closed' ;;
    gamesettings) up='the event "create"'; down='CREATE GAME closed|the ROOM screen up' ;;
    race)    up='keys: driving'; down='keys: menus' ;;   # (the race itself, its pause menu included)
    *) return ;;
  esac
  awk -v w="$2" -v scr="$3" -v up="$up" -v down="$down" '
    function vb(s) { if (match(s, /VBlank [0-9]+/)) return substr(s, RSTART + 7, RLENGTH - 7) + 0; return -1 }
    match($0, /the event "[^"]+": group [0-9]+.s [0-9]+ key/) { split(substr($0, RSTART, RLENGTH), t, /[^0-9]+/); if (t[3] + 0 >= 50) armed = 1 }
    armed && /key [0-9]+ down \(on an event\)/ { v = vb($0); if (p0 == "") p0 = v; pl = v }
    $0 ~ up { v = vb($0); if (v >= 0 && !on) { on = 1; s0 = v } }
    $0 ~ down { v = vb($0); if (v >= 0 && on) { on = 0; iv[++n] = s0 " " v } }
    END { if (p0 == "") { print "  NOT COVERED " w ": the masher never pressed"; exit }
          if (on) iv[++n] = s0 " " pl + 1
          for (i = 1; i <= n; i++) { split(iv[i], b, " "); a = b[1] > p0 ? b[1] : p0; e = b[2] < pl + 1 ? b[2] : pl + 1; if (e > a) tot += e - a }
          print (tot >= 600 ? "  cover " : "  NOT COVERED ") w ": " scr " mashed " tot + 0 " VBlanks (presses from VBlank " p0 " to " pl ")" }' "$1"
}

judge() {   # judge <case dir> [<screen> <copies the masher ran in>]: the FAIL / ok lines for its copies' logs
  local d=$1 f w
  for f in "$d"/pkg/rm_ben/native_play.log "$d"/pkg/rm_ann/native_play.log "$d"/pkg/hub_ben/native_play.log; do
    [ -f "$f" ] || continue
    w=$(basename "$(dirname "$f")")
    if grep -qa '^crash: \|^fatal' "$f"; then echo "  FAIL $w: crashed: $(grep -a -m1 '^fatal\|^crash: signal' "$f" | cut -c1-220)"
    elif grep -qa 'main: ended (QUIT GAME)' "$f"; then echo "  note $w: the masher took QUIT GAME on the main menu (out of ONLINE): the run ended there"
    elif ! grep -qa 'VBlank limit reached' "$f"; then echo "  FAIL $w: ended before its VBlank limit (last: $(grep -a '^native_play: VBlank [0-9]*:' "$f" | tail -1 | cut -c1-90))"
    else echo "  ok   $w: ran to its end"; fi
    # (poolfix, tools/native/scene_pool.h: the menus' object pool never lower on arriving at a page than the visit before,
    #  never empty)
    #  (the arrival straight after a race -- reached by "ONLINE at once (after a race)" -- compared with post-race arrivals
    #   only: it holds fewer objects than a usual visit)
    awk -v w="$w" '/ONLINE at once \(after a race\)/ { post = 1 }
      /screen closed|a message opened|row [0-9]+ chosen|QUICK MATCH: looking|CREATE GAME:/ { if (match($0, /VBlank [0-9]+/)) lc = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
      match($0, /the network.s host id -?[0-9]+, this player.s id -?[0-9]+/) { split(substr($0, RSTART, RLENGTH), q, /[^0-9-]+/); role = (q[2] + 0 >= 0 && q[2] == q[3]) ? "host" : "joiner" }
      match($0, /the menus. object pool: [0-9]+ of [0-9]+ free on arriving at .*/) {
        s = substr($0, RSTART, RLENGTH); split(s, t, " "); n = t[5] + 0; sub(/.* free on arriving at /, "", s)
        if (post) { s = s " (after a race)"; post = 0 }
        if (s ~ /^the ROOM/) s = s " as " role
        if (match($0, /VBlank [0-9]+/)) { av = substr($0, RSTART + 7, RLENGTH - 7) + 0; if (lc && av - lc <= 12 && av >= lc) next }   # (read while our screen changed: not a visit of its own)
        if ((s in last) && n < last[s]) { print "  FAIL " w ": the menus. object pool leaks (on arriving at " s ": " n " free, " last[s] " the visit before)"; exit }
        last[s] = n }' "$f"
    grep -qa 'has no free object left' "$f" && echo "  FAIL $w: $(grep -a -m1 -o 'CGt2dScene::ConstructObject: the 2D scene .* has no free object left ([^)]*)' "$f")"
    if grep -qa 'ONLINE at once: given up after' "$f"; then echo "  FAIL $w: a transit given up: $(grep -a -m1 'ONLINE at once: given up after' "$f" | cut -c1-120)"; fi
    # (two-copy runs only: a joiner of the race -- the host id not its own since its last join -- never makes "the same
    # game" again, since whoever takes over the host there is alone. With three or more, a joiner who took over mid-race
    # with others still there is the host at the race's end and may.)
    [ "$(ls "$d"/pkg/rm_*/native_play.log 2>/dev/null | wc -l)" = 2 ] && awk -v w="$w" '
      /the network.s host id -1,/ { joined = 0 }
      match($0, /the network.s host id [0-9]+, this player.s id [0-9]+/) { split(substr($0, RSTART, RLENGTH), t, /[^0-9]+/); if (t[2] != t[3]) joined = 1 }
      /RESULTS up/ { was_joiner = joined }
      /REMATCH: the same game made again/ && was_joiner { print "  FAIL " w ": a joiner of the race made the game again: " substr($0, 1, 110); exit }' "$f"
    # (YES to the game's "Are you sure you want to quit?" (312) ends as Leave: no "same game" before the next race; a
    # question asked again within 5 VBlanks of its own answer: the press that answered it opened it again)
    # (a results or score page still up 30 s after a press made with everyone finished: held, no button working)
    awk -v w="$w" -v scr="${2:-}" -v who=" ${3:-} " '
      function vb(s) { if (match(s, /VBlank [0-9]+/)) return substr(s, RSTART + 7, RLENGTH - 7) + 0; return -1 }
      /RESULTS up|the Crash score page: the game.s own, drawn/ { if (!pg) { pg = 1; done = ($0 ~ /Crash score/); pr = -1; what = ($0 ~ /Crash score/) ? "the score page" : "RESULTS" } }
      match($0, /THE RACE: [0-9]+ OF [0-9]+ FINISHED/) { split(substr($0, RSTART, RLENGTH), t, /[^0-9]+/); if (pg && t[2] + 0 > 0 && t[2] == t[3]) done = 1 }
      /RESULTS closed|loading screen up|the pre-race band up/ { pg = 0 }
      # (a go-on key only -- Enter, Space, Cross / pad A -- and none while the on-screen keyboard takes typed text or the
      #  pad is withheld from the game, a key of our screen still down; RESULTS judged on its host: To the room from a
      #  joiner is her ready, the page staying up until the host goes on)
      /the on-screen keyboard takes typed text/ { kbd = 1 } /the on-screen keyboard no longer takes typed text/ { kbd = 0 }
      /pad withheld from the game/ { held = 1 } /pad back to the game/ { held = 0 }
      match($0, /the network.s host id -?[0-9]+, this player.s id -?[0-9]+/) { split(substr($0, RSTART, RLENGTH), t, /[^0-9-]+/); joiner = (t[2] + 0 >= 0 && t[2] != t[3]) }
      pg && done && pr < 0 && !kbd && !held && !(joiner && what == "RESULTS") && /key (29|40|44|1024) down \(on an event\)/ { pr = vb($0) }
      # (a press the page answered -- the state of RESULTS or the end-of-race stage of the score page changing -- ends that wait: only
      #  a press left unanswered 30 s FAILs; a masher bouncing the page between its stages is not a held page)
      match($0, /the end-of-race stage [0-9]+/) { st = substr($0, RSTART, RLENGTH); if (pg && pr >= 0 && laststage != "" && st != laststage && vb($0) > pr) { pr = -1; answered = 1 } laststage = st }
      pg && pr >= 0 && /the results page.s state [0-9]+ -> [0-9]+/ && vb($0) > pr { pr = -1; answered = 1 }
      pg && pr >= 0 && !told && (v = vb($0)) > pr + 1800 { print "  FAIL " w ": " what " still up 30 s after a press with everyone finished (pressed at VBlank " pr ", still up at " v ")"; told = 1 }
      /RESULTS up|the Crash score page: the game.s own, drawn/ { seenpg = 1 } done { seendone = 1 }
      END { if ((scr == "results" || scr == "score") && index(who, " " w " ") && seenpg && seendone && !(joiner && scr == "results") && pr < 0 && !answered && !told)
              print "  NOT COVERED " w ": no go-on press on " (scr == "score" ? "the score page" : "RESULTS") " with everyone finished" }' "$f"
    awk -v w="$w" '
      function vb(s) { if (match(s, /VBlank [0-9]+/)) return substr(s, RSTART + 7, RLENGTH - 7) + 0; return -1 }
      BEGIN { closed = -1 }
      /keys: driving/ { quit = 0 }
      match($0, /the game.s question [0-9]+ \(type/) { split(substr($0, RSTART, RLENGTH), t, /[^0-9]+/); q = t[2] }
      /the player answered YES/ && q == 312 { quit = 1; at = vb($0) }
      /REMATCH: the same game made again/ && quit { print "  FAIL " w ": YES to quitting (312, VBlank " at ") and then the game made again: " substr($0, 1, 100); quit = 0 }
      match($0, /\] VBlank [0-9]+: a message: ".*"/) { text = "plain " substr($0, RSTART, RLENGTH) }   # (a plain message open: its close answers no question)
      /\] VBlank [0-9]+: a message closed/ { closed = vb($0); closed_text = text }
      match($0, /a message \(a question\): ".*"/) { text = substr($0, RSTART, RLENGTH); v = vb($0)
        if (text == closed_text && closed >= 0 && v - closed <= 5 && !(text in told)) { told[text] = 1
          print "  FAIL " w ": a question asked again " v - closed " VBlank(s) after its answer (VBlank " v "): " substr(text, 1, 90) } }' "$f"
    awk -v w="$w" '
      function vb(s) { if (match(s, /VBlank [0-9]+/)) return substr(s, RSTART + 7, RLENGTH - 7) + 0; return -1 }
      /keys: driving/ { drv = 1 } /keys: menus/ { drv = 0 }
      # (the pre-race band closed: the race on, its keys the car -- no "keys: driving" comes again after the band; off at
      #  RESULTS, a score page, a load, the way back after the race)
      /the pre-race band closed/ { drv = 1 }
      /RESULTS up|the Crash score page: the game.s own|loading screen up|ONLINE at once \(after a race\)/ { drv = 0 }
      /\] VBlank [0-9]+: out of ONLINE/ { out = 1 } /the ONLINE page|the HUB screen opened/ { out = 0 }
      /key [0-9]+ down \(on an event\)/ && !drv && !out { v = vb($0); if (v >= 0) p[int(v / 3600)]++ }
      /^\[online-ui\]|^\[online-guard\]|menu page|^native_play: VBlank [0-9]+: (sound|the event)|loading screen/ { v = vb($0); if (v >= 0) a[int(v / 3600)]++ }
      END { bad = ""; for (k in p) if (p[k] >= 3 && !(k in a)) bad = bad " " k * 3600 "-" (k + 1) * 3600
            print (bad == "" ? "  ok   " : "  FAIL ") w ": " (bad == "" ? "a reaction in every minute with presses" : "presses and no reaction in VBlanks" bad) }' "$f"
  done
  for w in ${3:-}; do [ -f "$d/pkg/$w/native_play.log" ] && cover "$d/pkg/$w/native_play.log" "$w" "$2"; done
  for f in "$d"/pkg/rm_ben/native_play.log "$d"/pkg/rm_ann/native_play.log; do   # (the end as each copy saw it: read with the other's)
    [ -f "$f" ] && echo "  note $(basename "$(dirname "$f")"): $(grep -a '\[online-ui\]\|\[online-guard\]' "$f" | grep -v 'selection bar\|corner indicator\|sound ' | tail -1 | cut -c1-170)"
  done
}

run_race() {   # run_race <case> <mode> <both copies' groups> <the host's groups> [<screen> <copies mashed> [<the joiner's groups>]]
  local c=$1 mode=$2 both=$3 host=$4 scr=${5:-} who=${6:-} ann=${7:-} d=$OUT/$1   # (ANN_ENV / BEN_ENV: one copy's test env)
  rm -rf "$d"; mkdir -p "$d"
  printf 'case %s mode %s\nboth: %s\nhost: %s\njoiner: %s\n' "$c" "$mode" "$both" "$host" "$ann" > "$d/presses.txt"
  local ai=1 env=""
  [ "$mode" != 0 ] && env="B3NATIVE_ONLINE_TEST_MODE=$mode"
  if [ "$mode" -ge 2 ]; then ai=0; both="band:300:29:1${both:+,$both}"; fi   # (the Crash kinds: Cross held; 1 Road Rage: the AI drives)
  # SLOW_OTHER=<copy> (rm_ben / rm_ann): that copy held SLOW_S seconds (8) as its race load begins -- a slower computer:
  # the band stays up on the other, mashed, copy (the link's own patience is 10 s of silence)
  local sp=""
  if [ -n "${SLOW_OTHER:-}" ]; then
    ( L="$d/pkg/$SLOW_OTHER/native_play.log"
      for i in $(seq 1 14400); do grep -qa 'loading screen up (kind 2)' "$L" 2>/dev/null && break; sleep 0.25; done
      for pid in $(pgrep -f "offscreen-live $d/pkg/$SLOW_OTHER/shots" 2>/dev/null); do
        ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' || continue
        kill -STOP $pid && echo "($SLOW_OTHER's native_play $pid held ${SLOW_S:-8} s as its race load began)" >> "$d/slow.txt"
        sleep ${SLOW_S:-8}; kill -CONT $pid
      done ) &
    sp=$!
  fi
  ( cd "$ROOT" && STEPS=7 PKG_ENV="$env" RACE_AI=$ai RACE_HOLD="$both" RACE_HOLD_BEN="$host" RACE_HOLD_ANN="$ann" \
      PKG_ANN_EXTRA="${ANN_ENV:-}" PKG_BEN_EXTRA="${BEN_ENV:-}" \
      RACE_VBLANKS=${RACE_VBLANKS:-60000} tools/native/online_pkgcheck.sh "$NP" "$d/pkg" > "$d/pkg.out" 2>&1 )
  [ -n "$sp" ] && { wait $sp 2>/dev/null; [ -s "$d/slow.txt" ] && sed 's/^/  note /' "$d/slow.txt" || echo "  FAIL $c: the slow copy was never held (its race load not seen)"; }
  echo "== $c (mode $mode): step 7's own verdict: $(tail -1 "$d/pkg.out" | cut -c1-120)"
  judge "$d" "$scr" "$who"
}

# hub_keys <dir>: a key folder for the hub's no-leave cases -- two friends (the second hosting at an address nobody answers:
# its JOIN fails to a message) and one player met but not a friend (RECENT's ADD); the copy's own key made at its start
hub_keys() {
  mkdir -p "$1"
  printf '%s\n' "# Burnout 3 friends: their player keys, and the names and numbers last seen for them" \
    "friend 1111111111111111111111111111111111111111111111111111111111111111 Bea 1111 1798073312" "friend 2222222222222222222222222222222222222222222222222222222222222222 Cal 2222 1798073312" \
    "recent ab33333333333333333333333333333333333333333333333333333333333333 Dee 3333 1798073312" > "$1/friends.txt"
}
FAKE_FRIENDS="1111111111111111111111111111111111111111111111111111111111111111@127.0.0.1:9,2222222222222222222222222222222222222222222222222222222222222222@127.0.0.1:9/h"
run_hub() {   # run_hub <case> [<opening keys> <the masher's moment> <screen>]: one copy a round, the masher armed on the HUB
  # screen's first opening (or, after fixed opening keys, on a sub-screen's moment: HUB_ENV for one more variable)
  local c=$1 open=${2:-} ev=${3:-hub} scr=${4:-hub} r f keys d
  rm -rf "$OUT/$c"
  [ -n "${HUB_KEYS:-}" ] && hub_keys "$OUT/$c/keys"   # (the hub's no-leave cases: friends to see)
  for r in $(seq 1 "${HUB_ROUNDS:-6}"); do
    d=$OUT/$c/r$r; mkdir -p "$d/pkg"
    keys=${open:+$open,}$(mash "$ev" $((s + r - 1)) "${HUB_PRESSES:-150}" 60 0 "${HUB_STAY_KEYS:-}" "${HUB_STAY:-0}")
    printf 'case %s round %s (one copy, onlinehub; seed %s)\nhub: %s\n' "$c" "$r" $((s + r - 1)) "$keys" > "$d/presses.txt"
    ( cd "$ROOT" && [ -n "${HUB_ENV:-}" ] && export ${HUB_ENV}   # (HUB_ENV: one or more NAME=value, spaces between)
      SCENARIO=onlinehub STRICT=1 VBLANKS=${HUB_VBLANKS:-26000} FE_SHOTS=100 B3NATIVE_KEYS_ON="$keys" \
        tools/native/race_check.sh "$NP" "$d/pkg/hub_ben" > "$d/pkg.out" 2>&1 )
    echo "== $c round $r (seed $((s + r - 1))): race_check's own verdict: $(grep -a 'race_check: [PF]' "$d/pkg.out" | tail -1 | cut -c1-120)"
    judge "$d" "$scr" hub_ben
    f=$d/pkg/hub_ben/native_play.log
    if [ -n "${HUB_NOLEAVE:-}" ] && [ -f "$f" ]; then   # (mash-hub-noleave: the hub or a screen of ours up throughout)
      grep -qa 'held 600 VBlanks with no screen of ours' "$f" && echo "  FAIL hub_ben: held with no screen of ours ($(grep -a -m1 'held 600 VBlanks' "$f" | sed 's/.*VBlank \([0-9]*\).*/VBlank \1/'))" || echo "  ok   hub_ben: never held without a screen of ours"
      grep -qa 'the safety net' "$f" && echo "  FAIL hub_ben: the safety net needed: $(grep -a -m1 'the safety net' "$f" | sed 's/.*the safety net/the safety net/' | cut -c1-100)" || echo "  ok   hub_ben: no safety net"
      grep -qa '\] VBlank [0-9]*: out of ONLINE' "$f" && echo "  FAIL hub_ben: out of ONLINE (a way to the main menu not held): $(grep -a -B3 -m1 '\] VBlank [0-9]*: out of ONLINE' "$f" | head -3 | tr '\n' ' ' | cut -c1-160)" || echo "  ok   hub_ben: stayed in ONLINE"
    fi
    [ -f "$f" ] && echo "  note hub_ben: the HUB opened $(grep -ac 'the HUB screen opened' "$f") time(s), out of ONLINE $(grep -ac '\] VBlank [0-9]*: out of ONLINE' "$f") time(s); last: $(grep -a '\[online-ui\]\|\[online-guard\]' "$f" | grep -v 'selection bar\|corner indicator\|sound ' | tail -1 | cut -c1-150)"
  done
}

cases() {
n=0
for c in "$@"; do
  n=$((n + 1)); s=${SEED:-$n}; m=${MODE:-2}
  case "$c" in
    results2)    run_race $c 0 "results:300:29,+3:29" "" ;;
    resultsback) run_race $c 0 "results:300:29,+2:6" "" ;;
    score2)      run_race $c $m "" "crash-score:250:29:0,+60:29,+3:29" ;;
    scoreback)   run_race $c $m "" "crash-score:250:29:0,+60:6,+4:29" ;;
    scorereplay) run_race $c $m "" "crash-score:250:29:0,+60:6,+900:29,+60:29,+60:29" ;;
    mash-results) run_race $c ${MODE:-0} "$(mash results "$s" 160)" "" results "rm_ben rm_ann" ;;
    mash-score)  run_race $c $m "" "crash-score:250:29:0,$(mash crash-score "$s" 160 | cut -d, -f2-)" score rm_ben ;;
    mash-band)   run_race $c 0 "$(mash band "$s" 120 30)" "" band "rm_ben rm_ann" ;;
    mash-band1)  run_race $c 0 "" "$(mash band "$s" 120 30 1)" band "rm_ben rm_ann" "$(mash band $((s + 100)) 120 30)" ;;
    mash-band0)  run_race $c 0 "$(mash band "$s" 120 30 1)" "" band "rm_ben rm_ann" ;;
    # (the band mashed without its leave keys -- no Esc, no Triangle -- while the other copy loads slowly (held 8 s), so
    #  the band stays up 600+ VBlanks under the presses: the host's band, the joiner's band)
    mash-band-noleave) SLOW_OTHER=rm_ann run_race $c 0 "" "$(mash band "$s" 120 30 1)" band rm_ben ;;
    mash-band-noleave-ann) SLOW_OTHER=rm_ben run_race $c 0 "" "" band rm_ann "$(mash band "$s" 120 30 1)" ;;
    mash-room)   run_race $c 0 "$(mash room "$s" 120 60)" "" room "rm_ben rm_ann" ;;
    mash-roomhost) run_race $c 0 "" "$(mash room "$s" 120 60)" room rm_ben ;;
    # (the ROOM mashed without its leave keys -- no Esc, no Triangle: the leave question never asked -- so it stays up
    #  600+ VBlanks under the presses: chat, OPTIONS, the settings, the rows; the joiner's ROOM, the host's rematch ROOM)
    mash-room-noleave) RACE_START_WAIT=1500 run_race $c 0 "" "" room rm_ann "$(mash room "$s" 200 60 1)" ;;   # (the host starts 1500 VBlanks after her ROOM: 600+ mashed)
    mash-roomhost-noleave) run_race $c 0 "" "$(mash room "$s" 200 60 1)" room rm_ben ;;
    # (the joiner's RESULTS alone: her masher there, the host pressing nothing -- his RESULTS up to its own countdown)
    mash-results-ann) run_race $c 0 "" "" results rm_ann "$(mash results "$s" 160 120 1)" ;;   # (no Esc, no Triangle: her RESULTS not left by the masher)
    mash-hub)    run_hub $c ;;
    # (sub-screens: fixed opening keys, then the masher without Back -- Triangle, Esc, Backspace, Circle -- for 1800
    #  VBlanks, then every key; one round each unless HUB_ROUNDS)
    open-options) HUB_ROUNDS=${HUB_ROUNDS:-1} HUB_STAY_KEYS=6,41,42,27 HUB_STAY=1800 run_hub $c "hub:600:27" options options ;;
    open-create) HUB_ROUNDS=${HUB_ROUNDS:-1} HUB_STAY_KEYS=6,41,42,27 HUB_STAY=1800 run_hub $c "hub:600:81,+300:29" create create ;;
    open-friends) HUB_ROUNDS=${HUB_ROUNDS:-1} HUB_STAY_KEYS=6,41,42,27 HUB_STAY=1800 run_hub $c "hub:600:81,+50:81,+50:81,+50:81,+150:29" friends friends ;;
    open-card)   HUB_ROUNDS=${HUB_ROUNDS:-1} HUB_STAY_KEYS=6,41,42,27 HUB_STAY=1800 \
                 HUB_ENV="B3NATIVE_ONLINE_FRIEND_AT=${FRIEND_PUB:?FRIEND_PUB: a public key, for example the text of keys/ann/pub in a kept run}@127.0.0.1:9" \
                 run_hub $c "hub:600:81,+50:81,+50:81,+50:81,+150:29,friends:150:29" friend-options card ;;   # (a friend who is not there)
    open-roomopts) run_race $c 0 "" "room:300:27,$(mash room-options "$s" 200 60 0 6,41,42,27 1800)" roomopts rm_ben ;;   # (the host's rematch ROOM)
    open-gamesettings) run_race $c 0 "" "room:300:27,room-options:200:81,+50:81,+50:81,+150:40,$(mash create "$s" 200 60 0 6,41,42,27 1800)" gamesettings rm_ben ;;
    open-roomopts-ann) run_race $c 0 "" "" roomopts rm_ann "room#2:300:27,$(mash room-options "$s" 200 60 0 6,41,42,27 1800)" ;;   # (her rematch ROOM)
    # (Esc / Start in the race and its pause menu mashed, W9 / W13; MODE as the other race cases)
    pause-host)  run_race $c ${MODE:-0} "" "$(mash band "$s" 120 1200)" race rm_ben ;;
    pause-joiner) run_race $c ${MODE:-0} "" "" race rm_ann "$(mash band "$s" 120 1200)" ;;
    hub-stay)    HUB_STAY_KEYS=29,40,6,41,27 HUB_STAY=1800 run_hub $c ;;
    # (the HUB and every screen it opens mashed, about 3 minutes, every key -- the HUB's own Back held (a check switch), so
    #  ONLINE is never left that way; three made-up friends, one hosting at an address nobody answers)
    # (the same, opened on a screen first -- FRIENDS, RECORDS, TWO-PLAYER MODES, MY PROFILE: the rows the masher alone rarely
    #  reaches -- then mashed from there, every key, the HUB's own Back held)
    mash-hub-noleave-friends|mash-hub-noleave-records|mash-hub-noleave-twoplayer|mash-hub-noleave-profile)
                 case $c in *friends) o="hub:600:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+30:81,+30:81,+30:81,+30:81,+60:29"; ev=friends ;; *records) o="hub:600:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+30:81,+30:81,+30:81,+30:81,+30:81,+30:81,+60:29"; ev=records ;; *twoplayer) o="hub:600:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+30:81,+30:81,+30:81,+30:81,+30:81,+30:81,+30:81,+60:29"; ev=twoplayer ;; *) o="hub:600:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+30:81,+30:81,+30:81,+30:81,+30:81,+60:29"; ev=options ;; esac
                 HUB_KEYS=1 HUB_NOLEAVE=1 HUB_ROUNDS=${HUB_ROUNDS:-1} HUB_PRESSES=${HUB_PRESSES:-330} HUB_VBLANKS=${HUB_VBLANKS:-31000} \
                 HUB_ENV="B3NATIVE_TEST_HUB_NO_BACK=1 B3NATIVE_ONLINE_KEY_DIR=$OUT/$c/keys B3NATIVE_ONLINE_FRIEND_AT=$FAKE_FRIENDS" \
                 run_hub $c "$o" $ev hub ;;
    mash-hub-noleave) HUB_KEYS=1 HUB_NOLEAVE=1 HUB_ROUNDS=${HUB_ROUNDS:-1} HUB_PRESSES=${HUB_PRESSES:-330} HUB_VBLANKS=${HUB_VBLANKS:-31000} \
                 HUB_ENV="B3NATIVE_TEST_HUB_NO_BACK=1 B3NATIVE_ONLINE_KEY_DIR=$OUT/$c/keys B3NATIVE_ONLINE_FRIEND_AT=$FAKE_FRIENDS" \
                 run_hub $c ;;   # (the hub on top: no Cross / Enter into a row, no Back, no OPTIONS)
    results-countdown) RACE_AI_ANN=0 run_race $c 0 "" "results:300:29,ask:60:29,+600:29,+600:29,ask:60:29,$(mash file=/dev/null "$s" 120 600 0 29,40,6,41 1800)" results rm_ben ;;   # (online's q_cancel, then the host's RESULTS kept up)
    results-stay) run_race $c ${MODE:-0} "$(mash results "$s" 200 20 0 29,40,6,41 1800)" "" results "rm_ben rm_ann" ;;
    score-stay)  run_race $c $m "" "crash-score:250:29:0,$(mash crash-score "$s" 200 60 0 29,40,6,41 1800 | cut -d, -f2-)" score rm_ben ;;
    room-stay)   run_race $c 0 "" "" room rm_ann "$(mash room "$s" 200 60 0 6,41,27,23 1800)" ;;   # (the ROOM on top: no Back / Esc, OPTIONS, chat)
    roomhost-stay) run_race $c 0 "" "$(mash room "$s" 200 60 0 6,41,27,23 1800)" room rm_ben ;;
    chat-room)   ANN_ENV=B3NATIVE_TEST_PAD=xbox run_race $c 0 "" "" "" "" "$(chat room "$s" 80 100 pad)" ;;   # (the race found under Ann's chat)
    chat-roomkbd-paste) ANN_ENV=B3NATIVE_TEST_CLIPBOARD=gg_from_the_masher run_race $c 0 "" "" "" "" "$(chat room "$s" 60 100 kbd)" ;;
    chat-results) ANN_ENV=B3NATIVE_TEST_PAD=xbox BEN_ENV=B3NATIVE_TEST_PAD=xbox run_race $c ${MODE:-0} "$(chat results "$s" 60 20 pad)" "" ;;
    *) echo "online_press_check: unknown case $c"; exit 2 ;;
  esac
  echo "   (seed $s; presses in $OUT/$c/presses.txt)"
done
}
cases "$@" | tee "$OUT/press_out.txt"
nf=$(grep -c '^  FAIL ' "$OUT/press_out.txt"); nok=$(grep -c '^  ok ' "$OUT/press_out.txt")
nc=$(grep -c '^  NOT COVERED ' "$OUT/press_out.txt")
cov=$(grep '^  NOT COVERED ' "$OUT/press_out.txt" | sed 's/^  NOT COVERED //; s/ mashed / /; s/ VBlanks.*//; s/: /: /' | paste -sd ';' -)
echo "online_press_check: $nf FAIL, $nc NOT COVERED${cov:+ ($cov)}, $nok ok"
