#!/bin/bash
# online_pkgcheck_selftest.sh: the check's log readers on made-up logs, each with the answer it must give (no game run).
# page_time: RESULTS' first frame says "THE RACE: 0 OF 0 FINISHED" before the standings are in -- nobody done, not
# everyone; the page's time counts from the real "2 OF 2"
set -u
D=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
eval "$(sed -n '/^page_time() {/,/^}/p' "$D/online_pkgcheck.sh")"
eval "$(sed -n '/^host_kept() {/,/^}/p' "$D/online_pkgcheck.sh")"
eval "$(sed -n '/^results_press() {/,/^}/p' "$D/online_pkgcheck.sh")"
fails=0
expect() {   # expect <ok|FAIL> <what> <command...>
  local want=$1 what=$2; shift 2; local got; got=$("$@")
  case "$got" in "  $want "*) echo "ok   $what";; *) echo "FAIL $what: got '$got'"; fails=$((fails + 1));; esac
}
cat > "$T/zero.log" <<'L'
native_play: VBlank 80990: menu page 01E95950, card message box down
[online-ui] VBlank 80990: RESULTS: THE RACE: 0 OF 0 FINISHED
[online-ui] VBlank 80990: RESULTS up (0 players)
[online-ui] VBlank 81020: RESULTS standings: 1 Ben finished 16:30.70, 2 Ann lap 3 18.08 km
[online-ui] VBlank 81020: RESULTS: THE RACE: 1 OF 2 FINISHED
[online-ui] VBlank 83075: RESULTS standings: 1 Ben finished 16:30.70, 2 Ann finished 17:05.33
[online-ui] VBlank 83075: RESULTS: THE RACE: 2 OF 2 FINISHED
native_play: VBlank 83095: menu page 01E95858
L
cat > "$T/held.log" <<'L'
native_play: VBlank 80990: menu page 01E95950, card message box down
[online-ui] VBlank 81020: RESULTS standings: 1 Ben finished 16:30.70, 2 Ann finished 17:05.33
[online-ui] VBlank 81020: RESULTS: THE RACE: 2 OF 2 FINISHED
native_play: VBlank 84000: menu page 01E95858
L
sed -i 's/01E95858/01E958C0/' "$T/zero.log" "$T/held.log"   # (a page outside the results pages)
expect ok   "page_time: 0 OF 0 at RESULTS' first frame is not everyone done" page_time "$T/zero.log" ben
expect FAIL "page_time: a page held 2980 VBlanks past 2 OF 2 still fails"   page_time "$T/held.log" ben
# host_kept: the host's copy reading a joiner's id as the host mid-race, nobody gone (a race begun with the game's
# 16-bit clock past 43690) -- FAIL; the same change just before the host's goodbye (a host that quits) -- ok
cat > "$T/flip.log" <<'L'
[online-ui] VBlank 19613: the network's host id 1, this player's id 1
[online-host] 60010: clocksync: race 4 at frame 0 told to 1 joiner(s)
[online-ui] VBlank 60507: the network's host id 6, this player's id 1
[online-ui] VBlank 60580: the network's host id 1, this player's id 1
L
cat > "$T/quit.log" <<'L'
[online-ui] VBlank 21399: the network's host id 1, this player's id 3
[online-ui] VBlank 24500: the pre-race band closed
[online-host] link: the host: this game is over, no new one
[online-host] link: 172.31.x.x:51010 gone (its goodbye) [wall 6979596]
[online-ui] VBlank 24553: the network's host id 3, this player's id 3
L
# (the host's goodbye 12 s after the last "VBlank N" line, the link's own count since: dated by "udp N" -- ok)
cat > "$T/late.log" <<'L'
[online-ui] VBlank 21399: the network's host id 1, this player's id 4
[online-race] VBlank 26101: a remote car's record
[online-host] udp 26311 <- player 1: 70 bytes (#1297 received; 1157 sent): 2f 01
[online-host] link: the host: this game is over, no new one
[online-host] link: 172.31.x.x:28010 gone (its goodbye) [wall 2268644]
[online-host] udp 26812 -> player 0: 48 bytes (#1500 sent; 1483 received): 1b 01
[online-ui] VBlank 27013: the network's host id 3, this player's id 4
L
hk() { host_kept "$1" | awk -F'\t' '{ print "  " $1 " " $2 " " $3 }'; }
expect FAIL "host_kept: a joiner's id read as the host mid-race, nobody gone" hk "$T/flip.log"
expect ok   "host_kept: the host's own goodbye just before the change"        hk "$T/quit.log"
expect ok   "host_kept: the goodbye dated by the link's own count (no VBlank line near it)" hk "$T/late.log"
# results_press: a copy that reached RESULTS with no page lines (the page log off) is not judged -- a FAIL, never an ok;
# one with its pages, pressed once everyone was done and gone 100 VBlanks later -- ok
cat > "$T/nopages.log" <<'L'
[online-ui] VBlank 30000: RESULTS up (0 players)
[online-ui] VBlank 30030: RESULTS: THE RACE: 2 OF 2 FINISHED
native_play: VBlank 30900: key 29 down (on an event)
[online-ui] VBlank 31000: the ROOM screen up
L
cat > "$T/pages.log" <<'L'
native_play: VBlank 30000: menu page 01E95950, card message box down
[online-ui] VBlank 30000: RESULTS up (0 players)
[online-ui] VBlank 30030: RESULTS: THE RACE: 2 OF 2 FINISHED
native_play: VBlank 30900: key 29 down (on an event)
native_play: VBlank 31000: menu page 01E9583C, card message box down
L
rp() { local o; o=$(results_press "$1" x); if echo "$o" | grep -q '^FAIL'; then echo "  FAIL $o"; elif [ -n "$o" ]; then echo "  note $o"; else echo "  ok   (in its time)"; fi; }
expect FAIL "results_press: RESULTS with no page lines is not judged" rp "$T/nopages.log"
expect ok   "results_press: RESULTS left 100 VBlanks after the press"  rp "$T/pages.log"
# with nobody all done (one still racing): from the press, the host's question and the game's 20 s countdown -- 50 s
mk() { printf '%s\n' "native_play: VBlank 30000: menu page 01E95950, card message box down" "[online-ui] VBlank 30000: RESULTS up (0 players)" \
         "[online-ui] VBlank 30030: RESULTS: THE RACE: 1 OF 2 FINISHED" $2 "native_play: VBlank $1: menu page 01E9583C, card message box down"; }
mk 32800 "native_play:_VBlank_30900:_key_29_down" | sed 's/_/ /g' > "$T/count_ok.log"
mk 34500 "native_play:_VBlank_30900:_key_29_down" | sed 's/_/ /g' > "$T/count_late.log"
mk 34500 "" | sed '$d' > "$T/nopress.log"   # (still up at the copy's end)
mk 30700 "" > "$T/own_ok.log"; mk 37500 "" > "$T/own_late.log"
expect ok   "results_press: nobody all done, out 1900 VBlanks after the press (the countdown)" rp "$T/count_ok.log"
expect FAIL "results_press: nobody all done, still up 3600 VBlanks after the press"       rp "$T/count_late.log"
expect FAIL "results_press: no press and nobody all done is not judged"                   rp "$T/nopress.log"
RESULTS_NO_PRESS=1 expect note "results_press: the same in a step where nobody presses: a note" rp "$T/nopress.log"
# (with neither: a page that left on its own -- the host gone, the game's own countdown -- in its time within 120 s)
expect ok   "results_press: no press, nobody all done, left on its own 700 VBlanks after it came up" rp "$T/own_ok.log"
expect FAIL "results_press: the same, left on its own 7500 VBlanks after"                        rp "$T/own_late.log"
mk 34500 "native_play:_VBlank_30900:_key_41_down" | sed 's/_/ /g' > "$T/esc_late.log"
expect FAIL "results_press: Esc is a press: nobody all done, left 3600 VBlanks after it"      rp "$T/esc_late.log"
echo "online_pkgcheck_selftest: $([ $fails = 0 ] && echo PASS || echo "FAIL ($fails)")"
[ $fails = 0 ]
