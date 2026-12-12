# Model of lib/amen_turing.h since fork 0.17.0: the Amen loop follows the
# bar set by CC 85 (beats, break_bar_beats) and CC 87 (beat unit,
# break_bar_unit: 4 = quarter, 8 = eighth). Builds on amen3.py (0.8.0).
#
#   - loop length: the most whole bars that fit in the sample (at least one
#     bar), so the loop is always divisible by the bar. In 4/4 it is the
#     sample's own length whenever the sample is whole bars;
#   - shuffle moves read the meter: the other half of the beat, the same
#     spot one beat away (beats paired 0-1, 2-3, ..., the odd last beat with
#     the one before), half a bar away (beats/2 beats on, within the bar);
#   - change thresholds come from the step's place in its bar (bar
#     downbeats and beats change last), not from its index in the sample.
# In 4/4 with 1/16 slices every move and threshold class is what 0.8.0 had.
# Run: python amen4.py
import math, random
from amen3 import L, KS, SF, SR, KICK_FROM, NEAR_KINDS, typ, kick as kick3

def meter(st, beats, den=4):
    """(steps per beat or 0, smallest whole-bar loop in steps or 0)"""
    if st <= 0: return 0, 0
    bt = 768 * beats // den          # bar in timer ticks (192 per quarter)
    unit = bt // math.gcd(bt, st)
    if unit > 256: unit = 0
    beat = 768 // den
    spb = beat // st if beat % st == 0 else 0
    return spb, unit

def loop_len(n, unit):
    if unit == 0 or n == 0: return n
    return (n // unit) * unit if n >= unit else unit

def reroll(rng):
    r = rng.randint(1, 65535); reg = []
    for b in range(16):
        reg.append(r)
        for _ in range(rng.randint(0, 2)): r ^= 1 << rng.randint(0, 15)
    T = dict(reg=reg, thu=[], farx=[], near=[], sn=[], salt=[0]*256, kd=[], kr=[], ki=[])
    for i in range(256):
        T['thu'].append(rng.randint(0, 255)); T['farx'].append(rng.randint(2, 20))
        T['near'].append(rng.randint(0, NEAR_KINDS-1)); T['sn'].append(rng.randint(SF+1, SF+SR))
        T['kd'].append(rng.randint(KICK_FROM, 26)); T['kr'].append(rng.randint(KICK_FROM+4, 26)); T['ki'].append(rng.randint(2, 4))
    return T

def place(i, M):
    """position of loop step i in its bar (0 = downbeat); in the whole-bar
    loop unit when a bar is not whole steps; i if unknown"""
    spb, beats = M['spb'], M['beats']
    if spb: return i % (spb * beats)
    return i % M['unit'] if M['unit'] else i

def thr(T, i, M):
    q = place(i, M)
    lo = 12 if q % 4 == 0 else 4 if q % 2 == 0 else 1
    return lo + T['thu'][i % 256] * (L + 1 - lo) // 256

def kind(T, lv, i, ty, M):
    if lv == 0: return 0
    if ty & 1: lv -= KS
    t = thr(T, i, M)
    if lv <= 0 or lv < t: return 0
    return 2 if lv >= t + T['farx'][i % 256] else 1

def near_target(i, nk, M, Lp, n=None):
    if n is None: n = Lp
    spb, beats = M['spb'], M['beats']
    if nk == 2: return (i - 1) % Lp
    if nk == 3: return (i + 1) % Lp
    if nk == 6: return (i - 2) % Lp
    if spb == 0:   # slices that don't divide a beat: the 0.8.0 moves
        x = {0: 2, 1: 2, 4: 4, 5: 8}[nk]
        return (i ^ x) if (i ^ x) < n else (i - x) % n
    bar = spb * beats
    b0 = i - i % bar; q = i % bar; beat, p = divmod(q, spb)
    if nk <= 1 and spb >= 2:  # the other half of the beat
        return b0 + beat * spb + (p + spb // 2) % spb
    if nk <= 1 or nk == 4:    # the same spot one beat away
        if beats < 2: return b0 + (q + 1) % bar
        ob = beat ^ 1 if (beat ^ 1) < beats else beat - 1
        return b0 + ob * spb + p
    # nk == 5: the same spot half a bar away
    if beats < 2: return b0 + (q + 1) % bar
    ob = (beat + beats // 2) % beats
    return b0 + ob * spb + p

def target(T, i, kd, n, M, Lp):
    k = i % 256
    if kd == 2:
        r = T['reg'][k // 16]; s = k % 16
        if s: r = ((r << s) | (r >> (16 - s))) & 0xFFFF
        return ((((r >> 8) ^ T['salt'][k]) & 255) * n) >> 8
    return near_target(i, T['near'][k], M, Lp, n) % n

def sl(T, lv, step, n, types, M):
    Lp = loop_len(n, M['unit'])
    i = step % Lp
    if i >= n: i %= n   # a bar longer than the sample: start again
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

def M_of(st, beats, den=4):
    spb, unit = meter(st, beats, den)
    return dict(spb=spb, unit=unit, beats=beats)

if __name__ == "__main__":
    # 1. 4/4 with 1/16 slices: same moves and threshold classes as 0.8.0
    M = M_of(48, 4)
    for i in range(64):
        q = i % 16
        assert (12 if q % 4 == 0 else 4 if q % 2 == 0 else 1) == (12 if i % 4 == 0 else 4 if i % 2 == 0 else 1)
        for nk, x in ((0, 2), (1, 2), (4, 4), (5, 8)):
            assert near_target(i, nk, M, 64) == i ^ x, (i, nk)
    print("4/4, 1/16 slices: moves and thresholds as 0.8.0")
    # 2. loop lengths
    print("loop length in slices (n = sample slices)")
    print(" bar  | 16 x 1/4 | 32 x 1/8 | 64 x 1/16 | 8 x 1/4")
    for beats, den in [(b, 4) for b in range(1, 17)] + [(5, 8), (7, 8), (9, 8), (11, 8), (13, 16), (3, 2)]:
        row = []
        for st, n in ((192, 16), (96, 32), (48, 64), (192, 8)):
            Lp = loop_len(n, meter(st, beats, den)[1]); row.append(Lp)
            assert (Lp * st) % (768 * beats // den) == 0
        print(" %2d/%-2d| %8d | %8d | %9d | %7d" % (beats, den, *row))
    # 3. invariants for every meter: moves stay in their bar, targets in
    #    range, nesting, the loop repeats every Lp steps
    bad_bar = bad_range = bad_nest = 0
    for beats, den in [(b, d) for b in range(1, 17) for d in (2, 4, 8, 16)]:
        for st in (24, 48, 64, 96, 192, 384):
            M = M_of(st, beats, den)
            if 768 * beats % den: continue
            for n in (4, 8, 12, 16, 24, 32, 48, 64):
                Lp = loop_len(n, M['unit'])
                types = [random.Random(n + beats).randint(0, 3) for _ in range(n)]
                for seed in range(3):
                    T = reroll(random.Random(seed * 100 + beats))
                    if M['spb']:
                        bar = M['spb'] * beats
                        for i in range(min(Lp, n)):
                            for nk in (0, 1, 4, 5):
                                t = near_target(i, nk, M, Lp, n)
                                if t // bar != i // bar: bad_bar += 1
                    prev = [False] * Lp
                    for lv in range(0, 33):
                        loop = [sl(T, lv, s, n, types, M) for s in range(2 * Lp)]
                        bad_range += sum(not 0 <= v < n for v in loop)
                        assert loop[:Lp] == loop[Lp:]
                        cur = [sl(T, lv, s, n, None, M) != (s % Lp) % n for s in range(Lp)]
                        bad_nest += sum(p and not c for p, c in zip(prev, cur)); prev = cur
    print("moves leaving their bar:", bad_bar)
    print("slices out of range:", bad_range)
    print("nesting violations:", bad_nest)
    # 4. how much changes at each knob position, 4/4 against 5/4 (1/16)
    print("changed steps per bar, 64 x 1/16 slices, untagged")
    for beats, den in ((4, 4), (5, 4), (7, 8)):
        M = M_of(48, beats, den); n = 64; Lp = loop_len(n, M['unit']); bars = Lp // (16 * beats // den)
        out = []
        for pct in (10, 25, 50, 75, 100):
            lv = 0 if int(pct * 1023 / 100) < 57 else min(32, 1 + (int(pct * 1023 / 100) - 57) * 32 // (1024 - 57))
            c = 0
            for s in range(200):
                T = reroll(random.Random(s))
                c += sum(sl(T, lv, i, n, None, M) != i for i in range(Lp))
            out.append(c / 200 / bars)
        print("  %d/%d (loop %d = %d bars): " % (beats, den, Lp, bars) + "  ".join("%d%%:%4.1f" % (p, v) for p, v in zip((10, 25, 50, 75, 100), out)))
