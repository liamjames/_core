# Clean downbeats (0.14.0, lib/break_bar.h): how often a BREAK effect plays
# on the bar's first slice, before and after. A simplified BREAK knob: each
# slice, each idle effect may start with the same chance; it plays a number
# of slices drawn as the firmware draws them, then rests for a refractory
# period. Plain Python 3: python downbeat.py
import random

BEATS = 4      # break_bar_beats (runtime in the firmware)
PHRASE = 1     # break_bar_phrase
BAR = 192 * BEATS * PHRASE
START_DIVIDE = 8
CROSS_ONE_IN = 8

def repeat_slices(i):  # break_repeat_slices (0.13.0)
    r = random.randint(0, 255); three = i * 5 // 256
    return 3 if r < three else (2 if r < three + 51 else 1)

# (name, first step, length draw); first = 1 for effects starting next slice
EFFECTS = [
    ("tone",     0, lambda i: 2 + int(3 * random.random() ** 2)),   # 2-4 skewed
    ("filter",   0, lambda i: 4 + int(5 * random.random() ** 2)),   # 4-8
    ("pitch",    0, lambda i: 8 + int(25 * random.random() ** 2)),  # 8-32
    ("reverse",  0, lambda i: 1 + int(8 * random.random() ** 2)),   # 1-8
    ("repeat",   0, repeat_slices),
    ("retrig",   0, repeat_slices),
    ("triplet",  1, lambda i: min(2, repeat_slices(i))),
    ("rhythm",   1, lambda i: 1 + int(4 * random.random() ** 2)),   # 1-4
]

def run(st, fix, intensity=200, chance=0.06, bars=4000):
    per_bar = BAR // st
    n = bars * per_bar
    busy = [0] * n       # effects sounding on each slice
    state = {e[0]: 0 for e in EFFECTS}   # slices until free (incl. rest)
    def down(s): return s % per_bar == 0
    for s in range(n):
        for name, first, draw in EFFECTS:
            if state[name] > 0:
                state[name] -= 1
                continue
            c = chance
            if fix and down(s + first): c /= START_DIVIDE
            if random.random() >= c: continue
            length = draw(intensity)
            if fix:
                for d in range(1, length):
                    if down(s + first + d):
                        if random.randrange(CROSS_ONE_IN) != 0: length = d
                        break
            for k in range(first, first + length):
                if s + k < n: busy[s + k] += 1
            state[name] = first + length + 2   # a short rest
    downs = [busy[s] for s in range(n) if down(s)]
    others = [busy[s] for s in range(n) if not down(s)]
    clean = sum(1 for b in downs if b == 0) / len(downs)
    return clean, sum(downs) / len(downs), sum(others) / len(others)

random.seed(3)
print("slice ticks | downbeats with no effect | effects per downbeat | per other slice")
for st in (96, 192):
    for fix in (False, True):
        c, d, o = run(st, fix)
        print(f"  {st:3d} {'0.14.0' if fix else '0.13.3'} | {c*100:5.1f} % | {d:4.2f} | {o:4.2f}")
