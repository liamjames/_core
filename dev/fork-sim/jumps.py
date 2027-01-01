"""How much of each hit is left where the module jumps (BS-31): runs
dev/fork-sim/jumps.c (the firmware's own AMEN and BREAK, with the audio core's
blocks, fades and 28 ms read-ahead) on real loops.

  python3 dev/fork-sim/jumps.py LOOP.wav ...            (LOOP.wav.info beside it)
  python3 dev/fork-sim/jumps.py --out DIR LOOP.wav ...  also sound files

Columns: pieces that begin on a marked hit; how far into the hit the sound begins
(median, worst); the hit's first 15 ms against the file (dB, median); pieces after
which the next hit of the loop is heard to begin and is cut off, and for how long.
"""
import array, math, struct, subprocess, sys, tempfile, wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HOW = {'0.30.0 (AMEN only)': (0, 1), '0.33.1': (0, 0), '0.33.2': (1, 0)}


def hits(info):
    d = Path(info).read_bytes(); n = d[10]; p = 11 + 9 * n; c = struct.unpack('<3H', d[p:p + 6])
    m = struct.unpack(f'<{sum(c)}H', d[p + 6:p + 6 + 2 * sum(c)])
    return struct.unpack('<I', d[:4])[0] / 88.2, sorted({x * 16 / 44.1 for x in m})


def near(hit, size, t, lo, hi):
    """The marked hit from `t` + lo to `t` + hi ms, as its distance from t, or None."""
    d = [((h - t + size / 2) % size) - size / 2 for h in hit]; d = [x for x in d if lo <= x <= hi]
    return min(d, key=abs) if d else None


def power(x): return sum(v * v for v in x) / max(1, len(x))


def run(exe, wav, bpm, amen, brk, how, bars=32):
    out = Path(tempfile.mkdtemp()) / 'o'
    r = subprocess.run([exe, wav + '.info', wav, str(bpm), str(amen), str(brk), str(bars), *map(str, HOW[how]), str(out)], capture_output=True, text=True, check=True)
    y = array.array('f'); y.frombytes(out.read_bytes())
    return [tuple(map(float, l.split())) for l in r.stdout.splitlines()], y


if __name__ == '__main__':
    args = sys.argv[1:]; folder = None
    if '--out' in args: i = args.index('--out'); folder = Path(args[i + 1]); del args[i:i + 2]; folder.mkdir(parents=True, exist_ok=True)
    exe = str(Path(tempfile.mkdtemp()) / 'jumps')
    subprocess.run(['cc', '-std=gnu11', '-O2', '-w', '-I' + str(ROOT / 'lib'), str(ROOT / 'dev/fork-sim/jumps.c'), '-o', exe, '-lm'], check=True)
    for bpm in (140, 120, 100):
        for amen, brk in ((8, -1), (16, -1), (32, -1), (16, 128)):
            for how in HOW:
                if how.startswith('0.30') and brk >= 0: continue
                late, loss, stray, n = [], [], [], 0
                for wav in args:
                    size, hit = hits(wav + '.info'); w = wave.open(wav); w.setpos(22050); x = array.array('h'); x.frombytes(w.readframes(w.getnframes() - 44100)); N = len(x)
                    jumps, y = run(exe, wav, bpm, amen, brk, how); f = bpm / (struct.unpack('<I', Path(wav + '.info').read_bytes()[4:8])[0] & 511)
                    for t, new, old, note, vol in jumps:
                        if note: continue
                        d = near(hit, size, new, -45, 45)
                        if d is not None:
                            n += 1; late.append(max(0, -d)); k = int(15 * 44.1 * f); a = int((new + d) * 44.1)
                            want = power([x[(a + i) % N] for i in range(k)]); o = int((t + d / f) * 44.1); got = y[max(0, o):o + int(k / f)]
                            if o >= 0 and want > 1e4 and len(got): loss.append(10 * math.log10((power(got) + 1) / want))
                        e = near(hit, size, old, -45, 0)
                        if e is not None: stray.append(-e)
                    if folder and bpm == 140 and amen == 16:
                        m = max(1, max(map(abs, y)) / 32000)
                        with wave.open(str(folder / f"{Path(wav).stem} {how.split()[0]} AMEN {amen} BREAK {brk}.wav"), 'w') as o: o.setparams((1, 2, 44100, 0, 'NONE', '')); o.writeframes(array.array('h', [int(v / m) for v in y]).tobytes())
                mid = lambda v: sorted(v)[len(v) // 2] if v else 0
                clipped = sum(v > 3 for v in late)
                print(f'{bpm} BPM, AMEN {amen}, BREAK {brk}, {how}: {n} pieces on a hit, {100 * clipped // max(1, n)}% begin more than 3 ms into it (median {mid(late):.0f} ms, worst {max(late):.0f}); first 15 ms {mid(loss):+.1f} dB; '
                      f'the next hit begins and is cut {len(stray)} times (median {mid(stray):.0f} ms)')
