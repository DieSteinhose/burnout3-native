#!/bin/bash
# add_shot_pngs.sh -- a reference recording given the PNGs of its shots, for compare.sh's lavapipe noise pass (a shot
# that differs from the reference by at most 1 level in at most 32 pixels inside one 32x32 patch passes; the pass needs
# the reference's PNG to measure). Only a PNG whose SHA-256 is the hash the reference already recorded for that shot is
# copied (into <reference>/<scenario>/shot_png/): the reference's recorded items are not changed, it only gains the
# pictures it was recorded from. Take the PNGs from a run that kept them all (baseline.sh with KEEP_SHOTS=1).
#
#   tools/golden/add_shot_pngs.sh <run dir> <reference dir>
#
# Prints one line per scenario ("<s>: <n> added, <m> already there, <k> not matching (not copied)") and a total.
set -u
RUN=${1:?usage: add_shot_pngs.sh <run dir> <reference dir>}
REF=${2:?usage: add_shot_pngs.sh <run dir> <reference dir>}
SHA="sha256sum"; command -v sha256sum > /dev/null 2>&1 || SHA="shasum -a 256"
total=0
for sd in "$RUN"/*/; do
  s=$(basename "$sd")
  [ -d "$sd/shot_png" ] && [ -f "$REF/$s/shots.txt" ] || continue
  added=0 there=0 other=0
  while read -r name hash _; do
    p="$sd/shot_png/$name"
    [ -f "$p" ] || continue
    if [ "$($SHA "$p" | cut -d' ' -f1)" != "$hash" ]; then other=$((other + 1)); continue; fi
    if [ -f "$REF/$s/shot_png/$name" ]; then there=$((there + 1)); continue; fi
    mkdir -p "$REF/$s/shot_png"
    cp "$p" "$REF/$s/shot_png/$name"
    added=$((added + 1))
  done < "$REF/$s/shots.txt"
  echo "add_shot_pngs: $s: $added added, $there already there, $other not matching (not copied)"
  total=$((total + added))
done
echo "add_shot_pngs: $total PNGs added to $REF"
