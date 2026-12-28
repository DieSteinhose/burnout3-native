#!/bin/bash
# adopt_behaviour.sh -- the behaviour golden's items (architecture audit §4.2) added to a reference recording without
# touching any of its existing items: a copy of the reference, each scenario's behaviour files taken from a recording of
# the same scenarios that compare.sh found equal to the reference in every existing item, and the copy checked.
#
#   tools/golden/adopt_behaviour.sh <recording> <reference> <out>
#
# <recording>: a tools/golden/baseline.sh recording made with the behaviour items (state, sound, audio, flow, save,
# durations), every existing item equal to <reference> (this script checks it first and stops otherwise); <out>: the
# new reference, made as a copy of <reference> (never modified in place: swap it in by hand once it is checked).
# The copy is then compared both ways: <reference> vs <out> (every existing item equal, the behaviour lines skip) and
# <out> vs <recording> (every item equal, the behaviour lines PASS). Last line: "adopt_behaviour: PASS ..." or "... FAIL".
# Plain (no REPLACE): the behaviour files the reference lacks are added (the first adoption, or a new item such as
# input); the ones it already has are left as they are -- if they differ from the recording, the final check fails and
# says so. REPLACE=1: the reference's behaviour files are replaced (a later version of the behaviour items: re-adopted);
# its other files are never touched either way.
# NEW_SCENARIOS="<s> ...": scenarios the reference does not have yet (playerdefaults) copied whole from the recording
# (additive: a scenario already in the reference is refused); the checks then cover them as every other scenario. Alone
# (without REPLACE=1) it adds only those scenarios: the existing ones' files are left as they are.
set -u
REC=${1:?usage: adopt_behaviour.sh <recording> <reference> <out>}
REF=${2:?usage: adopt_behaviour.sh <recording> <reference> <out>}
OUT=${3:?usage: adopt_behaviour.sh <recording> <reference> <out>}
here=$(dirname "$0")
FILES="state.txt state.raw.gz sound.txt sound.raw.gz input.txt input.raw.gz audio.txt flow.txt save.txt saves.txt card.txt durations.txt"
[ -e "$OUT" ] && { echo "adopt_behaviour: FAIL $OUT exists (never overwritten)"; exit 1; }
# 1. the recording equal to the reference in every existing item
r=$(KEEP_FAILED=none FLAKE_DIR=none KEEP_TRACE=1 bash "$here/compare.sh" "$REF" "$REC" 2>&1)
# (the existing items' lines only: with REPLACE=1 the old behaviour items may differ from the new by design)
bad=$(echo "$r" | grep -E '^compare: [^ ]+ [a-z0-9]+: FAIL|^compare: [^ ]+: FAIL' | grep -v 'rate: FAIL no rates')
if [ -n "$bad" ]; then
  echo "$bad" | head -5
  echo "adopt_behaviour: FAIL the recording differs from the reference in an existing item (see above): nothing adopted"; exit 1
fi
# 2. the copy, the behaviour files added (scenarios of the reference only)
cp -a "$REF" "$OUT" || exit 1
n=0 kept_n=0
for d in "$OUT"/*/; do
  [ -n "${NEW_SCENARIOS:-}" ] && [ "${REPLACE:-0}" != 1 ] && break   # (NEW_SCENARIOS alone: only the new scenarios added)
  s=$(basename "$d")
  [ -d "$REC/$s" ] || { echo "adopt_behaviour: $s: not in the recording: left without behaviour items"; continue; }
  for f in $FILES; do
    # (plain: only the files the reference lacks are added -- a new item, as input was; the ones it has are left, and
    # the check below then fails if they differ from the recording: REPLACE=1 re-adopts those)
    if [ -e "$d/$f" ] && [ "${REPLACE:-0}" != 1 ]; then kept_n=$((kept_n + 1)); continue; fi
    rm -f "$d/$f"
    [ -f "$REC/$s/$f" ] && cp "$REC/$s/$f" "$d/$f" && n=$((n + 1))
  done
done
for s in ${NEW_SCENARIOS:-}; do
  if [ -e "$OUT/$s" ]; then echo "adopt_behaviour: FAIL $s is already in the reference (NEW_SCENARIOS adds only new ones)"; rm -rf "$OUT"; exit 1; fi
  if [ ! -f "$REC/$s/verdict" ]; then echo "adopt_behaviour: FAIL $s is not in the recording"; rm -rf "$OUT"; exit 1; fi
  case $(cat "$REC/$s/verdict") in "race_check: PASS"*) ;; *) echo "adopt_behaviour: FAIL $s did not PASS in the recording"; rm -rf "$OUT"; exit 1 ;; esac
  cp -a "$REC/$s" "$OUT/$s" && echo "adopt_behaviour: new scenario $s added whole ($(ls "$OUT/$s" | wc -l) files)"
done
echo "adopt: behaviour items of $(basename "$REC") added: $(date -u +%Y-%m-%dT%H:%M:%SZ), $n files (${kept_n} already there, left)${NEW_SCENARIOS:+; new scenarios: $NEW_SCENARIOS}" >> "$OUT/build.txt"
# 3. checked both ways
ra=$(KEEP_FAILED=none FLAKE_DIR=none KEEP_TRACE=1 bash "$here/compare.sh" "$REF" "$OUT" 2>&1)
a=$(echo "$ra" | tail -1)
if [ "${REPLACE:-0}" = 1 ]; then   # (re-adopted: the old reference's behaviour items differ from the new by design --
  # only its existing items must be equal; the behaviour items that changed are listed, not failed)
  abad=$(echo "$ra" | grep -E '^compare: [^ ]+ [a-z0-9]+: FAIL|^compare: [^ ]+: FAIL' | grep -v 'rate: FAIL no rates')
  echo "adopt_behaviour: REPLACE=1: the behaviour items replaced (old reference vs new): $(echo "$ra" | grep '^behaviour: .* FAIL' | sed 's/^behaviour: \([^ ]* [a-z]*\): FAIL.*/\1/' | tr '\n' ',' | sed 's/,$//')"
  if [ -z "$abad" ]; then a="compare: PASS the existing items equal (the behaviour items replaced)"; else echo "$abad"; a="compare: FAIL an existing item differs"; fi
fi
b=$(KEEP_FAILED=none FLAKE_DIR=none KEEP_TRACE=1 bash "$here/compare.sh" "$OUT" "$REC" 2>&1)
skip=$(echo "$b" | grep -c '^behaviour: .* skip')
fail=$(echo "$b" | grep '^behaviour: .* FAIL' | head -3)
echo "adopt_behaviour: the old reference vs the new: $a"
echo "adopt_behaviour: the new reference vs the recording: $(echo "$b" | tail -1); behaviour lines $(echo "$b" | grep -c '^behaviour:'), skip $skip"
if [ -n "$fail" ] || ! echo "$a" | grep -q '^compare: PASS' || ! echo "$b" | tail -1 | grep -q '^compare: PASS'; then
  echo "$fail"; echo "adopt_behaviour: FAIL (the new reference kept in $OUT for a look)"; exit 1
fi
echo "adopt_behaviour: PASS $n behaviour files added to a copy of $REF in $OUT (swap it in: mv $REF $REF.pre-<name>; mv $OUT $REF)"
