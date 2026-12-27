#!/usr/bin/env python3
# test_shot_noise.py -- compare.sh's lavapipe noise pass (tools/golden/pngdiff.py --noise, the decision 2026-12-20) on
# synthetic PNG pairs: an exact pair, a small +-1 patch (passes, said as noise with its count and place), a +-2 pixel
# (fails), +-1 spread over the picture (fails), too many +-1 pixels in one patch (fails); then compare.sh's shots line on
# fabricated recordings: the noise pass reported "PASS (lavapipe ±1 noise: N px at x,y)" beside the exact count, a +-2
# shot FAIL, and a differing shot without the old run's PNG FAIL as before.
import hashlib, os, struct, subprocess, sys, tempfile, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GOLDEN = os.path.join(ROOT, 'tools', 'golden')
W, H = 160, 120
failures = 0


def check(cond, what):
    global failures
    print('  %-60s %s' % (what, 'ok' if cond else 'FAILED'))
    if not cond:
        failures += 1


def picture(changes=()):
    px = bytearray()
    for y in range(H):
        for x in range(W):
            px += bytes(((x * 7 + y) & 255, (y * 3) & 255, 128))
    for (x, y, c, d) in changes:
        i = (y * W + x) * 3 + c
        px[i] = max(0, min(255, px[i] + d))
    return px


def png(path, px):
    raw = b''.join(b'\x00' + bytes(px[y * W * 3:(y + 1) * W * 3]) for y in range(H))
    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))
    return path


def noise(a, b):
    m = subprocess.run([sys.executable, '-I', os.path.join(GOLDEN, 'pngdiff.py'), '--noise', a, b], capture_output=True, text=True)
    return m.returncode, m.stdout.split()


patch = [(70 + (k % 5) * 3, 50 + (k // 5) * 4, k % 2, 1 if k % 3 else -1) for k in range(9)]   # 9 px, +-1, one 20x20 patch
cases = {
    'exact': [],
    'patch': patch,
    'two': [(70, 50, 0, 2)],                              # one pixel by 2 levels
    'spread': [(5, 5, 0, 1), (150, 110, 0, 1)],           # +-1, two far corners
    'many': [(60 + k % 8, 40 + k // 8, 0, 1) for k in range(40)],   # ~40 px +-1 inside one patch (a few clamp at 255)
}
with tempfile.TemporaryDirectory() as tmp:
    base = png(os.path.join(tmp, 'base.png'), picture())
    p = {k: png(os.path.join(tmp, k + '.png'), picture(v)) for k, v in cases.items()}
    rc, out = noise(base, p['exact'])
    check(rc == 0 and out == ['noise', '0', '0', '0'], 'exact: a noise pass of 0 px')
    rc, out = noise(base, p['patch'])
    check(rc == 0 and out[:2] == ['noise', '9'] and out[2:] == ['70', '50'], '+-1 small patch: noise, 9 px at 70,50')
    rc, out = noise(base, p['two'])
    check(rc == 1 and out[:3] == ['over', '1', '2'], '+-2: over')
    rc, out = noise(base, p['spread'])
    check(rc == 1 and out[0] == 'over', '+-1 spread over the picture: over')
    rc, out = noise(base, p['many'])
    check(rc == 1 and out[0] == 'over' and int(out[1]) > 32, 'over 32 px +-1 in one patch: over')

    # compare.sh's shots line on fabricated recordings (old: the reference with its PNGs; new: a run)
    def recording(name, shots, keep_png):
        d = os.path.join(tmp, name, 'race')
        os.makedirs(os.path.join(d, 'shot_png'))
        with open(os.path.join(d, 'verdict'), 'w') as f:
            f.write('race_check: PASS\n')
        with open(os.path.join(d, 'shots.txt'), 'w') as f:
            for shot, path in shots:
                f.write('%s %s\n' % (shot, hashlib.sha256(open(path, 'rb').read()).hexdigest()))
                if keep_png:
                    with open(path, 'rb') as src, open(os.path.join(d, 'shot_png', shot), 'wb') as dst:
                        dst.write(src.read())
        return os.path.join(tmp, name)

    def shots_line(old, new):
        m = subprocess.run(['bash', os.path.join(GOLDEN, 'compare.sh'), old, new], capture_output=True, text=True,
                           env=dict(os.environ, KEEP_SHOTS='1'))
        return next((l for l in m.stdout.splitlines() if l.startswith('compare: race shots:')), '')

    old = recording('old', [('live_100_0.png', base), ('live_200_0.png', base)], True)
    l = shots_line(old, recording('new_noise', [('live_100_0.png', base), ('live_200_0.png', p['patch'])], True))
    check('PASS 1 equal' in l and 'live_200_0.png PASS (lavapipe \u00b11 noise: 9 px at 70,50)' in l, 'compare.sh: a +-1 patch passes as noise, the exact count kept')
    l = shots_line(old, recording('new_two', [('live_100_0.png', base), ('live_200_0.png', p['two'])], True))
    check(l.startswith('compare: race shots: FAIL') and 'live_200_0.png' in l, 'compare.sh: a +-2 shot FAILs')
    bare = recording('old_bare', [('live_100_0.png', base), ('live_200_0.png', base)], False)
    l = shots_line(bare, recording('new_noise2', [('live_100_0.png', base), ('live_200_0.png', p['patch'])], True))
    check(l.startswith('compare: race shots: FAIL'), 'compare.sh: without the old run\'s PNG, FAIL as before')

print('test_shot_noise: %s' % ('PASS' if failures == 0 else 'FAIL %d' % failures))
sys.exit(1 if failures else 0)
