#!/bin/bash
# old_libm.sh -- a link-time stand-in for libm.so.6 with no version newer than glibc 2.35 (Ubuntu 22.04): every function
# of this machine's libm, each at the newest version not above 2.35 that it has.
#   tools/release/linux/old_libm.sh <out.so> [CC]
# For the LTO link of the Linux release's native_play (the Makefile's OLD_LIBM). include/b3compat/glibc_compat.h names
# the old versions with .symver, which is top-level asm: LTO keeps it in ONE of the program's partitions, so the calls
# in the others took the newest versions (sqrtf, atan2f: glibc 2.43) and the program would not start on an older system.
# Given to the linker before the real libm, this names the old versions for all of them.
# Never packaged and never loaded: its soname is libm.so.6, so the program loads the system's own libm.
set -euo pipefail
OUT=${1:?usage: old_libm.sh <out.so> [CC]}; CC=${2:-gcc}
LIBM=$($CC -print-file-name=libm.so.6)
[ -f "$LIBM" ] || { echo "old_libm: no libm.so.6 ($LIBM)" >&2; exit 1; }
mkdir -p "$(dirname "$OUT")"
objdump -T "$LIBM" | python3 -I -c '
import re, sys
best = {}
for l in sys.stdin:
    m = re.match(r"^[0-9a-f]+ +[gwiu ]+D[FO ] +\.text\s+[0-9a-f]+ +\(?GLIBC_([0-9.]+)\)? +(\w+)$", l.rstrip())
    if not m: continue
    v = tuple(int(x) for x in m[1].split("."))
    if v <= (2, 35) and v > best.get(m[2], (0,)): best[m[2]] = v
if len(best) < 300: sys.exit("old_libm: only %d functions read from objdump -T" % len(best))
name = lambda v: "GLIBC_" + ".".join(map(str, v))
c, mp = open(sys.argv[1], "w"), open(sys.argv[2], "w")
for f, v in sorted(best.items()):
    c.write("void b3_old_%s(void) {}\n__asm__(\".symver b3_old_%s,%s@@%s\");\n" % (f, f, f, name(v)))
prev = ""
for v in sorted(set(best.values())):
    mp.write("%s { %s }%s;\n" % (name(v), "local: b3_old_*;" if not prev else "", prev and " " + prev)); prev = name(v)
print("old_libm: %d functions, the newest version %s" % (len(best), prev))
' "$OUT.c" "$OUT.map"
$CC -shared -nostdlib -fPIC -fno-builtin -Wl,-soname,libm.so.6 -Wl,--version-script="$OUT.map" "$OUT.c" -o "$OUT"
