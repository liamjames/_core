"""AMEN and BREAK by the phrase (0.31.0): runs lib/groove_plan.h itself on real
or made-up loops, checks its rules and plays what the module would.

  python3 dev/fork-sim/groove.py                       the checks, made-up loops
  python3 dev/fork-sim/groove.py LOOP.wav ...          (LOOP.wav.info beside it)
  python3 dev/fork-sim/groove.py --out DIR LOOP.wav    also sound files
  python3 dev/fork-sim/groove.py --bpm 200 --slices 8,16,32 ...
      sound files at that tempo (the pitch follows, as on the module), and the
      loop as if it had been saved with slices of that many 1/16s
"""
import ctypes, os, random, struct, subprocess, sys, tempfile, wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REPEATS = {5, 7, 13, 14}
NOTE, REV = 0x40, 0x80
ALL = 0xFFFF


def build():
    so = Path(tempfile.mkdtemp()) / 'groove.so'
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-fPIC', '-shared',
                    '-I' + str(ROOT / 'lib'), str(ROOT / 'test/groove/host.c'), '-o', str(so)], check=True)
    return ctypes.CDLL(str(so))


C = build()
arr = lambda x: (ctypes.c_int * max(1, len(x)))(*x)


class Loop:
    """kinds: 'K' 'S' 'o' '.' per 1/16 (made up), or a .wav.info file."""

    def __init__(s, name, kinds=None, per=2, bpm=140, info=None):
        s.name = name
        if info:
            d = Path(info).read_bytes()
            size, fl, sp = struct.unpack('<IIH', d[:10]); n = d[10]
            s.bpm, s.ch, s.st = fl & 511, (fl >> 15 & 1) + 1, sp & 32767
            a = struct.unpack(f'<{n}i', d[11:11 + 4 * n]); z = struct.unpack(f'<{n}i', d[11 + 4 * n:11 + 8 * n]); p = 11 + 8 * n
            types = list(d[p:p + n]); p += n; c = struct.unpack('<HHH', d[p:p + 6]); p += 6; m = struct.unpack(f'<{sum(c)}H', d[p:p + 2 * sum(c)])
            s.x = None
        else:
            s.bpm, s.ch, s.st = bpm, 1, per * 48
            f = 44100 * 15 / bpm; n = len(kinds) // per; size = int(len(kinds) * f) * 2
            a = [int(i * per * f) * 2 for i in range(n)]; z = a[1:] + [size]
            m = []; c = []
            for k in 'KSo':
                q = [int(i * f / 16 + .5) for i, x in enumerate(kinds) if x == k][:31]; m += q; c.append(len(q))
            types = [{'K': 1, 'S': 2}.get(kinds[i * per], 0) for i in range(n)]
        s.size, s.n, s.start = size, n, a
        s.args = (size, s.st, n, s.ch, arr(a), arr(z), arr(types), arr(c), arr(m))

    def cut(s, sixteenths):
        """The same loop saved with slices this long (they must join up)."""
        k = sixteenths * 48 / s.st; a = s.args; assert k >= 1 and k == int(k) and s.n % k == 0, 'only longer slices, and whole ones'
        k = int(k); s.n //= k; s.st *= k; s.start = s.start[::k]
        s.args = (s.size, s.st, s.n, s.ch, arr(s.start), arr(list(a[5])[k - 1::k]), arr(list(a[6])[::k]), a[7], a[8]); return s

    def tie(s, seed):
        """Tag three 1/8 slices of every eight "no cut before me" (4 added). What a
        bank needs free: beats 1 and 3, beat 2 or 4, and two of the off-beats."""
        r = random.Random(seed); ty = [x & 3 for x in s.args[6]]
        for b in range(0, s.n, 8):
            for i in [r.choice((2, 6))] + r.sample((1, 3, 5, 7), 2): ty[b + i] += 4
        s.args = s.args[:6] + (arr(ty),) + s.args[7:]; s.ty = ty; return s

    def torn(s, bars):
        """Cuts where the loop is tied, and all cuts, in these bars one after the other."""
        f = [x for b in bars for x in b]; c = s.st // 48
        tied = lambda x: x % s.len % c == 0 and s.ty[x % s.len // c] > 3
        cuts = [(x, y + 1) for x, y in zip(f[1:], f) if x != (y + 1) % s.len]
        return sum(tied(x) or tied(y) for x, y in cuts), len(cuts)

    def use(s, meter=(4, 4, -1), bpm=0):
        C.g_tempo(60); C.g_tempo(bpm or s.bpm)  # (from below: the edge has some slack)
        s.len = C.g_load(*s.args); s.bar = C.g_meter(*meter)
        s.kind = '.KSo'
        s.kinds = ''.join(s.kind[C.g_kind(i)] for i in range(s.len)) if s.len else ''
        s.bars = C.g_info(0) if s.bar else 0
        s.unit, s.fine, s.least, s.whole = (C.g_info(i) for i in (6, 7, 8, 9))
        return s.len > 0 and s.bar > 0

    def pieces(s, src):
        """Lengths of what plays in one go, in the bar `src`."""
        cut = [0] + [p for p in range(1, s.bar) if src[p] != (src[p - 1] + 1) % s.len] + [s.bar]
        return [b - a for a, b in zip(cut, cut[1:])]

    def amen(s, level, bar):
        o = arr([0] * 64); C.g_amen(level, bar, o); return list(o[:s.bar])

    def plan(s, src, nxt, bar, level, depth, slots=ALL, tunnel=False, seed=1):
        ev, fx = arr([0] * 240), arr([0] * 9)
        n = C.g_bar(arr(src), nxt, bar, level, depth, slots, int(tunnel), ctypes.c_uint(seed), ev, fx)
        r = arr([0] * 48); k = C.g_runs(r)
        # slot, from, to, whether it starts with the bar's own hit, pitch, kind of move, which move
        s.runs = [(r[4 * i] & 255, *r[4 * i + 1:4 * i + 4], (r[4 * i] >> 8 & 255) - 32, r[4 * i] >> 16 & 15, r[4 * i] >> 20) for i in range(k)]
        return [tuple(ev[5 * i:5 * i + 5]) for i in range(n)], [tuple(fx[3 * i:3 * i + 3]) for i in range(3) if fx[3 * i] >= 0]

    def show(s, src):
        k = ''.join(s.kinds[x] for x in src); return ' '.join(k[i:i + 4] for i in range(0, len(k), 4))


AMEN = 'K.K.S..S.SK.S..S' 'K.K.S..S.SK.S..S' 'K.K.S..S.SK...S.' '.SK.S..S.SK...S.'.replace(' ', '')
HALF = ('KoooooK.SoooooKo' 'KoooooooSooKooKo') * 4
TWO = ('KoKoSooooKKoSooo' 'KoKoSooKoKooSoSo')
SEVEN = ('KoooSoKoooKoSo' 'KoooSoKooKooSo') * 4
KS = 'K..oS.o.' 'K.K.S..o' 'KoooSooo' 'K..KS.K.' 'K...S.oo' 'KoK.S.K.' 'K..oS..S' 'K.KoSoS.'
LOOPS = [Loop('8 bars in 1/4s', KS * 2, 4), Loop('8 bars in bars', KS * 2, 16), Loop('8 bars in 2 bars', KS * 2, 32), Loop('6/8 in 3/8s', 'K.o.o.S.o.K.' 'K...o.S..oo.' 'K.K.o.S.o.o.' 'K.o.K.S.oSo.', 6), Loop('amen, 4 bars in 1/8s', AMEN), Loop('half time, 8 bars in half bars', HALF, 8), Loop('2 bars in 1/16s', TWO, 1), Loop('7/8, 8 bars in 1/8s', SEVEN)]
METERS = [(4, 4, -1), (3, 4, -1), (5, 4, -1), (7, 8, -1), (7, 8, 1), (6, 8, -1), (9, 8, -1), (4, 4, 0b011), (11, 8, 0b010), (5, 8, -1), (7, 16, 1), (16, 4, -1), (12, 8, -1), (5, 4, 0b10)]


def check(l, meter, rolls, bpm=0):
    """The rules, over `rolls` rerolls: returns counts for the table."""
    if not l.use(meter, bpm): return None
    st = dict(changed={}, jumps={}, notes={}, slots={}, short={})
    back = [p for p in range(32) if C.g_info(4) >> p & 1]
    strong = lambda x: l.kinds[x % l.len] in 'KS'
    bars = 32  # a chapter
    for roll in range(rolls):
        C.g_reroll(roll + 1)
        own = [l.amen(0, b) for b in range(bars)]
        for level in (9, 16, 22, 32):
            src = [l.amen(level, b) for b in range(bars)]
            assert src == [l.amen(level, b) for b in range(bars)], 'not the same twice'
            u = l.unit; row = [x for s in src for x in s]
            c = max(1, l.st // 48)
            for i, x in enumerate(row):  # every jump is from a slice's end (or the barline) to a slice's start
                y = row[i - 1]
                if i and x != (y + 1) % l.len: assert x % c == 0 and (y % c == c - 1 or i % l.bar == 0), (l.name, meter, level, i, 'cuts a slice')
            if not l.whole:  # nothing shorter than the tempo allows, and the short ones are the fewer
                z = [x for s in src for x in l.pieces(s)]
                assert min(z) >= min(l.least, l.bar), (l.name, meter, level, z, 'too short')
                st['short'][level] = st['short'].get(level, 0) + sum(x for x in z if x <= l.fine < u) / (bars * l.bar * rolls)
            for b in range(bars):
                if l.kinds[own[b][0]] == 'K': assert l.kinds[src[b][0]] == 'K', (l.name, meter, level, b, 'lost the one')
                for p in back:
                    # a slice longer than the bar changes place by its first hit only, so a snare inside it can move
                    if level < 24 and u <= l.bar and l.kinds[own[b][p]] == 'S': assert l.kinds[src[b][p]] == 'S', (l.name, meter, level, b, p, 'lost the backbeat')
            ch = sum(l.kinds[x].replace('o', '.') != l.kinds[y].replace('o', '.') for o, s in zip(own, src) for x, y in zip(o, s))
            st['changed'][level] = st['changed'].get(level, 0) + ch / (bars * l.bar * rolls)
            f = [x for s in src for x in s]
            st['jumps'][level] = max(st['jumps'].get(level, 0), max(sum(f[b * l.bar + p] != (f[b * l.bar + p - 1] + 1) % l.len for p in range(1, l.bar)) for b in range(bars)))
        src = [l.amen(16, b) for b in range(bars)] + [l.amen(16, 0)]
        for depth in (0, 73, 146, 256):
            for b in range(bars):
                seed = roll * 1000
                ev, fx = l.plan(src[b], src[b + 1][0], b, 16, depth, seed=seed)
                assert ev == l.plan(src[b], src[b + 1][0], b, 16, depth, seed=seed)[0]
                assert ev and ev[0][0] == 0 and len(ev) <= 48, 'events'; st['events'] = max(st.get('events', 0), len(ev))
                assert all(x[0] < y[0] for x, y in zip(ev, ev[1:])), 'order'
                last = None
                for r in l.runs:
                    st['notes'][depth] = st['notes'].get(depth, 0) + 1 / (rolls * bars); st['slots'][r[0]] = st['slots'].get(r[0], 0) + 1
                    # a note never takes a kick's or a snare's place (a figure said again lands in a gap)
                    assert strong(src[b][r[1]]) == bool(r[3]) and not any(strong(src[b][p]) for p in range(r[1] + 1, r[2])), (l.name, meter, r, l.show(src[b]))
                    assert b % 4, 'bar 1 is left alone'
                    assert not (r[0] in REPEATS and last in REPEATS and prev[6] != r[6] and strong_gap(l, src[b], prev, r)), 'two repeats in a row'
                    last, prev = r[0], r
                assert len({r[6] for r in l.runs if r[0] == 14}) <= (depth >= 146), 'pitched rolls'
                gaps = [y[0] - x[0] for x, y in zip(ev, ev[1:]) if x[3] & NOTE and y[3] & NOTE]
                if depth < 146: assert all(g >= 16 for g in gaps), ('fast roll', depth, gaps)
                assert all(g >= 12 for g in gaps), ('buzz', gaps)
                # every kick and snare of the pattern is struck: at its time the sound comes from its own place, at full level
                for p, s in enumerate(src[b]):
                    if not strong(s): continue
                    t = p * 48; e = [x for x in ev if x[0] <= t + 1][-1]
                    want = l.start[0] + s * 48 * (l.size - l.start[0]) / (l.len * 48)
                    at = e[1] + (t - e[0]) * (l.size - l.start[0]) / (l.len * 48)
                    off = (at - want + l.size / 2) % l.size - l.size / 2
                    ok = e[3] & 0x3F == 32 and not e[3] & NOTE and abs(off) < 400 * l.ch
                    assert ok, (l.name, meter, 'hit not struck', b, p, e, off)
    if meter == (4, 4, -1): assert all(x <= .34 for x in st['short'].values()), (l.name, st['short'], 'too many short pieces')
    return st


def strong_gap(l, src, a, b):
    """no gap was left empty between two runs"""
    p, n = a[2], 0
    while p < b[1]:  # (a roll starts with the bar's own hit)
        if l.kinds[src[p]] not in 'KS': n += 1
        p += 1
    return n == 0


# --- sound -------------------------------------------------------------------
def render(l, wav, meter, level, depth, seed, slots=ALL, bpm=0, bars=16, first=0):
    import numpy as np
    w = wave.open(str(wav)); x = np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(float).reshape(-1, w.getnchannels())[:, 0] / 32768
    body = l.size // (2 * l.ch); x = x[(len(x) - body) // 2:][:body]; bpm = bpm or l.bpm; tick = 44100 * 60 / bpm / 192; fast = bpm / l.bpm
    l.use(meter, bpm); C.g_reroll(seed); ev = []
    for b in range(bars):
        s = l.amen(level, first + b); e, fx = l.plan(s, l.amen(level, first + b + 1)[0], first + b, level, depth, slots, False, seed); stop = [f for f in fx if f[0] == 15]
        ev += [(b * l.bar * 48 + q[0], q[1] // (2 * l.ch), fast * 2 ** ((q[2] - 48) / 24), (q[3] & 63) / 32, q[3] & REV, stop and stop[0][1] == q[0] and stop[0][2] - stop[0][1]) for q in e]
    n = int(bars * l.bar * 48 * tick); y = np.zeros(n + 9000); pre = 480
    for i, (t, ph, r, g, rev, stop) in enumerate(ev):
        a = int(t * tick) - (pre if i else 0); z = int(ev[i + 1][0] * tick) - pre if i + 1 < len(ev) else n; L = z - a + 128
        k = np.arange(L); pos = np.cumsum(np.maximum(0, 1 - k / (stop * tick))) * fast if stop else k * r
        p = ph + pre * r - pos if rev else ph - (pre * r if i else 0) + pos
        j = np.floor(p).astype(int); f = p - j; v = np.ones(L); m = min(128, L // 2); v[:m] = np.linspace(0, 1, m); v[-m:] = np.linspace(1, 0, m)
        y[a:a + L] += (x[j % body] * (1 - f) + x[(j + 1) % body] * f) * v * g
    return y[:n]


def save(path, parts):
    import numpy as np
    y = np.concatenate(parts); y /= max(1, np.abs(y).max() / .97)
    with wave.open(str(path), 'w') as w: w.setparams((1, 2, 44100, 0, 'NONE', '')); w.writeframes((y * 32767).astype('<i2').tobytes())


if __name__ == '__main__':
    args = sys.argv[1:]; out = None; bpm = 0; cuts = [0]
    if '--bpm' in args: i = args.index('--bpm'); bpm = int(args[i + 1]); del args[i:i + 2]
    if '--slices' in args: i = args.index('--slices'); cuts = [int(c) for c in args[i + 1].split(',')]; del args[i:i + 2]
    if '--out' in args: i = args.index('--out'); out = Path(args[i + 1]); del args[i:i + 2]; out.mkdir(parents=True, exist_ok=True)
    one = lambda a, c: Loop(Path(a).stem + (f' slices {c}' if c else ''), info=a + '.info')
    loops = [(one(a, c).cut(c) if c else one(a, c), a) for a in args for c in cuts] or [(l, None) for l in LOOPS]
    print('changed: kick/snare rhythm against the bar AMEN starts from; jumps: most in a bar; short: time in the shorter pieces; notes: BREAK notes a bar\n')
    if not args:  # slices that are tied to the one before: never a cut there while five in eight are free
        for seed in range(6):
            l = Loop('tied', HALF if seed & 1 else KS * 2, 2).tie(seed)
            for m in METERS[:9]:
                for tempo in (140, 200):
                    if not l.use(m, tempo): continue
                    for roll in range(4):
                        C.g_reroll(roll + 1)
                        for level in (9, 16, 22, 32):
                            bad, cuts = l.torn([l.amen(level, b) for b in range(32)])
                            assert bad == 0, (m, tempo, level, seed, f'{bad} of {cuts} cuts where the loop is tied')
    for l, wav in loops:
        for tempo in (bpm,) if bpm else (140, 200):
            for m in METERS:
                r = check(l, m, 40 if m == (4, 4, -1) else 12, tempo)
                name = f'{m[0]}/{m[1]}' + ('' if m[2] < 0 else f' grouping {m[2]:b}') + f', {tempo} BPM'
                if r is None: print(f'{l.name}, {name}: left to the old AMEN and BREAK'); continue
                pc = lambda k: ' '.join(f'{v:.0%}' for v in r[k].values())
                print(f'{l.name}, {name}: changed {pc("changed")} | jumps ' + ' '.join(map(str, r['jumps'].values())) + f' | short {pc("short")} | notes ' + ' '.join(f'{v:.1f}' for v in r['notes'].values()) + f" | events {r['events']}")
            l.use(bpm=tempo); C.g_reroll(3)
            for level in (0, 9, 16, 22, 32): print(f'   {tempo} AMEN {level:2}: ' + ' | '.join(l.show(l.amen(level, b)) for b in range(4)), [l.pieces(l.amen(level, b)) for b in range(4)])
        if out and wav:
            for name, lv, dp in (('AMEN 12', 16, -1), ('AMEN 2', 22, -1), ('AMEN right', 32, -1), ('BREAK 10', 0, 0), ('BREAK 12', 0, 73), ('BREAK 2', 0, 146), ('BREAK right', 0, 256)):
                save(out / f'{l.name} {name}.wav', [render(l, wav, (4, 4, -1), lv, dp, 3, bpm=bpm)])
