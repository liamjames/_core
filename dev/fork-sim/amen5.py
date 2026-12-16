# WITHDRAWN in 0.20.1: the owner found these loops too repetitive on the
# module. Kept as a record; the firmware no longer has the rebuild.
#
# Model of the Amen knob's odd-meter rebuild (fork 0.20.0), on top of
# amen4.py (0.17.0). Owner request, 15 December 2026: "the Amen knob needs
# to create better grooves for interesting time signatures ... reconstruct
# from the provided sample anywhere after 10 o'clock using a pattern of
# kicks and snares in 2s and 3s and filling the gaps with other random
# samples (closer to leftmost position, closer to the original pattern and
# less per-loop randomness)".
#
# When the bar is not 4/4 (CC 85/87), a beat is whole slices, and the
# sample has kick and snare tags, knob levels from REBUILD_FROM (about 10
# o'clock) up rebuild every bar instead of shuffling the 4/4 original:
#   - the bar's beats are split into groups of 2 and 3 (5 = 2+3, 7 = 2+2+3,
#     6 = 3+3 or 2+2+2 ...). One split per reroll for every bar near 10
#     o'clock; further right, bars take their own split one by one;
#   - each group starts with a hit: kick, snare, kick, snare ... so beat 1
#     is always a kick. Near 10 o'clock the hit is the sample's own kick or
#     snare nearest that spot; further right, any of them;
#   - the other steps are fills: near 10 o'clock the original slice (or the
#     nearest untagged slice when the original is a kick or snare, so hits
#     only fall on group starts); further right, steps one by one become a
#     random untagged slice (hats, ghosts);
#   - per-pass change: at 10 o'clock the loop repeats exactly; further right
#     up to REPICK_MAX fills per bar get a new slice at the start of each
#     pass. The attenuverter's mutations re-pick fills too.
# 4/4, samples without tags and levels below REBUILD_FROM are unchanged
# (amen4.py).
# Run: python amen5.py
import random
from amen4 import meter, loop_len, reroll as reroll4, sl as sl4, M_of

L = 32
REBUILD_FROM = 9          # level at about 10 o'clock (knob ~307 of 1023)
REPICK_MAX = 2            # fills re-picked per bar per pass, fully right
BARS = 32                 # bar seeds kept (loops of up to 32 bars)

def reroll(rng):
    T = reroll4(rng)
    T['gseed'] = [rng.randint(0, 255) for _ in range(BARS)]
    T['gthr'] = [rng.randint(0, 255) for _ in range(BARS)]
    T['fsalt'] = [rng.randint(0, 255) for _ in range(256)]
    return T

def typ(types, i):
    t = types[i] if types and 0 <= i < len(types) else 0
    return t if 0 < t <= 3 else 0

def lvl_at(T_u, lv):
    """has a step/bar with uniform byte T_u changed at level lv?"""
    return lv >= REBUILD_FROM + 1 + T_u * (L - REBUILD_FROM) // 256

def split(beats, seed):
    """groups of 2 and 3 adding up to beats, from an 8-bit seed"""
    if beats <= 3: return [beats]
    out, rem, bit = [], beats, 0
    while rem:
        ok = [c for c in (2, 3) if rem - c == 0 or rem - c >= 2]
        c = ok[(seed >> (bit % 8)) & 1] if len(ok) == 2 else ok[0]
        out.append(c); rem -= c; bit += 1
    return out

def active(M, types, n, lv):
    if lv < REBUILD_FROM or not types: return False
    if M['spb'] == 0 or (M['beats'] == 4 and M.get('den', 4) == 4): return False
    k = any(typ(types, j) & 1 for j in range(n))
    s = any(typ(types, j) & 2 for j in range(n))
    return k and s

def bar_split(T, lv, b, beats):
    seed = T['gseed'][b % BARS] if lvl_at(T['gthr'][b % BARS], lv) else T['gseed'][0]
    return split(beats, seed)

def nearest(types, n, i, want):
    """nearest slice to i whose tag matches want(t)"""
    for d in range(n):
        for j in ((i - d) % n, (i + d) % n):
            if want(typ(types, j)): return j
    return -1

def pick(types, n, h, want):
    """the h-th (0..255 scaled) slice whose tag matches want"""
    c = [j for j in range(n) if want(typ(types, j))]
    return c[(h * len(c)) >> 8] if c else -1

def h8(T, k):
    r = T['reg'][k // 16 % 16]; s = k % 16
    if s: r = ((r << s) | (r >> (16 - s))) & 0xFFFF
    return ((r >> 8) ^ T['fsalt'][k] ^ (k * 151)) & 255

def rebuild(T, lv, i, n, types, M):
    """the slice for loop step i (already wrapped), and its role"""
    spb, beats = M['spb'], M['beats']
    bar = spb * beats
    b, q = divmod(i, bar)
    k = i % 256
    start = 0
    for g, size in enumerate(bar_split(T, lv, b, beats)):
        if q == start * spb:
            want = (lambda t: t & 1) if g % 2 == 0 else (lambda t: t & 2)
            free = lvl_at(T['thu'][k], lv)
            j = pick(types, n, h8(T, k), want) if free else nearest(types, n, i % n, want)
            return j, 'K' if g % 2 == 0 else 'S'
        start += size
    untagged = lambda t: t == 0
    if lvl_at(T['thu'][k], lv):
        j = pick(types, n, h8(T, k), untagged)
        if j >= 0: return j, 'f'
    if typ(types, i % n) == 0: return i % n, '.'
    j = nearest(types, n, i % n, untagged)
    return (j if j >= 0 else i % n), 'f'

def sl(T, lv, step, n, types, M):
    if not active(M, types, n, lv): return sl4(T, lv, step, n, types, M)
    Lp = loop_len(n, M['unit'])
    i = step % Lp
    return rebuild(T, lv, i, n, types, M)[0]

def repicks(lv, bars):
    """fills given a new slice at the start of each pass"""
    if lv <= REBUILD_FROM: return 0
    return (lv - REBUILD_FROM) * REPICK_MAX * bars // (L - REBUILD_FROM)

def pass_start(T, lv, n, types, M, rng):
    """the start of a pass: re-pick some fills (per-loop change)"""
    if not active(M, types, n, lv): return
    Lp = loop_len(n, M['unit']); bars = Lp // (M['spb'] * M['beats'])
    for _ in range(repicks(lv, bars)):
        for _ in range(8):
            i = rng.randrange(Lp)
            if rebuild(T, lv, i, n, types, M)[1] in 'f.':
                if lvl_at(T['thu'][i % 256], lv):
                    T['fsalt'][i % 256] = rng.randint(0, 255); break

def amen_types(n):
    """an Amen-like tagging: 2 bars of 1/16 (32 slices) repeated"""
    bar = [1,0,0,0, 2,0,0,2, 0,2,1,1, 2,0,0,2]
    bar2 = [1,0,1,0, 2,0,0,2, 0,2,1,0, 2,0,0,0]
    pat = bar + bar2
    return [pat[i % 32] for i in range(n)]

if __name__ == "__main__":
    n = 64; types = amen_types(n)
    meters = [(b, d) for b in range(1, 17) for d in (4, 8, 16) if not (b == 4 and d == 4)]
    bad_hit = bad_beat1 = bad_fill = bad_range = bad_44 = bad_nest = 0
    for beats, den in meters:
        st = 48                      # 1/16 slices
        M = M_of(st, beats, den); M['den'] = den
        if M['spb'] == 0: continue
        Lp = loop_len(n, M['unit']); bar = M['spb'] * beats
        for seed in range(20):
            T = reroll(random.Random(seed))
            prev = None
            for lv in range(REBUILD_FROM, L + 1):
                roles = [rebuild(T, lv, i, n, types, M) for i in range(Lp)]
                for i, (j, r) in enumerate(roles):
                    if not 0 <= j < n: bad_range += 1
                    if r == 'K' and not typ(types, j) & 1: bad_hit += 1
                    if r == 'S' and not typ(types, j) & 2: bad_hit += 1
                    if r in 'f.' and typ(types, j) != 0: bad_fill += 1
                    if i % bar == 0 and r != 'K': bad_beat1 += 1
                # nesting: a fill given a new slice keeps one as the knob
                # turns right (a step can still become a group start when
                # its bar takes its own split)
                cur = [(r == 'f', r == '.') for (_, r) in roles]
                if prev: bad_nest += sum(p[0] and c[1] for p, c in zip(prev, cur))
                prev = cur
    # 4/4 is exactly amen4
    M = M_of(48, 4, 4); M['den'] = 4
    for seed in range(5):
        T = reroll(random.Random(seed))
        for lv in range(0, 33):
            for s in range(64):
                if sl(T, lv, s, n, types, M) != sl4(T, lv, s, n, types, M): bad_44 += 1
    print("group starts without the right hit:", bad_hit)
    print("bars whose beat 1 is not a kick:", bad_beat1)
    print("fills playing a kick or snare:", bad_fill)
    print("slices out of range:", bad_range)
    print("4/4 different from 0.17.0:", bad_44)
    print("fills that go back to the original as the knob turns right:", bad_nest)

    # how close to the original, and how much changes per pass
    print("\nknob   level | fills: original or its nearest untagged neighbour | re-picked per bar per pass")
    for pct, lv in ((33, 10), (45, 14), (60, 19), (75, 24), (100, 32)):
        M = M_of(48, 5, 4); M['den'] = 4
        Lp = loop_len(n, M['unit']); bars = Lp // 20
        same = tot = 0
        for seed in range(50):
            T = reroll(random.Random(seed))
            for i in range(Lp):
                j, r = rebuild(T, lv, i, n, types, M)
                if r in 'f.':
                    tot += 1
                    same += j == i or j == nearest(types, n, i, lambda t: t == 0)
        print(" %3d%%   %3d   | %47.0f%% | %.1f" % (pct, lv, 100 * same / tot, repicks(lv, bars) / bars))

    # example bars
    def show(beats, den, lv, seed=3):
        M = M_of(48, beats, den); M['den'] = den
        T = reroll(random.Random(seed)); bar = M['spb'] * beats
        roles = [rebuild(T, lv, i, n, types, M)[1] for i in range(bar * 2)]
        return " | ".join(" ".join("".join(roles[b * bar + g * M['spb']: b * bar + (g + 1) * M['spb']])
                         for g in range(beats)) for b in range(2))
    print("\nexample bars (K kick, S snare, . original fill, f new fill):")
    for beats, den in ((5, 4), (7, 8), (6, 8), (9, 8), (3, 4)):
        print("  %d/%d  10 o'clock: %s" % (beats, den, show(beats, den, 10)))
        print("  %d/%d   2 o'clock: %s" % (beats, den, show(beats, den, 26)))
