"""Made-up drum loops with known faults at the cuts.

make(seed) gives the same loop every time. The loop is the sum of `base` (what
a perfect result sounds like) and the `traps` (the strikes that spoil a cut),
so a repair is judged against the sound that should have been there, not by
another hit finder."""
from dataclasses import dataclass, field
import numpy as np
from card import Info, RATE

MS = RATE / 1000
KICK, SNARE, OTHER = 0, 1, 2


@dataclass
class Hit:
    at: int; lane: int; main: bool; db: float; what: str = ''; sound: np.ndarray = None


@dataclass
class Trap:
    kind: str; line: int; ms: float; db: float; at: int; sound: np.ndarray; hit_on_line: bool


@dataclass
class Loop:
    seed: int; bpm: int; eighths: int; bars: int; ch: int; frames: int; noise: float
    hits: list = field(default_factory=list); traps: list = field(default_factory=list)
    base: np.ndarray = None; full: np.ndarray = None; info: Info = None; name: str = ''

    @property
    def lines(s): return s.eighths * s.bars
    def line(s, n): return round(n * s.frames / s.lines) % s.frames


def drum(what, rng, ch):
    n = {'kick': 9000, 'snare': 7000, 'ghost': 3500, 'hat': 2200, 'crash': 60000, 'swell': 1800}[what]; t = np.arange(n) / RATE
    w = rng.standard_normal(n + 2); hiss = np.diff(w, 2); hiss /= np.abs(hiss).max()
    if what == 'kick': x = np.sin(2 * np.pi * (50 * t + 2.2 * (1 - np.exp(-t * 32)))) * np.exp(-t * 16) + .25 * hiss * np.exp(-t * 500)
    elif what in ('snare', 'ghost'): x = .55 * np.sin(2 * np.pi * 190 * t) * np.exp(-t * 30) + .8 * hiss * np.exp(-t * (28 if what == 'snare' else 55))
    elif what == 'hat': x = hiss * np.exp(-t * 110)
    elif what == 'crash': x = hiss * np.exp(-t * 2.6)
    else: x = hiss * np.minimum(1, t / .016) ** 2 * np.exp(-np.maximum(0, t - .016) * 110)      # fades in over 16 ms
    x[:6] *= np.arange(6) / 6; x[-64:] *= np.linspace(1, 0, 64); x /= np.abs(x).max()
    return np.stack([x * g for g in ([1.] if ch == 1 else (lambda p: [1 - max(0, p), 1 + min(0, p)])(rng.uniform(-.4, .4)))], 1)


def add(y, at, s, db): y[(at + np.arange(len(s))) % len(y)] += s * 10 ** (db / 20)


# what may sit at a line: kind, how far before the line (ms), level (dB), what it needs on the line (None: either)
KINDS = dict(early_over_hit=(5.5, 27, -22, -15, True), early_alone=(6, 27, -22, -15, False), early_loud=(6, 20, -13, -9, True),
             early_near_noise=(7, 24, None, None, True), quiet_early=(5.5, 20, -47, -39, True), swell=(17, 26, -20, -15, None))


def make(seed, **want):
    """`want` can fix bpm, bars, eighths, ch, noise, traps (a list of kinds), density."""
    r = np.random.default_rng(seed); pick = lambda k, xs: want[k] if k in want else xs[int(r.integers(len(xs)))]
    bpm, bars, eighths, ch = pick('bpm', [140, 140, 120, 150, 168, 175]), pick('bars', [8, 8, 4, 2]), pick('eighths', [8, 8, 8, 7]), pick('ch', [1, 1, 2])
    noise = pick('noise', [-75, -60, -46]); lines = eighths * bars
    frames = round(lines * RATE * 30 / bpm / 2) * 2                     # an even number of frames: offsets on 4 bytes
    l = Loop(seed, bpm, eighths, bars, ch, frames, noise, name=f'loop {seed}.wav'); y = np.zeros((frames, ch)); sixteenth = frames / lines / 2
    on = {}
    def hit(step, what, lane, main, db, off=None):
        at = int(round(step * sixteenth + (r.normal(1.4, .25) if off is None else off) * MS)) % frames
        d = drum(what, r, ch); add(y, at, d, db); l.hits.append(Hit(at, lane, main, db, what, d * 10 ** (db / 20) * .7 * 32767)); on.setdefault(step, what)
    for b in range(bars):
        o = b * eighths * 2; backs = [4, 12] if eighths == 8 else [4, 10]
        for s in [0] + [s for s in (3, 6, 8, 10, 14) if s < eighths * 2 and s not in backs and r.random() < .3]: hit(o + s, 'kick', KICK, True, r.uniform(-7, -5))
        for s in backs: hit(o + s, 'snare', SNARE, True, r.uniform(-8, -6))
        for s in range(eighths * 2):
            if o + s in on: continue
            if s % 2 == 0 and r.random() < .62: hit(o + s, 'hat', OTHER, False, r.uniform(-24, -18))
            elif s % 2 and r.random() < .22: hit(o + s, 'ghost', OTHER, False, r.uniform(-26, -19))
    used = set()
    def free(hit_wanted):
        # no neighbour so close that its own sound hides the trap
        c = [n for n in range(lines) if n not in used and 2 * n - 1 not in on and (hit_wanted is None or (2 * n in on) == hit_wanted)]
        if not c: return None
        n = c[int(r.integers(len(c)))]; used.add(n); return n
    # things that look like faults and must be left alone
    for _ in range(max(1, lines // 24)):
        if (n := free(True)) is not None: hit(2 * n, 'hat', OTHER, False, r.uniform(-22, -17), off=-r.uniform(35, 54))                    # a 1/32 roll
        if (n := free(False)) is not None: hit(2 * n, 'hat', OTHER, False, r.uniform(-34, -28), off=r.uniform(4, 24)); on[2 * n] = 'late'   # a soft late hat
        if (n := free(True)) is not None: hit(2 * n, 'hat', OTHER, False, r.uniform(-24, -19), off=-r.uniform(.5, 2.5))                   # part of the hit
    if r.random() < .4 and (n := free(True)) is not None: hit(2 * n, 'crash', OTHER, False, -20, off=1.5)                                 # its tail rings over lines
    bed = r.standard_normal((frames, ch)); bed = bed / np.abs(bed).max() * 10 ** ((noise + 12) / 20); base = y + bed
    traps = np.zeros_like(y); kinds = want.get('traps')
    if kinds is None: kinds = list(r.choice([k for k in KINDS if k != 'quiet_early' or noise <= -70], max(2, int(lines * want.get('density', .11)))))
    for k in kinds:
        lo, hi, dlo, dhi, needs = KINDS[k]; n = free(needs)
        if n is None: continue
        ms = float(r.uniform(lo, hi)); db = float(noise + 22 if dlo is None else r.uniform(dlo, dhi)); db = min(db, -15) if dlo is None else db
        at = (l.line(n) - int(ms * MS)) % frames; s = drum('swell' if k == 'swell' else 'hat', r, ch) * 10 ** (db / 20); add(traps, at, s, 0)
        l.traps.append(Trap(str(k), n, ms, db, at, s, 2 * n in on))
    gain = .7 * 32767; q = lambda v: np.clip(np.round(v * gain), -32768, 32767).astype('<i2')
    l.base, l.full = q(base), q(base + traps); l.info = source_info(l, r); l.hits.sort(key=lambda h: h.at)
    for t in l.traps: t.sound = t.sound * gain
    return l


def source_info(l, r):
    """The .info as the stock tools leave it: half-bar slices (whole bars in 7/8), 31 markers a lane at most, ends lost."""
    per = l.eighths // 2 if l.eighths % 2 == 0 else l.eighths; n = l.lines // per; f = 2 * l.ch; at = [round(k * l.frames / n / 2) * 2 * f for k in range(n + 1)]
    lanes = [sorted({h.at // 16 for h in l.hits if h.lane == k} | ({t.at // 16 for t in l.traps if r.random() < .5} if k == OTHER else set()))[:31] for k in range(3)]
    near = lambda k, a: any(abs(m * 16 - a // f) < 6 * MS for m in lanes[k])
    return Info(l.frames * f, l.bpm, l.ch, 96 * per, at[:-1], at[1:], [near(0, a) | near(1, a) << 1 for a in at[:-1]], lanes)
