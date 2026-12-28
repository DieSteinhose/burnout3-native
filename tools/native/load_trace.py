#!/usr/bin/env python3
# load_trace.py <log>... -- loadcache (2026-12-22): the race loads of $B3_LOAD_TRACE=1 logs (include/b3live/loadtrace.h), one row
# each, in ms: Accept (the last scripted key down) to the loading screen, the game's load (with the disc's opens + reads), the
# scene wait, the loading screen's end to the first race frame, the total; the route's decode (and whether the prefetch had
# done it), its GPU half, pipelines made during the load, the vehicles' preload, the HD pack's prepare.
import re, sys

def loads(path):
    ev = []
    disc = []
    for line in open(path, errors="replace"):
        m = re.match(r"\[loadtrace\] ([0-9.]+) (.*)", line.strip())
        if m:
            ev.append((float(m.group(1)), m.group(2)))
            continue
        m = re.search(r"the load's disc: (\d+) opens \(([0-9.]+) ms\), (\d+) reads, ([0-9.]+) MB \(([0-9.]+) ms\) of ([0-9.]+) s wall", line)
        if m:
            disc.append((float(m.group(2)), float(m.group(5)), float(m.group(4))))
    out = []
    di = 0
    i = 0
    last_key = None
    cur = None
    for t, s in ev:
        if s.startswith("key "):
            last_key = t
            if cur and cur.get("frame") is None and cur.get("gone") is None:
                pass
        elif s.startswith("loading screen up"):
            kind = re.search(r"kind (\d+)", s).group(1)
            cur = {"key": last_key, "up": t, "kind": kind, "decode": [], "gpu": 0.0, "pipes": [0, 0.0], "veh": None, "wait": 0, "route": "",
                   "decode_total": None, "decode_t": None, "prefetch": "", "hd": 0.0}
            out.append(cur)
        elif cur is None:
            continue
        elif s.startswith("loading screen gone"):
            cur["gone"] = t
            if di < len(disc):
                cur["disc"] = disc[di]
                di += 1
        elif s.startswith("scene wait ends"):
            cur["wait"] = int(re.search(r"after (\d+) ms", s).group(1))
        elif s.startswith("route ") and " named by" in s:
            cur["route"] = s.split()[1]
            cur["named"] = t
        elif "built at the loading screen's start" in s:   # (the early GPU half: the header later finds it built)
            cur["route"] = s.split()[1].rstrip(":")
        elif "prefetch taken" in s:
            cur["prefetch"] = "decoded" if "(decoded)" in s else "decoding"
        elif "decode asked at the load" in s:
            cur["prefetch"] = "none"
        elif s.startswith("decode ") and ": done in" in s:
            m2 = re.search(r"files ([0-9.]+) MB, geometry ([0-9.]+) MB, textures ([0-9.]+) MB, HD originals ([0-9.]+)", s)
            if m2: cur["size"] = tuple(float(x) for x in m2.groups())
            cur["decode_total"] = float(re.search(r"done in ([0-9.]+)", s).group(1))
            cur["decode_t"] = t
        elif s.startswith("decode ") and "hd_prefetch" in s:
            cur["hd"] += float(re.search(r"hd_prefetch ([0-9.]+)", s).group(1))
        elif s.startswith("route ") and " ready:" in s:
            cur["gpu"] = float(re.search(r"GPU half ([0-9.]+)", s).group(1))
            cur["ready"] = t
        elif s.startswith("pipeline made"):
            if cur.get("frame") is None:
                cur["pipes"][0] += 1
                cur["pipes"][1] += float(re.search(r"([0-9.]+) ms", s).group(1))
        elif s.startswith("vehicles: preload done"):
            m = re.search(r"(\d+) models, ([0-9.]+) ms \(HD (\d+) files ([0-9.]+) ms\)", s)
            cur["veh"] = float(m.group(2))
            cur["vhd"] = float(m.group(4))
        elif s.startswith("first race frame"):
            if cur.get("frame") is None:
                cur["frame"] = t
    return out

def row(c):
    k = c["key"]
    f = c.get("frame")
    g = c.get("gone")
    d = c.get("disc", (0, 0, 0))
    def ms(a, b):
        return "%6.0f" % (b - a) if a is not None and b is not None else "     -"
    return ("%-8s k%s accept>up %s up>gone %s (disc %4.0f+%4.0f ms %5.1f MB) wait %5d gone>frame %s | TOTAL %s | decode %s %s gpu %5.0f "
            "pipes %d/%.0f ms veh %s hd %s") % (
        c["route"] or "-", c["kind"], ms(k, c["up"]), ms(c["up"], g), d[0], d[1], d[2], c["wait"], ms(g, f), ms(k, f),
        ("%5.0f" % c["decode_total"]) if c["decode_total"] else "    -", c["prefetch"] or "-", c["gpu"], c["pipes"][0], c["pipes"][1],
        ("%5.0f" % c["veh"]) if c["veh"] is not None else "    -", ("%4.0f" % (c["hd"] + c.get("vhd", 0))))

for p in sys.argv[1:]:
    print("==", p)
    for c in loads(p):
        if c.get("frame") is None and not c["route"]:
            continue
        print(row(c))
