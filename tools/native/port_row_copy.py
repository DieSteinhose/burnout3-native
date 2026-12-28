#!/usr/bin/env python3
"""port_row_copy.py -- a generated unit's function as a port row's body (src/native/port_rows.h).

  tools/native/port_row_copy.py <gen/native/units/UNIT.cpp> <ADDR hex> <out.cpp>      write the copy
  tools/native/port_row_copy.py --check <copy.cpp>...                                  the generated units unchanged?

The copy is the unit as decomp2host wrote it, with its namespace renamed (b3gen_UNIT -> b3portrow_UNIT), the guest-ABI
and direct wrappers of ADDR renamed (b3gen_ADDR -> b3port_ADDR, b3direct_ADDR -> b3portdirect_ADDR), the other
functions' wrappers, the callback registrations and the row array left out (the generated unit keeps them), and its
extern "C" definitions renamed (NAME_portrow: their C names would clash with the generated unit's). The fix is
then made by hand in the copy, marked `// port row:`. Its first line records the generated unit's path and SHA-256:
--check (make test) fails when the generated unit has changed since, so a regenerated function is never silently
replaced by an old copy.
"""
import hashlib
import re
import sys


def copy(unit, addr, out):
    src = open(unit, encoding="utf-8").read()
    sha = hashlib.sha256(src.encode("utf-8")).hexdigest()
    name = unit.rsplit("/", 1)[-1][:-4]
    addr = addr.upper().removeprefix("0X").rjust(8, "0")
    lines = src.split("\n")
    kept = []
    for ln in lines:
        if ln.startswith('#include "b3host/native_rows.h"'):
            break   # the row array: the generated unit's
        if ln.startswith("static const bool b3reg_"):
            continue   # callback registrations: the generated unit's
        m = re.match(r"^(?:[\w:<> *]+?)\s+b3(?:gen|direct)_([0-9A-F]{8})\(", ln)
        if m and m.group(1) != addr:
            continue   # the other functions' wrappers
        kept.append(ln)
    body = "\n".join(kept)
    # extern "C" functions the unit defines (not declares) keep their C names in any namespace: renamed in the copy
    # (`_portrow`), so the copy and the generated unit link side by side
    defined = set()
    for i, ln in enumerate(kept):
        m = re.match(r'^extern "C" [^;(]*?\b(\w+)\s*\(', ln)
        if m and not ln.rstrip().endswith(";") and ("{" in ln or (i + 1 < len(kept) and kept[i + 1].startswith("{"))):
            defined.add(m.group(1))
    for fn in sorted(defined):
        body = re.sub(r"\b%s\b" % re.escape(fn), fn + "_portrow", body)
    body = body.replace("b3gen_" + name, "b3portrow_" + name)
    body = body.replace("b3gen_" + addr + "(", "b3port_" + addr + "(")
    body = body.replace("b3direct_" + addr + "(", "b3portdirect_" + addr + "(")
    head = "// port row copy of %s (sha256 %s); fixes marked `// port row:` (tools/native/port_row_copy.py)\n" % (unit, sha)
    open(out, "w", encoding="utf-8").write(head + body.rstrip() + "\n")


def check(copies):
    bad = 0
    for c in copies:
        first = open(c, encoding="utf-8").readline()
        m = re.match(r"// port row copy of (\S+) \(sha256 ([0-9a-f]{64})\)", first)
        if not m:
            print("port_row_copy: %s: no header line" % c)
            bad += 1
            continue
        try:
            sha = hashlib.sha256(open(m.group(1), encoding="utf-8").read().encode("utf-8")).hexdigest()
        except OSError:
            sha = "missing"
        if sha != m.group(2):
            print("port_row_copy: %s: %s has changed since the copy (make the copy again and redo its fix)" % (c, m.group(1)))
            bad += 1
    print("port_row_copy: %s %d copies" % ("FAIL" if bad else "PASS", len(copies)))
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "--check":
        sys.exit(check(sys.argv[2:]))
    if len(sys.argv) != 4:
        print(__doc__)
        sys.exit(2)
    copy(sys.argv[1], sys.argv[2], sys.argv[3])
