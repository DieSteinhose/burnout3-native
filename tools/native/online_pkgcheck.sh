#!/bin/bash
# online_pkgcheck.sh: every scriptable step of an online test package, each outcome read from the copies' logs (not
# race_check's PASS alone). Two players on this machine, Ben (the host) and Ann (the ports below); Max for
# the one-copy steps. Offscreen, at most two native_play at a time.
#
# Usage: B3_GAME_DIR=<game> SAVES=<saves dir> [LD_LIBRARY_PATH=<SDL / pulse libs>] \
#        tools/native/online_pkgcheck.sh [native_play (build/native_play)] [out dir (build/pkgcheck)]
#   the ports: a block of 1000 of this run's own, its copies 10 apart (Ann base, Ben +10, Max +20; each copy's game socket
#   its port + 1 + its player index; the LAN beacon +40, the DHT node +41; a port taken, the game moves +100, up to five
#   times: chains running at once never meet) -- the first block from 20100 no other run holds
#   (2026-12-23: below 32768 -- Linux hands its own outgoing ports out from 32768 to 60999, and one took a copy's port)
#   (a lock in $TMPDIR, held while this run and its copies live), or PKG_PORT_BASE;
#   STEPS="1 2 ..." (all): only those steps; step 6 runs only when a local `wrangler dev` of services/b3-lobby answers
#   on 127.0.0.1:8787. Steps 7 and 8 race to the end: RACE_LAPS (1) laps, RACE_VBLANKS (80000) each copy (~15 minutes; an AI race that crashes a lot runs long). Keys (players, friends) live in
#   <out>/keys and are made on the first run.
set -u
BIN=${1:-build/native_play}
OUT=${2:-build/pkgcheck}
# the verdict (2026-12-22: the run printed FAIL lines and still exited 0): the run itself in an inner copy of
# this script, its output kept; then the FAIL lines counted, a last line "online_pkgcheck: PASS ..." or "... FAIL (n)",
# and exit 1 on any FAIL (or when the inner run itself failed)
# (2026-12-23: a STEPS name that is no step, or a run in which no step ran, is a FAIL -- "STEPS=midband", a part of the
#  midload step, once passed with nothing run)
if [ -z "${PKG_INNER:-}" ]; then
  mkdir -p "$OUT"
  # (2026-12-24: a block another run is in -- its LAN beacon, its run id -- is never shared: two runs on 27000
  #  saw each other's games and none. A block given by PKG_PORT_BASE is locked for this run, as a block this script
  #  picks itself is, and its ports must be free; else not started)
  if [ -n "${PKG_PORT_BASE:-}" ]; then
    LOCKD=${TMPDIR:-/tmp}/b3_pkgcheck_ports; mkdir -p "$LOCKD"
    exec 9>"$LOCKD/$PKG_PORT_BASE"
    flock -n 9 || { echo "online_pkgcheck: FAIL port block $PKG_PORT_BASE in use by another run: not started" | tee "$OUT/pkgcheck.txt"; exit 1; }
    for p in $PKG_PORT_BASE $((PKG_PORT_BASE + 10)) $((PKG_PORT_BASE + 20)) $((PKG_PORT_BASE + 40)) $((PKG_PORT_BASE + 41)); do
      if ss -Hlun "sport = :$p" 2>/dev/null | grep -q .; then echo "online_pkgcheck: FAIL port $p in use: not started" | tee "$OUT/pkgcheck.txt"; exit 1; fi
    done
  fi
  rm -f "$OUT/steps_ran"
  # (the block's lock is this outer run's alone: the run and its background loops get no copy of it -- a loop still alive
  #  for its last half second after the run ended held the block, and the next run on it was refused)
  PKG_INNER=1 bash "$0" "$@" 9>&- 2>&1 | tee "$OUT/pkgcheck.txt" 9>&-
  rc=${PIPESTATUS[0]}
  known=" $(grep -o 'want [0-9a-z]*' "$0" | cut -d' ' -f2 | sort -u | tr '\n' ' ') "
  for s in ${STEPS:-1}; do
    case "$known" in *" $s "*) ;; *) echo "  FAIL STEPS names '$s': no such step" | tee -a "$OUT/pkgcheck.txt" ;; esac
  done
  [ -s "$OUT/steps_ran" ] || echo "  FAIL no step ran (STEPS=${STEPS:-all})" | tee -a "$OUT/pkgcheck.txt"
  nf=$(grep -c '^ *FAIL\|: FAIL ' "$OUT/pkgcheck.txt")
  nok=$(grep -c '^ *ok ' "$OUT/pkgcheck.txt")
  if [ "$nf" -gt 0 ] || [ "$rc" -ne 0 ]; then
    echo "online_pkgcheck: FAIL ($nf FAIL line(s), $nok ok; the run's own exit $rc; STEPS=${STEPS:-all})"
    exit 1
  fi
  echo "online_pkgcheck: PASS ($nok ok, 0 FAIL; STEPS=${STEPS:-all})"
  exit 0
fi
: "${B3_GAME_DIR:?B3_GAME_DIR: the game files}" "${SAVES:?SAVES: the memory card saves}"
export B3_GAME_DIR SAVES
# (2026-12-17: two runs' ports never the same -- menus' m2 had Ann's joiner socket on Ben's port, and the host's
#  game asked the lobby to put her out every 2 VBlanks)
if [ -n "${PKG_PORT_BASE:-}" ]; then BASE=$PKG_PORT_BASE
  [ "$BASE" -le 65400 ] || { echo "online_pkgcheck: FAIL PKG_PORT_BASE=$BASE: its ports (to BASE+80) must stay under 65536"; exit 1; }
else
  LOCKD=${TMPDIR:-/tmp}/b3_pkgcheck_ports; mkdir -p "$LOCKD"; BASE=""
  for b in $(seq 20100 1000 29100); do
    exec 9>"$LOCKD/$b"
    if flock -n 9; then BASE=$b; break; fi
    exec 9>&-
  done
  [ -n "$BASE" ] || { echo "online_pkgcheck: no free block of ports (20100..29999)"; exit 1; }
fi
PA=$BASE PB=$((BASE + 10)) PM=$((BASE + 20)) BEACON=$((BASE + 40)) DHTP=$((BASE + 41))
echo "online_pkgcheck: ports $BASE.. (Ann $PA, Ben $PB, Max $PM, beacon $BEACON, DHT $DHTP)"
STEPS=${STEPS:-1 2 2b 3 4 4r 5 5f kick port iso midload 6 7 7j acc 8 9}
LAN=$(ip -4 route get 192.0.2.1 | grep -o 'src [0-9.]*' | cut -d' ' -f2)
case "$OUT" in /*) K=$OUT/keys ;; *) K=$PWD/$OUT/keys ;; esac   # (an absolute OUT: a Windows exe's run on a Windows drive)
mkdir -p "$K/ben" "$K/ann" "$K/max"
# (a run with a network sim that delays, jitters or loses -- in PKG_ENV, a copy's PKG_*_EXTRA or step 2's host: every copy
#  paced from 19000 unless its step paces it itself -- the sims hold real milliseconds: an unpaced copy runs 10 times game
#  time, so 80 ms of delay would be a second of its game)
SIM_DELAY_RE='B3NATIVE_ONLINE_(LINK_)?SIM=[^ ]*(delay|jitter|loss|hotspot|badwifi|far|stall)'
SIMSET=0; echo "${PKG_ENV:-} ${PKG_ANN_EXTRA:-} ${PKG_BEN_EXTRA:-} ${PKG_MAX_EXTRA:-} ${PKG_LINK_SIM_MORE:+B3NATIVE_ONLINE_LINK_SIM=$PKG_LINK_SIM_MORE}" | grep -qE "$SIM_DELAY_RE" && SIMSET=1
COMMON="B3NATIVE_ONLINE_BEACON_PORT=$BEACON B3NATIVE_ONLINE_TEST_RUN=$BASE B3NATIVE_ONLINE_LOG_CODES=1 B3NATIVE_TRAFFIC_BODY_WATCH=1 B3NATIVE_PAGE_LOG=1 ${PKG_ENV:-}"   # (the run's id in every 'W' ask: two runs never see each other's games)   # (PKG_ENV: more env words for every copy, as B3NATIVE_ARENA_CHECK=1)

# the run's mode (PKG_ENV's B3NATIVE_ONLINE_TEST_MODE; 0, a Race, without it): steps pick their moment by it (W34) --
# RESULTS in a Race (0) and Road Rage (1), the score pages in the Crush modes (2-4)
PKG_MODE=$(printf '%s' "${PKG_ENV:-}" | grep -o 'B3NATIVE_ONLINE_TEST_MODE=[0-9]*' | head -1 | cut -d= -f2); PKG_MODE=${PKG_MODE:-0}
# (the Crush modes: no AI driver -- a car the AI drives records no crash replay, and Party Crash's turn logic then starts
#  the turn again every 18 VBlanks, its page flickering and taking no press: no game of a player's. Cross held from the
#  pre-race band instead, the car driving straight on; RACE_AI=1 there is refused)
case $PKG_MODE in
  2|3|4)
    if [ "${RACE_AI:-0}" = 1 ] || [ "${RACE_AI_ANN:-0}" = 1 ]; then
      echo "online_pkgcheck: FAIL RACE_AI=1 in a Crush mode (mode $PKG_MODE): the AI driver records no crash replay, the round never ends as a player's"; exit 1
    fi
    RACE_AI=0; RACE_HOLD=${RACE_HOLD-band:300:29:1} ;;
esac
# the race's end pressed as a player would (W31): RESULTS' To the room (Race, Road Rage); on the score pages the band's
# held Cross let go first (a key already down is no press), then each page's own: Team Crush -- Continue, Cross held
# again for the next round, Triangle (Backspace: Quit To Lobby; Esc does nothing there); Double Impact -- Cross once
# everyone is done (both cars driven straight on are done as the page comes; a press before it is lost) and again on
# its second stage; Party Crash -- Continue once its
# Cross is on (274 VBlanks in), Continue To Lobby on the standings. Party Crash and Double Impact on both copies (each
# waits for the others' Continue)
case $PKG_MODE in
  0|1) MODE_PRESS="results:900:29"; MODE_PRESS_ANN="" ;;
  2) MODE_PRESS="crash-score:30:29:0,+570:29,+150:29:1,crash-score:30:29:0,+570:42"; MODE_PRESS_ANN="" ;;
  3) MODE_PRESS="crash-score:30:29:0,+270:29,+300:29"; MODE_PRESS_ANN="$MODE_PRESS" ;;
  *) MODE_PRESS="crash-score:30:29:0,+370:29,+600:29"; MODE_PRESS_ANN="$MODE_PRESS" ;;
esac

ok() { if grep -qa "$2" "$1"; then echo "  ok   $3"; else echo "  FAIL $3 (no '$2' in $1)"; fi; }
# after <log> <key> <line> <what>: <line> after the case's own key line (both plain text); none <log> <key> <line> <what>:
# no <line> after it (both extended regexes). No key line -- an empty or missing log too: the case did not run, a FAIL
# (2026-12-23: the start's own lines, or a log with nothing in it, never count for a case)
after() {
  [ -s "$1" ] || { echo "  FAIL $4: the case did not run (no log $1)"; return; }
  local r
  r=$(awk -v w="$4" -v kp="$2" -v p="$3" 'index($0, kp) && !k { k = 1; next } k && index($0, p) { f = 1 }
       END { if (!k) print "  FAIL " w ": the case did not run (no \"" kp "\")"; else print (f ? "  ok   " : "  FAIL ") w }' "$1" 2>/dev/null)
  # (2026-12-24: a text written as a regex -- "player.s" for "player's" -- never matches as plain text: its FAIL would look
  #  like the game's. Not found as text but found as a valid regex: said so)
  case "$r" in
    "  FAIL"*)
      local t
      for t in "$2" "$3"; do
        grep -qaF -- "$t" "$1" && continue
        printf '' | grep -qE -- "$t" 2>/dev/null; [ $? = 2 ] && continue   # (not a valid regex: today's message)
        grep -qaE -- "$t" "$1" && { echo "  FAIL $4: key looks like a regex (\"$t\" is not in the log as text, but matches as a regex)"; return; }
      done ;;
  esac
  echo "$r"
}
# (how soon, on Ben's clock: the two copies' race loads line them up -- both paced at 59.94 Hz from PACE_FROM; Ben's
#  "gone" line has no VBlank of its own: the last one before it)
quit_to_gone() {   # quit_to_gone <quitter's log> <host's log> <who>
  # (the computer's own clock in both lines -- "goodbye said ... [wall N]" and "gone (its goodbye) [wall N]", ms: the copies
  #  run on one machine; their VBlank counts drift apart under load and cannot measure a second)
  local a=$(grep -a 'goodbye said to .* \[wall [0-9]*\]' "$1" | head -1 | sed 's/.*\[wall \([0-9]*\)\].*/\1/')
  local b=$(grep -a 'gone (its goodbye) \[wall [0-9]*\]' "$2" | head -1 | sed 's/.*\[wall \([0-9]*\)\].*/\1/')
  if [ -z "$a" ] || [ -z "$b" ]; then echo "  FAIL $3: the case did not run (goodbye ${a:-?}, gone ${b:-?})"; return; fi
  local d=$(( (b - a + 10000000) % 10000000 ))
  [ $d -le 1000 ] && echo "  ok   $3: gone $d ms after the goodbye (1000 at most)" || echo "  FAIL $3: gone $d ms after the goodbye (1000 at most)"
}
# hold_port <port> <seconds> <what>: a UDP socket holds <port> for the step (HOLD its pid); its bind checked -- a port
# another program already has is no test of ours: "did not run", a FAIL, and the step's own checks skipped
hold_port() {
  local f="$OUT/hold_$1.bound"; rm -f "$f"; HOLD=""
  python3 -c "import socket,sys,time; s=socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 0); s.bind(('0.0.0.0', int(sys.argv[1]))); open(sys.argv[3], 'w').close(); time.sleep(int(sys.argv[2]))" "$1" "$2" "$f" 2>/dev/null &
  HOLD=$!
  local i; for i in $(seq 1 50); do [ -e "$f" ] && return 0; kill -0 $HOLD 2>/dev/null || break; sleep 0.1; done
  kill $HOLD 2>/dev/null; wait $HOLD 2>/dev/null; HOLD=""
  echo "  FAIL $3: did not run: the port $1 was not ours to hold"; return 1
}
# car_ids <log> <who>: the race's car pictures (car_picture_guard.h, --strict): this copy's own car the same full 64-bit
# id in its first and second race (split by "RESULTS closed"), never a high half of zero, and no picture NOT FOUND
car_ids() {
  [ -s "$1" ] || { echo "  FAIL $2: the case did not run (no log $1)"; return; }
  awk -v w="$2" '/RESULTS closed/ { r++ } /the race.s car picture: slot/ && match($0, /own car [0-9A-F]+/) { c = substr($0, RSTART + 8, RLENGTH - 8); i = r + 0; if (!(i in own)) own[i] = c }
       /the race.s car picture: .*(NOT FOUND|has no picture)/ { nf++ }
       END { if (!(0 in own) || !(1 in own)) { print "  FAIL " w ": the car pictures of two races not logged (a build before the car picture guard?)"; exit }
             ok = own[0] == own[1] && substr(own[0], 1, 8) != "00000000" && !nf
             print (ok ? "  ok   " : "  FAIL ") w ": the own car " own[0] " in race 1, " own[1] " in race 2" (nf ? ", " nf " picture(s) NOT FOUND" : "") }' "$1"
}
none() {
  [ -s "$1" ] || { echo "  FAIL $4: the case did not run (no log $1)"; return; }
  awk -v w="$4" -v kp="$2" -v p="$3" '$0 ~ kp && !k { k = 1; next } k && $0 ~ p { f = 1 }
       END { if (!k) print "  FAIL " w ": the case did not run (no \"" kp "\")"; else print (f ? "  FAIL " : "  ok   ") w }' "$1" 2>/dev/null
}
# quiet_hub <log> <key> <who>: after the case's key line (an extended regex), its next own hub ("mark hub") stays free of
# the game's "connection lost" question (box 2868) for 4000 VBlanks -- the copy must run that long past it (2026-12-24: a
# way to the own lobby that left the game's lobby client on a refused or half-made session raised it ~3600 VBlanks on)
quiet_hub() {
  [ -s "$1" ] || { echo "  FAIL $3: no lost-connection box on the hub: the case did not run (no log $1)"; return; }
  awk -v w="$3" -v kp="$2" '
    function vb(   m) { if (match($0, /VBlank [0-9]+/)) return substr($0, RSTART + 7, RLENGTH - 7) + 0; return -1 }
    { v = vb(); if (v > last) last = v }
    $0 ~ kp && !k { k = 1; next }
    k && !h && /online guard: mark hub at VBlank/ { h = v; next }
    h && /the game.s box 2868/ && v >= h && v <= h + 4000 && !bad { bad = $0 }
    END {
      if (!k) { print "  FAIL " w ": no lost-connection box on the hub: the case did not run (no \"" kp "\")"; exit }
      if (!h) { print "  FAIL " w ": no lost-connection box on the hub: no own hub after the key"; exit }
      if (bad != "") { print "  FAIL " w ": the game asked about a lost connection " (vb2(bad) - h) " VBlanks after the hub: " substr(bad, 1, 120); exit }
      if (last < h + 4000) { print "  FAIL " w ": no lost-connection box on the hub: the run ended " (last - h) " VBlanks after it (4000 needed)"; exit }
      print "  ok   " w ": no lost-connection box in the 4000 VBlanks on the hub"
    }
    function vb2(t,   m) { if (match(t, /VBlank [0-9]+/)) return substr(t, RSTART + 7, RLENGTH - 7) + 0; return 0 }' "$1" 2>/dev/null
}
# in_car_select <host log> <what>: the joiner came in while the host still chose its car -- the host's game made, its
# first gjoi before any ROOM of its own (2026-12-24: "no new game" was cleared only in the waiting room: a join then was
# told the game was over)
in_car_select() {
  [ -s "$1" ] || { echo "  FAIL $2: joined in the host's car select: the case did not run (no log $1)"; return; }
  awk -v w="$2" '/CREATE GAME: the game made and joined; car select/ && !m { m = 1 } m && !r && /the ROOM screen up/ { r = 1 }
    m && /<- gjoi/ && !j { j = 1; inroom = r } /this game is over, no new one: told to [1-9]/ { told = 1 }
    END { if (!m) print "  FAIL " w ": joined in the host.s car select: the case did not run (no game made)";
          else if (!j) print "  FAIL " w ": joined in the host.s car select: no join came";
          else if (told) print "  FAIL " w ": joined in the host.s car select: the joiner was told no new game";
          else print (inroom ? "  note " w ": the join came after the host.s ROOM (not in its car select)" : "  ok   " w ": joined while the host still chose its car") }' "$1"
}
# leave_closes <log> <who>: each Leave on RESULTS (or a host's "no new game" taking a joiner off it) closes RESULTS within
# 90 VBlanks of it (2026-12-23: Leave only set the choice -- the page stayed up to the host's press or its own 115 s)
# joiner_no_remake <log> <who>: a joiner never makes "the same game" itself (2026-12-23: after its host had gone, a
# joiner's after-race path took the host's branch and opened a game of its own to Anyone)
joiner_no_remake() {   # (from the race's end: RESULTS in Race and Road Rage; the Crush modes show no RESULTS, their end is
                       #  the race's records line)
  none "$1" 'RESULTS up|records: this race' 'REMATCH: the same game made again' "$2 (a joiner): no game of its own made"
}
# no_new_game_ended <log> <who>: a joiner whose host made no new game (or has gone) is not kept waiting: her after-race
# path makes no search at all ("no rematch, the hub"), or a search already under way ends at once (120 VBlanks)
no_new_game_ended() {
  awk -v w="$2" '/after a race: the host.s game gone or no new game: no rematch/ { n = 1 }
       /REMATCH: the host.s new game looked for/ && !a { match($0, /VBlank [0-9]+/); a = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       a && !b && /REMATCH: the host.s new game not found \(the host: this game is over/ { match($0, /VBlank [0-9]+/); b = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       END { if (n && !a) { print "  ok   " w ": no search for a new game (the host made none): the hub"; exit }
             d = b - a; print ((a && b && d <= 120) ? "  ok   " : "  FAIL ") w ": the search ended by the host'"'"'s words " (b ? d " VBlanks after it began (2 s at most)" : "never") }' "$1"
}
# results_go_closes <log> <who>: once the race's go-on reaches a copy (the host's To the room with everyone finished, or
# its countdown's end), its results page closes within 90 VBlanks (2026-12-23: Road Rage's own results page was held as
# an old page -- its Cross never reached, both players kept for the page's own 115 s)
results_go_closes() {   # [3: "if" -- a case where no go-on may come: then a note, not a FAIL]
  awk -v w="$2" -v opt="${3:-}" '/RESULTS: the race logic.s go-on 1/ && !a { match($0, /VBlank [0-9]+/); a = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       a && !c && /RESULTS closed/ { match($0, /VBlank [0-9]+/); c = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       END { if (!a) { print (opt == "if" ? "  note " w ": no go-on (none in this case)" : "  FAIL " w ": the case did not run (no go-on)"); exit } d = c - a; print ((c && d <= 90) ? "  ok   " : "  FAIL ") w ": the results page closed " (c ? d " VBlanks after the go-on (90 at most)" : "never after the go-on") }' "$1"
}
# results_press_closes <log> <who>: the player's side -- his first To the room (key 29) after RESULTS came up: RESULTS
# must still be up then (a results page we do not cover closed ours: FAIL), and with everyone finished it is gone within
# 90 VBlanks (the host) or 30 s (anyone); no press at all where one was asked for: FAIL, never a silent pass
results_press_closes() {
  awk -v w="$2" -v lim="${3:-90}" '
    function vb() { match($0, /VBlank [0-9]+/); return substr($0, RSTART + 7, RLENGTH - 7) + 0 }
    /RESULTS up/ && !up { up = vb(); closed = 0 }
    up && !p && /RESULTS closed/ { closed = vb() }
    up && /RESULTS: THE RACE: [0-9]+ OF [0-9]+ FINISHED/ { split($0, q, /THE RACE: | OF | FINISHED/); all = (q[3] > 0 && q[2] == q[3]) }
    up && /RESULTS: EVERYONE FINISHED|card.EVERYONE FINISHED/ { all = 1 }
    up && !p && /key 29 down/ { p = vb(); pall = all; pclosed = closed }
    p && !c && /RESULTS closed/ && vb() >= p { c = vb() }
    END {
      if (!p) { print "  FAIL " w ": no To the room pressed on RESULTS"; exit }
      if (pclosed) { print "  FAIL " w ": RESULTS already gone at the press (closed at " pclosed ", the press at " p ": a results page not ours)"; exit }
      if (!pall) { print "  note " w ": pressed before everyone had finished (the question, not this check)"; exit }
      d = c - p; print ((c && d <= lim) ? "  ok   " : "  FAIL ") w ": RESULTS gone " (c ? d " VBlanks after To the room, everyone finished (" lim " at most)" : "never after To the room") }' "$1"
}
# score_press_closes <log> <who>: the Crash score page -- a press made there (Cross or Triangle) with everyone done: the
# page gone within 30 s
score_press_closes() {
  awk -v w="$2" '
    function vb() { match($0, /VBlank [0-9]+/); return substr($0, RSTART + 7, RLENGTH - 7) + 0 }
    /the Crash score page: the game.s own/ { on = 1; p = 0; done = 0 }
    on && /the Crash score page: flags/ { done = ($0 ~ /everyone done 1/) }
    on && !p && done && /key (29|42) down/ { p = vb() }
    on && /the Crash score page left/ { if (p) { d = vb() - p; print ((d <= 1800) ? "  ok   " : "  FAIL ") w ": the score page gone " d " VBlanks after a press with everyone done (30 s at most)"; n++ } on = 0 }
    END { if (on && p) print "  FAIL " w ": the score page never gone after a press with everyone done" }' "$1"
}
# results_kept <log> <who>: a joiner whose host has gone or made no new game keeps RESULTS at least 10 s after its
# standings came (590 VBlanks), unless she pressed Leave or To the room
# (menus: the nth RESULTS kept 10 s after its standings -- one closed before them a FAIL)
res_held() {   # res_held <log> <what> [n: the nth RESULTS, default 1]: that RESULTS up >= 590 VBlanks after its first standings
  awk -v w="$2" -v want="${3:-1}" 'function vb() { match($0, /VBlank [0-9]+/); return substr($0, RSTART + 7, RLENGTH - 7) + 0 }
    /RESULTS up/ { n++; st = 0 } n == want && !st && /RESULTS standings:/ { st = vb() } n == want && /RESULTS closed/ && !done { done = 1; d = st ? vb() - st : -1 }
    END { if (n < want) print "  FAIL " w ": no RESULTS " want; else if (d < 0) print "  FAIL " w ": RESULTS " want " closed before its standings"; else print ((d >= 590) ? "  ok   " : "  FAIL ") w ": RESULTS " want " up " d " VBlanks after its standings (590 at least)" }' "$1"
}
results_kept() {
  awk -v w="$2" '
    function vb() { match($0, /VBlank [0-9]+/); return substr($0, RSTART + 7, RLENGTH - 7) + 0 }
    /RESULTS up/ { up = 1; st = 0; h = 0; pr = 0 }
    up && !st && /RESULTS standings:/ { st = vb() }
    up && /the host made no new game or has gone: its words here/ { h = 1 }
    up && h && (/RESULTS: Leave \(back to the hub/ || /key 29 down/) { pr = 1 }
    up && /RESULTS closed/ { if (h && st) { d = vb() - st; print ((pr || d >= 590) ? "  ok   " : "  FAIL ") w ": RESULTS kept " d " VBlanks after its standings with the host gone" (pr ? " (she pressed)" : " (10 s at least)") } up = 0 }' "$1"
}
leave_closes() {   # [3: "if" -- a case where no Leave may come: then a note, not a FAIL]
  awk -v w="$2" -v opt="${3:-}" '/RESULTS: Leave \(back to the hub|RESULTS: the host made no new game: the results page to lead out/ && !a { match($0, /VBlank [0-9]+/); a = substr($0, RSTART + 7, RLENGTH - 7) + 0; why = ($0 ~ /no new game/) ? "its host made no new game" : "Leave" }
       a && !c && /RESULTS closed/ { match($0, /VBlank [0-9]+/); c = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       END { if (!a) { print (opt == "if" ? "  note " w ": no Leave on RESULTS (none in this case)" : "  FAIL " w ": the case did not run (no Leave on RESULTS and no host-made-no-new-game line)"); exit } d = c - a; print ((c && d <= 90) ? "  ok   " : "  FAIL ") w ": RESULTS closed " (c ? d " VBlanks after " why " (90 at most)" : "never after " why) }' "$1"
}
# sounds <log> <what> "<kind> (<screen>)"...: our screens play the game's menu sounds themselves (2026-12-17: the
# hidden old pages' are withheld) -- each named one logged "sound <kind> (<screen>)" by online_ui
sounds() {
  local L=$1 w=$2; shift 2
  for k in "$@"; do grep -qaF "sound $k" "$L" && echo "  ok   $w: sound $k" || echo "  FAIL $w: no sound $k"; done
}

# the local DHT node (tools/native/dht_node.cpp) the DHT steps bootstrap from: beside native_play, else the tree's build/
# (2026-12-22: copies of native_play put in a folder of their own ran step 2 with no node at all -- every lookup "not found")
DHT_NODE=""
NODE=""   # (a step that starts no node still ends with its kill: set -u stopped step m4 there)
for d in "$(dirname "$BIN")/dht_node" build/dht_node; do [ -x "$d" ] && { DHT_NODE=$d; break; }; done
dht_node() {   # dht_node <log>: the node in the background (NODE its pid); a FAIL line when there is none
  if [ -z "$DHT_NODE" ]; then echo "  FAIL no dht_node beside $BIN or in build/ (make build/dht_node): this step's DHT has no node"; NODE=""; return; fi
  "$DHT_NODE" $DHTP 3000 > "$1" 2>&1 &
  NODE=$!
}
# want <step>: whether the step runs; a step that runs starts from the same state -- Ben and Ann friends again (a step, or
# an earlier run's, may have removed one: a stale friends file made a later invite be ignored, perf's step 9, 2026-12-16)
want() { case " $STEPS " in *" $1 "*) echo "$1" >> "$OUT/steps_ran"; sig_end; friends_reset; rm -rf "$SIGD"; mkdir -p "$SIGD"; return 0 ;; *) return 1 ;; esac; }
# the keys (2026-12-16: no fixed-VBlank presses): each copy's presses wait for named moments (B3NATIVE_KEYS_ON,
# tools/native/event_keys.h -- "hub", "options", "create", "friends", "find", "games", "keypad", "ask", "message", "room",
# "room-options", "car-select"); a moment of the OTHER copy is a file this script makes when that copy's log shows it:
# sig <tag> <pattern> <name> [count] -- file=$SIGW/<name> in a KEYS_ON group waits for it. Fixed VBlanks stay only for
# the shots and the mouse. A copy that waits for the other runs paced (PACE_FROM): its VBlanks are wall time, so its
# length can't run out before the other copy's moment comes (perf's step 9, 2026-12-16: an unpaced Ann ended first).
SIGD=${K%/keys}/sig
case "$BIN" in *.exe) SIGW=$(wslpath -m "$SIGD" 2>/dev/null || echo "$SIGD") ;; *) SIGW=$SIGD ;; esac
SIGP=""
sig() {
  local t0; t0=$(date +%s)
  ( for i in $(seq 1 3600); do
      kill -0 $$ 2>/dev/null || exit 0   # (the check gone: nothing to signal)
      L="$OUT/$1/native_play.log"
      if [ -f "$L" ] && [ "$(stat -c %Y "$L")" -ge "$t0" ] && [ "$(grep -ac "$2" "$L")" -ge "${4:-1}" ]; then : > "$SIGD/$3"; exit 0; fi
      sleep 0.5
    done ) > /dev/null 2>&1 &
  SIGP="$SIGP $!"
}
sig_n() {   # sig_n <tag> <pattern> <name> <count>: as sig, the count-th line, for up to 4 hours (a long room's later races)
  ( for i in $(seq 1 28800); do
      kill -0 $$ 2>/dev/null || exit 0   # (the check gone: nothing to signal)
      [ "$(grep -ac "$2" "$OUT/$1/native_play.log" 2>/dev/null)" -ge "$4" ] && { : > "$SIGD/$3"; exit 0; }
      sleep 0.5
    done ) > /dev/null 2>&1 &
  SIGP="$SIGP $!"
}
# (a host's Start keyed on the joiner's own ROOM -- her first for the first race, her k-th for the k-th: a Start pressed
#  before she is in is refused, and nothing presses it again)
waitsig() { for i in $(seq 1 1200); do [ -e "$SIGD/$1" ] && return 0; sleep 0.5; done; echo "  FAIL waited 10 min for $1"; }
sig_end() { [ -n "$SIGP" ] && kill $SIGP 2>/dev/null; SIGP=""
  [ -s "$OUT/.watchers" ] && { kill $(cat "$OUT/.watchers") 2>/dev/null; : > "$OUT/.watchers"; }; }
# one_host <a> <b>: a host lost with the race going on (killed, or his QUIT TO LOBBY) and two copies left -- both survivors' last "the network's host id" before their
# RESULTS the same, and one of their own ids (whoever's link noticed first claims, the other takes it)
one_host() {
  local la lb; la=$(awk '/RESULTS up/ { exit } /the network.s host id [0-9]+, this player.s id/ { l = $0 } END { print l }' "$OUT/$1/native_play.log")
  lb=$(awk '/RESULTS up/ { exit } /the network.s host id [0-9]+, this player.s id/ { l = $0 } END { print l }' "$OUT/$2/native_play.log")
  local ha hb ma mb; ha=$(echo "$la" | sed -n 's/.*host id \([0-9]*\),.*/\1/p'); hb=$(echo "$lb" | sed -n 's/.*host id \([0-9]*\),.*/\1/p')
  ma=$(echo "$la" | sed -n 's/.*this player.s id \([0-9]*\).*/\1/p'); mb=$(echo "$lb" | sed -n 's/.*this player.s id \([0-9]*\).*/\1/p')
  if [ -n "$ha" ] && [ "$ha" = "$hb" ] && { [ "$ha" = "$ma" ] || [ "$ha" = "$mb" ]; }; then echo "  ok   $1 / $2: one host after the kill, id $ha (one of theirs)"
  elif [ -n "$ha" ] && [ "$ha" = "$hb" ] && grep -qa "while our link holds host $ha: back to $ha" "$OUT/$1/native_play.log" && grep -qa "while our link holds host $ha: back to $ha" "$OUT/$2/native_play.log"; then
    echo "  ok   $1 / $2: one host, the lost one back for both (id $ha, each put back to him)"
  else echo "  FAIL $1 / $2: not one host of theirs after the kill -- $1: '${la#*VBlank }'; $2: '${lb#*VBlank }'"; fi
}
friends_reset() {
  [ -s "$K/ann/pub" ] && [ -s "$K/ben/pub" ] || return 0
  printf '# Burnout 3 friends\nfriend %s Ann %s %s\n' "$(cat "$K/ann/pub")" "$(cat "$K/ann/number")" "$(date +%s)" > "$K/ben/friends.txt"
  printf '# Burnout 3 friends\nfriend %s Ben %s %s\n' "$(cat "$K/ben/pub")" "$(cat "$K/ben/number")" "$(date +%s)" > "$K/ann/friends.txt"
}
# polish: guard_strict <log> <what> (tools/native/online_guard_strict.sh): the acceptance checks -- from a race's end or a
# leave to our hub's landing no old page but the allowed ones (GUARD_ALLOWED) or those being removed (GUARD_REMOVING: a
# note until each one's replacement lands), no game box, and no old page drawn anywhere. For a step's own copies.
. "$(dirname "$0")/online_guard_strict.sh" 2>/dev/null || . tools/native/online_guard_strict.sh   # (a copy run from build/: the tree's)
# copy <tag> <env words> <keys> <vblanks> [shots]: one native_play, its log at $OUT/<tag>/native_play.log
copy() {
  rm -rf "$OUT/$1" "$OUT/$1.beacon" "$OUT/$1.done"
  # (a host's LAN beacon on this run's own port: a copy whose first game has no "the LAN beacon open (port $BEACON)" 15 s
  #  later -- another copy on this machine holds the port, or the game's own default taken -- would host unseen. The
  #  step's copies are ended at once (each marked killed) and the run's end names it, not 20 minutes of waiting)
  #  (BEACON_FREE: the copies whose game is meant to be hosted while another copy of the run holds the port, nobody
  #  joining it -- full's Max, his own game after the refused join; hqq's and qlb's two players, two games made at
  #  once: either one may open the beacon first)
  ( case " ${BEACON_FREE:-full_max hqq_ben hqq_max qlb_ben qlb_max} " in *" $1 "*) exit 0 ;; esac
    L="$OUT/$1/native_play.log"
    for i in $(seq 1 28800); do
      [ -e "$OUT/$1.done" ] && exit 0   # (its copy ended: nothing left to watch)
      kill -0 $$ 2>/dev/null || exit 0   # (the check gone)
      if grep -qaE 'QUICK MATCH: an Anyone game made|CREATE GAME: the game made and joined' "$L" 2>/dev/null; then
        sleep 15
        grep -qa "the LAN beacon open (port $BEACON)" "$L" && exit 0
        # (a game made whose room join was refused, the transit given up: never hosted, so no beacon to look for)
        grep -qaE 'ONLINE at once: given up|the transit given up' "$L" && exit 0
        echo "its first game made, but no LAN beacon on this run's port $BEACON ($(grep -ao 'the LAN beacon open (port [0-9]*)' "$L" | head -1 | sed 's/^$//'))" > "$OUT/$1.beacon"
        for pid in $(pgrep -f "offscreen-live $OUT/" 2>/dev/null); do
          a=$(ps -o args= -p $pid 2>/dev/null); echo "$a" | grep -q -- '--game' || continue
          t=$(echo "$a" | grep -o "offscreen-live $OUT/[^/ ]*" | sed "s#offscreen-live $OUT/##"); [ -n "$t" ] && touch "$OUT/$t/killed"
          kill -9 $pid
        done
        exit 0
      fi
      sleep 0.5
    done ) > /dev/null 2>&1 &
  local BW=$!; echo $BW >> "$OUT/.watchers"   # (and the step's end ends it: sig_end)
  # (W32: the copy's key groups, for the run's end -- each one must have fired)
  printf '%s\n' "$2" | tr ' ' '\n' | sed -n 's/^B3NATIVE_KEYS_ON=//p' | tail -1 > "$OUT/$1.keys"
  local PX=""; [ "$SIMSET" = 1 ] && ! echo "$2" | grep -q 'PACE_FROM=' && PX="PACE_FROM=19000"
  (ulimit -v 40000000; env $COMMON $PX $2 ONLINE_HUB_KEYS="$3" VBLANKS=$4 ${5:+FE_SHOTS=$5} SCENARIO=onlinehub STRICT=1 \
     tools/native/race_check.sh "${COPY_BIN:-$BIN}" "$OUT/$1" > "$OUT/$1.out" 2>&1)   # (COPY_BIN: this copy another build -- step vo)
  : > "$OUT/$1.done"; kill $BW 2>/dev/null; wait $BW 2>/dev/null
}
on_hub() {   # (W33: its 10-minute give-up said as a FAIL -- the step after it ran on a copy that never got online)
  for i in $(seq 1 600); do grep -qa 'VBlank [0-9]*: the ONLINE page' "$OUT/$1/native_play.log" 2>/dev/null && return 0; sleep 1; done
  echo "  FAIL $1: never on the ONLINE page (given up after 10 minutes)"; return 1
}
ANN="B3NATIVE_ONLINE_NAME=Ann B3NATIVE_ONLINE_PORT=$PA B3NATIVE_ONLINE_KEY_DIR=$K/ann${PKG_ANN_EXTRA:+ $PKG_ANN_EXTRA}"   # (PKG_ANN_EXTRA: test env for Ann only, e.g. B1's B3NATIVE_TEST_SAVE_DELAY_MS)
BEN="B3NATIVE_ONLINE_NAME=Ben B3NATIVE_ONLINE_PORT=$PB B3NATIVE_ONLINE_KEY_DIR=$K/ben${PKG_BEN_EXTRA:+ $PKG_BEN_EXTRA}"   # (PKG_BEN_EXTRA: test env for Ben only)
MAX="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_PORT=$PM B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_DHT=0${PKG_MAX_EXTRA:+ $PKG_MAX_EXTRA}"   # (PKG_MAX_EXTRA: Max only)
QM_CREATE="hub:600:29,ask:300:29,car-select:300:29"   # (Ben: QUICK MATCH, none found: make one? Yes, his car: the room)
PC_ROOM="hub:600:27,options:300:6,hub:200:81,+300:29,create:550:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+100:29,car-select:480:29"   # (Max: Options and back, CREATE GAME (its 8th row), his car: the room)

# ---- the keys: each player's made by a first run; Ben and Ann friends; Ben's short code from his room
if [ ! -s "$K/ben/code" ] || [ ! -s "$K/ann/player_key.txt" ] || [ ! -s "$K/max/player_key.txt" ]; then
  echo "== the players' keys (first run)"
  # (unpaced: QUICK MATCH's search and its last look last a wall time, many VBlanks on a busy machine -- 25000 leaves room)
  copy keys_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_LAN_AT=127.0.0.1:9 B3NATIVE_KEYS_ON=$QM_CREATE" "" 25000
  copy keys_ann "$ANN B3NATIVE_ONLINE_DHT=0" "" 19000
  copy keys_max "$MAX" "" 19000
  grep -ao 'the code in the waiting room: [A-Z0-9-]*' "$OUT/keys_ben/native_play.log" | head -1 | sed 's/.*: //' > "$K/ben/code"
  for p in ben ann; do grep -a '^public ' "$K/$p/player_key.txt" | cut -d' ' -f2 > "$K/$p/pub"; grep -a '^number ' "$K/$p/player_key.txt" | cut -d' ' -f2 > "$K/$p/number"; done
  printf '# Burnout 3 friends\nfriend %s Ann %s %s\n' "$(cat "$K/ann/pub")" "$(cat "$K/ann/number")" "$(date +%s)" > "$K/ben/friends.txt"
  printf '# Burnout 3 friends\nfriend %s Ben %s %s\n' "$(cat "$K/ben/pub")" "$(cat "$K/ben/number")" "$(date +%s)" > "$K/ann/friends.txt"
  for f in "$K/ben/code" "$K/ben/pub" "$K/ann/pub"; do [ -s "$f" ] || { echo "online_pkgcheck: FAIL the keys' setup ($f empty)"; exit 1; }; done
fi
BEN_CODE=$(cat "$K/ben/code"); ANN_PUB=$(cat "$K/ann/pub")

if want 1; then
  echo "== 1. ONLINE, Options, CREATE GAME popup to the room (one copy)"
  copy pc1 "$MAX B3NATIVE_TEST_CLIPBOARD=gg B3NATIVE_KEYS_ON=$PC_ROOM,room:450:25,+300:23,+200:224:1,+20:25,+80:224:0,+100:40" "" 23400 "11150,11600"
  L=$OUT/pc1/native_play.log
  ok $L 'ONLINE at once: the ONLINE page after' "ONLINE at once"
  ok $L 'ONLINE at once: the display held [0-9]* ms' "the hub behind a held display (no CONNECTING)"
  ok $L 'QUICK OPTIONS opened' "Options popup"
  ok $L 'CREATE GAME opened' "CREATE GAME popup"
  ok $L 'CREATE GAME: mode 0, made' "CREATE GAME made"
  ok $L 'the code in the waiting room' "the room (host)"
  ok $L 'Square: the code copied' "Square copies the code"
  ok $L 'the ROOM: chat typing' "T: the chat typed in place (no game keyboard)"
  ok $L 'the ROOM: chat sent' "Enter sends the line"
  sounds $L "max" "move (the HUB screen)" "back (QUICK OPTIONS)" "move (CREATE GAME)" "select (CREATE GAME)"
  echo "== 1c. leaving the room: straight to the ONLINE page (no Leaving Lobby, LOBBY SELECT or room menu drawn)"
  copy pc3 "$MAX B3NATIVE_PAGE_LOG=1 B3NATIVE_STRING_LOG=84,951,3155,3414 B3NATIVE_KEYS_ON=$PC_ROOM,room:1150:41,ask:300:29" "" 26000
  L=$OUT/pc3/native_play.log
  ok $L 'the code in the waiting room' "the room (host)"
  ok $L 'the waiting room: Leave asked' "Esc: Leave, our question"
  ok $L 'the ROOM: Leave' "its Yes: the room left"
  ok $L 'ONLINE at once (\(LEAVING THE GAME\|the waiting room left\))' "the leave held from the room on"
  ok $L 'ONLINE at once: the ONLINE page after' "the ONLINE page reached"
  none $L 'the ROOM: Leave' 'ONLINE at once .after a race.' "no post-race transit without a race"
  echo "== 1d. the ROOM's Options (X): CHANGE CAR to car select and back to the room (no game OPTIONS list or box drawn)"
  copy pc4 "$MAX B3NATIVE_KEYS_ON=$PC_ROOM,room:1150:27,room-options:300:40,car-select:1500:40" "" 27000
  L=$OUT/pc4/native_play.log
  ok $L 'the ROOM screen up' "the ROOM screen"
  ok $L 'the ROOM: CHANGE CAR' "X, CHANGE CAR: the room's own action"
  sounds $L "max" "select (the ROOM)" "select (the room's OPTIONS)"
  ok $L 'the corner indicator shown: Updating' "its progress in the corner"
  [ "$(grep -ac 'car chosen' $L)" -ge 2 ] && echo "  ok   a car chosen again" || echo "  FAIL a car chosen again ($(grep -ac 'car chosen' $L) lines)"
  [ "$(grep -ac 'the ROOM screen up' $L)" -ge 2 ] && echo "  ok   back in the ROOM" || echo "  FAIL back in the ROOM ($(grep -ac 'the ROOM screen up' $L) lines)"
  grep -qa 'still drawn' $L && echo "  FAIL a game box drawn in the room: $(grep -a 'still drawn' $L | head -1)" || echo "  ok   no game box drawn in the room"
  echo "== 1e. the ROOM's mouse (its overlay: the game keeps the input): a click over the players does nothing; a click on Options' key opens them"
  MOUSE="22300:move:0.5:0.4,22305:click:1,22500:move:${ROOM_OPTIONS_X:-0.258}:0.933,22505:click:1" copy pc5 "$MAX B3NATIVE_KEYS_ON=$PC_ROOM" "" 23500
  L=$OUT/pc5/native_play.log
  ok $L 'the ROOM screen up' "the ROOM screen"
  ok $L 'the room.s OPTIONS opened' "a click on Options' key: the room's Options"
  awk '/VBlank 2230[0-9]/{a=1} a && /VBlank 224[0-9][0-9]: /{exit} a && /online-ui\] VBlank 223[0-9][0-9]: (the room.s OPTIONS|the ROOM: (Start|Leave|chat))/{bad=$0} END{print (bad ? "  FAIL a click over the players acted: " bad : "  ok   a click over the players: nothing")}' $L
  echo "== 1b. a refused sign-in"
  copy pc2 "$MAX B3NATIVE_ONLINE_TEST_AUTH_FAIL=1 B3NATIVE_KEYS_ON=message:300:29" "" 19300
  ok $OUT/pc2/native_play.log 'then Couldn' "Couldn't connect, back to the main menu"
fi

if want 2; then
  echo "== 2. JOIN WITH CODE (keypad, a cone-filtered host, a local DHT node)"
  # (PKG_LINK_SIM_MORE: more of the link's sim for the host beside its cone, e.g. delay=40 in a delay round -- his own
  #  B3NATIVE_ONLINE_LINK_SIM here takes the place of the run's)
  dht_node "$OUT/dht_node.log"
  DHTENV="B3NATIVE_ONLINE_DHT=1 B3NATIVE_ONLINE_DHT_BOOT=$LAN:$DHTP B3NATIVE_ONLINE_DHT_PRIVATE=1 B3NATIVE_ONLINE_DHT_LOG=1"
  copy rv_ann "$ANN PACE_FROM=19000 $DHTENV B3NATIVE_ONLINE_UI_TYPED=$BEN_CODE B3NATIVE_ONLINE_LAN_AT=127.0.0.1:9 B3NATIVE_KEYS_ON=file=$SIGW/ben-game:600:81,+50:81,+50:81,+200:29,keypad:300:40,car-select:60:29" "" 40000 &
  P1=$!; on_hub rv_ann
  copy rv_ben "$BEN $DHTENV B3NATIVE_ONLINE_LINK_SIM=cone${PKG_LINK_SIM_MORE:+,$PKG_LINK_SIM_MORE} B3NATIVE_KEYS_ON=hub:600:29,ask:300:82,+100:29" "" ${RV_HOST_VBLANKS:-$([ "$SIMSET" = 1 ] && echo 60000 || echo 220000)} &   # (RV_HOST_VBLANKS: a paced run's shorter host -- 220000 paced is an hour)
  P2=$!; sig rv_ben 'QUICK MATCH: an Anyone game made' ben-game   # (the host outlives the joiner's 25 s search: the joiner runs slower)
  wait $P1 $P2; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  ok $OUT/rv_ann/native_play.log 'JOIN WITH CODE: the host is' "the host found"
  none $OUT/rv_ann/native_play.log 'the ONLINE page' 'the host is on this network' "found by the DHT, not on the LAN (step 2 is the DHT's: its LAN ask goes nowhere)"
  ok $OUT/rv_ann/native_play.log 'the inviter.s game joined' "its game joined"
  ok $OUT/rv_ben/native_play.log '<- gjoi' "in the host's game"
  in_car_select $OUT/rv_ben/native_play.log "the code's (DHT)"
fi

if want 2b; then
  echo "== 2b. JOIN WITH CODE on one network (test 6: the DHT gives nothing reachable; the LAN's ask finds the host by its code)"
  dht_node "$OUT/dht_node_2b.log"
  DHTENV="B3NATIVE_ONLINE_DHT=1 B3NATIVE_ONLINE_DHT_BOOT=$LAN:$DHTP B3NATIVE_ONLINE_DHT_PRIVATE=1 B3NATIVE_ONLINE_DHT_LOG=1"
  copy lj_ann "$ANN PACE_FROM=19000 $DHTENV B3NATIVE_ONLINE_UI_TYPED=$BEN_CODE B3NATIVE_KEYS_ON=file=$SIGW/ben-game:600:81,+50:81,+50:81,+200:29,keypad:300:40,car-select:60:29" "" 40000 &
  P1=$!; on_hub lj_ann
  copy lj_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=hub:600:29,ask:300:82,+100:29" "" 220000 &
  P2=$!; sig lj_ben 'QUICK MATCH: an Anyone game made' ben-game   # (no DHT: only the LAN can find him; he outlives the joiner's look, as in step 2)
  wait $P1 $P2; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  ok $OUT/lj_ann/native_play.log 'JOIN WITH CODE: the LAN asked on 255.255.255.255' "Ann asks the LAN"
  ok $OUT/lj_ben/native_play.log "the LAN beacon: a 'W' from .* (answered" "Ben's beacon: Ann's ask"
  ok $OUT/lj_ann/native_play.log 'JOIN WITH CODE: the host is on this network' "the host found on the LAN"
  ok $OUT/lj_ann/native_play.log 'the inviter.s game joined' "its game joined"
  ok $OUT/lj_ben/native_play.log '<- gjoi' "in the host's game"
  in_car_select $OUT/lj_ben/native_play.log "the code's (LAN)"
fi

if want 3; then
  echo "== 3. QUICK MATCH: none, create one (Ben); QUICK MATCH finds it (Ann)"
  copy qm_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_PUBLIC_AT=$LAN:$PB B3NATIVE_KEYS_ON=file=$SIGW/ben-room:120:29,car-select:60:29" "" 32000 &
  P1=$!; on_hub qm_ann
  copy qm_ben "$BEN B3NATIVE_KEYS_ON=$QM_CREATE" "" 95000 &
  P2=$!; sig qm_ben 'the ROOM screen up' ben-room; wait $P1 $P2
  ok $OUT/qm_ben/native_play.log 'QUICK MATCH: an Anyone game made' "create one"
  ok $OUT/qm_ben/native_play.log 'ONLINE at once: car select' "Ben at car select"
  ok $OUT/qm_ben/native_play.log 'the code in the waiting room' "Ben in his room"
  ok $OUT/qm_ann/native_play.log 'QUICK MATCH: 1 games answered' "Ann finds it"
  ok $OUT/qm_ben/native_play.log '<- gjoi' "Ann in Ben's game"
fi

if want 4; then
  echo "== 4. FIND GAMES (tabs: R1 to NEARBY, the LAN beacon, the real broadcasts) joins it"
  copy fg_ann "$ANN PACE_FROM=19000 B3NATIVE_KEYS_ON=file=$SIGW/ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29" "" 32000 &
  P1=$!; on_hub fg_ann
  copy fg_ben "$BEN B3NATIVE_KEYS_ON=$QM_CREATE" "" 75000 &
  P2=$!; sig fg_ben 'the ROOM screen up' ben-room; wait $P1 $P2
  ok $OUT/fg_ann/native_play.log 'FIND GAMES: NEARBY\|FIND GAMES (screen): tab 1' "R1: NEARBY"
  ok $OUT/fg_ann/native_play.log 'NEARBY: the LAN asked on 255.255.255.255, ' "the LAN asked on each network's broadcast too"
  ok $OUT/fg_ben/native_play.log "the LAN beacon: a 'W' from .* (answered" "Ben's beacon: Ann's ask"
  ok $OUT/fg_ann/native_play.log 'a LAN answer from .*Ben' "Ann: Ben's LAN answer"
  ok $OUT/fg_ann/native_play.log 'FIND GAMES: joining\|FIND GAMES (screen): joining' "the pick"
  sounds $OUT/fg_ann/native_play.log "ann" "move (FIND GAMES (screen))" "select (FIND GAMES (screen))"
  ok $OUT/fg_ben/native_play.log '<- gjoi' "Ann in Ben's game"
fi

if want 4r; then
  echo "== 4r. a LAN-found pair races: FIND GAMES' NEARBY pick (the real broadcasts), then Ben's Start, the race to the end"
  SL=774,775,776,85,86,88,89,946,947,1260,1261,1264,1265,2868
  copy lr_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29" "" ${RACE_VBLANKS:-95000} &
  P1=$!; on_hub lr_ann; sig lr_ann 'the ROOM screen up' ann-room
  copy lr_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/ann-room:300:44,ask:300:29" "" ${RACE_VBLANKS:-95000} &
  P2=$!; sig lr_ben 'the ROOM screen up' ben-room; wait $P1 $P2
  ok $OUT/lr_ann/native_play.log 'a LAN answer from .*Ben' "Ann: Ben's game found on the LAN"
  ok $OUT/lr_ann/native_play.log 'FIND GAMES (screen): joining' "Ann: the pick"
  ok $OUT/lr_ben/native_play.log '<- gjoi' "Ann in Ben's game"
  for w in ben ann; do
    ok $OUT/lr_$w/native_play.log 'the race.s send gap [0-9]* frames (2 players' "$w: two players at the start"
    ok $OUT/lr_$w/native_play.log 'records: this race' "$w: the race finished"
  done
fi

# the acceptance checks (2026-12-16): after a race and backing out, the landing is OUR hub -- never an old page.
# landed <log> <what>: after the last leave / race-end mark a hub mark follows, and no old page's 2D was drawn; polish's
# guard_strict (when defined) adds the pages prepared inside the window
landed() {
  awk -v w="$2" '/online guard: mark (leave|race-end)/ { open = 1; hub = 0 } open && /online guard: mark hub/ { hub = 1 }
       END { print (open && hub ? "  ok   " : "  FAIL ") w ": landed on our hub" (open ? "" : " (no leave mark)") }' "$1"
  none "$1" 'the ONLINE page' 'online guard: game 2D drawn on an old page' "$2: no old page drawn"
  if type guard_strict >/dev/null 2>&1; then guard_strict "$1" "$2"; fi
}

# page_time <log> <who> [limit] (W31): every results / score / replay page (RESULTS 01E95950, 01E95858, Road Rage's
# 01E958E0, the Crash score pages 01E95968, 01E9595C) left within <limit> VBlanks (1800: 30 s) of everyone being done --
# the Crash page's "everyone done 1", RESULTS' standings with nobody still racing, else the page's first frame -- to a
# page outside them or the after-race transit ("THE RACE: 0 OF 0 FINISHED", RESULTS' first frame before the standings
# are in, is nobody done, not everyone). RACE_TIMEOUT_OK=1 (a case that waits on purpose): a note, not a FAIL
page_time() {
  [ -s "$1" ] || { echo "  FAIL $2: the results pages: the case did not run (no log $1)"; return; }
  awk -v w="$2" -v lim="${3:-1800}" -v soft="${RACE_TIMEOUT_OK:-0}" '
    function vb() { return match($0, /VBlank [0-9]+/) ? substr($0, RSTART + 7, RLENGTH - 7) + 0 : -1 }
    function shut(v, how) { d = v - (done ? done : open); n++
      if (d > lim) bad = bad (bad == "" ? "" : "; ") "page " pg " up " d " VBlanks past everyone done (" how ")"
      else if (d > max) max = d
      open = 0; done = 0 }
    /menu page [0-9A-F]+/ { match($0, /menu page [0-9A-F]+/); a = substr($0, RSTART + 10, RLENGTH - 10); v = vb()
      if (a ~ /^01E95(950|858|8E0|968|95C)$/) { if (!open) { open = v; pg = a; done = 0 } }
      else if (open) shut(v, "to page " a)
      next }
    open && !done && /everyone done 1|RESULTS: EVERYONE FINISHED|card.EVERYONE FINISHED/ { done = vb() }
    open && !done && /RESULTS: THE RACE: [0-9]+ OF [0-9]+ FINISHED/ { split($0, q, /THE RACE: | OF | FINISHED/); if (q[3] > 0 && q[2] == q[3]) done = vb() }
    open && !done && /RESULTS standings:/ && !/ lap | racing/ { done = vb() }
    open && /ONLINE at once \(after a race\)/ { shut(vb(), "the after-race transit") }
    END {
      if (open) bad = bad (bad == "" ? "" : "; ") "page " pg " still up at the log.s end"
      if (bad != "") print "  " (soft == 1 ? "note" : "FAIL") " " w ": the results pages held: " bad
      else if (!n) print "  FAIL " w ": the results pages: none seen (the case did not run)"
      else print "  ok   " w ": " n " results page(s) left within " lim " VBlanks of everyone done (the longest " max ")" }' "$1"
}
HOST_LOST='the host has left|the join ended: its host left'   # (a joiner's lines when its host has gone: hub_after's key)
# hub_after <log> <after ERE> <what> [limit] (W30): this copy's own hub mark after the LAST line matching <after> (the
# kill's "the host has left", a Leave, "RESULTS closed"), within <limit> VBlanks of it (3600: a minute; the clock is the
# last VBlank any line named); a transit given up after it fails, so does a log without <after> (the case did not run)
hub_after() {
  [ -s "$1" ] || { echo "  FAIL $3: the case did not run (no log $1)"; return; }
  awk -v w="$3" -v kp="$2" -v lim="${4:-3600}" '
    match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
    $0 ~ kp { k = NR; kv = v; h = 0; g = "" }
    k && !h && /online guard: mark hub at VBlank/ { h = v }
    k && !h && g == "" && /ONLINE at once: given up after/ { g = $0 }
    END {
      if (!k) { print "  FAIL " w ": the case did not run (no line matching \"" kp "\")"; exit }
      if (g != "") { print "  FAIL " w ": the way to the hub given up (" substr(g, index(g, "ONLINE at once")) ")"; exit }
      if (!h) { print "  FAIL " w ": not on its own hub after it (VBlank " kv ")"; exit }
      print ((h - kv <= lim) ? "  ok   " : "  FAIL ") w ": on its own hub " (h - kv) " VBlanks after it (" lim " at most)" }' "$1"
}

# quick_hub <log> <pattern> <what> (phase B's first item, 2026-12-17): after <pattern>, this player on its own hub
# with the message up within 1 s wall -- the leave at once (no VBlank of waiting between), the own lobby's held sign-in's
# wall time (its stages line), the message right after the hub
quick_hub() {
  awk -v w="$3" -v pat="$2" '
    index($0, pat) && !k { k = 1 }
    k && !l && /to this player.s own lobby at once/ { l = 1 }
    k && !t && /the transit.s stages \(this player.s own lobby again\), wall ms: .*the ONLINE page [0-9]+/ { t = $0; sub(/.*the ONLINE page /, "", t); t += 0; got = 1 }
    l && !h && /online guard: mark hub/ { h = 1 }
    h && !m && /a message opened/ { m = 1 }
    END { ok = l && got && t <= 1000 && h && m
          print (ok ? "  ok   " : "  FAIL ") w ": on the hub with the message " (got ? t " ms" : "never") " after it (1 s at most" (l ? "" : "; no leave at once") (m ? "" : "; no message") ")" }' "$1"
  awk -v w="$3" '/to this player.s own lobby at once/ { l = 1 } l && /the game.s box 2868/ { late = $0 }
    END { print (late ? "  FAIL " : "  ok   ") w ": no DISCONNECTED from the old lobby later" (late ? " (" late ")" : "") }' "$1"
}

INV_KEYS="hub:600:81,+50:81,+50:81,+50:81,+100:29,friends:150:29,ask:200:29,car-select:300:29"   # (Ben: FRIENDS, Ann, INVITE? Yes, his car)
if want 5; then
  echo "== 5. FRIENDS invite"
  copy inv_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=car-select:60:29" "" 30000 &
  P1=$!; on_hub inv_ann
  copy inv_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_ONLINE_TEST_DROP_INVITE=1 B3NATIVE_KEYS_ON=$INV_KEYS" "" 40000 &   # (its first datagram lost: the resends deliver)
  P2=$!; wait $P1 $P2
  ok $OUT/inv_ben/native_play.log 'INVITE: a Friends only game made first' "the invite's game"
  ok $OUT/inv_ben/native_play.log "an invite's first datagram not sent" "the invite's first datagram lost (check)"
  ok $OUT/inv_ben/native_play.log 'the code in the waiting room' "Ben in his room"
  sounds $OUT/inv_ben/native_play.log "ben" "move (the HUB screen)" "select (FRIENDS (screen))" "select (a message)"
  ok $OUT/inv_ann/native_play.log 'an invite from .*: joined' "Ann takes the invite"
  ok $OUT/inv_ben/native_play.log '<- gjoi' "Ann in Ben's game"
fi

if want vr; then
  echo "== vr. the host runs a newer version (the checks' switch): Ann's invite join refused, the reason said over her own hub, quiet there"
  copy vr_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1" "" 30000 &
  P1=$!; on_hub vr_ann
  copy vr_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_ONLINE_TEST_NEWER=1 B3NATIVE_KEYS_ON=$INV_KEYS" "" 30000 &   # (Ben answers every hello as a newer copy)
  P2=$!; wait $P1 $P2
  L=$OUT/vr_ann/native_play.log
  ok $L 'an invite taken: joining' "ann: the invite taken"
  ok $L 'runs another version (7, 9.9' "ann: told her host runs another version"
  ok $L 'a message: "The host runs a newer version of the port (9.9)' "ann: the reason said"
  after $L 'runs another version' 'online guard: mark hub' "ann: on her own hub after it"
  none $L 'runs another version' 'back to the main menu' "ann: not sent to the main menu"
  none $L 'runs another version' 'the ROOM screen up' "ann: never in his room"
  quiet_hub $L 'runs another version' "ann (another version)"
  grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   ann: ran to its end (no crash)" || echo "  FAIL ann: no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-120))"
fi

if want iv; then
  echo "== iv. a friend's invite across versions (one copy as the next version: B3NATIVE_ONLINE_TEST_AUTH), both ways round: the friend told who invited and which side must update, the inviter answered so -- no 60 s silence, nobody joined"
  NEXTV=$(( $(grep -o 'constexpr unsigned kAuth = [0-9]*' src/native/online_version.h 2>/dev/null | grep -o '[0-9]*$' || echo 7) + 1 ))
  for c in newhost oldhost; do
    if [ $c = newhost ]; then BV="B3NATIVE_ONLINE_TEST_AUTH=$NEXTV"; AV=""; WA="invited you from a newer version of the port"; WB="runs an older version of the port"
    else BV=""; AV="B3NATIVE_ONLINE_TEST_AUTH=$NEXTV"; WA="invited you from an older version of the port"; WB="runs a newer version of the port"; fi
    copy iv${c}_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 $AV" "" 32000 &
    P1=$!; on_hub iv${c}_ann
    copy iv${c}_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$INV_KEYS $BV" "" 32000 &
    P2=$!; wait $P1 $P2
    LA=$OUT/iv${c}_ann/native_play.log LB=$OUT/iv${c}_ben/native_play.log
    ok $LA 'its friend told the versions differ, its version said back' "$c ann: Ben's invite of another version checked and taken by the gate"
    ok $LA "an invite across versions: Ben[#0-9]* $WA" "$c ann: told: Ben $WA"
    ok $LB 'the invite to Ann answered: their copy runs version' "$c ben: his invite answered with Ann's version"
    ok $LB "an invite across versions: Ann[#0-9]* $WB" "$c ben: told: Ann $WB"
    none $LB 'an invite sent to' 'no answer to the invite in 60 s' "$c ben: no 60 s silence after it"
    none $LA 'an invite of version' 'the ROOM screen up' "$c ann: never in his room"
    for w in ann ben; do
      grep -qa 'renderer ended (rc 0), game rc 0' $OUT/iv${c}_$w/native_play.log && echo "  ok   $c $w: ran to its end (no crash, no hang)" ||
        echo "  FAIL $c $w: no clean end ($(grep -a 'crash: signal' $OUT/iv${c}_$w/native_play.log | head -1 | cut -c1-120))"
    done
  done
fi

if want vo; then
  echo "== vo. a copy of the last online version (OLD_BIN) and this one, both ways round: the joiner is told in plain words which side must update, no hang"
  # (by the host's long code pasted into JOIN WITH CODE, the lookup off -- straight to the hello the host answers with its
  #  version. A friend's invite is signed with its version: the other copy drops it as not signed for it)
  if [ -n "${OLD_BIN:-}" ] && [ -x "$OLD_BIN" ]; then
    for c in oldhost newhost; do
      AB=$BIN BB=$BIN
      if [ $c = oldhost ]; then BB=$OLD_BIN; W='The host runs an older version of the port'; else AB=$OLD_BIN; W='The host runs a newer version of the port'; fi
      COPY_BIN=$BB copy vo${c}_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=$QM_CREATE,room:300:27,room-options:200:81,+50:81,+150:40" "" 45000 &
      P2=$!
      VC=""
      for i in $(seq 1 2400); do VC=$(grep -ao 'the long code copied: [^ ]*' $OUT/vo${c}_ben/native_play.log 2>/dev/null | head -1 | sed 's/.*: //'); [ -n "$VC" ] && break; sleep 0.5; done
      if [ -z "$VC" ]; then echo "  FAIL $c ben: no long code copied (the case did not run)"; wait $P2; continue; fi
      COPY_BIN=$AB copy vo${c}_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_LAN_AT=127.0.0.1:9 B3NATIVE_ONLINE_UI_TYPED=$VC B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+200:29,keypad:300:40" "" 40000
      wait $P2
      L=$OUT/vo${c}_ann/native_play.log
      if grep -qa 'a message: "This code was made by another version' $L; then
        echo "  ok   $c ann: told in plain words: the code was made by another version"
      else
        ok $L "a message: \"$W" "$c ann: told: $W"
      fi
      none $L 'JOIN WITH CODE' 'the ROOM screen up' "$c ann: never in his room"
      for w in ann ben; do
        grep -qa 'renderer ended (rc 0), game rc 0' $OUT/vo${c}_$w/native_play.log && echo "  ok   $c $w: ran to its end (no crash, no hang)" ||
          echo "  FAIL $c $w: no clean end ($(grep -a 'crash: signal' $OUT/vo${c}_$w/native_play.log | head -1 | cut -c1-120))"
      done
    done
  else
    echo "  skip (OLD_BIN unset: a native_play of the last online version, its libb3render.so and libSDL3.so.0 beside it)"
  fi
fi

if want nw; then
  echo "== nw. after a race somebody left, a newcomer joins the host's open room: Ann leaves after race 1, Ben back in his ROOM, Max joins by code -- seated in Ben's room, not the old race"
  # (the old launched game stays beside the room -- Ann's seat keeps it; a player not in it was seated
  #  there: a race nobody else was in, the host's room empty. Max types Ben's code on one network, as step 2b)
  dht_node "$OUT/dht_node_nw.log"
  DHTENV="B3NATIVE_ONLINE_DHT=1 B3NATIVE_ONLINE_DHT_BOOT=$LAN:$DHTP B3NATIVE_ONLINE_DHT_PRIVATE=1 B3NATIVE_ONLINE_DHT_LOG=1"
  NJ="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (Ann: FIND GAMES, NEARBY, the pick, the car)
  copy nw_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/nw-ben-room:$NJ,results:300:41" "" 45000 &
  P1=$!; on_hub nw_ann
  copy nw_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/nw-ann-room:300:44,ask:300:29,results:2400:29" "" 60000 &
  P2=$!; sig nw_ben 'the ROOM screen up' nw-ben-room; sig nw_ann 'the ROOM screen up' nw-ann-room; sig nw_ben 'the ROOM screen up' nw-ben-room2 2
  copy nw_max "$MAX PACE_FROM=19000 $DHTENV B3NATIVE_ONLINE_UI_TYPED=$BEN_CODE B3NATIVE_KEYS_ON=file=$SIGW/nw-ben-room2:600:81,+50:81,+50:81,+200:29,keypad:300:40,car-select:60:29" "" 60000 &
  P3=$!
  wait $P1 $P2 $P3; sig_end; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  LA=$OUT/nw_ann/native_play.log LB=$OUT/nw_ben/native_play.log LM=$OUT/nw_max/native_play.log
  ok $LA 'RESULTS: Leave (back to the hub' "ann: left after race 1"
  n=$(grep -ac 'the ROOM screen up' $LB); [ "$n" -ge 2 ] && echo "  ok   ben: back in his ROOM after the race ($n ROOMs)" || echo "  FAIL ben: not back in his ROOM ($n ROOM(s))"
  ok $LM 'JOIN WITH CODE: the host is' "max: Ben found by his code"
  ok $LM 'the ROOM screen up' "max: in a ROOM"
  # (the game Max's join took: the host's newest game, never the launched one)
  g2=$(grep -ao -- '-> gcre 0x00000000 IDENT=[0-9]*' $LB | tail -1 | grep -o '[0-9]*$')
  gm=$(grep -ao -- '-> gjoi 0x00000000 IDENT=[0-9]*' $LB | tail -1 | grep -o '[0-9]*$')
  [ -n "$g2" ] && [ "$gm" = "$g2" ] && echo "  ok   max: seated in Ben's open game ($gm)" || echo "  FAIL max: seated in game '${gm:-none}', Ben's open game is '${g2:-none}'"
  grep -qa "gjoi of a launched game by a player not in it: refused\|gjoi of a launched game" $LB && echo "  note ben: a join of the launched game refused" || true
  for w in ann ben max; do grep -qa 'renderer ended (rc 0), game rc 0' $OUT/nw_$w/native_play.log && echo "  ok   $w: ran to its end (no crash)" || echo "  FAIL $w: no clean end ($(grep -a 'crash: signal' $OUT/nw_$w/native_play.log | head -1 | cut -c1-100))"; done
fi

if want lc; then
  echo "== lc. LONG CODE: Ben's long code pasted into JOIN WITH CODE with the lookup off -- joined, the key pinned; the same code when another player has Ben's port -- refused with its words"
  # (the long code is the only way left when the short code's lookup finds nothing, and the screens
  #  tell players to ask for it. Ben copies it (the room's Options > LONG CODE; a check run logs it whole); Ann's own log
  #  with whole codes off: the code's tag only)
  copy lc_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=$QM_CREATE,room:300:27,room-options:200:81,+50:81,+150:40" "" 45000 &   # (OPTIONS: CHANGE CAR, COPY CODE, LONG CODE)
  P2=$!
  LCODE=""
  for i in $(seq 1 2400); do LCODE=$(grep -ao 'the long code copied: [^ ]*' $OUT/lc_ben/native_play.log 2>/dev/null | head -1 | sed 's/.*: //'); [ -n "$LCODE" ] && break; sleep 0.5; done
  if [ -z "$LCODE" ]; then echo "  FAIL ben: no long code copied (the case did not run)"; wait $P2
  else
    LOOKUP_OFF="B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_LAN_AT=127.0.0.1:9 B3NATIVE_ONLINE_LOG_CODES=0"
    # (shots of the keypad with the long code taken, 40 and 90 polls after it opens -- its DONE comes 300 VBlanks in: its boxes and "LONG CODE")
    copy lc_ann "$ANN PACE_FROM=19000 $LOOKUP_OFF B3NATIVE_SHOTS_ON=keypad:40/90 B3NATIVE_ONLINE_UI_TYPED=$LCODE B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+200:29,keypad:300:40,car-select:60:29" "" 40000
    wait $P2
    LA=$OUT/lc_ann/native_play.log
    ok $LA 'JOIN WITH CODE: a long code (' "ann: the long code taken by JOIN WITH CODE"
    none $LA 'JOIN WITH CODE: a long code' 'dht: looking for the host' "ann: no lookup for it"
    ok $LA 'the host is .*(the invite code.s)' "ann: Ben's answer under the code's key (pinned)"
    ok $LA 'the ROOM screen up' "ann: in Ben's room"
    ok $OUT/lc_ben/native_play.log '<- gjoi' "ben: Ann in his game"
    grep -qaF "$LCODE" $LA && echo "  FAIL ann: the whole long code in her log" || echo "  ok   ann: the long code's tag only in her log"
    # the same code when another player hosts at Ben's address (his copy has ended; Max on Ben's port): refused, its words
    copy lc_max "B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_PORT=$PB B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_DHT=0 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE" "" 45000 &
    P3=$!; sig lc_max 'QUICK MATCH: an Anyone game made' lc-max-game
    copy lc_ann2 "$ANN PACE_FROM=19000 $LOOKUP_OFF B3NATIVE_ONLINE_UI_TYPED=$LCODE B3NATIVE_KEYS_ON=file=$SIGW/lc-max-game:300:81,+50:81,+50:81,+200:29,keypad:300:40,message:120:29" "" 40000
    wait $P3; sig_end
    L2=$OUT/lc_ann2/native_play.log
    ok $L2 'JOIN WITH CODE: a long code (' "ann (another player at Ben's address): the long code taken"
    ok $L2 'not the host of the code' "ann (another player at Ben's address): its answer not the code's host"
    ok $L2 "a message: \"Another player answered at this code's address" "ann (another player at Ben's address): told so"
    none $L2 'JOIN WITH CODE: a long code' 'the ROOM screen up' "ann (another player at Ben's address): never in his room"
    after $L2 'not the host of the code' 'online guard: mark hub' "ann (another player at Ben's address): on her own hub"
  fi
fi

if want vm; then
  # (vr's mods sibling, menus' spec: the host plays with a tuning mod the joiner lacks -- a made-up one, the fixture
  #  test_tune.cpp uses: nothing from the disc. A short name and a long one, to see the words fit their box)
  vm_case() {   # vm_case <case> <mod id> <mod name>
    local c=$1 id=$2 name=$3 d=$OUT/vm_mods/$2
    echo "== vm ($c). the host plays with another mod set ($name): Ann's invite join refused, the reason said over her own hub, quiet there"
    mkdir -p "$d/tuning"
    printf '[mod]\nid = %s\nname = %s\nversion = 1\napi = 1\n[tuning]\npreset = tuning/p.ini\n' "$id" "$name" > "$d/mod.ini"
    printf 'G | F = 2.0\n' > "$d/tuning/p.ini"
    copy ${c}_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1" "" 30000 &
    local P1=$!; on_hub ${c}_ann
    copy ${c}_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_MODS_DIR=$OUT/vm_mods B3NATIVE_MODS=$id B3NATIVE_KEYS_ON=$INV_KEYS" "" 30000 &
    local P2=$!; wait $P1 $P2
    local L=$OUT/${c}_ann/native_play.log
    ok $OUT/${c}_ben/native_play.log "mods: online set .* ($name)" "ben ($c): his online mod set is the made-up mod"   # (menus: not a pass by chance)
    ok $L 'an invite taken: joining' "ann ($c): the invite taken"
    ok $L "plays with another mod set ($name" "ann ($c): told her host plays with another mod set"
    ok $L "a message: \".*$name" "ann ($c): the reason said, naming the mod"
    after $L 'plays with another mod set' 'online guard: mark hub' "ann ($c): on her own hub after it"
    none $L 'plays with another mod set' 'back to the main menu' "ann ($c): not sent to the main menu"
    none $L 'plays with another mod set' 'the ROOM screen up' "ann ($c): never in his room"
    quiet_hub $L 'plays with another mod set' "ann ($c, another mod set)"
    grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   ann ($c): ran to its end (no crash)" || echo "  FAIL ann ($c): no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-120))"
  }
  vm_case vms b3check-grip "Grip"
  vm_case vml b3check-longname "Sunday Afternoon Grip and Gearing Tune"
fi

if want vmr; then
  # (vm reversed: the joiner plays with a mod the host doesn't, the host with none -- the made-up tuning mod again, nothing
  #  from the disc. The words name the joiner's own mods: the host has none to name)
  d=$OUT/vmr_mods/b3check-grip; mkdir -p "$d/tuning"
  printf '[mod]\nid = b3check-grip\nname = Grip\nversion = 1\napi = 1\n[tuning]\npreset = tuning/p.ini\n' > "$d/mod.ini"
  printf 'G | F = 2.0\n' > "$d/tuning/p.ini"
  echo "== vmr. the joiner plays with a mod (Grip), the host with none: Ann's invite join refused, \"This game has no mods on. Turn yours off in the launcher: Grip.\" over her own hub, quiet there"
  copy vmr_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_MODS_DIR=$OUT/vmr_mods B3NATIVE_MODS=b3check-grip B3NATIVE_SHOTS_ON=message:60/150" "" 30000 &
  P1=$!; on_hub vmr_ann
  copy vmr_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$INV_KEYS" "" 30000 &
  P2=$!; wait $P1 $P2
  L=$OUT/vmr_ann/native_play.log
  ok $L 'mods: online set .* (Grip)' "ann (vmr): her online mod set is the made-up mod"
  ok $OUT/vmr_ben/native_play.log 'mods: none' "ben (vmr): no mods"
  ok $L 'an invite taken: joining' "ann (vmr): the invite taken"
  ok $L 'plays with another mod set (none): not joined' "ann (vmr): told her host plays with no mods"
  ok $L 'a message: "This game has no mods on. Turn yours off in the launcher: Grip."' "ann (vmr): the new words, naming her own mod"
  none $L 'plays with another mod set' 'different mods: none' "ann (vmr): never \"different mods: none\""
  after $L 'plays with another mod set' 'online guard: mark hub' "ann (vmr): on her own hub after it"
  none $L 'plays with another mod set' 'back to the main menu' "ann (vmr): not sent to the main menu"
  none $L 'plays with another mod set' 'the ROOM screen up' "ann (vmr): never in his room"
  quiet_hub $L 'plays with another mod set' "ann (vmr, the host with no mods)"
  grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   ann (vmr): ran to its end (no crash)" || echo "  FAIL ann (vmr): no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-120))"
fi

if want bc; then
  echo "== bc. JOIN WITH CODE with a code no host has: not found on the keyboard, no lobby signed in to, the hub quiet after"
  # (ZZZZ-ZZZZ: a short code is 40 bits with no check -- well formed, nobody's; the LAN's ask to a closed port, no DHT)
  # (B3NATIVE_ONLINE_LOG_CODES=0 for this copy: a player's log, whole codes never in it)
  copy bc_max "$MAX B3NATIVE_ONLINE_LOG_CODES=0 B3NATIVE_ONLINE_UI_TYPED=ZZZZ-ZZZZ B3NATIVE_ONLINE_LAN_AT=127.0.0.1:9 B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+200:29,keypad:300:40,+2400:41" "" 27000
  L=$OUT/bc_max/native_play.log
  ok $L 'JOIN WITH CODE: looking for ' "max: the code looked for"
  grep -qa 'ZZZZ-ZZZZ\|ZZZZZZZZ' $L && echo "  FAIL max: the whole code in his log ($(grep -a 'ZZZZ' $L | head -1 | cut -c1-100))" || echo "  ok   max: his log has the code's tag only"
  ok $L 'JOIN WITH CODE: not found\|JOIN WITH CODE: the host was not found' "max: not found"
  none $L 'JOIN WITH CODE: looking for ' 'connect session [0-9]* to .*(redirector)' "max: no lobby signed in to for it"
  none $L 'JOIN WITH CODE: looking for ' 'the game.s box 2868' "max: no lost-connection box after it"
  awk '/JOIN WITH CODE: (the host was )?not found/ && !n { match($0, /VBlank [0-9]+/); n = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       /VBlank [0-9]+/ { match($0, /VBlank [0-9]+/); v = substr($0, RSTART + 7, RLENGTH - 7) + 0; if (v > last) last = v }
       END { if (!n) print "  FAIL max: the run after not found: the case did not run"; else print ((last - n >= 4000) ? "  ok   " : "  FAIL ") "max: the run went " (last - n) " VBlanks on after it (4000 needed)" }' $L
  grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   max: ran to its end (no crash)" || echo "  FAIL max: no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-120))"
fi

if want 5f; then
  echo "== 5f. a join that fails (the host's lobby refuses Ann's sign-in): Ann back on her own hub with the reason, not the main menu"
  copy jf_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1" "" 30000 &
  P1=$!; on_hub jf_ann
  copy jf_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_ONLINE_TEST_AUTH_FAIL=2 B3NATIVE_KEYS_ON=$INV_KEYS" "" 30000 &   # (Ben's lobby refuses a joiner's sign-in)
  P2=$!; wait $P1 $P2
  L=$OUT/jf_ann/native_play.log
  ok $L 'an invite taken: joining' "ann: the invite taken"
  ok $L "a join's sign-in failed .*back to this player's own lobby" "ann: the failed join goes back to her own lobby"
  none $L 'an invite taken: joining' 'back to the main menu, then Couldn' "ann: not sent to the main menu"
  awk '/a join.s sign-in failed/ { f = 1 } f && /ONLINE at once: the ONLINE page after/ { ok = 1 } END { print (ok ? "  ok   " : "  FAIL ") "ann: on her hub after it" }' $L
  awk '/a join.s sign-in failed/ { f = 1 } f && /a message opened/ { ok = 1 } END { print (ok ? "  ok   " : "  FAIL ") "ann: the reason shown there" }' $L
  quiet_hub $L "a join.s sign-in failed" "ann (sign-in refused)"
  echo "== 5f2. the host quits while Ann signs in to its game: Ann on her own hub, told the game closed (not \"Couldn't connect\")"
  copy jq_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1" "" 40000 &   # (her game notices the closed sessions on its own clock: ~1 min paced)
  P1=$!; on_hub jq_ann
  copy jq_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_ONLINE_TEST_AUTH_FAIL=3 B3NATIVE_KEYS_ON=$INV_KEYS" "" 30000 &
  P2=$!; wait $P1 $P2
  L=$OUT/jq_ann/native_play.log
  ok $OUT/jq_ben/native_play.log 'the host quits as a joiner signs in' "ben: quits as Ann signs in (check)"
  # (his copy ends by the switch's own quit, not the game's end: the clean-end check told so)
  grep -qa 'the host quits as a joiner signs in' $OUT/jq_ben/native_play.log 2>/dev/null && : > $OUT/jq_ben/killed
  ok $L 'the join ended: its host left mid-sign-in (game closed)\|the host has left' "ann: the reason known: the host left"
  awk '/the join ended: its host left|the host has left/ { f = 1 } f && /online guard: mark hub/ { ok = 1 } END { print (ok ? "  ok   " : "  FAIL ") "ann: on her hub after it" }' $L
  awk '/the join ended: its host left|the host has left/ { f = 1 } f && /a message opened/ { ok = 1 } END { print (ok ? "  ok   " : "  FAIL ") "ann: game closed shown there" }' $L
  landed $L "ann (the host quit mid-join)"
  quiet_hub $L "the join ended: its host left|the host has left" "ann (the host quit mid-join)"
fi

if want iso; then
  echo "== iso. two check runs on one machine never see each other's games: Max hosts as another run (its id in the 'W'), Ann's QUICK MATCH asks him straight and finds none"
  copy is_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_PUBLIC_AT=$LAN:$PM B3NATIVE_KEYS_ON=file=$SIGW/max-room:300:29" "" 26000 &
  P1=$!; on_hub is_ann
  copy is_max "$MAX B3NATIVE_ONLINE_TEST_RUN=$((BASE + 1)) B3NATIVE_KEYS_ON=$QM_CREATE" "" 60000 &
  P2=$!; sig is_max 'the ROOM screen up' max-room; wait $P1; kill $P2 2>/dev/null; wait $P2 2>/dev/null
  ok $OUT/is_max/native_play.log 'the code in the waiting room' "max (another run) in his room"
  ok $OUT/is_ann/native_play.log 'QUICK MATCH: no open game (0 answered)' "ann: his game not seen (another run's)"
  none $OUT/is_max/native_play.log 'the ONLINE page' '<- gjoi' "max: nobody of this run joined"
fi

if want midload; then
  echo "== midload. Ann leaves while the race loads (the band's Leave): on her own hub with no race frame drawn, Ben races on and sees her gone"
  copy md_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_TEST_LEAVE_MIDLOAD=120 B3NATIVE_KEYS_ON=car-select:60:29" "" 40000 &
  P1=$!; on_hub md_ann; sig md_ann 'the ROOM screen up' md-ann-room
  copy md_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$INV_KEYS,file=$SIGW/md-ann-room:300:44,ask:300:29" "" ${MIDLOAD_VBLANKS:-50000} &
  P2=$!; wait $P1 $P2
  L=$OUT/md_ann/native_play.log
  ok $L 'leave mid-load: out of the race' "ann: out of the race on its first tick"
  landed $L "ann (left mid-load)"
  grep -qa 'first race frame shows' $L && echo "  FAIL ann: a race frame drawn ($(grep -a 'first race frame shows' $L | head -1 | cut -c1-80))" || echo "  ok   ann: no race frame drawn"
  awk '/leave mid-load: out of the race/ { f = 1 } f && /the transit.s stages \(after a race\), wall ms: .*the ONLINE page [0-9]+/ && !t { t = $0; sub(/.*the ONLINE page /, "", t); t += 0; got = 1 }
       END { print ((got && t <= 1000) ? "  ok   " : "  FAIL ") "ann: on her hub " (got ? t " ms" : "never") " after leaving (1 s at most; the after-race sign-in)" }' $L
  awk '/online guard: mark leave joiner/ { l = 1 } l && /online guard: mark hub/ { h = 1 } h && /a message opened/ { m = 1 }
       END { print (m ? "  ok   " : "  FAIL ") "ann: the notice (You left the race.) over her hub" }' $L
  ok $OUT/md_ben/native_play.log 'link: table: player 2 gone' "ben: Ann gone from his game"
  ok $OUT/md_ben/native_play.log 'records: this race' "ben: raced on to the finish"
  echo "== midband. the same through the band's own key: Ann's Esc on the pre-race band (menus' band, its Leave)"
  copy mb_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=car-select:60:29,band:120:41" "" 40000 &
  P1=$!; on_hub mb_ann; sig mb_ann 'the ROOM screen up' mb-ann-room
  copy mb_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$INV_KEYS,file=$SIGW/mb-ann-room:300:44,ask:300:29" "" ${MIDLOAD_VBLANKS:-50000} &
  P2=$!; wait $P1 $P2
  L=$OUT/mb_ann/native_play.log
  ok $L 'leave mid-load: asked' "ann: the band's Leave asked it"
  # (2026-12-23: the Esc on the band itself -- the leave asked between the band's opening and its closing; an Esc after the
  #  band had closed once passed as an empty run)
  vb() { grep -a "$1" $L | head -1 | sed -n 's/.*VBlank \([0-9]*\):.*/\1/p'; }
  b0=$(vb 'the pre-race band up'); b1=$(vb 'the pre-race band closed'); a=$(vb 'leave mid-load: asked')
  if [ -n "$b0" ] && [ -n "$a" ] && [ "$a" -ge "$b0" ] && { [ -z "$b1" ] || [ "$a" -le "$b1" ]; }; then echo "  ok   ann: the Leave asked on the band (VBlank $a, the band up at $b0${b1:+, closed at $b1})"
  else echo "  FAIL ann: the Leave not asked on the band (band up ${b0:-never}, closed ${b1:-never}, asked ${a:-never})"; fi
  ok $L 'leave mid-load: out of the race' "ann: out of the race on its first tick"
  landed $L "ann (the band's Leave)"
  none $L 'leave mid-load: asked' 'first race frame shows' "ann: no race frame drawn"
  ok $OUT/mb_ben/native_play.log 'link: table: player 2 gone' "ben: Ann gone from his game"
  # midleave M2: a leave asked while the race loads, the load then ended another way (the host gone first): dropped, never
  # carried into a later race (it threw the player out of their next race, an offline one included, to the ONLINE sign-in)
  echo "== midhost. Ann asks to leave while the race loads, then her host is gone during the load: she leaves once, at the race's safe tick, no crash"
  copy mh_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_TEST_LEAVE_MIDLOAD=10 B3NATIVE_ONLINE_TEST_MIDLOAD_HOSTGONE=20 B3NATIVE_KEYS_ON=car-select:60:29" "" 40000 &
  P1=$!; on_hub mh_ann; sig mh_ann 'the ROOM screen up' mh-ann-room
  copy mh_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$INV_KEYS,file=$SIGW/mh-ann-room:300:44,ask:300:29" "" 40000 &
  P2=$!; wait $P1 $P2
  L=$OUT/mh_ann/native_play.log
  ok $L 'leave mid-load: asked' "ann: asked to leave while the race loads"
  ok $L 'TEST: the host taken as gone while the race loads' "ann: her host gone while the race loads"
  ok $L 'the host has left while the race loads' "ann: the host's going taken at the load's safe tick, not at once"
  n=$(grep -ac 'leave mid-load: out of the race' $L); [ "$n" = 1 ] && echo "  ok   ann: out of the race once" || echo "  FAIL ann: out of the race $n times"
  landed $L "ann (her host gone while loading)"
  for w in mh_ann mh_ben; do none $OUT/$w/native_play.log 'the ONLINE page' '^crash:' "$w: no crash"; done
fi

if want port; then
  echo "== port. Ann's joiner port held by another program: her game socket takes another port, she joins and the host never loops a kick"
  # (as Ann's player 2: her game socket's usual port is her port + 2; a UDP socket holds it for the step)
  if hold_port $((PA + 2)) 900 "port (Ann's joiner port held)"; then
    copy pt_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=car-select:60:29" "" 30000 &
    P1=$!; on_hub pt_ann
    copy pt_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$INV_KEYS" "" 34000 &
    P2=$!; wait $P1 $P2; kill $HOLD 2>/dev/null; wait $HOLD 2>/dev/null
    ok $OUT/pt_ann/native_play.log "game socket: port $((PA + 2)) taken: another one the system gave" "ann: her port taken, another one"
    ok $OUT/pt_ben/native_play.log '<- gjoi' "Ann in Ben's game"
    ok $OUT/pt_ann/native_play.log 'the ROOM screen up' "ann: in the ROOM"
    ok $OUT/pt_ben/native_play.log 'game: player 2 proven' "ben: Ann's game datagrams reach him"
    n=$(grep -ac 'KICK=' $OUT/pt_ben/native_play.log); [ "$n" -le 1 ] && echo "  ok   ben: no kick loop ($n)" || echo "  FAIL ben: the game asked to put Ann out $n times"
  fi
  echo "== port2. no port at all for Ann's game socket (check switch): the join refused cleanly -- Ann on her hub with why, Ben no kick loop"
  copy pn_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_ONLINE_TEST_NO_PORT=1" "" 30000 &
  P1=$!; on_hub pn_ann
  copy pn_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$INV_KEYS" "" 34000 &
  P2=$!; wait $P1 $P2
  L=$OUT/pn_ann/native_play.log
  ok $L 'no other port either: the join refused' "ann: no port: the join refused"
  awk '/the join refused/ { f = 1 } f && /ONLINE at once: the ONLINE page after/ { ok = 1 } END { print (ok ? "  ok   " : "  FAIL ") "ann: on her hub after it" }' $L
  awk '/the join refused/ { f = 1 } f && /a message opened/ { ok = 1 } END { print (ok ? "  ok   " : "  FAIL ") "ann: why shown there" }' $L
  n=$(grep -ac 'KICK=' $OUT/pn_ben/native_play.log); [ "$n" -le 1 ] && echo "  ok   ben: no kick loop ($n)" || echo "  FAIL ben: the game asked to put Ann out $n times"
fi

if want port2b; then
  echo "== port2b. Ann's first join refused for no port (check switch, once), then her next join works (the flag used to stay: every later join refused at once)"
  J="games:300:21,+300:29"   # (FIND GAMES' NEARBY, the game picked)
  copy p2_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_NO_PORT=once B3NATIVE_KEYS_ON=file=$SIGW/p2-ben-room:120:81,+50:81,+150:29,$J,message:120:29,hub:300:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+5:82,+30:81,+30:81,+150:29,find:300:21,+300:29,car-select:60:29" "" 36000 &   # (the HUB back on its last row: up to the top first)
  P1=$!; on_hub p2_ann
  copy p2_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=$QM_CREATE" "" 36000 &   # (paced as Ann: else his run ends before her second join)
  P2=$!; sig p2_ben 'the ROOM screen up' p2-ben-room; wait $P1 $P2; sig_end
  L=$OUT/p2_ann/native_play.log
  ok $L 'no other port either: the join refused' "ann: the first join refused (no port)"
  awk '/the join refused/ { f = 1 } f && /the ROOM screen up/ { ok = 1 } END { print (ok ? "  ok   " : "  FAIL ") "ann: the next join reached the ROOM" (f ? "" : " (the case did not run: no refusal)") }' $L
  [ "$(grep -ac '<- gjoi' $OUT/p2_ben/native_play.log)" -ge 1 ] && echo "  ok   ben: Ann in his game" || echo "  FAIL ben: Ann never in his game"
fi

if want lanlate; then
  echo "== lanlate. ONLINE picked before the network came (check switch: no address for 10 s, then the real one): the link reopened once, on the real address"
  # (the rule's other half -- kept while players are joined over the loopback -- is test_online_retry's: two copies bound to
  #  the loopback do not reach each other here, and a player's copy on the loopback has nobody else to be joined by)
  copy ll_ben "$BEN B3NATIVE_TEST_LAN_LATE_MS=10000 PACE_FROM=19000" "" 21500
  L=$OUT/ll_ben/native_play.log
  grep -aq 'link: open (host, player 0, 127\.' $L && echo "  ok   ben: the link first open on the loopback" || echo "  FAIL ben: the link not first open on the loopback (the case did not run)"
  n=$(grep -ac 'network changed: this computer.s address' $L)
  [ "$n" = 1 ] && echo "  ok   ben: the link reopened once at the address ($(grep -a -m1 'network changed: this computer' $L | sed 's/.*address //' | cut -c1-60))" || echo "  FAIL ben: the link reopened $n times (1 wanted)"
  awk '/network changed: this computer/ { c = 1 } c && /link: open \(host, player 0, / && !/127\./ { ok = 1 } END { print (ok ? "  ok   " : "  FAIL ") "ben: the link open again on the real address" }' $L
fi

if want netswap; then
  echo "== netswap. a joiner's network changes in the host's ROOM (check switch: its address swapped): the host drops the old seat, the joiner is told -- the lost connection's words, her own hub -- never left in a dead ROOM"
  copy ns_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 PACE_FROM=19000 B3NATIVE_TEST_LAN_SWAP_MS=60000 B3NATIVE_KEYS_ON=car-select:60:29" "" 31000 &
  P1=$!; on_hub ns_ann
  copy ns_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA PACE_FROM=19000 B3NATIVE_KEYS_ON=$INV_KEYS" "" 31000 &
  P2=$!; wait $P1 $P2
  L=$OUT/ns_ann/native_play.log
  ok $L 'the ROOM screen up' "ann: in Ben's ROOM"
  ok $L 'network changed: this computer.s address' "ann: her address changed (the switch)"
  ok $OUT/ns_ben/native_play.log 'came back from' "ben: her new endpoint seen, the old one retired"
  ok $L 'the host has no lobby session' "ann: told her session is gone"
  after $L 'network changed: this computer' 'lost the connection to' "ann: the lost connection's words"
  awk '/the ROOM screen up/ { r = 1 } r && /network changed: this computer/ { ok = 1 } END { print (ok ? "  ok   " : "  FAIL ") "ann: her address changed while in the ROOM" (r ? "" : " (never in it)") }' $L
  after $L 'network changed: this computer' 'online guard: mark hub' "ann: on her own hub"
fi

if want kick; then
  echo "== kick. the host puts Ann out of its game: Ann is told at once (by whom), lands on her own hub, and is not taken again"
  copy kk_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=car-select:60:29" "" 40000 &   # (the landing: the game's own ~1 min paced to see its sessions closed)
  P1=$!; on_hub kk_ann
  copy kk_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_ONLINE_TEST_KICK_AT=1500 B3NATIVE_KEYS_ON=$INV_KEYS" "" 34000 &   # (Ann put out 1500 VBlanks after she came in)
  P2=$!; wait $P1 $P2
  ok $OUT/kk_ben/native_play.log '<- gjoi' "Ann in Ben's game"
  ok $OUT/kk_ben/native_play.log 'KICK: the player put out of this game' "ben: Ann put out"
  ok $OUT/kk_ann/native_play.log 'put out of the game by its host (Ben' "ann: told at once, by Ben"
  landed $OUT/kk_ann/native_play.log "ann (kicked)"
  quick_hub $OUT/kk_ann/native_play.log 'put out of the game by its host' "ann (kicked)"
fi

# stub_start <tag> [announce delay s] [list delay s] / stub_end <tag>: the stand-in list (lobby_stub.py) on 127.0.0.1:$LP, its requests in
# $OUT/<tag>_list.log; at the end its requests refused for coming too soon are counted -- a request sent again with no
# wait (a storm) never passes unseen
stub_start() {
  LP=$((BASE + 50)) LL=$OUT/$1_list.log
  rm -f "$LL"
  python3 -I "$(dirname "$0")/lobby_stub.py" $LP "$LL" ${2:-0} ${3:-0} & PS=$!
  for i in $(seq 1 50); do curl -s -m 1 "http://127.0.0.1:$LP/v1/games" | grep -q games && break; sleep 0.2; done
}
stub_end() {
  kill $PS 2>/dev/null; wait $PS 2>/dev/null
  local n; n=$(grep -c 'refused (too soon)' "$OUT/$1_list.log")
  [ "$n" -le 3 ] && echo "  ok   the list: $n request(s) refused for coming too soon (no storm)" || echo "  FAIL the list: $n requests refused for coming too soon (a request sent again with no wait)"
}

if want 6; then
  echo "== 6. the b3-lobby list (a local wrangler dev on 127.0.0.1:8787; else the stand-in list, lobby_stub.py)"
  URL=http://127.0.0.1:8787 STUB=
  if ! curl -s -m 5 "$URL/v1/games?compat=1" | grep -q '"games"'; then stub_start lb; URL=http://127.0.0.1:$LP STUB=1; fi
  if curl -s -m 5 "$URL/v1/games?compat=1" | grep -q '"games"'; then
    LB="B3NATIVE_ONLINE_DHT_LOG=1 B3NATIVE_ONLINE_LOBBY_URL=$URL B3NATIVE_ONLINE_LOBBY_TEST_IP=81.2.69.160=$LAN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_LAN_AT=127.0.0.1:9"
    copy lb_ben "$BEN $LB B3NATIVE_KEYS_ON=$QM_CREATE" "" 125000 &
    P2=$!
    for i in $(seq 1 900); do grep -qa 'lobby: announced' "$OUT/lb_ben/native_play.log" 2>/dev/null && break; sleep 1; done
    copy lb_ann "$ANN PACE_FROM=19000 $LB B3NATIVE_KEYS_ON=hub:300:29,car-select:60:29" "" 32000 &   # (started once Ben's game is announced)
    P1=$!; wait $P1 $P2
    ok $OUT/lb_ben/native_play.log 'lobby: announced (listed: yes' "Ben's game announced and listed"
    ok $OUT/lb_ann/native_play.log 'lobby: the list: [1-9][0-9]* games, [1-9]' "Ann's list has it"
    ok $OUT/lb_ann/native_play.log 'QUICK MATCH: 1 games answered; joining Ben' "Ann picks Ben's game"
    ok $OUT/lb_ben/native_play.log '<- gjoi' "Ann in Ben's game"
    [ -n "$STUB" ] && stub_end lb
  else
    echo "  skip (no local Worker, the stand-in did not start)"
  fi
fi

# ---- after a race (2026-12-14): no old page drawn; a rematch, or the ONLINE page
# race <tag> <Ben's extra env> [Ann's more key groups] [Ann's shots]: Ben invites Ann, both race with the AI driver to the
# finish (Ben starts with Enter once Ann is in his room)
race() {
  local SL=774,775,776,85,86,88,89,946,947,1260,1261,1264,1265,2868
  # (RACE_AI=0 and RACE_HOLD=<key group>, e.g. band:300:29:1, Cross held from the pre-race band: the Crash modes, where
  #  a car the AI drives records no crash replay and the round never ends; RACE_AI_ANN=0: the joiner does not drive (her
  #  race never finished: the host's question on RESULTS); RACE_HOLD_ANN: the joiner's alone; RACE_HOLD_BEN: the host's alone, e.g. Team
  #  Crush's score pages -- crash-score:300:29,crash-score:300:42: a second round, then Triangle (Backspace) back to the room;
  #  Esc (41) does nothing there)
  copy $1_ann "$ANN ${RACE_ENV_ANN:-} B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_TEST_AI_DRIVER=${RACE_AI_ANN:-${RACE_AI:-1}} PACE_FROM=19000 B3NATIVE_PAGE_LOG=1 B3NATIVE_STRING_LOG=$SL B3NATIVE_KEYS_ON=car-select:60:29${3:+,$3}${RACE_HOLD:+,$RACE_HOLD}${RACE_HOLD_ANN:+,$RACE_HOLD_ANN}" "" ${RACE_VBLANKS:-80000} "${4:-}" &
  P1=$!; on_hub $1_ann; sig $1_ann 'the ROOM screen up' $1-ann-room; sig_n $1_ann 'the ROOM screen up' $1-ann-room2 2
  copy $1_ben "$BEN $2 B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_TEST_AI_DRIVER=${RACE_AI:-1} PACE_FROM=19000 B3NATIVE_PAGE_LOG=1 B3NATIVE_STRING_LOG=$SL B3NATIVE_KEYS_ON=$INV_KEYS,file=$SIGW/$1-ann-room:${RACE_START_WAIT:-300}:44,ask:300:29${RACE_HOLD:+,$RACE_HOLD}${RACE_HOLD_BEN:+,$RACE_HOLD_BEN}" "" ${RACE_VBLANKS:-80000} &
  P2=$!; wait $P1 $P2
}
held() {   # held <log> <end>: the transit began on or before the post-race sign-in's first page; its first end is <end>
  awk -v want="$2" '
    /frame budget headroom x2 \(an online race\)/ && !raced { raced = 1 }
    raced && !a && /ONLINE at once \(after a race\)/ { match($0, /VBlank [0-9]+/); a = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
    raced && !b && /menu page 01E9B4C0/ { match($0, /VBlank [0-9]+/); b = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
    a && !e && /ONLINE at once: .* after [0-9]+ VBlanks/ { e = $0 }
    END { ok = a && b && a <= b && index(e, want) > 0; print (ok ? "  ok   " : "  FAIL ") "no old page after the race (held from VBlank " a ", sign-in page at " b "; ended: " (e ? substr(e, index(e, "ONLINE at once:")) : "none") ")" }' "$1"
}
early() {   # early <who> <log>: the race start's message reached this joiner at least 0.3 s before the start
  awk -v w="$1" '/the race.s start came: early by -?[0-9.]+ s/ && !seen { t = $0; sub(/.*early by /, "", t); t += 0; seen = 1 }
    END { print ((seen && t >= 0.3) ? "  ok   " : "  FAIL ") w ": the start message came " (seen ? t " s before the start" : "not logged") }' "$2"
}
same() {   # same <log> <pattern> <what>: the first and the last lines matching <pattern> agree (two at least)
  local a b n; n=$(grep -ac "$2" "$1"); a=$(grep -a "$2" "$1" | head -1 | sed 's/.*VBlank [0-9]*: //'); b=$(grep -a "$2" "$1" | tail -1 | sed 's/.*VBlank [0-9]*: //')
  if [ "$n" -ge 2 ] && [ "$a" = "$b" ]; then echo "  ok   $3 ($a)"; else echo "  FAIL $3 ($n lines; first: $a; last: $b)"; fi
}

if want lbleave; then
  echo "== lbleave. Ben makes a public game and leaves ONLINE while its announce is under way: the list's entry withdrawn after it (a local stand-in list, never the live one)"
  stub_start lbleave 6   # (its answer to an announce held 6 s: Ben gone from ONLINE by then)
  copy lbl_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_LOBBY_URL=http://127.0.0.1:$LP B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_LAN_AT=127.0.0.1:9 B3NATIVE_KEYS_ON=hub:600:29,ask:300:29,car-select:30:29,room:30:41,ask:30:29,hub:30:41" "" 23000   # (QUICK MATCH's game made, and left at once: the announce goes as it is made
  left=$(curl -s -m 2 "http://127.0.0.1:$LP/v1/games" | python3 -I -c 'import json,sys; print(len(json.load(sys.stdin)["games"]))' 2>/dev/null)
  stub_end lbleave
  L=$OUT/lbl_ben/native_play.log
  ok $L 'lobby: leaving ONLINE: withdrawn once its announce is back' "ben: left ONLINE with the announce under way"
  ok "$LL" 'announce .* ok (1 listed)' "the list: his game listed"
  ok $L 'the withdrawal owed since ONLINE was left: withdrawn' "ben: the owed withdrawal sent and taken"
  [ "$left" = 0 ] && echo "  ok   the list: his entry gone at the end" || echo "  FAIL the list: ${left:-?} entr(y/ies) left at the end (a game nobody answers)"
fi

if want 6w; then
  echo "== 6w. the deployed b3-lobby (PKG_LOBBY_URL): Ben's game announced and listed, Ann's QUICK MATCH finds it through the list and joins"
  if [ -n "${PKG_LOBBY_URL:-}" ] && curl -s -m 10 "$PKG_LOBBY_URL/v1/games?compat=1" | grep -q '"games"'; then
    # (both copies here behind one public address: Ann's search reads the listed address as this machine's, as step 6 does
    #  -- the address comes from the list itself, the Worker's own view of Ben's connection)
    WB="B3NATIVE_ONLINE_DHT_LOG=1 B3NATIVE_ONLINE_LOBBY_URL=$PKG_LOBBY_URL B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_LAN_AT=127.0.0.1:9"
    copy lw_ben "$BEN $WB" "$QM_CREATE" 125000 &
    P2=$!
    for i in $(seq 1 900); do grep -qa 'lobby: announced' "$OUT/lw_ben/native_play.log" 2>/dev/null && break; sleep 1; done
    PUB=""   # (the list is reused for 5 s and the announce may be newer: asked again until it shows a game)
    for i in $(seq 1 30); do
      PUB=$(curl -s -m 10 "$PKG_LOBBY_URL/v1/games?compat=2" | grep -o '"ip":"[0-9.]*"' | head -1 | cut -d'"' -f4)
      [ -n "$PUB" ] && break; sleep 2
    done
    echo "  (the list shows a game at ${PUB:-nothing})"
    copy lw_ann "$ANN $WB B3NATIVE_ONLINE_LOBBY_TEST_IP=${PUB:-0.0.0.0}=$LAN" "45000:29 46600:29" 75000 &
    P1=$!; wait $P1 $P2
    ok $OUT/lw_ben/native_play.log 'lobby: announced (listed: yes' "Ben's game announced and listed"
    ok $OUT/lw_ann/native_play.log 'lobby: the list: [1-9][0-9]* games, [1-9]' "Ann's list has it"
    ok $OUT/lw_ann/native_play.log 'QUICK MATCH: 1 games answered; joining Ben' "Ann picks Ben's game"
    ok $OUT/lw_ben/native_play.log '<- gjoi' "Ann in Ben's game"
  else
    echo "  skip (PKG_LOBBY_URL unset or not answering)"
  fi
fi


if want td; then
  echo "== td. TAKEDOWNS: Ben's game Easier (a slammed player's wall-crash factor 0.30 for its second, as Road Rage's, then 1.0), then Original (1.0 throughout)"
  # (the rule is a human-driven car's: an AI-driven one -- the checks' test driver -- takes the AI's controls and its own
  #  factors [C GetDrivingControls 0x1BD020: car +0x27C8 set, the AI's and return]. So Ann drives on her keys, Cross held
  #  from the band, and her car is marked slammed every 600 frames by the test (B3NATIVE_TEST_SLAM_EVERY: the time the
  #  game's OnSlam sets); the factor her own copy's GetDrivingControls gives it is traced. The slam's mark is the test's;
  #  the rule, the factor and what the car does after it are the game's)
  for r in ${TD_RUNS:-e o}; do   # (TD_RUNS=e: the Easier race alone)
    TE=$([ $r = e ] && echo "B3NATIVE_ONLINE_TEST_TAKEDOWNS=1" || echo "")
    RACE_ENV_ANN="B3NATIVE_TEST_SLAM_EVERY=${TD_EVERY:-600}" RACE_AI_ANN=0 RACE_HOLD_BEN=${RACE_HOLD_BEN-$MODE_PRESS} RACE_HOLD_ANN="band:300:29:1" race td$r "B3NATIVE_ONLINE_TEST_NO_REMATCH=1 $TE"
    rule=$([ $r = e ] && echo Easier || echo Original)
    for w in ben ann; do
      L=$OUT/td${r}_$w/native_play.log
      ok $L "the race's takedown rule: $rule" "td$r $w: the race's rule $rule"
      ok $L "the ROOM's race: .*Takedowns $rule" "td$r $w: THE RACE card says Takedowns $rule"
    done
    ok $OUT/td${r}_ben/native_play.log 'records: this race' "td$r ben: the race finished"
    L=$OUT/td${r}_ann/native_play.log
    marks=$(grep -ac 'TEST SLAM: car .* marked slammed now' $L)
    f30=$(grep -ac "slammed: its wall-crash factor 0.30 (the race's rule: $rule)" $L)
    f100=$(grep -a "slammed: its wall-crash factor 1.00 (the race's rule: $rule)" $L | grep -vc 'reset within 1 s')   # (a car reset within the second keeps the game's 1.0)
    fres=$(grep -ac "slammed: its wall-crash factor 1.00 (the race's rule: $rule) (reset within 1 s" $L)
    over=$(grep -ac "slam over: its wall-crash factor 1.00" $L)
    if [ $r = e ]; then
      [ "$marks" -ge 1 ] && [ "$f30" -ge 1 ] && [ "$f100" = 0 ] && [ "$over" -ge 1 ] && echo "  ok   tde ann: slammed, her car's factor 0.30 for its second, 1.00 after ($marks slams, $f30 at 0.30, $over over at 1.00, $f100 at 1.00 while slammed; $fres at 1.00 reset within the second, the game's own exception)" ||
        echo "  FAIL tde ann: the factor: $marks slams, $f30 at 0.30, $f100 at 1.00 while slammed, $over over at 1.00 (0.30 while slammed wanted)"
    else
      [ "$marks" -ge 1 ] && [ "$f100" -ge 1 ] && [ "$f30" = 0 ] && echo "  ok   tdo ann: slammed, her car's factor 1.00 throughout ($marks slams, $f100 at 1.00, $f30 at 0.30)" ||
        echo "  FAIL tdo ann: the factor: $marks slams, $f100 at 1.00, $f30 at 0.30 (1.00 throughout wanted)"
    fi
    echo "  note td$r: Ann's own crashes on her copy $(grep -ac 'online-race. own car crashing' $L), her car's crashes on Ben's copy $(grep -ac 'online-race. remote car crashing' $OUT/td${r}_ben/native_play.log)"
    grep -a "\[takedowns\].*TEST SLAM\|\[takedowns\].*slam" $L | head -4 | sed "s/^/  note td$r ann: /" | cut -c1-170
    [ $r = e ] && ok $OUT/td${r}_ben/native_play.log 'the host.s takedowns: Easier' "tde ben: the host's choice sent"
  done
fi

if want tdg; then
  echo "== tdg. TAKEDOWNS changed in GAME SETTINGS after the joiner's READY (as the track and laps: her READY stays, her card follows); the race and its rematch both Easier on both copies"
  # (Ben, once Ann is READY: the ROOM's OPTIONS, GAME SETTINGS -- the row above the last, twelve Downs and one Up -- the
  #  form's last row by twelve Downs, TAKEDOWNS the row above it: Right, Down, Enter (SAVE: straight back to the ROOM);
  #  Space (Ann ready: no question); RESULTS' To the room; the rematch's ROOM: Space and the ready question's Yes)
  TGSO="room-options:200:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:82,+150:40"
  TD11="+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81"
  BK="$INV_KEYS,file=$SIGW/tdg-ann-ready:300:27,$TGSO,create:300:81,$TD11,+100:82,+100:79,+150:81,+100:40,room:600:44,results:900:29,room:600:44,ask:300:29"
  copy tdg_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=car-select:60:29,room:120:25,results:900:29" "" 90000 &
  P1=$!; on_hub tdg_ann; sig tdg_ann 'the ROOM: ready' tdg-ann-ready
  copy tdg_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$BK" "" 90000 &
  P2=$!; wait $P1 $P2; sig_end
  LA=$OUT/tdg_ann/native_play.log LB=$OUT/tdg_ben/native_play.log
  ok $LA 'the ROOM: ready' "ann: READY"
  ok $LB 'CREATE GAME: TAKEDOWNS now Easier' "ben: GAME SETTINGS' TAKEDOWNS Easier"
  ok $LB 'the host.s takedowns: Easier .its players told' "ben: the room's players told"
  after $LA 'the ROOM: ready' 'Takedowns Easier' "ann: her card says Easier after her READY"
  awk '/the ROOM: ready/ && !r { r = 1; next } r && /the race.s takedown rule/ { e = 1; exit } r && /the ROOM: not ready/ { bad = 1 }
       END { print (r && e && !bad ? "  ok   " : "  FAIL ") "ann: still READY until the race (a settings change keeps it, as the track and laps)" }' $LA
  for w in ben ann; do L=$OUT/tdg_$w/native_play.log
    n=$(grep -ac "the race's takedown rule: Easier" $L); o=$(grep -ac "the race's takedown rule: Original" $L)
    [ "$n" -ge 2 ] && [ "$o" = 0 ] && echo "  ok   $w: the race and its rematch both Easier ($n Easier, $o Original)" || echo "  FAIL $w: the races' rules: $n Easier, $o Original (2 Easier wanted)"
    ok $L 'REMATCH: car select led out with the same car' "$w: the rematch"
  done
fi

if want tds; then
  echo "== tds. TAKEDOWNS on CREATE GAME (Race): Easier by its key (the row above CREATE), the game made with it, the ROOM's card saying it (shots at 1280x720)"
  # (the hub's first row by six Ups, CREATE GAME one down; the form's last row by twelve Downs -- its rows never wrap)
  TDT="82,+50:82,+50:82,+50:82,+50:82,+50:82" TDD="+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81"
  # (paced from the hub on: the shots' polls and the keys' VBlanks keep together; TAKEDOWNS held 2000 VBlanks for its shots)
  TDK="hub:600:$TDT,+100:81,+150:29,create:300:81,$TDD,+100:82,+100:79,+2000:81,+150:40,car-select:300:29"
  RENDER_EXTRA="--size 1280x720" copy tds_ben "$BEN B3NATIVE_ONLINE_DHT=0 PACE_FROM=9000 B3NATIVE_KEYS_ON=$TDK B3NATIVE_SHOTS_ON=create:1400/1900/2400,room:300/700" "" 40000
  L=$OUT/tds_ben/native_play.log
  ok $L 'CREATE GAME: TAKEDOWNS now Easier' "ben: TAKEDOWNS Easier by its key"
  ok $L 'the host.s takedowns: Easier' "ben: sent with his game"
  ok $L "the ROOM's race: .*Takedowns Easier" "ben: THE RACE card says Takedowns Easier"
  echo "  note ben: shots: $(ls $OUT/tds_ben/shots 2>/dev/null | tr '\n' ' ')"
fi

if want 7; then
  echo "== 7. after a race: a rematch, everyone in the waiting room again (no old page drawn)"
  # (W31: a real press on the race's end -- the host's To the room on RESULTS, Continue then Triangle on the score pages --
  #  unless the run gives its own RACE_HOLD_BEN; the pages then left within 30 s of everyone done)
  # (a caller's own RACE_HOLD_BEN / RACE_HOLD_ANN, set even empty -- online_press_check.sh's cases -- replaces these)
  RACE_HOLD_BEN=${RACE_HOLD_BEN-$MODE_PRESS} RACE_HOLD_ANN=${RACE_HOLD_ANN-$MODE_PRESS_ANN} race rm ""
  for w in ben ann; do
    L=$OUT/rm_$w/native_play.log
    page_time $L $w
    ok $L 'records: this race' "$w: the race finished"
    ok $L 'ONLINE at once (after a race)' "$w: the post-race pages behind a held display"
    ok $L 'after a race: the awards ended by themselves' "$w: the awards walked to their end, not drawn"
    ok $L 'REMATCH: car select led out with the same car' "$w: car select passed"
    held $L 'the waiting room after'
    same $L 'car chosen:' "$w: the rematch's car and paint = the raced one"
    leave_closes $L $w if
    results_go_closes $L $w if
    score_press_closes $L $w
    case "$w:${RACE_HOLD_BEN-$MODE_PRESS}" in ben:*results:*:29*) results_press_closes $L ben 90 ;; esac
    case "$w:${RACE_HOLD_ANN:-}" in ann:*results:*:29*) results_press_closes $L ann 1800 ;; esac
    [ $w = ann ] && joiner_no_remake $L ann
    # (2026-12-23: a joiner whose search waited for the host -- "found after" -- in the ROOM within 30 s of it, through
    #  the rematch's own car select)
    awk -v w=$w '/REMATCH: the host.s new game found after/ && !f { match($0, /VBlank [0-9]+/); f = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
         f && !r && /the ROOM screen up/ { match($0, /VBlank [0-9]+/); r = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
         END { if (!f) print "  ok   " w ": no longer wait for the host"; else print ((r && r - f <= 1800) ? "  ok   " : "  FAIL ") w ": the ROOM after the longer wait " (r ? r - f " VBlanks after its game was found (30 s at most)" : "never") }' $L
    # the host stays the host while it lives (the game's host migration: a change from one player's id to another's)
    awk -v w=$w 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
                 /the network.s host id -?[0-9]+, this player/ { h = $0; sub(/.*host id /, "", h); h += 0
                   if (h > 0 && prev > 0 && h != prev) ch[++n] = v; prev = h > 0 ? h : 0 }   # (a session ended, -1: the next its own)
                 /gone \(its goodbye\)|the host has left/ { for (i = 1; i <= n; i++) if (ch[i] >= v - 600) ch[i] = -1 }   # (the host gone: the migration of the game in the 10 s before it is not counted)
                 END { for (i = 1; i <= n; i++) if (ch[i] >= 0) c++
                       print (c == 0 ? "  ok   " : "  FAIL ") w ": the network'"'"'s host unchanged while it lives (" c + 0 " changes)" }' $L
    # (the Crash modes: no page held over a round's score -- an old online page held more than 5 s, with no screen of ours
    #  over it (the pre-race band), from the first race to the way back to ONLINE; a Race's after-race pages are RESULTS')
    tm=$(grep -ao 'TEST MODE: [0-9]*' $OUT/rm_ben/native_play.log | head -1 | sed 's/.*: //')
    case "$tm" in 2|3|4) awk -v w=$w '/keys: driving/ { d = 1 } /ONLINE at once \(after a race\)/ { d = 0; a = 0 }
                 /the pre-race band up/ { band = 1; if (a) { match($0, /VBlank [0-9]+/); u = substr($0, RSTART + 7, RLENGTH - 7) + 0; if (u - a > 300 && u - a > worst) { worst = u - a; wp = pg } a = 0 } }
                 /the pre-race band closed/ { band = 0; if (held) { match($0, /VBlank [0-9]+/); a = substr($0, RSTART + 7, RLENGTH - 7) + 0 } }
                 d && /§9 guard: an old online page current/ { held = 1; if (!band) { match($0, /VBlank [0-9]+/); a = substr($0, RSTART + 7, RLENGTH - 7) + 0 }; pg = $0; sub(/.*the page /, "", pg) }
                 d && /§9 guard: no old online page/ { held = 0; if (a) { match($0, /VBlank [0-9]+/); b = substr($0, RSTART + 7, RLENGTH - 7) + 0
                   if (b - a > 300 && b - a > worst) { worst = b - a; wp = pg } } a = 0 }
                 END { print (worst == 0 ? "  ok   " : "  FAIL ") w ": no page held more than 5 s after the race began" (worst ? " (" worst " VBlanks, " wp ")" : "") }' $L ;;
    esac
    # quick win: the load back from the race as FAST LOADING says (the first load of > 50 VBlanks once this copy drove):
    # with the setting on -- a "fast loading on" anywhere in the log (VBlank 1's, the load back's; online play turns it off
    # for the race), under 1.5 s wall; with it off (tc_benslow: the log never says on), the game's own time for the load --
    # its VBlanks at 59.94 Hz -- give or take: 15 % and 1 s more. (A load back whose "on" never came stays a FAIL)
    awk -v w=$w '/: fast loading on/ { fast = 1 }
                 /keys: driving/ { d = 1 } d && !got && /loading screen gone after [0-9]+ VBlanks/ { n = $0; sub(/.*gone after /, "", n); n += 0
                  if (n > 50) { t = $0; sub(/.* in /, "", t); t += 0; g = $0; sub(/.*VBlanks \(/, "", g); g += 0; got = 1 } }
                 END { lim = fast ? 1.5 : g * 1.15 + 1.0
                       print ((got && t < lim) ? "  ok   " : "  FAIL ") w ": the load back from the race " (got ? t " s wall (" (fast ? "fast loading" : "FAST LOADING off: the game'"'"'s " g " s, at most " lim) ")" : "not seen") }' $L
  done
  # quick win: the host's start margin from the links' round trips (the game's 5 s) -- a Race's: the other modes keep the
  # game's own lead (Road Rage 10 s) or start through another row (the Crash modes), said as a note
  if [ "$(echo "${PKG_ENV:-}" | grep -o 'B3NATIVE_ONLINE_TEST_MODE=[0-9]*' | cut -d= -f2)" = "" ] || echo "${PKG_ENV:-}" | grep -q 'B3NATIVE_ONLINE_TEST_MODE=0\b'; then
  awk '/the race.s start: [0-9.]+ s from now/ && !seen { t = $0; sub(/.*the race.s start: /, "", t); t += 0; seen = 1 }
       END { print ((seen && t <= 2.0) ? "  ok   " : "  FAIL ") "ben: the race start " (seen ? t " s after everyone loaded (the game: 5 s)" : "not logged") }' $OUT/rm_ben/native_play.log
  else
    echo "  note ben: the race start's margin not checked (not a Race: the mode's own start)"
  fi
  early ann $OUT/rm_ann/native_play.log
  ok $OUT/rm_ben/native_play.log 'REMATCH: the same game made again' "ben: the same game made again"
  same $OUT/rm_ben/native_play.log 'CREATE GAME settings:' "ben: the rematch game's settings = the last game's (mode, track, laps, flags, who)"
  ok $OUT/rm_ann/native_play.log 'REMATCH: the host.s new game looked for' "ann: the host's new game looked for"
  [ "$(grep -ac '<- gjoi' $OUT/rm_ben/native_play.log)" -ge 2 ] && echo "  ok   Ann in Ben's new game (a second gjoi)" || echo "  FAIL Ann in Ben's new game (one gjoi)"
fi

if want 7j; then
  echo "== 7j. join -> leave -> host -> race -> rematch (test 6's regression: a copy that joined, then hosts, in one run)"
  # Max hosts (QUICK MATCH, none, one made); Ben QUICK MATCHes into it, leaves the room, then hosts: invites Ann, races, rematch
  copy jr_max "$MAX PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE" "" 40000 &   # (paced: in its room until Ben has joined and left)
  P0=$!; on_hub jr_max; sig jr_max 'the ROOM screen up' max-room
  SL=774,775,776,85,86,88,89,946,947,1260,1261,1264,1265,2868
  copy jr_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_PAGE_LOG=1 B3NATIVE_STRING_LOG=$SL B3NATIVE_KEYS_ON=car-select:60:29" "" ${RACE_VBLANKS:-95000} &
  P1=$!; on_hub jr_ann; sig jr_ann 'the ROOM screen up' jr-ann-room
  # (Ben, once Max's room is up: QUICK MATCH into it, his car, the ROOM's Esc: leave? Yes; on the hub: FRIENDS, Ann, INVITE?
  #  Yes, his car; Start once Ann is in his room)
  JK="hub:600:29,car-select:300:29,room:600:41,ask:300:29,${INV_KEYS},file=$SIGW/jr-ann-room:300:44,ask:300:29"
  waitsig max-room
  copy jr_ben "$BEN B3NATIVE_ONLINE_PUBLIC_AT=$LAN:$PM B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_PAGE_LOG=1 B3NATIVE_STRING_LOG=$SL B3NATIVE_KEYS_ON=$JK" "" ${RACE_VBLANKS:-95000} &
  P2=$!; wait $P1 $P2; kill $P0 2>/dev/null; wait $P0 2>/dev/null
  L=$OUT/jr_ben/native_play.log
  ok $L 'link: open (joiner' "ben: joined Max's game first"
  ok $L 'the ROOM: Leave' "ben: left it"
  awk '/link: open \(joiner/ { j = 1 } j && /link: open \(host, player 0/ { ok = 1 } j && /link: open \(host, player [1-9]/ { bad = $0 }
       END { print (ok && !bad ? "  ok   " : "  FAIL ") "ben: hosts as player 0 after the join" (bad ? " (" bad ")" : "") }' $L
  n=$(grep -ac 'mesg .*PRIV=' $L); [ "$n" -lt 50 ] && echo "  ok   ben: no private-message loop ($n)" || echo "  FAIL ben: a private-message loop ($n mesg PRIV)"
  for w in ben ann; do
    L=$OUT/jr_$w/native_play.log
    ok $L 'the race.s send gap [0-9]* frames (2 players' "$w: two players at the start"
    ok $L 'records: this race' "$w: the race finished"
    ok $L 'REMATCH: car select led out with the same car' "$w: the rematch's car select passed"
  done
  [ "$(grep -ac '<- gjoi' $OUT/jr_ben/native_play.log)" -ge 2 ] && echo "  ok   Ann in Ben's game, then his rematch (two gjoi)" || echo "  FAIL Ann in Ben's rematch ($(grep -ac '<- gjoi' $OUT/jr_ben/native_play.log) gjoi)"
fi

if want ij; then
  echo "== ij. a friend's invite joined, alone, ${IJ_N:-10} times: Ann in Ben's room each time (no 'the host has left'); Ben's car select -> ROOM time and any stall said"
  for k in $(seq 1 ${IJ_N:-10}); do
    copy ij${k}_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=car-select:60:29" "" 26000 &
    P1=$!; on_hub ij${k}_ann
    copy ij${k}_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$INV_KEYS" "" 26000 &
    P2=$!; wait $P1 $P2
    LA=$OUT/ij${k}_ann/native_play.log LB=$OUT/ij${k}_ben/native_play.log
    ok $LA 'the ROOM screen up' "ij$k ann: in Ben's room"
    none $LA 'an invite taken: joining' 'the host has left' "ij$k ann: no 'the host has left'"
    echo "  note ij$k: Ben's car select -> ROOM $(grep -ao 'the ROOM up [0-9]*' $LB | head -1 | awk '{print $4}') ms; stalls over 2 s: ben $(grep -ao 'game thread fell [0-9.]* ms' $LB | awk '$4 > 2000 {print $4}' | tr '\n' ' ')/ ann $(grep -ao 'game thread fell [0-9.]* ms' $LA | awk '$4 > 2000 {print $4}' | tr '\n' ' ')"
  done
fi

if want acc; then
  echo "== acc. the landings: after a race and a rematch the joiner leaves; the host leaves a joined room -- each lands on our hub (no old page)"
  race ac "" "room#2:300:41,ask:300:29" 9300,37800,38000   # (Ann: after the race and the rematch, the ROOM's Esc: leave? Yes)
  landed $OUT/ac_ann/native_play.log "ann: results, rematch, leave"
  copy hl_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=car-select:60:29" "" 30000 &
  P1=$!; on_hub hl_ann; sig hl_ann 'the ROOM screen up' hl-ann-room
  copy hl_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$INV_KEYS,file=$SIGW/hl-ann-room:300:41,ask:300:29" "" 32000 &   # (Ben leaves his room with Ann in it)
  P2=$!; wait $P1 $P2
  ok $OUT/hl_ben/native_play.log '<- gjoi' "Ann in Ben's game"
  landed $OUT/hl_ben/native_play.log "ben (host): leaves his room"
  ok $OUT/hl_ann/native_play.log 'online guard: mark leave host-left' "ann: the host left"
  landed $OUT/hl_ann/native_play.log "ann (joiner): the host left"
  quick_hub $OUT/hl_ann/native_play.log 'the host has left' "ann (joiner): the host left"
fi

if want 8; then
  echo "== 8. after a race, no rematch (check switch on the host): both on the ONLINE page; the host's CREATE GAME then meets no award"
  # (and the race start's message lost once: the host's game datagrams dropped 150 ms from its setting -- the game's own resend
  #  must still reach the joiner before the start)
  RACE_VBLANKS=${RACE_VBLANKS:-80000} race nr "B3NATIVE_ONLINE_TEST_NO_REMATCH=1 B3NATIVE_ONLINE_TEST_CREATE_AFTER=4500 B3NATIVE_ONLINE_TEST_START_DROP_MS=150"
  held $OUT/nr_ben/native_play.log 'the ONLINE page after'
  ok $OUT/nr_ben/native_play.log 'TEST: a game datagram to player [0-9] dropped (the start drop)' "ben: the start's first send dropped (check)"
  early ann $OUT/nr_ann/native_play.log
  ok $OUT/nr_ann/native_play.log 'records: this race' "ann: that race ran and finished"
  ok $OUT/nr_ann/native_play.log 'REMATCH: the host.s new game not found (the host: this game is over, no new one' "ann: told by the host: no new game"
  held $OUT/nr_ann/native_play.log 'the ONLINE page after'
  ok $OUT/nr_ben/native_play.log 'after a race: CREATE GAME from the ONLINE page (check)' "ben: CREATE GAME from the ONLINE page"
  awk '/CREATE GAME from the ONLINE page \(check\)/ { on = 1 } on && /menu page 01E984(14|18|04)/ { bad = 1 } on && /ONLINE at once: car select after/ { car = 1 }
       END { print ((car && !bad) ? "  ok   " : "  FAIL ") "ben: that CREATE GAME reached car select with no award page (" (bad ? "an award page came" : car ? "none" : "no car select") ")" }' \
      $OUT/nr_ben/native_play.log
fi

if want 8i; then
  echo "== 8i. after a race the host goes to his hub (no new game): Ann told at once; then his new game and invite: she gets in"
  # (2026-12-23: the host's "this game is over, no new one" ends her search within seconds -- not the 90 s; the flag it set
  #  must not stop the next invite's join)
  # (his second invite: the HUB screen opens on the row last chosen -- FRIENDS -- so Enter at once, then as the first)
  # (Ben's Leave on RESULTS first: RESULTS waits for the host's press, and Leave is his way to his hub, "no new game"
  #  told there -- without it the page stood to its own end, ~2 minutes)
  RACE_HOLD_BEN="results:300:41,hub:600:29,friends:150:29,ask:200:29,car-select:300:29" RACE_VBLANKS=${RACE_VBLANKS:-60000} race ni "B3NATIVE_ONLINE_TEST_NO_REMATCH=1" "message:120:29,car-select:60:29"   # (Ann: OK on the game-closed words -- the invite waits behind them -- then her car)
  LA=$OUT/ni_ann/native_play.log LB=$OUT/ni_ben/native_play.log
  ok $LB 'no new game: the players told' "ben: his players told (no new game)"
  leave_closes $LB ben; leave_closes $LA ann; joiner_no_remake $LA ann
  n=$(grep -ac 'an invite sent to' $LB); [ "$n" -ge 2 ] && echo "  ok   ben: his second invite sent ($n)" || echo "  FAIL ben: his second invite not sent ($n invite(s); the HUB row: $(grep -a 'the HUB screen: row' $LB | tail -2 | sed 's/.*the HUB screen: //' | tr '\n' ';'))"
  ok $LA 'the host: this game is over, no new one' "ann: the link took the host's game over"
  no_new_game_ended $LA "ann"
  # (his invite after her OK: its question -- or, with the checks' accept switch, its join at that point)
  awk '/a message: "Ben left, so the game ended\."/ { m = 1 } m && (/a message \(a question\): .*Ben/ || /an invite from Ben.*: joined \(checks\)/) { q = 1 }
       END { print (q ? "  ok   " : "  FAIL ") "ann: his invite asked after her OK on the game-closed words" (m ? "" : " (no game-closed words)") }' $LA
  n=$(grep -ac 'the ROOM screen up' $LA); [ "$n" -ge 2 ] && echo "  ok   ann: in his new game's ROOM after the invite ($n ROOMs)" || echo "  FAIL ann: not in his new game's ROOM ($n ROOM(s))"
fi

# (rlgo: her Esc one VBlank after the go-on, on its own event -- a file signal, polled every 0.25 s, came after the page
#  had closed. In the page's 26-VBlank lead-out her Leave still counts: no rematch, her hub. In step rl, and alone: rlgo)
rlgo_case() {
  RACE_HOLD_BEN="results:2400:29" RACE_HOLD_ANN="go-on:1:41" race rlgo ""
  local L=$OUT/rlgo_ann/native_play.log
  after $L "RESULTS: the race logic's go-on 1" 'RESULTS: Leave (back to the hub' "ann (rlgo, her Leave in the lead-out): Leave taken"
  none $L "RESULTS: the race logic's go-on 1" 'REMATCH: the host.s new game looked for' "ann (rlgo): no rematch after it"
  after $L "RESULTS: the race logic's go-on 1" 'online guard: mark hub' "ann (rlgo): her own hub"
}
if want rlgo; then
  echo "== rlgo. Ann's Leave in RESULTS' lead-out after the go-on"
  rlgo_case
fi

if want rl; then
  # (RL_CASES="<case> ...": only those cases -- e.g. "rlq rlqc"; empty: all of rl, then rlff / rlfr)
  rl_on() { [ -z "${RL_CASES:-}" ] || case " $RL_CASES " in *" $1 "*) return 0 ;; *) return 1 ;; esac; }
  echo "== rl. the host leaves RESULTS (Esc): while Ann still drives, and while she is on RESULTS (pressed To the room, or not)"
  # (2026-12-23) what the others see: a host leaving said "no new game" -- after her race, or at once on her RESULTS,
  # Ann off RESULTS within 2 s and her search ended with the host's words on her hub, never a wait
  rl_ann() {   # rl_ann <name> <what> [if: Ann may have no RESULTS -- the host's "no new game" came before her race ended]
    local LA=$OUT/$1_ann/native_play.log LB=$OUT/$1_ben/native_play.log
    ok $LB 'RESULTS: Leave (back to the hub' "ben ($2): Leave"
    leave_closes $LB "ben ($2)"
    leave_closes $LA "ann ($2)" ${3:-}
    no_new_game_ended $LA "ann ($2)"
    results_kept $LA "ann ($2)"
    ok $LA 'a message: ".*left, so the game ended' "ann ($2): the host's words over her hub"
    joiner_no_remake $LA "ann ($2)"
  }
  if rl_on rl2; then
  RACE_HOLD_BEN="results:60:41" race rl2 ""
  # (W35: the case is "while she drove" -- decided on the last standings line BEFORE his Leave; a Leave after her finish
  #  is not this case: it did not run)
  awk '/RESULTS standings:/ && !l { s = $0 } /RESULTS: Leave \(back to the hub/ && !l { l = 1; d = s ~ /Ann (lap|racing)/ }
       END { if (!l) print "  FAIL rl2: the case did not run (no Leave)"
             else print (d ? "  ok   rl2: Ann still driving at his Leave" : "  FAIL rl2: the case did not run (Ann had finished before his Leave: " (s ? substr(s, index(s, "RESULTS standings")) : "no standings") ")") }' $OUT/rl2_ben/native_play.log
  rl_ann rl2 "the host left while she drove"
  fi
  if rl_on rl3p; then
  RACE_HOLD_BEN="results:2400:41" RACE_HOLD_ANN="results:300:29" race rl3p ""
  rl_ann rl3p "the host left, she had pressed"
  fi
  if rl_on rl3n; then
  RACE_HOLD_BEN="results:2400:41" race rl3n ""
  rl_ann rl3n "the host left, she had not pressed"
  fi
  if rl_on rlg; then
  # (a Leave in the same moment as the host's go-on: one lead-out, the page's own or ours, never a second StartLeadOut on
  #  a page already leading out. Two cases, her window being some 26 VBlanks: her Esc on Ben's To the room (his hidden
  #  press), and on her own copy's go-on. A signal that never came: the case did not run -- its own FAIL)
  rlg_case() {   # rlg_case <name> <tag watched> <pattern>
    sig $2 "$3" $1-go
    RACE_HOLD_BEN="results:2400:29" RACE_HOLD_ANN="file=$SIGW/$1-go:1:41" race $1 ""
    [ -e "$SIGD/$1-go" ] || { echo "  FAIL $1: the case did not run (its signal '$3' never came)"; return; }
    local L=$OUT/$1_ann/native_play.log
    ok $L 'RESULTS: Leave (back to the hub' "ann ($1, her Leave at the go-on): Leave"
    leave_closes $L "ann ($1, her Leave at the go-on)"
    grep -a 'RESULTS: Leave: the results page' $L | sed "s/.*RESULTS: Leave: /  note ann ($1): /"
    n=$(cat $OUT/$1_*/native_play.log | grep -ac 'crash: signal'); [ "$n" = 0 ] && echo "  ok   $1: no crash" || echo "  FAIL $1: $n crash(es)"
  }
  rlg_case rlg rlg_ben "hidden press: the race results page.s Cross"
  rlgo_case
  fi
  rl_asked() { grep -qa 'RESULTS standings: .*Ann \(lap\|racing\)' $OUT/$1_ben/native_play.log || { echo "  FAIL $1: the case did not run (Ann had finished before his press: no question)"; return; }
               ok $OUT/$1_ben/native_play.log "the game's question 313 (type 7): asked as ours" "ben ($1): the question asked (ours)"
               ok $OUT/$1_ben/native_play.log 'the player answered YES' "ben ($1): answered YES"; }
  if rl_on rlq; then
  # (the host's YES to leaving before all finished, then his Leave in the 20 s countdown: Ann, still driving, finishes,
  #  then her search ends with his words)
  RACE_AI_ANN=0 RACE_HOLD_BEN="results:300:29,ask:60:29,+600:41" race rlq ""   # (Ann does not drive: the countdown can't end by her finish)
  # (Ann not driving: the host's "no new game" comes before her race ends -- no RESULTS of hers then, her race's end
  #  straight to her hub with his words)
  rl_ann rlq "the host's YES, then his Leave in the countdown" if
  rl_asked rlq
  L=$OUT/rlq_ann/native_play.log
  if grep -qa 'the host.s countdown: its banner up here' $L; then
    awk '/the host.s countdown: its banner up here/ && !a { match($0, /VBlank [0-9]+/); a = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
         /the host.s countdown: its time up/ && !b { match($0, /VBlank [0-9]+/); b = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
         END { d = b - a; print ((b && d >= 1140 && d <= 1260) ? "  ok   " : "  FAIL ") "ann (countdown): out when its time was up " (b ? d " VBlanks after its banner (20 s, +-1)" : "never") }' $L
  else echo "  note ann (countdown): she had finished before his YES (the countdown not shown in this run)"; fi
  fi
  if rl_on rlqc; then
  # (YES, his Cancel at +5 s, then his Leave at +10 s. Ann does not drive, so she is still racing when he presses (an AI
  #  finish first left no question at all) -- and the countdown he cancelled never ends her race (the design: she ends it
  #  herself). She is not trapped: once his "no new game" reaches her she leaves by the pause menu's QUIT TO LOBBY, and
  #  her hub has his words)
  sig rlqc_ann 'the host: this game is over, no new one' rlqc-over
  RACE_AI_ANN=0 RACE_HOLD_BEN="results:300:29,ask:60:29,+300:29,+300:41" \
    RACE_HOLD_ANN="file=$SIGW/rlqc-over:300:41,+120:81,+30:81,+30:81,+30:81,+40:29,+90:82,+30:29" race rlqc ""
  LB=$OUT/rlqc_ben/native_play.log L=$OUT/rlqc_ann/native_play.log
  ok $LB 'RESULTS: Leave (back to the hub' "ben (the host's YES, Cancel, then Leave): Leave"
  leave_closes $LB "ben (the host's YES, Cancel, then Leave)"
  rl_asked rlqc
  awk 'BEGIN { s = 0 } /the host.s countdown: its banner up here/ && s == 0 { s = 1 } /the host.s countdown: cancelled by the host/ && s == 1 { s = 2 }
       /the host: this game is over, no new one/ && s == 2 { s = 3 }
       /the host.s countdown: its time up: the race.s go-on set here/ && s >= 2 { bad = 1 }
       END { if (s < 1) print "  FAIL ann (Cancel, Leave): the case did not run (no countdown banner)";
             else if (s < 2) print "  FAIL ann (Cancel, Leave): the Cancel never seen";
             else print (bad ? "  FAIL " : "  ok   ") "ann (Cancel, Leave): the Cancel seen, no race ended by the cancelled countdown" }' $L
  after $L 'cancelled by the host' 'the host: this game is over, no new one' "ann (Cancel, Leave): his Leave's no new game after the Cancel"
  after $L 'the host: this game is over, no new one' "the pause menu's QUIT: out of the race" "ann (Cancel, Leave): her own QUIT TO LOBBY after it"
  # (her own QUIT the last thing done: her own words over her hub, exactly once, and no host's words after them)
  awk '/the pause menu.s QUIT: out of the race/ && !q { q = 1; next } q && /a message: "You left the race\."/ { n++; m = 1; next } m && /left, so the game ended/ { h = 1 }
       END { if (!q) print "  FAIL ann (Cancel, Leave): the case did not run (no QUIT)";
             else print ((n == 1 && !h) ? "  ok   " : "  FAIL ") "ann (Cancel, Leave): her own QUIT'"'"'s words over her hub (\"You left the race.\" " n " time(s)" (h ? "; the host'"'"'s words after them" : "") ")" }' $L
  none $L "the pause menu's QUIT: out of the race" 'REMATCH: the same game made again' "ann (Cancel, Leave) (a joiner): no game of its own made"
  fi
  if rl_on rl312; then
  # (the page's own Triangle -- a keyboard's C -- on RESULTS: withheld, its question 312 never over ours; then our Leave:
  #  the hub, no new game)
  RACE_HOLD_BEN="results:300:6,+60:6,+60:41" race rl312 ""
  L=$OUT/rl312_ben/native_play.log
  none $L 'key 6 down' "the game's question 312" "ben (C on RESULTS): no question 312"
  leave_closes $L "ben (C, C, then Leave)"
  none $L 'RESULTS: Leave' 'REMATCH: the same game made again' "ben (C, C, then Leave): no new game"
  fi
  if rl_on rlt; then
  # (Ann typing a chat line on RESULTS (T) when Ben leaves: the line given up, RESULTS led out, her hub with his words)
  RACE_HOLD_BEN="results:2400:41" RACE_HOLD_ANN="results:600:23" race rlt ""
  L=$OUT/rlt_ann/native_play.log
  ok $L 'RESULTS: chat typing' "ann (typing when he left): T on RESULTS"
  rl_ann rlt "the host left while she typed"
  fi
  if rl_on rl2nd; then
  # (two races in one session: Ben leaves the SECOND race's RESULTS, Ann presses nothing -- her RESULTS kept 10 s after
  #  its standings, then led out by itself, as in a copy's first race)
  # (the rematch room's Start: Ben's Space once his room is up again -- early (600) and late (1800 VBlanks: the rematch
  #  waited on, the clocks' and the NAT data's cases) -- its question's YES if Ann is not ready yet. The second race
  #  started and driven on both copies, each with the same car in both races, its full id)
  rl2nd_case() {   # rl2nd_case <name> <the room's VBlanks before Start>
    RACE_HOLD_BEN="results:2400:29,file=$SIGW/$1-ann-room2:$2:44,ask:300:29,results:600:41" RACE_VBLANKS=95000 race $1 ""
    local L=$OUT/$1_ann/native_play.log w
    for w in ann ben; do
      n=$(grep -ac 'records: this race' $OUT/$1_$w/native_play.log); [ "$n" -ge 2 ] && echo "  ok   $w ($1): both races driven to the end" || echo "  FAIL $w ($1): $n race(s) driven to the end (2 wanted)"
      car_ids $OUT/$1_$w/native_play.log "$w ($1)"
    done
    n=$(grep -ac 'RESULTS up' $L); [ "$n" -ge 2 ] && echo "  ok   ann ($1): two RESULTS" || echo "  FAIL ann ($1): $n RESULTS"
    ok $L 'RESULTS: the host made no new game: the results page to lead out' "ann ($1): led out by herself after his Leave"
    results_kept $L "ann ($1)"
  }
  rl2nd_case rl2nd 600
  rl2nd_case rl2nd_late 1800
  fi
  if rl_on rl2x; then
  # (Leave twice: the second does nothing)
  RACE_HOLD_BEN="results:2400:29" RACE_HOLD_ANN="results:300:41,+6:41" race rl2x ""
  L=$OUT/rl2x_ann/native_play.log
  leave_closes $L "ann (Leave twice)"
  n=$(grep -ac 'RESULTS: Leave: the results page \(led out\|already leading out\)' $L); [ "$n" = 1 ] && echo "  ok   ann (Leave twice): one lead-out" || echo "  FAIL ann (Leave twice): $n lead-outs"
  fi
fi

if want gl; then
  echo "== gl. the ONLINE page released while its globe is not made yet (the checks' switch, after a race): the release without it, no crash, the main menu"
  # (the globe's Prepare fails until memory block 19 is given back, a few VBlanks after the last globe's release: after a
  #  race the ONLINE page takes input before then; the switch releases it once in that window, as the HUB screen's Back)
  RACE_HOLD_BEN="results:2400:29" RACE_VBLANKS=${RACE_VBLANKS:-50000} race gl "B3NATIVE_ONLINE_TEST_NO_REMATCH=1 B3NATIVE_ONLINE_TEST_RELEASE_NO_GLOBE=1"
  L=$OUT/gl_ben/native_play.log
  ok $L 'TEST: the ONLINE page released with its globe not made yet' "ben: released while its globe was not made (check)"
  after $L 'TEST: the ONLINE page released with its globe not made yet' 'the globe released before its globe was made' "ben: the release without the missing globe"
  after $L 'TEST: the ONLINE page released with its globe not made yet' 'back to the main menu' "ben: the main menu"
  grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   ben: ran to its end (no crash)" || echo "  FAIL ben: no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-160))"
fi

if { want rl && [ -z "${RL_CASES:-}" ]; } || want rlff; then
  echo "== rlff. presses on a page's first frame after a transit: Ben's Back on his hub after a race, then Enter on the main menu; Ann's Leave in the rematch's ROOM"
  # (2026-12-24: a scene started while the after-race pages were still being taken down crashed the page manager -- an
  #  invite's card on the hub's first frame; a player's own quick press is the other way in. Ben: OK on RESULTS, then
  #  Back as soon as the hub is up: the main menu, no crash)
  # (then, on the main menu the moment it is up after that Back, Enter at once: ONLINE again -- "online-out" fires as
  #  ONLINE is left, the main menu's first page 2 VBlanks later: the press 6 VBlanks on, on its first frames)
  RACE_HOLD_BEN="results:2400:29,hub:1:41,online-out:6:40" RACE_VBLANKS=${RACE_VBLANKS:-50000} race rlff "B3NATIVE_ONLINE_TEST_NO_REMATCH=1"
  L=$OUT/rlff_ben/native_play.log
  grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   ben (Back on the hub's first frame): ran to its end (no crash)" \
    || echo "  FAIL ben (Back on the hub's first frame): no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-160))"
  ok $L 'the HUB screen: Back (the main menu)' "ben (Back on the hub's first frame): the Back taken"
  after $L 'the HUB screen: Back (the main menu)' 'back to the main menu' "ben (Back on the hub's first frame): the main menu"
  # (how soon after the ONLINE page's own prepare the Back led it out: the page manager's next page)
  awk '/online guard: old page 01E99840 prepared at VBlank/ { match($0, /VBlank [0-9]+/); p = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       /the HUB screen: Back \(the main menu\)/ && p && !b { match($0, /VBlank [0-9]+/); b = substr($0, RSTART + 7, RLENGTH - 7) + 0; bp = p }
       END { if (b) print "  note ben: the Back " (b - bp) " VBlanks after the ONLINE page was prepared" }' $L
  after $L 'back to the main menu' ': the ONLINE page' "ben (Enter on the main menu's first frame): ONLINE again"
  # (the rematch's ROOM on its first frame: Ann's Leave, its question's YES half a second on -- a key held from before
  #  a question opened is not its answer -- her own hub; Ben's room goes on)
  RACE_HOLD_BEN="results:2400:29" RACE_HOLD_ANN="room#2:1:41,ask:30:29" RACE_VBLANKS=${RACE_VBLANKS:-50000} race rlfr ""
  L=$OUT/rlfr_ann/native_play.log
  grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   ann (Leave on the rematch ROOM's first frame): ran to its end (no crash)" \
    || echo "  FAIL ann (Leave on the rematch ROOM's first frame): no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-160))"
  n=$(grep -ac 'the ROOM screen up' $L); [ "$n" -ge 2 ] && echo "  ok   ann: the rematch's ROOM ($n ROOMs)" || echo "  FAIL ann: no rematch ROOM ($n ROOM(s))"
  ok $L 'the waiting room: Leave asked' "ann (Leave on the rematch ROOM's first frame): asked"
  after $L 'the waiting room: Leave asked' 'the ROOM: Leave' "ann (Leave on the rematch ROOM's first frame): left"
  after $L 'the ROOM: Leave' 'online guard: mark hub' "ann (Leave on the rematch ROOM's first frame): her own hub"
  grep -qa 'renderer ended (rc 0), game rc 0' $OUT/rlfr_ben/native_play.log && echo "  ok   ben (Ann left his rematch room at once): no crash" \
    || echo "  FAIL ben (Ann left his rematch room at once): no clean end"
fi

if want pz; then
  echo "== pz. the pause menu in an online race: Ann's Esc, then Continue -- drawn, taking the pad, her race on; then Esc, QUIT, YES -- her own hub, no rematch"
  # (2026-12-23: the pause page counted as an old online page -- frozen, CONNECTING..., no button)
  pz_case() { case " ${PZ_ONLY:-pz pq pqn pbq pr} " in *" $1 "*) return 0 ;; esac; return 1; }   # (PZ_ONLY: some cases alone)
  if pz_case pz; then
  RACE_HOLD_ANN="band:1500:41,+180:29" race pz ""
  L=$OUT/pz_ann/native_play.log
  awk '/key 41 down/ && !k { match($0, /VBlank [0-9]+/); k = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       k && !res && /the corner indicator shown: CONNECTING/ { c = 1 }
       /RESULTS up/ { res = 1 }
       k && /pause menu up/ { up = 1 } k && /pause menu gone|keys: driving/ && up { back = 1 }
       END { print (k && !c ? "  ok   " : "  FAIL ") "ann (pause): no CONNECTING... after her Esc"; print (up && back ? "  ok   " : "  FAIL ") "ann (pause): its menu up, then gone with her race on" }' $L
  ok $L 'records: this race' "ann (pause, Continue): finished her race"
  # (the pause menu's rows: RESUME, RETIRE, AUDIO, CONTROLLERS, QUIT TO LOBBY -- QUIT four down)
  fi

  if pz_case pq; then
  # (QUIT TO LOBBY, four down, Enter: the game's own question "Are you sure you want to quit?" -- its box, not ours (no
  #  "ask" event), YES above, NO below, opening on NO, no wrap. pqy: Up, Enter -- YES, out of the race; pqn: Enter -- NO,
  #  the pause menu again, RESUME (Esc) -- her race on to its finish)
  RACE_HOLD_ANN="band:1500:41,+120:81,+30:81,+30:81,+30:81,+40:29,+90:82,+30:29" race pqy ""
  L=$OUT/pqy_ann/native_play.log
  ok $L "the pause menu's QUIT: out of the race" "ann (QUIT, YES): out of the race as our leave"
  after $L "the pause menu's QUIT: out of the race" 'online guard: mark hub' "ann (QUIT, YES): her own hub after it"
  awk '/the pause menu.s QUIT: out of the race/ { k = 1 } k && /REMATCH:/ { r = 1 } END { if (!k) print "  FAIL ann (QUIT, YES): the case did not run"; else print (r ? "  FAIL" : "  ok  ") " ann (QUIT, YES): no rematch after it" }' $L
  none $L "the pause menu.s QUIT: out of the race" 'the safety net' "ann (QUIT, YES): no safety net"
  # (2026-12-24: her QUIT tells the host at once -- her goodbye; before, he had her gone only after 10 s of silence)
  ok $OUT/pqy_ben/native_play.log 'gone (its goodbye)' "ben (Ann's QUIT): Ann gone by her goodbye"
  quit_to_gone $OUT/pqy_ann/native_play.log $OUT/pqy_ben/native_play.log "ben (Ann's QUIT)"
  none $OUT/pqy_ben/native_play.log 'the ROOM screen up' 'gone .nothing from it for 10 s' "ben (Ann's QUIT): never by 10 s of silence"
  ok $OUT/pqy_ben/native_play.log 'RESULTS standings: .* Ann left' "ben (Ann's QUIT): RESULTS says Ann left"
  if pz_case pqn; then
    RACE_HOLD_ANN="band:1500:41,+120:81,+30:81,+30:81,+30:81,+40:29,+90:29,+60:41" race pqn ""
    L=$OUT/pqn_ann/native_play.log
    none $L 'a message box at 01E898E8' "the pause menu.s QUIT: out of the race" "ann (QUIT, NO): stayed in the race"
    after $L 'a message box at 01E898E8' 'records: this race' "ann (QUIT, NO, RESUME): her race finished"
  fi
  fi
  # (the band's Leave, then Esc and QUIT TO LOBBY straight after, both answers tried: one leave, her own hub)
  if pz_case pbq; then
  RACE_HOLD_ANN="band:120:41,+20:41,+40:81,+20:81,+20:81,+20:81,+20:29,+90:82,+30:29" race pbq ""
  L=$OUT/pbq_ann/native_play.log
  n=$(grep -ac ': out of the race, to this player.s own lobby' $L); [ "$n" = 1 ] && echo "  ok   ann (Leave, then QUIT): one leave" || echo "  FAIL ann (Leave, then QUIT): $n leaves"
  after $L ": out of the race, to this player's own lobby" 'online guard: mark hub' "ann (Leave, then QUIT): her own hub after it"
  none $L ': out of the race, to this player.s own lobby' 'the safety net' "ann (Leave, then QUIT): no safety net"
  fi
  # (AUDIO and CONTROLLERS and back, then RETIRE, one down, and its own question answered by a fixed step: her car out
  #  of the race [C func_003230A0 case 9: SetFinished(retired)], never hung, Ben not kept waiting for her)
  if pz_case pr; then
  RACE_HOLD_ANN="band:1500:41,+120:81,+30:81,+40:29,+120:41,+60:81,+40:29,+120:41,+60:82,+30:82,+40:29,+90:82,+30:29" race pr ""
  L=$OUT/pr_ann/native_play.log
  none $L 'pause menu up' 'the safety net' "ann (RETIRE): no safety net"
  grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   ann (RETIRE): ran to its end" || echo "  FAIL ann (RETIRE): no clean end"
  after $L 'pause menu up' 'RESULTS up' "ann (RETIRE): her RESULTS after it"
  ok $OUT/pr_ben/native_play.log 'RESULTS closed' "ben (Ann retired): his RESULTS not held for her"
  fi
fi

if want cd; then
  echo "== cd. the host's question on RESULTS while Ann still drives (she does not): NO; YES and its 20 s countdown to the end; YES, Cancel, YES again"
  # (2026-12-23) the game's own question 313 asked as ours; its YES starts the countdown [C func_003C1090 -> state 3,
  # func_003C0D90], at its end everyone's race ends and all go on to the rematch; Cross in it cancels it (state 0).
  # Ben's RESULTS shows the game's own countdown line and its key reads Cancel
  cd_ben() {   # cd_ben <tag> <what>: Ben's page went through the states asked, no crash
    local LB=$OUT/$1_ben/native_play.log
    n=$(cat $OUT/$1_*/native_play.log | grep -ac 'crash: signal'); [ "$n" = 0 ] && echo "  ok   $1: no crash" || echo "  FAIL $1: $n crash(es)"
    for st in "${@:3}"; do ok $LB "RESULTS: the results page.s state $st" "ben ($2): the page's state $st"; done
    ok $LB "the game's question 313 (type 7): asked as ours" "ben ($2): the question asked (ours)"
    ok $LB 'the player answered \(YES\|NO\)' "ben ($2): the question answered"
  }
  RACE_AI_ANN=0 RACE_VBLANKS=40000 RACE_HOLD_BEN="results:300:29,ask:60:81,+30:29" race cd_no ""
  cd_ben cd_no "NO" "0 -> 2" "2 -> 0"
  ok $OUT/cd_no_ben/native_play.log 'the player answered NO' "ben (NO): answered NO"
  none $OUT/cd_no_ben/native_play.log 'the player answered NO' 'state 2 -> 3' "ben (NO): no countdown"
  RACE_AI_ANN=0 RACE_VBLANKS=45000 RACE_HOLD_BEN="results:300:29,ask:60:29" race cd_run ""
  cd_ben cd_run "YES, the countdown run out" "0 -> 2" "2 -> 3"
  ok $OUT/cd_run_ann/native_play.log 'ONLINE at once (after a race)' "ann (YES): her race ended by the countdown, her after-race path"
  ok $OUT/cd_run_ben/native_play.log 'REMATCH: the same game made again' "ben (YES): the rematch"
  ok $OUT/cd_run_ann/native_play.log 'REMATCH: car select led out' "ann (YES): in his rematch"
  RACE_AI_ANN=0 RACE_VBLANKS=50000 RACE_HOLD_BEN="results:300:29,ask:60:29,+600:29,+600:29,ask:60:29" race cd_cancel ""
  cd_ben cd_cancel "YES, Cancel, YES" "2 -> 3" "3 -> 0"
  n=$(grep -ac 'state 2 -> 3' $OUT/cd_cancel_ben/native_play.log); [ "$n" -ge 2 ] && echo "  ok   ben (Cancel): the countdown started again after it ($n)" || echo "  FAIL ben (Cancel): the countdown started $n time(s)"
  ok $OUT/cd_cancel_ann/native_play.log 'ONLINE at once (after a race)' "ann (Cancel, YES): her race ended by the second countdown"
  joiner_no_remake $OUT/cd_cancel_ann/native_play.log ann
  # (Ann's copy ended while Ben's question is open: his YES still does what it says, no crash, his RESULTS goes)
  ( RACE_AI_ANN=0 RACE_VBLANKS=40000 RACE_HOLD_BEN="results:300:29,ask:600:29" race cd_left "" ) & PR=$!
  ( L="$OUT/cd_left_ben/native_play.log"
    for i in $(seq 1 4800); do [ -f "$L" ] && grep -qa "the game's question 313 (type 7): asked as ours" "$L" && break; sleep 0.25; done
    sleep 3
    for pid in $(pgrep -f "offscreen-live $OUT/cd_left_ann/shots" 2>/dev/null); do
      ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/cd_left_ann/killed" && echo "  (Ann's native_play $pid killed with Ben's question open)"
    done ) & PK=$!
  wait $PR; wait $PK 2>/dev/null
  L=$OUT/cd_left_ben/native_play.log
  n=$(grep -ac 'crash: signal' $L); [ "$n" = 0 ] && echo "  ok   ben (his question open, Ann gone): no crash" || echo "  FAIL ben (his question open, Ann gone): a crash"
  # (with Ann gone nobody is left to wait for: his page goes on by itself [func_003C1090: everyone done -> go on], the
  #  question with it -- as the original; a YES pressed later finds nothing to answer)
  ok $L 'the popup.s page gone' "ben (his question open, Ann gone): the question closed with the page"
  ok $L 'RESULTS closed' "ben (his question open, Ann gone): his RESULTS gone"
  none $L "the game's question 313" 'the safety net' "ben (his question open, Ann gone): no safety net"
fi

if want hg; then
  echo "== hg. the host's program ends (or the host leaves ONLINE) during the joiner's after-race path: she lands on her hub with a message, never a game of her own"
  # (2026-12-23) Ben presses To the room at his RESULTS +40 s (Ann has finished): her RESULTS closes; Ben's process is
  # killed as hers closes, 2.5 s later, and as her after-race path reaches the lobby's room menu (the awards' end); and
  # once Ben, with no rematch, goes from his hub back to the main menu
  kill_when() {   # kill_when <watched tag> <pattern> <tag to kill> [<seconds after>]
    ( L="$OUT/$1/native_play.log"
      for i in $(seq 1 4800); do [ -f "$L" ] && grep -qa "$2" "$L" && break; sleep 0.25; done
      [ -n "${4:-}" ] && sleep "$4"
      for pid in $(pgrep -f "offscreen-live $OUT/$3/shots" 2>/dev/null); do
        ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/$3/killed" && echo "  (the host's native_play $pid killed: $3)"
      done ) &
    PK=$!
  }
  hg_ann() {   # hg_ann <tag> <what>
    local L=$OUT/$1_ann/native_play.log
    grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   ann ($2): ran to its end (no crash)" || echo "  FAIL ann ($2): no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-120))"
    hub_after $L "$HOST_LOST" "ann ($2): on her own hub (the host gone)"
    grep -qa 'a message: ' $L && echo "  ok   ann ($2): a message over her hub ($(grep -a 'a message: ' $L | tail -1 | sed 's/.*a message: //' | cut -c1-60))" || echo "  FAIL ann ($2): no message"
    none $L 'the ROOM screen up' 'ONLINE at once: given up' "ann ($2): no transit given up"
    joiner_no_remake $L "ann ($2)"
    results_kept $L "ann ($2)"
  }
  for c in close later menu; do
    ( RACE_HOLD_BEN="results:2400:29" RACE_VBLANKS=${RACE_VBLANKS:-50000} race hg_$c "" ) & PR=$!
    case $c in
      close) kill_when hg_${c}_ann 'RESULTS closed' hg_${c}_ben ;;
      later) kill_when hg_${c}_ann 'RESULTS closed' hg_${c}_ben 2.5 ;;
      menu) kill_when hg_${c}_ann 'after a race: the awards' hg_${c}_ben ;;
    esac
    wait $PR; wait $PK 2>/dev/null
    hg_ann hg_$c "the host's program ended: $c"
  done
  # (Ben's Leave on RESULTS while Ann still drives, then from his hub a new game and his invite to her: she finishes her
  #  race, the hub with his words, then his invite -- kept for its 2 minutes behind the message -- and his ROOM)
  RACE_HOLD_BEN="results:60:41,hub:600:29,friends:150:29,ask:200:29,car-select:300:29" RACE_VBLANKS=${RACE_VBLANKS:-50000} race hg_inv "" "message:120:29,car-select:60:29"
  L=$OUT/hg_inv_ann/native_play.log
  ok $OUT/hg_inv_ben/native_play.log 'RESULTS: Leave (back to the hub' "ben: Leave on RESULTS"
  n=$(grep -ac 'an invite sent to' $OUT/hg_inv_ben/native_play.log); [ "$n" -ge 2 ] && echo "  ok   ben: his invite from the hub sent" || echo "  FAIL ben: no invite from the hub ($n)"
  ok $L 'records: this race' "ann (his invite after his Leave): finished her race"
  ok $L 'a message: ".*left, so the game ended' "ann (his invite after his Leave): his words over her hub"
  joiner_no_remake $L "ann (his invite after his Leave)"
  awk '/a message: ".*left, so the game ended/ { m = 1 } m && (/a message \(a question\): .*Ben/ || /an invite from Ben.*: joined \(checks\)/) { q = 1 }
       END { print (q ? "  ok   " : "  FAIL ") "ann (his invite after his Leave): his invite after the words" }' $L
  n=$(grep -ac 'the ROOM screen up' $L); [ "$n" -ge 2 ] && echo "  ok   ann (his invite after his Leave): in his new ROOM" || echo "  FAIL ann (his invite after his Leave): not in his new ROOM ($n ROOM(s))"
  # (Ben's program killed 5 s into his countdown, Ann not driving: her race ends when its time is up)
  ( RACE_AI_ANN=0 RACE_HOLD_BEN="results:300:29,ask:60:29" RACE_VBLANKS=${RACE_VBLANKS:-50000} race hg_cd "" ) & PR=$!
  kill_when hg_cd_ben 'the results page.s state 2 -> 3' hg_cd_ben 5
  wait $PR; wait $PK 2>/dev/null
  hg_ann hg_cd "the host's program ended in his countdown"
  ok $OUT/hg_cd_ann/native_play.log 'the host.s countdown: its time up' "ann (killed in the countdown): out when its time was up"
  RACE_HOLD_BEN="results:2400:29,hub:60:41" RACE_VBLANKS=${RACE_VBLANKS:-50000} race hg_mm "B3NATIVE_ONLINE_TEST_NO_REMATCH=1"
  ok $OUT/hg_mm_ben/native_play.log 'online guard: mark main-menu\|the main menu' "ben: back to the main menu"
  hg_ann hg_mm "the host left ONLINE"
fi

if want hg3; then
  echo "== hg3. three players, the host's program killed mid-race: Ann and Max finish, each on the hub with the host's words, no game of their own; then Ann makes a game from her hub and Max finds and joins it"
  # (2026-12-23: a joiner by the link never makes the game again, whoever hosts the race at its end -- the lobbies are the
  #  host's, a joiner's search goes there; nothing of Ben's gone lobby may stop the next game)
  kill_when() {
    ( L="$OUT/$1/native_play.log"
      for i in $(seq 1 4800); do [ -f "$L" ] && grep -qa "$2" "$L" && break; sleep 0.25; done
      [ -n "${4:-}" ] && sleep "$4"
      for pid in $(pgrep -f "offscreen-live $OUT/$3/shots" 2>/dev/null); do
        ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/$3/killed" && echo "  (the host's native_play $pid killed: $3)"
      done ) &
    PK=$!
  }
  MX3="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM"
  JOIN="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  # (after the race: OK on the host's words, then her hub opens on the row last chosen, FIND GAMES: two up to QUICK MATCH)
  copy hg3_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/hg3-ben-room:$JOIN,message:120:29,hub:300:82,+50:82,+100:29,ask:300:29,car-select:300:29" "" ${HG3_VBLANKS:-60000} &
  P1=$!; on_hub hg3_ann; sig hg3_ann 'the ROOM screen up' hg3-ann-room; sig hg3_ann 'the ROOM screen up' hg3-ann-room2 2
  copy hg3_max "$MX3 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/hg3-ann-room:$JOIN,message:120:29,file=$SIGW/hg3-ann-room2:120:29,games:300:21,+300:29,car-select:60:29" "" ${HG3_VBLANKS:-60000} &   # (the second: his hub on FIND GAMES, the row last chosen)
  P3=$!; on_hub hg3_max; sig hg3_max 'the ROOM screen up' hg3-max-room
  copy hg3_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/hg3-max-room:300:44,ask:300:29" "" ${HG3_VBLANKS:-60000} &
  P2=$!; sig hg3_ben 'the ROOM screen up' hg3-ben-room
  kill_when hg3_ben 'the race.s start: [0-9.]* s from now' hg3_ben 15
  wait $P1 $P2 $P3; wait $PK 2>/dev/null; sig_end
  one_host hg3_ann hg3_max   # (the race went on without its host: one host of theirs after)
  for w in ann max; do
    L=$OUT/hg3_$w/native_play.log
    grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   $w: ran to its end (no crash)" || echo "  FAIL $w: no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-120))"
    ok $L 'records: this race' "$w: finished the race without its host"
    hub_after $L "$HOST_LOST" "$w: on the own hub (the host gone)" 30000   # (each finishes the race first: a race's length)
    # (the host's program killed: no word of its own -- its silence says the lost connection; "left" only on its own word)
    ok $L 'a message: "This computer lost the connection to Ben.s game' "$w: the lost connection's words over the hub (the host killed, no goodbye)"
    none $L 'records: this race' 'a message: "Ben left, so the game ended' "$w: never \"Ben left\" (the host said nothing; Ann's own game's end later says hers)"
    none $L 'the ROOM screen up' 'ONLINE at once: given up' "$w: no transit given up"
    quiet_hub $L 'records: this race' "$w (the host gone mid-race)"
    joiner_no_remake $L $w
  done
  n=$(grep -ac 'the ROOM screen up' $OUT/hg3_ann/native_play.log); [ "$n" -ge 2 ] && echo "  ok   ann: her own new game's ROOM after it" || echo "  FAIL ann: no new game of hers ($n ROOM(s))"
  n=$(grep -ac 'the ROOM screen up' $OUT/hg3_max/native_play.log); [ "$n" -ge 2 ] && echo "  ok   max: in Ann's new game" || echo "  FAIL max: not in Ann's new game ($n ROOM(s))"
fi
# (menus: hg3 with RESULTS kept, and with a pause after the host is gone)
if want hg3k; then
  echo "== hg3k (hg3 + RESULTS kept). three players, the host's program killed mid-race: Ann and Max finish, each on the hub with the host's words, no game of their own; then Ann makes a game from her hub and Max finds and joins it"
  # (2026-12-23: a joiner by the link never makes the game again, whoever hosts the race at its end -- the lobbies are the
  #  host's, a joiner's search goes there; nothing of Ben's gone lobby may stop the next game)
  kill_when() {
    ( L="$OUT/$1/native_play.log"
      for i in $(seq 1 4800); do [ -f "$L" ] && grep -qa "$2" "$L" && break; sleep 0.25; done
      [ -n "${4:-}" ] && sleep "$4"
      for pid in $(pgrep -f "offscreen-live $OUT/$3/shots" 2>/dev/null); do
        ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/$3/killed" && echo "  (the host's native_play $pid killed: $3)"
      done ) &
    PK=$!
  }
  MX3="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM"
  JOIN="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  # (after the race: OK on the host's words, then her hub opens on the row last chosen, FIND GAMES: two up to QUICK MATCH)
  copy hg3_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/hg3-ben-room:$JOIN,message:120:29,hub:300:82,+50:82,+100:29,ask:300:29,car-select:300:29" "" ${HG3_VBLANKS:-60000} &
  P1=$!; on_hub hg3_ann; sig hg3_ann 'the ROOM screen up' hg3-ann-room; sig hg3_ann 'the ROOM screen up' hg3-ann-room2 2
  copy hg3_max "$MX3 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/hg3-ann-room:$JOIN,message:120:29,file=$SIGW/hg3-ann-room2:120:29,games:300:21,+300:29,car-select:60:29" "" ${HG3_VBLANKS:-60000} &   # (the second: his hub on FIND GAMES, the row last chosen)
  P3=$!; on_hub hg3_max; sig hg3_max 'the ROOM screen up' hg3-max-room
  copy hg3_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/hg3-max-room:300:44,ask:300:29" "" ${HG3_VBLANKS:-60000} &
  P2=$!; sig hg3_ben 'the ROOM screen up' hg3-ben-room
  kill_when hg3_ben 'the race.s start: [0-9.]* s from now' hg3_ben 15
  wait $P1 $P2 $P3; wait $PK 2>/dev/null; sig_end
  one_host hg3_ann hg3_max   # (the race went on without its host: one host of theirs after)
  for w in ann max; do
    L=$OUT/hg3_$w/native_play.log
    grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   $w: ran to its end (no crash)" || echo "  FAIL $w: no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-120))"
    ok $L 'records: this race' "$w: finished the race without its host"
    res_held $L "$w"
    hub_after $L "$HOST_LOST" "$w: on the own hub (the host gone)" 30000   # (each finishes the race first: a race's length)
    ok $L 'a message: "This computer lost the connection to Ben' "$w: the lost connection's words over the hub (no goodbye came)"
    n=$(grep -ac 'a message: "This computer lost the connection to Ben' $L); o=$(grep -ac 'a message closed by the port' $L); echo "  note $w: the lost connection's message logged $n time(s), $o closed by the port at once"
    none $L 'the ROOM screen up' 'ONLINE at once: given up' "$w: no transit given up"
    quiet_hub $L 'records: this race' "$w (the host gone mid-race)"
    joiner_no_remake $L $w
  done
  n=$(grep -ac 'the ROOM screen up' $OUT/hg3_ann/native_play.log); [ "$n" -ge 2 ] && echo "  ok   ann: her own new game's ROOM after it" || echo "  FAIL ann: no new game of hers ($n ROOM(s))"
  n=$(grep -ac 'the ROOM screen up' $OUT/hg3_max/native_play.log); [ "$n" -ge 2 ] && echo "  ok   max: in Ann's new game" || echo "  FAIL max: not in Ann's new game ($n ROOM(s))"
fi

if want hg3p; then
  echo "== hg3p (hg3, Ann pauses after the host is gone). three players, the host's program killed mid-race: Ann and Max finish, each on the hub with the host's words, no game of their own; then Ann makes a game from her hub and Max finds and joins it"
  # (2026-12-23: a joiner by the link never makes the game again, whoever hosts the race at its end -- the lobbies are the
  #  host's, a joiner's search goes there; nothing of Ben's gone lobby may stop the next game)
  kill_when() {
    ( L="$OUT/$1/native_play.log"
      for i in $(seq 1 4800); do [ -f "$L" ] && grep -qa "$2" "$L" && break; sleep 0.25; done
      [ -n "${4:-}" ] && sleep "$4"
      for pid in $(pgrep -f "offscreen-live $OUT/$3/shots" 2>/dev/null); do
        ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/$3/killed" && echo "  (the host's native_play $pid killed: $3)"
      done ) &
    PK=$!
  }
  MX3="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM"
  JOIN="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  # (after the race: OK on the host's words, then her hub opens on the row last chosen, FIND GAMES: two up to QUICK MATCH)
  copy hg3p_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/hg3p-ben-room:$JOIN,file=$OUT/hg3p_ben/killed:600:41,+120:41,message:120:29,hub:300:82,+50:82,+100:29,ask:300:29,car-select:300:29" "" ${HG3_VBLANKS:-60000} &
  P1=$!; on_hub hg3p_ann; sig hg3p_ann 'the ROOM screen up' hg3p-ann-room; sig hg3p_ann 'the ROOM screen up' hg3p-ann-room2 2
  copy hg3p_max "$MX3 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/hg3p-ann-room:$JOIN,message:120:29,file=$SIGW/hg3p-ann-room2:120:29,games:300:21,+300:29,car-select:60:29" "" ${HG3_VBLANKS:-60000} &   # (the second: his hub on FIND GAMES, the row last chosen)
  P3=$!; on_hub hg3p_max; sig hg3p_max 'the ROOM screen up' hg3p-max-room
  copy hg3p_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/hg3p-max-room:300:44,ask:300:29" "" ${HG3_VBLANKS:-60000} &
  P2=$!; sig hg3p_ben 'the ROOM screen up' hg3p-ben-room
  kill_when hg3p_ben 'the race.s start: [0-9.]* s from now' hg3p_ben 15
  wait $P1 $P2 $P3; wait $PK 2>/dev/null; sig_end
  one_host hg3p_ann hg3p_max   # (the race went on without its host: one host of theirs after)
  for w in ann max; do
    L=$OUT/hg3p_$w/native_play.log
    grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   $w: ran to its end (no crash)" || echo "  FAIL $w: no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-120))"
    ok $L 'records: this race' "$w: finished the race without its host"
    res_held $L "$w"
    [ $w = ann ] && none $L 'key 41 down' 'leave mid-load: out of the race' "ann: her pause did not take her out of the race"
    hub_after $L "$HOST_LOST" "$w: on the own hub (the host gone)" 30000   # (each finishes the race first: a race's length)
    ok $L 'a message: "This computer lost the connection to Ben' "$w: the lost connection's words over the hub (the host killed, no goodbye)"
    none $L 'the ROOM screen up' 'ONLINE at once: given up' "$w: no transit given up"
    quiet_hub $L 'records: this race' "$w (the host gone mid-race)"
    joiner_no_remake $L $w
  done
  n=$(grep -ac 'the ROOM screen up' $OUT/hg3p_ann/native_play.log); [ "$n" -ge 2 ] && echo "  ok   ann: her own new game's ROOM after it" || echo "  FAIL ann: no new game of hers ($n ROOM(s))"
  n=$(grep -ac 'the ROOM screen up' $OUT/hg3p_max/native_play.log); [ "$n" -ge 2 ] && echo "  ok   max: in Ann's new game" || echo "  FAIL max: not in Ann's new game ($n ROOM(s))"
fi

if want pt; then
  echo "== pt. the host's port held by another program: his link on the next block, the invite, the join and the race as usual"
  # (2026-12-23: a host's port taken left its link closed for good, the hub as if all were well, nothing said)
  # (PT_HOLD=1: the port after it held instead -- the host's game socket's, the block's second)
  HP=$((PB + ${PT_HOLD:-0}))
  if hold_port $HP 3600 "pt (the host's port held)"; then
    race ptr ""
    # (found through the LAN instead: Ben's QUICK MATCH makes a game, Ann's FIND GAMES / NEARBY finds it -- the beacon on
    #  its own fixed port, its answer from the moved link)
    copy ptl_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/ptl-ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29" "" 45000 &
    P1=$!; on_hub ptl_ann; sig ptl_ann 'the ROOM screen up' ptl-ann-room
    copy ptl_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/ptl-ann-room:300:44,ask:300:29" "" 45000 &
    P2=$!; sig ptl_ben 'the ROOM screen up' ptl-ben-room
    wait $P1 $P2; sig_end
    kill $HOLD 2>/dev/null; wait $HOLD 2>/dev/null
    ok $OUT/ptl_ben/native_play.log "link: port $PB or $((PB + 1)) taken (another program): port" "ben (LAN): port $HP taken, the next block used"
    ok $OUT/ptl_ann/native_play.log 'records: this race' "ann (LAN): found his game on the LAN, joined and raced"
    LB=$OUT/ptr_ben/native_play.log
    ok $LB "link: port $PB or $((PB + 1)) taken (another program): port" "ben: port $HP taken, the next block used"
    none $LB 'the ONLINE page' 'link: FAILED to open' "ben: his link opened"
    ok $OUT/ptr_ann/native_play.log 'records: this race' "ann: joined and raced"
    ok $LB 'records: this race' "ben: raced"
  fi
fi

if want ik; then
  echo "== ik. an invite taken after its host has gone: Ann in CREATE GAME as Ben's invite comes, Ben's program killed, then Ann back on her hub (the invite taken) -- her own hub with the host's words, no join of the gone game afterwards, nothing held"
  # (2026-12-24, masker line A results-stay s2: an invite waiting while she was in CREATE GAME, its host out of ONLINE by
  #  the time she backed out: the sign-in to him failed (the game's DISCONNECTED), and the invite's FIND GAMES still
  #  pending led out in her own lobby after the message -- its list asked for the gone game, the player held on the hidden
  #  list until the safety net, 23 s)
  copy ik_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=hub:600:81,+300:29,file=$SIGW/ik-gone:60:41,message:200:29" "" 32000 &   # (the host's words closed by her press: what the pending join waited for)
  P1=$!; on_hub ik_ann; sig ik_ann 'CREATE GAME: our popup over the ONLINE page' ik-create
  waitsig ik-create
  copy ik_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA PACE_FROM=19000 B3NATIVE_KEYS_ON=$INV_KEYS" "" 30000 &
  P2=$!
  ( L="$OUT/ik_ann/native_play.log"
    for i in $(seq 1 4800); do grep -qa 'an invite from Ben' "$L" 2>/dev/null && break; sleep 0.25; done
    sleep 2
    for pid in $(pgrep -f "offscreen-live $OUT/ik_ben/shots" 2>/dev/null); do
      ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/ik_ben/killed" && echo "  (the host's native_play $pid killed with his invite waiting)"
    done
    sleep 3; : > "$SIGD/ik-gone" ) &
  PK=$!
  wait $P1 $P2; wait $PK 2>/dev/null; sig_end
  L=$OUT/ik_ann/native_play.log
  ok $L 'an invite taken: joining' "ann: the invite taken (after its host had gone)"
  # (the case: the sign-in to the gone host failing -- the game's own DISCONNECTED (2868), said as "the host has left:
  #  its game and lobby are gone")
  grep -aq 'the host has left: its game and lobby are gone' $L && echo "  ok   ann: the sign-in to the gone host failed (the game's DISCONNECTED)" \
    || echo "  FAIL ann: the case did not run (the host's loss came another way: $(grep -a 'the host has left' $L | head -1 | sed 's/.*the host has left/the host has left/' | cut -c1-70))"
  hub_after $L "$HOST_LOST" "ann: on her own hub after the host went"
  ok $L 'a message: ' "ann: the host's words over her hub"
  ok $L 'a message closed' "ann: she closed them"
  none $L 'the host has left' 'the game list asked for at once' "ann: no join of the gone game afterwards"
  none $L 'the host has left' 'the safety net: a transit given up' "ann: nothing held (no safety net)"
  # (the join's own transit ended with it: else no HUB of ours for its 30 s, every key dead -- mash-hub-noleave)
  none $L 'the host has left' 'ONLINE at once: given up' "ann: the join's transit ended with it (none given up later)"
fi

if want fr; then
  echo "== fr. FRIENDS, REMOVE on a friend, No, Back: the HUB screen again (no list of the ONLINE page left behind under FRIENDS)"
  # (2026-12-24, masker line A mash-roomhost s2: No to "Remove Ann from your friends?" asked from FRIENDS (screen) set the
  #  ONLINE page's own friends list under it; FRIENDS opened again, and once closed the HUB screen never came back -- the
  #  player on the hidden ONLINE page, every key dead, 6.5 minutes)
  copy fr_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA PACE_FROM=19000 B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+50:81,+100:29,friends:150:25,ask:150:41,friends:150:6" "" 23000   # (a group counts its event from when it is armed: the reopening is its first)
  L=$OUT/fr_ben/native_play.log
  ok $L 'a message (a question): "Remove ' "ben: REMOVE asked"
  ok $L 'sound back (a message)' "ben: No (Back) to it"
  awk '/FRIENDS \(screen\) closed/ { n++; if (n == 2) { c = 1; next } } c && !h && /online guard: mark hub/ { h = 1 }
       END { print (c ? (h ? "  ok   " : "  FAIL ") : "  FAIL ") "ben: the HUB screen again after FRIENDS closed" (c ? "" : " (the case did not run: FRIENDS not closed twice)") }' $L
  none $L 'sound back .a message.' 'held 600 VBlanks with no screen of ours' "ben: never held without a screen of ours"
  none $L 'sound back .a message.' 'the safety net' "ben: no safety net needed"
fi

if want gs2; then
  echo "== gs2. GAME SETTINGS and back twice in the ROOM: the room's code line said once in each copy's chat"
  # (2026-12-23: each new preparing of the waiting room wrote "Code: ..." into everyone's chat once more)
  # (GS_VISITS=1: one visit -- the second crashes on a build without the ROOM's GAME SETTINGS fix)
  GS1="room-options:200:81,+50:81,+50:81,+50:81,+150:40,create:300:41"
  GS2="$INV_KEYS,file=$SIGW/gs2-ann-room:300:27,$GS1"
  [ "${GS_VISITS:-2}" = 1 ] || GS2="$GS2,room:300:27,$GS1"
  copy gs2_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=car-select:60:29" "" 30000 &
  P1=$!; on_hub gs2_ann; sig gs2_ann 'the ROOM screen up' gs2-ann-room
  copy gs2_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$GS2" "" 30000 &
  P2=$!; wait $P1 $P2; sig_end
  for w in ben ann; do
    n=$(grep -ac 'chat line.*Code: \|msg.*Code: \|: Code: ' $OUT/gs2_$w/native_play.log)
    echo "  note $w: $n code line(s) logged"
  done
  n=$(grep -ac 'the code in the waiting room' $OUT/gs2_ben/native_play.log); [ "$n" = 1 ] && echo "  ok   ben: the code said once" || echo "  FAIL ben: the code said $n times"
fi

if want full; then
  echo "== full. a join the lobby refuses: Ben's game of two seats, Ann in it, then Max's join -- the game's words over his own hub at once, then his own game"
  # (2026-12-23: the game list page's refusal box [C func_0032A930] was shown on the hidden list under our display:
  #  nothing seen, the join ended only by the transit's limit)
  MXF="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM"
  JN="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  # (first, without the switch: a full game listed as [FULL], its Enter leaves the list up, no join, no sound)
  copy fullx_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/fullx-ben-room:$JN" "" 30000 &
  P1=$!; on_hub fullx_ann; sig fullx_ann 'the ROOM screen up' fullx-ann-room
  # (his join's keys without its car select: the full game's Enter begins no join, so a car select never comes)
  copy fullx_max "$MXF PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/fullx-ann-room:${JN%,car-select:60:29}" "" 30000 &
  P3=$!; on_hub fullx_max
  copy fullx_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_PLAYERS=2 B3NATIVE_KEYS_ON=$QM_CREATE" "" 30000 &
  P2=$!; sig fullx_ben 'the ROOM screen up' fullx-ben-room
  wait $P1 $P2 $P3; sig_end
  L=$OUT/fullx_max/native_play.log
  ok $L 'FIND GAMES (screen): 1 games' "max (no switch): the full game listed"
  after $L 'FIND GAMES (screen): 1 games' "sound none (FIND GAMES (screen): a game that can't be joined)" "max (no switch): its Enter: no sound"
  none $L 'FIND GAMES .screen.: 1 games' 'FIND GAMES .screen.: joining|<- gjoi|the join refused' "max (no switch): no join began"
  copy full_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/full-ben-room:$JN" "" 30000 &
  P1=$!; on_hub full_ann; sig full_ann 'the ROOM screen up' full-ann-room
  # (Max: after the refusal OK on the words, then CREATE GAME from the row last chosen, FIND GAMES: one up -- his own
  #  game; not QUICK MATCH, which finds Ben's game again: the switch still answers it as open)
  # (his join's keys without its car select -- a refused join never comes to it, and the keys after it waited for it)
  copy full_max "$MXF PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/full-ann-room:${JN%,car-select:60:29},message:120:29,hub:300:82,+100:29,create:550:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+100:29,car-select:480:29" "" 30000 &
  P3=$!; on_hub full_max
  # (with the switch: a full game listed as open, so the join reaches the lobby and its own refusal comes)
  copy full_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_PLAYERS=2 B3NATIVE_ONLINE_TEST_FULL_OPEN=1 B3NATIVE_KEYS_ON=$QM_CREATE" "" 30000 &
  P2=$!; sig full_ben 'the ROOM screen up' full-ben-room
  wait $P1 $P2 $P3; sig_end
  L=$OUT/full_max/native_play.log
  ok $OUT/full_ann/native_play.log 'the ROOM screen up' "ann: in Ben's game (its second seat)"
  ok $L 'the join refused by the lobby' "max: his join refused by the lobby"
  grep -a 'the join refused by the lobby' $L | head -1 | sed 's/.*the join refused by the lobby/  note max: the words/' | cut -c1-140
  after $L 'the join refused by the lobby' 'the join ended (refused by the lobby)' "max: the join ended at once"
  after $L 'the join refused by the lobby' 'online guard: mark hub' "max: on his own hub after it"
  after $L 'the join refused by the lobby' 'a message: ' "max: the game's words over his hub"
  awk '/the join refused by the lobby/ && !a { match($0, /VBlank [0-9]+/); a = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       a && !m && /a message: / { match($0, /VBlank [0-9]+/); m = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       END { if (!a) print "  FAIL max: the case did not run (no refusal)"; else print ((m && m - a <= 300) ? "  ok   " : "  FAIL ") "max: the words " (m ? m - a " VBlanks after the refusal (300 at most)" : "never shown") }' $L
  none $L 'the join refused by the lobby' 'the safety net' "max: no safety net"
  none $L 'the join refused by the lobby' 'ONLINE at once: given up' "max: no transit given up"
  after $L 'the join refused by the lobby' 'the ROOM screen up' "max: his own game made after it (CREATE works)"
  quiet_hub $L 'the join refused by the lobby' "max (his join refused)"
fi

if want seats2; then
  echo "== seats2. Team Crush and Double Impact are two-player games (the original's own rule): CREATE GAME by keys (no test mode) -- Team Crush made, Ann in it, Max's join refused as full, the race started by two; GAME SETTINGS: Double Impact saved with two in the room; Race saved -- the seats back, Max gets in"
  # (twoplayer, 2026-12-25: our PLAYERS row never reached the game's own count, so its options page locked Team Crush and
  #  Double Impact for every game -- refused at CREATE; the checks made them by B3NATIVE_ONLINE_TEST_MODE, which skips the
  #  lock. Here a player's own keys: CREATE GAME, MODE two to the right (Team Crush), down to CREATE (four rows, WHO CAN
  #  JOIN, PLAYERS), Enter, his car)
  S2M="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM"
  S2J="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  S2C="hub:600:81,+300:29,create:300:79,+90:79,+90:81,+90:81,+90:81,+90:81,+90:81,+90:81,+100:29,car-select:300:29"
  # (the round: Cross held from the band to the score page, both; Ben's Quit To Lobby on it; the rematch's ROOM)
  S2H="band:300:29:1,crash-score:30:29:0"
  # (GAME SETTINGS: X, the room's options, the fourth row; our popup: MODE one to the right (Double Impact), down to SAVE
  #  (four rows, WHO, PLAYERS), Enter -- then again: MODE three to the left (Race), down to SAVE (five rows, WHO, PLAYERS))
  S2D="room:600:27,room-options:200:81,+50:81,+50:81,+50:81,+150:40,create:300:79,+90:81,+90:81,+90:81,+90:81,+90:81,+90:81,+100:40"
  S2R="room:600:27,room-options:200:81,+50:81,+50:81,+50:81,+150:40,create:300:80,+90:80,+90:80,+90:81,+90:81,+90:81,+90:81,+90:81,+90:81,+90:81,+100:40"
  copy s2_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_TEST_AI_DRIVER=0 B3NATIVE_KEYS_ON=file=$SIGW/s2-ben-room:$S2J,$S2H" "" 75000 &
  P1=$!; on_hub s2_ann; sig s2_ann 'the ROOM screen up' s2-ann-room
  # (Max: his join while Ann is in -- the game listed full, its Enter no join -- then, the Race saved, back to his hub and in)
  copy s2_max "$S2M PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/s2-ann-room:${S2J%,car-select:60:29},file=$SIGW/s2-race:120:41,+150:29,games:300:21,+300:29,car-select:60:29" "" 75000 &
  P3=$!; on_hub s2_max; sig s2_max 'FIND GAMES (screen): 1 games' s2-max-tried
  copy s2_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_TEST_AI_DRIVER=0 B3NATIVE_SHOTS_ON=create:500,room:300/900/1300/1700/2100 B3NATIVE_KEYS_ON=$S2C,file=$SIGW/s2-max-tried:600:44,ask:300:29,$S2H,+570:42,$S2D,$S2R" "" 75000 &
  P2=$!; sig s2_ben 'the ROOM screen up' s2-ben-room; sig s2_ben 'GAME SETTINGS: saved (mode 0)' s2-race
  wait $P1 $P2 $P3; sig_end
  LB=$OUT/s2_ben/native_play.log LA=$OUT/s2_ann/native_play.log LM=$OUT/s2_max/native_play.log
  ok $LB 'CREATE GAME settings: mode 2 ' "ben: Team Crush made by CREATE GAME's own rows"
  ok $LB "the hosted game's seats\|MAXSIZE=2" "ben: two seats"
  ok $LA 'the ROOM screen up' "ann: in Ben's Team Crush"
  ok $LM 'FIND GAMES (screen): 1 games' "max: Ben's game listed"
  awk '/FIND GAMES \(screen\): 1 games/ && !a { a = 1; next } a && !e && /key 41 down/ { e = 1 }
       a && !e && /FIND GAMES \(screen\): joining|the join refused|the ROOM screen up/ { bad = $0 }
       END { if (!a) print "  FAIL max: the case did not run (Ben\x27s game never listed)"; else print (bad ? "  FAIL " : "  ok   ") "max: no join while it is a Team Crush of two" (bad ? " (" substr(bad, 1, 100) ")" : "") }' $LM
  ok $LB "the ROOM: Start (.*): the room's own START GAME" "ben: the race started by two"
  ok $LB 'Team Crush: its state 7' "ben: Team Crush raced to its score page"
  ok $LB 'GAME SETTINGS: saved (mode 3)' "ben: Double Impact saved with two in the room"
  ok $LB 'GAME SETTINGS: saved (mode 0)' "ben: Race saved"
  after $LB 'GAME SETTINGS: saved (mode 3)' "the hosted game's seats: 6 asked, now 6" "ben: the seats back to six (the Race saved)"
  after $LM 'FIND GAMES (screen): 1 games' 'the ROOM screen up' "max: in Ben's game once it is a Race"
  # (the seats as each ROOM shows them -- the host's own, and a joiner's from its host's game record: two in the Team
  #  Crush room, six again once the Race is saved)
  for w in ben ann; do
    L=$OUT/s2_$w/native_play.log
    ok $L "the ROOM's race: .*Team Crush.*; seats 2" "$w: the ROOM shows two seats for Team Crush"
    after $L "; seats 2" "; seats 6" "$w: six seats again after the Race"
  done
  for w in ben ann max; do grep -a "CREATE GAME settings\|GAME SETTINGS: saved\|seats\|refused" $OUT/s2_$w/native_play.log | head -8 | sed "s/^/  note $w: /" | cut -c1-170; done
fi

if want q3; then
  echo "== q3. three players, Ann's QUIT TO LOBBY mid-race: the host and Max have her gone at once (her goodbye), both race on"
  MXQ="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM"
  JQ="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  QUIT="band:1500:41,+120:81,+30:81,+30:81,+30:81,+40:29,+90:82,+30:29"   # (Esc, QUIT TO LOBBY, its YES: one up)
  copy q3_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/q3-ben-room:$JQ,$QUIT" "" 50000 &
  P1=$!; on_hub q3_ann; sig q3_ann 'the ROOM screen up' q3-ann-room
  copy q3_max "$MXQ B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/q3-ann-room:$JQ" "" 50000 &
  P3=$!; on_hub q3_max; sig q3_max 'the ROOM screen up' q3-max-room
  copy q3_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/q3-max-room:300:44,ask:300:29" "" 50000 &
  P2=$!; sig q3_ben 'the ROOM screen up' q3-ben-room
  wait $P1 $P2 $P3; sig_end
  LA=$OUT/q3_ann/native_play.log LB=$OUT/q3_ben/native_play.log LM=$OUT/q3_max/native_play.log
  ok $LA "the pause menu's QUIT: out of the race" "ann: QUIT TO LOBBY mid-race"
  ok $LA 'goodbye said to 1 host' "ann: her goodbye said"
  ok $LB 'gone (its goodbye)' "ben: Ann gone by her goodbye"
  quit_to_gone $LA $LB "ben"
  none $LB 'the ROOM screen up' 'gone .nothing from it for 10 s' "ben: nobody gone by 10 s of silence"
  ok $LM 'link: table: player [0-9] gone' "max: Ann gone from his table (the host's word)"
  for w in ben max; do ok $OUT/q3_$w/native_play.log 'records: this race' "$w: raced on to the finish"; done
  ok $LB 'RESULTS standings: .* Ann left' "ben: RESULTS says Ann left"
fi

if want hq3; then
  echo "== hq3. three players, the host's QUIT TO LOBBY mid-race: Ann and Max race on, the host's words on their hubs, nobody in his new lobby; then his new game, Ann in it by his invite"
  # (2026-12-24: a host's goodbye made its joiners say hello again at once -- its own lobby, open on the same port, took
  #  them back mid-race and cleared their "host gone")
  # (HQ3_DHT=1: the search on, on this run's own private DHT node -- the held invite's way back must not depend on it
  #  either way)
  HQD="B3NATIVE_ONLINE_DHT=0"; NODE=""
  if [ "${HQ3_DHT:-0}" = 1 ]; then dht_node "$OUT/dht_node_hq3.log"; HQD="B3NATIVE_ONLINE_DHT=1 B3NATIVE_ONLINE_DHT_BOOT=$LAN:$DHTP B3NATIVE_ONLINE_DHT_PRIVATE=1"; fi
  MXH="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM"
  JH="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  QUITB="band:1500:41,+120:81,+30:81,+30:81,+30:81,+40:29,+90:82,+30:29"   # (Esc, QUIT TO LOBBY, its YES: one up)
  copy hq3_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 $HQD B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=file=$SIGW/hq3-ben-room:$JH,message:120:29,car-select:300:29" "" 60000 &
  P1=$!; on_hub hq3_ann; sig hq3_ann 'the ROOM screen up' hq3-ann-room
  copy hq3_max "$MXH B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 $HQD B3NATIVE_KEYS_ON=file=$SIGW/hq3-ann-room:$JH,message:120:29" "" 60000 &
  P3=$!; on_hub hq3_max; sig hq3_max 'the ROOM screen up' hq3-max-room
  copy hq3_ben "$BEN $HQD B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/hq3-max-room:300:44,ask:300:29,$QUITB,message:120:29,$INV_KEYS" "" 60000 &   # (his invite while Ann still races: held, her card on her hub)
  P2=$!; sig hq3_ben 'the ROOM screen up' hq3-ben-room
  wait $P1 $P2 $P3; sig_end; [ -n "$NODE" ] && { kill $NODE 2>/dev/null; wait $NODE 2>/dev/null; }
  one_host hq3_ann hq3_max   # (the race went on without its host: one host of theirs after)
  LA=$OUT/hq3_ann/native_play.log LB=$OUT/hq3_ben/native_play.log LM=$OUT/hq3_max/native_play.log
  ok $LB "the pause menu's QUIT: out of the race" "ben: QUIT TO LOBBY mid-race"
  after $LB "the pause menu's QUIT: out of the race" 'goodbye said to 2 player(s)' "ben: his goodbye to both"
  for w in ann max; do
    L=$OUT/hq3_$w/native_play.log
    ok $L 'gone (its goodbye)' "$w: the host gone by his goodbye"
    ok $L 'the host left: no hello to it again on this link' "$w: no hello to him again"
    ok $L 'records: this race' "$w: raced on to the finish"
    after $L 'records: this race' 'left, so the game ended' "$w: the host's words over the hub"
  done
  # (nobody in his new lobby until his invite: no hello of Max's taken after the QUIT, Ann's first one after his invite)
  none $LB "the pause menu.s QUIT: out of the race" ":$PM is Max" "ben: Max not taken back"
  awk -v pa=":$PA is Ann" '/the pause menu.s QUIT: out of the race/ { q = 1; next } q && /an invite sent to/ { i = 1 } q && index($0, pa) { if (!i) b = 1; else t = 1 }
       END { if (!q) print "  FAIL ben: the case did not run (no QUIT)"; else { print (b ? "  FAIL" : "  ok  ") " ben: Ann not taken back before his invite"; print (t ? "  ok  " : "  FAIL") " ben: Ann taken by his invite" } }' $LB
  after $LB 'an invite sent to' '<- gjoi' "ben: Ann in his new game"
  # (his invite came while she still raced: held, not dropped -- asked again after her race, her card on her hub, joined)
  ok $LA 'held: this player races' "ann: his invite held while she raced"
  after $LA 'held: this player races' 'held through the race: its host asked again' "ann: after her race his game asked again"
  after $LA 'held through the race: its host asked again' 'an invite taken: joining' "ann: his card on her hub, joined"
  after $LA 'left, so the game ended' 'the ROOM screen up' "ann: in Ben's new room by his invite"
fi

if want dn; then
  echo "== dn. the rematch, its room's NAT rows dropped once (B3NATIVE_TEST_DROP_NAT in PKG_ENV: joiner / host) or not, Start ${DN_START:-600} VBlanks into the rematch room: both races driven on both copies"
  # (find M: the joiner stuck in the rematch room's mode 11 when its NAT rows went missing -- the rows now sent again)
  # (an early Start -- DN_START under 300 -- comes before Ann is back: the game refuses it, "players 1 (2 needed)", as it
  #  should; the host presses again 15 s later, as a player would)
  DNK="results:2400:29,file=$SIGW/dn-ann-room2:${DN_START:-600}:44,ask:300:29"
  RACE_HOLD_BEN="$DNK" RACE_VBLANKS=95000 race dn ""
  for w in ben ann; do
    L=$OUT/dn_$w/native_play.log
    n=$(grep -ac 'records: this race' $L); [ "$n" -ge 2 ] && echo "  ok   $w (dn): both races driven to the end" || echo "  FAIL $w (dn): $n race(s) driven to the end (2 wanted)"
    none $L 'the ROOM screen up' "NAT rows missing here" "$w (dn): no NAT rows missing"
    car_ids $L "$w (dn)"
  done
  if echo "${PKG_ENV:-}" | grep -q 'B3NATIVE_TEST_DROP_NAT='; then
    grep -qa 'TEST the NAT rows from player .* dropped' $OUT/dn_ben/native_play.log $OUT/dn_ann/native_play.log \
      && echo "  ok   dn: the NAT rows dropped ($(echo "$PKG_ENV" | grep -o 'B3NATIVE_TEST_DROP_NAT=[a-z]*'))" || echo "  FAIL dn: the case did not run (no NAT rows dropped)"
  fi
fi

if want gt; then
  echo "== gt. the box guard's message during a transit: a refused join (B3NATIVE_ONLINE_TEST_JOINLOBBY_CLOSED) -- the transit given up once, no safety net, the hub with one sign-in"
  # (2026-12-24: the guard's give-up ended the transit and fell through into the safety net in the same frame: a second
  #  way to the hub, a second sign-in)
  gt_checks() {   # gt_checks <log> <who> <host|joiner>
    local K="JoinLobby answered as with its lobby closed (test)"
    [ -s "$1" ] && grep -qaF "$K" "$1" || { echo "  FAIL $2: the case did not run (no refused JoinLobby)"; return; }
    # (the guard's own line, whichever the common one says: "given up", or "a message of the game's (shown)" when the box
    #  is still set that frame. A joiner's guard message takes her to her own lobby instead -- host_gone_frame's transit
    #  in the same frame, which replaces the old one: no give-up line then, that one transit)
    local n o; n=$(grep -acF "ONLINE at once: the box guard's message: the transit given up" "$1")
    if [ "$3" = joiner ]; then
      o=$(awk -v k="$K" 'index($0, k) { s = 1 } s && /ONLINE at once \(this player.s own lobby again\)/ { c++ } END { print c + 0 }' "$1")
      [ "$o" = 1 ] && [ "$n" -le 1 ] && echo "  ok   $2: one transit to her own lobby after the guard's message (give-up lines $n)" \
        || echo "  FAIL $2: $o transit(s) to her own lobby, $n give-up line(s) (one transit wanted)"
    else
      [ "$n" = 1 ] && echo "  ok   $2: the transit given up once (the box guard's message)" || echo "  FAIL $2: the box guard's give-up $n times (once wanted)"
    fi
    none "$1" 'JoinLobby answered as with its lobby closed' 'the safety net' "$2: no safety net"
    after "$1" "$K" 'online guard: mark hub' "$2: the hub reached"
    n=$(awk -v k="$K" 'index($0, k) { s = 1 } s && /<- AUTH / { c++ } END { print c + 0 }' "$1")
    [ "$n" -le 1 ] && echo "  ok   $2: $n sign-in(s) after it (one at most)" || echo "  FAIL $2: $n sign-ins after it (one at most)"
  }
  # gtj: Ann's join by Ben's invite refused
  copy gtj_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_ONLINE_TEST_JOINLOBBY_CLOSED=1 B3NATIVE_KEYS_ON=message:120:29" "" 30000 &
  P1=$!; on_hub gtj_ann
  copy gtj_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$INV_KEYS" "" 30000 &
  P2=$!; wait $P1 $P2
  gt_checks $OUT/gtj_ann/native_play.log "ann (a joiner, her join refused)" joiner
  # gtf: a host -- QUICK MATCH, none found, a game made: its room join (JoinLobby's 'move', before its gcre) refused. (A
  #  copy's own ONLINE sign-in makes no JoinLobby: only a join, a game made and a rejoin to its own lobby do)
  # (QUICK MATCH's keys without the car select: her lobby join is refused before any game is made, so none comes)
  copy gtf_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_JOINLOBBY_CLOSED=1 B3NATIVE_KEYS_ON=${QM_CREATE%,car-select:300:29},message:120:29" "" 26000
  gt_checks $OUT/gtf_ann/native_play.log "ann (a host: her game's room join refused)" host
fi

if want on3; then
  echo "== on3. ONLINE left for the main menu: nothing online goes on (60 s); ONLINE again four times, each as the first; then a joiner leaving ONLINE"
  # (2026-12-23: the game's own lobby session went on pinging in the offline menus; the way out now ends it all -- and the
  #  link, closed at the way out, was opened again by the next service tick of the same VBlank: the port held in the menus)
  K3="hub:300:41,online-out:3700:29,hub:300:41,online-out:3700:29,hub:300:41,online-out:3700:29,hub:300:41,online-out:3700:29"
  copy on3_ann "$ANN B3NATIVE_KEYS_ON=$K3" "" ${ON3_VBLANKS:-38000}
  # out_quiet <log> <who>: after each "[online-ui] ... out of ONLINE" nothing online at all (an online-host line, the
  # link opened, a socket bound, the network thread) until ONLINE is turned on again; at least <n> ways out
  out_quiet() {   # out_quiet <log> <who> <ways out wanted>
    [ -s "$1" ] || { echo "  FAIL $2: the case did not run (no log $1)"; return; }
    # (what touches the network after a way out is wrong: the link open, a socket bound, the network thread, anything
    #  sent or received, a frame to the host; the game's own disconnect into the in-process lobby is local, any other
    #  online line a note, so a new kind is seen)
    awk -v w="$2" -v want="$3" '/\[online-ui\] VBlank [0-9]+: out of ONLINE$/ { out = 1; n++; bad = 0; next }
         out && /online turned on|ONLINE at once \(main menu ONLINE/ { out = 0; if (bad) f++; next }
         out && /\[online-host\]/ {
           if (/link: open|link: served on a network thread|bound again|game socket [0-9]+ .*open|udp [0-9]+ (->|<-)|\(to the host|\(from the host| -> [A-Za-z~+@]/) {
             if (!bad) { bad = 1; print "  (online after a way out: " substr($0, 1, 120) ")" }
           } else if (!/<- DISC 0x00000000$/) { if (notes++ < 3) print "  note " w ": after a way out: " substr($0, 1, 110) }
         }
         END { if (out && bad) f++
               if (!n) print "  FAIL " w ": the case did not run (no way out of ONLINE)"
               else print ((n >= want && !f) ? "  ok   " : "  FAIL ") w ": " n " way(s) out of ONLINE (" want " wanted), " f + 0 " with anything online after it" }' "$1"
  }

  L=$OUT/on3_ann/native_play.log
  out_quiet $L ann 4
  n=$(grep -ac 'ONLINE at once: the ONLINE page after' $L); [ "$n" -ge 5 ] && echo "  ok   ann: the ONLINE page reached $n times (the first and four again)" || echo "  FAIL ann: the ONLINE page reached $n times (5 wanted)"
  none $L 'online turned on' 'link: FAILED to open' "ann: the link opened each time"
  # (a joiner leaving ONLINE: Ann in Ben's game by his invite, Leave from the ROOM, her own hub, Esc: the main menu. Nothing
  #  of hers goes to him after it -- no hello, no link -- and he has her gone once)
  copy on3j_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=car-select:60:29,room:600:41,ask:300:29,hub:300:41" "" 30000 &
  P1=$!; on_hub on3j_ann; sig on3j_ann 'out of ONLINE' on3j-ann-out
  copy on3j_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$INV_KEYS" "" 30000 &
  P2=$!; wait $P1 $P2; sig_end
  LA=$OUT/on3j_ann/native_play.log LB=$OUT/on3j_ben/native_play.log
  ok $LA 'the ROOM screen up' "ann (joiner): in Ben's room"
  after $LA 'the ROOM screen up' 'online guard: mark hub' "ann (joiner): left the room for her own hub"
  out_quiet $LA "ann (joiner)" 1
  # (her last disconnect after the way out: the game's own into the in-process lobby, never a frame to her old host)
  awk '/\[online-ui\] VBlank [0-9]+: out of ONLINE$/ { o = 1; next } o && /DISC/ { if (/\(to the host/) h = 1; d = 1 }
       END { if (!o) print "  FAIL ann (joiner): the case did not run (no way out of ONLINE)"; else print (h ? "  FAIL" : "  ok  ") " ann (joiner): no disconnect sent to her old host after the way out" (d ? "" : " (none at all)") }' $LA
  n=$(grep -ac ":$PA is Ann" $LB); [ "$n" -ge 1 ] && echo "  note ben: Ann's hello taken $n time(s) (her join, then her own lobby's sign-in is hers alone)" || echo "  FAIL ben: Ann never came in"
  n=$(grep -ac 'link: table: player 2 gone' $LB); [ "$n" = 1 ] && echo "  ok   ben: Ann gone once" || echo "  FAIL ben: Ann gone $n times (once wanted)"
  awk -v pa=":$PA" '/table: player 2 gone/ { g = 1; next } g && index($0, pa " is Ann") { b = 1 } END { if (!g) print "  FAIL ben: the case did not run (Ann never gone)"; else print (b ? "  FAIL" : "  ok  ") " ben: no hello of Ann after she was gone" }' $LB
fi

if want 9; then
  echo "== 9. the ROOM's GAME SETTINGS (host) with a joiner in: the cars locked to another class -- our message on both, its OK to car select and back to the room (no game box or OPTIONS list drawn)"
  # (Ben: the invite's game as step 5, then X, GAME SETTINGS (4th row down), our popup: SERIES LOCK (4 down) three to the right -- past
  # Same as Host and COMPACT, the cars both have -- SAVE (2 down), Enter; our message's OK, a car)
  GS_KEYS="$INV_KEYS,file=$SIGW/gs-ann-room:300:27,room-options:200:81,+50:81,+50:81,+50:81,+150:40,create:300:81,+50:81,+50:81,+50:81,+100:79,+50:79,+50:79,+150:81,+50:81,+50:81,+100:40,message:300:29,car-select:300:29"
  # (Ben and Ann friends again: an earlier step's stray Enter may have opened the ROOM's card, whose first row unfriends)
  printf '# Burnout 3 friends\nfriend %s Ann %s %s\n' "$(cat "$K/ann/pub")" "$(cat "$K/ann/number")" "$(date +%s)" > "$K/ben/friends.txt"
  printf '# Burnout 3 friends\nfriend %s Ben %s %s\n' "$(cat "$K/ben/pub")" "$(cat "$K/ben/number")" "$(date +%s)" > "$K/ann/friends.txt"
  copy gs_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=car-select:60:29,message:30:29,car-select:60:29" "" 32000 &   # (her presses on the moments: the car at the join, the message's OK, the car again)   # (her car: one Cross while car select is up)
  P1=$!; on_hub gs_ann; sig gs_ann 'the ROOM screen up' gs-ann-room
  copy gs_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$GS_KEYS" "" 35000 &
  P2=$!; wait $P1 $P2
  ok $OUT/gs_ben/native_play.log '<- gjoi' "Ann in Ben's game"
  ok $OUT/gs_ben/native_play.log 'the ROOM: GAME OPTIONS' "ben: X, GAME SETTINGS: the room's own action"
  ok $OUT/gs_ben/native_play.log 'CREATE GAME opened' "ben: our popup over the options page"
  ok $OUT/gs_ann/native_play.log 'the ROOM: the cars changed, our message' "ann: our message"
  ok $OUT/gs_ann/native_play.log 'the ROOM: the cars changed, to car select' "ann: its OK to car select"
  [ "$(grep -ac 'the ROOM screen up' $OUT/gs_ann/native_play.log)" -ge 2 ] && echo "  ok   ann: back in the ROOM" || echo "  FAIL ann: back in the ROOM"
  for w in ben ann; do grep -qa 'still drawn' $OUT/gs_$w/native_play.log && echo "  FAIL $w: a game box drawn in the room: $(grep -a 'still drawn' $OUT/gs_$w/native_play.log | head -1)" || echo "  ok   $w: no game box drawn in the room"; done
fi

if want gm; then
  echo "== gm. the ROOM's GAME SETTINGS (host) with a joiner in: the MODE changed twice -- Race to Road Rage, then Road Rage to Team Crush (a crash stage now) -- the joiner's room follows each, no value made safe; then a START"
  # (the host's PARAMS after a change in its room reach the joiner through the same guard:
  #  a room made as a Race and changed to a Crush mode must not carry a stage the guard takes for an unknown one. MODE's
  #  row first: one to the right each time; SAVE the last row -- twelve Downs each time, as the form's rows never wrap
  #  (the rows counted after the MODE's change: Road Rage has seven of its own, then WHO CAN JOIN, PLAYERS, SAVE); our
  #  SAVE goes straight back to the ROOM -- no message, no car select; then Space and the ready question's Yes. Both
  #  copies paced: an unpaced host's run ends first, its goodbye mid-step)
  DN7="+150:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81"
  DN12="$DN7,+50:81,+50:81,+50:81,+50:81,+50:81"
  # (the ROOM's OPTIONS: GAME SETTINGS the row above the last, WHO CAN JOIN -- Road Rage has SWITCH TEAMS too: twelve
  #  Downs, one Up)
  GSO="room-options:200:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:82,+150:40"
  GM_KEYS="$INV_KEYS,file=$SIGW/gm-ann-room:300:27,$GSO,create:300:79,$DN12,+100:40"
  GM_KEYS="$GM_KEYS,room:300:27,$GSO,create:300:79,$DN12,+100:40,room:600:44,ask:300:29"
  printf '# Burnout 3 friends\nfriend %s Ann %s %s\n' "$(cat "$K/ann/pub")" "$(cat "$K/ann/number")" "$(date +%s)" > "$K/ben/friends.txt"
  printf '# Burnout 3 friends\nfriend %s Ben %s %s\n' "$(cat "$K/ben/pub")" "$(cat "$K/ben/number")" "$(date +%s)" > "$K/ann/friends.txt"
  copy gm_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=car-select:60:29" "" 45000 &
  P1=$!; on_hub gm_ann; sig gm_ann 'the ROOM screen up' gm-ann-room
  copy gm_ben "$BEN PACE_FROM=19000 B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$GM_KEYS" "" 45000 &
  P2=$!; wait $P1 $P2; sig_end
  LA=$OUT/gm_ann/native_play.log LB=$OUT/gm_ben/native_play.log
  ok $LB '<- gjoi' "Ann in Ben's game"
  ok $LB 'CREATE GAME opened' "ben: GAME SETTINGS, our popup"
  for w in ben ann; do L=$OUT/gm_$w/native_play.log
    after $L 'the ROOM: its mode 0' 'the ROOM: its mode 1' "$w: the room from Race to Road Rage"
    after $L 'the ROOM: its mode 1' 'the ROOM: its mode 2' "$w: the room from Road Rage to Team Crush"
  done
  grep -a "PARAMS=" $LB | grep -a "gset\|+mgm" | tail -1 | grep -o 'PARAMS=[^ ]*' | sed 's/^/  note ben: the last PARAMS sent: /'
  after $LA 'the ROOM: its mode 2' "the race's start came" "ann: the Team Crush room's START (its start came from the host)"
  # (Team Crush is two players: its seats 2 once saved, on both copies; the Race's own 6 before; the SAVE not refused)
  for w in ben ann; do L=$OUT/gm_$w/native_play.log
    ok $L "the ROOM's race: Mode Single Race;.*; seats 6" "$w: the Race's ROOM: seats 6"
    after $L 'the ROOM: its mode 2' "the ROOM's race: Mode Team Crush;" "$w: the Team Crush ROOM's race line"
    awk '/the ROOM: its mode 2/ { m = 1; next } m && /the ROOM.s race: Mode Team Crush;/ { r = $0 } END { print ((r ~ /; seats 2$/) ? "  ok   " : "  FAIL ") w ": the Team Crush ROOM: seats 2 (" (r == "" ? "no race line" : substr(r, index(r, "seats"))) ")" }' w=$w $L
  done
  ok $LB "the hosted game's seats: 2 asked, now 2 (its players told)" "ben: the hosted game's seats 2, its players told"
  none $LB 'CREATE GAME opened' 'GAME SETTINGS: mode [0-9]* refused' "ben: no GAME SETTINGS' SAVE refused"
fi

# ---- menus (online redesign §8 stages 4-6: the ROOM in A, the pre-race band, RESULTS); STEPS="m1 m2 m3 m4 m5" (not in the default set; m5 runs three copies: b3slot triple -- this script never calls b3slot itself)
if want m1; then
  echo "== m1. the ROOM in A (one copy, Max hosts): its keys -- V copies the code (the host's), T types in the chat, Space alone does nothing, Esc asks to leave"
  copy m1 "$MAX B3NATIVE_KEYS_ON=$PC_ROOM,room:450:25,+200:23,+200:41,+200:44,+200:41,ask:300:29" "" 23600   # (V, T, Esc (the line), Space, Esc (leave?), Yes)
  L=$OUT/m1/native_play.log
  ok $L 'the ROOM screen up' "the ROOM screen"
  ok $L "the overlay: 'style.A'" "drawn in style A"
  ok $L 'Square: the code copied' "V: the code copied (the host)"
  ok $L 'the ROOM: chat typing' "T: the chat typed in place"
  ok $L 'the ROOM: chat given up' "Esc: the line given up"
  ok $L 'the waiting room: Leave asked' "Esc: Leave, our question"
  grep -qa 'the race.s start\|frame budget headroom x2' $L && echo "  FAIL Space alone started something" || echo "  ok   Space alone: no start (no player to race)"
fi
if want m2; then
  echo "== m2. the ROOM in A with a joiner (Ben invites Ann): Ann's V = READY, Ben's Enter on Ann = her card, its MUTE (a friend's card: MUTE first, KICK, REMOVE last); Ben's Space starts (Ann ready: no question)"
  copy m2_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=car-select:60:29,room:120:25" "" 60000 &   # (her car on car select, V two seconds into the ROOM)
  P1=$!; on_hub m2_ann; sig m2_ann 'the ROOM: ready' m2-ann-ready
  # (Ben, once Ann's READY: Down to her row, Enter her card, Enter its first row MUTE, Space: the race)
  copy m2_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA PACE_FROM=19000 B3NATIVE_KEYS_ON=$INV_KEYS,file=$SIGW/m2-ann-ready:200:81,+300:40,+400:40,+600:44" "" 50000 &
  P2=$!; wait $P1 $P2; sig_end; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  ok $OUT/m2_ben/native_play.log '<- gjoi' "Ann in Ben's game"
  ok $OUT/m2_ann/native_play.log 'the ROOM: ready' "ann: V, READY"
  ok $OUT/m2_ben/native_play.log "the waiting room: Ann.*'s popup" "ben: Enter on Ann, her card"
  ok $OUT/m2_ben/native_play.log 'the ROOM: muted Ann' "ben: the card's MUTE"
  ok $OUT/m2_ben/native_play.log 'the ROOM: Start (Space): the room.s own START GAME' "ben: Space, the room's own START GAME (called, no press)"
  ok $OUT/m2_ben/native_play.log 'the race.s start' "ben: Space, the race starts"
  ok $OUT/m2_ben/native_play.log 'READY mask [0-9A-F]* told to the joiners' "ben: Ann's READY relayed"
  sounds $OUT/m2_ben/native_play.log ben "move (the ROOM)" "select (the ROOM)"   # (the player list's focus moved; the card)
  sounds $OUT/m2_ann/native_play.log ann "select (the ROOM)"   # (V, READY)
fi
if want m3; then
  echo "== m3. a paced race from the ROOM in A: the pre-race band on both copies (players, loaded, the time-out), the wall ms car select -> ROOM and all loaded -> race; the standings' dump (B3NATIVE_MENUS_RESULTS_DUMP) to the finish; RESULTS"
  M3="B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_MENUS_RESULTS_DUMP=1 B3NATIVE_PAGE_LOG=1 B3_PROMPT_DEVICE=keyboard B3NATIVE_SHOTS_ON=band:90,results:150"   # (shots on the moments)
  RENDER_EXTRA="--size 1920x1080" copy m3_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=car-select:60:29 $M3" "" ${RACE_VBLANKS:-80000} &
  P1=$!; on_hub m3_ann; sig m3_ann 'the ROOM screen up' m3-ann-room
  # (Ben, once Ann is in his ROOM: Space -- Ann not ready: the question -- Yes)
  RENDER_EXTRA="--size 1920x1080" copy m3_ben "$BEN B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_KEYS_ON=$INV_KEYS,file=$SIGW/m3-ann-room:300:44,ask:300:29 $M3" "" ${RACE_VBLANKS:-80000} &
  P2=$!; wait $P1 $P2; sig_end; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  for w in ben ann; do
    L=$OUT/m3_$w/native_play.log
    ok $L 'the pre-race band up' "$w: the band up"
    ok $L 'the pre-race band: ' "$w: its line"
    ok $L 'the race.s start' "$w: the race starts"
    ok $L 'menus-dump.*finisher 0' "$w: the standings' dump to the finish"
    ok $L 'RESULTS up' "$w: RESULTS in A over the race's results"
    grep -a "RESULTS: \|RESULTS standings\|all loaded -> the race\|car select -> the ROOM" $L | head -6 | sed "s/^/  $w: /"
  done
  grep -aq 'RESULTS standings: .*CHECK' $OUT/m3_ben/native_play.log $OUT/m3_ann/native_play.log && echo "  FAIL the finishers list names a car otherwise than the grid" || echo "  ok   the grid's names agree with the finishers list"
  ok $OUT/m3_ben/native_play.log 'the ROOM: Start (Start anyway. Yes): the room.s own START GAME' "ben: Start anyway's Yes, the room's own START GAME (called, no press)"
  for w in ben ann; do   # (review: RESULTS armed at the launch, up once a race -- never closed and up again under a popup)
    [ "$(grep -ac 'RESULTS up' $OUT/m3_$w/native_play.log)" = 1 ] && echo "  ok   $w: RESULTS up once" || echo "  FAIL $w: RESULTS up $(grep -ac 'RESULTS up' $OUT/m3_$w/native_play.log) times"
  done
  # (review: no guest call from the band's / RESULTS' race-side reads -- they would charge the virtual clock during the race)
  awk '/^\/\/ ---- menus \(§8 stage 5\)/{a=1} a && /call_guest/{n++} /^\/\/ ---- menus end/{a=0} END{print (n ? "  FAIL the race-side reads make " n " guest call(s)" : "  ok   the race-side reads make no guest call")}' src/native/platform_netcfg.cpp
fi
if want m4; then
  echo "== m4. RESULTS' chat (T) and Leave (Esc): a race from the ROOM, Ben types a line on RESULTS, then leaves -- back to his hub (the landing), nothing old drawn"
  M4="B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_PAGE_LOG=1 B3_PROMPT_DEVICE=keyboard"
  copy m4_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_KEYS_ON=car-select:60:29 $M4" "" ${RACE_VBLANKS:-80000} &
  P1=$!; on_hub m4_ann; sig m4_ann 'the ROOM screen up' m4-ann-room
  # (on RESULTS: T, Ctrl+V 'gg', Enter -- the chat; then Esc, Leave)
  RENDER_EXTRA="--size 1920x1080" copy m4_ben "$BEN B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_TEST_CLIPBOARD=gg B3NATIVE_KEYS_ON=$INV_KEYS,file=$SIGW/m4-ann-room:300:44,ask:300:29,results:240:23,+200:224:1,+20:25,+80:224:0,+100:40,+300:41 B3NATIVE_SHOTS_ON=results:150 $M4" "" ${RACE_VBLANKS:-80000} &
  P2=$!; wait $P1 $P2; sig_end; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  L=$OUT/m4_ben/native_play.log
  ok $L 'RESULTS up' "ben: RESULTS"
  # (the band's Esc -- leave_mid_load, a real leave since online-set 8ff60723 -- is online's own leg: here Ben races on to RESULTS)
  ok $L 'RESULTS: chat typing' "ben: T, the chat typed on RESULTS"
  ok $L 'chat sent' "ben: Enter sends it"
  ok $L 'RESULTS: Leave' "ben: Esc, Leave"
  leave_closes $L ben
  leave_closes $OUT/m4_ann/native_play.log ann
  joiner_no_remake $OUT/m4_ann/native_play.log ann
  sounds $L ben "back (RESULTS)"
  landed $L ben
  grep -a "RESULTS: Leave\|online guard: mark\|old sound" $L | head -6 | sed "s/^/  ben: /"
  # (2026-12-23: his Leave tells Ann there is no new game: her search ends at once, the host's words over her hub)
  no_new_game_ended $OUT/m4_ann/native_play.log "ann"
fi
if want m5; then
  echo "== m5. RESULTS' standings with three copies (Ben hosts; Ann joins first and does not drive; Max joins second and finishes): every copy's own place and finish as the others show them -- the cars' players read from the game (a remote car's +0x1A88)"
  MX="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM"
  J5="file=$SIGW/m5-ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  # (M5_LONGSTALL=1: Ann's link stalled past its 10 s in the race (her PKG_ANN_EXTRA): she drives (the AI), and after her
  #  message she joins Ben's next game -- FIND GAMES from her hub once his ROOM is up again)
  # (what this case tests: a sim stall, which the link's own reopen at "gone" ends -- the new link's sim
  #  has no stall -- so a 10 s cut, over the moment it is declared gone: her link back with him at once, no message, her
  #  race on to RESULTS with the others. A real outage that lasts past "gone" is the netcut step's)
  A5=""; [ "${M5_LONGSTALL:-0}" = 1 ] && A5=" B3NATIVE_TEST_AI_DRIVER=1"
  copy m5_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0$A5 B3NATIVE_KEYS_ON=$J5" "" ${RACE_VBLANKS:-90000} &
  P1=$!; on_hub m5_ann; sig m5_ann 'the ROOM screen up' m5-ann-room
  # (M5_PRESS=1: RESULTS pressed -- Ben's To the room and the question's Yes (end the race for Ann, who never drives:
  #  the game's countdown), Max's To the room -- so RESULTS is left by the players' own way out and timed)
  M5B=""; M5M=""; [ "${M5_PRESS:-0}" = 1 ] && { M5B=",results:900:29,ask:300:29"; M5M=",results:900:29"; }
  [ "${M5_PRESS:-0}" = 1 ] || export RESULTS_NO_PRESS=1   # (m5 without its presses: nobody presses on RESULTS)
  copy m5_max "$MX B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/m5-ann-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29$M5M" "" ${RACE_VBLANKS:-90000} &
  P3=$!; on_hub m5_max; sig m5_max 'the ROOM screen up' m5-max-room
  # (Ben: QUICK MATCH -- a game made -- once both are in: Space, the question (not ready), Yes)
  RENDER_EXTRA="--size 1920x1080" copy m5_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3_PROMPT_DEVICE=keyboard B3NATIVE_SHOTS_ON=results:600 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/m5-max-room:300:44,ask:300:29$M5B" "" ${RACE_VBLANKS:-90000} &   # (RESULTS shot: waiting for Ann)
  P2=$!; sig m5_ben 'the ROOM screen up' m5-ben-room; sig_n m5_ben 'the ROOM screen up' m5-ben-room2 2; wait $P1 $P2 $P3; sig_end
  ok $OUT/m5_ben/native_play.log 'the race.s send gap [0-9]* frames (3 players' "three players at the start"
  # (the last standings while all three were in: Ann, who never drives, ends with her copy's VBlank limit while the game
  #  still waits for her -- the line after that rightly shows her as left)
  last() { grep -a 'RESULTS standings:' "$OUT/m5_$1/native_play.log" | grep -v ' left' | tail -1 | sed 's/.*RESULTS standings: //'; }
  for w in ben max ann; do echo "  $w: $(last $w)"; done
  mt=$(last max | grep -o 'Max finished [0-9:.]*' | head -1)
  # (with Ann left, every standings line names her as left: Max's finish then from the last one)
  [ "${M5_LONGSTALL:-0}" = 1 ] && last() { grep -a 'RESULTS standings:' "$OUT/m5_$1/native_play.log" | tail -1 | sed 's/.*RESULTS standings: //'; }
  mt=$(last max | grep -o 'Max finished [0-9:.]*' | head -1)
  [ -n "$mt" ] && last ben | grep -q "$mt" && echo "  ok   ben shows Max's own finish ($mt)" || echo "  FAIL ben shows Max's own finish ('$mt' vs '$(last ben)')"
  if [ "${M5_LONGSTALL:-0}" = 1 ]; then
    # (the stall in the race: her link's "gone" at least 20 s after her race runs -- the stall's own 10 s in, its 10 s after)
    awk 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 } /the race runs:/ && !r { r = v } /link: [^ ]* gone \(nothing from it/ && !g { g = v }
         END { if (!r) print "  FAIL ann: the stall fell outside the race (her race never ran)"; else if (!g) print "  FAIL ann: no link gone (the stall never came)"
               else if (g - r < 1200) print "  FAIL ann: the stall fell outside the race (her link gone " g - r " VBlanks after her race ran: before or at its start)"
               else printf "  ok   ann: the stall in the race (her link gone %d VBlanks, %.0f s, after her race ran)\n", g - r, (g - r) / 60 }' $OUT/m5_ann/native_play.log
    # (her link back with the host within 10 s of its "gone" (the host's held packets let go), no message before RESULTS)
    awk 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 } /link: [^ ]* gone \(nothing from it/ && !g { g = v } g && !b && /link: the host is / { b = v }
         END { if (!g) exit; print (b && b - g <= 600) ? "  ok   ann: her link back with the host " b - g " VBlanks after its gone" : "  FAIL ann: her link not back with the host within 10 s of its gone" }' $OUT/m5_ann/native_play.log
    none $OUT/m5_ann/native_play.log 'the race runs' 'a message: "This computer lost the connection' "ann: no lost-connection message in the race"
    # (the same RESULTS on all three, Ann finished on every one)
    fin() { grep -a 'RESULTS standings:' "$OUT/m5_$1/native_play.log" | tail -1 | sed 's/.*RESULTS standings: //'; }
    for w in ben max ann; do fin $w | grep -q 'Ann finished' && echo "  ok   $w: RESULTS with Ann finished ($(fin $w))" || echo "  FAIL $w: RESULTS without Ann finished ('$(fin $w)')"; done
    [ "$(fin ben)" = "$(fin ann)" ] && [ "$(fin max)" = "$(fin ann)" ] && echo "  ok   the same places and times on all three" || echo "  FAIL the places or times differ: ben '$(fin ben)', max '$(fin max)', ann '$(fin ann)'"
    # (Ann's car on the others' screens once she is gone -- removed or standing, not driving on: a reading)
    for w in ben max; do echo "  note $w: Ann's car after she was gone: $(awk 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 } /gone \(nothing from it|Ann left|player .* gone/ && !g { g = v } g && /remote car [0-9]+: / { l = $0; sub(/^.*remote car/, "remote car", l); print v ": " substr(l, 1, 90); if (++n == 3) exit }' $OUT/m5_$w/native_play.log | tr '\n' '|')"; done
    [ "$(grep -ac 'the ROOM screen up' $OUT/m5_ann/native_play.log)" -ge 2 ] && echo "  ok   ann: back in Ben's ROOM after RESULTS" || echo "  note ann: not back in Ben's ROOM after RESULTS ($(grep -ac 'the ROOM screen up' $OUT/m5_ann/native_play.log) ROOM(s))"
  else
  last ben | grep -q 'Ann lap' && echo "  ok   ben shows Ann still racing" || echo "  FAIL ben shows Ann still racing ('$(last ben)')"
  last max | grep -q 'Ann lap' && echo "  ok   max shows Ann still racing" || echo "  FAIL max shows Ann still racing ('$(last max)')"
  fi
  grep -aq 'RESULTS standings: .*CHECK' $OUT/m5_*/native_play.log && echo "  FAIL the finishers list names a car otherwise than the grid" || echo "  ok   the grid's names agree with the finishers list"
  # (Ann does not drive: her race has no end in this run, so "no game of its own after it" is Max's alone)
  joiner_no_remake $OUT/m5_max/native_play.log max
fi
# nc: a real network outage in a race, both ways, on one copy (NC_WHO=ann | ben: a joiner or the host), NC_S seconds,
# begun 20 s after that copy's race runs -- tools/native/netcut_preload.c in its LD_PRELOAD (checks only: the copy's UDP
# dropped while a file exists; its own log proves the cut and counts what it dropped). Three copies, the AI on all;
# RESULTS' To the room on all, then Ben's next game. What may not happen: a race or RESULTS that hangs for the others,
# or for the cut player with no way out; the hosts' rules over the run as everywhere
if want nc; then
  W=${NC_WHO:-ann}; NS=${NC_S:-20}
  # (the cure's "back to" allowed in bounds on the cut copy -- for the host's cut, on the survivors too)
  # (the cure's "back to" allowed in bounds on the cut copy; for the host's cut on the survivors too -- a host cut shows it:
  #  their links take him back once the cut ends -- each back to the host's own id)
  export BACK_TO_CUT="nc_$W"; [ $W = ben ] && { export BACK_TO_CUT="nc_ben nc_ann nc_max"; export BACK_TO_HOST_TAG=nc_ben; }
  echo "== nc. a $NS s network outage on $W in the race (both ways, from 20 s after $W's race runs): the others race on to RESULTS and the next game; $W finishes or gets a message and a way out; one host"
  # (the library's source beside this script -- a frozen copy's own -- else the tree's)
  NSRC="$(dirname "$0")/netcut_preload.c"; [ -f "$NSRC" ] || NSRC=tools/native/netcut_preload.c
  NSO=$OUT/netcut.so; cc -shared -fPIC -O2 -o "$NSO" "$NSRC" -ldl -lpthread 2>"$OUT/netcut.cc.log" || echo "  FAIL the cut library not built ($(head -1 "$OUT/netcut.cc.log"))"
  NF=$OUT/netcut.on; rm -f "$NF"
  CUT="LD_PRELOAD=$NSO B3_NETCUT_FILE=$NF"
  NJ="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  AE=""; BE=""; [ $W = ann ] && AE="$CUT"; [ $W = ben ] && BE="$CUT"
  copy nc_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 $AE B3NATIVE_PAGE_LOG=1 B3NATIVE_KEYS_ON=file=$SIGW/nc-ben-room:$NJ,results:900:29" "" ${NC_VBLANKS:-80000} &
  P1=$!; on_hub nc_ann; sig nc_ann 'the ROOM screen up' nc-ann-room
  copy nc_max "$MAX B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_PAGE_LOG=1 B3NATIVE_KEYS_ON=file=$SIGW/nc-ann-room:$NJ,results:900:29,results:900:29" "" ${NC_VBLANKS:-80000} &
  P3=$!; on_hub nc_max; sig nc_max 'the ROOM screen up' nc-max-room; sig_n nc_max 'the ROOM screen up' nc-max-room2 2
  copy nc_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 $BE B3NATIVE_PAGE_LOG=1 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/nc-max-room:300:44,ask:300:29,results:900:29,file=$SIGW/nc-max-room2:600:44,ask:300:29,results:900:29" "" ${NC_VBLANKS:-80000} &
  P2=$!; sig nc_ben 'the ROOM screen up' nc-ben-room
  # (the cut: 20 s after the cut copy's race runs, for NS s)
  ( L="$OUT/nc_$W/native_play.log"
    for i in $(seq 1 7200); do grep -qa 'the race runs:' "$L" 2>/dev/null && break; sleep 0.5; done
    sleep 20; : > "$NF"; sleep "$NS"; rm -f "$NF" ) > /dev/null 2>&1 &
  SIGP="$SIGP $!"
  wait $P1 $P2 $P3; sig_end; rm -f "$NF"
  LC=$OUT/nc_$W/native_play.log
  # (a copy out of the game with the lost connection's words -- the cut player, or a host's joiners after the race: the key
  #  groups after it are not its to fire)
  for x in ann ben max; do L=$OUT/nc_$x/native_play.log
    grep -qa 'a message: "This computer lost the connection' $L || [ $x = $W ] && grep -qa 'a message: "' $L || continue
    g=$(grep -ao "the event \"[^\"]*\": group [0-9]*" $L | sed 's/.*group //' | sort -n | tail -1); echo "${g:-0} out of the game with the cut" > $OUT/nc_$x/keys_unneeded
  done
  # (the cut proved in its own log: on after its race ran, off with datagrams dropped)
  awk -v w=$W 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 } /the race runs:/ && !r { r = v } /^netcut: on/ && !o { o = v } /^netcut: off after/ && !f { f = $0 }
       END { if (!o) { print "  FAIL " w ": the cut never came"; exit } if (!r || o < r) print "  FAIL " w ": the cut not in the race (on at " o ", the race at " r ")"
             else print "  ok   " w ": the cut in the race (" (o - r) " VBlanks after it ran)"; sub(/^netcut: /, "", f); print (f ~ /[1-9][0-9]* received|[1-9][0-9]* sent/ ? "  ok   " : "  FAIL ") w ": " (f == "" ? "the cut never ended" : f) }' $LC
  # (the others: their race to RESULTS and the next game)
  for x in ann ben max; do [ $x = $W ] && continue; L=$OUT/nc_$x/native_play.log
    [ "$(grep -ac 'records: this race' $L)" -ge 1 ] && echo "  ok   $x: the race to its end" || echo "  FAIL $x: the race never ended (hung?)"
    if [ $W = ann ]; then [ "$(grep -ac "the race's start" $L)" -ge 2 ] && echo "  ok   $x: the next game's race began" || echo "  FAIL $x: no next game's race"; fi
  done
  # (the cut player: the race finished and RESULTS left, or a message and a way out to the hub)
  awk -v w=$W 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 } /^netcut: on/ { cut = 1 } /records: this race/ && !rc { rc = v } cut && /a message: "/ && !m { m = v; mt = $0 } /online guard: mark hub/ && m && !h { h = v } /the ROOM screen up/ { ro = v }
       END { sub(/.*a message: /, "", mt)
             if (m && h) print "  ok   " w ": out of the game with a message, " mt ", and on the hub"
             else if (rc && ro > rc) print "  ok   " w ": the race finished, RESULTS left for the ROOM"
             else if (rc) print "  FAIL " w ": the race finished but RESULTS never left (no ROOM after)"
             else print "  FAIL " w ": no way out (no finish, no message to the hub)" }' $LC
  for x in ann ben max; do L=$OUT/nc_$x/native_play.log
    echo "  note $x: hosts $(awk 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 } /the network.s host id/ { h = $0; sub(/.*host id /, "", h); sub(/, this player.s id /, "/", h); printf "%s:%s ", v, h }' $L); $(grep -a 'RESULTS standings:' $L | tail -1 | sed 's/.*RESULTS standings: /RESULTS /'); $(grep -ao 'a message: "[^"]*"' $L | head -2 | tr '\n' ' ')"
  done
  [ $W = ben ] && one_host nc_ann nc_max
  # (a joiner cut: Ben and Max hold host 1 all through, no change at all -- not even one near her gone)
  if [ $W != ben ]; then for x in ben max; do [ $x = $W ] && continue
    c=$(awk '/the network.s host id [0-9]+, this player/ { h = $0; sub(/.*host id /, "", h); h += 0; if (h > 0 && p > 0 && h != p) n++; p = h } /the network.s host id -1/ { p = 0 } END { print n + 0 }' $OUT/nc_$x/native_play.log)
    [ "$c" = 0 ] && echo "  ok   $x: its host unchanged all through (a joiner cut)" || echo "  FAIL $x: its host changed $c time(s) while $W was cut"; done; fi
fi
# twohosts / hostback (the reliable messages' duplicate filter: the last stamp kept per sender id and type, never cleared
# -- every host is id 1 and stamps with its own clock, so a joiner who moves from a host with a high clock to one with a
# low clock can drop the new host's messages as older, after acking them). Ann races with one host, back to her hub, then
# with another whose clock is far lower; everything with the second must take as long as with the first, and no message
# dropped as older unless it is a true duplicate (DROP_RE / DROP_DUP_RE: the check run's lines)
# (the test clock's lines, B3NATIVE_ONLINE_TEST_CLOCK set or =log: each message dropped as older logged -- true
#  duplicates, the same stamp, are only counted in its run-end summary)
DROP_RE=${DROP_RE:-the reliable-message filter dropped one as older}; DROP_DUP_RE=${DROP_DUP_RE:-^$}
sig_after() {   # sig_after <tag> <first ERE> <then ERE> <name>: the signal once the log has <then> after a line with <first>
  ( for i in $(seq 1 3600); do
      kill -0 $$ 2>/dev/null || exit 0   # (the check gone: nothing to signal)
      awk -v a="$2" -v b="$3" '$0 ~ a { f = 1 } f && $0 ~ b { ok = 1; exit } END { exit !ok }' "$OUT/$1/native_play.log" 2>/dev/null && { : > "$SIGD/$4"; exit 0; }
      sleep 0.5
    done ) > /dev/null 2>&1 &
  SIGP="$SIGP $!"
}
# two_games <log> <who> <second host's words>: Ann's two games side by side -- her car pick to the ROOM, the ROOM's
# Starting to the race's start, RESULTS to the ROOM (the second game only) -- the second no more than 10 s longer
two_games() {
  awk -v w="$2" -v h2="$3" '
    function vb() { return match($0, /VBlank [0-9]+/) ? substr($0, RSTART + 7, RLENGTH - 7) + 0 : v }
    { v = vb() }
    /key 29 down/ { k29 = v }
    /the ROOM screen up/ && !inroom { g++; if (!j[g]) j[g] = v - k29; inroom = 1 }
    /the ROOM screen closed/ { inroom = 0; st[g] = v }
    /the race.s start came/ && st[g] && !rs[g] { rs[g] = v - st[g] }
    /RESULTS up/ { ru[g] = v }
    /records: this race/ { fin[g] = 1 }
    END {
      if (g < 2) { print "  FAIL " w ": " g + 0 " game(s), two wanted (" h2 ")"; exit }
      printf "  note %s: game 1 / game 2 (%s): car pick to the ROOM %d / %d VBlanks, Starting to the race %d / %d\n", w, h2, j[1], j[2], rs[1], rs[2]
      bad = ""
      if (j[2] > j[1] + 600) bad = bad " the join " j[2] - j[1] " VBlanks longer;"
      if (!rs[2]) bad = bad " no race start in game 2;"; else if (rs[2] > rs[1] + 600) bad = bad " the race start " rs[2] - rs[1] " VBlanks later;"
      if (!fin[1] || !fin[2]) bad = bad " a race not finished (" fin[1] + 0 ", " fin[2] + 0 ");"
      print (bad == "" ? "  ok   " w ": the second host (" h2 ") as quick as the first" : "  FAIL " w ": with the second host (" h2 "):" bad) }' "$1"
}
# big_drops <log>: the drops whose kept stamp is 300 or more ahead (as int16): another host's, the fault -- not a resend
# of the same host's snapshot that a newer one overtook on a slow link (5 to 60 behind, the filter doing its work)
# (STALL_MS=<ms>, a step whose sims hold a stall: its held resends come out at once after it, as far apart as the stall
#  lasted -- a stamp a frame, 60 a second -- from the same sender; those within the span are the stall's own, a note)
big_drops() { grep -a "$DROP_RE" "$1" | grep -oE '\((-?[0-9]+) apart' | tr -d '(' | awk -v sp=$(( ${STALL_MS:-0} * 60 / 1000 )) '{ d = $1 < 0 ? -$1 : $1; if (d >= 300 && sp > 0 && d <= sp) st++; else if (d >= 300) b++; else s++ } END { print b + 0, s + 0, st + 0 }'; }
drops() {   # drops <log> <who>: no message dropped as older (a copy with no test clock: a FAIL, not a pass on nothing)
  local n d; n=$(grep -ac "$DROP_RE" "$1"); d=$(grep -a "$DROP_RE" "$1" | grep -vac "$DROP_DUP_RE")
  grep -qa '^online_test_clock: on' "$1" || { echo "  FAIL $2: no test clock (B3NATIVE_ONLINE_TEST_CLOCK=log at least): the drops not logged"; return; }
  read -r b sm st <<< "$(big_drops "$1")"
  [ "$sm" -gt 0 ] && echo "  note $2: $sm logged drop(s) as older within 300 of the kept stamp (the same host's resends overtaken by a newer one)"
  [ "${st:-0}" -gt 0 ] && echo "  note $2: $st logged drop(s) within the stall's own span (${STALL_MS} ms): its held resends let go at once"
  d=$b
  [ "$d" = 0 ] && echo "  ok   $2: no message of another host dropped as older ($(grep -ao 'online_test_clock: filter summary: .*' "$1" | tail -1 | sed 's/online_test_clock: filter summary: //'))" || echo "  FAIL $2: $d message(s) dropped as older, not duplicates: $(grep -a "$DROP_RE" "$1" | grep -va "$DROP_DUP_RE" | head -1 | cut -c1-160)"
}
# start_again <tag> <prefix> <n>: the host's Start pressed again every 20 s while it starts no race (the build without the
# cure: a joiner dropping his messages holds his room's start) -- up to <n> times; prints the key groups to add after
# his first Start (each one: its file, Start, the question's Yes), and watches his log for when to write each file
start_again() {
  local i k=""; for i in $(seq 1 $3); do k="$k,file=$SIGW/$2-again$i:1:44,ask:300:29"; done; echo "$k"
}
start_again_watch() {   # start_again_watch <tag> <prefix> <n>
  ( L="$OUT/$1/native_play.log"; k=0
    for i in $(seq 1 28800); do
      kill -0 $$ 2>/dev/null || exit 0   # (the check gone: nothing to signal)
      grep -qa "the race's start: [0-9.]* s from now" "$L" 2>/dev/null && exit 0
      c=$(grep -ac 'the ROOM: Start anyway (not ready\|the ROOM: Start (Space)' "$L" 2>/dev/null)
      if [ "${c:-0}" -gt "$k" ]; then
        sleep 20; grep -qa "the race's start: [0-9.]* s from now" "$L" && exit 0
        k=$((k + 1)); [ $k -le $3 ] || exit 0; : > "$SIGD/$2-again$k"
      fi
      sleep 0.5
    done ) > /dev/null 2>&1 &
  SIGP="$SIGP $!"
}
# start_again_end <tag> <prefix>: the groups never needed (the race began) taken off the copy's key list, and the time
# the host was held: his first Start to the race's start
start_again_end() {
  local f="$OUT/$1.keys"; [ -f "$f" ] || return
  awk -v RS=',' -v ORS=',' -v d="$SIGD" -v p="$2" '{ if ($0 ~ ("file=.*" p "-again[0-9]+:")) { match($0, p "-again[0-9]+"); n = substr($0, RSTART, RLENGTH); if (system("test -e " d "/" n) != 0) { skip = 1 } } if (skip && ($0 ~ /^ask:/ || $0 ~ ("-again"))) next; skip = 0; print }' "$f" | sed 's/,$//' > "$f.t" && mv "$f.t" "$f"
  awk -v w="$1" 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
    /the ROOM: Start anyway \(not ready|the ROOM: Start \(Space\)/ { n++; if (!f) f = v }
    /the race.s start: [0-9.]* s from now/ && !r { r = v }
    END { if (!f) print "  FAIL " w ": no Start pressed"; else if (!r) printf "  note %s: %d Start(s) from VBlank %d, the race never began\n", w, n, f
          else printf "  note %s: %d Start(s), the first at %d, the race begun at %d -- held %d VBlanks (%.0f s)\n", w, n, f, r, r - f, (r - f) / 60 }' "$OUT/$1/native_play.log"
}
# quick_end <second host's tag> <tags...>: TH_QUICK=2 -- once the second host's race began (30 s after it), or after 12
# minutes with none, the run's copies ended (marked killed): the front end and the start are what it is for
quick_end() {
  local h=$1 i; shift
  for i in $(seq 1 1440); do grep -qa "the race's start: [0-9.]* s from now" "$OUT/$h/native_play.log" 2>/dev/null && { sleep 30; break; }; sleep 0.5; done
  for t in "$@"; do for pid in $(pgrep -f "offscreen-live $OUT/$t/shots" 2>/dev/null); do ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/$t/killed"; done; done
}
# results_press <log> <tag>: each RESULTS left in its time once pressed (see the run's end). Timed from the later of the
# first press (To the room / the question's Yes, or Esc) and everyone done: 30 s; with nobody's "everyone done" (one still racing,
# the host's question and the game's 20 s countdown) from the first press: 50 s; with neither, a page that left on its own
# within the game's 115 s (120 here) of coming up is in its time -- one still up at the copy's end is not judged: a FAIL,
# or a note in a step that says nobody presses there (RESULTS_NO_PRESS=1). A copy that reached RESULTS with no "menu page" line
# (B3NATIVE_PAGE_LOG off) is not judged either: a FAIL, never an ok. Lines: "FAIL|NOTE <tab> <tag>: <what>"
results_press() {
  if grep -qa 'RESULTS up' "$1" && ! grep -qa 'menu page [0-9A-F]' "$1"; then printf 'FAIL\t%s: RESULTS reached but no page lines: not judged (B3NATIVE_PAGE_LOG off)\n' "$2"; return; fi
  awk -v t="$2" -v np="${RESULTS_NO_PRESS:-0}" '
    function shut(v, still) {
      if (k && dn) { b0 = k > dn ? k : dn; if (v - b0 > 1800) bad = bad " " b0 "+" v - b0 " (30 s from the press, everyone done)" still }
      else if (k) { if (v - k > 3000) bad = bad " " k "+" v - k " (50 s from the press: nobody all done, the countdown)" still }
      else if (!dn) { if (still != "") nj = nj " " o; else if (v - o > 7200) bad = bad " " o "+" v - o " (left on its own past the games 115 s)" }
      o = 0; k = 0; dn = 0 }
    match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
    /menu page [0-9A-F]+/ { match($0, /menu page [0-9A-F]+/); pg = substr($0, RSTART + 10, RLENGTH - 10)
      if (pg ~ /^01E95(950|858|8E0|968|95C)$/) { if (!o) { o = v; k = 0; dn = 0 } }   # (RESULTS and its own pages, as page_time)
      else if (o) shut(v, "")
      next }
    o && !k && /key (29|41) down/ { k = v }   # (Cross on To the room / Yes, or Esc: leaving it)
    o && !dn && /everyone done 1|RESULTS: EVERYONE FINISHED|card.EVERYONE FINISHED/ { dn = v }
    o && !dn && /RESULTS: THE RACE: [0-9]+ OF [0-9]+ FINISHED/ { split($0, q, /THE RACE: | OF | FINISHED/); if (q[3] > 0 && q[2] == q[3]) dn = v }
    END { if (o) shut(v, " (still up)")
          if (bad != "") printf "FAIL\t%s: RESULTS still up long after a press on it (VBlank+VBlanks):%s\n", t, bad
          if (nj != "") printf "%s\t%s: RESULTS from VBlank%s with no press and nobody all done: not judged%s\n", (np == 1 ? "NOTE" : "FAIL"), t, nj, (np == 1 ? " (a step where nobody presses)" : "") }' "$1"
}
# player_start <joiner's log> <host's log> <host's tag> <who>: TH_QUICK=2 judged by what the player gets, whatever the log
# skipped -- the second host's Start to his race within 700 VBlanks (no delay: about 440), the start's message on the
# joiner ahead of the start, the pre-race band on both, the host's car on in her race; TH_NODROP=1 (no delay): no message
# dropped as older at all, big or small
player_start() {
  awk 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 } /the ROOM: Start anyway \(not ready|the ROOM: Start \(Space\)/ && !f { f = v } /the race.s start: [0-9.]* s from now/ && !r { r = v }
       END { if (!f || !r) print "  FAIL '"$4"': the second host started no race"; else print ((r - f <= 700) ? "  ok   " : "  FAIL ") "'"$4"': his first Start to the race " r - f " VBlanks (700 at most)" }' "$2"
  early "$4 (her start message)" "$1"
  for l in "$1" "$2"; do grep -qa 'the pre-race band up' "$l" && echo "  ok   $4: the pre-race band on $(basename $(dirname $l))" || echo "  FAIL $4: no pre-race band on $(basename $(dirname $l))"; done
  grep -qa "remote car 0: the game.s physics on" "$1" && echo "  ok   $4: the host's car on in her race" || echo "  FAIL $4: the host's car never on in her race"
  if [ "${TH_NODROP:-0}" = 1 ]; then local n; n=$(grep -ac "$DROP_RE" "$1"); [ "$n" = 0 ] && echo "  ok   $4: no message dropped as older at all (no delay)" || echo "  FAIL $4: $n message(s) dropped as older with no delay"; fi
}
# second_drops <log> <who>: TH_EXPECT_DROPS=1 (the build without the cure): at least one message dropped as older after
# the first host's goodbye, else the case was not met -- the two clocks not far enough apart
second_drops() {
  [ "${TH_EXPECT_DROPS:-0}" = 1 ] || return 0
  local n; n=$(awk '/a message: "Ben left/ { f = 1 } f && /the reliable-message filter dropped one as older/ && match($0, /\(-?[0-9]+ apart/) { d = substr($0, RSTART + 1, RLENGTH - 7) + 0; if (d < 0) d = -d; if (d >= 300) n++ } END { print n + 0 }' "$1")
  [ "$n" -gt 0 ] && echo "  note $2: $n message(s) of the second host dropped as older (the fault shown)" || echo "  FAIL $2: the case was not met: no message of the second host dropped as older (the clocks too close, or the stamps past half the circle)"
}
TH_JOIN="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (the hub's FIND GAMES, NEARBY, the pick, the car)
H_TOP="82,+50:82,+50:82,+50:82,+50:82,+50:82"   # (six Ups: the hub's first row -- also set with the hand set below)
TH_JOIN2="300:$H_TOP,+100:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (the same from wherever the hub's row was left)
if want twohosts; then
  echo "== twohosts. Ann with two hosts in turn: Ben's game (his clock high), one lap, his RESULTS Leave (no new game: Ann to her hub); Ben's program then ended (one machine has one LAN beacon port: two players on two PCs each have their own) and Max's started, his game (his clock far lower), one lap, RESULTS, To the room -- the second as quick as the first, nothing dropped as older"
  # (TH_QUICK=1: the front end only, to find a fault in minutes -- Ben leaves his ROOM with Ann in it instead of racing,
  #  and the step ends with Ann in Max's ROOM)
  # (TH_QUICK=2: the same front end, then Max's Start -- again every 20 s while none begins -- and the run ended 30 s
  #  into his race: the case of a host's game left before its race, then another host's)
  if [ "${TH_QUICK:-0}" = 2 ]; then BK1="file=$SIGW/th-ann-room:300:41,ask:300:29"; AK2=""; MK2=",file=$SIGW/th-ann-room2:300:44,ask:300:29$(start_again th_max th 30)"; TV=90000
  elif [ "${TH_QUICK:-0}" = 1 ]; then BK1="file=$SIGW/th-ann-room:300:41,ask:300:29"; AK2=""; MK2=""; TV=45000
  else BK1="file=$SIGW/th-ann-room:300:44,ask:300:29,results:900:41"; AK2="results:900:29"; MK2=",file=$SIGW/th-ann-room2:300:44,ask:300:29,results:900:29"; TV=${TH_VBLANKS:-110000}; fi
  # (TH_RETRY=1, the build without the cure: Max's Start again every 20 s, 30 times, while no race begins -- and no To the
  #  room after it: the key groups run in order)
  [ "${TH_RETRY:-0}" = 1 ] && [ "${TH_QUICK:-0}" != 1 ] && { MK2=",file=$SIGW/th-ann-room2:300:44,ask:300:29$(start_again th_max th 30)"; TV=${TH_VBLANKS:-150000}; }
  copy th_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/th-ben-room:$TH_JOIN,message:300:29,file=$SIGW/th-max-room:$TH_JOIN2,$AK2" "" $TV &
  P1=$!; on_hub th_ann; sig th_ann 'the ROOM screen up' th-ann-room
  copy th_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 ${TH_BEN_ENV:-} B3NATIVE_KEYS_ON=$QM_CREATE,$BK1" "" ${TH_BEN_VBLANKS:-90000} &
  P2=$!; sig th_ben 'the ROOM screen up' th-ben-room
  # (Ann's hub after Ben's game: "Ben left, so the game ended." over it until her OK -- the HUB itself opens after; then
  #  Ben's program ended, marked as wanted, and Max's started)
  sig_after th_ann "Ben left|the host.s room left" 'the HUB screen opened' th-ann-back
  waitsig th-ann-back; sleep 3
  for pid in $(pgrep -f "offscreen-live $OUT/th_ben/shots" 2>/dev/null); do
    ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/th_ben/killed" && echo "  (Ben's native_play $pid ended: Max's starts)"
  done
  wait $P2
  copy th_max "$MAX B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_TEST_LAPS=1 ${TH_MAX_ENV:-} B3NATIVE_KEYS_ON=$QM_CREATE$MK2" "" ${TH_VBLANKS:-60000} &
  P3=$!; sig th_max 'the ROOM screen up' th-max-room; sig th_ann 'the ROOM screen up' th-ann-room2 2
  { [ "${TH_RETRY:-0}" = 1 ] || [ "${TH_QUICK:-0}" = 2 ]; } && start_again_watch th_max th 30
  [ "${TH_QUICK:-0}" = 2 ] && { waitsig th-ann-room2; quick_end th_max th_ann th_max; }
  if [ "${TH_QUICK:-0}" = 1 ]; then
    waitsig th-ann-room2; sleep 20
    for t in th_ann th_max; do for pid in $(pgrep -f "offscreen-live $OUT/$t/shots" 2>/dev/null); do ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/$t/killed"; done; done
  fi
  wait $P1 $P3; sig_end
  L=$OUT/th_ann/native_play.log
  [ -f "$OUT/th_ben/killed" ] && echo "  ok   ben: his program ended after his game, Max's started" || echo "  FAIL ben: his program never ended (the case did not run)"
  ok $OUT/th_max/native_play.log 'the LAN beacon open (port '"$BEACON"')' "max: his game seen on the LAN (the beacon his)"
  [ "$(grep -ac 'the ROOM screen up' $L)" -ge 2 ] && echo "  ok   ann: in Max's ROOM" || echo "  FAIL ann: never in Max's ROOM"
  [ "${TH_QUICK:-0}" = 2 ] && { start_again_end th_max th; player_start $L $OUT/th_max/native_play.log th_max "ann (Max's game)"; }
  if [ "${TH_QUICK:-0}" = 0 ]; then
    ok $OUT/th_ben/native_play.log 'RESULTS: Leave' "ben: his RESULTS left (no new game)"
    hub_after $L 'a message: "Ben left' "ann: on her own hub after Ben's game"   # (Ben's goodbye: her last race's records are Max's game's)
    two_games $L ann "Max"
    if [ "${TH_RETRY:-0}" = 1 ]; then start_again_end th_max th
    else for w in ann max; do [ "$(grep -ac 'the ROOM screen up' $OUT/th_$w/native_play.log)" -ge $([ $w = ann ] && echo 3 || echo 2) ] && echo "  ok   $w: back in Max's ROOM after RESULTS" || echo "  FAIL $w: not back in Max's ROOM after RESULTS"; done; fi
  fi
  second_drops $L ann
  for w in ann ben max; do drops $OUT/th_$w/native_play.log $w; done
fi
if want hostback; then
  echo "== hostback. Ann with the same host twice: Ben's game (his clock high), one lap, his RESULTS Leave; Ben's program ended and started again (a new process, its own clock again), his new game; Ann, still running, joins it by his code -- one lap, RESULTS, To the room, as quick as the first, nothing dropped as older"
  dht_node "$OUT/dht_node_hb.log"
  DHTENV="B3NATIVE_ONLINE_DHT=1 B3NATIVE_ONLINE_DHT_BOOT=$LAN:$DHTP B3NATIVE_ONLINE_DHT_PRIVATE=1 B3NATIVE_ONLINE_DHT_LOG=1"
  copy hb_ann "$ANN $DHTENV B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_UI_TYPED=$BEN_CODE B3NATIVE_KEYS_ON=file=$SIGW/hb-ben1-room:$TH_JOIN,message:300:29,file=$SIGW/hb-ben2-room:300:$H_TOP,+100:81,+50:81,+50:81,+200:29,keypad:300:40,car-select:60:29$([ "${TH_QUICK:-0}" = 2 ] || echo ,results:900:29)" "" ${TH_VBLANKS:-120000} &
  P1=$!; on_hub hb_ann; sig hb_ann 'the ROOM screen up' hb-ann-room
  # (TH_QUICK=2: Ben's first game left from his ROOM with Ann in it, before any race; his new program's Start, again every
  #  20 s while none begins, and the run ended 30 s into that race)
  B1K="file=$SIGW/hb-ann-room:300:44,ask:300:29,results:900:41"; [ "${TH_QUICK:-0}" = 2 ] && B1K="file=$SIGW/hb-ann-room:300:41,ask:300:29"
  copy hb_ben1 "$BEN $DHTENV B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 ${TH_BEN_ENV:-} B3NATIVE_KEYS_ON=$QM_CREATE,$B1K" "" ${TH_BEN_VBLANKS:-90000} &
  P2=$!; sig hb_ben1 'the ROOM screen up' hb-ben1-room
  # (Ben's program ended once he is on his hub after the race -- killed, so its end is marked as wanted; his game had
  #  ended with his Leave, so Ann is on her hub already)
  if [ "${TH_QUICK:-0}" = 2 ]; then sig_after hb_ann "Ben left|the host.s room left" 'the HUB screen opened' hb-ben1-hub
  else sig_after hb_ben1 'records: this race' 'online guard: mark hub at VBlank' hb-ben1-hub; fi
  waitsig hb-ben1-hub; sleep 5
  for pid in $(pgrep -f "offscreen-live $OUT/hb_ben1/shots" 2>/dev/null); do
    ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/hb_ben1/killed" && echo "  (Ben's first native_play $pid ended: a new one starts)"
  done
  wait $P2
  B2K="file=$SIGW/hb-ann-room2:300:44,ask:300:29,results:900:29"
  { [ "${TH_RETRY:-0}" = 1 ] || [ "${TH_QUICK:-0}" = 2 ]; } && B2K="file=$SIGW/hb-ann-room2:300:44,ask:300:29$(start_again hb_ben2 hb 30)"
  copy hb_ben2 "$BEN $DHTENV B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 ${TH_BEN2_ENV:-} B3NATIVE_KEYS_ON=$QM_CREATE,$B2K" "" ${TH_VBLANKS:-90000} &
  P3=$!; sig hb_ben2 'QUICK MATCH: an Anyone game made' hb-ben2-room; sig hb_ann 'the ROOM screen up' hb-ann-room2 2
  { [ "${TH_RETRY:-0}" = 1 ] || [ "${TH_QUICK:-0}" = 2 ]; } && start_again_watch hb_ben2 hb 30
  [ "${TH_QUICK:-0}" = 2 ] && { waitsig hb-ann-room2; quick_end hb_ben2 hb_ann hb_ben2; }
  wait $P1 $P3; sig_end; [ -n "$NODE" ] && kill $NODE 2>/dev/null
  L=$OUT/hb_ann/native_play.log
  [ "${TH_QUICK:-0}" = 2 ] || ok $OUT/hb_ben1/native_play.log 'RESULTS: Leave' "ben: his RESULTS left (no new game)"
  [ -f "$OUT/hb_ben1/killed" ] && echo "  ok   ben: his first program ended, a new one started" || echo "  FAIL ben: his first program never ended (the case did not run)"
  hub_after $L 'a message: "Ben left' "ann: on her own hub after Ben's first game"
  [ "${TH_QUICK:-0}" = 2 ] || two_games $L ann "Ben again, a new process"
  [ "${TH_QUICK:-0}" = 2 ] && player_start $L $OUT/hb_ben2/native_play.log hb_ben2 "ann (Ben's new game)"
  if [ "${TH_RETRY:-0}" = 1 ] || [ "${TH_QUICK:-0}" = 2 ]; then start_again_end hb_ben2 hb
  else for w in ann ben2; do [ "$(grep -ac 'the ROOM screen up' $OUT/hb_$w/native_play.log)" -ge $([ $w = ann ] && echo 3 || echo 2) ] && echo "  ok   $w: back in the ROOM after RESULTS" || echo "  FAIL $w: not back in the ROOM after RESULTS"; done; fi
  second_drops $L ann
  for w in ann ben1 ben2; do drops $OUT/hb_$w/native_play.log $w; done
fi
if want sq; then
  echo "== sq. a join during the open question: Ben with Ann in his ROOM (not ready) presses Start, \"Start anyway?\" open; Max joins while it is open and stays on his car select; Ben's Yes 3 s after Max's car select came up -- the game's start refused and said (a car not chosen: Max), not a silent refusal; Ben's OK, his Start again once Max is in the ROOM, the race for all three"
  SQJ="120:81,+50:81,+150:29,games:300:21,+300:29"   # (FIND GAMES, NEARBY, the pick)
  copy sq_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_KEYS_ON=file=$SIGW/sq-ben-room:$SQJ,car-select:60:29" "" ${SQ_VBLANKS:-70000} &
  P1=$!; on_hub sq_ann; sig sq_ann 'the ROOM screen up' sq-ann-room
  copy sq_max "$MAX B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=file=$SIGW/sq-ben-asked:$SQJ,car-select:900:29" "" ${SQ_VBLANKS:-70000} &
  P3=$!; on_hub sq_max; sig sq_max 'car series: car select page up' sq-max-car; sig sq_max 'the ROOM screen up' sq-max-room
  copy sq_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/sq-ann-room:300:44,file=$SIGW/sq-max-car:180:29,message:300:29,file=$SIGW/sq-max-room:300:44,ask:300:29" "" ${SQ_VBLANKS:-70000} &
  P2=$!; sig sq_ben 'the ROOM screen up' sq-ben-room; sig sq_ben 'the ROOM: Start asked' sq-ben-asked
  wait $P1 $P2 $P3; sig_end
  LB=$OUT/sq_ben/native_play.log LM=$OUT/sq_max/native_play.log
  ok $LB 'a message (a question): "Not everyone is ready' "ben: the question open (Ann not ready)"
  ok $LM 'car series: car select page up' "max: joined while it was open, on his car select"
  ok $LB "the ROOM: Start .* refused: the game's own conditions (a car not chosen: Max" "ben: the game's start refused for Max's car, and logged why"
  ok $LB 'a message: "Max is still choosing a car' "ben: told why (\"Max is still choosing a car. ...\")"
  echo "  note ben: $(grep -ao 'a message: "Max is still choosing a car[^"]*"' $LB | head -1)"
  none $LB 'the ROOM: Start asked' 'the game refused the start \(mode 17 -> 12\)$' "ben: no silent refusal"
  for w in ben ann max; do grep -qa "the race's start" $OUT/sq_$w/native_play.log && echo "  ok   $w: the race began after Ben's second Start" || echo "  FAIL $w: no race began"; done
  # (the order: Max's car select up, then Ben's Yes, then the refusal said; Max's car after it)
  awk 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 } /Start anyway \(not ready/ && !y { y = v } /refused: the game.s own conditions/ && !r { r = v } END {
       printf "  note ben: Yes at %d, refusal said at %d (%d VBlanks)\n", y, r, r - y }' $LB
fi
if want s6; then
  echo "== s6. six players in one game: Ben's QUICK MATCH game (six seats), Ann, Max, Cal, Dee and Eve join it in turn (FIND GAMES, NEARBY); one lap, the game's traffic, the AI on all six -- every copy to RESULTS and back to the ROOM, six at the start, the places the same on every copy"
  # (six copies at once: run it alone, as two b3slot triples. Cal, Dee and Eve on their own ports, BASE+60/70/80; their
  #  keys made by a first run of their own when missing)
  for w in cal dee eve; do eval "P_$w=\$((BASE + $( case $w in cal) echo 60;; dee) echo 70;; eve) echo 80;; esac )))"; done
  six_env() { local p; eval "p=\$P_$1"; echo "B3NATIVE_ONLINE_NAME=$(echo $1 | sed 's/./\U&/') B3NATIVE_ONLINE_PORT=$p B3NATIVE_ONLINE_KEY_DIR=$K/$1 B3NATIVE_ONLINE_DHT=0"; }
  if [ ! -s "$K/cal/player_key.txt" ] || [ ! -s "$K/dee/player_key.txt" ] || [ ! -s "$K/eve/player_key.txt" ]; then
    for w in cal dee eve; do copy keys_$w "$(six_env $w)" "" 19000 & done; wait
  fi
  JS="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  prev=ben; PS=""
  for w in ann max cal dee eve; do
    case $w in ann) e="$ANN" ;; max) e="$MAX" ;; *) e="$(six_env $w)" ;; esac
    copy s6_$w "$e B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_PAGE_LOG=1 B3NATIVE_KEYS_ON=file=$SIGW/s6-$prev-room:$JS,results:900:29" "" ${RACE_VBLANKS:-80000} &
    PS="$PS $!"
    [ $w = ann ] && { copy s6_ben "$BEN B3NATIVE_PAGE_LOG=1 B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/s6-eve-room:300:44,ask:300:29,results:900:29" "" ${RACE_VBLANKS:-80000} &
                      PS="$PS $!"; sig s6_ben 'the ROOM screen up' s6-ben-room; }
    on_hub s6_$w; sig s6_$w 'the ROOM screen up' s6-$w-room
    prev=$w
  done
  wait $PS; sig_end
  ok $OUT/s6_ben/native_play.log 'the race.s send gap [0-9]* frames (6 players' "six players at the start"
  for w in ben ann max cal dee eve; do
    L=$OUT/s6_$w/native_play.log
    [ "$(grep -ac 'records: this race' $L)" -ge 1 ] && echo "  ok   $w: the race to its finish" || echo "  FAIL $w: no race finished"
    [ "$(grep -ac 'the ROOM screen up' $L)" -ge 2 ] && echo "  ok   $w: back in the ROOM after RESULTS" || echo "  FAIL $w: never back in the ROOM after RESULTS ($(grep -ac 'the ROOM screen up' $L) ROOM(s))"
    page_time $L $w
  done
  # (the finishing order, names only, as each copy's last full standings show it)
  st() { grep -a 'RESULTS standings:' "$OUT/s6_$1/native_play.log" | grep -v ' lap \| left' | tail -1 | sed 's/.*RESULTS standings: //; s/ finished [0-9:.]*//g'; }
  sb=$(st ben); bad=""
  for w in ann max cal dee eve; do [ "$(st $w)" = "$sb" ] || bad="$bad $w('$(st $w)')"; done
  [ -n "$sb" ] && [ -z "$bad" ] && echo "  ok   the places agree on all six ($sb)" || echo "  FAIL the places differ: ben '$sb',$bad"
fi
# rr3 (2026-12-24, menus' cases): Road Rage with three copies -- two BLUE (Ben, Max) and one RED (Ann), the AI driving all
# three, Ben out early by the game's own time-out (B3NATIVE_RR_TEST_TIME_LIMIT=30, --strict only).
#   rr3a: Max finishes late -- Ben sees it open first, then all three the same decision, BLUE;
#   rr3b: as a, Ben's RESULTS Leave (no new game) while Max still drives -- Ann and Max decided BLUE after Max's finish;
#   rr3c: Max's program closed while he drives -- never BLUE, nothing wrong kept
# (needs the merged build: the time limit's switch, the decided line, Road Rage's own table)
rr3_case() {   # rr3_case <a|b|c>
  local n=rr3$1 MXR="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM" RR="B3NATIVE_ONLINE_TEST_MODE=1"
  local JR="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  # (the teams: Ben and Max BLUE, Ann RED -- SWITCH TEAMS, the ROOM's OPTIONS' second row in Road Rage (27, one down,
  #  Enter), taken by a joiner whose team, settled (her room + 600 VBlanks: the game turns a joiner RED after its car), is
  #  the wrong one; Ben's Start once both are settled. menus' spec, section 0)
  local SW="60:27,room-options:300:81,+60:40"
  local BK="$QM_CREATE,file=$SIGW/$n-teams-set:180:44,ask:300:29"
  [ $1 = b ] && BK="$BK,results:600:41"   # (Esc on his RESULTS: Leave, no new game, Max still driving)
  copy ${n}_ann "$ANN $RR B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/$n-ben-room:$JR,file=$SIGW/$n-ann-switch:$SW" "" 90000 &
  local P1=$!; on_hub ${n}_ann; sig ${n}_ann 'the ROOM screen up' $n-ann-room
  copy ${n}_max "$MXR $RR B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/$n-ann-room:$JR,file=$SIGW/$n-max-switch:$SW" "" 90000 &
  local P3=$!; on_hub ${n}_max; sig ${n}_max 'the ROOM screen up' $n-max-room
  # (the teams watched: each joiner's team line 10 s (600 VBlanks, paced) after its room; the wrong one switched; the
  #  teams set once both are -- a switch's "the ROOM: SWITCH TEAMS" line, or none needed -- plus 5 s)
  ( team_of() { grep -a "the ROOM: this player's team" "$OUT/${n}_$1/native_play.log" 2>/dev/null | tail -1 | grep -o 'BLUE\|RED'; }
    room_up() { grep -qa 'the ROOM screen up' "$OUT/${n}_$1/native_play.log" 2>/dev/null; }
    for i in $(seq 1 2400); do room_up ann && room_up max && break; sleep 0.5; done
    sleep 10
    wa="" wm=""
    [ "$(team_of ann)" = BLUE ] && { : > "$SIGD/$n-ann-switch"; wa=ann; }
    [ "$(team_of max)" = RED ] && { : > "$SIGD/$n-max-switch"; wm=max; }
    # (a switch not needed -- the game's own balancing put the player on the wanted side: its key groups never fire, so
    #  the groups before it are all this copy needs; the teams as the race starts are checked below either way)
    for w in ann max; do
      case " $wa $wm " in *" $w "*) continue ;; esac
      before=$(tr ',' '\n' < "$OUT/${n}_$w.keys" 2>/dev/null | grep -v '^+' | grep -n -- "-$w-switch" | head -1 | cut -d: -f1)
      [ -n "$before" ] && echo "$((before - 1)) the team switch not needed (the game's own balancing: $(team_of $w))" > "$OUT/${n}_$w/keys_unneeded"
    done
    for w in $wa $wm; do for i in $(seq 1 120); do grep -qa 'the ROOM: SWITCH TEAMS' "$OUT/${n}_$w/native_play.log" && break; sleep 0.5; done; done
    sleep 5
    echo "  (the teams: ann $(team_of ann), max $(team_of max); switched: ${wa:-} ${wm:-})"
    : > "$SIGD/$n-teams-set" ) &
  local PT=$!
  copy ${n}_ben "$BEN $RR B3NATIVE_RR_TEST_TIME_LIMIT=30 B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$BK" "" 90000 &
  local P2=$!; sig ${n}_ben 'the ROOM screen up' $n-ben-room
  local PK=""
  if [ $1 = c ]; then   # (Max's program closed on Ben's first own table + 600 VBlanks: 10 s, paced)
    ( L="$OUT/${n}_ben/native_play.log"
      for i in $(seq 1 4800); do [ -f "$L" ] && grep -qa "Road Rage's own table" "$L" && break; sleep 0.25; done
      sleep 10
      for pid in $(pgrep -f "offscreen-live $OUT/${n}_max/shots" 2>/dev/null); do
        ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/${n}_max/killed" && echo "  (Max's native_play $pid closed)"
      done ) &
    PK=$!
  fi
  wait $P1 $P2 $P3; [ -n "$PK" ] && wait $PK 2>/dev/null; wait $PT 2>/dev/null; sig_end
  local LA=$OUT/${n}_ann/native_play.log LB=$OUT/${n}_ben/native_play.log LM=$OUT/${n}_max/native_play.log w L
  # 0. the teams: two BLUE (Ben, Max), one RED (Ann)
  local tl; tl=$(grep -a 'Road Rage: the teams taken (after the game set them)' $LB | head -1)
  [ -n "$tl" ] && [ "$(echo "$tl" | grep -o 'BLUE' | wc -l)" = 2 ] && [ "$(echo "$tl" | grep -o 'RED' | wc -l)" = 1 ] \
    && echo "  ok   ben ($n): the teams two BLUE, one RED" || echo "  FAIL ben ($n): the teams not two BLUE and one RED: '${tl#*: }' (the cases need Max BLUE)"
  # (each copy's own team as its race starts -- the game itself moves a joiner to the smaller team, so who is RED is
  #  the watcher's switching, not the order of joining: the lines below name Ann RED, Ben and Max BLUE, so check it)
  for w in ben:BLUE ann:RED max:BLUE; do
    t=$(awk '/the ROOM: this player.s team/ { match($0, /team (BLUE|RED)/); t = substr($0, RSTART + 5, RLENGTH - 5) }
             /Road Rage: the teams and the decided answer cleared \(the race stage begins\)/ { print t; exit }' $OUT/${n}_${w%:*}/native_play.log 2>/dev/null)
    [ "$t" = "${w#*:}" ] && echo "  ok   ${w%:*} ($n): ${w#*:} as the race starts" || echo "  FAIL ${w%:*} ($n): ${t:-no team} as the race starts (${w#*:} wanted: the lines below name the teams by player)"
  done
  grep -qa "CHECK: Road Rage's heading" $LA $LB $LM && echo "  FAIL $n: a CHECK on Road Rage's heading" || echo "  ok   $n: no CHECK on Road Rage's heading"
  case $1 in
    a)
      ok $LB 'TEST: this BLUE car.s time limit 30.0 s' "ben ($n): his time limit cut"
      awk '/Road Rage.s own table \(heading (900|620)/ && !d { o = 1 } /Road Rage: decided/ { d = 1 } END { print (o ? "  ok  " : "  FAIL") " ben (rr3a): open first (heading 900 or 620 before the decision)" }' $LB
      for w in ben ann max; do
        L=$OUT/${n}_$w/native_play.log
        c=$(grep -ac 'Road Rage: decided BLUE (kept; a player who left took part: no)' $L); [ "$c" = 1 ] && echo "  ok   $w ($n): decided BLUE once" || echo "  FAIL $w ($n): decided BLUE $c time(s) (once wanted)"
      done
      for w in ben max; do after $OUT/${n}_$w/native_play.log 'Road Rage: decided BLUE' "Road Rage's own table (heading 876" "$w ($n): YOU WON after it"; done
      after $LA 'Road Rage: decided BLUE' "Road Rage's own table (heading 877" "ann ($n): YOU LOST after it" ;;
    b)
      ok $LB 'RESULTS: Leave, no new game: the players told' "ben ($n): Leave, no new game"
      none $LB 'the ROOM screen up' 'Road Rage: decided' "ben ($n): no decision of his (he left before it)"
      for w in ann max; do
        L=$OUT/${n}_$w/native_play.log
        c=$(grep -ac 'Road Rage: decided BLUE (kept; a player who left took part: no)' $L); [ "$c" = 1 ] && echo "  ok   $w ($n): decided BLUE once" || echo "  FAIL $w ($n): decided BLUE $c time(s) (once wanted)"
      done
      after $LM 'Road Rage: decided BLUE' "Road Rage's own table (heading 876" "max ($n): YOU WON"
      after $LA 'Road Rage: decided BLUE' "Road Rage's own table (heading 877" "ann ($n): YOU LOST" ;;
    c)
      for w in ben ann; do
        L=$OUT/${n}_$w/native_play.log
        if grep -qa 'Road Rage: decided BLUE' $L || grep -qa 'Road Rage: decided RED (kept; a player who left took part: no)' $L; then echo "  FAIL $w ($n): a decision kept that a player who left took part in: $(grep -a 'Road Rage: decided' $L | head -1 | cut -c1-120)"
        else echo "  ok   $w ($n): no decision, or RED with the one who left taking part"; fi
      done ;;
  esac
  for w in ben ann max; do grep -a "Road Rage decided" $OUT/${n}_$w/native_play.log | head -2 | sed "s/^/  note $w ($n) records: /" | cut -c1-160; done
}
for c in a b c; do
  # (the steps named here, for STEPS' own check of the names: want rr3a, want rr3b, want rr3c)
  if want rr3$c; then echo "== rr3$c. Road Rage, three copies, two BLUE ($c)"; rr3_case $c; fi
done

# tc3 (mods, onlrecords, 2026-12-24): Team Crush with three copies, one leaving after a round -- for online's
# online_pkgcheck.sh, beside rr3 (it uses rr3's names: $ANN $BEN $K $PM $QM_CREATE $SIGW, copy / on_hub / sig /
# sig_end / ok). Ben hosts; Ann and Max join (FIND GAMES, NEARBY, as rr3). Every copy holds Cross from the pre-race
# band to the score page (the Crash modes: a car the AI drives records no crash). Round 1: all three crash; Max's
# program closed 10 s after his own line is written (he left after a round). Ben's Next Round (+570 after his score
# page); round 2: Ben and Ann; Ben's Quit To Lobby (+570 after its score page).
# Wanted: one Team Crush line a game in each file, all three players in it (one who left after a round stays: no name
# missing), the same total on Ben's and Ann's at each write, the line updated (not a second one) after round 2.
tc3_case() {
  # (Team Crush is two players, as the original has it -- mods' change: CREATE GAME's seats locked at 2 for it, the
  #  seats from the mode under TEST_MODE too. So: Ben and Ann the game's two, two rounds, the records; Max, the third,
  #  finds the game in FIND GAMES full: his Enter joins nothing. With two players both copies' totals agree each round)
  local n=tc3 MXR="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM" TC="B3NATIVE_ONLINE_TEST_MODE=2"
  local JR="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  local JF="120:81,+50:81,+150:29,games:300:29"   # (FIND GAMES, its ALL tab, his Enter on the game: a full game's join never comes to a car)
  local HOLD="band:300:29:1,crash-score:30:29:0"                           # (Cross held through the round)
  # (Ben's START only once Max's Enter has been judged: a game being raced is not listed -- its host no longer answers the
  #  LAN asks while it loads and races -- so the case is a full game still waiting in its ROOM)
  local BK="$QM_CREATE,file=$SIGW/$n-max-judged:300:44,ask:300:29,$HOLD,+570:29,$HOLD,+570:42"
  copy ${n}_ann "$ANN $TC B3NATIVE_TEST_AI_DRIVER=0 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/$n-ben-room:$JR,$HOLD,$HOLD" "" 90000 &
  local P1=$!; on_hub ${n}_ann; sig ${n}_ann 'the ROOM screen up' $n-ann-room
  copy ${n}_ben "$BEN $TC B3NATIVE_ONLINE_DHT=0 B3NATIVE_TEST_AI_DRIVER=0 PACE_FROM=19000 B3NATIVE_KEYS_ON=$BK" "" 90000 &
  local P2=$!; sig ${n}_ben 'the ROOM screen up' $n-ben-room
  copy ${n}_max "$MXR $TC B3NATIVE_TEST_AI_DRIVER=0 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/$n-ann-room:$JF" "" 40000 &
  local P3=$!; sig ${n}_max "a game that can't be joined" $n-max-judged
  wait $P1 $P2 $P3; sig_end
  local LA=$OUT/${n}_ann/native_play.log LB=$OUT/${n}_ben/native_play.log LM=$OUT/${n}_max/native_play.log w L F c
  ok $LB 'the ROOM screen: PLAYERS  1 / 2' "ben ($n): his Team Crush game has two seats"
  ok $LA 'the ROOM screen: PLAYERS  2 / 2' "ann ($n): her ROOM 2 / 2 (her host's seats)"
  ok $LM 'FIND GAMES (screen): 1 games' "max ($n): the full game listed"
  after $LM 'FIND GAMES (screen): 1 games' "sound none (FIND GAMES (screen): a game that can't be joined)" "max ($n): his Enter on it: no sound (full)"
  none $LM 'FIND GAMES .screen.: 1 games' 'FIND GAMES .screen.: joining|<- gjoi|the ROOM screen up' "max ($n): no join began"
  none $LB 'QUICK MATCH: an Anyone game made' ':'"$PM"' is Max' "ben ($n): Max never in his game"
  for w in ben ann; do
    L=$OUT/${n}_$w/native_play.log
    ok $L "records: Team Crush: the score page's total [0-9]*, the players .* recorded" "$w ($n): the game's line written"
    ok $L "records: Team Crush: the score page's total [0-9]*, the players .* the game's line updated" "$w ($n): updated after round 2"
    grep -qa "records: Team Crush: .*alone: not recorded" $L && echo "  FAIL $w ($n): a line not recorded (alone)" || echo "  ok   $w ($n): never alone"
    F=$K/$w/online_records.txt
    c=$(grep -c ' mode=5 ' $F 2>/dev/null); [ "$c" = 1 ] && echo "  ok   $w ($n): one Team Crush line in the file" || echo "  FAIL $w ($n): $c Team Crush line(s) in the file (one wanted)"
  done
  # (two players: each round's total the same on both copies)
  local tb ta; tb=$(grep -ao "records: Team Crush: the score page's total [0-9]*" $LB | awk '{print $NF}' | tr '\n' ' ')
  ta=$(grep -ao "records: Team Crush: the score page's total [0-9]*" $LA | awk '{print $NF}' | tr '\n' ' ')
  [ -n "$tb" ] && [ "$tb" = "$ta" ] && echo "  ok   $n: the same totals on Ben's and Ann's ($tb)" || echo "  FAIL $n: the totals differ: ben '$tb', ann '$ta'"
}
if want tc3; then echo "== tc3. Team Crush, two players (its seats): two rounds and the records; a third finds it full"; tc3_case; fi

if want dropload; then
  # (the null-pointer review's 44d, 2026-12-23: a copy that drops out while the race loads -- its process killed,
  #  not a polite leave -- at the load's start, in its middle, or just before the countdown; first a joiner, then the
  #  host. The others race on, or (the host gone) land on their own hub: no crash, no load that never ends)
  for who in ${DROP_WHOS:-ann ben}; do for at in ${DROP_ATS:-start mid count}; do
    t=dl_${who}_${at}
    echo "== dropload. three copies, $who's process killed $at of the race's load (Ben hosts; Ann and Max join)"
    MX="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM"
    copy ${t}_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/${t}-ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29" "" ${DROP_VBLANKS:-50000} &
    P1=$!; on_hub ${t}_ann; sig ${t}_ann 'the ROOM screen up' ${t}-ann-room
    copy ${t}_max "$MX B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/${t}-ann-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29" "" ${DROP_VBLANKS:-50000} &
    P3=$!; on_hub ${t}_max; sig ${t}_max 'the ROOM screen up' ${t}-max-room
    copy ${t}_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/${t}-max-room:300:44,ask:300:29" "" ${DROP_VBLANKS:-50000} &
    P2=$!; sig ${t}_ben 'the ROOM screen up' ${t}-ben-room
    # the drop: the victim's own load (its loading screen of kind 2, the track's), then its native_play killed (SIGKILL)
    ( L="$OUT/${t}_${who}/native_play.log"
      for i in $(seq 1 2400); do [ -f "$L" ] && grep -qa "${DROP_PAT_PRE:-loading screen up (kind 2)}" "$L" && break; sleep 0.25; done
      case $at in
        start) ;;
        mid) sleep 0.3 ;;
        count) for i in $(seq 1 400); do grep -qa 'loading screen gone after [0-9]* VBlanks.*fast loading' "$L" && break; sleep 0.05; done ;;
      esac
      for pid in $(pgrep -f "offscreen-live $OUT/${t}_${who}/shots" 2>/dev/null); do   # (the victim's native_play: its own shots folder)
        ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/${t}_${who}/killed" && echo "  ($who's native_play $pid killed $at of the load)"   # (its threads rename it: by its arguments)
      done ) &
    PK=$!
    wait $P1 $P2 $P3; wait $PK 2>/dev/null; sig_end
    for o in ann max ben; do
      [ $o = $who ] && continue
      L=$OUT/${t}_$o/native_play.log
      grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   $o: ran to its end (no crash)" || echo "  FAIL $o: no clean end ($(tail -1 $L | cut -c1-100))"
      if [ $who = ben ]; then   # (the host gone: each joiner out of the race to its own hub; "records: this race" is logged on a leave too)
        hub_after $L "$HOST_LOST" "$o: back on its own hub (the host gone)"
      else
        grep -qa 'RESULTS up' $L && echo "  ok   $o: raced on to RESULTS" || echo "  FAIL $o: no RESULTS (a load that never ended?)"
      fi
      n=$(grep -ac 'loading screen up (kind 2)' $L); g=$(grep -ac 'loading screen gone after' $L)
      [ "$g" -ge "$n" ] && echo "  ok   $o: every load ended ($n up, $g gone)" || echo "  FAIL $o: a load never ended ($n up, $g gone)"
    done
  done; done
fi
if want killhost; then
  # (the kill matrix, 2026-12-23: the host's process killed -- SIGKILL, not a leave -- once in each phase: its room with
  #  everyone in, the race's countdown, the race, RESULTS (three copies), the Crash score page and a rematch (two). The
  #  others never crash and end on their own hub)
  kill_at() {   # kill_at <tag> <pattern> [<seconds after>]: the tag's native_play killed once its log has the pattern
    ( L="$OUT/$1/native_play.log"
      for i in $(seq 1 4800); do [ -f "$L" ] && grep -qa "$2" "$L" && break; sleep 0.25; done
      [ -n "${3:-}" ] && sleep "$3"
      for pid in $(pgrep -f "offscreen-live $OUT/$1/shots" 2>/dev/null); do
        ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/$1/killed" && echo "  (the host's native_play $pid killed: $1)"
      done ) &
    PK=$!
  }
  survived() {   # survived <tag>...: each ran to its end and landed on its own hub
    local t   # (the phase loop's own t must outlive it: one_host reads it after)
    for t in "$@"; do
      L=$OUT/$t/native_play.log
      grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   $t: ran to its end (no crash)" || echo "  FAIL $t: no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-120))"
      hub_after $L "$HOST_LOST" "$t: back on its own hub (the host gone)"
    done
  }
  MX="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_PORT=$PM${PKG_MAX_EXTRA:+ $PKG_MAX_EXTRA}"

  for ph in ${KILL_PHASES:-room countdown race results crashpage rematch}; do
    t=kh_$ph
    echo "== killhost. the host's process killed: $ph"
    case $ph in
      room|countdown|race|results)
        copy ${t}_ann "$ANN B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/${t}-ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29" "" ${KILL_VBLANKS:-50000} &
        P1=$!; on_hub ${t}_ann; sig ${t}_ann 'the ROOM screen up' ${t}-ann-room
        copy ${t}_max "$MX B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/${t}-ann-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29" "" ${KILL_VBLANKS:-50000} &
        P3=$!; on_hub ${t}_max; sig ${t}_max 'the ROOM screen up' ${t}-max-room
        copy ${t}_ben "$BEN B3NATIVE_ONLINE_DHT=0 B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/${t}-max-room:300:44,ask:300:29" "" ${KILL_VBLANKS:-50000} &
        P2=$!; sig ${t}_ben 'the ROOM screen up' ${t}-ben-room
        case $ph in
          room) kill_at ${t}_ben 'the ROOM screen: PLAYERS  3' 2 ;;
          countdown) kill_at ${t}_ben 'the race.s start: [0-9.]* s from now' ;;
          race) kill_at ${t}_ben 'the race.s start: [0-9.]* s from now' 15 ;;
          results) kill_at ${t}_ben 'RESULTS up' 1 ;;
        esac
        wait $P1 $P2 $P3; wait $PK 2>/dev/null; sig_end
        survived ${t}_ann ${t}_max
        if [ $ph = race ]; then one_host ${t}_ann ${t}_max
        else echo "  note $ph: the port sends both survivors to their own lobby at once (no host to settle on)"; fi ;;
      crashpage|rematch)
        if [ $ph = crashpage ]; then
          COMMON="$COMMON B3NATIVE_ONLINE_TEST_MODE=2"
          ( race ${t} "" ) & PR=$!
          kill_at ${t}_ben 'the Crash score page: the game' 2
          COMMON="${COMMON% B3NATIVE_ONLINE_TEST_MODE=2}"
        else
          ( race ${t} "" ) & PR=$!
          kill_at ${t}_ben 'REMATCH: the same game made again' 1
        fi
        wait $PR; wait $PK 2>/dev/null
        survived ${t}_ann ;;
    esac
  done
fi
if want m6; then
  echo "== m6. a player leaves mid-race (Ann's copy ends ~30 s into the race, before Ben's finish; her link gone 10 s later): Ben's RESULTS shows her as left, never 'you' twice and never waited for"
  copy m6_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=car-select:60:29" "" ${M6_ANN_END:-26400} &
  P1=$!; on_hub m6_ann; sig m6_ann 'the ROOM screen up' m6-ann-room
  copy m6_ben "$BEN B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=$INV_KEYS,file=$SIGW/m6-ann-room:300:44,ask:300:29" "" ${RACE_VBLANKS:-80000} &
  P2=$!; wait $P1 $P2; sig_end; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  L=$OUT/m6_ben/native_play.log
  ok $L 'RESULTS up' "ben: RESULTS"
  ok $L 'RESULTS standings: .*Ann left' "ben: Ann shown as left"
  grep -a 'RESULTS standings:' $L | tail -1 | sed 's/^/  ben: /'
  grep -a 'RESULTS standings:' $L | tail -1 | grep -q 'Ben.*Ben' && echo "  FAIL ben listed twice" || echo "  ok   ben listed once"
fi
if want m7; then
  echo "== m7. the chat with a pad (d): Ann (a scripted pad) in the ROOM: R1 the chat keyboard, Cross on A, Right, Cross on b, Start sends -- Ben gets 'Ab'; Triangle in it gives up (never Leave)"
  copy m7_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 PACE_FROM=19000 B3NATIVE_TEST_PAD=xbox B3NATIVE_KEYS_ON=car-select:60:29,room:200:1034,chat-keys:60:1024,+30:1038,+30:1024,+30:1030,+200:1034,+60:1027 B3NATIVE_SHOTS_ON=chat-keys:40" "" 40000 &
  P1=$!; on_hub m7_ann; sig m7_ann 'the ROOM screen up' m7-ann-room
  copy m7_ben "$BEN B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA PACE_FROM=19000 B3NATIVE_KEYS_ON=$INV_KEYS" "" 36000 &
  P2=$!; wait $P1 $P2; sig_end; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  L=$OUT/m7_ann/native_play.log
  ok $L 'the ROOM: the chat keyboard (a pad)' "ann: R1, the chat keyboard"
  ok $L 'the chat keyboard: chat sent (2 bytes)' "ann: A, b, Start: sent"
  ok $OUT/m7_ben/native_play.log "the room's chat: a line from Ann (2 bytes)" "ben: Ann's line"
  [ "$(grep -ac 'the ROOM: the chat keyboard (a pad)' $L)" = 2 ] && echo "  ok   ann: R1 again, the keyboard again" || echo "  FAIL ann: the keyboard not opened twice"
  grep -aq 'the ROOM: leave\|Leave the game' $L && echo "  FAIL ann: Triangle in the chat keyboard left the room" || echo "  ok   ann: Triangle in the keyboard closed it (no Leave)"
fi
if want os; then
  echo "== os. the shot set (1080p, English): every online screen at its own moment -- shots only, no checks"
  # (single copies: the hub's screens, each from a fresh hub -- rows: QUICK MATCH, CREATE GAME, FIND GAMES, JOIN WITH CODE,
  #  FRIENDS, RECORDS; X: Options with MY PROFILE)
  os1() { RENDER_EXTRA="--size 1920x1080" copy "os_$1" "$2 B3NATIVE_KEYS_ON=$3 B3NATIVE_SHOTS_ON=$4" "" ${5:-24000}; }
  os1 hub "$MAX" "hub:600:27" "hub:120,options:120"
  os1 quick "$MAX" "hub:600:29" "ask:90"
  os1 create "$MAX" "hub:600:81,+300:29" "create:150"
  os1 find "$MAX" "hub:600:81,+50:81,+150:29" "find:240"
  os1 code "$MAX" "hub:600:81,+50:81,+50:81,+150:29" "keypad:120"
  os1 friends "$BEN" "hub:600:81,+50:81,+50:81,+50:81,+150:29" "friends:150"
  os1 records "$MAX" "hub:600:81,+50:81,+50:81,+50:81,+50:81,+150:29" "records:150"
  # (a pair: Ben invites Ann; the ROOM as Ann sees it, Ben's card on her, Start anyway?, the band, RESULTS, the chat
  #  keyboard on RESULTS -- a pad's R1)
  RENDER_EXTRA="--size 1920x1080" copy os_ann "$ANN B3NATIVE_ONLINE_TEST_ACCEPT=1 PACE_FROM=19000 B3NATIVE_KEYS_ON=car-select:60:29 B3NATIVE_SHOTS_ON=room:400,band:40" "" ${RACE_VBLANKS:-80000} &
  P1=$!; on_hub os_ann; sig os_ann 'the ROOM screen up' os-ann-room
  RENDER_EXTRA="--size 1920x1080" copy os_ben "$BEN B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_TEST_AI_DRIVER=1 B3NATIVE_TEST_PAD=xbox PACE_FROM=19000 B3NATIVE_KEYS_ON=$INV_KEYS,file=$SIGW/os-ann-room:400:81,+100:40,player:240:41,+300:44,ask:240:29,results:300:1034 B3NATIVE_SHOTS_ON=ask:90,player:120,ask:90,band:60,results:200,chat-keys:60" "" ${RACE_VBLANKS:-80000} &
  P2=$!; wait $P1 $P2; sig_end; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  for d in $OUT/os_*/; do n=$(ls "$d/shots" 2>/dev/null | wc -l); echo "  $(basename "$d"): $n shot(s) in $d/shots"; done
fi
if want os2; then
  echo "== os2. the shot set, part 2: RECORDS; a pair -- Ben makes his game in CREATE, Ann finds it in FIND GAMES -- the ROOM, Ben's card on Ann, Start anyway?, the band, RESULTS; the chat keyboard on RESULTS (a pad's R1)"
  RENDER_EXTRA="--size 1920x1080" copy os_records "$MAX B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+50:81,+50:81,+50:81,+150:29 B3NATIVE_SHOTS_ON=records:150" "" 24000
  OSB="$BEN B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0"
  OSA="$ANN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/os2-ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"
  RENDER_EXTRA="--size 1920x1080" copy os2_ben "$OSB B3NATIVE_KEYS_ON=$PC_ROOM,file=$SIGW/os2-ann-room:400:81,+100:40,player:240:41,+300:44,ask:240:29 B3NATIVE_SHOTS_ON=player:20,ask:20,band:30,results:100" "" ${RACE_VBLANKS:-80000} &
  P2=$!; sig os2_ben 'the ROOM screen up' os2-ben-room
  RENDER_EXTRA="--size 1920x1080" copy os2_ann "$OSA B3NATIVE_SHOTS_ON=games:30,room:200,band:30" "" ${RACE_VBLANKS:-80000} &
  P1=$!; sig os2_ann 'the ROOM screen up' os2-ann-room; wait $P1 $P2; sig_end
  # (the chat keyboard over RESULTS: a scripted pad's R1 well after RESULTS is up)
  RENDER_EXTRA="--size 1920x1080" copy os3_ben "$OSB B3NATIVE_TEST_PAD=xbox B3NATIVE_KEYS_ON=$PC_ROOM,file=$SIGW/os3-ann-room:400:44,ask:240:29,results:600:1034 B3NATIVE_SHOTS_ON=chat-keys:120" "" ${RACE_VBLANKS:-80000} &
  P2=$!; sig os3_ben 'the ROOM screen up' os2-ben-room-3
  RENDER_EXTRA="--size 1920x1080" copy os3_ann "${OSA//os2-ben-room/os2-ben-room-3}" "" ${RACE_VBLANKS:-80000} &
  P1=$!; sig os3_ann 'the ROOM screen up' os3-ann-room; wait $P1 $P2; sig_end
  for d in $OUT/os_records $OUT/os2_* $OUT/os3_*; do echo "  $(basename "$d"): $(grep -ac 'a shot asked on a moment' "$d/native_play.log") moment shot(s)"; done
fi
if want os4; then
  echo "== os4. retakes: JOIN WITH CODE (empty; half typed, keyboard prompts); the chat keyboard over RESULTS (pad prompts; keyboard prompts)"
  RENDER_EXTRA="--size 1920x1080" copy os4_code "$MAX B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+150:29 B3NATIVE_SHOTS_ON=keypad:120" "" 24000
  RENDER_EXTRA="--size 1920x1080" copy os4_code_kb "$MAX B3_PROMPT_DEVICE=keyboard B3NATIVE_ONLINE_UI_TYPED=JHB4 B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+150:29 B3NATIVE_SHOTS_ON=keypad:120" "" 24000
  OSB="$BEN B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_TEST_PAD=xbox"
  OSA="$ANN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/os4-ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"
  for v in pad kb; do
    E=""; [ $v = kb ] && E="B3_PROMPT_DEVICE=keyboard"
    RENDER_EXTRA="--size 1920x1080" copy os4_ben_$v "$OSB $E B3NATIVE_KEYS_ON=$PC_ROOM,file=$SIGW/os4-ann-room:400:44,ask:240:29,results:600:1034 B3NATIVE_SHOTS_ON=chat-keys:120" "" ${RACE_VBLANKS:-80000} &
    P2=$!; sig os4_ben_$v 'the ROOM screen up' os4-ben-room
    RENDER_EXTRA="--size 1920x1080" copy os4_ann_$v "$OSA" "" ${RACE_VBLANKS:-80000} &
    P1=$!; sig os4_ann_$v 'the ROOM screen up' os4-ann-room; wait $P1 $P2; sig_end; rm -f "$SIGD"/os4-*
  done
  for d in $OUT/os4_*/; do echo "  $(basename "$d"): $(grep -a 'a shot asked on a moment' "$d/native_play.log" | sed 's/.*poll //' | tr '\n' ' ')"; done
fi
if want trax; then
  # (2026-12-18: no prompt vanishes while EA TRAX's now-playing popup shows -- the key strip starts past the popup's
  #  own corner as it lands at each aspect, every prompt kept. Shots only: the hub, the ROOM and RESULTS (the six-player
  #  samples) at 16:9 and 21:9 (TRAX_SIZES), each with the popup down (its moment) and up -- another app's song read
  #  N VBlanks after that moment (B3NATIVE_NOW_PLAYING_AT=<moment>:<N>), the "song" moment when the popup comes up)
  echo "== trax. the online screens' key strips with EA TRAX's popup down and up (shots)"
  NPF=$PWD/$OUT/trax_now_playing.txt
  printf 'status=playing\ntitle=Saturday Night Song\nartist=Some Band\nalbum=Some Album\napp=Test Player\n' > "$NPF"
  NP="B3NATIVE_NOW_PLAYING=1 B3NATIVE_NOW_PLAYING_FILE=$NPF"
  for sz in ${TRAX_SIZES:-1920x1080 2560x1080}; do
    case " ${TRAX_SCREENS:-hub room results} " in *" hub "*)
    RENDER_EXTRA="--size $sz" copy "trax_hub_$sz" "$MAX $NP B3NATIVE_NOW_PLAYING_AT=hub:700 B3NATIVE_SHOTS_ON=hub:150,song:50,song:50" "" 22000 ;; esac
    for s in ${TRAX_SCREENS:-hub room results}; do
      [ "$s" = hub ] && continue
      # (the test song's popup: "song-app" -- the game's own song popups come too, on the hub)
      RENDER_EXTRA="--size $sz" copy "trax_${s}_$sz" "$MAX $NP B3NATIVE_MENUS_SAMPLE=$s B3NATIVE_MENUS_SAMPLE_N=6 B3NATIVE_KEYS_ON=$PC_ROOM B3NATIVE_NOW_PLAYING_AT=room:900 B3NATIVE_SHOTS_ON=room:250,song-app:50" "" 26000
    done
  done
  # (RESULTS in a race at HUD SIZE 130 %: the renderer scales the popup about its corner -- the strip leaves the scaled box
  #  free. A pair: Ben hosts and races, his RESULTS shot with the popup down and up; Ann joins from FIND GAMES)
  case " ${TRAX_SCREENS:-hub room results} " in *" results "*)
    HD="$PWD/$OUT/trax_users/ben130"; mkdir -p "$HD"; printf 'hud_size=2\n' > "$HD/pc_settings.ini"
    RENDER_EXTRA="--size 1920x1080 --settings $HD/pc_settings.ini" copy trax_race130_ben "$BEN $NP B3PORT_USER_DIR=$HD B3_HUD_SIZE_TRACE=1 B3NATIVE_TRAX_TRACE=1 B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=$PC_ROOM,file=$SIGW/trax-ann-room:400:44,ask:240:29 B3NATIVE_NOW_PLAYING_AT=results:500 B3NATIVE_SHOTS_ON=results:120,song-app:60" "" ${RACE_VBLANKS:-80000} &
    P2=$!; sig trax_race130_ben 'the ROOM screen up' trax-ben-room
    copy trax_race130_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/trax-ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29" "" ${RACE_VBLANKS:-80000} &
    P1=$!; sig trax_race130_ann 'the ROOM screen up' trax-ann-room; wait $P1 $P2; sig_end
    grep -a 'hud size: EA TRAX' "$OUT/trax_race130_ben/native_play.log" | tail -1 | sed 's/^/  ben: /'
    # (EA TRAX under RESULTS: the game clock and the display, B3NATIVE_TRAX_TRACE -- the popup's stall)
    grep -a 'trax clock' "$OUT/trax_race130_ben/native_play.log" | awk 'NR % 4 == 1' | head -12 | sed 's/^/  ben: /' ;;
  esac
  for d in $OUT/trax_*/; do echo "  $(basename "$d"): $(grep -a 'a shot in [0-9]* polls\|other music apps read from' "$d/native_play.log" | sed 's/^native_play: //' | tr '\n' ';')"; ls "$d/shots" 2>/dev/null | sed "s|^|    $d/shots/|"; done
fi
if want traxrace; then
  # (the song text in a race frame: EA TRAX's popup mid-race, before RESULTS opens -- no screen of ours over it -- Ben's shots;
  #  compare with step trax's RESULTS shot, where the panel showed without its text)
  echo "== traxrace. EA TRAX's popup in the online race, before RESULTS (shots)"
  NPF=$PWD/$OUT/trax_now_playing.txt
  printf 'status=playing\ntitle=Saturday Night Song\nartist=Some Band\nalbum=Some Album\napp=Test Player\n' > "$NPF"
  RENDER_EXTRA="--size 1920x1080" copy traxrace_ben "$BEN B3NATIVE_NOW_PLAYING=1 B3NATIVE_NOW_PLAYING_FILE=$NPF B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=$PC_ROOM,file=$SIGW/traxrace-ann-room:400:44,ask:240:29 B3NATIVE_NOW_PLAYING_AT=band:2400 B3NATIVE_SHOTS_ON=song-app:40,song-app:80" "" ${RACE_VBLANKS:-80000} &
  P2=$!; sig traxrace_ben 'the ROOM screen up' traxrace-ben-room
  copy traxrace_ann "$ANN PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/traxrace-ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29" "" ${RACE_VBLANKS:-80000} &
  P1=$!; sig traxrace_ann 'the ROOM screen up' traxrace-ann-room; wait $P1 $P2; sig_end
  grep -a 'a shot asked on a moment\|popup: "Saturday\|RESULTS up' "$OUT/traxrace_ben/native_play.log" | sed 's/^/  ben: /'
fi
if want marks; then
  # (2026-12-18: the READY tick read big and jank -- marks the row's size, the better of two looks: the ROOM's
  #  six-player sample (ready and not) and the band's loaded checks, 1080p shots)
  echo "== marks. the ROOM's READY marks and the band's loaded checks (shots)"
  for s in room band; do
    RENDER_EXTRA="--size 1920x1080" copy "marks_$s" "$MAX B3NATIVE_MENUS_SAMPLE=$s B3NATIVE_MENUS_SAMPLE_N=6 B3NATIVE_KEYS_ON=$PC_ROOM B3NATIVE_SHOTS_ON=room:250" "" 24000
  done
  for d in $OUT/marks_*/; do ls "$d/shots" 2>/dev/null | sed "s|^|  $d/shots/|"; done
fi
if want glyphs; then
  # (the PlayStation glyphs' weight: the key strips with PS prompts -- CREATE GAME's (Triangle, the d-pad, Cross) and the
  #  ROOM's (Triangle, Circle, Square, R1, START) -- at 1080p and 4K; shots only. GLYPH_SIZES picks the sizes)
  echo "== glyphs. PS prompts on CREATE GAME's and the ROOM's key strips (shots)"
  for sz in ${GLYPH_SIZES:-1920x1080 3840x2160}; do
    RENDER_EXTRA="--size $sz" copy "glyphs_create_$sz" "$MAX B3_PROMPT_DEVICE=playstation B3NATIVE_KEYS_ON=hub:600:81,+300:29 B3NATIVE_SHOTS_ON=create:150" "" 24000
    RENDER_EXTRA="--size $sz" copy "glyphs_room_$sz" "$MAX B3_PROMPT_DEVICE=playstation B3NATIVE_MENUS_SAMPLE=room B3NATIVE_MENUS_SAMPLE_N=6 B3NATIVE_KEYS_ON=$PC_ROOM B3NATIVE_SHOTS_ON=room:250" "" 26000
  done
  for d in $OUT/glyphs_*/; do echo "  $(basename "$d"): $(grep -a 'a shot asked on a moment' "$d/native_play.log" | sed 's/.*poll //' | tr '\n' ' ')"; done
fi
TPL=0
if want tp || { want tplang && TPL=1; }; then
  echo "== tp. TWO-PLAYER MODES: Ben hosts, Ann joins with his code (found on the LAN); both games restart into the session"
  # (tplang: both on a European disc -- TPL_GAME, its folder or image -- Ben in French, Ann in German: each keeps their
  #  own language (eudisc, lead-approved: the session identity carries it as info), the two games equal)
  TPLE_BEN=""; TPLE_ANN=""
  if [ "$TPL" = 1 ]; then
    [ -n "${TPL_GAME:-}" ] || echo "  FAIL tplang needs TPL_GAME: a European disc (its folder or image)"
    ln -sfn "${TPL_GAME:-}" "$OUT/tpl_disc.iso"
    TPLE_BEN="B3_GAME_DIR=$OUT/tpl_disc.iso RC_LANGUAGE=${TPL_BEN:-FR} RC_VOICES=0"
    TPLE_ANN="B3_GAME_DIR=$OUT/tpl_disc.iso RC_LANGUAGE=${TPL_ANN:-GE} RC_VOICES=0"
    echo "  tplang: Ben ${TPL_BEN:-FR}, Ann ${TPL_ANN:-GE}, on $(basename "$(readlink "$OUT/tpl_disc.iso")")"
  fi
  # (after the restart: the session's boot to the main menu in lockstep, each copy's own view; the session ends with the run's
  #  VBlanks -- the first copy to end is "left" to the other; no restart after it in a check)
  # (Ben paced from the hub on: he waits in real time for Ann; the session its own length, TP_SESSION_VBLANKS)
  # (as step 2b: a local DHT node for Ann's look-up, Ben's DHT off -- his LAN answer finds him)
  dht_node "$OUT/dht_node_tp.log"
  DHTENV="B3NATIVE_ONLINE_DHT=1 B3NATIVE_ONLINE_DHT_BOOT=$LAN:$DHTP B3NATIVE_ONLINE_DHT_PRIVATE=1 B3NATIVE_ONLINE_DHT_LOG=1"
  # (after the session -- Ben's Yes to leaving it -- both start again as normal games: Ben's on the ONLINE page, Ann's with
  #  "the other player left"; each on its own save, both views -- the review's checks)
  TPE="B3NATIVE_TWO_PLAYER_MAX_VBLANKS=${TP_SESSION_VBLANKS:-14000} B3NATIVE_TWO_PLAYER_SHOTS_ON=${TP_SHOTS:-}"
  # (the session at the main menu, the profile loaded: Ben's ONLINE there -- the box saying to leave the game first, shot)
  copy tp_ben "$BEN $TPE $TPLE_BEN B3NATIVE_TWO_PLAYER_BOOT_TO=2 B3NATIVE_TWO_PLAYER_KEYS_ON=main-menu:300:81,+40:81,+40:81,+60:29,twoplayer-online:120:29 B3NATIVE_TWO_PLAYER_SHOTS_ON=main-menu:200,twoplayer-online:90 B3NATIVE_ONLINE_DHT=0 PACE_FROM=16000 B3NATIVE_TWO_PLAYER_ROOT=$OUT/tp_ben_card B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+250:29,twoplayer:240:29,twoplayer-ask:300:82,+100:29 B3NATIVE_SHOTS_ON=twoplayer-host:100,twoplayer-ask:60" "" ${TP_VBLANKS:-60000} &
  P1=$!; sig tp_ben 'TWO-PLAYER MODES: HOST (waiting' ben-waiting
  waitsig ben-waiting   # (Ann starts once Ben waits -- his code read from his log; her keys from her own hub on)
  TPCODE=$(grep -ao 'two-player: hosting (START AT [0-9]*), the code [0-9A-Z-]*' "$OUT/tp_ben/native_play.log" | tail -1 | awk '{print $NF}')
  echo "  tp: Ben's code for this wait: ${TPCODE:-none}"
  copy tp_ann "$ANN $TPE $TPLE_ANN $DHTENV B3NATIVE_TWO_PLAYER_ROOT=$OUT/tp_ann_card PACE_FROM=19000 B3NATIVE_ONLINE_UI_TYPED=$TPCODE B3NATIVE_SHOTS_ON=keypad:150 B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+250:29,twoplayer:240:81,+60:29,keypad:300:40" "" ${TP_VBLANKS:-60000} &
  P2=$!; wait $P1 $P2; sig_end; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  for w in ben ann; do
    L=$OUT/tp_$w/native_play.log
    ok $L 'both games restart into the session' "$w: both games restart"
    ok $L 'native_play: restart: the game started again' "$w: started again"
    ok $L 'two-player: linked with' "$w: linked over the link"
    ok $L 'native_play: online: session [0-9a-f]* with' "$w: the session started"
    ok $L 'state checks compared, all equal' "$w: the two games equal"
    echo "  $w: $(grep -a -o 'native_play: online: [0-9]* VBlanks in lockstep.*' $L | head -1 | cut -c1-200)"
  done
  ok $OUT/tp_ann/native_play.log 'TWO-PLAYER MODES: the host is' "Ann: the host found by his code"
  if [ "$TPL" = 1 ]; then
    # (eudisc, lead-approved: each keeps their own language -- nothing refused or taken; the sessions run in each one's)
    grep -a "another language: the host's" $OUT/tp_ann/native_play.log && echo "  FAIL Ann took the host's language" || echo "  ok   Ann: her own language kept (nothing taken)"
    ok $OUT/tp_ben/native_play.log "language plan agrees (text=${TPL_BEN:-FR};" "Ben's session: his own text"
    ok $OUT/tp_ann/native_play.log "language plan agrees (text=${TPL_ANN:-GE};" "Ann's session: her own text"
    grep -a 'language plan DIFFERS' $OUT/tp_ben/native_play.log $OUT/tp_ann/native_play.log && echo "  FAIL a language plan differs" || echo "  ok   every language plan agrees"
  fi
  ok $OUT/tp_ben/native_play.log 'TWO-PLAYER MODES: Ann#[0-9]* asks to join: the host asked' "Ben: asked whether Ann may join (her name and number)"
  ok $OUT/tp_ben/native_play.log 'TWO-PLAYER MODES: the host said yes' "Ben: his Yes"
  ok $OUT/tp_ann/native_play.log 'the host is asking its player' "Ann: told to wait for the host"
  for w in ben ann; do
    L=$OUT/tp_$w/native_play.log
    ok $L "the session's card folder removed" "$w: the session's card folder gone with it"
    last_saves=$(grep -a '^native_play: saves in ' $L | tail -1)
    case "$last_saves" in *"/tp_$w/card "*) echo "  ok   $w: after the session, its own saves (${last_saves#native_play: })" ;;
      *) echo "  FAIL $w: after the session, not its own saves: ${last_saves:-no line}" ;; esac
    [ "$(grep -a '^native_play: split screen: ' $L | tail -1)" = "native_play: split screen: both views" ] && grep -qa "split screen: player [12]'s view only" $L &&
      echo "  ok   $w: one view in the session, both views after it" || echo "  FAIL $w: the split screen's views ($(grep -a '^native_play: split screen: ' $L | tr '\n' ';'))"
  done
  ok $OUT/tp_ben/native_play.log 'back from a two-player session (go:online): to the ONLINE page' "Ben: to the ONLINE page after leaving to go online"
  ok $OUT/tp_ann/native_play.log 'back from a two-player session (end:left): to the ONLINE page' "Ann: to the ONLINE page, the other player left"
  for w in ben ann; do
    ok $OUT/tp_$w/native_play.log 'main menu ONLINE in a session: asked whether to leave it' "$w: ONLINE in the session: the question (both games)"
    ok $OUT/tp_$w/native_play.log 'go online? Yes: the session ends on both' "$w: Yes (both games, the same answer)"
    ok $OUT/tp_$w/native_play.log 'the session ended: both games agreed to leave it' "$w: the session ended there, agreed"
  done
  vb() { grep -ao "VBlank [0-9]*: leave the two-player game and go online? Yes" $OUT/tp_$1/native_play.log | head -1 | cut -d' ' -f2; }
  [ -n "$(vb ben)" ] && [ "$(vb ben)" = "$(vb ann)" ] && echo "  ok   the Yes on the same VBlank in both ($(vb ben))" || echo "  FAIL the Yes not on the same VBlank (ben $(vb ben), ann $(vb ann))"
  ok $OUT/tp_ann/native_play.log "the host's card taken" "Ann: the host's card taken"
  [ ! -e "$OUT/tp_ann_card" ] && [ ! -e "$OUT/tp_ben_card" ] && echo "  ok   the session cards' folders gone after the session" ||
    echo "  FAIL a session card's folder left after the session"
fi

if want tpback; then
  echo "== tpback. Back from a two-player session (its note): to the ONLINE page without a press, the main menu never drawn"
  # (one copy: a normal start as after a session that ended -- "the other player left" -- booted to the main menu; shots
  #  every 4 polls from the boot to the ONLINE page, looked at frame by frame: the main menu never drawn, no row moves)
  TPB_SHOTS=$(seq -s, ${TPB_FROM:-300} 4 ${TPB_TO:-1400})
  copy tpback "$MAX B3NATIVE_TWO_PLAYER_NOTE=end:left B3NATIVE_BOOT_TO=2 B3NATIVE_SHOTS_ON=message:60" "" ${TPB_VBLANKS:-4000} "$TPB_SHOTS"
  L=$OUT/tpback/native_play.log
  ok $L 'back from a two-player session (end:left): to the ONLINE page' "the note taken (no toast)"
  ok $L 'two-player: back to ONLINE: the main menu not drawn' "the display held from the main menu's Prepare"
  ok $L 'two-player: back to ONLINE (online turned on' "ONLINE without a press"
  ok $L 'ONLINE at once: the ONLINE page after' "the ONLINE page reached"
  none $L 'back from a two-player session' 'two-player: the reason said' "no toast (the message on the ONLINE page instead)"
  echo "  tpback: $(grep -a 'two-player\|ONLINE at once\|the ONLINE page\|message' $L | grep -a 'online-ui\]\|online_ui:' | sed 's/^.*VBlank \([0-9]*\)/\1/' | cut -c1-90 | head -12 | tr '\n' ';')"
fi

if want tpmock; then
  # (twoplayer, the mocks before the session is built: the hub with TWO-PLAYER MODES focused, its screen, the host's wait;
  #  1080p, TP_LANG (EN) -- shots only)
  echo "== tpmock. TWO-PLAYER MODES: the hub row, the screen, the host's wait (shots)"
  RENDER_EXTRA="--size 1920x1080" copy tpmock "$MAX B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+250:29,twoplayer:240:29 B3NATIVE_SHOTS_ON=hub:500,twoplayer:100,twoplayer-host:100" "" 24000
  echo "  tpmock: $(grep -a 'a shot asked on a moment\|TWO-PLAYER MODES' "$OUT/tpmock/native_play.log" | sed 's/^.*VBlank [0-9]*: //; s/.*poll /poll /' | tr '\n' ';')"
fi
if want fit; then
  # (the text-fit pass: every online screen in one language -- FIT_LANG, EN by default; another language needs its game
  #  text imported: FIT_LANG_DIR, a folder with the launcher's imported 'languages') -- every text drawn measured against its
  #  box by the renderer (B3NATIVE_HOST_TEXT_AUDIT): an overflow logged "[hostfit]"
  FL=${FIT_LANG:-EN}
  echo "== fit. the online screens' text fit in $FL"
  fit_env() {   # <who>: the env words for a copy in language $FL (its own user folder)
    local d="$PWD/$OUT/fit_users/$FL-$1"
    mkdir -p "$d"
    if [ "$FL" != EN ]; then
      ln -sfn "${FIT_LANG_DIR:?FIT_LANG_DIR: the imported languages folder}" "$d/languages"
      printf 'language=%s\n' "$FL" > "$d/pc_settings.ini"
      echo "B3PORT_USER_DIR=$d B3NATIVE_HOST_TEXT_AUDIT=1"
    else
      echo "B3NATIVE_HOST_TEXT_AUDIT=1"
    fi
  }
  fit_rx() { [ "$FL" != EN ] && echo "--settings $PWD/$OUT/fit_users/$FL-$1/pc_settings.ini"; }
  T="hub:600:27,options:200:41,hub:200:81,+150:29,create:300:41,hub:200:81,+150:29,find:400:41,hub:200:81,+150:29,keypad:200:41,hub:200:81,+150:29,friends:300:41,hub:200:81,+150:81,+150:29,records:300:41,hub:200:82,+60:82,+60:82,+60:82,+60:82,+60:82,+150:29,ask:200:41"
  E1=$(fit_env tour); RENDER_EXTRA="--size 1920x1080 $(fit_rx tour)" copy fit_${FL}_tour "$MAX $E1 B3NATIVE_KEYS_ON=$T" "" 40000
  for s in room results band_trax; do
    E1=$(fit_env $s); RENDER_EXTRA="--size 1920x1080 $(fit_rx $s)" copy fit_${FL}_$s "$MAX $E1 B3NATIVE_MENUS_SAMPLE=$s B3NATIVE_MENUS_SAMPLE_N=6 B3NATIVE_KEYS_ON=$PC_ROOM" "" 26000
  done
  EB=$(fit_env ben); EA=$(fit_env ann)
  RENDER_EXTRA="--size 1920x1080 $(fit_rx ben)" copy fit_${FL}_ben "$BEN $EB B3NATIVE_ONLINE_TEST_LAPS=${RACE_LAPS:-1} B3NATIVE_TEST_AI_DRIVER=1 B3NATIVE_TEST_PAD=xbox PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=$PC_ROOM,file=$SIGW/fit-ann-room:400:81,+100:40,player:240:41,+300:44,ask:240:29,results:600:1034" "" ${RACE_VBLANKS:-80000} &
  P2=$!; sig fit_${FL}_ben 'the ROOM screen up' fit-ben-room
  RENDER_EXTRA="--size 1920x1080 $(fit_rx ann)" copy fit_${FL}_ann "$ANN $EA PACE_FROM=19000 B3NATIVE_ONLINE_DHT=0 B3NATIVE_KEYS_ON=file=$SIGW/fit-ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29" "" ${RACE_VBLANKS:-80000} &
  P1=$!; sig fit_${FL}_ann 'the ROOM screen up' fit-ann-room; wait $P1 $P2; sig_end
  for c in tour room results band_trax ben ann; do
    L=$OUT/fit_${FL}_$c/native_play.log
    echo "  $c: $(grep -ac 'opened\|RESULTS up\|the pre-race band up\|the ROOM screen up' "$L") screens; $(grep -ac '^\[hostfit\]' "$L") overflow(s)"
    grep -a '^\[hostfit\]' "$L" | sed "s/^/    $c: /" | head -40
  done
fi
# (menus: FRIENDS' ADD BY CODE, two players of one name, READY by seat, the second RESULTS kept, the settings in a row)
if want ac; then
  echo "== ac. FRIENDS' OPTIONS: Ann on the FRIENDS screen presses X (OPTIONS), ADD BY CODE, types Ben's code: Ben added, said at once, FRIENDS again"
  dht_node "$OUT/dht_node_ac.log"
  DHTENV="B3NATIVE_ONLINE_DHT=1 B3NATIVE_ONLINE_DHT_BOOT=$LAN:$DHTP B3NATIVE_ONLINE_DHT_PRIVATE=1 B3NATIVE_ONLINE_DHT_LOG=1"
  copy ac_ann "$ANN PACE_FROM=19000 $DHTENV B3NATIVE_ONLINE_UI_TYPED=$BEN_CODE B3NATIVE_KEYS_ON=file=$SIGW/ac-ben-game:600:81,+50:81,+50:81,+50:81,+200:29,friends:150:27,friend-options:150:29,keypad:150:40,message:200:29" "" 40000 &
  P1=$!; on_hub ac_ann
  copy ac_ben "$BEN B3NATIVE_ONLINE_DHT=0 PACE_FROM=19000 B3NATIVE_KEYS_ON=hub:600:29,ask:300:82,+100:29" "" 34000 &   # (Ben hosts: a code is found where a game is -- as step 2b)
  P2=$!; sig ac_ben 'QUICK MATCH: an Anyone game made' ac-ben-game
  wait $P1 $P2; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  L=$OUT/ac_ann/native_play.log
  ok $L 'FRIENDS (screen) opened' "ann: FRIENDS open"
  ok $L 'FRIENDS: OPTIONS opened\|friend-options' "ann: X opens FRIENDS' OPTIONS"
  ok $L 'the code keypad opened\|keypad opened' "ann: ADD BY CODE opens the keypad"
  ok $L 'a message: "Ben was added to your friends' "ann: Ben added, said"
  after $L 'a message: "' 'FRIENDS (screen) opened' "ann: FRIENDS again after its OK"
  grep -qa 'renderer ended (rc 0), game rc 0' $L && echo "  ok   ann: ran to its end (no crash)" || echo "  FAIL ann: no clean end ($(grep -a 'crash: signal' $L | head -1 | cut -c1-120))"
fi

if want sn; then
  echo "== sn. two players of one name: Ann joins Ben's game, then Max's copy named Ann (shown as Ann#nnnn); Ben opens row 1's card, then row 2's, Down + Cross on each (the real Ann's card: KICK; the other's: MUTE): the real Ann put out, the other stays"
  JOIN="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"   # (FIND GAMES, NEARBY, the pick, the car)
  copy sn_ann "$ANN B3NATIVE_ONLINE_DHT=0 PACE_FROM=19000 B3NATIVE_KEYS_ON=file=$SIGW/sn-ben-room:$JOIN" "" 34000 &
  P1=$!; on_hub sn_ann; sig sn_ann 'the ROOM screen up' sn-ann-room
  copy sn_max "B3NATIVE_ONLINE_NAME=Ann B3NATIVE_ONLINE_PORT=$PM B3NATIVE_ONLINE_KEY_DIR=$K/max B3NATIVE_ONLINE_DHT=0 PACE_FROM=19000 B3NATIVE_KEYS_ON=file=$SIGW/sn-ann-room:$JOIN" "" 34000 &
  P3=$!; on_hub sn_max; sig sn_max 'the ROOM screen up' sn-max-room
  copy sn_ben "$BEN B3NATIVE_ONLINE_DHT=0 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/sn-max-room:600:82,+30:82,+30:82,+60:81,+60:29,player:120:81,+60:29,+300:82,+30:82,+30:82,+60:81,+60:81,+60:29,player:120:81,+60:29" "" 34000 &
  P2=$!; sig sn_ben 'the ROOM screen up' sn-ben-room
  wait $P1 $P2 $P3; sig_end
  LB=$OUT/sn_ben/native_play.log
  ok $LB 'KICK: the player put out' "ben: KICK put a player out"
  ok $OUT/sn_ann/native_play.log 'put out of the game by its host' "ann (the first Ann, the row chosen): put out"
  none $OUT/sn_max/native_play.log 'the ROOM screen up' 'put out of the game by its host' "max (the second Ann): stays"
  grep -a 'the ROOM: Ann.* at seat' $LB | sed 's/^/  note ben: /' | cut -c1-140
  grep -a "the waiting room: .*'s popup" $LB | sed 's/^/  note ben: /' | cut -c1-140
  grep -a 'a player.s popup opened' $LB | head -1 >/dev/null
fi

if want rd; then
  echo "== rd. READY by seat: Ann joins and leaves, Max joins (seat 2, row 1) and presses READY; Ben's Start does not ask about Max"
  JOIN="120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29"
  copy rd_ann "$ANN B3NATIVE_ONLINE_DHT=0 PACE_FROM=19000 B3NATIVE_KEYS_ON=file=$SIGW/rd-ben-room:$JOIN,room:600:41,ask:300:29" "" 30000 &
  P1=$!; on_hub rd_ann; sig rd_ann 'the ROOM: Leave' rd-ann-left
  copy rd_max "$MAX PACE_FROM=19000 B3NATIVE_KEYS_ON=file=$SIGW/rd-ann-left:$JOIN,room:450:25" "" 34000 &
  P3=$!; on_hub rd_max; sig rd_max 'the ROOM: ready' rd-max-ready
  copy rd_ben "$BEN B3NATIVE_ONLINE_DHT=0 PACE_FROM=19000 B3NATIVE_KEYS_ON=$QM_CREATE,file=$SIGW/rd-max-ready:300:44" "" 34000 &
  P2=$!; sig rd_ben 'the ROOM screen up' rd-ben-room
  wait $P1 $P2 $P3; sig_end
  LB=$OUT/rd_ben/native_play.log
  grep -a 'the ROOM: Max at seat' $LB | sed 's/^/  note ben: /' | cut -c1-140
  none $LB 'key 44 down' 'Start asked (not ready: .*Max' "ben: Max's READY shown on his row (no 'not ready: Max' at Start)"
  ok $LB 'the ROOM: Start' "ben: Start"
fi

if want rl2nd2; then
  echo "== rl2nd2. two races; in the second Ben leaves RESULTS (Esc) while Ann still drives: her RESULTS kept 10 s after its standings"
  RACE_HOLD_BEN="results:2400:29,file=$SIGW/rl2nd2-ann-room2:600:44,ask:300:29,results:60:41" RACE_VBLANKS=95000 race rl2nd2 ""
  L=$OUT/rl2nd2_ann/native_play.log
  n=$(grep -ac 'RESULTS up' $L); [ "$n" -ge 2 ] && echo "  ok   ann (rl2nd2): two RESULTS" || echo "  FAIL ann (rl2nd2): $n RESULTS"
  res_held $L "ann (rl2nd2)" 2
fi

if want gs1; then
  echo "== gs1. one copy, the settings in a row: CREATE GAME, TRACK 5, MODE to Party Crash (the junction Random), JUNCTION the 100th, Friends only, CREATE; GAME SETTINGS opens on that junction, SAVE; leave, QUICK MATCH: an Anyone game"
  copy gs1_max "$MAX PACE_FROM=19000 B3NATIVE_SHOTS_ON=create:100/2200 B3NATIVE_KEYS_ON=hub:600:81,+150:29,create:300:81,+60:79,+60:81,+40:79,+40:79,+40:79,+40:79,+40:79,+60:82,+60:82,+60:79,+60:79,+60:79,+60:79,+100:81,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+15:79,+60:81,+60:81,+60:81,+60:79,+60:81,+60:81,+100:29,car-select:300:29,room:300:27,room-options:200:81,+50:81,+50:81,+50:81,+150:40,create:300:81,+60:81,+60:81,+60:81,+60:81,+60:81,+100:29,+600:41,ask:300:29,hub:300:82,+60:82,+60:29,ask:300:29,car-select:300:29" "" 40000
  L=$OUT/gs1_max/native_play.log
  grep -a "CREATE GAME: row 2 now\|CREATE GAME: mode [0-9]*: track\|CREATE GAME: row\|CREATE GAME settings\|GAME SETTINGS: opened on\|GAME SETTINGS: saved\|QUICK MATCH: an\|not now\|not for a game" $L | grep -v "row 1 now [0-9]*$" | sed 's/^/  log max: /' | cut -c1-170
  grep -a "CREATE GAME: row 1 now" $L | tail -1 | sed 's/^/  log max (the last junction step): /' | cut -c1-150
fi

# ---- the hand set (2026-12-24): a player's own ways only -- what two friends do. No switch that opens a way a player
# doesn't have (the mode, the seats, the laps, the track, an invite's answer, a kick, a typed code, a friend's or a host's
# address given): hand_copy refuses such a copy, and native_play refuses it too (B3NATIVE_ONLINE_HAND=1). Allowed: the
# run's containment (a private DHT node, the LAN asks to this machine, the beacon port and the run's id), the AI driver,
# the keys, the keyboard's typed characters (T<c>) and the scripted pad
HAND_REFUSED="B3NATIVE_ONLINE_TEST_MODE B3NATIVE_ONLINE_TEST_PLAYERS B3NATIVE_ONLINE_TEST_LAPS B3NATIVE_ONLINE_TEST_ACCEPT B3NATIVE_ONLINE_TEST_KICK_AT B3NATIVE_ONLINE_TEST_NO_REMATCH B3NATIVE_ONLINE_TEST_TRACK B3NATIVE_ONLINE_UI_TYPED B3NATIVE_ONLINE_FRIEND_AT B3NATIVE_ONLINE_PUBLIC_AT B3NATIVE_RR_TEST_TIME_LIMIT B3NATIVE_ONLINE_TEST_CREATE_AFTER B3NATIVE_ONLINE_TEST_FULL_OPEN B3NATIVE_ONLINE_TEST_CARD_AT_ONCE B3NATIVE_TEST_CLIPBOARD"
hand_copy() {   # hand_copy <tag> <env words> <keys> <vblanks>: copy, refused when it (or COMMON) names a way-in switch
  local w
  for w in $HAND_REFUSED; do
    case " $COMMON $2 " in *" $w="*) echo "  FAIL a way-in switch in a hand step: $w ($1 not started)"; return 1 ;; esac
  done
  # (friends as two players are after a game together: each one's presence id kept -- hand_meet; want's reset loses it)
  for w in ann ben; do [ -s "$K/$w/friends.met" ] && cp "$K/$w/friends.met" "$K/$w/friends.txt"; done
  copy "$1" "B3NATIVE_ONLINE_HAND=1 $2" "${@:3}"
}
# hand_meet: once a run, the first meeting the friend steps need -- friends see each other online (FRIENDS' lookup over
# the DHT) only by the presence id each one gives the other over a link (item 8a): Ben's QUICK MATCH game, Ann in it by
# his code typed on the keypad; both ids kept, the friends files saved (friends.met) for the steps after
hand_meet() {
  [ -s "$K/ann/friends.met" ] && [ -s "$K/ben/friends.met" ] && return 0
  echo "== hand_meet. by hand: friends not met yet -- Ben's FRIENDS says so (PLAY TOGETHER ONCE); Ann joins his QUICK MATCH game by his code, typed (each one's presence id given over the link); then her FRIENDS shows him online"
  dht_node "$OUT/dht_node_hm.log"
  # (Ben: FRIENDS first, a shot; Enter on Ann, not met: the row's line as a message, its OK, FRIENDS again; Back, the
  #  hub's first row: QUICK MATCH, its YES, his car. Ann, after the first game:
  #  Leave, its YES, FRIENDS -- a shot)
  copy hm_ben "B3NATIVE_ONLINE_HAND=1 $BEN $HENV B3NATIVE_SHOTS_ON=friends:150 B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+50:81,+100:29,friends:400:40,message:150:29,friends:300:41,hub:300:$H_TOP,+100:29,ask:300:29,car-select:300:29" "" 40000 &
  local p2=$!; sig hm_ben 'the ROOM screen up' hm-ben-room
  copy hm_ann "B3NATIVE_ONLINE_HAND=1 $ANN $HENV B3NATIVE_SHOTS_ON=friends:600 B3NATIVE_KEYS_ON=file=$SIGW/hm-ben-room:120:81,+50:81,+50:81,+200:29,$(typed_keys "$BEN_CODE"),+100:40,car-select:60:29,room:900:41,ask:300:29,hub:300:$H_TOP,+50:81,+50:81,+50:81,+50:81,+100:29" "" 40000
  wait $p2; hand_end
  LB=$OUT/hm_ben/native_play.log LA=$OUT/hm_ann/native_play.log
  ok $LB "FRIENDS' row Ann[^:]*: PLAY TOGETHER ONCE | Play together once to see when Ann" "ben: not met yet -- FRIENDS says PLAY TOGETHER ONCE and its line"
  echo "  note ben: the row, not met: $(grep -ao "FRIENDS' row Ann.*" $LB | head -1)"
  ok $LB 'Enter on a friend not met yet: the row.s line said' "ben: Enter on Ann not met: no invite asked"
  ok $LB 'a message: "Play together once to see when Ann' "ben: ... the row's own line said"
  none $LB 'Enter on a friend not met yet' 'a message \(a question\): "Invite Ann' "ben: ... no invite question after it"
  for w in ann ben; do ok $OUT/hm_$w/native_play.log "presence: a friend's id kept" "$w: the other's presence id kept"; done
  awk '/presence: a friend.s id kept/ { k = 1; next } k && /FRIENDS. row Ben/ { r = $0; sub(/.*FRIENDS. row /, "", r) }
       END { print ((k && r != "" && r !~ /PLAY TOGETHER ONCE|OFFLINE/) ? "  ok   " : "  FAIL ") "ann: after the first game her FRIENDS shows Ben online (" (r == "" ? "no row logged after the id" : r) ")" }' $LA
  for w in ben ann; do echo "  note $w: FRIENDS' shot: $(moment_shot $OUT/hm_$w)"; done
  for w in ann ben; do grep -qa "presence: a friend's id kept" $OUT/hm_$w/native_play.log && cp "$K/$w/friends.txt" "$K/$w/friends.met"; done
}
H_TOP="82,+50:82,+50:82,+50:82,+50:82,+50:82"   # (six Ups: the hub's first row, wherever its selection was left -- its rows stop at the top)
# Ben's FRIENDS opened from his hub (its lookup of Ann), Ann's answer awaited: H_FR_INVITE <tag> -- then her row's Cross
# (INVITE), its YES, his car: the game made, the invite sent as it comes up; H_FR_LOOK <tag> -- then Back, the hub's
# first row and one Down: CREATE GAME, its Cross (a game of his own, Ann invited from its ROOM: H_INVITE)
H_FR_INVITE() { echo "hub:600:81,+50:81,+50:81,+50:81,+100:29,file=$SIGW/$1-ben-sees-ann:150:29,ask:200:29,car-select:300:29"; }
H_FR_LOOK() { echo "hub:600:81,+50:81,+50:81,+50:81,+100:29,file=$SIGW/$1-ben-sees-ann:150:41,hub:300:$H_TOP,+100:81,+150:29"; }
# (each hand copy: the players' own logging -- codes as tags --, the search on this run's private DHT node, the LAN asks
#  to nobody unless a step says, the lap counter and the pages logged)
HENV="PACE_FROM=19000 B3NATIVE_ONLINE_LOG_CODES=0 B3NATIVE_ONLINE_DHT=1 B3NATIVE_ONLINE_DHT_BOOT=$LAN:$DHTP B3NATIVE_ONLINE_DHT_PRIVATE=1 B3NATIVE_ONLINE_LAN_AT=127.0.0.1:9 B3NATIVE_RACE_LAP_LOG=1 B3NATIVE_PAGE_LOG=1"
H_DN="+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81"   # (twelve Downs: a form's last row -- the rows never wrap)
# (the host's ROOM OPTIONS: ... INVITE FRIEND, GAME SETTINGS, WHO CAN JOIN last -- Road Rage has SWITCH TEAMS too, so
#  INVITE FRIEND is found from the last row: twelve Downs, two Ups; the first friend online)
H_INVITE="room-options:200:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:82,+50:82,+150:40,invite-pick:200:40"
H_QUIT="band:1500:41,+120:81,+30:81,+30:81,+30:81,+40:29,+90:82,+30:29"   # (mid-race: Esc, QUIT TO LOBBY, its YES)
typed_keys() {   # typed_keys <code>: the keypad's symbols typed one by one as a keyboard's text (T<c>), from the keypad's moment
  local c="${1//-/}" k i
  k="keypad:120:T${c:0:1}"
  for ((i = 1; i < ${#c}; i++)); do k="$k,+20:T${c:i:1}"; done
  echo "$k"
}
grid_keys() {   # grid_keys <code> <wrong symbol>: the keypad walked with a pad (d-pad, Cross) from its first key; after the third
  # symbol a wrong one, taken back by Square (DELETE); Start (DONE). Its keys: 8 a row, as kCodeKeys
  python3 -I -c '
import sys
keys = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"; code = sys.argv[1].replace("-", ""); wrong = sys.argv[2]
out = []; f = [0]
def go(t):
    r0, c0 = divmod(f[0], 8); r1, c1 = divmod(t, 8)
    out.extend([1036 if r1 > r0 else 1035] * abs(r1 - r0)); out.extend([1038 if c1 > c0 else 1037] * abs(c1 - c0))
    out.append(1024); f[0] = t
for ch in code[:3] + wrong: go(keys.index(ch))
out.append(1026)
for ch in code[3:]: go(keys.index(ch))
out.append(1030)
print("keypad:120:%d" % out[0] + "".join(",+25:%d" % k for k in out[1:]))
' "$1" "$2"
}
moment_shot() {   # moment_shot <copy dir>: the shot a moment asked for (B3NATIVE_SHOTS_ON) -- not one of the run's fixed polls
  ls "$1"/shots/live_*_0.png 2>/dev/null | grep -Ev 'live_(9200|9300|9500|9700|10000|10400|10700|11500|12800)_0' | tail -1
}
hand_end() { sig_end; [ -n "$NODE" ] && { kill $NODE 2>/dev/null; wait $NODE 2>/dev/null; }; NODE=""; }
ANN_CODE=$(cat "$K/ann/code" 2>/dev/null)
if want h1; then
  echo "== h1. by hand: Ben's CREATE GAME by keys (MODE one right, LAPS one right, PLAYERS 3, CREATE); Ann types his short code key by key (the keyboard's text) on JOIN WITH CODE's keypad: both ROOMs show his choice"
  dht_node "$OUT/dht_node_h1.log"
  # (CREATE GAME: MODE first; Race / Road Rage: REGION, TRACK, LAPS; then WHO CAN JOIN, PLAYERS, CREATE last. PLAYERS
  #  starts at 6, its last value, and a row's values never wrap: three Lefts to 3)
  hand_copy h1_ben "$BEN $HENV B3NATIVE_KEYS_ON=hub:600:81,+150:29,create:300:79,+150:81,+50:81,+50:81,+150:79,$H_DN,+100:82,+150:80,+100:80,+100:80,+150:81,+150:40,car-select:300:29" "" 40000 &
  P2=$!; sig h1_ben 'the ROOM screen up' h1-ben-room
  hand_copy h1_ann "$ANN $HENV B3NATIVE_KEYS_ON=file=$SIGW/h1-ben-room:120:81,+50:81,+50:81,+200:29,$(typed_keys "$BEN_CODE"),+100:40,car-select:60:29" "" 40000
  wait $P2; hand_end
  LB=$OUT/h1_ben/native_play.log LA=$OUT/h1_ann/native_play.log
  ok $LB 'CREATE GAME: row 0 now 1 (MODE)' "ben: MODE by its key: the second mode"
  ok $LB 'CREATE GAME: row 3 (LAPS) now' "ben: LAPS by its key"
  ok $LB 'CREATE GAME: PLAYERS now 3' "ben: PLAYERS by its key: 3"
  r=$(grep -ao 'CREATE GAME: row 3 (LAPS) now [0-9]* (offered [0-9]* to [0-9]*)' $LB | tail -1)
  if [ -n "$r" ]; then lo=$(echo "$r" | sed 's/.*offered \([0-9]*\) to.*/\1/')
    echo "  note ben: $r -- one lap $([ "$lo" -le 1 ] && echo "CAN" || echo "can't") be picked by a player"; fi
  ok $LB 'the ROOM: its mode 1' "ben: his ROOM's mode the one picked"
  [ "$(grep -ac 'native_play: VBlank [0-9]*: key -[0-9]* down' $LA)" -ge 8 ] && echo "  ok   ann: his code's 8 symbols typed" || echo "  FAIL ann: his code's symbols not all typed ($(grep -ac 'key -[0-9]* down' $LA))"
  ok $LB '<- gjoi' "ben: Ann in his game (his code typed)"
  ok $LA 'the ROOM screen up' "ann: in Ben's ROOM"
  ok $LA 'the ROOM: its mode 1' "ann: her ROOM's mode the one he picked"
  ok $LB 'the ROOM screen: PLAYERS  2 / 3' "ben: his ROOM 2 / 3"
  ok $LA 'the ROOM screen: PLAYERS  2 / 3' "ann: her ROOM 2 / 3 (her host's seats)"
  fb=$(grep -ao "the ROOM's race: .*" $LB | tail -1) fa=$(grep -ao "the ROOM's race: .*" $LA | tail -1)
  [ -n "$fb" ] && [ "$fb" = "$fa" ] && echo "  ok   both ROOMs show the same race (${fb#the ROOM\'s race: })" || echo "  FAIL the ROOMs' race differ: ben '${fb#the ROOM\'s race: }', ann '${fa#the ROOM\'s race: }'"
fi
if want h2; then
  hand_meet
  echo "== h2. by hand: Ben's invite from his ROOM (OPTIONS > INVITE FRIEND) once Ann answers over the private DHT node; her YES; she leaves; his second invite, her NO (his ROOM goes on: no answer in 60 s); then she joins by his code on the keypad walked with a pad (a wrong symbol taken back); a bug report on each (F10): the log, no code, address or key"
  dht_node "$OUT/dht_node_h2.log"
  for w in ben ann; do rm -rf "$OUT/h2_${w}_xdg"; mkdir -p "$OUT/h2_${w}_xdg/b3port/native/logs"; done
  HREP() { echo "XDG_DATA_HOME=$OUT/h2_$1_xdg B3_REPORT_AFTER=420 NATIVE_EXTRA=--log,$OUT/h2_$1_xdg/b3port/native/logs/run-20261224-120000.log"; }
  # (Ann: YES, Leave; NO; YES to his third invite; Leave; his code by the pad. Ben: his third invite 20 s after the
  #  second -- its 60 s still running: sent at once, not held)
  hand_copy h2_ann "$ANN $HENV $(HREP ann) B3NATIVE_TEST_PAD=xbox B3NATIVE_KEYS_ON=ask:120:29,car-select:300:29,room:600:41,ask:300:29,ask:300:81,+30:29,ask:300:29,car-select:300:29,room:600:41,ask:300:29,file=$SIGW/h2-ann-left2:120:81,+50:81,+50:81,+200:29,$(grid_keys "$BEN_CODE" Q),car-select:300:29" "" 66000 &
  P1=$!; on_hub h2_ann; sig h2_ann 'the ROOM: Leave' h2-ann-left; sig h2_ann 'the ROOM: Leave' h2-ann-left2 2
  sig h2_ben 'FRIENDS: a friend answered' h2-ben-sees-ann
  hand_copy h2_ben "$BEN $HENV $(HREP ben) B3NATIVE_KEYS_ON=$(H_FR_INVITE h2),file=$SIGW/h2-ann-left:600:27,$H_INVITE,+1200:27,$H_INVITE" "" 66000 &
  P2=$!; wait $P1 $P2; hand_end
  LB=$OUT/h2_ben/native_play.log LA=$OUT/h2_ann/native_play.log
  ok $LB 'FRIENDS: a friend answered' "ben: Ann found over the DHT node (no address given)"
  [ "$(grep -ac 'an invite sent to' $LB)" -ge 3 ] && echo "  ok   ben: three invites sent (FRIENDS' INVITE, then his ROOM's OPTIONS twice)" || echo "  FAIL ben: $(grep -ac 'an invite sent to' $LB) invite(s) sent, 3 wanted"
  # (the third while the second's 60 s ran: within 60 s of it, and the second's "no answer" not before it -- the times
  #  from the ROOM's invite list, its Enter: INVITE A FRIEND closed; the link's own invite line has no VBlank)
  awk '/INVITE A FRIEND closed/ { match($0, /VBlank [0-9]+/); v[n++] = substr($0, RSTART + 7, RLENGTH - 7) + 0 } /no answer to the invite in 60 s/ && !na { match($0, /VBlank [0-9]+/); na = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       END { d = v[1] - v[0]; ok = n >= 2 && d > 0 && d < 3600 && (!na || na > v[1]);
             print (ok ? "  ok   " : "  FAIL ") "ben: his third invite " (n >= 2 ? d " VBlanks after the second (its 60 s still running)" : "never sent from his ROOM") (na ? "; no answer said at " na : "; no \"no answer\" said (answered first)") }' $LB
  ok $LA 'an invite from Ben' "ann: his invite asked"
  ok $LA 'the ROOM screen up' "ann: her YES: in his ROOM"
  ok $LA 'the ROOM: Leave' "ann: left it"
  [ "$(grep -ac 'an invite from Ben' $LA)" -ge 3 ] && echo "  ok   ann: his second and third invites asked" || echo "  FAIL ann: $(grep -ac 'an invite from Ben' $LA) of his 3 invites asked"
  [ "$(grep -ac '<- gjoi' $LB)" -ge 3 ] && echo "  ok   ben: his ROOM went on after her NO (Ann in it by his third invite, then by his code)" || echo "  FAIL ben: $(grep -ac '<- gjoi' $LB) joins of Ann, 3 wanted"
  [ "$(grep -ac 'native_play: VBlank [0-9]*: key 1026 down' $LA)" -ge 1 ] && echo "  ok   ann: a wrong symbol taken back (the pad's Square)" || echo "  FAIL ann: no Square pressed on the keypad"
  [ "$(grep -ac 'the ROOM screen up' $LA)" -ge 3 ] && echo "  ok   ann: in his ROOM again by his code (the pad)" || echo "  FAIL ann: not in his ROOM by his code"
  # (the bug report: F10 seven minutes in -- the room joined, left and joined again; the zip's every file read)
  for w in ben ann; do
    L=$OUT/h2_$w/native_play.log T=$OUT/h2_${w}_report.txt
    z=$(grep -ao 'bug report saved to .*\.zip' $L | tail -1 | sed 's/bug report saved to //')
    if [ -n "$z" ] && [ -f "$z" ]; then
      python3 -I - "$z" "$T" <<'PY'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
with open(sys.argv[2], "w") as out:
    for n in z.namelist():
        out.write("== " + n + "\n" + z.read(n).decode("utf-8", "replace") + "\n")
PY
      echo "  note $w: the report's files: $(grep -a '^== ' $T | sed 's/^== //' | tr '\n' ' ')"
    else
      # (F10 is the window's -- live.cpp's loop; an offscreen run makes no zip: the run log the report takes as it is,
      #  its home folders only redacted, read in its place)
      RL=$(ls "$OUT"/h2_${w}_xdg/b3port/native/logs/run-*.log 2>/dev/null | head -1)
      if [ -z "$RL" ]; then echo "  FAIL $w: no bug report and no run log ($(grep -ao 'F10: a bug report into.*\|bug report NOT written.*' $L | tail -1))"; continue; fi
      { echo "== logs/$(basename "$RL")"; cat "$RL"; } > "$T"
      echo "  note $w: no zip offscreen (F10 is the window's): the run log the report takes read instead ($(wc -c < "$RL") bytes)"
    fi
    grep -qa '\[online-host\]' $T && echo "  ok   $w: the run's log in it (its online lines)" || echo "  FAIL $w: no online log in the report"
    bad=""
    for c in "$BEN_CODE" "${BEN_CODE//-/}" "$ANN_CODE" "${ANN_CODE//-/}"; do [ -n "$c" ] && grep -qaF "$c" $T && bad="$bad a join code ($c's tag: ${c:0:2}..);"; done
    for a in $(ip -4 -o addr show | awk '{print $4}' | cut -d/ -f1 | grep -v '^127\.'); do grep -qaF "$a" $T && bad="$bad this machine's address ($a);"; done
    grep -qaE "127\.0\.0\.1:($PA|$PB|$PM|$DHTP)([^0-9]|$)" $T && bad="$bad a copy's local address;"
    for k in ann ben; do grep -qaF "$(cat $K/$k/pub)" $T && bad="$bad $k's public key;"; done
    grep -qaE '[0-9a-fA-F]{64}' $T && bad="$bad a 64-hex value ($(grep -aoE '[0-9a-fA-F]{64}' $T | head -1 | cut -c1-8)..);"
    [ -z "$bad" ] && echo "  ok   $w: no join code, address of this machine or key in the report" || echo "  FAIL $w: in the report:$bad"
    o=$(grep -aoE '\b([0-9]{1,3}\.){3}[0-9]{1,3}\b' $T | sort | uniq -c | sort -rn | head -5 | awk '{print $2 " (" $1 ")"}' | tr '\n' ' ')
    [ -n "$o" ] && echo "  note $w: other dotted numbers in it (the game's own): $o"
    [ -n "$z" ] && rm -f "$z"
  done
fi
if want h3; then
  hand_meet
  echo "== h3. by hand: Ben's KICK on Ann's player card: she is told and lands on her hub; his ROOM goes on; his invite brings her back"
  dht_node "$OUT/dht_node_h3.log"
  hand_copy h3_ann "$ANN $HENV B3NATIVE_KEYS_ON=ask:120:29,car-select:300:29,message:120:29,ask:300:29,car-select:300:29" "" 50000 &
  P1=$!; on_hub h3_ann; sig h3_ann 'the ROOM screen up' h3-ann-room; sig h3_ann 'put out of the game by its host' h3-ann-out
  sig h3_ben 'FRIENDS: a friend answered' h3-ben-sees-ann
  # (Ben: his card for Ann -- Down to her row, Enter; a friend's card: MUTE, KICK, REMOVE FRIEND)
  hand_copy h3_ben "$BEN $HENV B3NATIVE_KEYS_ON=$(H_FR_INVITE h3),file=$SIGW/h3-ann-room:300:81,+150:40,player:200:81,+150:40,file=$SIGW/h3-ann-out:600:27,$H_INVITE" "" 50000 &
  P2=$!; wait $P1 $P2; hand_end
  LB=$OUT/h3_ben/native_play.log LA=$OUT/h3_ann/native_play.log
  ok $LB "the waiting room: Ann.*'s popup" "ben: Enter on Ann, her card"
  ok $LB 'KICK: the player put out of this game' "ben: KICK pressed: Ann put out"
  ok $LA 'put out of the game by its host: to this player' "ann: told she was put out"
  after $LA 'put out of the game by its host' 'the ONLINE page' "ann: on her hub"
  after $LB 'KICK: the player put out of this game' 'an invite sent to' "ben: his ROOM went on (his invite)"
  after $LA 'put out of the game by its host' 'an invite from Ben' "ann: his invite came (the kick lifted by it)"
  [ "$(grep -ac 'the ROOM screen up' $LA)" -ge 2 ] && echo "  ok   ann: back in his ROOM" || echo "  FAIL ann: not back in his ROOM"
  [ "$(grep -ac '<- gjoi' $LB)" -ge 2 ] && echo "  ok   ben: Ann in his game again" || echo "  FAIL ben: Ann not in his game again"
fi
# hand_race <tag> <Ben's keys to his ROOM, his invite among them> <Ann's race keys> <Ben's race keys> [vblanks]: Ben's game by his keys, Ann's YES to his
# invite, Ben's START (Space; her not ready: its YES)
hand_race() {
  dht_node "$OUT/dht_node_$1.log"
  hand_copy $1_ann "$ANN $HENV B3NATIVE_TEST_AI_DRIVER=1 B3NATIVE_KEYS_ON=ask:120:29,car-select:300:29${3:+,$3}" "" ${5:-90000} &
  P1=$!; on_hub $1_ann; sig $1_ann 'the ROOM screen up' $1-ann-room
  sig $1_ben 'FRIENDS: a friend answered' $1-ben-sees-ann
  hand_copy $1_ben "$BEN $HENV B3NATIVE_TEST_AI_DRIVER=1 B3NATIVE_KEYS_ON=$2,file=$SIGW/$1-ann-room:300:44,ask:300:29${4:+,$4}" "" ${5:-90000} &
  P2=$!
}
if want h6; then
  hand_meet
  echo "== h6. by hand: a QUIT TO LOBBY mid-race by the pause menu's keys -- (a) Ann's: Ben races on to RESULTS and his ROOM, his invite, a second race; (b) Ben's: Ann races on, his words on her hub, then his new game, Ann in it, a race"
  # (Ann: after her QUIT, its "You left the race." message -- OK -- then his invite's YES)
  hand_race h6a "$(H_FR_INVITE h6a)" "$H_QUIT,message:120:29,ask:600:29,car-select:300:29" "results:900:29,room:300:27,$H_INVITE,file=$SIGW/h6a-ann-back:300:44,ask:300:29" 90000
  sig h6a_ann 'the ROOM screen up' h6a-ann-back 2
  wait $P1 $P2; hand_end
  LB=$OUT/h6a_ben/native_play.log LA=$OUT/h6a_ann/native_play.log
  ok $LA "the pause menu's QUIT: out of the race" "ann: QUIT TO LOBBY mid-race by keys"
  after $LB "the race's start" 'records: this race' "ben: raced on to the finish"
  after $LB 'records: this race' 'the ROOM screen up' "ben: back in his ROOM"
  after $LA "the pause menu's QUIT: out of the race" 'the ONLINE page' "ann: on her hub"
  after $LA "the pause menu's QUIT: out of the race" 'an invite from Ben' "ann: his invite came"
  [ "$(grep -ac 'the race.s start' $LA)" -ge 2 ] && echo "  ok   ann: a second race with him (no restart)" || echo "  FAIL ann: no second race with him"
  # (Ann: his words on her hub -- OK --, then his invite's YES; Ben: QUICK MATCH again from his hub, his invite -- held
  #  through her race, so its 60 s "no answer" message comes first: its OK, then his START once she is in)
  hand_race h6b "$(H_FR_INVITE h6b)" "message:120:29,ask:300:29,car-select:300:29" "$H_QUIT,message:120:29,hub:600:$H_TOP,+100:29,ask:300:29,car-select:300:29,room:300:27,$H_INVITE,message:120:29,file=$SIGW/h6b-ann-back:300:44,ask:300:29" 90000
  sig h6b_ann 'the ROOM screen up' h6b-ann-back 2
  wait $P1 $P2; hand_end
  LB=$OUT/h6b_ben/native_play.log LA=$OUT/h6b_ann/native_play.log
  ok $LB "the pause menu's QUIT: out of the race" "ben: QUIT TO LOBBY mid-race by keys"
  ok $LA 'gone (its goodbye)' "ann: the host gone by his goodbye"
  ok $LA 'records: this race' "ann: raced on to the finish"
  after $LA 'records: this race' 'left, so the game ended' "ann: the host's words over her hub"
  after $LB "the pause menu's QUIT: out of the race" 'QUICK MATCH: an Anyone game made' "ben: his new game (QUICK MATCH from his hub)"
  [ "$(grep -ac 'the race.s start' $LA)" -ge 2 ] && echo "  ok   ann: a race in his new game (no restart)" || echo "  FAIL ann: no race in his new game"
fi
if want h7; then
  hand_meet
  echo "== h7. by hand: Ben's FRIENDS open before Ann goes online, and left open: her row turns to online by itself (looked up again while it is open)"
  dht_node "$OUT/dht_node_h7.log"
  # (Ben: FRIENDS from his hub, kept open; Ann started once it is up, 20 s later -- only her hub, nothing pressed)
  hand_copy h7_ben "$BEN $HENV B3NATIVE_SHOTS_ON=friends:2400 B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+50:81,+100:29" "" 36000 &
  P2=$!; sig h7_ben 'FRIENDS (screen) opened' h7-ben-friends
  waitsig h7-ben-friends; sleep 20
  hand_copy h7_ann "$ANN $HENV" "" 30000 &
  P1=$!; wait $P1 $P2; hand_end
  LB=$OUT/h7_ben/native_play.log
  [ "$(grep -ac 'FRIENDS (screen) opened' $LB)" -eq 1 ] && echo "  ok   ben: FRIENDS opened once, never closed" || echo "  FAIL ben: FRIENDS opened $(grep -ac 'FRIENDS (screen) opened' $LB) times"
  awk '/FRIENDS .screen. opened/ { o = 1; next } o && /FRIENDS. row Ann/ { r = $0; sub(/.*FRIENDS. row /, "", r); if (r !~ /Online|In a game/) before = r; else if (!on) on = r }
       END { print ((o && on) ? "  ok   " : "  FAIL ") "ben: Ann'"'"'s row turned to online by itself (" (before ? "first \"" before "\", then " : "") (on ? "\"" on "\"" : "never online") ")" }' $LB
  n=$(grep -ac 'FRIENDS: a friend looked up' $LB); [ "$n" -ge 2 ] && echo "  ok   ben: Ann looked up again while FRIENDS stayed open ($n lookups)" || echo "  FAIL ben: $n lookup(s) of Ann while FRIENDS was open (2 wanted: its opening, then again)"
  echo "  note ben: FRIENDS' shot: $(moment_shot $OUT/h7_ben)"
fi
if want d1; then
  hand_meet
  echo "== d1. by hand: a friend found over the private DHT node alone: Ann's FRIENDS shows Ben hosting, its Join; a race to RESULTS"
  dht_node "$OUT/dht_node_d1.log"
  hand_copy d1_ben "$BEN $HENV B3NATIVE_TEST_AI_DRIVER=1 B3NATIVE_KEYS_ON=hub:600:29,ask:300:29,car-select:300:29,file=$SIGW/d1-ann-room:300:44,ask:300:29,results:900:29" "" 70000 &
  P2=$!; sig d1_ben 'the ROOM screen up' d1-ben-room
  sig d1_ann 'FRIENDS: a friend answered: hosting' d1-ann-sees-host; sig d1_ann 'the ROOM screen up' d1-ann-room
  hand_copy d1_ann "$ANN $HENV B3NATIVE_TEST_AI_DRIVER=1 B3NATIVE_KEYS_ON=file=$SIGW/d1-ben-room:120:81,+50:81,+50:81,+50:81,+150:29,file=$SIGW/d1-ann-sees-host:150:29,ask:200:29,car-select:300:29,results:900:29" "" 70000 &
  P1=$!; wait $P1 $P2; hand_end
  LB=$OUT/d1_ben/native_play.log LA=$OUT/d1_ann/native_play.log
  ok $LA 'FRIENDS: a friend answered: hosting' "ann: Ben seen hosting over the DHT node"
  ok $LA 'the ROOM screen up' "ann: in his ROOM by FRIENDS' Join"
  for w in ben ann; do ok $OUT/d1_$w/native_play.log 'records: this race' "$w: raced to the finish"; done
fi
if want d2; then
  echo "== d2. by hand: a public game from FIND GAMES' list (ALL GAMES: the stand-in list, lobby_stub.py): Ann picks Ben's QUICK MATCH game, a race to the finish"
  stub_start d2
  LBE="B3NATIVE_ONLINE_LOBBY_URL=http://127.0.0.1:$LP B3NATIVE_ONLINE_LOBBY_TEST_IP=81.2.69.160=$LAN"
  DENV="${HENV/B3NATIVE_ONLINE_DHT=1/B3NATIVE_ONLINE_DHT=0} $LBE"
  hand_copy d2_ben "$BEN $DENV B3NATIVE_TEST_AI_DRIVER=1 B3NATIVE_KEYS_ON=hub:600:29,ask:300:29,car-select:300:29,file=$SIGW/d2-ann-room:300:44,ask:300:29,results:900:29" "" 70000 &
  # (Ann's keys from Ben's ROOM, not from his announce: the announce comes in his car select, and his way from it to the
  #  ROOM is a transit whose answer to a search is "not open" -- a search then lists his game as one that can't be joined)
  P2=$!; sig d2_ben 'the ROOM screen up' d2-ben-listed; sig d2_ann 'the ROOM screen up' d2-ann-room
  hand_copy d2_ann "$ANN $DENV B3NATIVE_TEST_AI_DRIVER=1 B3NATIVE_KEYS_ON=file=$SIGW/d2-ben-listed:120:81,+50:81,+150:29,games:300:29,car-select:60:29,results:900:29" "" 70000 &
  P1=$!; wait $P1 $P2; hand_end; stub_end d2
  LB=$OUT/d2_ben/native_play.log LA=$OUT/d2_ann/native_play.log
  ok $LB 'lobby: announced (listed: yes' "ben: his game announced and listed"
  ok $LA 'lobby: the list: [1-9][0-9]* games, [1-9]' "ann: FIND GAMES' list has it"
  ok $LA 'the ROOM screen up' "ann: in his ROOM, picked from the list"
  for w in ben ann; do ok $OUT/d2_$w/native_play.log 'records: this race' "$w: raced to the finish"; done
fi
if want d3; then
  echo "== d3. by hand: a game nearby (FIND GAMES > NEARBY, the LAN asks to this machine's address): Ann joins Ben's QUICK MATCH game"
  DENV="${HENV/B3NATIVE_ONLINE_LAN_AT=127.0.0.1:9/B3NATIVE_ONLINE_LAN_AT=$LAN:$BEACON}"
  DENV="${DENV/B3NATIVE_ONLINE_DHT=1/B3NATIVE_ONLINE_DHT=0}"
  hand_copy d3_ben "$BEN $DENV B3NATIVE_KEYS_ON=hub:600:29,ask:300:29,car-select:300:29" "" 36000 &
  P2=$!; sig d3_ben 'the ROOM screen up' d3-ben-room
  hand_copy d3_ann "$ANN $DENV B3NATIVE_KEYS_ON=file=$SIGW/d3-ben-room:120:81,+50:81,+150:29,games:300:21,+300:29,car-select:60:29" "" 36000 &
  P1=$!; wait $P1 $P2; hand_end
  ok $OUT/d3_ann/native_play.log 'the ROOM screen up' "ann: in his ROOM from FIND GAMES > NEARBY"
  ok $OUT/d3_ben/native_play.log '<- gjoi' "ben: Ann in his game"
fi
if want hc; then
  echo "== hc. by hand: finders arriving in the host's SELECT CAR (the stand-in list, lobby_stub.py): Ben makes a QUICK MATCH game and holds his car select 30 s; in it Ann picks his game from FIND GAMES' list and Max's QUICK MATCH finds it -- both join, before Ben's own ROOM"
  # (a game is listed from its making on; its answer to a finder's probe said "in the lobby" until its host's waiting
  #  room, so the list showed it as one that can't be joined and QUICK MATCH passed it by. d2 starts its finder from the
  #  host's ROOM; this step is the car select's own)
  stub_start hc
  LBE="B3NATIVE_ONLINE_LOBBY_URL=http://127.0.0.1:$LP B3NATIVE_ONLINE_LOBBY_TEST_IP=81.2.69.160=$LAN"
  DENV="${HENV/B3NATIVE_ONLINE_DHT=1/B3NATIVE_ONLINE_DHT=0} $LBE"
  HMX="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_PORT=$PM B3NATIVE_ONLINE_KEY_DIR=$K/max"
  hand_copy hc_ben "$BEN $DENV B3NATIVE_KEYS_ON=hub:600:29,ask:300:29,car-select:1800:29" "" 26000 &
  P2=$!; sig hc_ben 'lobby: announced' hc-ben-listed
  hand_copy hc_ann "$ANN $DENV B3NATIVE_KEYS_ON=file=$SIGW/hc-ben-listed:120:81,+50:81,+150:29,games:300:29,car-select:60:29" "" 26000 &
  P1=$!
  # (Max: QUICK MATCH from his hub's first row; a game found, his car. None found would ask to make one: no key for it)
  hand_copy hc_max "$HMX $DENV B3NATIVE_KEYS_ON=file=$SIGW/hc-ben-listed:400:29,car-select:60:29" "" 26000 &
  P3=$!; wait $P1 $P2 $P3; hand_end; stub_end hc
  LB=$OUT/hc_ben/native_play.log LA=$OUT/hc_ann/native_play.log LM=$OUT/hc_max/native_play.log
  ok $LB 'lobby: announced (listed: yes' "ben: his game announced and listed"
  ok $LA 'lobby: the list: [1-9][0-9]* games, [1-9]' "ann: FIND GAMES' list has it"
  none $LA 'FIND GAMES .screen. opened' "a game that can't be joined" "ann: his game joinable on the list in his car select"
  ok $LA 'the ROOM screen up' "ann: in his ROOM, picked from the list"
  ok $LM 'QUICK MATCH: [0-9]* games answered; joining Ben' "max: QUICK MATCH found his game"
  none $LM 'QUICK MATCH: looking for a game' 'QUICK MATCH: no open game|QUICK MATCH: an Anyone game made' "max: no game of his own"
  ok $LM 'the ROOM screen up' "max: in his ROOM"
  # (both joins while Ben still chose his car: his game made, two gjoi before his own ROOM, nobody told "no new game")
  awk '/QUICK MATCH: an Anyone game made/ && !m { m = 1 } m && !r && /the ROOM screen up/ { r = 1 }
       m && !r && /<- gjoi/ { j++ } /this game is over, no new one: told to [1-9]/ { told = 1 }
       END { if (!m) print "  FAIL ben: the case did not run (no game made)";
             else print ((j >= 2 && !told) ? "  ok   " : "  FAIL ") "ben: " j + 0 " join(s) while he chose his car (2 wanted)" (told ? ", a joiner told no new game" : "") }' $LB
fi
if want hcs; then
  echo "== hcs. a row that can't be joined asked again (the stand-in DHT node -- the list holds open games only, a full one is withdrawn from it; the DHT's entry stays): Ben's two-seat game (the seats switch), Ann in it; Max's FIND GAMES lists it full; Ann leaves -- Max's list, still open, asks it again, joinable now, and his Enter joins"
  dht_node "$OUT/dht_node_hcs.log"
  DENV="$HENV"
  HMX="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_PORT=$PM B3NATIVE_ONLINE_KEY_DIR=$K/max"
  FG="120:81,+50:81,+150:29"   # (FIND GAMES from the hub: two rows down, Enter; the ALL tab)
  copy hcs_ben "$BEN $DENV B3NATIVE_ONLINE_TEST_PLAYERS=2 B3NATIVE_KEYS_ON=$QM_CREATE" "" 32000 &
  P2=$!; sig hcs_ben 'the ROOM screen up' hcs-ben-room
  copy hcs_ann "$ANN $DENV B3NATIVE_KEYS_ON=file=$SIGW/hcs-ben-room:$FG,games:300:29,car-select:60:29,file=$SIGW/hcs-max-list:300:41,ask:300:29" "" 32000 &
  P1=$!; sig hcs_ann 'the ROOM screen up' hcs-ann-room
  copy hcs_max "$HMX $DENV B3NATIVE_KEYS_ON=file=$SIGW/hcs-ann-room:$FG,file=$SIGW/hcs-max-free:60:29,car-select:60:29" "" 32000 &
  P3=$!; sig hcs_max 'FIND GAMES (screen): 1 games' hcs-max-list; sig hcs_max 'asked again: joinable now' hcs-max-free
  wait $P1 $P2 $P3; sig_end; hand_end
  LB=$OUT/hcs_ben/native_play.log LA=$OUT/hcs_ann/native_play.log LM=$OUT/hcs_max/native_play.log
  ok $LA 'the ROOM screen up' "ann: in Ben's two-seat game"
  ok $LM 'search over: [0-9]* candidates, [0-9]* probed, 1 answered, 0 open' "max: the full game listed as one that can't be joined"
  ok $LM 'row(s) that can.t be joined asked again' "max: its row asked again while his list is open"
  after $LA 'the ROOM screen up' 'online guard: mark hub' "ann: left the room for her hub"
  ok $LM 'asked again: joinable now' "max: the row joinable now (a seat freed)"
  after $LM 'asked again: joinable now' 'the ROOM screen up' "max: his Enter joined it"
fi
if want hcb; then
  echo "== hcb. by hand: the host leaves its SELECT CAR after finders came in -- its program gone (the online SELECT CAR takes no Back): Ann (FIND GAMES) and Max (QUICK MATCH) each out the host-left way, on their hubs, no hang; Ann's FIND GAMES again: his game no more"
  stub_start hcb
  LBE="B3NATIVE_ONLINE_LOBBY_URL=http://127.0.0.1:$LP B3NATIVE_ONLINE_LOBBY_TEST_IP=81.2.69.160=$LAN"
  DENV="${HENV/B3NATIVE_ONLINE_DHT=1/B3NATIVE_ONLINE_DHT=0} $LBE"
  HMX="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_PORT=$PM B3NATIVE_ONLINE_KEY_DIR=$K/max"
  FG="120:81,+50:81,+150:29"
  # (the online SELECT CAR takes no Back -- its prompts Color, Change, Paint, Select -- so its way out is the program gone)
  for how in quit; do
    t=hcb_$how; rm -f "$SIGD"/$t-*
    BK="hub:600:29,ask:300:29"
    hand_copy ${t}_ben "$BEN $DENV B3NATIVE_KEYS_ON=$BK" "" 30000 &
    P2=$!; sig ${t}_ben 'lobby: announced' $t-ben-listed
    # (Ann: in his game from the list; told the host left, its message's OK, FIND GAMES again -- the hub opens on the row
    #  last chosen, FIND GAMES: Enter)
    hand_copy ${t}_ann "$ANN $DENV B3NATIVE_KEYS_ON=file=$SIGW/$t-ben-listed:$FG,games:300:29,car-select:60:29,message:120:29,+300:29" "" 30000 &
    P1=$!; sig ${t}_ann 'the ROOM screen up' $t-ann-room
    hand_copy ${t}_max "$HMX $DENV B3NATIVE_KEYS_ON=file=$SIGW/$t-ann-room:120:29,car-select:60:29,message:120:29" "" 30000 &
    P3=$!; sig ${t}_max 'the ROOM screen up' $t-max-room
    ( for i in $(seq 1 4800); do [ -e "$SIGD/$t-max-room" ] && break; sleep 0.25; done; sleep 2
      for pid in $(pgrep -f "offscreen-live $OUT/${t}_ben/shots" 2>/dev/null); do
        ps -o args= -p $pid 2>/dev/null | grep -q -- '--game' && kill -9 $pid && touch "$OUT/${t}_ben/killed" && echo "  (the host's native_play $pid killed: ${t}_ben)"
      done ) &
    PKQ=$!
    wait $P1 $P2 $P3; wait $PKQ 2>/dev/null
    LB=$OUT/${t}_ben/native_play.log LA=$OUT/${t}_ann/native_play.log LM=$OUT/${t}_max/native_play.log
    for w in ann max; do
      L=$OUT/${t}_$w/native_play.log
      ok $L 'the ROOM screen up' "$t $w: in his game before he left (his car select)"
      hub_after $L "$HOST_LOST" "$t $w: out the host-left way"
      none $L 'the ROOM screen up' 'the safety net|ONLINE at once: given up' "$t $w: no safety net, no transit given up"
    done
    awk -v w="$t ben" '/the ROOM screen up/ { r = 1 } END { print (r ? "  FAIL " w ": his own ROOM came (he was to leave his car select)" : "  ok   " w ": left in his car select, no ROOM of his") }' $LB
    awk -v w="$t ann" '/the host has left|the join ended: its host left/ { h = 1 } h && /FIND GAMES \(screen\): [0-9]+ games/ && !f { f = $0 }
      END { if (!f) print "  FAIL " w ": FIND GAMES again after it: the case did not run"; else { sub(/.*FIND GAMES \(screen\): /, "", f); print (f ~ /^0 games/ ? "  ok   " : "  FAIL ") w ": FIND GAMES again after it: " f } }' $LA
    grep -a 'search over' $LA | tail -1 | sed "s/.*search over/  note $t ann: her second search over/" | cut -c1-160
  done
  stub_end hcb
fi
if want hqq; then
  echo "== hqq. by hand, report only: two QUICK MATCH presses at the same moment, nobody listed yet (the stand-in list): what each finds, how many games are made"
  stub_start hqq
  LBE="B3NATIVE_ONLINE_LOBBY_URL=http://127.0.0.1:$LP B3NATIVE_ONLINE_LOBBY_TEST_IP=81.2.69.160=$LAN"
  DENV="${HENV/B3NATIVE_ONLINE_DHT=1/B3NATIVE_ONLINE_DHT=0} $LBE"
  DENV="${DENV/PACE_FROM=19000/PACE_FROM=17000}"   # (both paced before their hubs: one key delay, one wall time)
  HMX="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_PORT=$PM B3NATIVE_ONLINE_KEY_DIR=$K/max"
  # (each presses QUICK MATCH 60 VBlanks after the go file -- made once both are on their hubs -- and says Yes to make one)
  hand_copy hqq_ben "$BEN $DENV B3NATIVE_KEYS_ON=file=$SIGW/hqq-go:60:29,ask:300:29,car-select:300:29" "" 30000 &
  P2=$!; sig hqq_ben 'online guard: mark hub' hqq-ben-hub
  hand_copy hqq_max "$HMX $DENV B3NATIVE_KEYS_ON=file=$SIGW/hqq-go:60:29,ask:300:29,car-select:300:29" "" 30000 &
  P3=$!; sig hqq_max 'online guard: mark hub' hqq-max-hub
  ( for i in $(seq 1 4800); do [ -e "$SIGD/hqq-ben-hub" ] && [ -e "$SIGD/hqq-max-hub" ] && break; sleep 0.25; done; sleep 3; : > "$SIGD/hqq-go" ) &
  PG=$!; wait $P2 $P3 $PG; stub_end hqq
  for w in ben max; do
    L=$OUT/hqq_$w/native_play.log
    grep -a 'key 29 down' $L | head -1 | sed "s/^/  note hqq $w: /" | cut -c1-120
    grep -aE 'QUICK MATCH: (no open game|[0-9]+ games answered|an Anyone game made)|search over|the ROOM screen up|<- gjoi' $L | head -6 | sed "s/^/  note hqq $w: /" | cut -c1-170
  done
  echo "  note hqq: games made: $(cat $OUT/hqq_ben/native_play.log $OUT/hqq_max/native_play.log 2>/dev/null | grep -ac 'QUICK MATCH: an Anyone game made'); the stand-in list's log: $(grep -c announce $OUT/hqq_list.log 2>/dev/null) announce(s)"
fi
# ql_time <log> <who>: QUICK MATCH's last look ended in its time -- from "the last look before a game is made" to its
# end (a game made or one joined) 1.5 s at most (paced: 100 VBlanks, a margin of 10)
ql_time() {
  awk -v w="$2" 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
    /QUICK MATCH: the last look before a game is made/ && !a { a = v }
    a && !e && /QUICK MATCH: an Anyone game made|QUICK MATCH: the last look: [0-9]+ games answered; joining/ { e = v }
    END { if (!a) print "  FAIL " w ": the last look: the case did not run"; else if (!e) print "  FAIL " w ": the last look never ended";
          else print ((e - a <= 100) ? "  ok   " : "  FAIL ") w ": the last look ended " e - a " VBlanks after it began (100 at most)" }' "$1"
}
if want ql; then
  echo "== ql. QUICK MATCH's last look (the stand-in list): two presses at once, nothing listed -- the answers 2 s apart: one game, both in it (qla); the answers at the same moment: recorded (qlb); the list late (qll) or not there (qlu): the game made in the look's time; Back or Esc during it: cancelled (qlc)"
  LBE="B3NATIVE_ONLINE_LOBBY_URL=http://127.0.0.1:$((BASE + 50)) B3NATIVE_ONLINE_LOBBY_TEST_IP=81.2.69.160=$LAN"   # (stub_start's port)
  QENV="${HENV/B3NATIVE_ONLINE_DHT=1/B3NATIVE_ONLINE_DHT=0}"
  QENV="${QENV/PACE_FROM=19000/PACE_FROM=17000}"   # (paced before the hubs: one key delay, one wall time)
  HMX="B3NATIVE_ONLINE_NAME=Max B3NATIVE_ONLINE_PORT=$PM B3NATIVE_ONLINE_KEY_DIR=$K/max"
  for c in ${QL_CASES:-qla qlb}; do
    stub_start $c
    rm -f "$SIGD"/$c-*
    YM=300; [ $c = qla ] && YM=420   # (Max's Yes: 2 s after Ben's, or with it)
    copy ${c}_ben "$BEN $QENV $LBE B3NATIVE_KEYS_ON=file=$SIGW/$c-go:60:29,ask:300:29,car-select:300:29" "" 30000 &
    P2=$!; sig ${c}_ben 'online guard: mark hub' $c-ben-hub
    if [ $c = qla ]; then MK="file=$SIGW/$c-go:60:29,ask:$YM:29,car-select:60:29"; else MK="file=$SIGW/$c-go:60:29,ask:$YM:29,car-select:300:29"; fi
    copy ${c}_max "$HMX $QENV $LBE B3NATIVE_KEYS_ON=$MK" "" 30000 &
    P3=$!; sig ${c}_max 'online guard: mark hub' $c-max-hub
    ( for i in $(seq 1 4800); do [ -e "$SIGD/$c-ben-hub" ] && [ -e "$SIGD/$c-max-hub" ] && break; sleep 0.25; done; sleep 3; : > "$SIGD/$c-go" ) &
    PG=$!; wait $P2 $P3 $PG; sig_end; stub_end $c
    LB=$OUT/${c}_ben/native_play.log LM=$OUT/${c}_max/native_play.log
    for w in ben max; do ok $OUT/${c}_$w/native_play.log 'QUICK MATCH: no open game' "$c $w: his first search found none"; done
    made=$(cat $LB $LM 2>/dev/null | grep -ac 'QUICK MATCH: an Anyone game made')
    if [ $c = qla ]; then
      ql_time $LB "$c ben"; ql_time $LM "$c max"
      ok $LB 'QUICK MATCH: the last look: no open game' "$c ben: his last look found none (he answered first)"
      ok $LM 'QUICK MATCH: the last look: [0-9]* games answered; joining Ben' "$c max: his last look found Ben's game"
      ok $LM 'the ROOM screen up' "$c max: in Ben's ROOM"
      ok $LB '<- gjoi' "$c ben: Max in his game"
      echo "  $([ "$made" = 1 ] && echo "ok  " || echo FAIL) $c: $made game(s) made (one wanted)"
    else
      grep -aE 'QUICK MATCH: the last look' $LB $LM | sed "s#^$OUT/##; s/^/  note /" | cut -c1-170
      echo "  note $c: the answers at the same moment: $made game(s) made (two accepted)"
    fi
  done
  # (one player: the list answering late (5 s) or not there (no list at its address): the last look ends at its time)
  for c in ${QL_ALONE:-qll qlu}; do
    if [ $c = qll ]; then stub_start $c 0 5; LU="$LBE"; else LU="B3NATIVE_ONLINE_LOBBY_URL=http://127.0.0.1:$((BASE + 51)) B3NATIVE_ONLINE_LOBBY_TEST_IP=81.2.69.160=$LAN"; fi
    copy ${c}_ben "$BEN $QENV $LU B3NATIVE_KEYS_ON=hub:600:29,ask:300:29,car-select:300:29" "" 26000
    [ $c = qll ] && stub_end $c
    L=$OUT/${c}_ben/native_play.log
    ql_time $L "$c ben"
    ok $L 'QUICK MATCH: the last look: no open game (0 answered, its time up)' "$c ben: the look's time up, nothing answered"
    ok $L 'the ROOM screen up' "$c ben: his game made, its ROOM"
  done
  # (Back and Esc while the last look's message is up: cancelled, no game made, on the hub)
  for k in 42 41; do
    c=qlc$k
    copy ${c}_ben "$BEN $QENV B3NATIVE_KEYS_ON=hub:600:29,ask:300:29,+30:$k" "" 24000
    L=$OUT/${c}_ben/native_play.log
    ok $L 'QUICK MATCH: the last look before a game is made' "$c ben: the last look began"
    after $L 'QUICK MATCH: the last look before a game is made' 'QUICK MATCH: cancelled' "$c ben: key $k cancelled it"
    none $L 'QUICK MATCH: the last look before a game is made' 'QUICK MATCH: an Anyone game made|joining' "$c ben: no game made, none joined"
  done
fi
if want uf; then
  echo "== uf. PAUSE WHEN UNFOCUSED while ONLINE (the strict-only B3NATIVE_TEST_UNFOCUSED=<file>: the window counts as unfocused while the file exists): the host unfocused from its waiting room through a race and the rematch, then the joiner -- no game holds, the other plays on; offline and unfocused, the game holds"
  for who in ben ann; do
    t=uf$who; F="$PWD/$OUT/$t-away"; rm -f "$F"
    # (the file made at that player's own ROOM: unfocused from the waiting room on, to the copy's end)
    ( L="$OUT/${t}_$who/native_play.log"; for i in $(seq 1 7200); do kill -0 $$ 2>/dev/null || exit 0; grep -qa 'the ROOM screen up' "$L" 2>/dev/null && break; sleep 0.25; done; : > "$F" ) > /dev/null 2>&1 &
    PF=$!
    if [ $who = ben ]; then RACE_HOLD_BEN=${RACE_HOLD_BEN-$MODE_PRESS} RACE_HOLD_ANN=${RACE_HOLD_ANN-$MODE_PRESS_ANN} race $t "B3NATIVE_TEST_UNFOCUSED=$F"
    else ANN0=$ANN; ANN="$ANN B3NATIVE_TEST_UNFOCUSED=$F"; RACE_HOLD_BEN=${RACE_HOLD_BEN-$MODE_PRESS} RACE_HOLD_ANN=${RACE_HOLD_ANN-$MODE_PRESS_ANN} race $t ""; ANN=$ANN0; fi
    kill $PF 2>/dev/null; wait $PF 2>/dev/null; rm -f "$F"
    for w in ben ann; do
      L=$OUT/${t}_$w/native_play.log
      ok $L 'records: this race' "$t $w: the race finished"
      ok $L 'REMATCH: car select led out with the same car' "$t $w: the rematch's car select passed"
      none $L 'native_play: started' 'the window lost the focus; the game holds' "$t $w: the game never held"
      none $L 'native_play: started' 'the host has left|lost the connection to|the safety net' "$t $w: nobody lost"
    done
    L=$OUT/${t}_$who/native_play.log
    ok $L 'the window lost the focus; ONLINE: the game goes on' "$t $who: counted as unfocused (the test aid) -- the game went on"
    # (the unfocused one's clock never stopped: from its ROOM to its last line the VBlanks kept pace with the wall, as the other's)
    awk -v w="$t $who" 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 } /the window lost the focus; ONLINE/ { a = v }
         /VBlanks\/s over the last 600/ && a && v > a { split($0, q, ": "); r = q[3] + 0; if (!lo || r < lo) lo = r }
         END { if (!a) print "  FAIL " w ": its pace: the case did not run"; else print ((lo >= 55) ? "  ok   " : "  FAIL ") w ": its pace while unfocused (the lowest of its VBlanks/s: " lo ")" }' $L
  done
  # (ufmid: the host away for 5 s in mid-race -- another program opened: the file 20 s after its race's start, gone 5 s
  #  later. Its game never holds; its car goes on as the game drives it; both RESULTS the same)
  t=ufmid; F="$PWD/$OUT/$t-away"; rm -f "$F"
  ( L="$OUT/${t}_ben/native_play.log"; for i in $(seq 1 7200); do kill -0 $$ 2>/dev/null || exit 0; grep -qa 'keys: driving' "$L" 2>/dev/null && break; sleep 0.25; done
    sleep 20; : > "$F"; echo "$(date +%s.%N) away" > "$OUT/$t-times"; sleep 5; rm -f "$F"; echo "$(date +%s.%N) back" >> "$OUT/$t-times" ) > /dev/null 2>&1 &
  PF=$!
  RACE_HOLD_BEN=${RACE_HOLD_BEN-$MODE_PRESS} RACE_HOLD_ANN=${RACE_HOLD_ANN-$MODE_PRESS_ANN} race $t "B3NATIVE_TEST_UNFOCUSED=$F"
  kill $PF 2>/dev/null; wait $PF 2>/dev/null; rm -f "$F"
  for w in ben ann; do
    L=$OUT/${t}_$w/native_play.log
    ok $L 'records: this race' "$t $w: the race finished"
    none $L 'native_play: started' 'the window lost the focus; the game holds' "$t $w: the game never held"
    none $L 'native_play: started' 'the host has left|lost the connection to|the safety net' "$t $w: nobody lost"
  done
  ok $OUT/${t}_ben/native_play.log 'the window lost the focus; ONLINE: the game goes on' "$t ben: away 5 s in mid-race (the test aid) -- the game went on"
  sb=$(grep -a 'RESULTS standings: .*finished.*finished' $OUT/${t}_ben/native_play.log | tail -1 | sed 's/.*RESULTS standings: //')
  sa=$(grep -a 'RESULTS standings: .*finished.*finished' $OUT/${t}_ann/native_play.log | tail -1 | sed 's/.*RESULTS standings: //')
  [ -n "$sb" ] && [ "$sb" = "$sa" ] && echo "  ok   $t: both RESULTS the same ($sb)" || echo "  FAIL $t: RESULTS differ or missing (ben: ${sb:-none}; ann: ${sa:-none})"
  # (the race cars' jumps from smooth motion on Ann's copy -- the host's car as she saw it -- around the 5 s)
  awk -v w="$t ann" '/race cars. jump from smooth motion/ && match($0, /remote [0-9A-F]+ [0-9.]+\/[0-9.]+\/[0-9.]+/) { q = substr($0, RSTART, RLENGTH); split(q, a, "/"); if (a[3] + 0 > m) { m = a[3] + 0; at = $0; sub(/: online.*/, "", at) } }
       END { print "  note " w ": the largest a-tick jump of the host'"'"'s car as she drew it: " m + 0 " cm (" at ")" }' $OUT/${t}_ann/native_play.log
  # (offline, the same switch, ONLINE never entered: the game holds while the file exists and goes on once it is gone)
  F="$PWD/$OUT/ufo-away"; rm -f "$F" "$OUT/ufo.out"; rm -rf "$OUT/ufo"
  ( L="$OUT/ufo/native_play.log"
    for i in $(seq 1 4800); do kill -0 $$ 2>/dev/null || exit 0; grep -qa 'native_play: VBlank 9600:' "$L" 2>/dev/null && break; sleep 0.25; done; : > "$F"
    for i in $(seq 1 2400); do kill -0 $$ 2>/dev/null || exit 0; grep -qa 'the game holds' "$L" 2>/dev/null && break; sleep 0.25; done; sleep 10; rm -f "$F" ) > /dev/null 2>&1 &
  PF=$!
  # (paced from 9000 -- the hold is a paced game's -- and the scenario's own length: its key moments all come)
  (ulimit -v 40000000; env B3NATIVE_TEST_UNFOCUSED=$F PACE_FROM=9000 STRICT=1 tools/native/race_check.sh "$BIN" "$OUT/ufo" > "$OUT/ufo.out" 2>&1)
  kill $PF 2>/dev/null; wait $PF 2>/dev/null; rm -f "$F"
  L=$OUT/ufo/native_play.log
  none $L 'native_play: started' '.online-ui. VBlank' "ufo: offline (ONLINE never entered)"
  ok $L 'the window lost the focus; the game holds' "ufo: offline and unfocused: the game holds"
  after $L 'the window lost the focus; the game holds' 'the focus is back; the game goes on' "ufo: the game goes on with the focus back"
  awk '/the window lost the focus; the game holds/ { h = 1; next } h && /VBlanks\/s over the last 600/ && !s { s = $0 } END { if (s) { sub(/.*over the last 600 \(/, "", s); print "  note ufo: the 600 VBlanks around the hold took " s } }' $L | cut -c1-120
fi
# rk_caps <log> <what> <from ERE> <to ERE> [least changes]: the keyboard caps our screens' key strips draw between the two
# lines -- "prompts: keyboard caps" (B3_PROMPT_TRACE: said as they change, every frame's caps the strip's): the first and
# the last both Start = Space and R1 = T (the ROOM's own keys); a panel over the ROOM (its OPTIONS, a question, the chat
# typing) draws the plain map, so each open and close is a change -- at least that many
rk_caps() {
  # (a sixth: a line after <from> that opens the window -- the rematch's ROOM: its first "the ROOM screen up" after REMATCH)
  awk -v w="$2" -v a="$3" -v b="$4" -v least="${5:-1}" -v then="${6:-}" '/prompts: keyboard caps:/ { cur = $0; sub(/.*keyboard caps: /, "", cur) }
       $0 ~ a && !pre && !done { pre = 1; if (then == "") { on = 1; start = cur }; next }
       pre && !on && !done && then != "" && $0 ~ then { on = 1; start = cur; next }
       on && $0 ~ b { on = 0; done = 1; end = cur }
       on && /prompts: keyboard caps:/ { n++ }
       function room(x) { return x ~ /start=Space/ && x ~ /r1=T(,|$)/ }
       END { if (!done) { print "  FAIL " w ": the case did not run (no end of the ROOM)"; exit }
             first = start   # (the caps as the ROOM came up: its own, said as its keys switched to the ROOM)
             print ((room(first) && room(end) && n >= least) ? "  ok   " : "  FAIL ") w ": the ROOM'"'"'s caps first and last Start = Space, R1 = T, " n " changes (" least " at least; last: " end ")" }' "$1"
}
if want rk; then
  echo "== rk. the keyboard's prompts in the waiting room (B3_PROMPT_DEVICE=keyboard): SPACE and T for host and joiner, Space starts the race with everyone ready, and after the room's OPTIONS, the Leave question and the chat the caps are the room's again; T on RESULTS; the rematch's room the same"
  RK="B3_PROMPT_DEVICE=keyboard B3_PROMPT_TRACE=1 B3NATIVE_PAGE_LOG=1"
  # (in each ROOM: X the room's OPTIONS, Esc closes it; Esc the Leave question, Esc its No; T the chat, Esc closes it --
  #  200 VBlanks apart, Ann first; then Ben's Space starts the race)
  RKP="27,+200:41,+200:41,+200:41,+200:23,+200:41"
  RENDER_EXTRA="--size 1280x720" copy rk_ann "$ANN $RK B3NATIVE_ONLINE_TEST_ACCEPT=1 B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_SHOTS_ON=room:250 B3NATIVE_KEYS_ON=car-select:60:29,file=$SIGW/rk-ann-room:200:$RKP" "" 80000 &
  P1=$!; on_hub rk_ann; sig rk_ann 'the ROOM screen up' rk-ann-room
  # (Ben, DEVELOPER MODS on: F9 in the race opens nothing; after the rematch's ROOM he leaves -- Esc, Yes -- and on the
  #  main menu, offline again, F9 opens the overlay. F9 as the console's own script sends it (B3TUNE_OVERLAY_SCRIPT: a key
  #  event in the renderer's window -- the keys of B3NATIVE_KEYS_ON are the game pad's, never the window's): polls 12600
  #  and 12700 in the race, 21000 and 22000 on the main menu)
  printf 'developer_mods = 1\n' > "$OUT/rk_dev.ini"
  RENDER_EXTRA="--size 1280x720 --settings $PWD/$OUT/rk_dev.ini" copy rk_ben "$BEN $RK B3NATIVE_DEVELOPER_MODS=1 B3TUNE_OVERLAY_SCRIPT=12600:open;12700:open;21000:open;22000:open B3NATIVE_ONLINE_TEST_LAPS=1 B3NATIVE_ONLINE_FRIEND_AT=$ANN_PUB@$LAN:$PA B3NATIVE_TEST_AI_DRIVER=1 PACE_FROM=19000 B3NATIVE_SHOTS_ON=room:250 B3NATIVE_KEYS_ON=$INV_KEYS,file=$SIGW/rk-ann-room:1500:$RKP,+300:44,ask:300:29,results:2700:29,room:900:41,ask:300:29,hub:300:41" "" 80000 &
  P2=$!; wait $P1 $P2; sig_end
  for w in ben ann; do
    L=$OUT/rk_$w/native_play.log
    m=$([ $w = ben ] && echo 2 || echo 1)
    ok $L "the screen's own keys: mode $m" "$w: the ROOM's own keys (mode $m)"
    ok $L 'the waiting room: Leave asked' "$w: the Leave question opened"
    rk_caps $L "$w (the ROOM, through OPTIONS, the Leave question and the chat)" 'the ROOM screen up' 'the screen.s own keys: mode [0567] .was [12].' 6
    ok $L 'records: this race' "$w: the race finished"
    awk -v w=$w '/prompts: keyboard caps:/ { cur = $0; sub(/.*keyboard caps: /, "", cur) } /the screen.s own keys: mode 5/ { on = 1; next } on && /the screen.s own keys: mode/ && !c { c = cur; on = 0 }
         END { if (!c) print "  FAIL " w ": RESULTS (mode 5): the case did not run"; else print (c ~ /r1=T(,|$)/ ? "  ok   " : "  FAIL ") w ": RESULTS'"'"' caps R1 = T (" c ")" }' $L
    awk -v w=$w '/the ROOM screen up/ { n++ } END { print (n >= 2 ? "  ok   " : "  FAIL ") w ": the rematch'"'"'s ROOM (" n + 0 " ROOMs)" }' $L
    # (its end: the room's own keys gone, or a message over it -- the host's copy leaving at the run's end: "Ben left, so
    #  the game ended" has its own keys)
    rk_caps $L "$w (the rematch's ROOM)" 'REMATCH: car select led out' 'the screen.s own keys: mode [0567] .was [12].|a message opened' 0 'the ROOM screen up'
  done
  none $OUT/rk_ben/native_play.log 'the waiting room: Leave asked' 'back to the main menu|ONLINE at once \(back' "ben: his Leave question's No kept him in the ROOM"
  ok $OUT/rk_ben/native_play.log 'the race.s start' "ben: Space started the race"
  L=$OUT/rk_ben/native_play.log
  ok $L 'the console is on (DEVELOPER, F9)' "ben: DEVELOPER MODS on (the F9 overlay there offline)"
  awk '/back to the main menu/ { m = 1 } !m && /F9: not while online/ { k = 1 } !m && /the F9 overlay opened/ { bad = 1 }
       m && /overlay script: poll [0-9]+ .*: open/ { k2 = 1 } m && k2 && /the F9 overlay opened/ { ok2 = 1 }
       END { print (k && !bad ? "  ok   " : "  FAIL ") "ben: F9 in the online game opened nothing (\"F9: not while online\")" (k ? "" : " (no F9 refused)")
             print (ok2 ? "  ok   " : "  FAIL ") "ben: F9 on the main menu, offline again, opened the overlay" (k2 ? "" : " (no F9 sent there)") }' $L
fi
if want rw; then
  echo "== rw. RESULTS: the joiner presses To the room early; the host, typing in the chat, sees who waits for its press (named, the chat open); nothing goes on until the host's own To the room"
  # (Ben: T opens the chat 300 VBlanks into RESULTS, Esc closes it 3000 later, To the room 120 after; Ann: To the room 400
  #  in -- earlier the page does not take it yet; Ben's shots while his chat is open, after her press)
  RENDER_EXTRA="--size 1280x720" RACE_HOLD_BEN="results:300:23,+3000:41,+120:29" RACE_HOLD_ANN="results:400:29" race rw "B3NATIVE_SHOTS_ON=results:2000/2400"
  LB=$OUT/rw_ben/native_play.log LA=$OUT/rw_ann/native_play.log
  ok $LA 'RESULTS: To the room pressed told to the host' "ann: her To the room told to the host"
  ok $LB 'RESULTS: player [0-9] pressed To the room: waits for this host' "ben: told Ann waits"
  ok $LB "RESULTS: waiting for this host's To the room: Ann" "ben: his RESULTS names Ann as waiting"
  # (the line there while he typed: named before his chat closed; and nobody back in a room before his own press)
  awk '/waiting for this host.s To the room: Ann/ && !w { match($0, /VBlank [0-9]+/); w = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       /key 23 down/ && !t { match($0, /VBlank [0-9]+/); t = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       t && /key 41 down/ && !e { match($0, /VBlank [0-9]+/); e = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       END { print ((w && t && e && w < e) ? "  ok   " : "  FAIL ") "ben: Ann named while his chat was open (named " w ", chat " t "-" e ")" }' $LB
  bp=$(awk '/key 41 down/ { e = 1 } e && /key 29 down/ { match($0, /VBlank [0-9]+/); print substr($0, RSTART + 7, RLENGTH - 7); exit }' $LB)
  ar=$(awk '/the ROOM screen up/ { n++; if (n == 2) { match($0, /VBlank [0-9]+/); print substr($0, RSTART + 7, RLENGTH - 7); exit } }' $LA)
  [ -n "$bp" ] && [ -n "$ar" ] && echo "  note rw: Ben's To the room at his VBlank $bp; Ann's rematch ROOM at her VBlank $ar"
  none $LA 'RESULTS: To the room pressed told to the host' 'RESULTS: the page.s own leave|back to the main menu' "ann: no way out of RESULTS by itself (only the host's press goes on)"
  ok $LA 'REMATCH: car select led out with the same car' "ann: the rematch after the host's press"
  ok $LB 'REMATCH: car select led out with the same car' "ben: the rematch"
fi
if want tpf9; then
  echo "== tpf9. a two-player session's values are shared: DEVELOPER MODS on, F9 in the session opens nothing (its edits would split the two games; F9 offline: step rk)"
  dht_node "$OUT/dht_node_tpf9.log"
  DHTENV="B3NATIVE_ONLINE_DHT=1 B3NATIVE_ONLINE_DHT_BOOT=$LAN:$DHTP B3NATIVE_ONLINE_DHT_PRIVATE=1 B3NATIVE_ONLINE_DHT_LOG=1"
  TPE="B3NATIVE_TWO_PLAYER_MAX_VBLANKS=${TP_SESSION_VBLANKS:-14000}"
  printf 'developer_mods = 1\n' > "$OUT/tpf9_dev.ini"
  # (Ben: in the session, on its main menu, F9 twice: nothing opens. Then the session's way to the DEVELOPER tab -- the
  #  race's pause menu needs a race; its main menu has SETTINGS: five rows down, Enter, then Tab through the page's tabs,
  #  each shot -- to see where an edit would come from)
  RENDER_EXTRA="--settings $PWD/$OUT/tpf9_dev.ini" copy tpf9_ben "$BEN $TPE B3NATIVE_DEVELOPER_MODS=1 B3TUNE_OVERLAY_SCRIPT=3000:open;3010:close;5000:open;5010:close;7000:open;7010:close;20000:open;22000:open;24000:open;26000:open;28000:open;30000:open;32000:open;34000:open;36000:open;38000:open;40000:open B3NATIVE_TWO_PLAYER_BOOT_TO=2 B3NATIVE_TWO_PLAYER_KEYS_ON=main-menu:300:66,+300:66,+300:81,+40:81,+40:81,+40:81,+40:81,+60:29,+300:43,+300:43,+300:43 B3NATIVE_TWO_PLAYER_SHOTS_ON=main-menu:600/760/910/1060 B3NATIVE_ONLINE_DHT=0 PACE_FROM=16000 B3NATIVE_TWO_PLAYER_ROOT=$OUT/tpf9_ben_card B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+250:29,twoplayer:240:29,twoplayer-ask:300:82,+100:29" "" ${TP_VBLANKS:-60000} &
  P1=$!; sig tpf9_ben 'TWO-PLAYER MODES: HOST (waiting' tpf9-ben-waiting
  waitsig tpf9-ben-waiting
  TPCODE=$(grep -ao 'two-player: hosting (START AT [0-9]*), the code [0-9A-Z-]*' "$OUT/tpf9_ben/native_play.log" | tail -1 | awk '{print $NF}')
  copy tpf9_ann "$ANN $TPE $DHTENV B3NATIVE_TWO_PLAYER_ROOT=$OUT/tpf9_ann_card PACE_FROM=19000 B3NATIVE_ONLINE_UI_TYPED=$TPCODE B3NATIVE_KEYS_ON=hub:600:81,+50:81,+50:81,+50:81,+50:81,+50:81,+50:81,+250:29,twoplayer:240:81,+60:29,keypad:300:40" "" ${TP_VBLANKS:-60000} &
  P2=$!; wait $P1 $P2; sig_end; kill $NODE 2>/dev/null; wait $NODE 2>/dev/null
  L=$OUT/tpf9_ben/native_play.log
  ok $L 'the console is on (DEVELOPER, F9)' "ben: DEVELOPER MODS on"
  ok $L 'both games restart into the session' "ben: the session began"
  awk '/both games restart into the session/ { s = 1 } s && /SETTINGS opened/ { o = 1 } END { print (o ? "  note" : "  note") " ben: the session'"'"'s SETTINGS page " (o ? "opened (its tabs shot: tpf9_ben/shots)" : "not opened") }' $L
  # (the session restarts the renderer: its polls from 0 again, the script's with them. F9 at polls 3000, 5000, 7000, each
  #  closed 10 polls later -- before the session the offline boot / main menu, held 10 polls and before any key group;
  #  in the session the presses to see. From poll 20000 on: Ben online before the session (refused); the session's game runs with
  #  no mods -- no tuning console installed there at all, or one that refuses)
  awk '/both games restart into the session/ { s = 1 } s && /overlay script: poll [0-9]+ .*: open/ { k++ } s && /the F9 overlay opened/ { bad = 1 }
       s && /no tuning console in this run/ { none = 1 } s && /F9: not while online or in a two-player session/ { ref++ }
       END { print (s && k && !bad ? "  ok   " : "  FAIL ") "ben: F9 in the session opened nothing (" k + 0 " F9s sent; " (none ? "no console in the session" : ref + 0 " refused") ")" (s ? "" : " (no session)") }' $L
fi
# rss_sampler <tag>...: each copy's native_play VmRSS into $OUT/<tag>.rss -- each minute "<seconds> <kB>", and once 2
# minutes into each race "<seconds> <kB> race<n>" (its start: the copy's log, looked at every 5 s); RSSP its pid
rss_sampler() {
  local t0; t0=$(date +%s)
  ( declare -A starts at said; last=-60
    while :; do
      now=$(( $(date +%s) - t0 ))
      for t in "$@"; do
        p=""
        for q in $(pgrep -f 'native_play --game'); do tr '\0' ' ' < /proc/$q/cmdline 2>/dev/null | grep -qF "$OUT/$t/" && { p=$q; break; }; done   # (its main thread renames itself: not pgrep -x)
        [ -n "$p" ] || continue
        kb=$(awk '/^VmRSS/ {print $2}' /proc/$p/status 2>/dev/null)
        [ -n "$kb" ] || continue
        [ $((now - last)) -ge 60 ] && echo "$now $kb" >> "$OUT/$t.rss"
        n=$(grep -ac 'the race.s start' "$OUT/$t/native_play.log" 2>/dev/null)
        if [ "${n:-0}" -gt "${starts[$t]:-0}" ]; then starts[$t]=$n; at[$t]=$now; fi
        if [ "${starts[$t]:-0}" -gt 0 ] && [ "${said[$t]:-0}" -lt "${starts[$t]}" ] && [ $((now - ${at[$t]})) -ge 120 ]; then
          said[$t]=${starts[$t]}; echo "$now $kb race${starts[$t]}" >> "$OUT/$t.rss"
        fi
      done
      [ $((now - last)) -ge 60 ] && last=$now
      sleep 5
    done ) &
  RSSP=$!
}
# rss_check <tag> <who>: no growing memory -- the FAIL limit (H_RSS_MB, 100 MB): the highest minute sample of the run's
# second half at most that much above the first half's highest (its first 3 minutes, the loads, left out); each half's
# growth in MB a minute said (a slow leak under the limit shows there); race 2's sample 2 minutes in against race 1's
rss_check() {
  [ -s "$OUT/$1.rss" ] || { echo "  FAIL $2: no memory samples"; return; }
  awk -v w="$2" -v lim="${H_RSS_MB:-100}" 'NF == 3 { r[$3] = $2; next } $1 >= 180 && $2 > 0 { t[n] = $1; s[n++] = $2 } END {
      if (n < 4) { print "  FAIL " w ": " n " memory samples after the loads (4 wanted)"; exit }
      h = int(n / 2)
      for (i = 0; i < n; i++) { if (i < h) { if (s[i] > a) a = s[i] } else { if (s[i] > b) b = s[i] } }
      g1 = (s[h - 1] - s[0]) / 1024 / ((t[h - 1] - t[0]) / 60 + 1e-9); g2 = (s[n - 1] - s[h]) / 1024 / ((t[n - 1] - t[h]) / 60 + 1e-9)
      d = (b - a) / 1024
      print ((d <= lim) ? "  ok   " : "  FAIL ") w ": memory " int(a / 1024) " MB at most in the first half, " int(b / 1024) " MB in the second (" (d >= 0 ? "+" : "") int(d) " MB; " lim " at most; " n " samples a minute apart)"
      printf "  note %s: growth %.1f MB a minute in the first half, %.1f in the second\n", w, g1, g2
      if (("race1" in r) && ("race2" in r)) printf "  note %s: 2 minutes into each race: %d MB, then %d MB (%+d)\n", w, r["race1"] / 1024, r["race2"] / 1024, (r["race2"] - r["race1"]) / 1024
      else print "  note " w ": no sample 2 minutes into both races" }' "$OUT/$1.rss"
}
# lap_check <log> <who>: the lap counter's lines -- each race's counter up to its laps
lap_check() {
  awk -v w="$2" 'BEGIN { r = 0 } /the player.s lap counter/ { split($0, a, "counter "); split(a[2], b, " "); lap = b[1] + 0; of = b[3] + 0; if (any && lap < last) r++; any = 1; last = lap; if (!(r in top) || lap > top[r]) top[r] = lap; laps[r] = of }
       END { s = ""; for (i = 0; i <= r; i++) s = s " race " i + 1 ": " top[i] " of " laps[i] ";"; print "  note " w ": the lap counter --" s }' "$1"
}
if want h4; then
  hand_meet
  echo "== h4. by hand: a race on CREATE GAME's own defaults (its Random track; the default laps), nothing shortened: started, finished, RESULTS, the rematch by keys, its race to the finish; laps, places, memory (each minute) and the link over the whole length"
  hand_race h4 "$(H_FR_LOOK h4),create:300:81,$H_DN,+150:40,car-select:300:29,room:300:27,$H_INVITE" "results:900:29,results:900:29" "results:900:29,file=$SIGW/h4-ann-room2:300:44,ask:300:29,results:900:29" 125000   # (two 3-lap races of about 39000 VBlanks each)
  sig_n h4_ann 'the ROOM screen up' h4-ann-room2 2
  rss_sampler h4_ben h4_ann
  wait $P1 $P2; kill $RSSP 2>/dev/null; wait $RSSP 2>/dev/null; hand_end
  LB=$OUT/h4_ben/native_play.log LA=$OUT/h4_ann/native_play.log
  ok $LB 'CREATE GAME settings: mode 0' "ben: CREATE on its own defaults (Race)"
  none $LB '.' 'CREATE GAME: row [0-9]* now|CREATE GAME: PLAYERS now' "ben: no row of CREATE GAME changed"
  echo "  note ben: the game's settings: $(grep -ao 'CREATE GAME settings: .*' $LB | tail -1)"
  echo "  note the ROOMs' race: $(grep -ao "the ROOM's race: [^;]*; [^;]*" $LB | sort -u | sed "s/the ROOM's race: //" | tr '\n' '|')"
  for w in ben ann; do
    L=$OUT/h4_$w/native_play.log
    [ "$(grep -ac 'records: this race' $L)" -ge 2 ] && echo "  ok   $w: both races to their finish" || echo "  FAIL $w: $(grep -ac 'records: this race' $L) race(s) finished, 2 wanted"
    lap_check $L $w
    none $L 'the race.s start' 'the host has left|gone \(its goodbye\)|put out of the game|the link to the host lost' "$w: the link stayed up over both races"
    rss_check h4_$w $w
  done
  sb=$(grep -ao 'RESULTS standings: .*' $LB | sed 's/ finished [0-9:.]*//g; s/ lap [0-9]* [0-9.]* km//g' | sort -u | tr '\n' '|')
  sa=$(grep -ao 'RESULTS standings: .*' $LA | sed 's/ finished [0-9:.]*//g; s/ lap [0-9]* [0-9.]* km//g' | sort -u | tr '\n' '|')
  [ -n "$sb" ] && [ "$sb" = "$sa" ] && echo "  ok   the places agree on both copies ($sb)" || echo "  FAIL the places differ: ben '$sb', ann '$sa'"
  # (race 2 against race 1, 2 minutes in: more than 30 MB higher on both copies -- a look, not a FAIL)
  up=0; for w in ben ann; do d=$(awk 'NF == 3 { r[$3] = $2 } END { if (("race1" in r) && ("race2" in r)) print int((r["race2"] - r["race1"]) / 1024); else print "" }' $OUT/h4_$w.rss 2>/dev/null)
    [ -n "$d" ] && [ "$d" -gt 30 ] && up=$((up + 1)); done
  [ $up -eq 2 ] && echo "  note LOOK: race 2 more than 30 MB above race 1 at 2 minutes in, on both copies"
  lb=$(lap_check $LB x | sed 's/.*--//') la=$(lap_check $LA x | sed 's/.*--//')
  [ "$lb" = "$la" ] && echo "  ok   the lap counters agree ($lb)" || echo "  FAIL the lap counters differ: ben '$lb', ann '$la'"
fi
# h4t / rm8 (after the traffic crash in h6b's second game): whole races on a lap track with traffic, on the
# crash's own track (Tropical Drive Eastbound, 3 laps), the invite's game set by B3NATIVE_ONLINE_TEST_TRACK -- not hand
# steps (a switch picks the track: CREATE GAME's TRACK row has no log of its list). The AI driver on both copies
H_TRACK=50534190691D4000   # (Tropical Drive Eastbound: the id as the game's track list holds it, hi << 32 | lo)
# track_race <tag> <Ben's race keys> <Ann's race keys> <vblanks> [Ben's more env]: Ben's FRIENDS invite (its game on H_TRACK),
# Ann's YES, Ben's START
track_race() {
  hand_meet
  dht_node "$OUT/dht_node_$1.log"
  copy $1_ann "$ANN $HENV B3NATIVE_TEST_AI_DRIVER=1 B3NATIVE_KEYS_ON=ask:120:29,car-select:300:29${3:+,$3}" "" $4 &
  P1=$!; on_hub $1_ann; sig $1_ann 'the ROOM screen up' $1-ann-room
  sig $1_ben 'FRIENDS: a friend answered' $1-ben-sees-ann
  for w in ann ben; do [ -s "$K/$w/friends.met" ] && cp "$K/$w/friends.met" "$K/$w/friends.txt"; done
  copy $1_ben "$BEN $HENV B3NATIVE_TEST_AI_DRIVER=1 B3NATIVE_ONLINE_TEST_TRACK=$H_TRACK ${5:-} B3NATIVE_KEYS_ON=$(H_FR_INVITE $1),file=$SIGW/$1-ann-room:300:44,ask:300:29${2:+,$2}" "" $4 &
  P2=$!
}
if want h4t; then
  echo "== h4t. two whole races on the crash's lap track (Tropical Drive Eastbound, 3 laps, its traffic), the rematch by keys: started, finished, RESULTS, both copies to the end; the memory sampled"
  # (a 3-lap race on that track: about 62000 VBlanks of the AI's driving (c87); sized as that plus a third, twice, with the
  #  start, RESULTS and the ROOM: 195000)
  track_race h4t "results:900:29,file=$SIGW/h4t-ann-room2:300:44,ask:300:29,results:900:29" "results:900:29,results:900:29" 195000
  sig_n h4t_ann 'the ROOM screen up' h4t-ann-room2 2
  rss_sampler h4t_ben h4t_ann
  wait $P1 $P2; kill $RSSP 2>/dev/null; wait $RSSP 2>/dev/null; hand_end
  LB=$OUT/h4t_ben/native_play.log LA=$OUT/h4t_ann/native_play.log
  ok $LB 'TEST TRACK: 50534190691D4000' "ben: the game on the crash's track"
  ok $LB "the ROOM's race: Mode Single Race; Track Tropical Drive Eastbound; Laps 3" "ben: Tropical Drive Eastbound, 3 laps"
  for w in ben ann; do
    L=$OUT/h4t_$w/native_play.log
    [ "$(grep -ac 'records: this race' $L)" -ge 2 ] && echo "  ok   $w: both races to their finish" || echo "  FAIL $w: $(grep -ac 'records: this race' $L) race(s) finished, 2 wanted"
    lap_check $L $w
    rss_check h4t_$w $w
  done
  lb=$(lap_check $LB x | sed 's/.*--//') la=$(lap_check $LA x | sed 's/.*--//')
  [ "$lb" = "$la" ] && echo "  ok   the lap counters agree ($lb)" || echo "  FAIL the lap counters differ: ben '$lb', ann '$la'"
fi
if want rm8; then
  echo "== rm8. five races in one ROOM on the crash's lap track (two laps each: wrecks and the traffic born again; about 45000 frames from race to race, the clock through about three times), each to RESULTS and To the room, the next START by keys"
  RM_B="results:900:29"; RM_A="results:900:29"
  for i in 2 3 4 5; do RM_B="$RM_B,file=$SIGW/rm8-ann-room$i:300:44,ask:300:29,results:900:29"; RM_A="$RM_A,results:900:29"; done
  # (a 2-lap race there: about 41000 VBlanks (c87), plus a third, and about 4500 for RESULTS, the ROOM and the load: five
  #  races and the start, 320000)
  track_race rm8 "$RM_B" "$RM_A" 320000 B3NATIVE_ONLINE_TEST_LAPS=2
  for i in 2 3 4 5; do sig_n rm8_ann 'the ROOM screen up' rm8-ann-room$i $i; done
  wait $P1 $P2; hand_end
  for w in ben ann; do
    L=$OUT/rm8_$w/native_play.log
    n=$(grep -ac 'records: this race' $L); [ "$n" -ge 5 ] && echo "  ok   $w: five races to their finish ($n)" || echo "  FAIL $w: $n race(s) finished, 5 wanted"
    none $L "the race's start" 'the host has left|gone \(its goodbye\)|put out of the game' "$w: the link stayed up over all five"   # (from the first race: Ann's log has no TEST TRACK line, Ben's switch)
    page_time $L $w
  done
  ok $OUT/rm8_ben/native_play.log "the ROOM's race: Mode Single Race; Track Tropical Drive Eastbound" "ben: the crash's track"
fi
if want h5; then
  hand_meet
  echo "== h5. by hand: Road Rage at its default length (CREATE GAME: MODE one right, nothing else): its end, its RESULTS, the takedowns logged"
  hand_race h5 "$(H_FR_LOOK h5),create:300:79,+150:81,$H_DN,+150:40,car-select:300:29,room:300:27,$H_INVITE" "results:900:29" "results:900:29" 70000
  wait $P1 $P2; hand_end
  LB=$OUT/h5_ben/native_play.log LA=$OUT/h5_ann/native_play.log
  ok $LB 'CREATE GAME: row 0 now 1 (MODE)' "ben: Road Rage by its key"
  ok $LB 'the ROOM: its mode 1' "ben: his ROOM's mode Road Rage"
  for w in ben ann; do
    L=$OUT/h5_$w/native_play.log
    ok $L 'records: this race' "$w: the Road Rage to its end"
    ok $L 'RESULTS up' "$w: its RESULTS"
    echo "  note $w: takedowns logged: $(grep -ac 'the event "takedown"\|takedown' $L)"
  done
fi

# (the run's end: every check below reads every copy of this run -- each step above it, the hand set's too)
sig_end   # (the last step's moment watchers)
# §9 phase A (2026-12-16: no old online page ever drawn): every copy of this run -- an old page's 2D never
# drawn (the renderer's guard), and every old page current only behind a screen of ours or the held frame
echo "== guard: no old online page drawn (§9 phase A)"
bad=0
for L in "$OUT"/*/native_play.log; do
  [ -f "$L" ] || continue
  if grep -qa 'online guard: game 2D drawn on an old page' "$L"; then echo "  FAIL $(basename "$(dirname "$L")"): game 2D drawn on an old page"; bad=1; fi
done
[ $bad = 0 ] && echo "  ok   no old page's 2D drawn in any copy"

# ---- polish (repl-box, tools/native/online_box_guard.h): the guard check, on every copy this run made (each step's).
# native_play logs "online guard: old page %08X prepared" (a page other than car select entered while ONLINE and not
# racing; CB3ErrorPage included) and "online guard: message box %u/%u shown" (the game's box visible while ONLINE).
# GUARD=1: each such line a FAIL (strict once the replacement's other parts land); otherwise a count per copy (report).
# guard <log> <what>
guard() {
  local n p b so
  n=$(grep -ac '^online guard: ' "$1" 2>/dev/null); n=${n:-0}
  p=$(grep -ac '^online guard: old page' "$1" 2>/dev/null); b=$(grep -ac '^online guard: message box' "$1" 2>/dev/null)
  so=$(grep -ac '^online guard: old sound' "$1" 2>/dev/null)
  if [ "$n" -eq 0 ]; then echo "  ok   guard $2: no old page or message box"; return; fi
  if [ "${GUARD:-0}" = 1 ]; then
    grep -a '^online guard: ' "$1" | sort | uniq -c | sed "s|^ *\([0-9]*\) \(.*\)|  FAIL guard $2: \2 (x\1)|"
  else
    echo "  note guard $2: ${p:-0} old page(s), ${b:-0} message box(es), ${so:-0} old sound(s) withheld (report only; GUARD=1 makes each one fail)$(grep -a '^online guard: unmapped' "$1" | sort -u | sed 's/^online guard: / -- /' | tr '\n' ' ')"
  fi
}
echo "== guard: no old online page or message box (each copy of this run)"
RUN_START=$(( $(date +%s) - SECONDS ))   # (the copies of this run: their logs written since it began; GUARD_ALL=1: every copy in $OUT)
for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do
  t=$(basename "$o" .out)
  [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] || [ -n "${GUARD_ALL:-}" ] || continue
  [ -f "$OUT/$t/native_play.log" ] && guard "$OUT/$t/native_play.log" "$t"
done

# a link that did not open (2026-12-23): its own FAIL, at once readable -- not the misleading lines of a race never run
echo "== the link opened in every copy of this run"
lf=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] || continue
       [ -f "$OUT/$t/native_play.log" ] && grep -a 'link: FAILED to open' "$OUT/$t/native_play.log" | head -1 | sed "s/^/$t: /"
     done)
[ -z "$lf" ] && echo "  ok   every link opened" || echo "$lf" | sed 's/^/  FAIL the link did not open (the run says nothing about its case): /'

# every copy's end (W33): no "crash:" in its log or its race_check output, and the game's own clean end ("renderer ended
# (rc 0), game rc 0"; the renderer's rc 1 only for a shot asked past the copy's last frame -- "2 of 4 shots", the key
# copies' onlinehub shots) -- except a copy a step killed on purpose (its folder's "killed" mark, made by the kill)
echo "== each copy of this run ended cleanly (no crash; the game's own end, unless a step killed it)"
ce=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] || continue
       l="$OUT/$t/native_play.log"; [ -f "$l" ] || continue
       c=$(grep -ah '^crash:\|crash: signal' "$l" "$o" 2>/dev/null | head -1)
       if [ -n "$c" ]; then echo "$t: $c"
       elif [ -e "$OUT/$t/killed" ]; then :
       elif grep -qa 'renderer ended (rc 0), game rc 0' "$l"; then :
       elif grep -qa 'renderer ended (rc 1), game rc 0' "$l" \
            && grep -a 'feed inproc ended:' "$l" | tail -1 | awk 'match($0, /[0-9]+ of [0-9]+ shots/) { split(substr($0, RSTART, RLENGTH), q, " "); m = q[1] < q[3] } END { exit !m }'; then :   # (rc 1: a shot asked past the copy's last frame)
       else echo "$t: no clean end ($(grep -a 'renderer ended' "$l" | tail -1 | sed 's/^native_play: //' | cut -c1-60); last line: $(tail -1 "$l" | cut -c1-100))"
       fi
     done)
[ -z "$ce" ] && echo "  ok   every copy ended cleanly" || echo "$ce" | sed 's/^/  FAIL /'

# a race's turn started again and again (2026-12-24: Party Crash with the AI driver -- no crash replay, its turn logic
# loading the turn every 18 VBlanks, the page flickering and taking no press): the post-race setup's line more than 20
# times in one copy is that loop, a FAIL by itself
echo "== every host's LAN beacon on this run's own port (port $BEACON)"
bw=$(for f in $(ls "$OUT"/*.beacon 2>/dev/null); do [ "$(stat -c %Y "$f")" -ge "$RUN_START" ] && echo "$(basename "$f" .beacon): $(cat "$f") -- the step's copies ended"; done)
[ -z "$bw" ] && echo "  ok   every host's beacon on its own port" || echo "$bw" | cut -c1-220 | sed 's/^/  FAIL /'
# the network's host unchanged while it lives, over every copy of this run whatever drove its races (the hand steps and
# track_race have no check of their own): a change from one player's id to another's is the game's host migration, a
# FAIL unless this copy saw a host go within 15 s before or 20 s after it (a goodbye, a link gone, a host that left or
# lost, a crash) -- the steps that end a host on purpose
host_kept() {   # host_kept <log>: "ok|FAIL <tab> <changes> <tab> <from>><to> at <VBlank>, ..."
  # (the clock: a line's "VBlank N", or the link's own count -- "[online-host] udp N ..." and "[online-host] N ->/<-" --
  #  since the lines of a host's going carry none, and the last "VBlank N" before them can be long before)
  awk 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
       match($0, /^\[online-host\] (udp )?[0-9]+ (->|<-) /) { t = substr($0, RSTART, RLENGTH); gsub(/[^0-9]/, "", t); if (t + 0 > v) v = t + 0 }
       /the network.s host id -?[0-9]+, this player/ { h = $0; sub(/.*host id /, "", h); h += 0
         if (h > 0 && prev > 0 && h != prev && !(bk && v - bk <= 240 && h == by)) { ch[++n] = v; fr[n] = prev; to[n] = h } prev = h > 0 ? h : 0 }
       /link: [^ ]* gone \(|the host has left|the host left|lost the connection to|left, so the game ended|crash: / { gone[++g] = v }
       # (the cure putting a copy back on its link host: the change to it within 4 s is its own, not counted -- the line
       #  itself is judged where it is, a FAIL outside a real cut)
       /while our link holds host -?[0-9]+: back to/ { bk = v; by = $0; sub(/.*: back to /, "", by); by += 0 }
       END { for (i = 1; i <= n; i++) { x = 0; for (j = 1; j <= g; j++) if (gone[j] >= ch[i] - 900 && gone[j] <= ch[i] + 1200) { x = j; break }
               if (!x) { c++; s = s (s == "" ? "" : ", ") fr[i] ">" to[i] " at " ch[i]; continue }
               # (near a host gone: two changes at most -- a survivor claiming first, then the one who won when both
               #  claimed at once -- within 5 s of each other)
               k[x]++; if (!f1[x]) f1[x] = ch[i]
               if (k[x] > 2 || ch[i] - f1[x] > 300) { c++; s = s (s == "" ? "" : ", ") fr[i] ">" to[i] " at " ch[i] " (change " k[x] " near the host gone at " gone[x] ")" } }
             print (c == 0 ? "ok" : "FAIL") "\t" c + 0 "\t" s }' "$1"
}
echo "== the network's host unchanged while it lives (each copy of this run that raced)"
hk=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] && [ -f "$OUT/$t/native_play.log" ] || continue
       grep -qa "the race's start" "$OUT/$t/native_play.log" || continue
       host_kept "$OUT/$t/native_play.log" | awk -F'\t' -v t=$t '$1 == "FAIL" { print t ": the host changed while it lived (" $2 "): " $3 }'
     done)
[ -z "$hk" ] && echo "  ok   no host changed while it lived" || echo "$hk" | cut -c1-240 | sed 's/^/  FAIL /'
# the game's clock at each copy's first race (CLOCK_WANT="ben:44000 ann:normal ..." -- by the copy tag's last part; the
# copies set by B3NATIVE_ONLINE_TEST_CLOCK=<n>, check runs only): the race's counter from the copy's frame-0 clocksync
# line must be <n> to <n>+3000 (the 16-bit clock wrapped as it should), "normal" under 43690. A copy that raced with no
# counter logged is a FAIL, not a pass on nothing
if [ -n "${CLOCK_WANT:-}" ]; then
  echo "== the game's clock at each copy's first race (CLOCK_WANT: $CLOCK_WANT)"
  for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
    [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] && [ -f "$OUT/$t/native_play.log" ] && [ ! -e "$OUT/$t/killed" ] || continue   # (a copy a step killed: no race of its own)
    grep -qa "the race's start" "$OUT/$t/native_play.log" || continue
    want=$(for kv in $CLOCK_WANT; do [ "${kv%%:*}" = "${t##*_}" ] && echo "${kv#*:}"; done | head -1)
    [ -n "$want" ] || continue
    # (the switch's own line on every copy, the host too: "online_test_clock: VBlank <v>: race start: this copy's clock
    #  <c> (the race's base)"; a joiner's frame-0 clocksync line when it is not there)
    if ! grep -qa '^online_test_clock: on' "$OUT/$t/native_play.log"; then echo "  FAIL $t: raced without the test clock (no \"online_test_clock: on\")"; continue; fi
    c=$(grep -aoE "^online_test_clock: VBlank [0-9]+: race start: this copy's clock [0-9]+" "$OUT/$t/native_play.log" | head -1 | grep -oE '[0-9]+$')
    [ -n "$c" ] || c=$(grep -aoE "clocksync: .*race 1 at (its )?frame 0 .*\(counter [0-9]+ here" "$OUT/$t/native_play.log" | head -1 | grep -oE '[0-9]+ here' | cut -d' ' -f1)
    if [ -z "$c" ]; then echo "  FAIL $t: the clock at its first race not logged (wanted $want)"
    elif [ "$want" = normal ]; then [ "$c" -lt 43690 ] && echo "  ok   $t: race 1 at the clock $c (normal)" || echo "  FAIL $t: race 1 at the clock $c, a normal one wanted (under 43690)"
    # (the window: 6000 from the value set -- set on entering online, the clock runs on through the joins and the ROOM, about
    #  half a VBlank each, more with a slow link -- and Road Rage's own 10 s start before its race)
    else sl=6000
      d=$(( (c - want + 65536) % 65536 )); [ $d -le $sl ] && echo "  ok   $t: race 1 at the clock $c (set $want)" || echo "  FAIL $t: race 1 at the clock $c, not where it was set ($want to $((want + sl)))"; fi
  done
fi
# RESULTS left in its normal time once pressed, on every copy of the run: a Cross on the results page (To the room, or the
# host's question) and the page still up 1800 VBlanks (30 s) later -- the game stuck under it (a host migration in a race:
# RESULTS waits two minutes on every copy). A RESULTS nobody pressed may stand to the game's own close: steps that end so
echo "== RESULTS left within 30 s of a press on it (each copy of this run)"
rs=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] && [ -f "$OUT/$t/native_play.log" ] && [ ! -e "$OUT/$t/killed" ] || continue
       results_press "$OUT/$t/native_play.log" $t
     done)
rsn=$(echo "$rs" | grep -a '^NOTE' | cut -f2-); rs=$(echo "$rs" | grep -a '^FAIL' | cut -f2-)
[ -n "$rsn" ] && echo "$rsn" | cut -c1-220 | sed 's/^/  note /'
[ -z "$rs" ] && echo "  ok   every RESULTS left in its time after a press on it (30 s; 50 s with the countdown)" || echo "$rs" | cut -c1-220 | sed 's/^/  FAIL /'
# a copy that held another host than its link's and was put back ("the network's host id X while our link holds host Y:
# back to Y"): never in an ordinary game -- a FAIL on every copy of every step, quoted with the copy and the VBlank before
# it; BACK_TO_OK=1 (a step that splits the game on purpose, a link stalled past its 10 s): a note
echo "== no copy put back to its link's host (each copy of this run)"
bt=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] && [ -f "$OUT/$t/native_play.log" ] || continue
       awk -v t=$t 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
         /the network.s host id -?[0-9]+ while our link holds host -?[0-9]+: back to/ { n++; if (n <= 3) { l = $0; sub(/.*the network.s host id/, "the network'"'"'s host id", l); print t ": VBlank " v ": " l } }' "$OUT/$t/native_play.log"
     done)
# (BACK_TO_CUT="<tags>", the nc steps: on those copies -- a real network cut's -- a "back to" is the cure doing its job and a
#  note, but only after that copy's own link said its host gone, at most twice, and back to the host every other copy of
#  the run held last before its RESULTS; any other stays a FAIL)
lasthost() { awk '/RESULTS up/ { exit } /the network.s host id [0-9]+, this player/ { h = $0; sub(/.*host id /, "", h); h += 0 } END { print h + 0 }' "$1"; }
if [ -z "$bt" ]; then echo "  ok   no copy put back to its link's host"
elif [ -n "${BACK_TO_CUT:-}" ]; then
  echo "$bt" | while read -r line; do t=${line%%:*}; L="$OUT/$t/native_play.log"
    y=$(echo "$line" | sed -n 's/.*: back to \(-*[0-9]*\).*/\1/p'); bad=""
    case " $BACK_TO_CUT " in *" $t "*) ;; *) bad="not a cut copy" ;; esac
    gv=$(awk 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 } /link: [^ ]* gone \(/ { print v; exit }' "$L")
    lv=$(echo "$line" | sed -n 's/.*VBlank \([0-9]*\):.*/\1/p')
    [ -z "$bad" ] && { [ -n "$gv" ] && [ "${lv:-0}" -ge "$gv" ] || bad="before its link said its host gone"; }
    [ -z "$bad" ] && [ "$(grep -ac 'while our link holds host [0-9-]*: back to' "$L")" -gt 2 ] && bad="more than twice"
    if [ -z "$bad" ] && [ -n "${BACK_TO_HOST_TAG:-}" ] && [ "$t" != "$BACK_TO_HOST_TAG" ]; then
      [ "$(lasthost "$OUT/$BACK_TO_HOST_TAG/native_play.log")" = "$y" ] || bad="back to $y, but the host $BACK_TO_HOST_TAG held $(lasthost "$OUT/$BACK_TO_HOST_TAG/native_play.log")"
    elif [ -z "$bad" ]; then for o2 in $(ls "$OUT"/*.out); do t2=$(basename "$o2" .out); case $t2 in keys_*|$t) continue ;; esac
      [ -f "$OUT/$t2/native_play.log" ] && grep -qa "the race's start" "$OUT/$t2/native_play.log" || continue
      case " $BACK_TO_CUT " in *" $t2 "*) continue ;; esac
      [ "$(lasthost "$OUT/$t2/native_play.log")" = "$y" ] || bad="back to $y, but $t2 held $(lasthost "$OUT/$t2/native_play.log")"
    done; fi
    [ -z "$bad" ] && echo "  note $line (the cure in a cut: after its gone, to the others' host)" | cut -c1-220 || echo "  FAIL $line ($bad)" | cut -c1-220
  done
else echo "$bt" | cut -c1-220 | sed "s/^/  $([ "${BACK_TO_OK:-0}" = 1 ] && echo note || echo FAIL) /"; fi
# a host claim the cure stopped (a copy's link still holds the host): noted per copy, not failed -- a flip that did not happen
hc=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] && [ -f "$OUT/$t/native_play.log" ] || continue
       n=$(grep -ac "a host claim while our link holds the host: not taken" "$OUT/$t/native_play.log"); [ "$n" -gt 0 ] && echo "$t: $n"
     done)
[ -n "$hc" ] && echo "  note host claims stopped (our link still held the host): $(echo "$hc" | tr '\n' ' ')"
# the network sims each copy was meant to have (SIM_WANT="all:40" or "ben:20 ann:120 ...", by the copy tag's last part:
# the delay in ms both sims hold what this copy receives): each copy that raced logs both, with that delay -- a run
# meant to be slow that ran at 1 ms is a FAIL, not a pass
if [ -n "${SIM_WANT:-}" ]; then
  echo "== the network sims on each copy (SIM_WANT: $SIM_WANT)"
  for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
    [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] && [ -f "$OUT/$t/native_play.log" ] || continue
    grep -qaE "the ROOM screen up|QUICK MATCH: an Anyone game made|CREATE GAME: the game made" "$OUT/$t/native_play.log" || continue   # (in a game: raced or not)
    want=$(for kv in $SIM_WANT; do k=${kv%%:*}; { [ "$k" = all ] || [ "$k" = "${t##*_}" ]; } && echo "${kv#*:}"; done | tail -1)
    [ -n "$want" ] || continue
    for sim in "link sim" "udp sim"; do
      # (its start line, "[online-host] link: link sim: loss ..." / "[online-host] udp sim: loss ...": the udp sim also logs
      #  running counts after the same prefix)
      l=$(grep -ao "$sim: loss [^(]*" "$OUT/$t/native_play.log" | head -1)
      echo "$l" | grep -q "delay $want ms" && echo "  ok   $t: $sim, delay $want ms (${l#*: })" || echo "  FAIL $t: $sim not at delay $want ms (${l:-no line})"
    done
    # (paced from its first ROOM or game to its first RESULTS -- where the delay matters; after a race the front end catches
    #  up faster -- every 600-VBlank count 50 to 70 a second: the delay in game time as a player's; the keys runs alone)
    case $t in keys_*) continue ;; esac
    awk -v t=$t 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
         /the ROOM screen up|QUICK MATCH: an Anyone game made|CREATE GAME: the game made/ { on = 1 }
         /RESULTS up/ { on = 0 }
         on && /VBlanks\/s over the last 600/ { split($0, q, "VBlank [0-9]+: "); r = q[2] + 0; n++; if (r < 50 || r > 70) { b++; if (!w || r > w) w = r } }
         END { if (!n) print "  FAIL " t ": its pace not logged after its ROOM"
               else if (b * 4 > n) print "  FAIL " t ": not paced: " b " of " n " counts off 60 (up to " w " VBlanks a second): the delay would not be a player'"'"'s"
               else print "  ok   " t ": paced, " n " counts at about 60 VBlanks a second" (b ? " (" b " off, up to " w ": a rematch'"'"'s transition)" : "") }' "$OUT/$t/native_play.log"
  done
fi
# the reliable-message filter's summary at each copy's end (the test clock on): any message dropped as older a FAIL
echo "== the reliable-message filter (each copy of this run with the test clock)"
fo=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] && [ -f "$OUT/$t/native_play.log" ] || continue
       grep -ao 'online_test_clock: filter summary: .*' "$OUT/$t/native_play.log" | tail -1 | sed "s/^online_test_clock: filter summary: /$t\t/"
     done)
if [ -z "$fo" ]; then echo "  note no copy with the test clock's filter summary"
else echo "$fo" | while IFS="$(printf '\t')" read -r t sm; do
       o=$(echo "$sm" | sed 's/ dropped as older.*//; s/.*, //'); read -r b x st <<< "$(big_drops "$OUT/$t/native_play.log")"
       if [ "${o:-0}" -gt 0 ] && [ "$b" -gt 0 ]; then echo "  FAIL $t: $sm -- $b of another host's (300 or more apart)"
       elif [ "${st:-0}" -gt 0 ]; then echo "  note $t: $sm -- the 300-or-more ones within the stall's own span (${STALL_MS} ms): its held resends"
       elif [ "${o:-0}" -gt 0 ]; then echo "  note $t: $sm -- all logged ones within 300: the same host's resends overtaken"
       else echo "  ok   $t: $sm"; fi
     done | cut -c1-220; fi
# every Start the host pressed started a race, or was pressed again: a Start refused (or let go) with nothing after it
# within 30 s -- no race's start, no other Start, the ROOM still up -- is a run left to sit to its end
echo "== every Start pressed started a race or was pressed again (each copy of this run)"
ns=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] && [ -f "$OUT/$t/native_play.log" ] && [ ! -e "$OUT/$t/killed" ] || continue
       awk -v t=$t 'match($0, /VBlank [0-9]+/) { v = substr($0, RSTART + 7, RLENGTH - 7) + 0 }
         /the ROOM: Start \(Start anyway\? Yes\)|the ROOM: Start \(Space\)|the ROOM: Start \(Space\) refused/ { if (p && v - p > 1800 && !ok) bad = bad " " p; p = v; ok = 0; next }
         p && /the race.s start: [0-9.]* s from now|the ROOM screen closed|the host has left|RESULTS up|online guard: mark hub/ { ok = 1 }
         END { if (p && !ok && v - p > 1800) bad = bad " " p; if (bad != "") print t ": a Start at VBlank" bad " started nothing, never pressed again" }' "$OUT/$t/native_play.log"
     done)
[ -z "$ns" ] && echo "  ok   every Start started a race or was pressed again" || echo "$ns" | cut -c1-200 | sed 's/^/  FAIL /'
# the traffic body watch (every copy: B3NATIVE_TRAFFIC_BODY_WATCH=1, check runs only -- it reports, never skips or
# repairs): any "traffic_body_watch: FAULT" line a FAIL; its race summaries (the online dead queue's depth, countdowns
# written while running, wrecks dying on a slot born again, vehicles put on the dead list) kept as notes
echo "== the traffic body watch (each copy of this run): no fault"
tw=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] || continue
       [ -f "$OUT/$t/native_play.log" ] || continue
       grep -a '^traffic_body_watch: FAULT' "$OUT/$t/native_play.log" | head -5 | sed "s/^/$t: /"
       # (a copy that raced with no watch on: the block would say ok for nothing -- a FAIL)
       grep -qa "the race's start" "$OUT/$t/native_play.log" && ! grep -qa '^traffic_body_watch: on' "$OUT/$t/native_play.log" \
         && echo "$t: raced without the traffic watch (no \"traffic_body_watch: on\": binaries without it, or the switch not set)"
     done)
[ -z "$tw" ] && echo "  ok   no traffic body fault" || echo "$tw" | cut -c1-220 | sed 's/^/  FAIL /'
for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
  [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] || continue
  [ -f "$OUT/$t/native_play.log" ] && grep -a '^traffic_body_watch: race summary' "$OUT/$t/native_play.log" | sed "s/^traffic_body_watch: race summary /  note $t: traffic watch: /" | cut -c1-260
done
# (over the run: the deepest queue, the countdowns written while running and the wrecks on a slot born again, summed)
for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
  [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] && [ -f "$OUT/$t/native_play.log" ] && grep -a '^traffic_body_watch: race summary' "$OUT/$t/native_play.log"
done | awk '{ for (i = 1; i <= NF; i++) { if ($i == "most") { d = $(i+1) + 0; if (d > dmax) dmax = d } if ($i == "countdowns" && $(i+1) == "written") ow += $(i-1); if ($i == "wrecks") wr += $(i-1) } n++ }
  END { if (n) printf "  note traffic watch over the run: %d race summaries, the dead queue at most %d deep, %d countdowns written while still running, %d wrecks dying on a slot born again\n", n, dmax, ow, wr }'
echo "== no race restarting over and over (each copy of this run)"
rl=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] || continue
       l="$OUT/$t/native_play.log"; [ -f "$l" ] || continue
       n=$(grep -ac 'the post-race setup ran after an online race' "$l")
       [ "$n" -gt 20 ] && echo "$t: the post-race setup ran $n times (the turn restarts over and over)"
     done)
[ -z "$rl" ] && echo "  ok   no race restarted over and over" || echo "$rl" | sed 's/^/  FAIL /'
# (an honest host's PARAMS always pass safe_params -- a line that one was made safe is a FAIL here:
#  the game's own values, or a list the check takes for the game's, would be wrong)
ps=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] || continue
       l="$OUT/$t/native_play.log"; [ -f "$l" ] || continue
       grep -qa "values the game cannot take" "$l" && echo "$t: $(grep -a 'values the game cannot take' "$l" | head -1 | cut -c1-120)"
     done)
[ -z "$ps" ] && echo "  ok   no host's PARAMS made safe (every game's values the game's own)" || echo "$ps" | sed 's/^/  FAIL /'

# every key group fired (W32): a copy's B3NATIVE_KEYS_ON groups (the entries not "+": a "+" key is its group's) fire in
# order, each logging 'the event "<name>": group N's' -- the last group's number is the count given, or the case a group
# waited for never came (its later checks then say nothing). RACE_EXPECT="<ERE>|...": lines each copy's log must have
# (e.g. "the game.s question 313"). A copy a step killed is not asked
echo "== every key group fired (each copy of this run)"
kf=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] || continue
       l="$OUT/$t/native_play.log"; [ -f "$l" ] && [ -s "$OUT/$t.keys" ] && [ ! -e "$OUT/$t/killed" ] || continue
       want=$(tr ',' '\n' < "$OUT/$t.keys" | grep -vc '^+')
       got=$(grep -ao "the event \"[^\"]*\": group [0-9]*" "$l" | sed 's/.*group //' | sort -n | tail -1)
       # (a step may write "$OUT/<copy>/keys_unneeded": "<groups needed> <why>" -- the rest never needed, a note)
       need=$want; why=""
       [ -s "$OUT/$t/keys_unneeded" ] && { need=$(head -1 "$OUT/$t/keys_unneeded" | cut -d' ' -f1); why=$(head -1 "$OUT/$t/keys_unneeded" | cut -d' ' -f2-); }
       if [ "${got:-0}" -lt "$need" ]; then
         nxt=$(tr ',' '\n' < "$OUT/$t.keys" | grep -v '^+' | sed -n "$(( ${got:-0} + 1 ))p" | cut -d: -f1 | sed 's|.*/||')
         echo "$t: ${got:-0} of $want group(s) fired; the next waited for '$nxt'"
       elif [ "${got:-0}" -lt "$want" ]; then
         echo "NOTE $t: ${got:-0} of $want group(s) fired; the rest not needed: $why"
       fi
     done)
kfn=$(echo "$kf" | grep '^NOTE ' | sed 's/^NOTE /  note /'); kf=$(echo "$kf" | grep -v '^NOTE ' | grep -v '^$')
[ -n "$kfn" ] && echo "$kfn"
[ -z "$kf" ] && echo "  ok   every key group fired" || echo "$kf" | sed 's/^/  FAIL /'
if [ -n "${RACE_EXPECT:-}" ]; then   # (each pattern in some copy of this run; "<tag>:<ERE>" in that copy's own)
  logs=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
           [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] && [ -f "$OUT/$t/native_play.log" ] && echo "$t"; done)
  printf '%s\n' "$RACE_EXPECT" | tr '|' '\n' | while read -r e; do
    [ -z "$e" ] && continue
    tags=$logs; p=$e
    case "$e" in [a-z]*_[a-z]*:*) tags=${e%%:*}; p=${e#*:} ;; esac
    hit=$(for t in $tags; do grep -qaE -- "$p" "$OUT/$t/native_play.log" 2>/dev/null && echo "$t" && break; done)
    [ -n "$hit" ] && echo "  ok   expected '$p' ($hit)" || echo "  FAIL expected '$p': in no copy ($(echo $tags | tr '\n' ' '))"
  done
fi

# the safety net (2026-12-23): a transit given up and taken to the hub or the main menu by it -- never needed in a check:
# each one a FAIL (the page it was left on says what to fix)
echo "== the safety net (each copy of this run): never needed"
sn=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] || continue
       [ -f "$OUT/$t/native_play.log" ] && grep -a 'the safety net: a transit given up' "$OUT/$t/native_play.log" | sed "s/^/$t: /"
     done)
if [ -z "$sn" ]; then echo "  ok   the safety net never needed"; else echo "$sn" | sed 's/^/  FAIL /'; fi
ck=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] || continue
       [ -f "$OUT/$t/native_play.log" ] && grep -a 'no post-race setup seen in 5 s\|post-race setup.s hook NOT installed' "$OUT/$t/native_play.log" | sed "s/^/$t: /"
     done)
[ -z "$ck" ] && echo "  ok   RESULTS' lead-out always after the post-race setup" || echo "$ck" | sed 's/^/  FAIL /' 

# phase B's acceptance (2026-12-17): no press synthesized for, or routed into, a hidden game page -- each one
# logged "online guard: hidden press: <where>" (online_ui, nativepad; menus' and polish's alike). A count per kind over
# this run's copies: WARN now, FAIL with HIDDEN_STRICT=1 (once phase B lands: the count must be zero)
echo "== hidden presses (each copy of this run): zero before a package for players"
# (by kind: box 313's YES only from the player's own answer, RESULTS' To the room only right after a key press -- else a
#  FAIL; box 313's NO the player's or closed by us: a note; NO with no popup to ask (answer_no_then_hub): WARN; every
#  other kind as before: WARN, FAIL with HIDDEN_STRICT=1)
hp=$(for o in $(ls -tr "$OUT"/*.out 2>/dev/null); do t=$(basename "$o" .out)
       [ "$(stat -c %Y "$o")" -ge "$RUN_START" ] || [ -n "${GUARD_ALL:-}" ] || continue
       [ -f "$OUT/$t/native_play.log" ] || continue
       awk -v strict="${HIDDEN_STRICT:-0}" '
         function vb() { return match($0, /VBlank [0-9]+/) ? substr($0, RSTART + 7, RLENGTH - 7) + 0 : -1 }
         /key (29|44) down/ { k = vb() }
         /online guard: hidden press: / { w = $0; sub(/.*hidden press: /, "", w); sub(/ at VBlank [0-9]+$/, "", w); v = vb()
           if (w ~ /^box 313.s first button/) kind = (w ~ /; the player.s\)/) ? "note" : "FAIL"
           else if (w ~ /RESULTS. To the room/) { kind = (k && v - k <= 10) ? "note" : "FAIL"; if (kind == "FAIL") w = w " -- no key press before it" }
           else if (w ~ /^box 313.s second button/) kind = (w ~ /; (the player.s|closed by us)\)/) ? "note" : (w ~ /; no popup\)/) ? "WARN" : (strict == 1 ? "FAIL" : "WARN")
           else kind = (strict == 1 ? "FAIL" : "WARN")
           print kind "\t" w }' "$OUT/$t/native_play.log"
     done | sort | uniq -c | sort -rn)
if [ -z "$hp" ]; then echo "  ok   no hidden press"
else
  echo "$hp" | sed "s/^ *\([0-9]*\) \([A-Za-z]*\)\t\(.*\)/  \2 hidden press: \3 (x\1)/" | sed 's/^  note /  note /'
fi
