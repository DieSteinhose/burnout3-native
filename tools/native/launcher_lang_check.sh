#!/bin/bash
# launcher_lang_check.sh -- langfix: every text the launcher draws in each language of the port's tables
# (include/b3settings/i18n.h) that is still English. The launcher's screenshot mode draws every page, tab, dialog, notice
# and footer it has a shot for (and B3LAUNCHER_SHOT_TOUR's every page from the top down) in one language at a time
# (B3LAUNCHER_SHOT_LANGUAGE); B3LAUNCHER_LANG_CHECK has it record each text looked up that the table lacks ("missing")
# and each text drawn as it is, never looked up, that reads as English ("raw": a sentence the tables have, or English
# words). What is English on purpose (names, codes, file names, paths, addresses, the credits) is listed in
# tools/native/launcher_lang_allow.txt; anything else fails the check. The release notes on WHAT'S NEW and a mod's own
# words are documents of their authors and are not recorded.
#   tools/native/launcher_lang_check.sh [b3launcher] [out dir]      (default build/b3launcher, build/lang_check)
#   Environment: B3_GAME_DIR (the disc folder: the game's look; without it the plain look only), LANGS (default every
#   table's code), LOOKS (default "game plain"), KEEP=1 (the shots kept).
# Writes <out>/untranslated.tsv (language, kind, text, the first shot that drew it). Each run uses a scratch data folder
# of its own under <out> (never the player's). Verdict (last line): "launcher_lang_check: PASS ..." or
# "launcher_lang_check: FAIL ..."; exit 0 / 1.
set -u
cd "$(dirname "$0")/../.." || exit 1
ROOT=$(pwd)
LAUNCHER=${1:-build/b3launcher}
OUT=${2:-build/lang_check}
LANGS=${LANGS:-$(sed -n 's/^    {"\([A-Z][A-Z]\)", k[A-Z][A-Z], sizeof.*/\1/p' include/b3settings/i18n.h | tr '\n' ' ')}
LOOKS=${LOOKS:-game plain}
ALLOW=tools/native/launcher_lang_allow.txt
[ -x "$LAUNCHER" ] || { echo "launcher_lang_check: FAIL no $LAUNCHER"; exit 1; }
[ -f "$ALLOW" ] || { echo "launcher_lang_check: FAIL no $ALLOW"; exit 1; }
[ -n "$LANGS" ] || { echo "launcher_lang_check: FAIL no language codes in include/b3settings/i18n.h"; exit 1; }
GAME=${B3_GAME_DIR:-}
if [ -z "$GAME" ] || [ ! -e "$GAME" ]; then
    LOOKS=plain
    GAME=
fi
case "$OUT" in /*) ;; *) OUT=$ROOT/$OUT ;; esac
rm -rf "$OUT"
mkdir -p "$OUT"
for look in $LOOKS; do
    for L in $LANGS; do
        R=$OUT/$L-$look
        mkdir -p "$R/pref" "$R/shots"
        # the game's look: the disc folder remembered in the scratch launcher.ini; plain: B3LAUNCHER_PLAIN
        if [ "$look" = game ]; then printf 'game_dir = %s\n' "$GAME" > "$R/pref/launcher.ini"; fi
        plain=
        [ "$look" = plain ] && plain=1
        env -u B3LAUNCHER_SHOT_START -u B3LAUNCHER_SHOT_ONLY -u B3PORT_USER_DIR ${plain:+B3LAUNCHER_PLAIN=1} \
            B3LAUNCHER_SHOT_LANGUAGE="$L" B3LAUNCHER_SHOT_TOUR=1 B3LAUNCHER_LANG_CHECK="$R/found.tsv" \
            timeout 1200 "$LAUNCHER" --screenshot "$R/shots" --pref "$R/pref" > "$R/log.txt" 2>&1
        if ! grep -q "^b3launcher: language check: " "$R/log.txt" || [ ! -f "$R/found.tsv" ]; then
            echo "launcher_lang_check: FAIL the $L $look run wrote no result (see $R/log.txt)"
            exit 1
        fi
        echo "launcher_lang_check: $L $look: $(grep '^b3launcher: language check: ' "$R/log.txt" | sed 's/^b3launcher: language check: //')"
        [ "${KEEP:-0}" = 1 ] || rm -rf "$R/shots"
    done
done
# every run's findings: the scratch folders' paths as <data> / <dir>, the launcher's folder as <exe>; then the list
python3 -I - "$OUT" "$ALLOW" "$(cd "$(dirname "$LAUNCHER")" && pwd)" <<'EOF'
import glob, os, re, sys
out, allow_file, exe = sys.argv[1], sys.argv[2], sys.argv[3]
exact, patterns = set(), []
for line in open(allow_file, encoding='utf-8'):
    line = line.rstrip('\n')
    if not line or line.startswith('#'):
        continue
    if line.startswith('re:'):
        patterns.append(re.compile(line[3:]))
    else:
        exact.add(line)
found = {}
for f in sorted(glob.glob(os.path.join(out, '*', 'found.tsv'))):
    run = os.path.dirname(f)
    for line in open(f, encoding='utf-8', errors='replace'):
        parts = line.rstrip('\n').split('\t')
        if len(parts) < 4:
            continue
        lang, kind, text, shot = parts[0], parts[1], '\t'.join(parts[2:-1]), parts[-1]
        text = text.replace(os.path.join(run, 'pref'), '<data>').replace(run, '<dir>').replace(exe + '/', '<exe>/').replace(exe, '<exe>')
        if text in exact or any(p.fullmatch(text) for p in patterns):
            continue
        found.setdefault((lang, kind, text), shot)
with open(os.path.join(out, 'untranslated.tsv'), 'w', encoding='utf-8') as o:
    for (lang, kind, text), shot in sorted(found.items()):
        o.write(f'{lang}\t{kind}\t{text}\t{shot}\n')
counts = {}
for (lang, _, _) in found:
    counts[lang] = counts.get(lang, 0) + 1
print('launcher_lang_check: still English per language: ' + (', '.join(f'{k} {v}' for k, v in sorted(counts.items())) or 'none'))
EOF
n=$(wc -l < "$OUT/untranslated.tsv")
if [ "$n" -eq 0 ]; then
    echo "launcher_lang_check: PASS every text drawn in $(echo $LANGS | wc -w) languages ($LOOKS) is translated or allowed"
    exit 0
fi
head -40 "$OUT/untranslated.tsv" | cut -c1-200
echo "launcher_lang_check: FAIL $n texts still English ($OUT/untranslated.tsv)"
exit 1
