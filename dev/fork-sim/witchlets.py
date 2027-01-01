# The bar from WITCHLETS over MIDI (0.29.0), on what its firmware sends
# (docs/spec-meter-midi.md there): CC 86 bottom number, CC 87 grouping, CC 85
# top number, CC 102 bar of the 4-bar phrase after each downbeat's clock.
# Ports the bar tracking of 0.28.1 (lib/midicallback.h) and of 0.29.0
# (lib/midi_bar.h), and counts the sequencer's downbeats where the module
#   - starts a step of its loop, and
#   - has its own beat 1, the one BREAK keeps clean and AMEN anchors.
# Then BREAK's edits over the groups of a bar, with and without the group rule.
# Plain Python 3: python witchlets.py
import random

def clocks(b, u): return b * 96 // u

# --- 0.28.1: CC 86 = bars per clean downbeat, CC 87 = bottom number, CC 102
# below 64 = unmute; the bar is counted in pulses from Start ---------------
class Old:
    def __init__(self): self.beats, self.unit, self.phrase = 4, 4, 1; self.n = -1; self.pulses = -1
    def cc(self, c, v):
        if c == 85: self.beats = v
        if c == 86: self.phrase = v
        if c == 87 and v in (2, 4, 8, 16): self.unit = v
    def clock(self):
        self.n += 1
        self.step = self.n % 12 == 0
        self.pulses += self.step
    def beat1(self):   # is this clock a clean downbeat?
        bar = 768 // self.unit * self.beats * self.phrase
        return self.step and self.pulses * 96 % bar == 0

class New:
    def __init__(self): self.beats, self.unit = 4, 4; self.wait = 4; self.pos = -1; self.num = 0; self.at = 0
    def cc(self, c, v):
        if c == 86: self.wait = v
        if c == 85:
            was = clocks(self.beats, self.unit)
            self.beats, self.unit = v, self.wait
            if clocks(v, self.wait) != was and self.pos >= 0: self.pos = self.num = 0
        if c == 102:
            if not 0 <= self.pos <= 2: self.pos = 0
            self.num = v - 1
    def clock(self):
        self.pos += 1
        if self.pos >= clocks(self.beats, self.unit): self.pos = 0; self.num = (self.num + 1) % 4
    @property
    def step(self): return self.pos % 12 == 0
    def beat1(self): return self.pos == 0

def play(cls, plan, lose=0, seed=1):
    """plan: [(beats, unit, bits, bars)]; returns downbeats, on a step, on beat 1"""
    rng, m = random.Random(seed), cls()
    downs = on = one = 0
    for k, (b, u, bits, bars) in enumerate(plan):
        for bar in range(bars):
            for t in range(clocks(b, u)):
                start = k == 0 and bar == 0 and t == 0
                sig = bar % 4 == 0 and t == 0
                if start:
                    for c, v in ((86, u), (87, bits), (85, b)): m.cc(c, v)
                if start or not lose or rng.random() >= lose: m.clock()
                if sig and not start:
                    for c, v in ((86, u), (87, bits), (85, b)): m.cc(c, v)
                if t == 0:
                    m.cc(102, bar % 4 + 1)
                    downs += 1; on += m.step; one += m.beat1()
    return downs, on, one

if __name__ == "__main__":
    songs = [("4/4", [(4, 4, 0, 64)]), ("4/4 as 3+3+2", [(4, 4, 3, 64)]),
             ("7/8 as 2+2+3", [(7, 8, 4, 64)]), ("7/8 as 3+2+2", [(7, 8, 1, 64)]),
             ("6/8", [(6, 8, 3, 64)]), ("5/4", [(5, 4, 0, 64)]),
             ("4/4, 7/8, 4/4", [(4, 4, 0, 16), (7, 8, 4, 16), (4, 4, 0, 32)])]
    print("downbeats of the sequencer | on a loop step | on the module's clean beat 1")
    for name, plan in songs:
        for cls in (Old, New):
            d, on, one = play(cls, plan)
            print(f"  {name:14} {'0.28.1' if cls is Old else '0.29.0'} {100*on//d:4d} % {100*one//d:4d} %")
    d, on, one = play(New, [(7, 8, 4, 400)], lose=1 / 500)
    print(f"  7/8, one clock in 500 lost, 0.29.0: {100*on/d:.0f} % {100*one/d:.0f} %")

    # BREAK over 7/8 as 2+2+3 in 1/8 slices: a repeat-type effect, rolled per
    # slice as downbeat.py does, lengths 1 or 2 (1 in 5), refractory 2
    print("\nshare of slices under an edit, 7/8 as 2+2+3")
    for rule in (False, True):
        rng, hit, busy, n = random.Random(4), [0] * 7, 0, 0
        s, bars = 0, 40000
        while s < bars * 7:
            q = s % 7
            c = 0.25 / (8 if q == 0 else 3 if rule and q in (2, 4) else 1)
            if rng.random() < c:
                ln = 2 if rng.random() < 0.2 else 1
                if ln == 2:
                    nx = (q + 1) % 7
                    if nx == 0 and rng.random() < 7 / 8: ln = 1
                    elif rule and nx in (2, 4) and rng.random() < 0.5: ln = 1
                for d in range(ln): hit[(q + d) % 7] += 1
                s += ln + 2
            else: s += 1
        print("  ", "0.29.0" if rule else "0.28.1", " ".join(f"{100*h/bars:3.0f}%" for h in hit), f" all {100*sum(hit)/bars/7:.0f}%")
