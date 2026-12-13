# MIDI clock rate: half, normal and double time (0.18.0).
# Ports midi_timing() from lib/midicallback.h. The module plays one loop
# step (a 2 PPQN pulse, 96 internal ticks) every `div` MIDI clocks:
# 12 = normal, 24 = half time, 6 = double, 48 = half of half. The SD card
# file midi_clock-half/-double sets the default; MODE + MULT halves it.
# A change waits for the sequencer's bar line (CC 85/87 bar in MIDI clocks)
# where the new pulse grid lines up, then restarts the loop and the bar.
# Checks, for every meter (beats 1..16, units 2/4/8/16) and rate:
#   - the 4-bar realign always lands on a pulse and on a module bar line;
#   - a switch applies on a sequencer bar line, fires a pulse there and
#     restarts the loop at step 0;
#   - how long a switch can wait, in sequencer bars;
#   - the tempo the module plays at.
# Plain Python 3: python midiclock.py
import random
from math import gcd

def bar_ticks(beats, unit):          # lib/break_bar.h: 192 ticks a quarter
    return (4 * 192 // unit) * beats

class Midi:
    def __init__(self, beats, unit, div):
        self.beats, self.unit = beats, unit
        self.target = self.now = div
        self.start()

    def start(self):                 # midi_start()
        self.count = 24 * 16 - 1
        self.phrase_ticks = 0
        self.bar_clock = 0
        self.beat_total = 0
        self.bar_pulses = -1
        self.now = self.target
        self.events = []

    def clock(self, i):              # midi_timing()
        self.count += 1
        ticks = bar_ticks(self.beats, self.unit)
        seq_bar_len = ticks // 8     # the sequencer's bar in MIDI clocks
        seq_bar = self.bar_clock == 0
        self.bar_clock += 1
        if self.bar_clock >= seq_bar_len:
            self.bar_clock = 0
        switched = False
        if self.target != self.now and seq_bar and self.count % self.target == 0:
            self.now = self.target
            self.phrase_ticks = 0
            self.bar_pulses = -1
            switched = True
        phrase = ticks * 4 * self.now // 96   # 4 module bars in MIDI clocks
        realign = self.phrase_ticks == 0
        if realign:
            self.beat_total = -1
        self.phrase_ticks += 1
        if self.phrase_ticks >= phrase:
            self.phrase_ticks = 0
        pulse = self.count % self.now == 0
        if pulse:
            self.beat_total += 1
            self.bar_pulses += 1
        self.events.append((i, seq_bar, switched, realign, pulse,
                            self.beat_total, self.bar_pulses))

def check(beats, unit, default):
    bad = []
    worst = 0
    m = Midi(beats, unit, default)
    ticks = bar_ticks(beats, unit)
    seq_bar_len = ticks // 8
    rng = random.Random(beats * 100 + unit + default)
    asked = None
    rates = [default, default * 2]
    n = seq_bar_len * 64 * 4
    toggles = sorted(rng.sample(range(n // 2), 6))
    for i in range(n):
        if toggles and i == toggles[0]:
            toggles.pop(0)
            m.target = rates[1] if m.target == rates[0] else rates[0]
            asked = i
        m.clock(i)
        _, seq_bar, switched, realign, pulse, bt, bp = m.events[-1]
        if realign and not pulse:
            bad.append(f"realign off the pulse at clock {i}")
        if realign:
            # module bar line: whole module bars of pulses since the switch
            if (bp * 96) % ticks and not switched:
                bad.append(f"realign at {bp} pulses, not a bar line")
        if switched:
            if not seq_bar or not pulse or bt != 0:
                bad.append(f"switch at clock {i}: bar={seq_bar} pulse={pulse} step={bt}")
            worst = max(worst, (i - asked) / seq_bar_len)
            asked = None
    return bad, worst

rates = {6: "double", 12: "normal", 24: "half", 48: "half of half"}
allbad = 0
print("default | toggled  | worst wait (sequencer bars), over all meters")
for default in (6, 12, 24):
    worst = 0
    for unit in (2, 4, 8, 16):
        for beats in range(1, 17):
            bad, w = check(beats, unit, default)
            allbad += len(bad)
            for b in bad[:3]:
                print(f"  {beats}/{unit} {rates[default]}: {b}")
            worst = max(worst, w)
    print(f"{rates[default]:7} | {rates[default*2]:8} | {worst:.1f}")

print("\nwait in 7/8 and 5/4 (sequencer bars until the switch can land):")
for beats, unit in ((4, 4), (5, 4), (7, 8), (7, 16)):
    seq = bar_ticks(beats, unit) // 8
    for d in (6, 12, 24, 48):
        lcm = seq * d // gcd(seq, d)
        print(f"  {beats}/{unit} to {rates[d]:12}: every {lcm // seq} bar(s)")

print("\ntempo: the module plays at sequencer BPM x 12 / div")
for bpm in (85, 170):
    print("  ", bpm, {rates[d]: bpm * 12 // d for d in (6, 12, 24, 48)})
print("\nproblems:", allbad)
