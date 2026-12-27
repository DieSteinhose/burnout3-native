#!/usr/bin/env bash
# tls_check.sh -- fibersd: every thread_local in src/ include/ tools/ and gen/ is classified in tools/native/tls_check.txt
# (what it is when guest threads are fibers on one host thread: b3host/fiber_tls.h). A new thread_local fails here until
# it is listed: one that holds a guest thread's state must also get a fiber_tls slot. gen/ may have none at all.
# Last line: "tls_check: PASS <n> thread_locals classified" or "tls_check: FAIL ..."; exit 0 / 1.
set -euo pipefail
cd "$(dirname "$0")/../.."
python3 -I - tools/native/tls_check.txt <<'PY'
import os, re, sys
table = {}
for line in open(sys.argv[1]):
    line = line.strip()
    if not line or line.startswith('#'):
        continue
    f, name, kind = line.split()[:3]
    if kind not in ('guest', 'switch', 'transient', 'host', 'tool'):
        print(f"tls_check: FAIL unknown kind {kind!r} for {f} {name}"); sys.exit(1)
    table[(f, name)] = kind
def strip(text):   # comments and string / char literals out, newlines kept
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith('//', i):
            j = text.find('\n', i); i = n if j < 0 else j
        elif text.startswith('/*', i):
            j = text.find('*/', i + 2); seg = text[i:n if j < 0 else j + 2]; out.append('\n' * seg.count('\n')); i = n if j < 0 else j + 2
        elif c in '"\'':
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == '\\' else 1
            i = j + 1
        else:
            out.append(c); i += 1
    return ''.join(out)
found, bad = set(), []
decl = re.compile(r'\bthread_local\b([^;={(]*)')
for root in ('src', 'include', 'tools', 'gen'):
    for d, _, files in os.walk(root):
        for fn in files:
            if not fn.endswith(('.cpp', '.h', '.hpp', '.inc', '.c', '.cc')):
                continue
            p = os.path.join(d, fn)
            try:
                text = open(p, encoding='utf-8', errors='replace').read()
            except OSError:
                continue
            if 'thread_local' not in text:
                continue
            for k, line in enumerate(strip(text).split('\n'), 1):
                for m in decl.finditer(line):
                    head = re.sub(r'\[[^\]]*\]', '', m.group(1)).strip()
                    ids = re.findall(r'[A-Za-z_]\w*', head)
                    name = ids[-1] if ids else '?'
                    if root == 'gen':
                        bad.append(f"{p}:{k}: thread_local {name} in generated code"); continue
                    found.add((p, name))
                    if (p, name) not in table:
                        bad.append(f"{p}:{k}: thread_local {name} not in tools/native/tls_check.txt")
for key in sorted(set(table) - found):
    bad.append(f"{key[0]} {key[1]}: listed in tls_check.txt but not found (renamed or gone: update the list)")
for b in bad:
    print(b)
if bad:
    print(f"tls_check: FAIL {len(bad)} problem(s)"); sys.exit(1)
print(f"tls_check: PASS {len(found)} thread_locals classified")
PY
