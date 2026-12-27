#!/bin/bash
# arm_check.sh -- the behaviour golden on AArch64 without a Mac: native_play built for aarch64 (the project's clang 21,
# ext/a64tc; tools/mac/xc) and played under qemu-aarch64 (ext/qemu-user), headless (tools/native/stub_render.py: no
# Vulkan under qemu, and the behaviour items need no renderer), against the same command on x86 with the same stub;
# the behaviour items compared (behaviour_compare.sh: state per tick, sound, input, audio, flow). The first run
# (2026-12-18, dev's pre-batch-A bundle): the 1.5.2 race replay equal on every item (12,524 ticks; ARM 560 s, x86 84 s).
# Batch A (dev 6747bd69, direct calls, compiler-independent guest memory): the three default replays equal on every item.
# What it shows: AArch64's float semantics as qemu emulates them (the ISA's rules); Apple's own compiler and silicon are
# the Mac run's (tools/golden/cross_build.sh there).
#
#   tools/golden/arm_check.sh <x86 native_play> <library> <out dir> [entries]
#       entries: library entries (default "1.5.2-race 1.4.0-crash 1.5.2-multiplayer"); each replay played by both
#   A64_BUILD (default build/x-a64dyn): the aarch64 build's folder (built here if its native_play is missing or older
#   than the tree's sources -- make decides); B3SLOT: each run through "$B3SLOT run"; B3_GAME_DIR as race_check.sh.
# Last line: "arm_check: PASS <n> replays equal on ARM and x86" or "arm_check: FAIL ..."; exit 0 / 1.
set -u
cd "$(dirname "$0")/../.." || exit 1
X86=${1:?usage: arm_check.sh <x86 native_play> <library> <out dir> [entries]}
LIB=${2:?usage: arm_check.sh <x86 native_play> <library> <out dir> [entries]}
OUT=${3:?usage: arm_check.sh <x86 native_play> <library> <out dir> [entries]}
shift 3
ENTRIES=${*:-1.5.2-race 1.4.0-crash 1.5.2-multiplayer}
WS=${B3_WORKSPACE:-$(dirname "$(dirname "$(git rev-parse --path-format=absolute --git-common-dir)")")}
A64TC=${A64TC:-$WS/ext/a64tc}
QEMU=${QEMU:-$WS/ext/qemu-user/usr/bin/qemu-aarch64}
A64_BUILD=${A64_BUILD:-build/x-a64dyn}
GAME=${B3_GAME_DIR:-data/game}
case $X86 in /*) ;; *) X86=$PWD/$X86 ;; esac
case $OUT in /*) ;; *) OUT=$PWD/$OUT ;; esac
mkdir -p "$OUT"
[ -x "$QEMU" ] && [ -d "$A64TC" ] || { echo "arm_check: FAIL no qemu-aarch64 ($QEMU) or no aarch64 toolchain ($A64TC)"; exit 1; }
# 1. the aarch64 native_play, dynamic (it loads the stub). It links zlib for a zipped save's import (src/b3mod/archive.cpp),
# which a replay never opens; the toolchain has none, so this machine's header and a stand-in that stops the run if called
NOZ=$PWD/$A64_BUILD/nozlib
mkdir -p "$NOZ"
if [ ! -f "$NOZ/z.o" ]; then
  cp /usr/include/zlib.h /usr/include/zconf.h "$NOZ/" 2>/dev/null || { echo "arm_check: FAIL no zlib.h on this machine"; exit 1; }
  for f in inflateInit2_ inflateInit_ inflate inflateEnd inflateReset uncompress compress2 compressBound crc32 deflate deflateInit2_ deflateEnd deflateBound; do
    echo "int $f(void) { static const char m[] = \"arm_check: zlib's $f called: the stand-in\\n\"; write(2, m, sizeof m - 1); abort(); }"
  done | sed '1i #include <stdlib.h>\n#include <unistd.h>' > "$NOZ/z.c"
  tools/mac/xc/a64-clang -w -c -O1 -fPIC "$NOZ/z.c" -o "$NOZ/z.o" || { echo "arm_check: FAIL the zlib stand-in"; exit 1; }
fi
echo "arm_check: building $A64_BUILD/native_play (aarch64, dynamic)"
bslot() { if [ -n "${B3SLOT:-}" ]; then "$B3SLOT" build "$@"; else "$@"; fi; }
bslot env A64_STATIC_FLAG= CPATH="$NOZ" make -j"${JOBS:-8}" BUILD="$A64_BUILD" NATIVE_FROM=bundle CXX="$PWD/tools/mac/xc/a64-clang++" CC="$PWD/tools/mac/xc/a64-clang" \
  ZLIB_LIBS="$NOZ/z.o" "$A64_BUILD/native_play" > "$OUT/a64_build.log" 2>&1 || { echo "arm_check: FAIL the aarch64 build ($OUT/a64_build.log)"; exit 1; }
# 2. the stub, for both (generated from the renderer's exports: never behind them)
python3 -I tools/native/stub_render.py src/b3replay "$OUT/stub_render.cpp" > /dev/null || exit 1
A64_STATIC_FLAG= tools/mac/xc/a64-clang++ -shared -fPIC -O1 -o "$A64_BUILD/libb3render.so" "$OUT/stub_render.cpp" || { echo "arm_check: FAIL the aarch64 stub"; exit 1; }
mkdir -p "$OUT/x86bin"
${CXX:-g++} -shared -fPIC -O1 -o "$OUT/x86bin/libb3render.so" "$OUT/stub_render.cpp" || { echo "arm_check: FAIL the x86 stub"; exit 1; }
ln -f "$X86" "$OUT/x86bin/native_play" 2>/dev/null || cp "$X86" "$OUT/x86bin/native_play"   # (beside its stub: the renderer is found next to the program)
slot() { if [ -n "${B3SLOT:-}" ]; then "$B3SLOT" run "$@"; else "$@"; fi; }
play() {   # play <dir> <replay> <program...>: one headless replay with the behaviour digests
  local d=$1 rp=$2; shift 2
  mkdir -p "$d"
  env B3NATIVE_MAX_VBLANKS="${VBLANKS:-23400}" B3HOST_FATAL_ABORT=1 B3NATIVE_REPLAY_ANY_RELEASE=1 \
    B3NATIVE_STATE_DIGEST="$d/state.raw" B3NATIVE_SOUND_DIGEST="$d/sound.raw" B3NATIVE_INPUT_DIGEST="$d/input.raw" B3NATIVE_AUDIO_RAW="$d/audio.raw" \
    "$@" --game "$GAME" --offscreen --no-pace --replay "$rp" > "$d/native_play.log" 2>&1
  echo "race_check: PASS (headless; exit $?)" > "$d/verdict"
  for k in state sound input; do python3 -I tools/golden/tick_windows.py "$k" "$d/$k.raw" "$d/$k.txt" 100; done
  python3 -I tools/golden/tick_windows.py audio "$d/state.raw" "$d/audio.raw" "$d/audio.txt" 100
  python3 -I tools/golden/tick_windows.py flow "$d/state.raw" "$d/flow.txt"
  rm -f "$d/audio.raw"; gzip -f "$d/state.raw" "$d/sound.raw" "$d/input.raw"
}
for e in $ENTRIES; do
  rp=$LIB/replays/$e.b3replay
  [ -f "$rp" ] || { echo "arm_check: FAIL no replay $rp"; exit 1; }
  echo "arm_check: $e: ARM (qemu) and x86 at once"
  ( slot bash -c "$(declare -f play); GAME='$GAME'; VBLANKS='${VBLANKS:-23400}'; play '$OUT/arm/$e' '$rp' '$QEMU' -L '$A64TC/usr/aarch64-linux-gnu' '$PWD/$A64_BUILD/native_play'" ) & a=$!
  ( slot bash -c "$(declare -f play); GAME='$GAME'; VBLANKS='${VBLANKS:-23400}'; play '$OUT/x86/$e' '$rp' '$OUT/x86bin/native_play'" ) & b=$!
  wait $a $b
done
tools/golden/behaviour_compare.sh "$OUT/arm" "$OUT/x86" | tee "$OUT/compare.txt" | grep -v ': PASS\|: skip'
if tail -1 "$OUT/compare.txt" | grep -q '^behaviour_compare: PASS'; then
  echo "arm_check: PASS $(echo $ENTRIES | wc -w) replays equal on ARM and x86 (every behaviour item)"; exit 0
fi
echo "arm_check: FAIL ARM and x86 differ (see $OUT/compare.txt)"; exit 1
