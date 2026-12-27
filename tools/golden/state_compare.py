#!/usr/bin/env python3
# state_compare.py -- the behaviour golden's state digest of one scenario in two recordings (tools/golden/baseline.sh
# state.txt / state.raw.gz; tools/native/state_digest.h) compared: one line, "PASS ...", "FAIL ..." or "skip ...".
#
#   state_compare.py <old scenario dir> <new scenario dir> [state | sound | audio]
#
# (step 3: the same comparison for sound.txt -- the game's sound requests per tick window -- and audio.txt -- the mixed
# PCM per second; the first differing tick and item are read from the raw lines for the state digest only)
#
# skip: neither or only one recording has a state digest (a recording from before the behaviour golden).
# PASS: every window's line count and hash equal. FAIL: the first differing tick (race and tick) and the items there
# (from the raw lines: state.raw.gz), else the first differing window.
import gzip, os, sys


ITEM = sys.argv[3] if len(sys.argv) > 3 else 'state'


def read_txt(d):
    p = os.path.join(d, ITEM + '.txt')
    if not os.path.exists(p):
        return None
    with open(p) as f:
        return [l.split() for l in f.read().split('\n') if l.strip()]


def read_raw(d):
    p = os.path.join(d, 'state.raw.gz')
    if not os.path.exists(p):
        return None
    out = {}   # (segment, tick) -> {item: hash}, in the run's order
    with gzip.open(p, 'rt') as f:
        for line in f:
            w = line.split()
            if len(w) < 4 or not w[1].startswith('t') or w[0][:1] not in ('r', 's'):
                continue
            out[(w[0], int(w[1][1:]))] = dict(x.split('=', 1) for x in w[3:] if '=' in x)
    return out


def main():
    a_dir, b_dir = sys.argv[1], sys.argv[2]
    a, b = read_txt(a_dir), read_txt(b_dir)
    if a is None and b is None:
        print('skip: no %s digest in either recording' % ITEM)
        return
    if a is None or b is None:
        print('skip: no %s digest in the %s recording' % (ITEM, 'old' if a is None else 'new'))
        return
    if a == b:
        print('PASS %s, %d windows equal' % (' '.join(a[0]) if a else 'empty', max(len(a) - 1, 0)))
        return
    # the first differing window, then the first differing tick and items from the raw lines
    wa = {x[1]: x for x in a[1:]}
    wb = {x[1]: x for x in b[1:]}
    order = [x[1] for x in a[1:]] + [x[1] for x in b[1:] if x[1] not in wa]   # (the run's own order)
    first_w = next((k for k in order if wa.get(k) != wb.get(k)), None)
    ra, rb = (read_raw(a_dir), read_raw(b_dir)) if ITEM == 'state' else (None, None)
    if ra is not None and rb is not None:
        for fr in list(ra) + [k for k in rb if k not in ra]:
            x, y = ra.get(fr), rb.get(fr)
            if x == y:
                continue
            at = '%s t%d' % fr
            if x is None or y is None:
                print('FAIL tick %s only in the %s recording (%s vs %s); first differing window %s' %
                      (at, 'new' if x is None else 'old', ' '.join(a[0]), ' '.join(b[0]), first_w))
                return
            items = [k for k in x if k != 'all' and x.get(k) != y.get(k)]
            print('FAIL first differing tick %s: %s; first differing window %s' % (at, ' '.join(items) or 'all', first_w))
            return
    print('FAIL %s vs %s; first differing window %s' % (' '.join(a[0]), ' '.join(b[0]), first_w))


if __name__ == '__main__':
    main()
