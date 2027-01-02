"""The module's own firmware on the desktop (engine.py, drive.c): where does every slice
jump really begin to read the file? (BS-31, BS-32)

  python3 test/module/run.py                     the test, on loops made here
  python3 test/module/run.py --bank DIR --bpm 140 --amen .5 --break 0 [--show]
                                                 one bank folder of an SD card
  --root DIR   the firmware of another checkout

A jump is LATE when it begins more than 3 ms inside a hit, a SKIP is a move of the
read position with no crossfade. The renderer, the timer and the control loop are the
firmware's; only the hardware is not there."""
import argparse
import array
import math
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
MS = 44.1


def build(root, out):
    clang = shutil.which("clang")
    if not clang:
        sys.exit("test/module needs clang")
    subprocess.run([sys.executable, str(HERE / "engine.py"), str(root), str(out)], check=True, stdout=subprocess.DEVNULL)
    lib = ROOT / "lib/core_engine"
    subprocess.run([clang, "-std=gnu11", "-O1", "-fwrapv", "-ffp-contract=off", "-w", f"-I{lib}", f"-I{ROOT / 'lib'}",
                    '-DENGINE="%s"' % (out / "engine.c"),
                    *(["-DSINCE_0_34"] if "seek_late" in (Path(root) / "lib/globals.h").read_text() else []), str(HERE / "drive.c"), str(lib / "card_format.c"),
                    str(ROOT / PCG), "-lm", "-o", str(out / "drive")], check=True)
    return out / "drive"


PCG = "lib/pcg_basic.c"


# --- loops: eight bars of clean 1/8 slices at 140 BPM, as the owner's banks ------------
def strike(kind, rng):
    n = {"K": 9000, "S": 8000, "o": 2500}[kind]
    out = []
    for i in range(n):
        t = i / 44100
        a = min(1, i / 40) * math.exp(-t * {"K": 18, "S": 22, "o": 70}[kind])
        if kind == "K":
            v = math.sin(2 * math.pi * (50 * t + 4 * (1 - math.exp(-t * 40))))
        else:
            v = rng.uniform(-1, 1)
        out.append(a * v * {"K": 24000, "S": 18000, "o": 7000}[kind])
    return out


def make(folder):
    rng = random.Random(1)
    sounds = {k: strike(k, rng) for k in "KSo"}
    bars = ["K.o.S.oo..K.S.o.", "K.o.S.oK.oK.S.o.", "K.K.S.o.o.K.S.oo", "K.oKS.o.K.o.S.S."]
    for slot in range(4):
        f = 44100 * 15 / 140
        n = round(128 * f)
        x = [0.0] * n
        lanes = {"K": [], "S": [], "o": []}
        pattern = "".join(bars[(slot + b * (1 + slot % 2)) % 4] for b in range(8))
        for i, k in enumerate(pattern):
            if k == ".":
                continue
            at = round(i * f / 16) * 16 % n
            if len(lanes[k]) < 31:
                lanes[k].append(at // 16)
            for j, v in enumerate(sounds[k]):
                x[(at + j) % n] += v
        # the card's file: half a second of the loop before and after it
        pad = 22050
        y = x[-pad:] + x + x[:pad]
        data = array.array("h", (max(-32767, min(32767, int(v))) for v in y)).tobytes()
        (folder / f"{slot}.0.wav").write_bytes(
            b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " +
            struct.pack("<IHHIIHH", 16, 1, 1, 44100, 88200, 2, 16) + b"data" + struct.pack("<I", len(data)) + data)
        edges = [round(i * 2 * f) * 2 for i in range(65)]
        kinds = [{"K": 1, "S": 2}.get(pattern[2 * i], 0) for i in range(64)]
        info = struct.pack("<IIHB", 2 * n, 140 | 1 << 13 | 1 << 16, 96, 64)
        info += struct.pack("<64i64i64b", *edges[:-1], *edges[1:], *kinds)
        info += struct.pack("<3H", *(len(lanes[k]) for k in "KSo"))
        for k in "KSo":
            info += struct.pack(f"<{len(lanes[k])}H", *lanes[k])
        (folder / f"{slot}.0.wav.info").write_bytes(info)


def read_info(p):
    d = Path(p).read_bytes()
    n = d[10]
    p = 11 + 9 * n
    c = struct.unpack("<3H", d[p:p + 6])
    marks = struct.unpack(f"<{sum(c)}H", d[p + 6:p + 6 + 2 * sum(c)])
    flags, = struct.unpack("<I", d[4:8])
    bytes_per_frame = 2 * (1 + (flags >> 15 & 1))
    return struct.unpack("<I", d[:4])[0] // bytes_per_frame, bytes_per_frame, {16 * m for m in marks}


def nearest(hits, size, at, lo, hi):
    d = [(h - at + size // 2) % size - size // 2 for h in hits]
    return min((x for x in d if lo <= x <= hi), key=abs, default=None)


def play(drive, folder, out, slot, bpm=140, amen=.5, brk=0, sec=12, seed=1, jitter=0, rune=-1, script="", warm=4, show=False):
    """Counts of one run: jumps, late ones (ms), skips, loop changes, lines to show."""
    o = str(out / f"{slot}_{bpm}_{amen}_{brk}_{seed}_{rune}_{abs(hash(script))}")
    subprocess.run([str(drive), str(folder), str(slot), str(bpm), str(amen), str(brk), ".5", ".5", str(sec), str(seed),
                    str(jitter), o, str(rune), script], check=True)
    infos = {int(p.name.split(".")[0]): read_info(p) for p in Path(folder).glob("*.0.wav.info")}
    size, bpf, _ = infos[slot]
    rows = [tuple(map(int, l.split())) for l in open(o + ".log").read().splitlines()[1:]]
    os.remove(o + ".log")
    os.remove(o + ".pcm")
    r = {"jumps": 0, "late": [], "skips": 0, "changes": 0, "show": []}
    end = last = None
    for t, head, now, off, n, cross, jumped, fin, fout, repeat, phase, level, *_ in rows:
        if head:
            continue
        at, n = off // bpf % size, n // bpf
        if end is not None and t > 44100 * 60 / bpm * warm:
            d = (at - end + size // 2) % size - size // 2
            if last is not None and now != last:
                r["changes"] += 1
            # (straight on; backwards; or a change of speed on a step, a few ms)
            if now != last or (abs(d) > 4 and abs(d + 2 * n) > 8 and abs(d + n) > 8):
                if not cross and not repeat and not fin and not jumped:
                    r["skips"] += 1
                if now != last or abs(d) > 12 * MS:
                    r["jumps"] += 1
                    h = nearest(infos[now][2], size, at, -40 * MS, 50 * MS)
                    if jumped and h is not None and h < -3 * MS:
                        r["late"].append(-h / MS)
                        r["show"].append(f"  slot {slot} beat {t / 44100 * bpm / 60:.2f}: {-h / MS:.1f} ms into a hit")
        end, last = (at + n) % size, now
    return r


CASES = [  # what, settings
    ("AMEN at 12 o'clock", dict(amen=.5)),
    ("AMEN fully right, a clock that wavers", dict(amen=1, jitter=2, seed=3)),
    ("100 BPM", dict(amen=.5, bpm=100)),
    ("174 BPM", dict(amen=.5, bpm=174)),
    ("BREAK at 12 o'clock", dict(brk=.5, seed=2)),
    ("BREAK's visits to another loop", dict(brk=1, rune=8, jitter=1, sec=20, changes=8)),
    ("BREAK fully right with the rolls", dict(brk=1, rune=13)),
    ("TAP's stutter", dict(script="p100@5", sec=16)),
    ("a sample asked for over MIDI", dict(script="q1@6 q2@14 q0@20", changes=8)),
    ("AMEN that jumps on the step", dict(script="j40@4", sec=16)),
    ("the clock stops and starts", dict(script="s@10.5+6.25", warm=17)),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=str(ROOT))
    ap.add_argument("--bank")
    ap.add_argument("--bpm", type=int, default=140)
    ap.add_argument("--amen", type=float, default=.5)
    ap.add_argument("--break", dest="brk", type=float, default=0)
    ap.add_argument("--rune", type=int, default=-1)
    ap.add_argument("--jitter", type=float, default=0)
    ap.add_argument("--seconds", type=float, default=20)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--script", default="")
    ap.add_argument("--show", action="store_true")
    a = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix="module-") as d:
        d = Path(d)
        drive = build(Path(a.root).resolve(), d / "engine")
        if a.bank:
            bank = Path(a.bank)
            cases = [(f"{a.bpm} BPM", dict(amen=a.amen, brk=a.brk, bpm=a.bpm, rune=a.rune, jitter=a.jitter, sec=a.seconds, seed=a.seed, script=a.script))]
        else:
            bank = d / "bank"
            bank.mkdir()
            make(bank)
            cases = CASES
        slots = sorted(int(p.name.split(".")[0]) for p in bank.glob("*.0.wav.info"))
        bad = 0
        with ThreadPoolExecutor(os.cpu_count()) as ex:
            jobs = [(what, kw.pop("changes", 0), [ex.submit(play, drive, bank, d, s, **kw) for s in slots]) for what, kw in cases]
            for what, need, runs in jobs:
                rs = [r.result() for r in runs]
                jumps, skips = sum(r["jumps"] for r in rs), sum(r["skips"] for r in rs)
                late = sorted(x for r in rs for x in r["late"])
                # (1 in 100: a hit that only just misses its own marker)
                changes = sum(r["changes"] for r in rs)
                fail = jumps == 0 or len(late) * 100 > jumps or skips > 0 or changes < need
                bad += fail
                how = f" (median {late[len(late) // 2]:.0f}, most {late[-1]:.0f} ms)" if late else ""
                print(f"{'FAIL' if fail else 'ok  '} {what}: {jumps} jumps, {len(late)} late{how}, {skips} skips"
                      f", {changes} changes of loop")
                if a.show:
                    print("\n".join(x for r in rs for x in r["show"]))
    if bad and not a.bank:
        sys.exit("module: hits are cut at slice jumps")
    print("module: ok" if not a.bank else "")


if __name__ == "__main__":
    main()
