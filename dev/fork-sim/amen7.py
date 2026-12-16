# Model of the Amen knob's beat-1 anchor in odd time signatures (fork
# 0.21.0), on top of amen4.py (0.17.0). Owner's choice, 16 December 2026,
# after the 0.20.0 rebuild (amen5.py) was too repetitive: keep the 0.17.0
# AMEN as it is and only make each bar start on a kick.
#
# When the bar is not 4/4 (CC 85/87), a beat is whole slices and AMEN is
# off its original loop (level 1 and up, where the loop is whole bars):
# the first step of every bar plays the slice amen4 picks if it is a kick,
# else the kick slice nearest it (looking back first). Every other step is
# exactly amen4. 4/4, fully left and untagged samples are exactly amen4.
# Run: python amen7.py
import random
from amen3 import L, typ
from amen4 import loop_len, reroll, sl as sl4, M_of

def anchor(j, n, types):
    """the kick nearest slice j, looking back first (j if none)"""
    for d in range(n):
        for c in ((j - d) % n, (j + d) % n):
            if typ(types, c, n) & 1: return c
    return j

def sl(T, lv, step, n, types, M, odd):
    j = sl4(T, lv, step, n, types, M)
    spb, beats = M['spb'], M['beats']
    if not odd or lv == 0 or spb == 0 or types is None: return j
    i = step % loop_len(n, M['unit'])
    if i % (spb * beats): return j
    return j if typ(types, j, n) & 1 else anchor(j, n, types)

def amen_types(n):
    bar = [1,0,0,0, 2,0,0,2, 0,2,1,1, 2,0,0,2]
    bar2 = [1,0,1,0, 2,0,0,2, 0,2,1,0, 2,0,0,0]
    pat = bar + bar2
    return [pat[i % 32] for i in range(n)]

if __name__ == "__main__":
    n = 64; types = amen_types(n)
    bad1 = other = bad44 = rng_bad = changed = bars = 0
    for beats in range(1, 17):
        for den in (4, 8, 16):
            odd = not (beats == 4 and den == 4)
            M = M_of(48, beats, den)
            for seed in range(10):
                T = reroll(random.Random(seed))
                for lv in range(33):
                    Lp = loop_len(n, M['unit'])
                    for s in range(Lp):
                        a, b = sl(T, lv, s, n, types, M, odd), sl4(T, lv, s, n, types, M)
                        if not 0 <= a < n: rng_bad += 1
                        first = M['spb'] and s % (M['spb'] * beats) == 0
                        if odd and lv and first:
                            bars += 1; changed += a != b
                            if not typ(types, a, n) & 1: bad1 += 1
                        elif a != b: other += 1
                        if not odd and a != b: bad44 += 1
    print("bars whose first step is not a kick:", bad1)
    print("other steps different from 0.17.0:", other)
    print("4/4 different from 0.17.0:", bad44)
    print("slices out of range:", rng_bad)
    print("bar starts moved to a kick: %.0f%%" % (100 * changed / bars))
    M = M_of(48, 5, 4); T = reroll(random.Random(3))
    for lv in (1, 9, 19, 32):
        print("5/4 level %2d:" % lv, " ".join(("K" if typ(types, x, n) & 1 else "S" if typ(types, x, n) & 2 else ".") for x in (sl(T, lv, s, n, types, M, True) for s in range(60))))
