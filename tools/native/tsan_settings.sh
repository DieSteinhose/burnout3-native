#!/bin/bash
# readfix2 [1]: tests/tsan/settings_threads.cpp under ThreadSanitizer -- the old safe-mode accessor must race, the
# published snapshot (src/b3replay/settings_pub.h) must not. Last line: "tsan_settings: PASS" or FAIL.
set -u
cd "$(dirname "$0")/../.."
OUT=${OUT:-build/tsan_settings}
CXX=${CXX:-g++}
$CXX -std=c++20 -O1 -g -fsanitize=thread -Iinclude -Isrc/native -Isrc/b3replay tests/tsan/settings_threads.cpp \
    src/b3settings/settings.cpp src/b3settings/safemode.cpp -o "$OUT" || { echo "tsan_settings: FAIL (build)"; exit 1; }
TSAN_OPTIONS="halt_on_error=1 exitcode=66" "$OUT" old > "$OUT.old.log" 2>&1; old=$?
TSAN_OPTIONS="halt_on_error=1 exitcode=66" "$OUT" new > "$OUT.new.log" 2>&1; new=$?
echo "old (the accessor before readfix2): exit $old$(grep -m1 -o 'WARNING: ThreadSanitizer: [a-z ]*' "$OUT.old.log" | sed 's/^/, /')"
echo "new (the published snapshot): exit $new$(grep -m1 -o 'WARNING: ThreadSanitizer: [a-z ]*' "$OUT.new.log" | sed 's/^/, /')"
if [ $old = 66 ] && [ $new = 0 ]; then echo "tsan_settings: PASS"; else echo "tsan_settings: FAIL"; exit 1; fi
