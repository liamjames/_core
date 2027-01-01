"""What an engine did to a made-up loop, against what it should have done."""
import numpy as np
from card import Info, read_wav, PAD, RATE
import fw

MS = RATE / 1000
around = lambda a, b, n: (np.arange(a, b)) % n
edge = lambda x, w: db(np.diff(x[np.r_[(w[0] - 2) % len(x), (w[0] - 1) % len(x), w]].astype(float), 2, axis=0))   # level with the lows taken out, where a hat is heard
db = lambda v: 20 * np.log10(np.sqrt(np.mean(np.asarray(v, float) ** 2)) + 1e-9)


def left(out, l, at, sound, n):
    """How much of `sound` at frame `at` is in the output beside the clean loop: 1 all of it, 0 none."""
    k = around(at, at + n, l.frames); s = sound[:n]; return float(((out[k] - l.base[k].astype(float)) * s).sum() / (s * s).sum())


def loop(path, l, said=None):
    """`said`: {line: 'unsure' | ...} the engine's own report. Returns findings and hard failures."""
    bad = []; out, head = read_wav(path); i = Info.read(str(path) + '.info'); f = 2 * i.ch; said = said or {}
    fail = lambda c, why: bad.append(why) if c else None
    # --- the files
    fail(head[:4] != b'RIFF' or head[36:40] != b'data', 'header is not the plain 44 bytes')
    fail(i.size != l.frames * f or len(out) != l.frames + 2 * PAD, 'size changed')
    if bad: return dict(hard=bad, traps=[], harm=0, marks=(0, 0), tags=[], shape=None)
    o = out[PAD:-PAD]; fail(not np.array_equal(out, o[np.arange(-PAD, l.frames + PAD) % l.frames]), 'the half-second copies do not match the loop')
    n = l.lines; grid = [l.line(k) * f for k in range(n)]
    fail(i.splice != 96 or i.variable or len(i.start) != n, 'slices are not 1/8s')
    fail(i.start[0] != 0 or i.stop[-1] != i.size or i.start[1:] != i.stop[:-1], 'slices do not join up')
    fail(any(x % 4 for x in i.start + i.stop), 'a slice is not on a multiple of 4 bytes')
    fail(len(i.start) == n and any(abs(a - b) > 2 * f for a, b in zip(i.start, grid)), 'slices are not even')
    fail(any(len(x) > 31 for x in i.lanes), 'more than 31 markers in a list'); fail(any(x != sorted(x) for x in i.lanes), 'markers out of order')
    fail(any(x < 0 or x > 7 for x in i.types), 'unknown tag'); fail((i.bpm, i.ch, i.one_shot, i.play_mode, i.tempo_match) != (l.bpm, l.ch, 0, 0, 1), 'flags changed')
    for lane in (0, 1):
        for s, t in enumerate(i.types[:n]):
            m = any(abs((x * 16 - l.line(s) + l.frames / 2) % l.frames - l.frames / 2) < 6 * MS for x in i.lanes[lane])
            if bool(t >> lane & 1) != m and not (len(i.lanes[lane]) == 31 and t >> lane & 1): bad.append('tags and markers disagree'); break
    # --- the sound
    jump = lambda x: np.abs(np.diff(np.vstack([x, x[:1]]).astype(int), axis=0)).max()
    fail(jump(o) > jump(l.full), 'a bigger jump between samples than in the original')
    fail(abs(db(o) - db(l.full)) > .1, 'loop level changed by more than 0.1 dB')
    for h in l.hits:
        if h.main and not any(0 <= (h.at - t.at) % l.frames < 30 * MS for t in l.traps):
            k = around(h.at, h.at + int(12 * MS), l.frames)
            if abs(db(o[k]) - db(l.full[k])) > .5 or np.abs(o[k].astype(int) - l.full[k]).max() > 1500: bad.append(f'a main hit at {h.at} changed'); break
    flagged = {s for s in range(len(i.types)) if i.types[s] & 4} | {int(k) for k, v in said.items() if v == 'unsure'}
    traps = []
    for t in l.traps:
        k = int((t.ms - 2) * MS); was = left(l.full, l, t.at, t.sound, k); now = left(o, l, t.at, t.sound, k); quiet = now < .25 * was
        w = around(t.at, t.at + int(4 * MS), l.frames); masked = not quiet and edge(l.full, w) < max(edge(l.base, w), edge(l.base, around(t.at - int(10 * MS), t.at, l.frames))) + 3
        traps.append(dict(kind=t.kind, line=t.line, ms=round(t.ms, 1), db=round(t.db), left=round(now, 2), how='fixed' if quiet else 'masked' if masked else 'flagged' if t.line in flagged else 'missed'))
    # --- sound changed where nothing was wrong
    ok = np.zeros(l.frames, bool)
    for t in l.traps: ok[around(t.at - int(6 * MS), t.at + int(max(52, t.ms + 42) * MS), l.frames)] = True
    diff = np.abs(o.astype(int) - l.full).max(1) > 0; harm = sorted({int(x * n // l.frames) for x in np.flatnonzero(diff & ~ok)})
    false = sorted(flagged - {t.line for t in l.traps})
    # --- markers: every main hit is there (the 31 allow it), and no kick or snare that is not one
    want = [[h.at for h in l.hits if h.main and h.lane == k] for k in (0, 1)]; got = [[x * 16 for x in i.lanes[k]] for k in (0, 1)]
    near = lambda a, xs: any(abs((x - a + l.frames / 2) % l.frames - l.frames / 2) < 3.5 * MS for x in xs)
    hit = sum(near(a, got[k]) for k in (0, 1) for a in want[k]); need = sum(min(31, len(w)) for w in want); wrong = sum(not near(x, want[k]) for k in (0, 1) for x in got[k])
    # --- the rule for clean lines, per bar
    thin = []
    if l.eighths == 8 and len(i.types) == n:
        for b in range(l.bars):
            c = [not i.types[b * 8 + s] & 4 for s in range(8)]
            if not (c[0] and c[4] and (c[2] or c[6]) and sum(c[1::2]) >= 2 and sum(c) >= 5): thin.append(b + 1)
    return dict(hard=bad, traps=traps, harm=harm, false_flags=false, marks=(min(hit, need), need, wrong), thin_bars=thin)


def played(path, l, versions=fw.VERSIONS, bpms=(140, 200)):
    """Of the cuts the firmware makes, how many double or clip a strike that is still in the file?"""
    i = Info.read(str(path) + '.info'); o = read_wav(path)[0][PAD:-PAD]; res = {}
    strikes = [h.at for h in l.hits if h.what != 'late'] + [t.at for t in l.traps if left(o, l, t.at, t.sound, int((t.ms - 2) * MS)) > .25]; strikes = np.array(strikes)
    meters = [(4, 4, -1), (7, 8, -1)]
    for v in versions:
        for m in meters:
            for b in bpms:
                c = fw.cuts(i, v, m, b)
                if c is None: res[f'{v} {m[0]}/{m[1]} {b}'] = None; continue
                c = np.array(c, int)
                d = (c[:, None] - strikes[None]) % l.frames if len(c) else np.zeros((0, 1)); res[f'{v} {m[0]}/{m[1]} {b}'] = (int(((d > 3.5 * MS) & (d < 28 * MS)).any(1).sum()), len(c))
    return res
