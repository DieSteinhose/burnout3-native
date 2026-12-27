#!/usr/bin/env python3
"""sdk_headers.py -- cross_check.sh's sdk stage: the port's own sources must not include, outside a preprocessor guard that
leaves the Mac out, a system header macOS's SDK has not (or, <ucontext.h>, refuses without _XOPEN_SOURCE). Linux has them
all, so no other stage of the check sees one. Prints each and exits 1; else one line and 0."""
import re
import subprocess
import sys

MISSING = {
    "ucontext.h", "malloc.h", "endian.h", "byteswap.h", "error.h", "features.h", "link.h", "values.h", "sys/auxv.h", "sys/epoll.h",
    "sys/eventfd.h", "sys/inotify.h", "sys/prctl.h", "sys/sendfile.h", "sys/signalfd.h", "sys/timerfd.h", "sys/personality.h",
    "sys/sysinfo.h", "sys/sysmacros.h", "threads.h", "xmmintrin.h", "emmintrin.h", "immintrin.h", "x86intrin.h", "cpuid.h",
}
INCLUDE = re.compile(r"#\s*include\s*<([^>]+)>")


def mac_sees(conditions):
    """False when a branch the line is in is surely not the Mac's."""
    for taken, earlier in conditions:
        if re.search(r"!\s*defined\s*\(?\s*__APPLE__|\bifndef\s+__APPLE__", taken):
            return False
        negated = re.search(r"!\s*defined|\bifndef\b", taken)
        # (every alternative of an || is another system's or processor's)
        if not negated and all(re.search(r"_WIN32|__linux__|__GLIBC__|__x86_64__|__i386__|_M_X64|_M_IX86|__SSE|__MINGW", part) for part in taken.split("||")):
            return False
        if taken.startswith("else") and any(re.search(r"__APPLE__", e) and "!" not in e and "ifndef" not in e for e in earlier):
            return False
    return True


def main():
    files = subprocess.run(["git", "ls-files", "src", "include", "tools/native"], capture_output=True, text=True, check=True).stdout.split()
    files = [f for f in files if f.endswith((".cpp", ".h", ".c")) and "third_party" not in f]
    bad = []
    for name in files:
        stack = []   # (the branch being read, the branches of this #if before it)
        for number, line in enumerate(open(name, errors="replace"), 1):
            text = line.strip()
            directive = re.match(r"#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)", text)
            if directive:
                word, rest = directive.group(1), directive.group(2)
                if word in ("if", "ifdef", "ifndef"):
                    stack.append((word + rest, []))
                elif word in ("elif", "else") and stack:
                    taken, earlier = stack[-1]
                    stack[-1] = (word + rest, earlier + [taken])
                elif word == "endif" and stack:
                    stack.pop()
                continue
            include = INCLUDE.match(text)
            header = include and include.group(1)
            if header and (header in MISSING or header.startswith(("linux/", "asm/"))) and mac_sees(stack):
                bad.append(f"  {name}:{number}: <{header}>")
    if bad:
        print("\n".join(bad))
        print(f"sdk: FAIL {len(bad)} includes the Mac would see")
        return 1
    print(f"sdk: PASS {len(files)} files")
    return 0


sys.exit(main())
