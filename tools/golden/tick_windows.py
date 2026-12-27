#!/usr/bin/env python3
# tick_windows.py -- the behaviour golden's raw lines (native_play B3NATIVE_STATE_DIGEST / B3NATIVE_SOUND_DIGEST, keyed
# "<segment> t<tick> ...": r<race> in a race, s<n> between races) digested per window of ticks within each segment: one
# line per window, in the order the run met them, "window <segment>:t<lo>-<hi> <lines> <SHA-1>", after a header. The
# VBlank (a state line's third word) is the mechanism's and is left out. A window is placed by its own race and tick, so
# a shorter load or another VBlank grouping does not shift the windows after it.
#
#   tick_windows.py state|sound|input <raw> <out> <ticks per window>   (input: the pad reads, behaviour_digest.h)
#   tick_windows.py audio <state raw> <PCM raw> <out> <ticks per window>
#
# audio (d2, review): the mixed PCM (s16 stereo) cut at the same race-tick windows -- each state line carries the
# PCM frames written by the end of its tick ("p<frames>") -- one line per race window, its frames and SHA-1; the audio
# between races (loads, menus: their lengths may change) is counted on one line, "other <frames>", and not hashed.
import hashlib, sys


def audio(state_raw, pcm_raw, out, win):
    cuts = []   # (window id, PCM frame at the end of the tick)
    with open(state_raw, 'rb') as f:
        for line in f:
            w = line.split(b' ')
            if len(w) < 4 or not w[1].startswith(b't') or not w[3].startswith(b'p') or w[0][:1] not in (b'r', b's'):
                continue
            seg, t = w[0].decode(), int(w[1][1:])
            cuts.append(('%s:t%d-%d' % (seg, t // win * win, t // win * win + win - 1), int(w[3][1:])))
    try:
        pcm = open(pcm_raw, 'rb')
    except OSError:
        pcm = None
    lines, other, prev, total = [], 0, 0, 0
    k = 0
    while k < len(cuts):
        wid = cuts[k][0]
        while k + 1 < len(cuts) and cuts[k + 1][0] == wid:
            k += 1
        end = cuts[k][1]
        n = max(end - prev, 0)
        b = pcm.read(n * 4) if pcm else b''
        total += len(b) // 4
        if wid.startswith('r'):
            lines.append('window %s %d %s' % (wid, len(b) // 4, hashlib.sha1(b).hexdigest()))
        else:
            other += len(b) // 4
        prev = end
        k += 1
    with open(out, 'w') as o:
        o.write('frames %d other %d\n' % (total, other))
        o.write(''.join(l + '\n' for l in lines))


def flow(state_raw, out):
    # (e) the front end's course: the flow item's values in the order the run went through them (a value repeated on
    # the following ticks once), so a menu that lasts more or fewer ticks compares the same
    steps = []
    with open(state_raw, 'rb') as f:
        for line in f:
            for x in line.split(b' '):
                if x.startswith(b'flow='):
                    v = x[5:].strip().decode()
                    if not steps or steps[-1] != v:
                        steps.append(v)
    with open(out, 'w') as o:
        o.write('steps %d\n' % len(steps))
        o.write(''.join('window step%d 1 %s\n' % (k, v) for k, v in enumerate(steps)))


def main():
    if sys.argv[1] == 'flow':
        flow(sys.argv[2], sys.argv[3])
        return
    if sys.argv[1] == 'audio':
        audio(sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5]))
        return
    kind, raw, out, win = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
    wins, order, n, races = {}, [], 0, set()
    try:
        f = open(raw, 'rb')
    except OSError:
        f = []
    for line in f:
        w = line.rstrip(b'\n').split(b' ')
        if len(w) < 3 or not w[1].startswith(b't') or w[0][:1] not in (b'r', b's'):
            continue
        seg, t = w[0].decode(), int(w[1][1:])
        rest = w[3:] if kind == 'state' else w[2:]   # (the state line's VBlank out)
        if kind == 'state' and rest and rest[0].startswith(b'p'):
            rest = rest[1:]                          # (d2: its PCM frame count out too)
        key = w[:2] + rest
        wid = '%s:t%d-%d' % (seg, t // win * win, t // win * win + win - 1)
        e = wins.get(wid)
        if e is None:
            e = wins[wid] = [0, hashlib.sha1()]
            order.append(wid)
        e[0] += 1
        e[1].update(b' '.join(key) + b'\n')
        n += 1
        if seg.startswith('r'):
            races.add(seg)
    with open(out, 'w') as o:
        o.write('%s %d races %d\n' % ('ticks' if kind == 'state' else 'reads' if kind == 'input' else 'requests', n, len(races)))
        for wid in order:
            o.write('window %s %d %s\n' % (wid, wins[wid][0], wins[wid][1].hexdigest()))


if __name__ == '__main__':
    main()
