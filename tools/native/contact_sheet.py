#!/usr/bin/env python3
"""contact_sheet.py -- a grid of PNG shots, each scaled down, for a reviewer to mark (nightout: night_round.sh's sheets).

  contact_sheet.py OUT.png COLS SCALE IMG ...      a missing IMG (or "-") leaves its cell dark
  contact_sheet.py --letterbox IMG                 exit 0 when IMG is the crash camera's letterboxed view (black bars)

Plain Python (zlib, struct): 8-bit RGB / RGBA PNGs, no interlace. Every cell takes the first image's size / SCALE.
"""
import struct
import sys
import zlib


def load(path):
    data = open(path, 'rb').read()
    i, idat, w, h, ct = 8, b'', 0, 0, 2
    while i < len(data):
        n = struct.unpack('>I', data[i:i + 4])[0]
        kind, chunk = data[i + 4:i + 8], data[i + 8:i + 8 + n]
        if kind == b'IHDR':
            w, h, _, ct = struct.unpack('>IIBB', chunk[:10])
        elif kind == b'IDAT':
            idat += chunk
        i += 12 + n
    raw = zlib.decompress(idat)
    bpp = 4 if ct == 6 else 3
    stride = w * bpp
    rows, prev, k = [], bytearray(stride), 0
    for _ in range(h):
        f = raw[k]
        line = bytearray(raw[k + 1:k + 1 + stride])
        k += 1 + stride
        if f == 1:
            for x in range(bpp, stride):
                line[x] = (line[x] + line[x - bpp]) & 255
        elif f == 2:
            for x in range(stride):
                line[x] = (line[x] + prev[x]) & 255
        elif f == 3:
            for x in range(stride):
                line[x] = (line[x] + (((line[x - bpp] if x >= bpp else 0) + prev[x]) >> 1)) & 255
        elif f == 4:
            for x in range(stride):
                a = line[x - bpp] if x >= bpp else 0
                b, c = prev[x], prev[x - bpp] if x >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(bytes(line))
        prev = line
    return w, h, bpp, rows


def letterboxed(path):
    """The crash camera's view: its top and bottom 5 % nearly black across the width"""
    w, h, bpp, rows = load(path)
    band = max(1, h // 20)
    def dark(ys):
        total = n = 0
        for y in ys:
            r = rows[y]
            for x in range(0, w * bpp, bpp * 8):
                total += r[x] + r[x + 1] + r[x + 2]
                n += 3
        return total / max(n, 1) < 10
    return dark(range(0, band)) and dark(range(h - band, h))


def shrink(path, scale):
    w, h, bpp, rows = load(path)
    tw, th = w // scale, h // scale
    out = []
    for y in range(th):
        line = bytearray(tw * 3)
        for x in range(tw):
            for c in range(3):
                s = 0
                for dy in range(scale):
                    r = rows[y * scale + dy]
                    for dx in range(scale):
                        s += r[(x * scale + dx) * bpp + c]
                line[3 * x + c] = s // (scale * scale)
        out.append(bytes(line))
    return tw, th, out


def main(argv):
    if len(argv) == 3 and argv[1] == '--letterbox':
        return 0 if letterboxed(argv[2]) else 1
    out, cols, scale, files = argv[1], int(argv[2]), int(argv[3]), argv[4:]
    tiles = [None if f in ('-', '') else shrink(f, scale) for f in files]
    first = next((t for t in tiles if t), None)
    if not first:
        print('contact_sheet: no images')
        return 1
    tw, th = first[0], first[1]
    gap = 6
    nrows = (len(tiles) + cols - 1) // cols
    W, H = cols * tw + (cols + 1) * gap, nrows * th + (nrows + 1) * gap
    img = [bytearray(b'\x18' * (W * 3)) for _ in range(H)]
    for i, t in enumerate(tiles):
        if not t:
            continue
        w, h, rows = t
        cx, cy = gap + (i % cols) * (tw + gap), gap + (i // cols) * (th + gap)
        for y in range(min(h, th)):
            img[cy + y][3 * cx:3 * cx + 3 * min(w, tw)] = rows[y][:3 * min(w, tw)]
    raw = b''.join(b'\x00' + bytes(r) for r in img)
    def chunk(kind, d):
        return struct.pack('>I', len(d)) + kind + d + struct.pack('>I', zlib.crc32(kind + d) & 0xffffffff)
    open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) +
                          chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))
    print(f'contact_sheet: {out} {W}x{H}, {len(tiles)} cells')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
