# External clock pulse -> slice mapping in main.c (0.13.3).
# The clock is 2 PPQN, so each pulse is 96 timer ticks; a slice lasts
# splice_trigger ticks. Upstream rounds pulses*96/splice_trigger to the
# nearest slice, so with slices of two pulses (splice_trigger 192) the
# second pulse of each slice already jumps to the next one: the loop runs
# half a slice (one pulse) early. The fork takes the slice the pulse is in,
# with a tolerance just under half a pulse (and under half a slice) for
# splice_trigger values a few ticks off. Plain Python 3: python clockslice.py
import math

def old(total, st):
    return round(total * 96 / st + 1e-9)  # roundf: halves round up

def new(total, st):
    tol = min(st, 96) // 2 - 1
    return (total * 96 + tol) // st

def truth(total, st):
    # the slice whose span holds this pulse
    return (total * 96) // st

print("splice_trigger | pulses 0..9: upstream (round) | fork (floor+tol) | truth")
for st in (48, 64, 96, 192, 384, 190, 194):
    o = [old(t, st) for t in range(10)]
    n = [new(t, st) for t in range(10)]
    tr = [truth(t, st) for t in range(10)]
    flag = "" if n == tr else "  (differs from exact floor)"
    print(f"{st:5d} | {o} | {n} | {tr}{flag}")
