# Model of an Amen knob for odd time signatures by splicing (proposed
# 16 December 2026, after the 0.20.0 rebuild in amen5.py was too
# repetitive). On top of amen4.py (0.17.0).
#
# The break is cut into beats (spb slices each). In an odd meter (not 4/4,
# CC 85/87) with whole-slice beats, from about 10 o'clock:
#   - every bar starts with a splice to a beat of the break that opens on a
#     kick: near 10 o'clock the kick-led beat nearest where the loop is, so
#     each bar plays the break from its nearest bar start and runs on (5/4 =
#     a break bar plus one more beat). Further right, any kick-led beat in a
#     window that widens;
#   - further right, more beat boundaries become splices (thresholds per
#     boundary, so turning right only adds splices). A splice jumps to a
#     beat that opens like the one it replaces (kick, snare or neither), so
#     backbeats stay. Chunks are the runs between splices: whole beats of
#     the break with their ghosts and swing;
#   - amen4's step moves (shuffles, kick insertion, jumps) apply on top, at
#     the spliced place;
#   - nothing changes from pass to pass by itself: the attenuverter's
#     mutations re-roll splice targets (12 o'clock locks the loop).
# 4/4, beats that are not whole slices, and the knob left of 10 o'clock are
# exactly amen4.
# Run: python amen6.py
import random
from amen3 import L, typ
from amen4 import loop_len, reroll as reroll4, sl as sl4, M_of, kind, target
from amen3 import kick as kick3

SPLICE_FROM = 9           # about 10 o'clock

def reroll(rng):
    T = reroll4(rng)
    T['sthr'] = [rng.randint(0, 255) for _ in range(256)]   # splice threshold per loop beat
    T['ssalt'] = [rng.randint(0, 255) for _ in range(256)]  # splice target pick per loop beat
    return T

def lvl_at(u, lv):
    return lv >= SPLICE_FROM + 1 + u * (L - SPLICE_FROM) // 256

def active(M, n, lv, odd):
    return odd and lv >= SPLICE_FROM and M['spb'] > 0 and n // M['spb'] >= 2

def lead(types, n, spb, s):
    """what beat s of the break opens on: 1 kick, 2 snare, 0 neither"""
    t = typ(types, s * spb, n)
    return 1 if t & 1 else 2 if t & 2 else 0

def splice_target(T, lv, B, center, NB, n, spb, types, want, bar_start):
    """the break beat a splice at loop beat B jumps to, instead of `center`
    (the plain loop's beat at a bar start, else the beat that would run on)"""
    cands = [s for s in range(NB) if lead(types, n, spb, s) == want]
    if not cands: return center
    def dist(s):
        d = abs(s - center) % NB
        return min(d, NB - d)
    if bar_start and not lvl_at(T['sthr'][B % 256], lv):
        # near 10 o'clock: the nearest kick-led beat, looking back first
        return min(cands, key=lambda s: (dist(s), (center - s) % NB != dist(s)))
    R = max(1, (lv - SPLICE_FROM) * NB // (L - SPLICE_FROM))
    # a splice inside the bar always goes somewhere else
    pool = [s for s in cands if bar_start or s != center]
    if not pool: return center
    near = [s for s in pool if dist(s) <= R] or sorted(pool, key=dist)[:1]
    return near[(T['ssalt'][B % 256] * len(near)) >> 8]

def src_beat(T, lv, B, n, types, M):
    """the break beat played at loop beat B: walk its bar from beat 1"""
    spb, beats = M['spb'], M['beats']
    NB = n // spb
    first = B - B % beats
    cur = None
    for b in range(first, B + 1):
        if b == first:
            cur = splice_target(T, lv, b, b % NB, NB, n, spb, types, 1, True)
        else:
            run_on = (cur + 1) % NB
            if lvl_at(T['sthr'][b % 256], lv):
                cur = splice_target(T, lv, b, run_on, NB, n, spb, types,
                                    lead(types, n, spb, run_on), False)
            else:
                cur = run_on
    return cur

def sl_at(T, lv, i, n, types, M, Lp):
    """amen4's step moves at sample place i"""
    kk = kick3(T, lv, i, n, types)
    if kk >= 0: return kk
    ty = typ(types, i, n); kd = kind(T, lv, i, ty, M)
    if kd == 0: return i
    s = target(T, i, kd, n, M, Lp)
    if not (ty & 1) and types is not None and lv >= T['sn'][i % 256]:
        for d in range(n):
            j = (s + d) % n
            if j != i and typ(types, j, n) & 2: return j
    if s == i and n > 1: s = (i - 1) % n
    return s

def spliced(T, lv, step, n, types, M):
    """the sample place for a loop step, after splicing (no step moves)"""
    Lp = loop_len(n, M['unit'])
    i = step % Lp
    spb = M['spb']
    B, o = divmod(i, spb)
    return src_beat(T, lv, B, n, types, M) * spb + o

def sl(T, lv, step, n, types, M, odd):
    if not active(M, n, lv, odd): return sl4(T, lv, step, n, types, M)
    Lp = loop_len(n, M['unit'])
    return sl_at(T, lv, spliced(T, lv, step, n, types, M), n, types, M, Lp)

def amen_types(n):
    bar = [1,0,0,0, 2,0,0,2, 0,2,1,1, 2,0,0,2]
    bar2 = [1,0,1,0, 2,0,0,2, 0,2,1,0, 2,0,0,0]
    pat = bar + bar2
    return [pat[i % 32] for i in range(n)]

if __name__ == "__main__":
    n = 64; types = amen_types(n)
    meters = [(b, d) for b in range(2, 17) for d in (4, 8, 16) if not (b == 4 and d == 4)]
    bad_beat1 = bad_range = bad_nest = bad_role = bad_44 = 0
    for beats, den in meters:
        M = M_of(48, beats, den)
        if M['spb'] == 0 or n // M['spb'] < 2: continue
        Lp = loop_len(n, M['unit']); spb = M['spb']; bar = spb * beats
        for seed in range(20):
            T = reroll(random.Random(seed))
            for lv in range(SPLICE_FROM, L + 1):
                pl = [spliced(T, lv, s, n, types, M) for s in range(Lp)]
                for s, j in enumerate(pl):
                    if not 0 <= j < n: bad_range += 1
                    if s % bar == 0 and not typ(types, j, n) & 1: bad_beat1 += 1
                    if s % spb == 0 and s % bar:
                        run_on = (pl[s - spb] // spb + 1) % (n // spb)
                        B = s // spb
                        cut = lvl_at(T['sthr'][B % 256], lv)
                        if cut and pl[s] // spb == run_on: bad_nest += 1  # a splice that goes nowhere
                        if cut and lead(types, n, spb, pl[s] // spb) != lead(types, n, spb, run_on): bad_role += 1
                        if not cut and pl[s] // spb != run_on: bad_nest += 1
    for seed in range(5):
        T = reroll(random.Random(seed)); M = M_of(48, 4, 4)
        for lv in range(33):
            for s in range(64):
                if sl(T, lv, s, n, types, M, False) != sl4(T, lv, s, n, types, M): bad_44 += 1
    print("bars whose beat 1 is not a kick:", bad_beat1)
    print("places out of range:", bad_range)
    print("splices that change a beat's opening hit:", bad_role)
    print("splices that go nowhere, or runs that jump:", bad_nest)
    print("4/4 different from 0.17.0:", bad_44)

    # how it plays: beats of the break per bar (5/4 and 7/8, 1/16 slices)
    def show(beats, den, lv, seed=3, bars=4):
        M = M_of(48, beats, den); T = reroll(random.Random(seed)); spb = M['spb']
        out = []
        for b in range(bars):
            out.append(" ".join("%2d" % (spliced(T, lv, (b * beats + p) * spb, n, types, M) // spb) for p in range(beats)))
        return " | ".join(out)
    print("\nbreak beat played on each beat (the break has 16 beats; 0, 4, 8, 12 open on kicks)")
    for beats, den in ((5, 4), (7, 8)):
        for lv, name in ((9, "10 o'clock"), (14, "11 o'clock"), (19, "12 o'clock"), (24, " 2 o'clock"), (32, "fully right")):
            print(" %d/%d %-11s %s" % (beats, den, name, show(beats, den, lv)))

    # variety: distinct bars in the loop, and splices per bar
    print("\n5/4, 64 x 1/16 slices (loop of 3 bars), 50 rerolls")
    print(" level | distinct bars of 3 | splices per bar (beat 1 aside) | steps as the original loop")
    M = M_of(48, 5, 4); Lp = loop_len(n, M['unit']); spb = M['spb']; bar = spb * 5
    for lv in (9, 14, 19, 24, 32):
        d = sp = same = 0
        for seed in range(50):
            T = reroll(random.Random(seed))
            out = [sl(T, lv, s, n, types, M, True) for s in range(Lp)]
            bars = set(tuple(out[b * bar:(b + 1) * bar]) for b in range(Lp // bar)); d += len(bars)
            pl = [spliced(T, lv, s, n, types, M) for s in range(Lp)]
            sp += sum(1 for s in range(spb, Lp, spb) if s % bar and lvl_at(T['sthr'][(s // spb) % 256], lv))
            same += sum(1 for s in range(Lp) if out[s] == s % n)
        print(" %5d | %18.1f | %30.1f | %5.0f%%" % (lv, d / 50, sp / 50 / (Lp // bar), 100 * same / 50 / Lp))
