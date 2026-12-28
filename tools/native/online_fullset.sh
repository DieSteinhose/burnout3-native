#!/bin/bash
# The merged build's full online set: one script, one result file.
# Usage: tools/native/online_fullset.sh <run folder under build/> <binaries folder: native_play, libb3render.so, dht_node> <the tree the checks come from>
# Six chains at once, their port blocks 1000 apart (27000 / 28000 / 29000 / 30000 / 31000 / 32000: the game moves a taken port up to +500, then
# to one the system picks); the three-copy steps through b3slot triple. Every step runs from a copy of the tree's
# online_pkgcheck.sh in the run folder (the tree may change meanwhile). Keys are tied to the steps' own log events and
# test events (results, ask, band, room, hub, crash-score, go-on, ...), never to a bare VBlank count.
# The one result file: <run folder>/result.txt -- a line per step ("<step> PASS|FAIL (n ok, m FAIL) crashes c"), every
# FAIL line of each step in full under it, and a last line "online_fullset: PASS|FAIL (s steps, f failed)".
# No machine's paths here: the game files B3_GAME_DIR, the memory card saves SAVES, the EU disc B3_EU_GAME, the copies'
# run-slot wrapper B3SLOT (optional: "b3slot"-like, "<wrapper> pair|triple|run <command>"), the libraries
# LD_LIBRARY_PATH as the runs need them -- all from the environment.
: "${B3_GAME_DIR:?B3_GAME_DIR: the game files}" "${SAVES:?SAVES: the memory card saves}" "${B3_EU_GAME:?B3_EU_GAME: the EU disc image}"
export B3_GAME_DIR SAVES
ROOT=$(git rev-parse --show-toplevel); cd "$ROOT"
R=build/${1:?a run folder name}; BIN=${2:?the binaries folder}; TREE=${3:?the tree the checks come from}
slot() { local how=$1; shift; if [ -n "${B3SLOT:-}" ]; then "$B3SLOT" "$how" "$@"; else "$@"; fi; }
# (memory: a copy takes ~3 GB -- at most MAX_COPIES at once over the three chains; a step waits for its copies)
MAX_COPIES=${MAX_COPIES:-7}
take() { while :; do ( flock 8; u=$(cat $R/.copies 2>/dev/null || echo 0); [ $((u + $1)) -le $MAX_COPIES ] || exit 1; echo $((u + $1)) > $R/.copies ) 8>>$R/.copies.lock && return; sleep 10; done; }
give() { ( flock 8; u=$(cat $R/.copies); echo $((u - $1)) > $R/.copies ) 8>>$R/.copies.lock; }
mkdir -p $R/tools; echo 0 > $R/.copies
for f in native_play libb3render.so dht_node; do [ -f $BIN/$f ] || { echo "online_fullset: no $BIN/$f"; exit 1; }; done
cp $TREE/tools/native/online_pkgcheck.sh $TREE/tools/native/online_guard_strict.sh $TREE/tools/native/lobby_stub.py $R/tools/   # (the stand-in list: steps 6 and d2)
{ git -C $TREE log --oneline -1; echo "binaries $BIN (native_play $(sha256sum < $BIN/native_play | cut -c1-16)); checks from $TREE"; } > $R/runs.log
: > $R/result.txt
log() { echo "$(date +%T) $*" >> $R/runs.log; }
EU=$B3_EU_GAME
# (the Crush modes 2-4: step 7's own defaults -- no AI driver, Cross held from the band, each mode's presses on its score
#  pages (online_pkgcheck.sh MODE_PRESS); RACE_AI=1 is refused there, and a RACE_HOLD / RACE_HOLD_BEN given would replace
#  those presses)
pk() {   # pk <pair|triple> <name> <env...>: one step, its result into result.txt
  local how=$1 n=$2 k=2; shift 2
  [ $how = triple ] && k=3
  take $k
  env "$@" bash -c 'slot() { local how=$1; shift; if [ -n "${B3SLOT:-}" ]; then "$B3SLOT" "$how" "$@"; else "$@"; fi; }; slot "$0" bash "$1" "$2" "$3"' $how $R/tools/online_pkgcheck.sh $BIN/native_play $R/$n > $R/$n.log 2>&1
  local rc=$? line crashes
  give $k
  line=$(grep -a 'online_pkgcheck: [PF]' $R/$n.log | tail -1)
  crashes=$(cat $R/$n/*/native_play.log 2>/dev/null | grep -ac 'crash: signal')
  log "$n exit $rc: $line crashes: $crashes"
  { flock 9
    if [ $rc = 0 ] && [ "$crashes" = 0 ] && echo "$line" | grep -q 'PASS'; then echo "$n PASS ${line#*PASS } crashes $crashes"
    else echo "$n FAIL ${line#*: } crashes $crashes"; grep -a '^  FAIL' $R/$n/pkgcheck.txt 2>/dev/null | sed 's/^/    /'; fi
  } 9>>$R/result.txt >> $R/result.txt
}
tour() {   # tour <scenario>: a front-end tour, as a step
  take 1
  SCENARIO=$1 STRICT=1 slot run tools/native/race_check.sh $BIN/native_play $R/rc_$1 > $R/rc_$1.log 2>&1
  give 1
  local last; last=$(tail -1 $R/rc_$1.log)
  log "rc_$1: $(echo "$last" | cut -c1-90)"
  { flock 9; echo "$last" | grep -q '^race_check: PASS' && echo "rc_$1 PASS" || echo "rc_$1 FAIL $(echo "$last" | cut -c1-160)"; } 9>>$R/result.txt >> $R/result.txt
}
# A (27000): the tours, a race, the first steps, the two-player modes, the room's settings, a full game, a taken port
( export PKG_PORT_BASE=27000
  tour online; tour onlinehub
  pk pair race7 STEPS=7
  pk pair steps "STEPS=2 2b 3 4 5"
  pk pair tp STEPS=tp
  pk pair gs2 STEPS=gs2                         # (two GAME SETTINGS visits: the merged build has the ROOM's fix)
  pk triple full STEPS=full
  pk pair pt STEPS=pt
  pk pair pt_game STEPS=pt PT_HOLD=1
  pk pair gt STEPS=gt                           # (the box guard's message during a transit: given up once, no safety net)
  pk pair f5 STEPS=5f                           # (a refused sign-in and a host gone mid-sign-in: the own hub, quiet 4000 VBlanks)
  pk pair vr STEPS=vr                           # (the host runs a newer version: the reason over the own hub, quiet there)
  pk pair lc STEPS=lc                           # (LONG CODE pasted into JOIN WITH CODE: joined, key pinned; another key refused)
  pk pair vm STEPS=vm                           # (the host plays with another mod set: the reason over the own hub)
  pk run bc STEPS=bc                            # (a code no host has: not found, no lobby, quiet after)
  log "chain A done" ) &
# B (28000): RESULTS and the rematch (rl2nd's second race included), the countdown, the pause menu, the ways out, the
# three-copy leaves
( export PKG_PORT_BASE=28000
  pk pair rl STEPS=rl RACE_VBLANKS=95000
  pk pair gl STEPS=gl                           # (the ONLINE page released while its globe is not made: no crash)
  pk pair cd STEPS=cd
  pk pair pz STEPS=pz
  pk pair on3 STEPS=on3
  pk triple q3 STEPS=q3
  pk triple hq3 STEPS=hq3
  pk triple hq3d STEPS=hq3 HQ3_DHT=1            # (the same with the search on: a private DHT node)
  pk triple hg3 STEPS=hg3
  log "chain B done" ) &
# C (29000): the game modes (Team Crush, the Crash modes' Continue), US and EU both ways, the loads and a killed host,
# three players, and Road Rage with three
( export PKG_PORT_BASE=29000
  pk pair teamcrush STEPS=7 PKG_ENV=B3NATIVE_ONLINE_TEST_MODE=2 RACE_VBLANKS=60000
  pk pair mode3_press STEPS=7 PKG_ENV=B3NATIVE_ONLINE_TEST_MODE=3 RACE_VBLANKS=60000
  pk pair mode4_press STEPS=7 PKG_ENV=B3NATIVE_ONLINE_TEST_MODE=4 RACE_VBLANKS=60000
  pk pair eu_joiner STEPS=7 PKG_ANN_EXTRA=B3_GAME_DIR=$EU
  pk pair eu_host STEPS=7 PKG_BEN_EXTRA=B3_GAME_DIR=$EU
  pk pair eu_joiner_tc STEPS=7 PKG_ENV=B3NATIVE_ONLINE_TEST_MODE=2 RACE_VBLANKS=60000 PKG_ANN_EXTRA=B3_GAME_DIR=$EU
  pk pair eu_host_tc STEPS=7 PKG_ENV=B3NATIVE_ONLINE_TEST_MODE=2 RACE_VBLANKS=60000 PKG_BEN_EXTRA=B3_GAME_DIR=$EU
  pk triple dropload STEPS=dropload
  pk triple killhost STEPS=killhost
  pk triple m5 STEPS=m5
  pk triple rr3a STEPS=rr3a   # (Road Rage, three copies, two BLUE: Max finishes late)
  pk triple rr3b STEPS=rr3b   # (... the host's Leave while Max drives)
  pk triple rr3c STEPS=rr3c   # (... Max's program closed while he drives)
  pk triple tc3 STEPS=tc3     # (Team Crush two players and the records; Max, a third, finds it full -- mods' two seats)
  # (find M's cure: the rematch's NAT rows dropped once on the joiner's side and on the host's, and a very early Start)
  pk pair dn_joiner STEPS=dn PKG_ENV=B3NATIVE_TEST_DROP_NAT=joiner
  pk pair dn_host STEPS=dn PKG_ENV=B3NATIVE_TEST_DROP_NAT=host
  pk pair dn_early STEPS=dn DN_START=30
  log "chain C done" ) &
# D (30000): the hand set -- a player's own ways only (no switch that opens a way in: native_play refuses them); the
# friend steps first (FRIENDS' lookups, the first meeting), then the joins and the ways out
( export PKG_PORT_BASE=30000
  for s in h7 h3 h1 h2 d1 d2 d3 h6; do pk pair $s STEPS=$s; done
  log "chain D done" ) &
# E (31000): GAME SETTINGS' modes (Race to Road Rage to Team Crush: its two seats), the two-seat modes, the whole races
# by hand (memory, laps), and the second read's steps
( export PKG_PORT_BASE=31000
  pk pair gm STEPS=gm
  pk triple seats2 STEPS=seats2   # (mods: Team Crush / Double Impact two seats -- a third refused)
  pk pair h4 STEPS=h4
  pk pair h5 STEPS=h5
  pk pair nw STEPS=nw             # (a launched game is not a newcomer's)
  pk pair kick STEPS=kick
  pk pair fr STEPS=fr
  pk pair ik STEPS=ik
  pk pair lanlate STEPS=lanlate
  pk pair netswap STEPS=netswap
  pk pair port2b STEPS=port2b
  log "chain E done" ) &
# F (32000): menus' proof steps -- RESULTS kept after a killed host (and with a pause), FRIENDS' ADD BY CODE, two players
# of one name, READY by seat, the second race's RESULTS kept, the settings in a row
( export PKG_PORT_BASE=32000
  pk triple hg3k STEPS=hg3k
  pk triple hg3p STEPS=hg3p
  pk pair ac STEPS=ac
  pk triple sn STEPS=sn
  pk triple rd STEPS=rd
  pk pair rl2nd2 STEPS=rl2nd2
  pk run gs1 STEPS=gs1
  log "chain F done" ) &
wait
s=$(grep -c '^[a-z0-9_]* \(PASS\|FAIL\)' $R/result.txt); f=$(grep -c '^[a-z0-9_]* FAIL' $R/result.txt)
echo "online_fullset: $([ "$f" = 0 ] && echo PASS || echo FAIL) ($s steps, $f failed)" >> $R/result.txt
# (the folders of passed steps go; a failed step's are kept for reading, with the result file and runs.log)
for n in $(sed -n 's/^\([a-z0-9_]*\) PASS.*/\1/p' $R/result.txt); do rm -rf "$R/$n" "$R/$n.log"; done
log "all done: $(tail -1 $R/result.txt)"
