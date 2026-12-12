# Lengths (in slices) of the repeat-type BREAK edits, 0.12.0 against 0.13.0.
# Beat repeat (7), retriggers (13, 14), extreme retrigger bursts and the
# triplet repeat (5). Ports the integer maths of lib/break_knob.h and
# lib/sdcard_startup.h. Plain Python 3: python replen.py
import random

N = 200000
POS = [("10 o'clock", 0), ("12 o'clock", 73), ("2 o'clock", 146), ("fully right", 256)]

def lerp(i, a, b): return a + (b - a) * i // 256
def rnd(lo, hi): return random.randint(lo, hi)
def chance(i, a, b): return rnd(0, 255) < lerp(i, a, b)
def skew(lo, hi):
    if hi < lo: hi = lo
    u = rnd(0, 255)
    return lo + (((hi - lo + 1) * u * u) >> 16)

# 0.12.0
def old_beatrepeat(i): return skew(lerp(i, 1, 2), lerp(i, 2, 8))
def old_retrig(i): return skew(lerp(i, 2, 4), lerp(i, 4, 12))
def old_extreme(i): return 2 if chance(i, 64, 192) else 1
def old_triplet(i): return 2 if chance(i, 110, 200) else 1

# 0.13.0: break_repeat_slices()
def repeat_slices(i):
    r = rnd(0, 255)
    three = lerp(i, 0, 5)
    if r < three: return 3
    if r < three + 51: return 2
    return 1
def new_beatrepeat(i): return repeat_slices(i)
def new_retrig(i):
    # slower jungle rolls keep an extra slice, gone by 2 o'clock
    return repeat_slices(i) + (1 if chance(i, 256, -192) else 0)
def new_extreme(i): return min(2, repeat_slices(i))
def new_triplet(i): return min(2, repeat_slices(i))

def dist(f, i):
    c = {}
    for _ in range(N):
        n = f(i)
        c[n] = c.get(n, 0) + 1
    mean = sum(k * v for k, v in c.items()) / N
    one = c.get(1, 0) / N * 100
    two = c.get(2, 0) / N * 100
    more = sum(v for k, v in c.items() if k > 2) / N * 100
    return f"mean {mean:4.2f}  1:{one:3.0f}%  2:{two:3.0f}%  >2:{more:4.1f}%  max {max(c)}"

random.seed(1)
for name, old, new in [("beat repeat", old_beatrepeat, new_beatrepeat),
                       ("retrigger", old_retrig, new_retrig),
                       ("extreme burst", old_extreme, new_extreme),
                       ("triplet repeat", old_triplet, new_triplet)]:
    print(name)
    for label, i in POS:
        print(f"  {label:12s} 0.12.0 {dist(old, i)}")
        print(f"  {'':12s} 0.13.0 {dist(new, i)}")
