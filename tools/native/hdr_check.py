#!/usr/bin/env python3
"""hdr_check.py -- hdr (GitHub #44): an offscreen frame's HDR output (b3gfx's B3GFX_HDR_DUMP: the present pass into an
scRGB RGBA16F or HDR10 RGB10A2 target, its pixels as they are) decoded and checked against the same frame's SDR shot:
  - every channel the SDR shot has below white (< 255) decodes back to it (2.2 curve, PAPER WHITE) within --tol levels:
    nothing up to SDR's white changes, in Classic and Enhanced alike. HDR10 is compared in its own terms: a pixel with no
    channel at white, taken to BT.2020 and PQ, its 10-bit codes within one of the range the SDR value's 8-bit rounding
    allows (back in BT.709 a bright channel's 10-bit step would spread into a saturated colour's small ones);
  - Classic: nothing above paper white at all; Enhanced: what is above it is where SDR clipped (255), at most the peak;
  - the 2D stage (HUD, menus, prompts; HDR.raw.2d beside it when the frame had one: a byte a pixel, 1 where the 2D
    changed the frame): none of its pixels above paper white.
Prints the counts, the share of pixels above paper white and the brightest value (nits); exit 1 when a check fails.
Python standard library only.
Usage: hdr_check.py SDR.png HDR.raw [--paper 200] [--peak 1000] [--classic] [--tol 1]"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "golden"))
from pngdiff import read_png  # noqa: E402


def half(h):
    return struct.unpack("<e", struct.pack("<H", h))[0]


def pq_nits(e):  # ST 2084 EOTF
    m1, m2 = 2610 / 16384, 2523 / 4096 * 128
    c1, c2, c3 = 3424 / 4096, 2413 / 4096 * 32, 2392 / 4096 * 32
    p = max(e, 0.0) ** (1 / m2)
    return 10000.0 * (max(p - c1, 0.0) / (c2 - c3 * p)) ** (1 / m1)


def pq(nits):  # ST 2084 inverse EOTF
    m1, m2 = 2610 / 16384, 2523 / 4096 * 128
    c1, c2, c3 = 3424 / 4096, 2413 / 4096 * 32, 2392 / 4096 * 32
    y = min(max(nits / 10000.0, 0.0), 1.0) ** m1
    return ((c1 + c2 * y) / (1 + c3 * y)) ** m2


# BT.709 -> BT.2020 (hdr_map.h's to_bt2020; every coefficient positive: a range maps to a range)
T = ((0.627404, 0.329283, 0.043313), (0.069097, 0.919540, 0.011362), (0.016391, 0.088013, 0.895595))
# BT.2020 -> BT.709 (the inverse of hdr_map.h's to_bt2020)
M = ((1.660491, -0.587641, -0.072850), (-0.124550, 1.132900, -0.008349), (-0.018151, -0.100579, 1.118730))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sdr")
    ap.add_argument("raw")
    ap.add_argument("--paper", type=float, default=200.0)
    ap.add_argument("--peak", type=float, default=1000.0)
    ap.add_argument("--classic", action="store_true")
    ap.add_argument("--tol", type=int, default=1)
    a = ap.parse_args()
    w, h, bpp, px = read_png(a.sdr)
    data = open(a.raw, "rb").read()
    hdr10 = a.raw.endswith("_hdr10.raw")
    if len(data) != w * h * (4 if hdr10 else 8):
        print(f"hdr_check: FAIL {a.raw}: {len(data)} bytes, not {w}x{h}")
        return 1
    mask = None
    if os.path.exists(a.raw + ".2d"):
        mask = open(a.raw + ".2d", "rb").read()
        if len(mask) != w * h:
            print(f"hdr_check: FAIL {a.raw}.2d: {len(mask)} bytes, not {w * h}")
            return 1
    bad_below = above = above_unclipped = over_peak = hot2d = n2d = 0
    worst = 0
    brightest = 0.0
    for i in range(w * h):
        s = px[i * bpp:i * bpp + 3]
        if hdr10:
            (word,) = struct.unpack_from("<I", data, i * 4)
            e = [((word >> (10 * k)) & 1023) / 1023.0 for k in range(3)]
            n2020 = [pq_nits(v) for v in e]
            nits = [sum(M[r][c] * n2020[c] for c in range(3)) for r in range(3)]
        else:
            nits = [half(struct.unpack_from("<H", data, i * 8 + 2 * k)[0]) * 80.0 for k in range(3)]
        hot = False
        if hdr10 and max(s) < 255:   # below white, in PQ codes (the docstring)
            lo = [(max(c - 0.5, 0) / 255.0) ** 2.2 for c in s]
            hi = [(min(c + 0.5, 255) / 255.0) ** 2.2 for c in s]
            for r in range(3):
                code = e[r] * 1023
                clo = 1023 * pq(a.paper * sum(T[r][c] * lo[c] for c in range(3))) - a.tol
                chi = 1023 * pq(a.paper * sum(T[r][c] * hi[c] for c in range(3))) + a.tol
                d = max(clo - code, code - chi, 0.0)
                worst = max(worst, d)
                if d > 0.5:
                    bad_below += 1
        for k in range(3):
            lin = max(nits[k], 0.0) / a.paper
            brightest = max(brightest, nits[k])
            if s[k] < 255 and not hdr10:
                back = 255.0 * min(lin, 1.0) ** (1 / 2.2)
                d = abs(back - s[k])
                worst = max(worst, d)
                if d > a.tol + 0.5:
                    bad_below += 1
            if lin > 1.0 + 2e-3 * (40 if hdr10 else 1):
                hot = True
                if s[k] < 255:
                    above_unclipped += 1
                if nits[k] > a.peak * (1.02 if hdr10 else 1.01):
                    over_peak += 1
        above += hot
        if mask is not None and mask[i]:
            n2d += 1
            hot2d += hot
    share = 100.0 * above / (w * h)
    print(f"hdr_check: {w}x{h} {'HDR10' if hdr10 else 'scRGB'} paper {a.paper:.0f} peak {a.peak:.0f} "
          f"{'Classic' if a.classic else 'Enhanced'}: below white off by at most {worst:.2f} {'codes past the range' if hdr10 else 'levels'} ({bad_below} channels "
          f"past {a.tol}); {above} pixels above paper white ({share:.2f} %), brightest {brightest:.0f} nits; " +
          (f"2D: {n2d} pixels, {hot2d} above paper white" if mask is not None else "no 2D mask"))
    fail = bad_below > 0 or over_peak > 0 or above_unclipped > 0 or (a.classic and above > 0) or hot2d > 0
    print("hdr_check: " + ("FAIL" if fail else "PASS") +
          (f" (over the peak: {over_peak}; above white where SDR was not white: {above_unclipped}; 2D above paper white: {hot2d})" if fail else ""))
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main())
