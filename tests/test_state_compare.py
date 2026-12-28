#!/usr/bin/env python3
# test_state_compare.py -- the behaviour golden's comparison (tools/golden/state_compare.py, compare.sh's "behaviour:"
# lines, behaviour_compare.sh) on fabricated recordings: equal digests pass, a moved car fails at its frame and item,
# a recording without a digest is skipped (today's golden compared as before), the VBlank is not compared.
import gzip, os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GOLDEN = os.path.join(ROOT, 'tools', 'golden')


def recording(base, name, lines, vbl_shift=0, with_state=True):
    d = os.path.join(base, name, 'race')
    os.makedirs(d)
    with open(os.path.join(d, 'verdict'), 'w') as f:
        f.write('race_check: PASS\n')
    if not with_state:
        return os.path.join(base, name)
    raw = os.path.join(d, 'state.raw')
    with open(raw, 'w') as f:   # (race 1's ticks, as native_play's tick sampler writes them)
        for fr, items in lines:
            f.write('r1 t%d v%d all=%s %s\n' % (fr, 1000 + 2 * fr + vbl_shift, items['all'], ' '.join('%s=%s' % kv for kv in items.items() if kv[0] != 'all')))
    # the digest as baseline.sh makes it
    subprocess.run([sys.executable, '-I', os.path.join(GOLDEN, 'tick_windows.py'), 'state', raw, os.path.join(d, 'state.txt'), '100'], check=True)
    with open(raw, 'rb') as f_in, gzip.open(raw + '.gz', 'wb') as f_out:
        f_out.write(f_in.read())
    os.remove(raw)
    return os.path.join(base, name)


def frames(n, moved_at=None):
    out = []
    for fr in range(n):
        cars = 'c%015x' % (fr if moved_at is None or fr < moved_at else fr + 7)
        out.append((fr, {'all': 'a%015x' % (fr if moved_at is None or fr < moved_at else fr + 7), 'cars': cars, 'traffic': 't%015x' % fr}))
    return out


def run(*a):
    return subprocess.run(list(a), capture_output=True, text=True).stdout.strip()


fails = 0
def check(ok, what):
    global fails
    print('  %-60s %s' % (what, 'ok' if ok else 'FAILED'))
    fails += not ok


with tempfile.TemporaryDirectory() as t:
    a = recording(t, 'a', frames(250))
    b = recording(t, 'b', frames(250), vbl_shift=3)           # (another mechanism's VBlanks: not compared)
    c = recording(t, 'c', frames(250, moved_at=137))           # (a car moved from frame 137 on)
    old = recording(t, 'old', [], with_state=False)            # (a recording from before the behaviour golden)
    sc = os.path.join(GOLDEN, 'state_compare.py')
    r = run(sys.executable, '-I', sc, a + '/race', b + '/race')
    check(r.startswith('PASS ticks 250 races 1, 3 windows equal'), 'equal digests, other VBlanks: PASS (%s)' % r)
    r = run(sys.executable, '-I', sc, a + '/race', c + '/race')
    check(r.startswith('FAIL first differing tick r1 t137: cars;') and 'window r1:t100-199' in r, 'a moved car: its tick and item (%s)' % r)
    r = run(sys.executable, '-I', sc, old + '/race', a + '/race')
    check(r.startswith('skip'), 'an old recording without a digest: skip (%s)' % r)
    r = run('bash', os.path.join(GOLDEN, 'behaviour_compare.sh'), a, b)
    check(r.endswith('behaviour_compare: PASS 1 scenarios\' state digests equal'), 'behaviour_compare.sh: PASS')
    r = run('bash', os.path.join(GOLDEN, 'behaviour_compare.sh'), a, c)
    check(r.endswith('behaviour_compare: FAIL race'), 'behaviour_compare.sh: FAIL race')
    # the save item: the card as the scenario left it, equal or not
    card = '0123abcd  ./profile-1/BASLUS-21050/BASLUS-21050\n'
    for rec, text in ((a, card), (b, card)):
        open(os.path.join(rec, 'race', 'save.txt'), 'w').write(text)
    r = run('bash', os.path.join(GOLDEN, 'behaviour_compare.sh'), a, b)
    check('behaviour: race save: PASS' in r and r.endswith("PASS 1 scenarios' state digests equal"), 'save equal: PASS')
    open(os.path.join(b, 'race', 'save.txt'), 'w').write(card.replace('0123abcd', '0123abce'))
    r = run('bash', os.path.join(GOLDEN, 'behaviour_compare.sh'), a, b)
    check('behaviour: race save: FAIL' in r and r.endswith('behaviour_compare: FAIL race:save'), 'a changed save: FAIL')
    open(os.path.join(b, 'race', 'save.txt'), 'w').write(card)
    # step 3: the mixed PCM per second and the sound requests per frame window
    for rec in (a, b):
        open(os.path.join(rec, 'race', 'audio.txt'), 'w').write('frames 96000\nwindow s0-0 48000 aa\nwindow s1-1 48000 bb\n')
        open(os.path.join(rec, 'race', 'sound.txt'), 'w').write('requests 2\nwindow f0-99 2 cc\n')
    r = run('bash', os.path.join(GOLDEN, 'behaviour_compare.sh'), a, b)
    check('behaviour: race audio: PASS frames 96000, 2 windows equal' in r and 'behaviour: race sound: PASS' in r and r.endswith("equal"), 'audio and sound equal: PASS')
    open(os.path.join(b, 'race', 'audio.txt'), 'w').write('frames 96000\nwindow s0-0 48000 aa\nwindow s1-1 48000 bc\n')
    r = run('bash', os.path.join(GOLDEN, 'behaviour_compare.sh'), a, b)
    check('behaviour: race audio: FAIL' in r and 'first differing window s1-1' in r and r.endswith('FAIL race:audio'), 'audio differing in its second second: FAIL there')

# d2: the PCM cut at the state's race-tick windows (tick_windows.py audio): 3 menu ticks then a 250-tick race, 800
# frames a tick; the race's windows hashed, the menu's audio only counted; a load 2 ticks longer leaves the race's windows
# as they were
import struct
with tempfile.TemporaryDirectory() as t:
    def make(menu_ticks):
        st, pcm = os.path.join(t, 'st%d' % menu_ticks), os.path.join(t, 'pcm%d' % menu_ticks)
        p, frames = 0, b''
        with open(st, 'w') as f:
            for k in range(menu_ticks):
                p += 800; frames += struct.pack('<h', 7) * 1600
                f.write('s1 t%d v%d p%d all=0\n' % (k, k, p))
            for k in range(250):
                p += 800; frames += struct.pack('<h', k) * 1600   # (the race's sound: the same whatever came before)
                f.write('r1 t%d v%d p%d all=0\n' % (k, 100 + k, p))
        open(pcm, 'wb').write(frames)
        out = os.path.join(t, 'audio%d.txt' % menu_ticks)
        subprocess.run([sys.executable, '-I', os.path.join(GOLDEN, 'tick_windows.py'), 'audio', st, pcm, out, '100'], check=True)
        return open(out).read().split('\n')
    a, b = make(3), make(5)
    check(a[0] == 'frames %d other %d' % (253 * 800, 3 * 800) and a[1].startswith('window r1:t0-99 80000 ') and len([l for l in a if l.startswith('window')]) == 3,
          'PCM cut at the race windows, the menu counted only (%s)' % a[0])
    check(a[1:] == b[1:] and b[0] == 'frames %d other %d' % (255 * 800, 5 * 800), 'a longer load: the race windows the same')

# (e) the front end's course: the flow values in order, each once -- a menu 3 ticks longer compares the same
with tempfile.TemporaryDirectory() as t:
    def course(ticks_per_page, path):
        with open(path, 'w') as f:
            k = 0
            for page in ('a1', 'b2', 'a1', 'c3'):
                for _ in range(ticks_per_page):
                    f.write('s1 t%d v%d p0 all=0 flow=%s\n' % (k, k, page)); k += 1
        out = path + '.txt'
        subprocess.run([sys.executable, '-I', os.path.join(GOLDEN, 'tick_windows.py'), 'flow', path, out], check=True)
        return open(out).read()
    x, y = course(5, os.path.join(t, 'x')), course(8, os.path.join(t, 'y'))
    check(x == y and x.startswith('steps 4\n') and 'window step2 1 a1' in x, 'flow: the course, not the ticks (%s)' % x.split('\n')[0])

print('%d failures' % fails)
sys.exit(1 if fails else 0)
