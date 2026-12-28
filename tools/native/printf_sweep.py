#!/usr/bin/env python3
"""printf_sweep.py -- the generated code's printf-family calls against their format strings.

  tools/native/printf_sweep.py <retail ELF> <gen/native/units> [--known tools/native/printf_sweep_known.txt] [-v]

A decomp draft can lose a printf argument (0x3FD1F0's "x%d" called without its value): the text then depends on what
is left in a register, and the port's snprintf reads 0 there. This finds every call of the printf family in the
generated units whose format is static (a string literal, a D_ address, a named guest global -- the string itself or
a pointer to it, as the ELF holds it) and counts the values its conversions take (`*` width / precision included,
%% not) against the values passed. Calls written through b3host::Seq (argorder.py) are read through their lambda.

Reported: every call whose count differs (printf family), and any other call given a format-like literal with fewer
values than it names. A finding listed in --known (unit, callee, needed, passed, and why it is no fault or how it is
fixed) is shown as known; anything else makes the exit code 1. Run it again whenever the decomp snapshot moves.
The ELF is game data: give its path, never commit it. -v also lists the calls whose format is not static (a parameter,
a variable): those cannot be checked here.
"""
import glob
import os
import re
import struct
import sys

# ---- the ELF: PT_LOAD segments
class Elf:
    def __init__(self, path):
        self.b = open(path, "rb").read()
        if self.b[:4] != b"\x7fELF":
            sys.exit(f"printf_sweep: {path}: not an ELF")
        phoff = struct.unpack_from("<I", self.b, 28)[0]
        n = struct.unpack_from("<H", self.b, 44)[0]
        self.segs = [struct.unpack_from("<8I", self.b, phoff + 32 * i) for i in range(n)]

    def off(self, a, size=1):
        for t, off, va, pa, fs, ms, fl, al in self.segs:
            if t == 1 and va <= a and a + size <= va + fs:
                return off + a - va
        return None

    def cstr(self, a):
        o = self.off(a)
        if o is None:
            return None
        e = self.b.find(b"\0", o, o + 600)
        return self.b[o:e].decode("latin1") if e >= 0 else None

    def word(self, a):
        o = self.off(a, 4)
        return struct.unpack_from("<I", self.b, o)[0] if o is not None else None


def printable(s):
    return s is not None and all(9 <= ord(c) < 127 or ord(c) >= 160 for c in s)


def format_at(elf, a):
    """the string at a guest address, or at the pointer it holds (a `const char*` global): the one with a conversion
    first (a pointer's own bytes can read as a short string)"""
    direct = elf.cstr(a)
    direct = direct if printable(direct) and direct else None
    p = elf.word(a)
    via = elf.cstr(p) if p else None
    via = via if printable(via) and via else None
    for s in (direct, via):
        if s and "%" in s:
            return s
    return direct or via


CONV = re.compile(r"%[-+ #0']*(\*|\d+)?(?:\.(\*|\d+)?)?(?:hh|h|ll|l|L|q|j|z|t)?([a-zA-Z%])")


def values_named(fmt):
    n = 0
    for m in CONV.finditer(fmt):
        if m[3] == "%":
            continue
        n += 1 + (m[1] == "*") + (m[2] == "*")
    return n


# ---- the C++ text
def balanced(t, i, open_ch, close_ch):
    """t[i] is open_ch: the index after its matching close_ch (strings and nested brackets skipped)"""
    d = 0
    q = None
    while i < len(t):
        ch = t[i]
        if q:
            if ch == "\\":
                i += 1
            elif ch == q:
                q = None
        elif ch in "\"'":
            q = ch
        elif ch in "([{":
            d += 1
        elif ch in ")]}":
            d -= 1
            if d == 0:
                return i + 1 if ch == close_ch else -1
        i += 1
    return -1


def split_args(s):
    """a call's arguments: commas outside brackets and strings"""
    out, cur, d, q = [], "", 0, None
    i = 0
    while i < len(s):
        ch = s[i]
        if q:
            cur += ch
            if ch == "\\" and i + 1 < len(s):
                cur += s[i + 1]
                i += 1
            elif ch == q:
                q = None
        elif ch in "\"'":
            q = ch
            cur += ch
        elif ch in "([{":
            d += 1
            cur += ch
        elif ch in ")]}":
            d -= 1
            cur += ch
        elif ch == "," and d == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
        i += 1
    if cur.strip():
        out.append(cur.strip())
    return out


SEQ = re.compile(r"b3host::Seq\{")
LAMBDA = re.compile(r"\(\s*\[&\]\s*\(([^)]*)\)\s*->\s*decltype\(auto\)\s*\{\s*return\s+")


def unseq(t):
    """b3host::Seq{e..}([&](auto&& p..) -> decltype(auto) { return f(...p...); }) -> f(...e...), newlines kept"""
    out, i = [], 0
    while True:
        m = SEQ.search(t, i)
        if not m:
            out.append(t[i:])
            return "".join(out)
        b = m.end() - 1
        e = balanced(t, b, "{", "}")
        lm = LAMBDA.match(t, e) if e > 0 else None
        if not lm:
            out.append(t[i:m.end()])
            i = m.end()
            continue
        elems = split_args(t[b + 1:e - 1])
        params = [p.replace("auto&&", "").strip() for p in lm[1].split(",")]
        if len(params) != len(elems):
            out.append(t[i:m.end()])
            i = m.end()
            continue
        body_start = lm.end()
        semi = t.find(";", body_start)
        call = t[body_start:semi]
        for p, x in zip(params, elems):
            call = re.sub(r"static_cast<decltype\(" + re.escape(p) + r"\)&&>\(" + re.escape(p) + r"\)", lambda _m, x=x: "(" + x + ")", call)
        # the Seq expression ends at the lambda's closing `})`: find it from the body's end
        end = t.find("})", semi)
        span = t[m.start():end + 2]
        out.append(t[i:m.start()])
        out.append(call + "\n" * span.count("\n"))
        i = end + 2


DEFINE = re.compile(r"^#define\s+(\w+)\s+\(?&?b3host::guest_global<[^>]*>\(0x([0-9A-Fa-f]+)u?\)\)?", re.M)
CALL = re.compile(r"\b([A-Za-z_]\w*)\s*\(")
SKIP = {"if", "while", "for", "switch", "return", "sizeof", "defined", "decltype", "static_cast", "reinterpret_cast",
        "const_cast", "alignof", "catch"}
TYPE = r"(?:const |unsigned |signed )*(?:char|short|int|long|void|float|double|bool|std::u?int\d+_t)(?: ?\*+)?"
FMT_INDEX = {"printf": 0, "sceprintf": 0, "kprintf": 0, "sprintf": 1, "fprintf": 1, "snprintf": 2}


def strip_value(x):
    y = x.strip()
    for _ in range(6):
        y0 = y
        y = re.sub(r"^b3host::(?:pcast|icast)<[^>]*>\((.*)\)$", r"\1", y)
        y = re.sub(r"^\(" + TYPE + r"\)\s*(?=\S)", "", y)   # (a C cast: a type, then the value)
        y = re.sub(r"^\((.*)\)$", r"\1", y)
        y = y.lstrip("&").strip()
        y = re.sub(r"(?:\.field_0|\[0\])$", "", y)
        if y == y0:
            break
    return y


def static_format(x, defines, elf):
    y = strip_value(x)
    if re.fullmatch(r'(?:"(?:[^"\\]|\\.)*"\s*)+', y):
        return bytes("".join(re.findall(r'"((?:[^"\\]|\\.)*)"', y)), "latin1").decode("unicode_escape")
    m = re.fullmatch(r"D_([0-9A-Fa-f]{8})", y)
    if m:
        return format_at(elf, int(m[1], 16))
    if y in defines:
        return format_at(elf, defines[y])
    return None


def scan_unit(path, elf):
    raw = open(path, encoding="utf-8", errors="replace").read()
    defines = {m[1]: int(m[2], 16) for m in DEFINE.finditer(raw)}
    t = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m[0]), raw, flags=re.S)
    lines = []
    for ln in t.split("\n"):
        s = ln.lstrip()
        if s.startswith("#") or (s.startswith("extern") and s.rstrip().endswith(";")) or "register_code(" in s:
            lines.append("")   # (preprocessor lines, prototypes, the callback registrations: no calls)
        else:
            lines.append(re.sub(r'(?<![:"])//.*', "", ln))
    t = unseq("\n".join(lines))
    found = []
    for m in CALL.finditer(t):
        name = m[1]
        if name in SKIP:
            continue
        e = balanced(t, m.end() - 1, "(", ")")
        if e < 0:
            continue
        args = split_args(t[m.end():e - 1])
        if not args or any(a == "..." or re.fullmatch(TYPE, a) for a in args):
            continue   # (a declaration's parameter types: decltype(...) and the like)
        base = re.sub(r"^b3guest_", "", name).lower()
        isp = "printf" in base
        if isp and base.startswith("v"):
            continue   # (a va_list: its values are not counted here)
        line = t.count("\n", 0, m.start()) + 1
        fi = FMT_INDEX.get(base)
        fmt = None
        if fi is not None and fi < len(args):
            fmt = static_format(args[fi], defines, elf)
        else:
            for k, x in enumerate(args):
                s = static_format(x, defines, elf)
                if s and (isp or re.search(r"%[-0-9.]*l*[dsxXufc]", s)):
                    fi, fmt = k, s
                    break
        if fmt is None:
            if isp:
                found.append(("unresolved", os.path.basename(path), line, name, args[fi] if fi is not None and fi < len(args) else str(args)))
            continue
        need, have = values_named(fmt), len(args) - fi - 1
        if have != need and (isp or have < need):
            found.append(("mismatch", os.path.basename(path), line, name, need, have, fmt))
        elif isp:
            found.append(("ok", os.path.basename(path), line, name))
    return found


def load_known(path):
    known = {}
    if not path or not os.path.exists(path):
        return known
    for ln in open(path, encoding="utf-8"):
        ln = ln.strip()
        if not ln or ln.startswith("#"):
            continue
        unit, callee, need, have, why = (ln.split(None, 4) + [""] * 5)[:5]
        known[(unit, callee, int(need), int(have))] = why
    return known


def main(argv):
    verbose = "-v" in argv
    argv = [a for a in argv if a != "-v"]
    known_path = None
    if "--known" in argv:
        k = argv.index("--known")
        known_path = argv[k + 1]
        del argv[k:k + 2]
    if len(argv) != 3:
        sys.exit(__doc__)
    elf = Elf(argv[1])
    known = load_known(known_path)
    allf = []
    for f in sorted(glob.glob(os.path.join(argv[2], "**", "*.cpp"), recursive=True)):
        allf += scan_unit(f, elf)
    ok = sum(1 for x in allf if x[0] == "ok")
    bad = [x for x in allf if x[0] == "mismatch"]
    unres = [x for x in allf if x[0] == "unresolved"]
    new = 0
    print(f"printf_sweep: {ok + len(bad)} calls checked, {len(bad)} with another count than their format names, "
          f"{len(unres)} with a format that is not static")
    for _, unit, line, name, need, have, fmt in bad:
        why = known.get((unit, name, need, have))
        if why is None:
            new += 1
        tag = f"known: {why}" if why is not None else "NEW"
        print(f"  {unit}:{line} {name}: the format names {need}, {have} passed ({fmt[:60]!r}) -- {tag}")
    if verbose:
        for _, unit, line, name, arg in unres:
            print(f"  (not static) {unit}:{line} {name}: {arg[:90]}")
    print(f"printf_sweep: {'PASS' if new == 0 else 'FAIL'} ({new} new)")
    return 1 if new else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
