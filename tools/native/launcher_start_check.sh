#!/usr/bin/env bash
# launcher_start_check.sh -- the launcher starts (its window drawn, one picture taken) whatever its data folder holds
# at the start, before the window exists: a profile-N.sav the game cannot decode, a pc_settings.ini line it does not
# know, a settings file from 1.3.0 or older (version 1), and a first start on a Steam Deck (an empty folder). Each case
# its own scratch data folder (--pref) under the out dir; nothing else is read or written.
#
#   tools/native/launcher_start_check.sh [b3launcher] [out dir]      (default build/b3launcher, build/start_check)
#
# Last line: "launcher_start_check: PASS ..." or "launcher_start_check: FAIL ..."; exit 0 / 1.
set -u
LAUNCHER=${1:-build/b3launcher}
OUT=${2:-build/start_check}
rm -rf "$OUT"
mkdir -p "$OUT"
fail=0
passed=()
one() {   # one(name, env...) with $OUT/<name>/pref made by the caller
    local name=$1
    shift
    local R=$OUT/$name
    mkdir -p "$R/pref" "$R/shots"
    env -u B3LAUNCHER_SHOT_START -u B3LAUNCHER_SHOT_LANGUAGE -u B3PORT_USER_DIR -u SteamDeck "$@" B3LAUNCHER_SHOT_ONLY=play \
        timeout 300 "$LAUNCHER" --screenshot "$R/shots" --pref "$R/pref" > "$R/log.txt" 2>&1
    local rc=$?
    if [ $rc -ne 0 ] || [ ! -s "$R/shots/play.png" ]; then
        echo "launcher_start_check: $name: FAIL (exit $rc$([ -s "$R/shots/play.png" ] || echo ', no picture'); $R/log.txt)"
        tail -3 "$R/log.txt" | sed 's/^/    /'
        fail=1
    else
        passed+=("$name")
    fi
}
prep() { mkdir -p "$OUT/$1/pref"; }

# the control: an empty data folder (a fresh install)
prep fresh
one fresh

# a save the game cannot decode: a .sav whose game save fails its check (the Saves page reads it at the start)
prep damaged_save
mkdir -p "$OUT/damaged_save/pref/saves"
head -c 70000 /dev/zero | tr '\0' 'x' > "$OUT/damaged_save/pref/saves/profile-1.sav"
one damaged_save

# a line the settings do not know (a newer version's key, a hand edit): read with a note
prep unknown_key
printf 'version = 5\nlanguage = GE\nthis_key_is_from_a_newer_version = 1\n' > "$OUT/unknown_key/pref/pc_settings.ini"
one unknown_key

# a settings file from 1.3.0 or older (version 1): its values resolved and the file saved again at the start
prep version_1
printf 'version = 1\nvsync = 1\n' > "$OUT/version_1/pref/pc_settings.ini"
one version_1

# the first start on a Steam Deck: no settings yet, MEDIUM saved at the start
prep steam_deck
one steam_deck SteamDeck=1

if [ $fail -eq 0 ]; then
    echo "launcher_start_check: PASS the launcher started in each case (${passed[*]})"
    exit 0
fi
echo "launcher_start_check: FAIL"
exit 1
