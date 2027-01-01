"""AMEN and BREAK by the phrase (since 0.33.0 one composer for both knobs): runs
lib/groove_compose.h and lib/groove_plan.h themselves on real or made-up loops,
checks their rules and plays what the module would.

  python3 dev/fork-sim/groove.py                       the checks, made-up loops
  python3 dev/fork-sim/groove.py --runes               only: each effect alone on a rune
  python3 dev/fork-sim/groove.py LOOP.wav ...          (LOOP.wav.info beside it)
  python3 dev/fork-sim/groove.py --out DIR LOOP.wav    also sound files
  python3 dev/fork-sim/groove.py --bpm 200 --slices 8,16,32 ...
      sound files at that tempo (the pitch follows, as on the module), and the
      loop as if it had been saved with slices of that many 1/16s
"""
import ctypes, os, random, struct, subprocess, sys, tempfile, wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REPEATS = {5, 13, 14}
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

    def knobs(s, amen, depth=-1, slots=ALL):
        """AMEN 0-32, BREAK 0-256 (-1: off)."""
        s.amen = amen; C.g_knobs(amen, depth, slots)

    def bar_(s, b, at=None, tunnel=False):
        """Bar `b` of the form, as a Bar. `at`: with AMEN off, the 1/16 of the loop it begins with."""
        from types import SimpleNamespace
        A = [arr([0] * k) for k in (64, 64, 64, 64, 320, 9, 72)]
        n = C.g_bar(b, -1 if s.amen else (b * s.bar % s.len if at is None else at), int(tunnel), *A)
        src, hit, lvl, bend, ev, fx, w = A; r = arr([0] * 64); k = C.g_runs(r); N = s.bar
        return SimpleNamespace(src=list(src[:N]), hit=list(hit[:N]), lvl=[x & 63 for x in lvl[:N]], new=[x >> 7 for x in lvl[:N]], bend=list(bend[:N]), own=list(w[6:6 + N]),
            ev=[tuple(ev[5 * i:5 * i + 5]) for i in range(n)], fx=[tuple(fx[3 * i:3 * i + 3]) for i in range(3) if fx[3 * i] >= 0],
            gest=w[0], fill=w[1], kind=w[2], e=w[3], twist=w[4], next=w[5],
            # slot, from, to, whether it starts with the bar's own hit, pitch, kind of move, which move
            runs=[(r[4 * i] & 255, *r[4 * i + 1:4 * i + 4], (r[4 * i] >> 8 & 255) - 32, r[4 * i] >> 16 & 15, r[4 * i] >> 20) for i in range(k)])

    def phrase(s, b):
        """What the phrase of bar `b` is made of."""
        o = arr([0] * 64); n = C.g_phrase(b, o); q = o[13:n]
        return dict(theme=chr(o[0]), course=o[1], draft=o[2], fill=o[3], e=(o[4], o[5]), mask=o[6], breaks=o[8], home=o[9], len=o[10], turn=o[11], idea=[tuple(q[i:i + 3]) for i in range(0, len(q), 3)])

    def show(s, src):
        k = ''.join(s.kinds[x] for x in src); return ' '.join(k[i:i + 4] for i in range(0, len(k), 4))


AMEN = 'K.K.S..S.SK.S..S' 'K.K.S..S.SK.S..S' 'K.K.S..S.SK...S.' '.SK.S..S.SK...S.'.replace(' ', '')
HALF = ('KoooooK.SoooooKo' 'KoooooooSooKooKo') * 4
TWO = ('KoKoSooooKKoSooo' 'KoKoSooKoKooSoSo')
SEVEN = ('KoooSoKoooKoSo' 'KoooSoKooKooSo') * 4
KS = 'K..oS.o.' 'K.K.S..o' 'KoooSooo' 'K..KS.K.' 'K...S.oo' 'KoK.S.K.' 'K..oS..S' 'K.KoSoS.'
LOOPS = [Loop('8 bars in 1/4s', KS * 2, 4), Loop('8 bars in bars', KS * 2, 16), Loop('8 bars in 2 bars', KS * 2, 32), Loop('6/8 in 3/8s', 'K.o.o.S.o.K.' 'K...o.S..oo.' 'K.K.o.S.o.o.' 'K.o.K.S.oSo.', 6), Loop('amen, 4 bars in 1/8s', AMEN), Loop('half time, 8 bars in half bars', HALF, 8), Loop('2 bars in 1/16s', TWO, 1), Loop('7/8, 8 bars in 1/8s', SEVEN)]
METERS = [(4, 4, -1), (3, 4, -1), (5, 4, -1), (7, 8, -1), (7, 8, 1), (6, 8, -1), (9, 8, -1), (4, 4, 0b011), (11, 8, 0b010), (5, 8, -1), (7, 16, 1), (16, 4, -1), (12, 8, -1), (5, 4, 0b10)]


KNOBS = [(0, 0), (0, 128), (0, 256), (4, -1), (8, 40), (16, -1), (16, 73), (16, 145), (24, 180), (32, -1), (32, 256)]


def check(l, meter, rolls, bpm=0, bars=32, slots=ALL, knobs=None):
    """The rules, over `rolls` seeds: returns a table of counts for each place of the knobs."""
    if not l.use(meter, bpm): return None
    back = [p for p in range(32) if C.g_info(4) >> p & 1]; table = {}; per = (l.size - l.start[0]) / (l.len * 48)
    for amen, depth in knobs or KNOBS:
        st = dict(loop=0, cuts=0, edits=0, notes=0, events=0); n = 0; one = [0, 0]; beat = [0, 0]
        for roll in range(rolls):
            C.g_reroll(roll + 1, 16); l.knobs(amen, depth, slots); xs = [l.bar_(b) for b in range(bars)]; where = (l.name, meter, bpm, amen, depth, roll, slots)
            C.g_reroll(roll + 1, 16); l.knobs(amen, depth, slots); again = l.bar_(bars - 1); assert (again.ev, again.fx) == (xs[-1].ev, xs[-1].fx), (where, 'not the same twice')
            for b, x in enumerate(xs):
                at = (*where, b); n += 1; strong = lambda p: x.hit[p] in (1, 2)
                assert x.ev and x.ev[0][0] == 0 and len(x.ev) <= 64, (at, 'events'); st['events'] = max(st['events'], len(x.ev))
                assert all(p[0] < q[0] for p, q in zip(x.ev, x.ev[1:])), (at, 'order')
                for p, s in enumerate(x.src):
                    k = l.kinds[s]
                    # what is heard is what was written: nothing strikes that was not meant to
                    assert (k in 'KS') == (x.hit[p] in (1, 2, 4)) and (x.hit[p] != 1 or k == 'K') and (x.hit[p] != 2 or k == 'S'), (at, p, 'a hit nobody wrote', l.show(x.src), x.hit)
                    if p and s != (x.src[p - 1] + 1) % l.len:
                        st['cuts'] += 1
                        # every cut lands on a marked hit, goes back to the loop's own bar, or (where no hit rings long enough) to a tail
                        assert k != '.' or s == x.own[p] or not any(l.kinds[h] == 'o' for h in range(l.len)) or not x.new[p] or x.hit[p] == 0, (at, p, 'a cut in the middle of a hit')
                if amen == 0 and x.gest == x.fill == 255 and not x.twist: assert x.src == x.own, (at, 'AMEN is off')
                plain = x.fill == 255 and amen < 20 and l.phrase(b)['breaks'] != b % 4
                if l.kinds[x.own[0]] == 'K': one[0] += x.hit[0] == 1; one[1] += 1; assert x.hit[0] == 1 or not plain, (at, 'lost the one')
                for p in back:
                    if l.kinds[x.own[p]] == 'S' and p < x.fill: beat[0] += x.hit[p] == 2; beat[1] += 1; assert x.hit[p] == 2 or not plain, (at, p, 'lost the backbeat')
                st['loop'] += x.src == x.own and not x.runs; st['edits'] += bool(x.runs or x.twist); st['notes'] += len(x.runs)
                last = None
                for r in x.runs:
                    # a note never takes a kick's or a snare's place (a figure said again lands in a gap)
                    assert strong(r[1]) == bool(r[3]) and not any(strong(p) for p in range(r[1] + 1, r[2])), (at, r, x.hit)
                    assert x.gest <= r[1] < 255 or x.fill <= r[1] < 255, (at, r, 'an effect outside its phrase')
                    if r[0] in REPEATS and last and last[0] in REPEATS and last[6] != r[6]: assert any(not strong(p) for p in range(last[2], r[1])), (at, last, r, 'two repeats in a row')
                    last = r
                assert len({r[6] for r in x.runs if r[0] == 14}) <= (depth >= 146), (at, 'pitched rolls')
                gaps = [q[0] - p[0] for p, q in zip(x.ev, x.ev[1:]) if p[3] & NOTE and q[3] & NOTE]
                if depth < 146: assert all(g >= 16 for g in gaps), (at, 'fast roll', gaps)
                assert all(g >= 12 for g in gaps), (at, 'buzz', gaps)
                # every kick and snare is struck: at its time the sound comes from its own place
                for p, s in enumerate(x.src):
                    if not strong(p): continue
                    t = p * 48; e = [q for q in x.ev if q[0] <= t + 1][-1]; c = e[1] + (t - e[0]) * per * 2 ** ((e[2] - 48) / 24)
                    off = (c - l.start[0] - s * 48 * per + l.size / 2) % l.size - l.size / 2
                    assert abs(off) < 400 * l.ch and not e[3] & REV and (e[3] & 63) >= 12, (at, p, 'hit not struck', e, off)
        for k in ('loop', 'cuts', 'edits', 'notes'): st[k] /= n
        st['one'] = one[0] / max(1, one[1]); st['beat'] = beat[0] / max(1, beat[1]); table[amen, depth] = st
        assert st['one'] > .8 and (st['beat'] > .7 or beat[1] < 24), (where, 'the beat is lost', st)
    return table


def runes(l, meter):
    """Every effect alone on a rune is heard, from 10 o'clock on, and more to the right (0.33.1: 7, 9 and 14 were not). Returns bars with it, %."""
    out = {}
    for slot in range(16):
        part = []
        for depth in (0, 73, 146, 256):
            n = heard = 0; l.use(meter, 170)
            for roll in range(4):
                C.g_reroll(roll + 1, 16); l.knobs(16, depth, 1 << slot)
                for b in range(64): x = l.bar_(b, tunnel=True); n += 1; heard += bool(x.runs or x.fx or x.twist)
            part.append(round(100 * heard / n))
        assert part[0] >= 1 and part[1] >= 3 and part[2] >= 6 and part[3] >= 12, (l.name, meter, slot, part, 'an effect that is hardly heard')
        check(l, meter, 1, 170, 32, 1 << slot, [(0, 40), (16, 146), (32, 256)]); out[slot] = part
    return out


# --- sound -------------------------------------------------------------------
def render(l, wav, meter, level, depth, seed, slots=ALL, bpm=0, bars=16, first=0, pace=16, runs=None):
    """What the module would play (effects 0-3, 6 and 8 are left out). `level`, `depth`: a number, or a function of the bar."""
    import numpy as np
    w = wave.open(str(wav)); x = np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(float).reshape(-1, w.getnchannels())[:, 0] / 32768
    body = l.size // (2 * l.ch); x = x[(len(x) - body) // 2:][:body]; bpm = bpm or l.bpm; tick = 44100 * 60 / bpm / 192; fast = bpm / l.bpm
    l.use(meter, bpm); C.g_reroll(seed, pace); l.knobs(level, depth, slots); ev = []
    for b in range(bars):
        r = l.bar_(first + b); stop = [f for f in r.fx if f[0] == 15]; held = [f for f in r.fx if f[0] == 4]
        if runs is not None: runs.append(r)
        ev += [(b * l.bar * 48 + q[0], q[1] // (2 * l.ch), fast * 2 ** ((q[2] - 48) / 24), (q[3] & 63) / 32, q[3] & REV, stop and stop[0][1] == q[0] and stop[0][2] - stop[0][1], held and held[0][1] <= q[0] < held[0][2]) for q in r.ev]
    n = int(bars * l.bar * 48 * tick); y = np.zeros(n + 9000); pre = 480
    for i, (t, ph, r, g, rev, stop, held) in enumerate(ev):
        a = int(t * tick) - (pre if i else 0); z = int(ev[i + 1][0] * tick) - pre if i + 1 < len(ev) else n; L = z - a + 128
        k = np.arange(L); pos = np.cumsum(np.maximum(0, 1 - k / (stop * tick))) * fast if stop else k * r
        p = ph + pre * r - pos if rev else ph - (pre * r if i else 0) + pos
        v = np.ones(L); m = min(128, L // 2); v[:m] = np.linspace(0, 1, m); v[-m:] = np.linspace(1, 0, m)
        at = lambda p: (lambda j: x[j % body] * (1 - p + j) + x[(j + 1) % body] * (p - j))(np.floor(p).astype(int))
        if held and L > 4000:  # a held note: grains of 46 ms, half as fast through the sound
            s = np.zeros(L); G = 2048; win = .5 - .5 * np.cos(2 * np.pi * np.arange(G) / G)
            for o in range(0, L - G, G // 2): s[o:o + G] += at(ph + o * r / 2 + np.arange(G) * r) * (win if o else np.maximum(win, np.arange(G) < G // 2))
        else: s = at(p)
        y[a:a + L] += s * v * g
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
    loops = [] if args == ['--runes'] else [(one(a, c).cut(c) if c else one(a, c), a) for a in args for c in cuts] or [(l, None) for l in LOOPS]
    print('AMEN BREAK: bars that are the loop, cuts a bar, bars with effects, notes a bar, most events; the one and the backbeat kept\n')
    if not args or args == ['--runes']:
        for l in LOOPS[:3]:
            for m in ((4, 4, -1), (7, 8, -1)): print(f"{l.name}, {m[0]}/{m[1]}, one effect alone on a rune, BREAK at 10, 12, 2 o'clock and right, % of bars:", runes(l, m))
    if args == ['--runes']: sys.exit()
    for l, wav in loops:
        for tempo in (bpm,) if bpm else (140, 200):
            for m in METERS:
                r = check(l, m, 3 if m == (4, 4, -1) else 1, tempo)
                name = f'{m[0]}/{m[1]}' + ('' if m[2] < 0 else f' grouping {m[2]:b}') + f', {tempo} BPM'
                if r is None: print(f'{l.name}, {name}: left to the old AMEN and BREAK'); continue
                print(f'{l.name}, {name}: ' + ' | '.join(f"{a} {d}: {v['loop']:.0%} {v['cuts']:.1f} {v['edits']:.0%} {v['notes']:.1f} {v['events']} {v['one']:.0%} {v['beat']:.0%}" for (a, d), v in r.items()))
        if out and wav:
            for am, dp in ((8, -1), (16, -1), (32, -1), (0, 128), (16, 128), (32, 256)):
                save(out / f'{l.name} AMEN {am} BREAK {dp}.wav', [render(l, wav, (4, 4, -1), am, dp, 3, bpm=bpm, bars=32)])
