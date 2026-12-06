# The 0.11.0 OTT (lib/ott.h): two bands, upward compression only, gains
# never below 0 dB, so every hit leaves at its dry level or louder and only
# the material between hits (tails, ghost notes, room) is lifted. Depth
# follows the BREAK knob directly; nothing is rolled at random.
#
# Integer model of the C code: the bus is int32 with nominal full scale 2^30,
# the filters run on raw >> 8, gains are Q10 for the multiply, levels are
# log2 Q8 (Q16 for the slow states), control every 16 frames.
#
# Checks, on the synthetic break (brk.py) and on rendered effect output
# (retrigger burst, beat repeat loop, gate/mute chunks, tape stop, 1/64 roll),
# at 10, 11, 1, 3 o'clock and fully right (knob 300, 410, 615, 820, 1024):
#   below: each hit's first 5 ms against dry (never under 0 dB but for
#          -0.13 dB where the two bands' phases meet);
#   burst: a hit's first 1.5 ms against its next 4 ms, wet minus dry: an
#          onset louder than its body would sound gated. Under 1 dB, apart
#          from quiet hi-hat clicks after the gate's silence, which are
#          lifted as ghost notes (up to 2.7 dB fully right);
#   lead:  how early the gain drops for a hit (about 1 ms: the lookahead);
#          the tape stop's 3.6 ms are slowed hits that are no longer hits;
#   lift:  the material 30-80 ms after hits, raised 1 dB at 10 o'clock to
#          5 dB fully right;
#   level: the whole output against dry, +0.2 dB at 10 o'clock to +2.1 dB
#          fully right (the hits stay at their dry level);
# and: bypass is bit-exact; a full-scale square at the bus ceiling does not
# overflow; a held 50 Hz bass ripples the gain by under 0.15 dB; a knob
# sweep moves it smoothly; hiss is lifted only fully right, after a second
# or more with no hits.
import math, random, brk

FS = 44100
CTL = 16
LOOK = 64
HOLD_BLOCKS = [32, 8]  # windowed max per band: two buckets of this many control steps
FS_LOG2 = 22           # nominal full scale in the filter domain (raw >> 8)


def DB(x): return int(round(x * 42.52))


# the C tables (lib/ott.h Ott_malloc)
LOG_TAB = [int(math.log2(1 + i / 256) * 256 + 0.5) for i in range(257)]
EXP_TAB = [int(2 ** (i / 256) * 65536 + 0.5) for i in range(256)]


def log2q(x):           # Ott_log2: Q8
    if x <= 0: return -32 * 256
    n = x.bit_length() - 1
    m = (x >> (n - 8)) & 0xFF if n >= 8 else (x << (8 - n)) & 0xFF
    return n * 256 + LOG_TAB[m]


def exp2q(q):           # Ott_exp2: Q16
    q = max(-16 * 256, min(7 * 256, q))
    i = q >> 8
    base = EXP_TAB[q & 0xFF]
    return base << i if i >= 0 else base >> (-i)


def softfloor(L, fl, W):
    h = W >> 1
    if L >= fl + h: return L
    if L <= fl - h: return fl
    u = L - fl + h
    return fl + (u * u) // (2 * W)


# knob 0..1024 -> depth (Q16, 0 at 20 %, 65536 fully right) -> settings,
# with the same integer steps as lib/ott.h
KNOB_MIN = 205


def RATE(dbs):          # dB/s -> Q16 log2 per control step (C truncates)
    return int(dbs * 42.52 * 256.0 * CTL / 44100.0)


def lerp(a, b, d): return a + (((b - a) * d) >> 16)


def depth_of(knob):
    knob = min(knob, 1024)
    return ((knob - KNOB_MIN) << 16) // (1024 - KNOB_MIN) if knob >= KNOB_MIN else None


def params(d):
    return dict(
        k=lerp(90, 192, d),                       # 1 - 1/ratio, Q8 (1.5:1 .. 4:1)
        lift_max=lerp(DB(4), DB(18), d),
        below=lerp(DB(8), DB(3), d),              # threshold under the recent peak
        rng=lerp(DB(24), DB(30), d),              # lift stops this far under it
        rel=[lerp(RATE(80), RATE(200), d), lerp(RATE(150), RATE(400), d)],
    )


HOLD_DECAY = RATE(4)
FLOOR = DB(-50)
KNEE = DB(8)
LEVEL_MIN = -32 * 65536
FADE_STEP = 5
DEPTH_GLIDE = 6


class Ott:
    def __init__(self, knob):
        self.knob = knob
        dt = depth_of(knob)
        self.on = dt is not None
        self.depth = dt if self.on else 0
        self.a1 = [0, 0]; self.a2 = [0, 0]
        self.ring = [(0, 0, 0, 0)] * LOOK; self.ri = 0
        self.env = [LEVEL_MIN] * 2; self.hold = [LEVEL_MIN] * 2
        self.g = [65536, 65536]; self.dg = [0, 0]
        self.peak = [0, 0]; self.n = 0
        self.bk = [0, 0]; self.bprev = [0, 0]; self.bn = 0
        self.fade = 256 if self.on else 0
        self.gains = []                          # (frame, gL dB, gH dB)

    def control(self, t):
        dt = depth_of(self.knob)
        self.on = dt is not None
        if dt is None: dt = self.depth
        self.depth += (dt - self.depth) >> DEPTH_GLIDE
        self.fade = min(256, self.fade + FADE_STEP) if self.on else max(0, self.fade - FADE_STEP)
        p = params(self.depth)
        for b in range(2):
            # windowed max over the last 1-2 buckets of HOLD_BLOCKS steps, so
            # the release does not follow the waveform between its peaks
            self.bk[b] = max(self.bk[b], self.peak[b]); self.peak[b] = 0
            L = log2q(max(self.bk[b], self.bprev[b])) - FS_LOG2 * 256
            L16 = L * 256
            self.env[b] = L16 if L16 > self.env[b] else max(LEVEL_MIN, self.env[b] - p['rel'][b])
            self.hold[b] = L16 if L16 > self.hold[b] else max(LEVEL_MIN, self.hold[b] - HOLD_DECAY)
            E = self.env[b] >> 8
            H = self.hold[b] >> 8
            fl = max(FLOOR, H - p['rng'])
            Lc = softfloor(E, fl, KNEE)
            T = H - p['below']
            lift = 0
            if Lc < T:
                lift = min(p['lift_max'], ((T - Lc) * p['k']) >> 8)
            if Lc > E and lift > 0:
                lift = max(0, lift - (Lc - E))
            lift = (lift * self.fade) >> 8
            gt = exp2q(lift)
            self.dg[b] = (gt - self.g[b]) >> 4
        self.bn += 1
        for b in range(2):
            if self.bn % HOLD_BLOCKS[b] == 0:
                self.bprev[b] = self.bk[b]; self.bk[b] = 0
        if self.bn == max(HOLD_BLOCKS): self.bn = 0
        self.gains.append((t, 20 * math.log10(self.g[0] / 65536), 20 * math.log10(self.g[1] / 65536)))

    def process(self, x):
        """x: list of (l, r) int32 bus samples; returns the output list."""
        out = []
        for t, (l, r) in enumerate(x):
            if self.n == 0: self.control(t)
            self.n = (self.n + 1) % CTL
            res = []
            cur = []
            for c, raw in enumerate((l, r)):
                xs = raw >> 8
                self.a1[c] += (xs - self.a1[c]) >> 5
                self.a2[c] += (self.a1[c] - self.a2[c]) >> 5
                lo = self.a2[c]; hi = xs - lo
                self.peak[0] = max(self.peak[0], abs(lo))
                self.peak[1] = max(self.peak[1], abs(hi))
                cur.append((raw, lo))
            # delayed audio
            d = self.ring[self.ri]
            self.ring[self.ri] = (cur[0][0], cur[0][1], cur[1][0], cur[1][1])
            self.ri = (self.ri + 1) % LOOK
            self.g[0] += self.dg[0]; self.g[1] += self.dg[1]
            gl = (self.g[0] >> 6) - 1024; gh = (self.g[1] >> 6) - 1024
            for c in range(2):
                raw, lo = d[2 * c], d[2 * c + 1]
                hi = (raw >> 8) - lo
                pl = (lo >> 6) * gl; ph = (hi >> 6) * gh
                assert abs(pl) < 2 ** 31 and abs(ph) < 2 ** 31, "int32 overflow"
                delta = (pl >> 10) + (ph >> 10)
                v = raw + (delta << 14)
                res.append(max(-2 ** 31, min(2 ** 31 - 1, v)))
            out.append(tuple(res))
        return out


# ---- effect renders (mono source, from brk.make) ----
SIX = brk.SIX
PAT = "K.K.S..sK.KKS.s."


def onsets(n16):
    return [s * SIX for s in range(n16) if PAT[s % 16] != '.']


def fade_jump(src, frm, n, start):
    """n frames of src from `start`, written at frm with a 32-frame fade in."""
    return [(src[start + i][0] * min(1, i / 31), ) for i in range(n)]


def render(kind, x):
    n = len(x)
    y = [v[0] for v in x]
    hits = onsets(n // SIX)
    if kind == "dry":
        o = y[:]
    elif kind == "retrig":     # the snare at step 4 retriggered 8x per 1/16
        o = y[:]
        for bar in range(n // (SIX * 16)):
            s = bar * 16 * SIX + 12 * SIX
            L = SIX // 4
            for k in range(8):
                for i in range(L):
                    if s + k * L + i < n:
                        o[s + k * L + i] = y[bar * 16 * SIX + 4 * SIX + i] * min(1, i / 31)
            hits += [s + k * L for k in range(8)]
    elif kind == "repeat":     # 1/16 beat repeat over the second half bar
        o = y[:]
        for bar in range(n // (SIX * 16)):
            s0 = bar * 16 * SIX + 8 * SIX
            for i in range(8 * SIX):
                o[s0 + i] = y[s0 + (i % SIX)]
            hits += [s0 + k * SIX for k in range(8)]
    elif kind == "gate":       # muted second half of every 1/16
        o = [v if (i % SIX) < SIX // 2 else 0 for i, v in enumerate(y)]
    elif kind == "tapestop":   # last beat of each bar slows to a stop
        o = y[:]
        for bar in range(n // (SIX * 16)):
            s0 = bar * 16 * SIX + 12 * SIX
            pos = float(s0)
            for i in range(4 * SIX):
                rate = max(0.0, 1 - i / (4 * SIX))
                o[s0 + i] = y[int(pos)]
                pos += rate
    elif kind == "roll":       # 1/64 roll of the kick over beat 3
        o = y[:]
        for bar in range(n // (SIX * 16)):
            s0 = bar * 16 * SIX + 8 * SIX
            L = SIX // 4
            for i in range(4 * SIX):
                o[s0 + i] = y[bar * 16 * SIX + (i % L)] * min(1, (i % L) / 31)
            hits += [s0 + k * L for k in range(16)]
    hits = sorted(set(h for h in hits if h < n))
    return [(int(v), int(v)) for v in o], hits


def db(a, b):
    return 20 * math.log10((a + 1) / (b + 1))


def measure(dry, wet, hits, gains):
    """below: worst hit start (first 5 ms) against dry; burst: worst rise of
    a hit's first 1.5 ms over its 2-6 ms, wet against dry; lead: the earliest
    the gain starts falling for a hit (ms before it); lift: mean lift of the
    material 30-80 ms after hits with nothing else in between; level: the
    whole output's RMS against dry."""
    n = len(dry)
    D = [v[0] for v in dry]; W = [v[0] for v in wet[LOOK:]] + [0] * LOOK
    below = 0; burst = 0; lead = 0; lifts = []
    # gain per output frame (control steps are at input time; the audio
    # they act on left the lookahead LOOK frames earlier)
    gt = {}
    for (t, gl, gh) in gains: gt[t - LOOK] = (gl, gh)
    keys = sorted(gt)
    def r(arr, s, w=22): return math.sqrt(sum(v * v for v in arr[s:s + w]) / w)
    for h in hits:
        if h < SIX * 2 or h + SIX > n: continue
        a = int(0.005 * FS)
        pd = max(abs(v) for v in D[h:h + a]); pw = max(abs(v) for v in W[h:h + a])
        if pd > 2 ** 30 * 0.01:
            below = min(below, db(pw, pd))
            a1 = int(0.0015 * FS); b1 = int(0.002 * FS); b2 = int(0.006 * FS)
            on = db(max(abs(v) for v in W[h:h + a1]), max(abs(v) for v in D[h:h + a1]))
            bo = db(max(abs(v) for v in W[h + b1:h + b2]), max(abs(v) for v in D[h + b1:h + b2]))
            burst = max(burst, on - bo)
        # gain lead: steps in the 5 ms before the hit where a band's gain
        # fell by more than 1 dB from the step before
        for k in keys:
            if h - 220 <= k < h:
                kp = k - CTL
                if kp in gt and any(gt[kp][b] - gt[k][b] > 1 for b in (0, 1)):
                    lead = max(lead, (h - k) / FS * 1000)
        s1, s2 = h + int(0.03 * FS), h + int(0.08 * FS)
        nxt = [k for k in hits if k > h]
        if nxt and nxt[0] < s2: continue
        lifts.append(db(r(W, s1, 2205), r(D, s1, 2205)))
    lift = sum(lifts) / len(lifts) if lifts else 0
    loud = db(r1(W[:n - LOOK]), r1(D[:n - LOOK]))
    return below, burst, lead, lift, loud


def steady(knob):
    """ripple: a loud hit, then a held 50 Hz tone 18 dB down; the low band
    gain's largest swing within any 20 ms once settled (dB). hiss: one bar
    of the break, then 2 s of its -55 dB hiss alone; how much the hiss is
    lifted 0.3, 1 and 2 s after the last hit (dB)."""
    n = FS * 2
    x = []
    for i in range(n):
        t = i / FS
        v = (0.9 * math.sin(2 * math.pi * 60 * t) * math.exp(-t * 30) if i < 2000 else 0)             + 0.12 * math.sin(2 * math.pi * 50 * t)
        x.append(int(v * 2 ** 30))
    o = Ott(knob); o.process([(v, v) for v in x])
    g = [gl for (t, gl, gh) in o.gains if t > FS]
    W = int(0.02 * FS / CTL)
    rip = max(max(g[i:i + W]) - min(g[i:i + W]) for i in range(0, len(g) - W))
    brk_bar = brk.make(seed=3, bars=1)
    rng = random.Random(1)
    tail = [int(0.0018 * (rng.random() * 2 - 1) * 2 ** 30) for i in range(2 * FS)]
    x = [v[0] for v in brk_bar] + tail
    w = Ott(knob).process([(v, v) for v in x])
    end = len(brk_bar) + int(0.25 * FS)   # the last hit has died away
    hiss = []
    for t0 in (0.3, 1, 1.7):
        a = len(brk_bar) - 2 * SIX + int(t0 * FS); b = a + FS // 4
        hiss.append(db(r1([v[0] for v in w[a + LOOK:b + LOOK]]), r1(x[a:b])))
    return rip, hiss


def r1(a): return math.sqrt(sum(v * v for v in a) / len(a))


if __name__ == "__main__":
    src = brk.make(seed=3, bars=2)
    print("Hits: worst start against dry, worst onset burst, how early the gain")
    print("drops before a hit; lift of the material between hits; overall level.")
    print("knob  effect     below  burst  lead ms  lift dB  level dB")
    for knob in (300, 410, 615, 820, 1024):
        for kind in ("dry", "retrig", "repeat", "gate", "tapestop", "roll"):
            x, hits = render(kind, src)
            o = Ott(knob)
            w = o.process(x)
            below, burst, lead, lift, loud = measure(x, w, hits, o.gains)
            print("%4d  %-9s %6.2f %6.2f %8.2f %8.2f %9.2f" % (knob, kind, below, burst, lead, lift, loud))
    # edge cases: bypass is bit-exact; full-scale square at the bus ceiling,
    # fully right, does not overflow; sweeping the knob moves the gain smoothly
    x, _ = render("dry", src)
    w = Ott(150).process(x)
    assert all(w[i + LOOK] == x[i] for i in range(len(x) - LOOK)), "bypass not exact"
    sq = [((2 ** 31 - 1) if (i // 300) % 2 else -2 ** 31) * (1 if i < 20000 else 0) for i in range(40000)]
    sq += [int(v * 0.001) for v in sq[:20000]]
    Ott(1024).process([(v, v) for v in sq])
    # sweep on a held tone 18 dB under a hit, so only the knob moves the gain
    tone = [int((0.9 * math.sin(2 * math.pi * 60 * n / FS) * math.exp(-n / FS * 30) if n < 2000 else 0) * 2 ** 30
                + 0.12 * math.sin(2 * math.pi * 50 * n / FS) * 2 ** 30) for n in range(2 * FS)]
    o = Ott(0)
    for k in range(0, len(tone), 441):          # knob 0 -> 1024 -> 0 over 2 s
        f = k / len(tone)
        o.knob = int(1024 * (1 - abs(2 * f - 1)))
        o.process([(v, v) for v in tone[k:k + 441]])
    step = max(abs(o.gains[i][1] - o.gains[i - 1][1]) for i in range(FS // 2 // CTL, len(o.gains)))
    print("bypass bit-exact, no overflow at the bus ceiling; knob swept 0 -> full ->")
    print("0 in 2 s on a held tone: largest gain change per 16 frames %.3f dB" % step)
    print()
    print("knob  50 Hz gain ripple dB   hiss lift dB 0.3, 1, 1.7 s after the last hit")
    for knob in (300, 615, 1024):
        rip, hiss = steady(knob)
        print("%4d  %10.2f %18.2f %6.2f %6.2f" % (knob, rip, *hiss))
