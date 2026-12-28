#!/usr/bin/env python3
"""Burnout 3 style button prompt icons: one generator, one set of rules (see spec.md).

Usage: python3 -I tools/glyphs/gen_glyphs.py [out dir]   (default assets/glyphs/burnout; writes svg/<size>/,
       png/<size>/, the larger ladder png/<64|92|138>/ rasterised from svg/46, and with SHEETS=1 the review sheets)
       then python3 -I tools/glyphs/pack_glyphs.py  (src/b3replay/glyphset.b3gl: what the programs embed)
Every icon is built per target height from the hinted table in SIZES; nothing is
scaled after the fact, so every horizontal edge and every frame lands on whole pixels.
"""
import base64, math, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

OUT = (os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else
       os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "glyphs", "burnout"))
LADDER = (64, 92, 138)          # larger heights (4K windows): svg/46 rasterised at that height (vector, so still crisp)

# ---------------------------------------------------------------- the spec
#        H: (S stroke, c cap height, w letter width, sq square-symbol side,
#            rb shoulder corner radius, arm d-pad arm width, wm mouse width)
SIZES = {
    16: dict(S=2, Sh=1.5, g=2, c=8,  w=6,  sq=6,  rb=7,  arm=6,  wm=12),
    21: dict(S=2, Sh=2, g=2, c=11, w=7,  sq=9,  rb=9,  arm=7,  wm=14),
    28: dict(S=3, Sh=3, g=2, c=14, w=9,  sq=14, rb=12, arm=10, wm=19),
    34: dict(S=4, Sh=4, g=3, c=18, w=12, sq=16, rb=15, arm=12, wm=24),
    46: dict(S=5, Sh=5, g=4, c=24, w=15, sq=22, rb=20, arm=16, wm=31),
}
TB = {16: 8, 21: 13, 28: 16, 34: 20, 46: 28}         # PlayStation triangle base
SP = {16: 1.5, 21: 1.5, 28: 2, 34: 2, 46: 3}        # PlayStation symbol stroke (fine line)
SMALL = {                                            # two-letter labels inside a round stick
    16: dict(S=1.5, Sh=1.5, g=1, c=7,  w=4),
    21: dict(S=2,   Sh=2,   g=1, c=9,  w=6),
    28: dict(S=2,   Sh=2,   g=2, c=11, w=7),
    34: dict(S=3,   Sh=3,   g=2, c=14, w=9),
    46: dict(S=4,   Sh=4,   g=3, c=18, w=12),
}
SLANT = 0.2                       # 1 px sideways per 5 px of height (11.3 deg)

NAVY_T, NAVY_B = "#17233f", "#0b111f"     # body fill (the game's panel navy)
LITE_T, LITE_B = "#eef6fc", "#8fb6d6"     # inverted fill (the steel title gradient)
FRAME = "#74aae6"                         # the panels' light-blue frame
WHITE = "#ffffff"
DARK = "#0b111f"
# (2026-12-17): the face buttons as the game's glyphs are -- the ring in the frame's blue, the symbol in its
# button's colour, today's hues (the port's drawn PlayStation symbols, matched to the game's pictures, and its Xbox
# letters: prompts.cpp paint_symbol). (The set first had the ring in the button's colour too.)
PS = dict(cross="#8cb5f2", circle="#f27385", square="#ed8cd9", triangle="#59ccb8")
XB = dict(A="#73cc47", B="#ed4d40", X="#4d94f7", Y="#facc33")
BG_BAR, BG_GREY = "#141920", "#808080"


def f(v):
    s = "%.3f" % v
    return s.rstrip("0").rstrip(".") if "." in s else s


def rnd(v):                        # round half down: mid bars sit high, never blurred
    return math.floor(v + 0.4999)


# ---------------------------------------------------------------- letterforms
# Monoline skeletons on a unit box: X 0..1 across (w - S), Y 0..1 down (c - S).
# flags: r = rounded corner, e = end runs past the box (the box clips it square),
# b = free terminal cut flush.  All other ends are square-capped so joins close fully.
# A stroke starting with "Z" is closed.  Width class: n normal, w wide (= c), i stem, d digit 1, t narrow (zero, so 0 is not O).
M = 0.5
GL = {
    "A": ("n", [[(0, 1), (0, 0, "r"), (1, 0, "r"), (1, 1)], [(0, .6), (1, .6)]]),
    "B": ("n", [[(0, 0), (0, 1)], [(0, 0), (1, 0, "r"), (1, M, "r"), (0, M)],
                [(0, M), (1, M, "r"), (1, 1, "r"), (0, 1)]]),
    "C": ("o", [[(1, .3, "b"), (1, 0, "r"), (0, 0, "r"), (0, 1, "r"), (1, 1, "r"), (1, .7, "b")]]),
    "D": ("o", [["Z", (0, 0), (1, 0, "r"), (1, 1, "r"), (0, 1)]]),
    "E": ("n", [[(1, 0), (0, 0), (0, 1), (1, 1)], [(0, M), (.85, M)]]),
    "F": ("n", [[(1, 0), (0, 0), (0, 1)], [(0, M), (.85, M)]]),
    "G": ("o", [[(1, 0), (0, 0, "r"), (0, 1, "r"), (1, 1, "r"), (1, M), (.5, M, "b")]]),
    "H": ("n", [[(0, 0), (0, 1)], [(1, 0), (1, 1)], [(0, M), (1, M)]]),
    "I": ("i", [[(0, 0), (0, 1)]]),
    "J": ("n", [[(1, 0), (1, 1, "r"), (0, 1, "r"), (0, .62, "b")]]),
    "K": ("n", [[(0, 0), (0, 1)], [(1, 0, "e"), (.1, M), (1, 1, "e")]]),
    "L": ("n", [[(0, 0), (0, 1), (1, 1)]]),
    "M": ("w", [[(0, 1), (0, 0), (.5, .72), (1, 0), (1, 1)]]),
    "N": ("n", [[(0, 1), (0, 0), (1, 1), (1, 0)]]),
    "O": ("o", [["Z", (0, 0, "r"), (1, 0, "r"), (1, 1, "r"), (0, 1, "r")]]),
    "P": ("n", [[(0, 0), (0, 1)], [(0, 0), (1, 0, "r"), (1, M, "r"), (0, M)]]),
    "Q": ("o", [["Z", (0, 0, "r"), (1, 0, "r"), (1, 1, "r"), (0, 1, "r")], [(.4, .5, "b"), (1, 1, "e")]]),
    "R": ("n", [[(0, 0), (0, 1)], [(0, 0), (1, 0, "r"), (1, M, "r"), (0, M)], [(.4, M), (1, 1, "e")]]),
    "S": ("n", [[(1, .25, "b"), (1, 0, "r"), (0, 0, "r"), (0, M, "r"), (1, M, "r"), (1, 1, "r"),
                 (0, 1, "r"), (0, .75, "b")]]),
    "T": ("n", [[(0, 0), (1, 0)], [(.5, 0), (.5, 1)]]),
    "U": ("n", [[(0, 0), (0, 1, "r"), (1, 1, "r"), (1, 0)]]),
    "V": ("n", [[(0, 0, "e"), (.5, 1), (1, 0, "e")]]),
    "W": ("w", [[(0, 0, "e"), (.24, 1), (.5, .3), (.76, 1), (1, 0, "e")]]),
    "X": ("n", [[(0, 0, "e"), (1, 1, "e")], [(1, 0, "e"), (0, 1, "e")]]),
    "Y": ("n", [[(0, 0, "e"), (.5, M), (1, 0, "e")], [(.5, M), (.5, 1)]]),
    "Z": ("n", [[(0, 0), (1, 0), (0, 1), (1, 1)]]),
    "0": ("n", [["Z", (0, 0, "r"), (1, 0, "r"), (1, 1, "r"), (0, 1, "r")]]),
    "1": ("d", [[(0, .3), (1, 0), (1, 1)]]),
    "2": ("n", [[(0, .28, "b"), (0, 0, "r"), (1, 0, "r"), (1, .45, "r"), (0, 1), (1, 1)]]),
    "3": ("n", [[(0, .25, "b"), (0, 0, "r"), (1, 0, "r"), (1, M, "r"), (.35, M, "b")],
                [(.35, M, "b"), (1, M, "r"), (1, 1, "r"), (0, 1, "r"), (0, .75, "b")]]),
    "4": ("n", [[(0, 0), (0, .62), (1, .62)], [(.72, 0), (.72, 1)]]),
    "5": ("n", [[(1, 0), (0, 0), (0, .42), (1, .42, "r"), (1, 1, "r"), (0, 1, "r"), (0, .75, "b")]]),
    "6": ("n", [[(1, 0), (0, 0, "r"), (0, 1, "r"), (1, 1, "r"), (1, M, "r"), (0, M)]]),
    "7": ("n", [[(0, 0), (1, 0), (.3, 1, "e")]]),
    "8": ("n", [["Z", (0, 0, "r"), (1, 0, "r"), (1, M, "r"), (0, M, "r")],
                ["Z", (0, M, "r"), (1, M, "r"), (1, 1, "r"), (0, 1, "r")]]),
    "9": ("n", [[(0, 1), (1, 1, "r"), (1, 0, "r"), (0, 0, "r"), (0, M, "r"), (1, M)]]),
}


# Xbox face letters: upright, geometric, round caps and joins (drawn here, no font).
GLX = {
    "A": (.82, [[(0, 1), (.5, 0), (1, 1)], [(.22, .66), (.78, .66)]]),
    "B": (.68, [[(0, 0), (0, 1)], [(0, 0), (.86, 0, "r"), (.86, M, "r"), (0, M)],
                [(0, M), (1, M, "r"), (1, 1, "r"), (0, 1)]]),
    "X": (.78, [[(0, 0), (1, 1)], [(1, 0), (0, 1)]]),
    "Y": (.82, [[(0, 0), (.5, .54), (1, 0)], [(.5, .54), (.5, 1)]]),
}


def xglyph(ch, H, z, col):
    S, c = (1.5 if H == 16 else z["S"]), z["c"]     # 2 px fills the A and B at an 8 px cap
    gw = rnd(c * GLX[ch][0])
    if (H - gw) % 2:
        gw += 1
    x, y = (H - gw) // 2, (H - c) // 2
    if ch == "B":                                    # stem-heavy on the left: optical centre
        x += 1
    out = ""
    for st in GLX[ch][1]:
        pts = [(x + S / 2 + p[0] * (gw - S), y + S / 2 + rnd(p[1] * (c - S)), len(p) > 2) for p in st]
        out += '<path d="%s"/>' % rounded_path(pts, False, c)
    return ('<g fill="none" stroke="%s" stroke-width="%s" stroke-linecap="round" stroke-linejoin="round">%s</g>'
            % (col, f(S), out))


def glyph_w(ch, z):
    cls = GL[ch][0]
    return {"n": z["w"], "o": z["w"] + max(1, round(z["S"] / 3)), "w": rnd(z["w"] * 1.3), "i": z["S"],
            "d": z["S"] + rnd(z["w"] * 0.34)}[cls]


def rounded_path(pts, closed, r):
    """pts: [(x, y, rounded)] in px -> SVG path with cubic corners of radius r."""
    n = len(pts)

    def corner(i):
        x, y, rd = pts[i]
        if not rd or (not closed and i in (0, n - 1)):
            return None
        px, py, _ = pts[(i - 1) % n]
        nx, ny, _ = pts[(i + 1) % n]
        l1, l2 = math.hypot(px - x, py - y), math.hypot(nx - x, ny - y)
        d1, d2 = min(r, l1 / 2), min(r, l2 / 2)
        a = (x + (px - x) / l1 * d1, y + (py - y) / l1 * d1)
        b = (x + (nx - x) / l2 * d2, y + (ny - y) / l2 * d2)
        k = 0.56
        return a, (a[0] + (x - a[0]) * k, a[1] + (y - a[1]) * k), \
            (b[0] + (x - b[0]) * k, b[1] + (y - b[1]) * k), b

    def seg(i):
        c = corner(i)
        if c is None:
            return "L%s %s" % (f(pts[i][0]), f(pts[i][1]))
        a, c1, c2, b = c
        return "L%s %s C%s %s %s %s %s %s" % tuple(f(v) for v in (*a, *c1, *c2, *b))

    c0 = corner(0)
    start = c0[3] if c0 else pts[0][:2]
    d = "M%s %s" % (f(start[0]), f(start[1]))
    for i in range(1, n):
        d += seg(i)
    if closed:
        d += (seg(0) if c0 else "") + "Z"
    return d


def glyph_strokes(ch, z):
    """Skeleton strokes in drawing space (y stretched by S / Sh): [(points, closed)]."""
    S, Sh, c = z["S"], z["Sh"], z["c"]
    k = Sh / S                     # bars may be lighter than stems: draw in a y-stretched space
    gw = glyph_w(ch, z)
    res = []
    for st in GL[ch][1]:
        closed = st[0] == "Z"
        raw = st[1:] if closed else st
        pts = []
        for p in raw:
            fl = p[2] if len(p) > 2 else ""
            pts.append([S / 2 + p[0] * (gw - S), (Sh / 2 + rnd(p[1] * (c - Sh) - 0.25 * (Sh != int(Sh)))) / k, fl])
        for i, j in ((0, 1), (len(pts) - 1, len(pts) - 2)):
            if "e" in pts[i][2]:
                dx, dy = pts[i][0] - pts[j][0], pts[i][1] - pts[j][1]
                l = math.hypot(dx, dy)
                pts[i][0] += dx / l * S * 1.5
                pts[i][1] += dy / l * S * 1.5
            elif "b" in pts[i][2]:                  # free terminal: cut flush, no projecting cap
                dx, dy = pts[i][0] - pts[j][0], pts[i][1] - pts[j][1]
                l = math.hypot(dx, dy)
                pts[i][0] -= dx / l * S / 2
                pts[i][1] -= dy / l * S / 2
        res.append((pts, closed))
    return res


def glyph(ch, z, x, y, col):
    """One letter at integer (x, y): clipped to its w x c box, then slanted about mid-height."""
    S, Sh, c = z["S"], z["Sh"], z["c"]
    k = Sh / S
    gw = glyph_w(ch, z)
    rad = 0.46 * (z["w"] - S)
    out = []
    for pts, closed in glyph_strokes(ch, z):
        d = rounded_path([(p[0], p[1], "r" in p[2]) for p in pts], closed, rad)
        out.append('<path d="%s"/>' % d)
    cid = "c%dx%d" % (gw, c)
    return ('<defs><clipPath id="%s"><rect width="%d" height="%s"/></clipPath></defs>'
            '<g transform="matrix(1 0 %s 1 %s %d) scale(1 %s)"><g clip-path="url(#%s)" fill="none" stroke="%s" '
            'stroke-width="%s" stroke-linecap="square" stroke-linejoin="miter" stroke-miterlimit="30">%s</g></g>'
            % (cid, gw, f(c / k), f(-SLANT), f(x + SLANT * c / 2), y, f(k), cid, col, f(S), "".join(out)))


_prof = {}


def profile(ch, z):
    """Ink edges per pixel row of the upright letter: (left[], right[]), measured from the skeleton."""
    key = (ch, z["c"], z["w"], z["S"])
    if key in _prof:
        return _prof[key]
    S, Sh, c = z["S"], z["Sh"], z["c"]
    k = Sh / S
    gw = glyph_w(ch, z)
    L, R = [gw] * c, [0] * c
    for pts, closed in glyph_strokes(ch, z):
        seq = pts + [pts[0]] if closed else pts
        for a, b in zip(seq, seq[1:]):
            for t in range(41):
                x = a[0] + (b[0] - a[0]) * t / 40
                y = (a[1] + (b[1] - a[1]) * t / 40) * k
                for row in range(c):
                    if abs(row + 0.5 - y) <= Sh / 2:
                        L[row] = min(L[row], max(0, x - S / 2))
                        R[row] = max(R[row], min(gw, x + S / 2))
    _prof[key] = (L, R)
    return L, R


def pair_gap(a, b, z):
    """Box-to-box distance for the pair: even optical gaps, and the ink never closer than g."""
    g = z["g"]
    Ra, Lb = profile(a, z)[1], profile(b, z)[0]
    wa = glyph_w(a, z)
    opens = [(wa - r) + l for r, l in zip(Ra, Lb)]
    optical = g - rnd(0.6 * sum(min(o, 1.5 * g) for o in opens) / len(opens))
    return max(optical, g - int(min(opens)))


def advances(text, z):
    adv = []
    for i, ch in enumerate(text):
        a = glyph_w(ch, z)
        if i + 1 < len(text):
            a += pair_gap(ch, text[i + 1], z)
        adv.append(a)
    return adv


def label_w(text, z):
    return sum(advances(text, z))


def optical_shift(text, z):
    """Open sides weigh less: nudge the label towards its open side (L, J, 7, 1...)."""
    L = profile(text[0], z)[0]
    R = profile(text[-1], z)[1]
    wl = glyph_w(text[-1], z)
    return (sum(wl - r for r in R) / len(R) - sum(L) / len(L)) * 0.25


def label(text, z, x, y, col):
    out = []
    for ch, a in zip(text, advances(text, z)):
        out.append(glyph(ch, z, x, y, col))
        x += a
    return "".join(out)


# ---------------------------------------------------------------- bodies
def body_path(W, H, S, tl=0, tr=0, br=0, bl=0):
    """Centre line of the frame: the stroke's outer edge is the W x H pixel box."""
    h = S / 2
    x0, y0, x1, y1 = h, h, W - h, H - h
    r = [max(0, v - h) for v in (tl, tr, br, bl)]
    d = "M%s %s" % (f(x0 + r[0]), f(y0))
    d += "L%s %s" % (f(x1 - r[1]), f(y0))
    if r[1]: d += "A%s %s 0 0 1 %s %s" % (f(r[1]), f(r[1]), f(x1), f(y0 + r[1]))
    d += "L%s %s" % (f(x1), f(y1 - r[2]))
    if r[2]: d += "A%s %s 0 0 1 %s %s" % (f(r[2]), f(r[2]), f(x1 - r[2]), f(y1))
    d += "L%s %s" % (f(x0 + r[3]), f(y1))
    if r[3]: d += "A%s %s 0 0 1 %s %s" % (f(r[3]), f(r[3]), f(x0), f(y1 - r[3]))
    d += "L%s %s" % (f(x0), f(y0 + r[0]))
    if r[0]: d += "A%s %s 0 0 1 %s %s" % (f(r[0]), f(r[0]), f(x0 + r[0]), f(y0))
    return d + "Z"


KEY_T = 0.076                                       # today's key outline: 1.6 of a face button's 21 units
KEY_R = 0.17                                        # its corner radius: 3.6 of 21
KEY_FILL = 'fill="#000000" fill-opacity="0.45"'     # its shade inside


def key_box(x, y, w, h, H, fill=KEY_FILL, col=None, rk=None, T=None):
    """A key as the port drew keys before (2026-12-17: the earlier keys and labels with today's outline): a
    rounded outline in today's blue round a light shade, its outer edge on the box (x, y, w, h); H the icon's height
    (the radius follows it), T the outline (key_t)."""
    T = T if T is not None else max(1.25, H * KEY_T)
    r = max(T, (rk if rk is not None else H) * KEY_R)
    return '<rect x="%s" y="%s" width="%s" height="%s" rx="%s" %s stroke="%s" stroke-width="%s"/>' % (
        f(x + T / 2), f(y + T / 2), f(w - T), f(h - T), f(r - T / 2), fill, col or CLASSIC_BLUE, f(T))


def body(W, H, z, shape, frame=FRAME, lite=False):
    if shape == "key":
        return key_box(0, 0, W, H, H, T=key_t(H, z))
    S, rb = z["S"], z["rb"]
    rr = {"key": (0, 0, 0, 0), "round": (H / 2,) * 4, "bumpL": (rb, 0, 0, 0), "bumpR": (0, rb, 0, 0),
          "trig": (rb, rb, 0, 0)}[shape]
    return '<path d="%s" fill="url(#%s)" stroke="%s" stroke-width="%d"/>' % (
        body_path(W, H, S, *rr), "gl" if lite else "gn", frame, S)


def rect(x, y, w, h, col):
    return '<rect x="%s" y="%s" width="%s" height="%s" fill="%s"/>' % (f(x), f(y), f(w), f(h), col)


def width_for(content, H, z, round_ends=False):
    """THE width rule: the content keeps the same (H - c) / 2 margin on every side."""
    W = content + (H - z["c"]) + (4 * z["S"] if round_ends else 0)
    return max(H, W)


# The keys' weight (2026-12-19, superseding 2026-12-17's thin pick): "set" -- every key's outline and its
# letters as heavy as the START pill's and the R1 button's (the set's S and Sh at that height); "thin" -- 2026-12-17's
# thin outline (0.076 H) with letters at its weight, "mid" -- those letters half way to S (review alternatives)
KEY_WEIGHT = os.environ.get("KEY_WEIGHT", "set")


def key_t(H, z):
    """A key's outline: the set's frame stroke (KEY_WEIGHT=set), else today's thin one."""
    return z["S"] if KEY_WEIGHT == "set" else max(1.25, H * KEY_T)


def key_z(H, z):
    """The keys' letters: the set's letterforms at its weights (KEY_WEIGHT=set: as START's and R1's); thin: the
    outline's weight; mid: half way to the set's S."""
    if KEY_WEIGHT == "set":
        return z
    T = max(1.25, H * KEY_T)
    t = T if KEY_WEIGHT == "thin" else (T + z["S"]) / 2
    return dict(z, S=t, Sh=t)


def text_icon(text, H, z, shape, col=WHITE, frame=FRAME, lite=False):
    if shape == "key":
        z = key_z(H, z)
    lw = label_w(text, z)
    W = int(round(width_for(lw, H, z, round_ends=(shape == "round" and len(text) > 1))))   # (a thin key's: whole px)
    x = rnd((W - lw) / 2 + optical_shift(text, z))
    return W, body(W, H, z, shape, frame, lite) + label(text, z, x, (H - z["c"]) // 2, col)


# The sticks at the two small heights (2026-12-18: R3 on the PC SETTINGS footer at 640 x 448 hard to read):
# a two-letter label larger, with heavier stems (the bars as they were), and the inverted fill flatter and lighter, so
# the dark letters keep their contrast at 12-21 px on screen. 28 px and up as approved.
SMALL_STICK = {16: dict(S=2, Sh=1.5, g=1, c=8, w=5), 21: dict(S=2.5, Sh=2, g=1, c=10, w=7)}
STICK_FILL_B = {16: "#d3e4f2", 21: "#c4dbee"}       # the fill's bottom (LITE_T at the top), for those heights


def stick_icon(text, H, z):
    """Every stick is a circle the size of a face button, inverted body; two letters use the small set."""
    zs = dict(z, **SMALL[H]) if len(text) > 1 else z
    if len(text) > 1 and H in SMALL_STICK:
        zs = dict(zs, **SMALL_STICK[H])
    lw = label_w(text, zs)
    x = rnd((H - lw) / 2 + optical_shift(text, zs))
    b = body(H, H, z, "round", lite=True)
    if H in STICK_FILL_B:
        b = ('<defs><linearGradient id="gs" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="0" y2="%d"><stop offset="0" '
             'stop-color="%s"/><stop offset="1" stop-color="%s"/></linearGradient></defs>' % (H, LITE_T, STICK_FILL_B[H])
             + b.replace("url(#gl)", "url(#gs)"))
    return H, b + label(text, zs, x, (H - zs["c"]) // 2, DARK)


# photosticks (2026-12-22): a stick to MOVE (photo mode's MOVE / LOOK), told apart from the stick's click (L3 / LS): the
# stick's own icon -- the same circle and letters, so LS reads as the plain LS beside it -- with four arrow heads just
# outside it. The icon is taller and wider than H (move_h); the programs ask for it kStickMoveScale times the row's
# height (photohud.cpp), centred on the row, the arrows in the gap between rows. (Chosen as version "A", over a smaller
# circle whose two letters crowded its ring.)
def move_arrow(H):
    """The arrow heads' height and their gap to the ring at design height H."""
    return max(2, rnd(0.15 * H)), max(1, rnd(0.04 * H))


def move_h(name, H):
    """An icon's height at design height H: the stick-to-move icons are taller (the arrows outside the stick)."""
    if not name.endswith("_move"):
        return H
    a, g = move_arrow(H)
    return H + 2 * (a + g)


def stick_move_icon(text, H, z):
    """The plain stick icon (stick_icon) inside four arrow heads (up, down, left, right): you move this stick."""
    a, g = move_arrow(H)
    m = a + g
    W = Ht = H + 2 * m
    _, inner = stick_icon(text, H, z)
    s = '<g transform="translate(%d %d)">%s</g>' % (m, m, inner.replace('id="gs"', 'id="gs%d"' % H).replace("url(#gs)", "url(#gs%d)" % H))
    half = 1.1 * a
    s += tri(W / 2, a / 2, half, a, "up", WHITE) + tri(W / 2, Ht - a / 2, half, a, "down", WHITE)
    s += tri(a / 2, Ht / 2, half, a, "left", WHITE) + tri(W - a / 2, Ht / 2, half, a, "right", WHITE)
    return W, s


def xbox_icon(ch, H, z):
    return H, body(H, H, z, "round") + xglyph(ch, H, z, XB[ch])


# ---------------------------------------------------------------- symbols
def ps_symbol(kind, H, z):
    S, c, sq = z["S"], z["c"], z["sq"]
    col = PS[kind]
    m = H / 2
    R, S = S, SP[H]               # R: ring weight, S: the symbol's own fine stroke
    if kind == "cross":
        a = (c / 2 + S / 4) / math.sqrt(2)
        s = '<path d="M%s %sL%s %sM%s %sL%s %s" fill="none" stroke="%s" stroke-width="%s"/>' % (
            f(m - a), f(m - a), f(m + a), f(m + a), f(m + a), f(m - a), f(m - a), f(m + a), col, f(S))
    elif kind == "circle":
        s = '<circle cx="%s" cy="%s" r="%s" fill="none" stroke="%s" stroke-width="%s"/>' % (
            f(m), f(m), f(c / 2 - S / 2), col, f(S))
    elif kind == "square":
        o = (H - sq) // 2
        s = '<rect x="%s" y="%s" width="%s" height="%s" fill="none" stroke="%s" stroke-width="%s"/>' % (
            f(o + S / 2), f(o + S / 2), f(sq - S), f(sq - S), col, f(S))
    else:
        tb = TB[H]
        h = rnd(tb * 0.87)
        top = rnd(m + h / 3) - h                     # centroid on the centre, base on a pixel row
        x0 = (H - tb) / 2
        c = tb
        # outer triangle (x0,top+h) (x0+c,top+h) (m,top); the stroke centre line is inset S/2
        ha = math.atan2(c / 2, h)                    # half apex angle
        dy_apex = (S / 2) / math.sin(ha)
        dx_base = (S / 2) / math.tan((math.pi / 2 - ha) / 2)
        s = '<path d="M%s %sL%s %sL%s %sZ" fill="none" stroke="%s" stroke-width="%s" stroke-miterlimit="10"/>' % (
            f(m), f(top + dy_apex), f(x0 + c - dx_base), f(top + h - S / 2), f(x0 + dx_base), f(top + h - S / 2),
            col, f(S))
    return H, body(H, H, z, "round") + s


# ---------------------------------------------------------------- the PlayStation classics
# (2026-12-17): the PlayStation's face buttons and the d-pad stay as the game's prompt bars show them today,
# redrawn as clean vectors at every size (no restyle): a thin ring with nothing inside it, a thin symbol in its colour;
# the d-pad four separate arm outlines round an empty middle. Measured on today's 1080p bars (the ring 47 px across):
# ring 3 px, symbols 2.5 px, the symbols' sizes against the ring below. The ring and the d-pad take the menu's text
# colour in the game (the game draws them white and tints them): ps_ring and dpad_arm are white for that; the whole
# icons (ps_cross ..., dpad ...) carry today's blue for the port's own screens.
CLASSIC_BLUE = "#5796bd"                            # the bars' text blue: today's ring and d-pad
# the face buttons' weight (2026-12-19: the rings and symbols read thin beside the START pill): the ring's
# stroke from today's (H x 0.066) toward the spec's frame stroke S -- the START pill's outline at that size -- by
# FACE_TO_FRAME (0 today's, 1 the pill's); the symbol's fine stroke by the same ratio. GLYPH_FACE_TO_FRAME (the
# generator only) tries another for the pick
FACE_TO_FRAME = float(os.environ.get("GLYPH_FACE_TO_FRAME", "0.5"))   # (2026-12-19: halfway -- "middle")


def face_weights(H):
    """(ring, symbol) strokes at height H: today's, moved toward the spec's frame stroke (the ladder's larger heights
    come from the 46 px drawing)"""
    R0, T0 = max(1.25, H * 0.066), max(1.1, H * 0.055)
    S = SIZES[H]["S"] if H in SIZES else H * SIZES[46]["S"] / 46.0
    R = R0 + (max(R0, S) - R0) * FACE_TO_FRAME
    return R, T0 * R / R0
CLASSIC = dict(cross="#a9b4f0", circle="#f17384", square="#f7a2f8", triangle="#5fb2b6")


def classic_ring(H, col):
    R = face_weights(H)[0]
    return '<circle cx="%s" cy="%s" r="%s" fill="none" stroke="%s" stroke-width="%s"/>' % (f(H / 2), f(H / 2), f(H / 2 - R / 2), col, f(R))


def classic_symbol(kind, H):
    T, m, col = face_weights(H)[1], H / 2, CLASSIC[kind]
    D = H                                           # the ring's outer diameter
    if kind == "cross":
        a = D * 0.24 - T / 2                        # the arms' ends 0.48 of the ring apart (with their round caps)
        return '<path d="M%s %sL%s %sM%s %sL%s %s" fill="none" stroke="%s" stroke-width="%s" stroke-linecap="round"/>' % (
            f(m - a), f(m - a), f(m + a), f(m + a), f(m + a), f(m - a), f(m - a), f(m + a), col, f(T))
    if kind == "circle":
        return '<circle cx="%s" cy="%s" r="%s" fill="none" stroke="%s" stroke-width="%s"/>' % (f(m), f(m), f(D * 0.25 - T / 2), col, f(T))
    if kind == "square":
        q = D * 0.5
        return '<rect x="%s" y="%s" width="%s" height="%s" fill="none" stroke="%s" stroke-width="%s"/>' % (
            f(m - q / 2 + T / 2), f(m - q / 2 + T / 2), f(q - T), f(q - T), col, f(T))
    w, h = D * 0.6, D * 0.5                         # the triangle: base and height (outer), centroid on the centre
    top = m - h * 2 / 3
    return '<path d="M%s %sL%s %sL%s %sZ" fill="none" stroke="%s" stroke-width="%s" stroke-linejoin="round"/>' % (
        f(m), f(top + T * 0.9), f(m + w / 2 - T * 0.8), f(top + h - T / 2), f(m - w / 2 + T * 0.8), f(top + h - T / 2), col, f(T))


def classic_face(kind, H, z):
    return H, classic_ring(H, CLASSIC_BLUE) + classic_symbol(kind, H)


def classic_face_symbol(kind, H, z):
    return H, classic_symbol(kind, H)


def classic_face_ring(H, z):
    return H, classic_ring(H, WHITE)


ARM_W = 0.875                                       # an arm's cell: 13.07 x 14.93 2D units on screen (the game's quads)


def arm_outline(L, cw, T):
    """One d-pad arm in its own frame: across x in [-cw/2, cw/2], along y from the pad's middle (0) out to L. The arm
    is 0.86 of its cell wide, its outer end's corners rounded, its inner end a 90 degree point short of the middle."""
    aw = cw * 0.86
    p = L * 0.04                                    # the point, back from the middle (the gaps between arms)
    sh = p + aw / 2                                 # where the sides begin
    r = L * 0.22
    h = T / 2
    pts = [(-aw / 2 + h, L - h, 1), (-aw / 2 + h, sh, 0), (0, p + h * 1.414, 0), (aw / 2 - h, sh, 0), (aw / 2 - h, L - h, 1)]
    return pts, r


def classic_arm(H, z):
    """dpad_arm: one arm, white (the game tints it), its inner end at the top (as the game's piece: v 0 the middle)."""
    L, cw = H, round(H * ARM_W)
    T = max(1.1, H * 0.09)
    pts, r = arm_outline(L, cw, T)
    pts = [(cw / 2 + x, y, fl) for x, y, fl in pts]
    return cw, '<path d="%s" fill="none" stroke="%s" stroke-width="%s" stroke-linejoin="round"/>' % (rounded_path(pts, True, r), WHITE, f(T))


def dpad(H, z, hi=None):
    """The whole pad (the port's own screens): four arms round the middle, today's blue; a lit arm filled."""
    L, cw = H / 2, H / 2 * ARM_W
    T = max(1.1, L * 0.09)
    pts, r = arm_outline(L, cw, T)
    c = H / 2
    turn = dict(up=lambda x, y: (c + x, c - y), down=lambda x, y: (c - x, c + y), left=lambda x, y: (c - y, c - x),
                right=lambda x, y: (c + y, c + x))
    s = ""
    for k, t in turn.items():
        q = [(*t(x, y), fl) for x, y, fl in pts]
        d = rounded_path(q, True, r)
        s += '<path d="%s" fill="%s" stroke="%s" stroke-width="%s" stroke-linejoin="round"/>' % (
            d, "url(#gl)" if k == hi else "none", CLASSIC_BLUE, f(T))
    return H, s


def tri(cx, cy, half, hgt, direction, col):
    """Solid arrow head centred on (cx, cy)."""
    if direction in ("up", "down"):
        sg = -1 if direction == "up" else 1
        p = [(cx, cy + sg * hgt / 2), (cx - half, cy - sg * hgt / 2), (cx + half, cy - sg * hgt / 2)]
    else:
        sg = -1 if direction == "left" else 1
        p = [(cx + sg * hgt / 2, cy), (cx - sg * hgt / 2, cy - half), (cx - sg * hgt / 2, cy + half)]
    return '<path d="M%s Z" fill="%s"/>' % ("L".join("%s %s" % (f(x), f(y)) for x, y in p), col)


# The arrow-key cluster (2026-12-20): drawn ARROW_SCALE times the icons' height (its own design height,
# cluster_h: the programs ask for that height, prompts.h kArrowClusterScale) with the outline of the keys at H (not
# scaled up: as thick as the other keys), the gap between its keys ARROW_GAP of a key
ARROW_SCALE = float(os.environ.get("ARROW_SCALE", "1.6"))   # (2026-12-20: C)
ARROW_GAP = float(os.environ.get("ARROW_GAP", "0.06"))


def cluster_h(H):
    return int(math.floor(H * ARROW_SCALE + 0.5))


def arrows(H, z, hi=None):
    """The arrow keys as the port drew them before (2026-12-17): four separate keys, Up above Down and
    Left / Down / Right in one row -- two keys and a gap fill the cluster's height (cluster_h), the gaps ARROW_GAP of a
    key, with the keys' outline at H (key_t); the lit key inverted."""
    Hc = cluster_h(H)
    k = Hc / (2 + ARROW_GAP)                        # a key; the gap ARROW_GAP of it
    g = ARROW_GAP * k
    W = round(3 * k + 2 * g)
    x0 = (W - (3 * k + 2 * g)) / 2
    T = key_t(H, z)
    if KEY_WEIGHT == "set" and k < 9:
        T = 1.5                                     # (a key under 9 px: the set's 2 px left its arrow no room)
    cells = dict(up=(x0 + k + g, 0), left=(x0, k + g), down=(x0 + k + g, k + g), right=(x0 + 2 * (k + g), k + g))
    inner = k - 2 * T
    s = ""
    for key, (x, y) in cells.items():
        s += key_box(x, y, k, k, H, 'fill="url(#gl)"' if key == hi else KEY_FILL, rk=k * 1.6, T=T)
        s += tri(x + k / 2, y + k / 2, inner * 0.4, inner * 0.52, key, DARK if key == hi else WHITE)
    return W, s


def mouse(H, z, hi):
    """The wheel is part of the split line between the buttons: the line widens into a small pill."""
    S, W = z["S"], z["wm"]
    r = rnd(W * 0.45)
    yd = rnd(H * 0.5)                               # buttons above, palm below
    cid = "m%d" % H
    bp = body_path(W, H, S, r, r, r, r)
    s = '<defs><clipPath id="%s"><path d="%s"/></clipPath></defs>' % (cid, bp)
    s += '<path d="%s" fill="url(#gn)" stroke="%s" stroke-width="%d"/>' % (bp, FRAME, S)
    if hi in ("left", "right"):
        x = 0 if hi == "left" else W / 2
        s += '<g clip-path="url(#%s)">%s</g>' % (cid, rect(x, 0, W / 2, yd, "url(#gl)"))
        s += '<path d="%s" fill="none" stroke="%s" stroke-width="%d"/>' % (bp, FRAME, S)
    s += rect(S, yd, W - 2 * S, S, FRAME) + rect(W / 2 - S / 2, S, S, yd - S, FRAME)
    e = 1 if S < 5 else 2                           # how far the wheel swells each side of the line
    gv = max(1, S // 2)
    ww, wh = S + 2 * e, yd - S - 2 * gv
    s += '<rect x="%s" y="%s" width="%s" height="%s" rx="%s" fill="%s"/>' % (
        f(W / 2 - ww / 2), f(S + gv), f(ww), f(wh), f(min(ww, wh) * 0.4), "url(#gl)" if hi == "wheel" else FRAME)
    return W, s


def sym_icon(kind, H, z):
    """Neutral round button with a solid white symbol in the cap-height box."""
    S, c = z["S"], z["c"]
    s = body(H, H, z, "round")
    if kind == "menu":
        cm = c if (c - 3 * S) % 2 == 0 else c - 1
        g = (cm - 3 * S) // 2
        x, y = (H - c) // 2, (H - cm) // 2
        for i in range(3):
            s += rect(x, y + i * (S + g), c, S, WHITE)
    elif kind in ("plus", "minus"):
        p = c if (c - S) % 2 == 0 else c - 1
        o = (H - p) // 2
        b = o + (p - S) // 2
        s += rect(o, b, p, S, WHITE)
        if kind == "plus":
            s += rect(b, o, S, p, WHITE)
    elif kind == "view":
        fr = rnd(c * 0.62)
        g = max(1, S // 2)
        x, y = (H - c) // 2, (H - c) // 2
        s += rect(x + c - fr, y, fr, fr, WHITE) + rect(x + c - fr + S, y + S, fr - 2 * S, fr - 2 * S, NAVY_T)
        s += rect(x - g, y + c - fr - g, fr + 2 * g, fr + 2 * g, "#111a30")
        s += rect(x, y + c - fr, fr, fr, WHITE)
    return H, s


def backspace(H, z):
    z = key_z(H, z)
    S, c = z["S"], z["c"]
    hh = c - (c - S) % 2                            # head height, same parity as the shaft
    hw = rnd(hh * 0.6)
    L = rnd(c * 1.7)
    W = int(round(width_for(L, H, z)))
    x = (W - L) // 2
    y = (H - S) // 2
    s = body(W, H, z, "key") + rect(x + hw - 1, y, L - hw + 1, S, WHITE)
    s += tri(x + hw / 2, y + S / 2, hh / 2, hw, "left", WHITE)
    return W, s


def arrow_key(H, z, d):
    """One arrow key alone: a key body with the cluster's solid arrow head, scaled to the key."""
    S = z["S"]
    q = H - 2 * S
    hgt = math.ceil(q / 2)
    return H, body(H, H, z, "key") + tri(H / 2, H / 2, q / 2 - (0 if q < 8 else S / 2), hgt, d, WHITE)


# ---------------------------------------------------------------- the set
def catalogue():
    C = []      # (group, name, builder(H, z) -> (W, svg))
    add = lambda g, n, fn: C.append((g, n, fn))
    for k in ("cross", "circle", "square", "triangle"):
        add("ps", "ps_" + k, lambda H, z, k=k: classic_face(k, H, z))
        add("ps", "ps_" + k + "_sym", lambda H, z, k=k: classic_face_symbol(k, H, z))
    for n, t, sh in (("l1", "L1", "bumpL"), ("r1", "R1", "bumpR"), ("l2", "L2", "trig"), ("r2", "R2", "trig")):
        add("ps", "ps_" + n, lambda H, z, t=t, sh=sh: text_icon(t, H, z, sh))
    for t in ("L3", "R3"):
        add("ps", "ps_" + t.lower(), lambda H, z, t=t: stick_icon(t, H, z))
    for t in ("START", "SELECT"):
        add("ps", "ps_" + t.lower(), lambda H, z, t=t: text_icon(t, H, z, "round"))
    for t in ("L", "R"):   # photosticks: the stick itself is L / R on a PlayStation pad (L3 / R3 its click)
        add("ps", "ps_" + t.lower() + "_move", lambda H, z, t=t: stick_move_icon(t, H, z))
    for k in "ABXY":
        add("xbox", "xb_" + k.lower(), lambda H, z, k=k: xbox_icon(k, H, z))
    for t, sh in (("LB", "bumpL"), ("RB", "bumpR"), ("LT", "trig"), ("RT", "trig")):
        add("xbox", "xb_" + t.lower(), lambda H, z, t=t, sh=sh: text_icon(t, H, z, sh))
    for t in ("LS", "RS"):
        add("xbox", "xb_" + t.lower(), lambda H, z, t=t: stick_icon(t, H, z))
    for t in ("LS", "RS"):
        add("xbox", "xb_" + t.lower() + "_move", lambda H, z, t=t: stick_move_icon(t, H, z))
    for k in ("view", "menu"):
        add("xbox", "xb_" + k, lambda H, z, k=k: sym_icon(k, H, z))
    for k in "ABXY":
        add("switch", "sw_" + k.lower(), lambda H, z, k=k: text_icon(k, H, z, "round"))
    for t, sh in (("L", "bumpL"), ("R", "bumpR"), ("ZL", "trig"), ("ZR", "trig")):
        add("switch", "sw_" + t.lower(), lambda H, z, t=t, sh=sh: text_icon(t, H, z, sh))
    for k in ("plus", "minus"):
        add("switch", "sw_" + k, lambda H, z, k=k: sym_icon(k, H, z))
    for t in ("L", "R"):
        add("switch", "sw_stick_" + t.lower(), lambda H, z, t=t: stick_icon(t, H, z))
        add("switch", "sw_stick_" + t.lower() + "_move", lambda H, z, t=t: stick_move_icon(t, H, z))
    for hi in (None, "up", "down", "left", "right"):
        add("dpad", "dpad" + ("_" + hi if hi else ""), lambda H, z, hi=hi: dpad(H, z, hi))
    add("ps", "ps_ring", classic_face_ring)
    add("dpad", "dpad_arm", classic_arm)
    for ch in "ABCDEFGHIJKLMNOPQRSTUVWXYZ":
        add("letters", "key_" + ch.lower(), lambda H, z, ch=ch: text_icon(ch, H, z, "key"))
    for ch in "0123456789":
        add("digits", "key_" + ch, lambda H, z, ch=ch: text_icon(ch, H, z, "key"))
    for n, t in (("esc", "ESC"), ("enter", "ENTER"), ("tab", "TAB"), ("space", "SPACE"), ("shift", "SHIFT"),
                 ("ctrl", "CTRL"), ("alt", "ALT"), ("pgup", "PGUP"), ("pgdn", "PGDN")):
        add("named", "key_" + n, lambda H, z, t=t: text_icon(t, H, z, "key"))
    add("named", "key_backspace", backspace)
    # integration (2026-12-17): the other named keys the prompts can show, from the same letterforms and rules
    for n in range(1, 13):
        add("named", "key_f%d" % n, lambda H, z, n=n: text_icon("F%d" % n, H, z, "key"))
    for n, t in (("home", "HOME"), ("end", "END"), ("ins", "INS"), ("del", "DEL"), ("caps", "CAPS")):
        add("named", "key_" + n, lambda H, z, t=t: text_icon(t, H, z, "key"))
    for d in ("up", "down", "left", "right"):
        add("named", "key_" + d, lambda H, z, d=d: arrow_key(H, z, d))
    for t in ("OPTIONS", "CREATE"):
        add("ps", "ps_" + t.lower(), lambda H, z, t=t: text_icon(t, H, z, "round"))
    for hi in (None, "up", "down", "left", "right"):
        add("arrows", "key_arrows" + ("_" + hi if hi else ""), lambda H, z, hi=hi: arrows(H, z, hi))
    for hi in ("left", "right", "wheel"):
        add("arrows", "mouse_" + hi, lambda H, z, hi=hi: mouse(H, z, hi))
    return C


def svg_doc(W, H, inner):
    defs = ('<defs><linearGradient id="gn" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="0" y2="%d">'
            '<stop offset="0" stop-color="%s"/><stop offset="1" stop-color="%s"/></linearGradient>'
            '<linearGradient id="gl" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="0" y2="%d">'
            '<stop offset="0" stop-color="%s"/><stop offset="1" stop-color="%s"/></linearGradient></defs>'
            % (H, NAVY_T, NAVY_B, H, LITE_T, LITE_B))
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d">%s%s</svg>\n'
            % (W, H, W, H, defs, inner))


def raster(svg, png, height=0):
    size = ["-height", str(height)] if height else []
    subprocess.run(["ffmpeg", "-v", "error", "-y"] + size + ["-i", svg, "-pix_fmt", "rgba", "-frames:v", "1", png], check=True)


def b64(path):
    with open(path, "rb") as fh:
        return base64.b64encode(fh.read()).decode()


def img(path, x, y, w, h):
    return '<image x="%d" y="%d" width="%d" height="%d" href="data:image/png;base64,%s"/>' % (x, y, w, h, b64(path))


def main():
    cat = catalogue()
    dims = {}
    jobs = []
    for H, z in SIZES.items():
        os.makedirs("%s/svg/%d" % (OUT, H), exist_ok=True)
        os.makedirs("%s/png/%d" % (OUT, H), exist_ok=True)
        for grp, name, fn in cat:
            W, inner = fn(H, z)
            assert W == int(W), (name, H, W)
            dims[(H, name)] = int(W)
            sp = "%s/svg/%d/%s.svg" % (OUT, H, name)
            with open(sp, "w") as fh:   # (the arrow-key cluster: its own height, cluster_h)
                fh.write(svg_doc(int(W), cluster_h(H) if name.startswith("key_arrows") else move_h(name, H), inner))
            jobs.append((sp, "%s/png/%d/%s.png" % (OUT, H, name)))
    for L in LADDER:
        os.makedirs("%s/png/%d" % (OUT, L), exist_ok=True)
        for grp, name, fn in cat:
            jobs.append(("%s/svg/46/%s.svg" % (OUT, name), "%s/png/%d/%s.png" % (OUT, L, name), cluster_h(L) if name.startswith("key_arrows") else move_h(name, L)))
    with ThreadPoolExecutor(4) as ex:
        list(ex.map(lambda j: raster(*j), jobs))
    if os.environ.get("SHEETS") != "1":
        print("icons:", len(cat), "x", len(SIZES) + len(LADDER), "sizes")
        return 0

    # consistency sheets: the real PNGs, placed on whole pixels, per size and background
    os.makedirs(OUT + "/sheets", exist_ok=True)
    groups = ["ps", "xbox", "switch", "dpad", "letters", "digits", "named", "arrows"]
    for H in SIZES:
        gap, maxw = max(6, H // 3), 40 * H
        rows, x, y = [], gap, gap
        for g in groups:
            for grp, name, _ in cat:
                if grp != g:
                    continue
                W = dims[(H, name)]
                if x + W + gap > maxw:
                    x, y = gap, y + H + gap
                rows.append((name, x, y, W))
                x += W + gap
            x, y = gap, y + H + gap
        SW, SH = maxw, y
        for bgname, bg in (("navy", BG_BAR), ("grey", BG_GREY)):
            s = '<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d">' % (SW, SH)
            s += rect(0, 0, SW, SH, bg)
            for name, ix, iy, W in rows:
                s += img("%s/png/%d/%s.png" % (OUT, H, name), ix, iy, W, H)
            s += "</svg>"
            sp = "%s/sheets/sheet_%d_%s.svg" % (OUT, H, bgname)
            with open(sp, "w") as fh:
                fh.write(s)
            png = sp[:-4] + ".png"
            raster(sp, png)
            os.remove(sp)
            if H <= 21:                              # pixel-zoom copies for inspection
                subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", png, "-vf", "scale=iw*3:ih*3:flags=neighbor",
                                png[:-4] + "_x3.png"], check=True)

    # letter check: every letter and digit key, x4 nearest, for the join corners
    for H in (21, 28, 34):
        gap = 4
        names = [n for g, n, _ in cat if g in ("letters", "digits")]
        s = '<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d">' % (gap + 18 * (H + gap), gap + 2 * (H + gap))
        s += rect(0, 0, gap + 18 * (H + gap), gap + 2 * (H + gap), BG_BAR)
        for i, n in enumerate(names):
            s += img("%s/png/%d/%s.png" % (OUT, H, n), gap + (i % 18) * (H + gap), gap + (i // 18) * (H + gap), H, H)
        sp = "%s/sheets/letters_%d.svg" % (OUT, H)
        with open(sp, "w") as fh:
            fh.write(s + "</svg>")
        raster(sp, sp[:-4] + ".png")
        os.remove(sp)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", sp[:-4] + ".png", "-vf", "scale=iw*4:ih*4:flags=neighbor",
                        "%s/sheets/letters_%d_x4.png" % (OUT, H)], check=True)
        os.remove(sp[:-4] + ".png")

    # mouse check: the three mice at 21 / 28 / 34, x4 nearest
    ms = '<svg xmlns="http://www.w3.org/2000/svg" width="300" height="42">' + rect(0, 0, 300, 42, BG_BAR)
    x = 4
    for H in (21, 28, 34):
        for n in ("mouse_left", "mouse_right", "mouse_wheel"):
            ms += img("%s/png/%d/%s.png" % (OUT, H, n), x, 4, dims[(H, n)], H)
            x += dims[(H, n)] + 8
        x += 12
    sp = OUT + "/sheets/mice.svg"
    with open(sp, "w") as fh:
        fh.write(ms + "</svg>")
    raster(sp, sp[:-4] + ".png")
    os.remove(sp)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", sp[:-4] + ".png", "-vf", "scale=iw*4:ih*4:flags=neighbor",
                    OUT + "/sheets/mice_x4.png"], check=True)
    os.remove(sp[:-4] + ".png")

    # label check: every multi-letter label in one line, x4 nearest
    for H in (21, 28, 34):
        gap = 4
        names = [n for g, n, _ in cat if g in ("ps", "xbox", "switch", "named") and dims[(H, n)] > H]
        tw = gap + sum(dims[(H, n)] + gap for n in names)
        s = '<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d">' % (tw, H + 2 * gap)
        s += rect(0, 0, tw, H + 2 * gap, BG_BAR)
        x = gap
        for n in names:
            s += img("%s/png/%d/%s.png" % (OUT, H, n), x, gap, dims[(H, n)], H)
            x += dims[(H, n)] + gap
        sp = "%s/sheets/labels_%d.svg" % (OUT, H)
        with open(sp, "w") as fh:
            fh.write(s + "</svg>")
        raster(sp, sp[:-4] + ".png")
        os.remove(sp)
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", sp[:-4] + ".png", "-vf", "scale=iw*4:ih*4:flags=neighbor",
                        "%s/sheets/labels_%d_x4.png" % (OUT, H)], check=True)
        os.remove(sp[:-4] + ".png")

    # 1080p prompt bars: icons at 34 px, words in an installed condensed bold italic as a stand-in
    H = 34
    bars = [[("ps_cross", "SELECT"), ("ps_triangle", "BACK"), ("ps_square", "OPTIONS"), ("ps_l1", "PREV"),
             ("ps_r1", "NEXT"), ("dpad_left", "CHANGE")],
            [("xb_a", "SELECT"), ("xb_b", "BACK"), ("xb_x", "OPTIONS"), ("xb_lb", "PREV"), ("xb_rb", "NEXT"),
             ("xb_ls", "LOOK")],
            [("key_enter", "SELECT"), ("key_esc", "BACK"), ("key_o", "OPTIONS"), ("key_q", "PREV"), ("key_e", "NEXT"),
             ("key_arrows_left", "CHANGE"), ("mouse_left", "CLICK")]]
    BH, SW = 64, 1920
    s = '<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d">' % (SW, BH * 3 + 40)
    s += rect(0, 0, SW, BH * 3 + 40, "#2a3038")
    font = ('font-family="Ubuntu Sans" font-stretch="condensed" font-weight="800" font-style="italic" '
            'font-size="27" letter-spacing="0.5"')
    for bi, bar in enumerate(bars):
        by = bi * (BH + 20)
        s += rect(0, by, SW, BH, BG_BAR) + rect(0, by, SW, 2, "#5894bc")
        items, tw = [], 0
        for name, word in bar:
            W = dims[(H, name)]
            est = int(len(word) * 13.2)
            items.append((name, word, W, est))
            tw += W + 12 + est + 44
        x = SW - 96 - tw + 44
        iy = by + (BH - H) // 2 + 1
        for name, word, W, est in items:
            s += img("%s/png/%d/%s.png" % (OUT, H, name), x, iy, W, H)
            tx, ty = x + W + 12, iy + H - 8
            s += '<text x="%d" y="%d" %s fill="#000000" fill-opacity="0.85">%s</text>' % (tx + 2, ty + 2, font, word)
            s += '<text x="%d" y="%d" %s fill="#f2f6fa">%s</text>' % (tx, ty, font, word)
            x += W + 12 + est + 44
    s += "</svg>"
    sp = OUT + "/sheets/mock_bars_1080p.svg"
    with open(sp, "w") as fh:
        fh.write(s)
    raster(sp, sp[:-4] + ".png")
    os.remove(sp)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", sp[:-4] + ".png", "-vf",
                    "crop=960:%d:960:0,scale=iw*2:ih*2:flags=neighbor" % (BH * 3 + 40),
                    OUT + "/sheets/mock_bars_1080p_right_x2.png"], check=True)
    print("icons:", len(cat), "x", len(SIZES), "sizes")


if __name__ == "__main__":
    sys.exit(main())
