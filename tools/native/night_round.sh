#!/bin/bash
# night_round.sh -- nightout: the night / rain round of shots (race_check.sh SCENARIO=nightround) on every route, and a
# contact sheet per region to mark what is wrong per place.
#
#   tools/native/night_round.sh <native_play> <out dir> [region ...]      regions: US EU AS (default all three)
#
# Each route (both directions of every place) is raced four times: by day, at night, at night in the rain and in the
# rain by day (NR_COND), the party AI driving; its start shot (11050) and its first mid-lap shot not in a crash (11350 / 12300 /
# 12600 / 12900: contact_sheet.py --letterbox) are kept as <out>/<region>/<area>_<route>_<cond>_{start,mid}.png. Each
# race's own folder goes when its shots are kept (big at 1920 x 1080). The sheet <out>/<region>_sheet.png: a row per
# route in the track list's order, its columns day / night / night + rain / rain at the start, then the same mid-lap.
# NR_SIZE (default 1920x1080) and NR_SETTINGS (a pc_settings.ini for the look: the renderer's --settings) go to every
# race; NR_ROUTES limits the routes (e.g. "EU/M2_V1 EU/M2_V2"). Needs B3_GAME_DIR, SAVES as race_check.sh.
set -u
# (2026-12-20: lavapipe on 4 threads -- its tiles rasterize alike on any count, the shots equal -- so a round of
# 144 races does not hold every core; LP_NUM_THREADS given: that)
export LP_NUM_THREADS=${LP_NUM_THREADS:-4}
NP=${1:?native_play}; OUT=${2:?out dir}; shift 2
HERE=$(cd "$(dirname "$0")" && pwd)
REGIONS=${*:-US EU AS}
CONDS="day night nightrain rain"
mkdir -p "$OUT"
for region in $REGIONS; do
  mkdir -p "$OUT/$region"
  routes=$(for p in C1 C2 C3 C4 M1 M2 P1 P2; do for v in V1 V2; do echo "$region/${p}_$v"; done; done)
  [ -n "${NR_ROUTES:-}" ] && routes=$(for r in $routes; do echo " $NR_ROUTES " | grep -q " $r " && echo $r; done)
  cells=()
  for r in $routes; do
    [ -d "$B3_GAME_DIR/TRACKS/$r" ] || [ -d "$B3_GAME_DIR/TRACKS/$(echo $r | tr a-z A-Z)" ] || continue
    n=$(echo "$r" | tr / _)
    for c in $CONDS; do
      run="$OUT/run_${n}_$c"
      rm -rf "$run"
      res=$(NR_ROUTE=$r NR_COND=$c SCENARIO=nightround STRICT=1 RENDER_EXTRA="--size ${NR_SIZE:-1920x1080}${NR_SETTINGS:+ --settings $NR_SETTINGS}" \
              "$HERE/race_check.sh" "$NP" "$run" 2>&1 | tail -1)
      echo "night_round: $r $c: $(echo "$res" | cut -c1-140)"
      [ -f "$run/shots/live_11050_0.png" ] && cp "$run/shots/live_11050_0.png" "$OUT/$region/${n}_${c}_start.png"
      for m in 11350 12300 12600 12900; do
        f="$run/shots/live_${m}_0.png"
        [ -f "$f" ] || continue
        if ! python3 "$HERE/contact_sheet.py" --letterbox "$f"; then cp "$f" "$OUT/$region/${n}_${c}_mid.png"; break; fi
      done
      rm -rf "$run"
    done
    for c in $CONDS; do cells+=("$OUT/$region/${n}_${c}_start.png"); done
    for c in $CONDS; do cells+=("$OUT/$region/${n}_${c}_mid.png"); done
  done
  args=()
  for f in "${cells[@]}"; do [ -f "$f" ] && args+=("$f") || args+=("-"); done
  [ ${#args[@]} -gt 0 ] && python3 "$HERE/contact_sheet.py" "$OUT/${region}_sheet.png" 8 4 "${args[@]}"
done
echo "night_round: done ($OUT)"
