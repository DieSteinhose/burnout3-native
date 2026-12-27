#!/bin/bash
# guard_strict <log> <what>: the acceptance checks (online, 2026-12-16): from each race's end or leave to our hub's
# landing, no old page prepared and no game message box shown; and no old page drawn anywhere. Windows from the marks
# (VBlank numbers, not line order): "online guard: mark race-end at VBlank N" (the guard: kInRace falls while ONLINE),
# "online guard: mark leave[ <how>] at VBlank N" and "online guard: mark hub at VBlank N" (online_ui). Two lists of pages
# ("addr:name ..."; 2026-12-16):
#   GUARD_ALLOWED   allowed by design: their logic runs unseen (never drawn, heard or given input) -- never a FAIL
#   GUARD_REMOVING  old pages phase B is replacing: a note now; each one leaves this list (and FAILs) when its
#                   replacement lands. No owner package until it is empty.
# Every other old page prepared in a window, and every game box shown in one: FAIL. "online guard: game 2D drawn on an
# old page" (online_ui, phase A) anywhere: FAIL. "online guard: old sound: <fn> on page <P>" (a sound the guard withheld:
# old pages were heard underneath) anywhere: P allowed -> nothing, being removed -> a note, else FAIL. A window with no hub landing, or a log with no window: FAIL.
# (agreed with online, 2026-12-16; car select 01E94EF0 is never logged; 2026-12-17: the race's results page and its wait
# page run unseen under menus' RESULTS; no page at all -- the race scene, a transit -- has nothing to show: its sounds, as
# FEOnlineUpdatePlayersInGame's, are withheld and logged, not a page's)
GUARD_ALLOWED=${GUARD_ALLOWED-01E9583C:loading 01E98490:room 01E97DAC:autosave 01E95950:results 01E95858:results-wait 01E958E0:results-roadrage 00000000:no-page}
GUARD_REMOVING=${GUARD_REMOVING-01E99840:online-hub-page 01E9B690:retrieve-configs 01E9B6B4:sel-net-config 01E9B4C0:connecting \
01EA2960:dnas 01E9B740:login-to-lobby 01EA2870:select-persona 01E9C870:lobby-select 01E9FC00:room-menu 01E999A0:join-game-list \
01E9987C:create-1 01EA0070:create-2 01E9996C:create-3 01EA07D0:upload-results 01E98414:awards 01E95B4C:error-page}
guard_strict() {
  { grep -a '^online guard: game 2D drawn' "$1" | sed 's/^/0\tDRAW\t/'
    grep -a '^online guard: old sound' "$1" | sed 's/^/0\tSOUND\t/'
    grep -a '^online guard: \(mark\|old page\|message box\).* at VBlank [0-9]*' "$1" | sed 's/^\(.* at VBlank \([0-9]*\).*\)$/\2\t-\t\1/' | sort -n -s -k1,1
  } 2>/dev/null |
    awk -F'\t' -v what="$2" -v allowed="$GUARD_ALLOWED" -v removing="$GUARD_REMOVING" '
      function list(s, into,   n, i, e, kv) { n = split(s, e, " "); for (i = 1; i <= n; i++) { split(e[i], kv, ":"); into[toupper(kv[1])] = kv[2] } }
      BEGIN { list(allowed, ok); list(removing, rm) }
      { v = $1; line = $3; sub(/^online guard: /, "", line)
        if ($2 == "DRAW") { printf "  FAIL guard strict %s: %s\n", what, line; ++bad; next }
        if ($2 == "SOUND") {   # (a sound of an old page, anywhere: its page as the lists say)
          nw = split(line, w, " "); a = ""; for (i = 1; i < nw; i++) if (w[i] == "page") a = toupper(w[i + 1])
          if (a in ok) next
          if (a in rm) { snote[a " (" rm[a] ")"]++; next }
          printf "  FAIL guard strict %s: %s\n", what, line; ++bad; next }
        if (line ~ /^mark (race-end|leave)/) { if (!open) { open = 1; from = v; split(line, w, " "); why = w[2]; ++windows }; next }
        if (line ~ /^mark hub/) { open = 0; next }
        if (!open) next
        if (line ~ /^old page/) {
          split(line, w, " "); a = toupper(w[3])
          if (a in ok) { ++allowed_n; next }
          if (a in rm) { note[a " (" rm[a] ")"]++; next } }
        printf "  FAIL guard strict %s: %s (in the window from the %s at VBlank %s)\n", what, line, why, from; ++bad }
      END {
        if (open) { printf "  FAIL guard strict %s: no hub landing after the %s at VBlank %s\n", what, why, from; ++bad }
        if (!windows) { printf "  FAIL guard strict %s: no window (no race-end / leave mark in the log)\n", what; ++bad }
        for (k in note) notes = notes " " k " x" note[k]
        if (notes != "") printf "  note guard strict %s: being removed, still prepared:%s\n", what, notes
        for (k in snote) snotes = snotes " " k " x" snote[k]
        if (snotes != "") printf "  note guard strict %s: being removed, still playing sounds (withheld):%s\n", what, snotes
        if (!bad) printf "  ok   guard strict %s: %d window(s) to the hub, no other old page, no game box, nothing drawn%s\n", what, windows, allowed_n ? " (" allowed_n " allowed page(s))" : "" }'
}

# --self-test: the windows and lists on made-up logs (no game)
if [ "${1:-}" = --self-test ]; then
  d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
  printf '%s\n' 'online guard: old page 01E99840 prepared at VBlank 100' 'online guard: mark race-end at VBlank 2000' \
    'online guard: old page 01E98490 prepared at VBlank 2003' 'online guard: old page 01E9B4C0 prepared at VBlank 2004' \
    'online guard: mark hub at VBlank 2010' 'online guard: old sound: 00285340 on page 01E9C870 at VBlank 2500' > "$d/good.log"
  printf '%s\n' 'online guard: mark leave host-left at VBlank 3000' 'online guard: old page 01E12345 prepared at VBlank 3001' \
    'online guard: message box 2/946 shown at VBlank 3002' 'online guard: game 2D drawn on an old page 01E9B4C0' \
    'online guard: mark hub at VBlank 3020' 'online guard: mark leave joiner at VBlank 4000' \
    'online guard: old sound: 002851A0 on page 01E12345 at VBlank 4100' \
    'online guard: old sound: HUD 53706B33CF000000 on page 01E95950 (under menus'"'"' RESULTS) at VBlank 4200' > "$d/bad.log"
  : > "$d/none.log"
  g=$(guard_strict "$d/good.log" good); b=$(guard_strict "$d/bad.log" bad); n=$(guard_strict "$d/none.log" none)
  fail=0
  [[ $g == *"ok   guard strict good: 1 window(s)"*"(1 allowed page(s))"* && $g == *"01E9B4C0 (connecting) x1"* && $g == *"still playing sounds (withheld): 01E9C870 (lobby-select) x1"* && $g != *FAIL* ]] || { echo "self-test: good: $g"; fail=1; }
  [ "$(grep -c FAIL <<<"$b")" = 5 ] && [[ $b == *"old sound: 002851A0 on page 01E12345"* && $b != *"HUD 53706B33CF000000"* ]] && [[ $b == *"old page 01E12345"* && $b == *"message box 2/946"* && $b == *"game 2D drawn"* && $b == *"no hub landing after the leave at VBlank 4000"* ]] || { echo "self-test: bad: $b"; fail=1; }
  [[ $n == *"FAIL guard strict none: no window"* ]] || { echo "self-test: none: $n"; fail=1; }
  [ $fail = 0 ] && echo "online_guard_strict: self-test PASS" || { echo "online_guard_strict: self-test FAIL"; exit 1; }
fi
