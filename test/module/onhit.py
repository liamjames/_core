"""What changes with a hit has to change before it sounds (0.34.1, BS-35 to BS-39).

  python3 test/module/onhit.py [--root DIR] [--only colour|mute|trig|older|tunnel]

The firmware on the desktop, as run.py. The file is read 28 ms ahead, so a hit is
rendered that long before its step: whatever is switched on the step comes late.

  colour  BREAK's colour effects are on for the first hit of a fill, off for the next one
  mute    a slice mute (CC 102) starts and ends with a whole hit
  trig    every kick that is heard gives a trigger, in fast rolls too
  older   the older AMEN and BREAK keep one timing: on the clock or after it, not both
  tunnel  the slice tunnel on loops, and in bars, that AMEN and BREAK cannot read"""
import argparse
import struct
import sys
import tempfile
from collections import namedtuple
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import subprocess

import run as M

MS = 44.1
BPM = 140
BEAT = 44100 * 60 / BPM
Row = namedtuple("Row", "t head slot off n cross jumped fin fout repeat phase level fx mute hits late phrase")
COLOUR = {0: 2, 1: 1, 2: 3, 3: 12, 6: 6}  # BREAK slot: its effect (fx_active)


def marks(info):
    """(frames in the loop, kicks, all marked hits)"""
    d = Path(info).read_bytes()
    o = 11 + 9 * d[10]
    c = struct.unpack("<3H", d[o:o + 6])
    m = [16 * x for x in struct.unpack(f"<{sum(c)}H", d[o + 6:o + 6 + 2 * sum(c)])]
    return struct.unpack("<I", d[:4])[0] // 2, m[:c[0]], m


def unmark(src, dst):
    """The same loops with every hit in the "other" lane: not for the phrase player."""
    dst.mkdir()
    for p in src.iterdir():
        d = p.read_bytes()
        if p.suffix == ".info":
            o = 11 + 9 * d[10]
            m = sorted(x // 16 for x in marks(p)[2])[:31]
            d = d[:o] + struct.pack(f"<3H{len(m)}H", 0, 0, len(m), *m)
        (dst / p.name).write_bytes(d)


class Player:
    def __init__(self, root, d):
        self.d, self.drive, self.n = d, M.build(root, d / "engine"), 0
        self.bank, self.plain = d / "bank", d / "plain"
        self.bank.mkdir()
        M.make(self.bank)
        unmark(self.bank, self.plain)
        self.marks = {int(p.name.split(".")[0]): marks(p) for p in self.bank.glob("*.info")}

    def __call__(self, name, bank=None, slot=0, amen=.5, brk=0, sec=24, seed=1, jitter=0, rune=-1, script=""):
        o = str(self.d / name)
        r = subprocess.run([str(self.drive), str(bank or self.bank), str(slot), str(BPM), str(amen), str(brk), ".5", ".5",
                            str(sec), str(seed), str(jitter), o, str(rune), script])
        if r.returncode:  # (a division by zero stops it here; on the module it does not)
            return None
        rows = [Row(*map(int, l.split())) for l in open(o + ".log").read().splitlines()[1:]]
        os.remove(o + ".log")
        os.remove(o + ".pcm")
        return [r for r in rows if not r.head]

    def attacks(self, rows, kicks=False):
        """(frame it is rendered at, index of its block) of every hit that is read"""
        out = []
        for i, r in enumerate(rows):
            size, k, every = self.marks[r.slot]
            n = r.n // 2
            for m in (k if kicks else every) if n > 0 else ():
                at = (m - r.off // 2) % size
                if at < n:
                    out.append((r.t + at * 441 / n, i))
        return sorted(out)


def result(ok, what):
    return ok, what


def colour(play, slot, brk, loop):
    """Each change next to a hit, on an 1/8: is it made before the hit, and not long before?"""
    rows = play(f"c{slot}{brk}{loop}", slot=loop, brk=brk, sec=40, rune=slot)
    hits, late, early, n = play.attacks(rows), 0, 0, 0
    for i in range(1, len(rows)):
        if not (rows[i].fx ^ rows[i - 1].fx) >> COLOUR[slot] & 1:
            continue
        t = rows[i].t
        line = round((t + 28 * MS) / (BEAT / 2)) * BEAT / 2 - 24 * MS
        near = [x for x in hits if abs(x[0] - line) < 20 * MS]
        if near:
            a, block = min(near, key=lambda x: abs(x[0] - line))
            n += 1
            late += block < i
            early += a - t > 32 * MS
    return n, late, early


def mute(play, bank, amen, brk, loop, when):
    """CC 102 `when` beats from the beat: muted and unmuted hits are so from their start."""
    on, off = list(range(6, 46, 8)), list(range(10, 50, 8))
    script = " ".join(f"m1@{a + when:.3f} m0@{b + when:.3f}" for a, b in zip(on, off))
    k = f"m{bank.name}{amen}{brk}{loop}{when}"
    rows = play(k, bank=bank, slot=loop, amen=amen, brk=brk, sec=23, script=script)
    hits, late, early, n = play.attacks(rows), 0, 0, 0
    for i in range(1, len(rows)):
        if rows[i].mute == rows[i - 1].mute:
            continue
        n += 1
        line = round(rows[i].t / (2 * BEAT)) * 2 * BEAT
        # the hit struck on the beat: about 28 ms before it, or right on it
        near = [x for x in hits if -32 * MS < x[0] - line < 14 * MS]
        if near:
            a, block = near[0]
            # (steps that sound late: with the jump)
            late += block < i and not (rows[i].late and rows[i].jumped)
            early += a - rows[i].t > 32 * MS
    return n - 10 if n != 10 else 0, late, early


def trig(play, rune, loop, seed):
    """Kicks heard for 20 ms or more; those with no trigger within 60 ms; triggers with no kick"""
    rows = play(f"t{rune}{loop}{seed}", slot=loop, brk=1, sec=40, rune=rune, seed=seed)
    fires = [b.t for a, b in zip(rows, rows[1:]) if a.hits != b.hits]
    every = play.attacks(rows, True)
    good = [t for t, i in every if i + 2 < len(rows) and not rows[i + 1].jumped and not rows[i + 2].jumped
            and rows[i].level >= 300 and (rows[i + 1].off > rows[i].off or rows[i + 1].off < 9000)]  # (not backwards)
    missed = sum(not any(0 <= f - t <= 60 * MS for f in fires) for t in good)
    false = sum(not any(-5 * MS <= f - t <= 60 * MS for t, _ in every) for f in fires)
    return len(good), missed, false


def older(play, loop, amen, brk, script=""):
    """How often the steps go from on time to late, or back"""
    rows = play(f"o{loop}{amen}{brk}{len(script)}", bank=play.plain, slot=loop, amen=amen, brk=brk, sec=40, script=script)
    if rows is None:
        return 99, False
    return sum(a.late != b.late for a, b in zip(rows, rows[1:])), any(r.phrase for r in rows)


def tunnel(play, bank, seed, script):
    """Does the phrase player ever take over? None: the firmware stopped"""
    rows = play(f"v{bank.name}{seed}{len(script)}", bank=bank, amen=.3, brk=.7, sec=40, rune=8, seed=seed, script=script)
    if rows is None:
        return None
    return sum(b.phrase > a.phrase for a, b in zip(rows, rows[1:])), sum(a.slot != b.slot for a, b in zip(rows, rows[1:]))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=str(M.ROOT))
    ap.add_argument("--only", choices=["colour", "mute", "trig", "older", "tunnel"])
    a = ap.parse_args()
    bad = 0

    def say(ok, what):
        nonlocal bad
        bad += not ok
        print(("ok   " if ok else "FAIL ") + what, flush=True)

    with tempfile.TemporaryDirectory(prefix="onhit-") as d, ThreadPoolExecutor(os.cpu_count()) as ex:
        play = Player(Path(a.root).resolve(), Path(d))
        do = lambda f, jobs: list(ex.map(lambda j: f(play, *j), jobs))
        both = lambda rs: [sum(x) for x in zip(*rs)]
        if a.only in (None, "colour"):
            for slot in COLOUR:
                n, late, early = both(do(colour, [(slot, b, l) for b in (.5, .8) for l in (0, 1)]))
                say(n > 20 and late == 0 and early == 0,
                    f"colour: BREAK {slot}: {n} changes at a hit, {late} after it, {early} long before")
        if a.only in (None, "mute"):
            for what, bank, knobs in (("AMEN and BREAK left", play.bank, (0, 0)), ("AMEN at 12", play.bank, (.5, 0)),
                                      ("BREAK at 12", play.bank, (.5, .5)), ("the older AMEN", play.plain, (.5, 0))):
                wrong, late, early = both(do(mute, [(bank, *knobs, l, -w) for l in (0, 1, 2) for w in (.25, .13)]))
                say(wrong == late == early == 0,
                    f"mute: {what}: 60 mutes and unmutes sent early, {wrong} not done, {late} after the hit, {early} long before")
        if a.only in (None, "trig"):
            for rune in (-1, 5, 7, 9, 12, 13, 14):
                n, missed, false = both(do(trig, [(rune, l, s) for l in (0, 1, 2) for s in (1, 2)]))
                say(n > 100 and missed * 100 <= n and false == 0,
                    f"trig: BREAK right, {'all effects' if rune < 0 else f'rune {rune}'}: {n} kicks, {missed} without a trigger, {false} triggers without a kick")
        if a.only in (None, "older"):
            for what, k in (("AMEN and BREAK left", (0, 0)), ("AMEN at 10 o'clock", (.3, 0)), ("AMEN at 12", (.5, 0)),
                            ("AMEN right", (1, 0)), ("BREAK at 12", (0, .5)), ("both", (.3, .5)),
                            ("random jumps", (0, 0, "j10@1"))):
                rs = do(older, [(l, *k) for l in (0, 1, 2)])
                n = max(r[0] for r in rs)
                say(n <= 1 and not any(r[1] for r in rs), f"older: {what}: the timing changes {n} times in 40 s")
        if a.only in (None, "tunnel"):
            for what, bank, script in (("loops without kick or snare marks", play.plain, ""),
                                       ("bars of 4/3", play.bank, "g4/3@0"), ("bars of 7/6", play.bank, "g7/6@0")):
                rs = do(tunnel, [(bank, s, script) for s in (1, 2, 3)])
                stop = sum(r is None for r in rs)
                over, visits = both([r for r in rs if r] or [(0, 0)])
                say(stop == 0 and over == 0 and visits > 0,
                    f"tunnel: {what}: {stop} of 3 runs stopped by a division by zero, the phrase player came on {over} times, {visits} changes of loop")
    if bad:
        sys.exit("module: what changes with a hit comes late")
    print("onhit: ok")


if __name__ == "__main__":
    main()
