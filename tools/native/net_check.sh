#!/bin/bash
# net_check.sh -- online play's two-process proof (online1, docs/online.md): two native_play runs on this machine,
# offscreen, in one online session over 127.0.0.1 (nothing leaves the machine), playing the multiplayer scenario
# (tools/native/race_check.sh SCENARIO=multiplayer: the MULTIPLAYER setup pages, both players' car select, the
# split-screen race): the host plays the scenario's port-1 keys, the joiner its port-2 keys (race_check NET=host|join).
#
#   tools/native/net_check.sh [native_play] [out dir]      (default build/native_play, build/net_check)
#
# MODES (default "clean bad desync"; each one a pair of runs, one after the other):
#   clean   input delay NET_DELAY (default 3), a state check every VBlank: both runs PASS race_check, both say "all
#           equal" with a check compared on (nearly) every VBlank, and the two runs' RAM hashes (B3NATIVE_RAM_HASH,
#           every 100 VBlanks) and screenshots are the same
#   bad     the same over a bad network on both sides (--net-sim BAD_NET, default 5 ms late + up to 15 ms jitter, so
#           datagrams overtake each other; 10 % lost, 5 % sent twice): as clean, stalls counted, and the RAM hashes and
#           shots equal to the clean pair's (the same inputs on the same VBlanks, whatever the network did)
#   desync  the joiner gives its game the host's report with Cross flipped on VBlank DESYNC_AT (default 20000;
#           B3NATIVE_NET_DESYNC): both runs must stop with "DESYNC: the game state at VBlank DESYNC_AT+1" and the last
#           equal check DESYNC_AT
#   zero    input delay 0 (each VBlank waits for the other's report of that VBlank): as clean, and with GOLDEN=<a
#           golden recording's multiplayer folder> (tools/golden/baseline.sh) also the local split-screen run's RAM
#           hashes and shots
#   replay  the host records the session as a replay file (--record-replay; the scenario to REPLAY_VBLANKS, default
#           31500: into the race), then that file is played alone (native_play --replay): every checkpoint must match
#   link    twoplayer (two_player.h): the session over the online link (--two-player-host / --two-player-join; fresh player
#           keys in the out dir, the joiner pinned to the host's key, the host admitting only the joiner's): as clean, and
#           the joiner on the host's card (its own SAVES not given)
#           (LINK_HOST_ENV: more variables for the host only, e.g. eightcol's B3_EIGHT_COLOURS=1)
#   linkreplay  link with the host alone recording a replay (RECORD_REPLAY): the two games equal all the same, and the
#           replay played alone plays as recorded (a session's replay has its main menu: tpreplay)
#   paced   real time (59.94 Hz) for PACED_VBLANKS (default 1200) from the boot, PACED_NET (default 40 ms late + up to
#           10 ms jitter, 2 % lost) on both sides, input delay 3 and then 6: the stalls of each
# Environment: as race_check.sh (B3_GAME_DIR, SAVES); NET_PORT (default 47330).
# eu2p: HOST_GAME / JOIN_GAME=<game folder or disc image>: each side's own disc (default B3_GAME_DIR). A US and a European
# disc (cross-release): the copies compare the game's behaviour (state_digest.h), not raw RAM, so the RAM hashes are not
# compared here (they differ by design: each disc's text and art) and both logs must say the behaviour is compared.
# NET_SCENARIO=<race_check scenario> (default multiplayer): another two-player mode's tour (teamcrush, partycrash).
# HOST_EXTRA / JOIN_EXTRA="NAME=value ...": more environment for one side only (e.g. each side's B3NATIVE_STATE_DIGEST
# file: a desync's first differing item, tools/golden/state_compare.py).
# Last line: "net_check: PASS ..." or "net_check: FAIL <why>". Exit 0 / 1.
set -u
cd "$(dirname "$0")/../.." || exit 1
NP=${1:-build/native_play}
OUT=${2:-build/net_check}
case $NP in /*) ;; *) NP=$PWD/$NP ;; esac
case $OUT in /*) ;; *) OUT=$PWD/$OUT ;; esac
. tools/local_env.sh; b3_local_env .
GAME=${B3_GAME_DIR:-data/game}
MODES=${MODES:-clean bad desync}
PORT=${NET_PORT:-47330}
DELAY=${NET_DELAY:-3}
BAD_NET=${BAD_NET:-5,15,10,5}
DESYNC_AT=${DESYNC_AT:-20000}
PACED_NET=${PACED_NET:-40,10,2}
RAM_GRID=${RAM_GRID:-1-100000:100}
SB=""   # native_play's stdout line-buffered (as tools/golden/baseline.sh)
for f in /usr/libexec/coreutils/libstdbuf.so /usr/lib/coreutils/libstdbuf.so; do [ -f "$f" ] && SB=$f && break; done
mkdir -p "$OUT"
why=""
fail() { why="${why:+$why; }$*"; echo "net_check: $*"; }

pair() {   # pair <name> <both sides' extra net args> [joiner env ...]: the two runs of one session, both race_check's
  local name=$1 d=$OUT/$1 extra=$2 hp
  shift 2
  rm -rf "$d"; mkdir -p "$d"
  env ${SB:+LD_PRELOAD=$SB _STDBUF_O=L} SCENARIO="${NET_SCENARIO:-multiplayer}" STRICT=1 B3NATIVE_RAM_HASH="$RAM_GRID" NET=host ${HOST_ENV:-} \
    ${HOST_GAME:+B3_GAME_DIR="$HOST_GAME"} ${HOST_EXTRA:-} \
    NET_ARGS="${LINK_HOST_ARGS:---net-host --net-bind 127.0.0.1 --net-port $PORT --net-code ${CODE:-NETCHECK} --net-wait 60} $extra" \
    tools/native/race_check.sh "$NP" "$d/host" > "$d/host.txt" 2>&1 &
  hp=$!
  env ${SB:+LD_PRELOAD=$SB _STDBUF_O=L} SCENARIO="${NET_SCENARIO:-multiplayer}" STRICT=1 B3NATIVE_RAM_HASH="$RAM_GRID" NET=join "$@" \
    ${JOIN_GAME:+B3_GAME_DIR="$JOIN_GAME"} ${JOIN_EXTRA:-} \
    NET_ARGS="${LINK_JOIN_ARGS:---net-join 127.0.0.1:$PORT --net-code ${CODE:-NETCHECK} --net-wait 60} $extra" \
    tools/native/race_check.sh "$NP" "$d/join" > "$d/join.txt" 2>&1
  wait "$hp"
  for side in host join; do
    grep -o 'native_play: VBlank [0-9]*: ram\( [0-9a-f]\{8\}\)*' "$d/$side/native_play.log" | sed 's/^native_play: //' > "$d/$side.ram"
    grep '^race_check: shot ' "$d/$side.txt" | awk '{print $3, $4}' > "$d/$side.shots"
    grep -o 'native_play: online: [0-9]* VBlanks in lockstep.*' "$d/$side/native_play.log" | sed 's/^native_play: online: //' > "$d/$side.summary"
    echo "net_check: $name $side: $(cut -c1-110 < "$d/$side.txt" | tail -1)"
    echo "net_check: $name $side: $(cat "$d/$side.summary")"
  done
}
same_game() {   # same_game <name>: the two sides' RAM hashes and shots equal, both all equal, both PASS
  local d=$OUT/$1 side n
  for side in host join; do
    tail -1 "$d/$side.txt" | grep -q '^race_check: PASS' || fail "$1 $side: $(tail -1 "$d/$side.txt" | cut -c1-200)"
    grep -q 'state checks compared, all equal' "$d/$side.summary" || fail "$1 $side: the state checks not all equal ($(cat "$d/$side.summary"))"
    n=$(sed -n 's/.* \([0-9]*\) state checks compared.*/\1/p' "$d/$side.summary")
    # (a check on (nearly) every VBlank the session ran -- the scenario's own length, not a fixed 30000: teamcrush runs
    #  27000, partycrash 30000 with one fewer compared on a side)
    lock=$(sed -n 's/^\([0-9]*\) VBlanks in lockstep.*/\1/p' "$d/$side.summary")
    [ "${n:-0}" -ge "${2:-$(( ${lock:-30010} - 10 ))}" ] || fail "$1 $side: only ${n:-0} state checks compared (of ${lock:-?} VBlanks)"
  done
  [ -s "$d/host.ram" ] || fail "$1: no RAM hashes"
  if grep -q "state checks compare the game's behaviour" "$d/host/native_play.log"; then   # eu2p: a US and a European disc
    for side in host join; do
      grep -q "state checks compare the game's behaviour" "$d/$side/native_play.log" || fail "$1 $side: not a cross-release check"
    done
    echo "net_check: $1: a US and a European disc: the behaviour compared at every check (the RAM hashes differ by design)"
  else
    cmp -s "$d/host.ram" "$d/join.ram" || fail "$1: the two games' RAM hashes differ (first: $(diff "$d/host.ram" "$d/join.ram" | grep -m1 '^<' | cut -c1-40))"
  fi
  [ -s "$d/host.shots" ] || fail "$1: no shots"
  [ -n "${SKIP_SHOTS:-}" ] || cmp -s "$d/host.shots" "$d/join.shots" || fail "$1: the two games' shots differ"
  grep -q "state checks compare the game's behaviour" "$d/host/native_play.log" ||
    echo "net_check: $1: $(wc -l < "$d/host.ram") RAM hash lines and $(wc -l < "$d/host.shots") shots the same on both sides"
}

for m in $MODES; do
  case $m in
  clean)
    pair clean "--net-delay $DELAY --net-check-every 1"
    same_game clean ;;
  bad)
    pair bad "--net-delay $DELAY --net-check-every 1 --net-sim $BAD_NET"
    same_game bad
    if [ -s "$OUT/clean/host.ram" ]; then   # the same inputs on the same VBlanks: the same game as over a clean link
      cmp -s "$OUT/clean/host.ram" "$OUT/bad/host.ram" || fail "bad: the RAM hashes differ from the clean pair's"
      cmp -s "$OUT/clean/host.shots" "$OUT/bad/host.shots" || fail "bad: the shots differ from the clean pair's"
      echo "net_check: bad: the same RAM hashes and shots as the clean pair"
    fi ;;
  desync)
    pair desync "--net-delay $DELAY --net-check-every 1" B3NATIVE_NET_DESYNC="$DESYNC_AT"
    for side in host join; do
      L=$OUT/desync/$side/native_play.log
      grep -o 'native_play: online: VBlank [0-9]*: DESYNC: .*' "$L" | head -1 | sed 's/^/net_check: desync '"$side"': /'
      grep -q "DESYNC: the game state at VBlank $((DESYNC_AT + 1)) differs .*the last equal check: VBlank $DESYNC_AT)" "$L" ||
        fail "desync $side: not reported at VBlank $((DESYNC_AT + 1)) ($(grep -m1 -o 'DESYNC: .*' "$L" | cut -c1-120))"
    done
    grep -q 'B3NATIVE_NET_DESYNC: the other player.s Cross flipped' "$OUT/desync/join/native_play.log" || fail "desync: the joiner did not flip"
    ;;
  zero)
    pair zero "--net-delay 0 --net-check-every 1"
    same_game zero
    if [ -n "${GOLDEN:-}" ]; then   # delay 0: the inputs on the same VBlanks as the local split-screen run's
      cmp -s "$GOLDEN/ram.txt" "$OUT/zero/host.ram" && echo "net_check: zero: the local split-screen run's RAM hashes" ||
        fail "zero: the RAM hashes differ from $GOLDEN's (first: $(diff "$GOLDEN/ram.txt" "$OUT/zero/host.ram" | grep -m1 '^<' | cut -c1-40))"
      cmp -s "$GOLDEN/shots.txt" "$OUT/zero/host.shots" && echo "net_check: zero: the local split-screen run's shots" ||
        fail "zero: the shots differ from $GOLDEN's"
    fi ;;
  replay)
    V=${REPLAY_VBLANKS:-31500}
    HOST_ENV="VBLANKS=$V RECORD_REPLAY=$OUT/replay/session.b3replay" pair replay "--net-delay $DELAY" VBLANKS="$V"
    # (tpreplay: only the host records -- the two games must stay equal all the same: the recorder never samples its own
    #  PC's settings in a session)
    for side in host join; do
      grep -q 'state checks compared, all equal' "$OUT/replay/$side.summary" || fail "replay $side: the state checks not all equal with one side recording ($(cut -c1-160 < "$OUT/replay/$side.summary"))"
    done
    L=$OUT/replay/play.log
    env ${SB:+LD_PRELOAD=$SB _STDBUF_O=L} B3NATIVE_MAX_VBLANKS=$((V + 10)) B3HOST_FATAL_ABORT=1 prlimit --as=10737418240 "$NP" \
      --game "$GAME" --offscreen --no-pace --strict --render-args "--offscreen-live $OUT/replay/play-shots" \
      --replay "$OUT/replay/session.b3replay" > "$L" 2>&1
    R=$(grep -o 'replay: [0-9]* of [0-9]* checkpoints matched.*' "$L")
    echo "net_check: replay: $(grep -o 'replay: [0-9]* pad ops.*checkpoints to VBlank [0-9]*' "$OUT/replay/host/native_play.log"); played alone: ${R:-no result}"
    echo "$R" | grep -q 'it played as recorded' || fail "replay: the session's replay did not play as recorded (${R:-$(tail -1 "$L" | cut -c1-120)})"
    ;;
  link|linkstall|linkreplay)
    # (linkstall: the joiner's game thread stopped for STALL_MS (8000) at VBlank 20000 -- the session's link, served on its own
    #  thread, keeps both: the race goes on, the same on both sides)
    [ "$m" = linkstall ] && JSTALL="B3NATIVE_TWO_PLAYER_TEST_STALL=20000:${STALL_MS:-8000}" || JSTALL=""
    # (linkreplay: the host alone records a replay; the two games equal all the same, and its replay plays alone exactly)
    [ "$m" = linkreplay ] && LINK_HOST_ENV="RECORD_REPLAY=$OUT/linkreplay-session.b3replay${LINK_HOST_ENV:+ $LINK_HOST_ENV}"
    d=$OUT/link-keys; rm -rf "$d"; mkdir -p "$d/key-host" "$d/key-join"   # (not $OUT/link: pair empties it)
    hfp=$("$NP" --online-key-fingerprint "$d/key-host") || fail "link: no host key"
    "$NP" --online-key-fingerprint "$d/key-join" > /dev/null || fail "link: no joiner key"
    jpub=$(sed -n 's/^public //p' "$d/key-join/player_key.txt")
    LP=$((PORT + 10))
    HOST_ENV="B3NATIVE_ONLINE_KEY_DIR=$d/key-host B3NATIVE_TWO_PLAYER_ROOT=$d/card-host${LINK_HOST_ENV:+ $LINK_HOST_ENV}" \
    LINK_HOST_ARGS="--two-player-host $LP --two-player-peer $jpub --two-player-code LINKCHECK --net-check-every 1" \
    LINK_JOIN_ARGS="--two-player-join 127.0.0.1:$LP --two-player-pin $hfp --two-player-port $((LP + 1)) --two-player-code LINKCHECK --net-check-every 1" \
      pair $m "" B3NATIVE_ONLINE_KEY_DIR="$d/key-join" B3NATIVE_TWO_PLAYER_ROOT="$d/card-join" $JSTALL
    SKIP_SHOTS=1 same_game $m   # (each copy draws only its own player's view: the shots differ by design, kept in the out dir)
    for side in host join; do grep -m1 -o 'native_play: two-player: linked with.*' "$OUT/$m/$side/native_play.log" | sed "s/^/net_check: $m $side: /"; done
    if [ "$m" = linkstall ]; then
      grep -q 'a stall of [0-9]* ms (check)' "$OUT/$m/join/native_play.log" && echo "net_check: linkstall: the joiner stalled" || fail "linkstall: no stall"
      grep -q 'gone (nothing from it' "$OUT/$m/host/native_play.log" "$OUT/$m/join/native_play.log" && fail "linkstall: a link lost in the stall" || echo "net_check: linkstall: no link lost"
    fi
    cmp -s "$d/card-host/profile-1.sav" "$d/card-join/profile-1.sav" 2>/dev/null || [ ! -f "$d/card-host/profile-1.sav" ] ||
      echo "net_check: link: note: the two session cards differ at the end (each copy's game wrote its own)"
    if [ "$m" = linkreplay ]; then   # tpreplay: the session's replay played alone (its main menu: the session's, recorded)
      L=$OUT/linkreplay-play.log
      env ${SB:+LD_PRELOAD=$SB _STDBUF_O=L} B3NATIVE_MAX_VBLANKS=40000 B3HOST_FATAL_ABORT=1 prlimit --as=10737418240 "$NP" \
        --game "$GAME" --offscreen --no-pace --strict --replay "$OUT/linkreplay-session.b3replay" > "$L" 2>&1
      R=$(grep -o 'replay: [0-9]* of [0-9]* checkpoints matched.*' "$L")
      echo "net_check: linkreplay: the host's replay played alone: ${R:-no result}"
      echo "$R" | grep -q 'it played as recorded' || fail "linkreplay: the session's replay did not play as recorded (${R:-$(tail -1 "$L" | cut -c1-120)})"
    fi
    ;;
  paced)
    for dl in 3 6; do
      d=$OUT/paced$dl; rm -rf "$d"; mkdir -p "$d"
      for side in host join; do
        case $side in host) na=(--net-host --net-bind 127.0.0.1 --net-port "$PORT" --net-code "${CODE:-NETCHECK}") ;; join) na=(--net-join "127.0.0.1:$PORT" --net-code "${CODE:-NETCHECK}") ;; esac
        env ${SB:+LD_PRELOAD=$SB _STDBUF_O=L} B3NATIVE_MAX_VBLANKS="${PACED_VBLANKS:-1200}" B3HOST_FATAL_ABORT=1 \
          prlimit --as=10737418240 "$NP" --game "$GAME" --offscreen --strict --render-args "--offscreen-live $d/shots-$side" \
          "${na[@]}" --net-wait 60 --net-delay "$dl" --net-sim "$PACED_NET" > "$d/$side.log" 2>&1 &
      done
      wait
      for side in host join; do
        s=$(grep -o 'native_play: online: [0-9]* VBlanks in lockstep.*' "$d/$side.log" | sed 's/^native_play: online: //')
        echo "net_check: paced, delay $dl, $side: ${s:-no summary}"
        [ -n "$s" ] || fail "paced delay $dl $side: no summary ($(tail -1 "$d/$side.log" | cut -c1-120))"
        echo "$s" | grep -q 'all equal' || fail "paced delay $dl $side: not all equal"
      done
    done ;;
  *) fail "unknown mode $m" ;;
  esac
done
if [ -n "$why" ]; then echo "net_check: FAIL $why"; exit 1; fi
echo "net_check: PASS $MODES (input delay $DELAY; out $OUT)"
exit 0
