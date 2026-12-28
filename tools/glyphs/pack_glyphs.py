#!/usr/bin/env python3
"""Pack the button icons (assets/glyphs/burnout/png/<H>/<name>.png, made by gen_glyphs.py) into one small file the
programs embed (src/b3replay/glyphset.cpp #embeds it): assets/glyphs/burnout/glyphs.b3gl.

Usage: python3 -I tools/glyphs/pack_glyphs.py [icon dir]     (needs ffmpeg to read the PNGs)

The header holds the pack LZ4-block compressed (the format of github.com/lz4/lz4's doc/lz4_Block_format.md: written
here, read by glyphset.cpp's own few lines), in base64 string literals, and its size before compression.

The pack (little endian): "B3GL", u32 version (1), u32 count; then per icon: u8 name length, the name, u16 height,
u16 width, and per row: u16 run count, then per run u16 length and the run's RGBA (straight alpha). The icons are flat
colours with vertical gradients, so a row is a few runs.
"""
import base64, os, struct, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

ROOT = (os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else
        os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "glyphs", "burnout"))


def read(path):
    w, h = struct.unpack(">II", open(path, "rb").read(24)[16:24])
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-f", "rawvideo", "-pix_fmt", "rgba", "-"],
                         check=True, capture_output=True).stdout
    assert len(raw) == w * h * 4, path
    return w, h, raw


def runs(raw, w, y):
    row = raw[y * w * 4:(y + 1) * w * 4]
    out, x = [], 0
    while x < w:
        px = row[x * 4:x * 4 + 4]
        if px[3] == 0:
            px = b"\0\0\0\0"
        n = 1
        while x + n < w:
            q = row[(x + n) * 4:(x + n) * 4 + 4]
            if q[3] == 0:
                q = b"\0\0\0\0"
            if q != px or n == 65535:
                break
            n += 1
        out.append((n, px))
        x += n
    return out


def lz4_block(data):
    """Greedy LZ4 block: a match of 4+ bytes within 65535 back, found through a hash of its first 4 bytes."""
    out = bytearray()
    n, i, lit, table = len(data), 0, 0, {}

    def emit(lit_from, lit_to, off, mlen):
        ll = lit_to - lit_from
        ml = mlen - 4 if off else 0
        out.append((min(ll, 15) << 4) | (min(ml, 15) if off else 0))
        if ll >= 15:
            r = ll - 15
            while r >= 255:
                out.append(255); r -= 255
            out.append(r)
        out.extend(data[lit_from:lit_to])
        if off:
            out.extend(struct.pack("<H", off))
            if ml >= 15:
                r = ml - 15
                while r >= 255:
                    out.append(255); r -= 255
                out.append(r)

    end = n - 12            # the format's last 12 bytes are literals (the last match starts 12+ before the end)
    while i < end:
        key = data[i:i + 4]
        cand = table.get(key)
        table[key] = i
        if cand is not None and i - cand <= 65535:
            m = 4
            limit = n - 5 - i    # the last 5 bytes are literals
            while m < limit and data[cand + m] == data[i + m]:
                m += 1
            if m >= 4 and m <= limit:
                emit(lit, i, i - cand, m)
                for k in range(i + 1, min(i + m, end)):
                    table[data[k:k + 4]] = k
                i += m
                lit = i
                continue
        i += 1
    emit(lit, n, 0, 0)
    return bytes(out)


def lz4_unblock(src, size):
    out, i = bytearray(), 0
    while i < len(src):
        t = src[i]; i += 1
        ll = t >> 4
        if ll == 15:
            while True:
                b = src[i]; i += 1; ll += b
                if b != 255: break
        out += src[i:i + ll]; i += ll
        if i >= len(src): break
        off = src[i] | src[i + 1] << 8; i += 2
        ml = (t & 15)
        if ml == 15:
            while True:
                b = src[i]; i += 1; ml += b
                if b != 255: break
        ml += 4
        for _ in range(ml):
            out.append(out[-off])
    assert len(out) == size
    return bytes(out)


def main():
    items = []
    for hd in sorted(os.listdir(os.path.join(ROOT, "png")), key=int):
        for fn in sorted(os.listdir(os.path.join(ROOT, "png", hd))):
            if fn.endswith(".png"):
                items.append((fn[:-4], os.path.join(ROOT, "png", hd, fn)))
    with ThreadPoolExecutor(8) as ex:
        decoded = list(ex.map(lambda it: read(it[1]), items))
    blob = bytearray(b"B3GL" + struct.pack("<II", 1, len(items)))
    for (name, _), (w, h, raw) in zip(items, decoded):
        nb = name.encode()
        blob += struct.pack("<B", len(nb)) + nb + struct.pack("<HH", h, w)
        for y in range(h):
            r = runs(raw, w, y)
            blob += struct.pack("<H", len(r))
            for n, px in r:
                blob += struct.pack("<H", n) + px
    blob = bytes(blob)
    z = lz4_block(blob)
    assert lz4_unblock(z, len(blob)) == blob
    b64 = base64.b64encode(z).decode()
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "src", "b3replay", "glyphset_data.h")
    with open(out, "w") as fh:
        fh.write("// glyphset_data.h -- made by tools/glyphs/pack_glyphs.py from assets/glyphs/burnout/png (do not edit): the button\n"
                 "// icons' pack, LZ4-block compressed, in base64 (glyphset.cpp)\n"
                 "#ifndef B3REPLAY_GLYPHSET_DATA_H\n#define B3REPLAY_GLYPHSET_DATA_H\n\n"
                 "namespace b3replay::glyphset {\n\n"
                 "constexpr unsigned kPackSize = %du, kPackLz4Size = %du;\n"
                 "constexpr const char kPackB64[] =\n" % (len(blob), len(z)))
        for k in range(0, len(b64), 116):
            fh.write('    "%s"\n' % b64[k:k + 116])
        fh.write("    ;\n\n}  // namespace b3replay::glyphset\n\n#endif\n")
    print("packed %d icons, %d bytes, %d compressed -> %s" % (len(items), len(blob), len(z), out))


if __name__ == "__main__":
    sys.exit(main())
