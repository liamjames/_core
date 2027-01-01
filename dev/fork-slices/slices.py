#!/usr/bin/env python3
"""Clean 1/8 slices for loops already on an Ectocore card (Ectocore fork).

    python slices.py check  BANK_FOLDER            what sits close to each cut
    python slices.py make   BANK_FOLDER NEW_FOLDER copies with clean 1/8 slices

The firmware jumps about one audio block (10 ms) before a slice's line and
plays that much of the file from before the line, so a clean slice needs the
last moments before its line free of strikes. In loops with loose hats, a
hat or ghost hit often starts 5 to 20 ms before a kick or snare on the line:
cut there, its first moment is heard twice, or alone. `make` takes such a
strike's first moment away, lets the sound before it ring on to the line
instead, and leaves everything else bit for bit as it was. A strike with
nothing on the line after it is moved onto the line.

The slices are even (splice_trigger 96, fixed), so they stay locked to the
clock, which uneven ones do not (splice_variable). Each slice's type says what
starts it. The source folder is only read. Needs Python 3.8 and numpy.
"""
import argparse, json, hashlib, shutil, struct, sys, wave
from pathlib import Path
import numpy as np

RATE = 44100
MS = RATE / 1000
NEAR, FAR = 5, 28       # ms before a line in which a strike spoils the cut; closer, it is part of the hit
Q = 44                  # 1 ms


class Info:
    def __init__(s, d):
        s.size, s.flags, s.splice = struct.unpack_from('<IIH', d); n = s.n = d[10]
        s.start = struct.unpack_from(f'<{n}i', d, 11); s.stop = struct.unpack_from(f'<{n}i', d, 11 + 4 * n)
        s.types = list(d[11 + 8 * n:11 + 9 * n]); p = 11 + 9 * n
        c = struct.unpack_from('<HHH', d, p); m = struct.unpack_from(f'<{sum(c)}H', d, p + 6)
        s.lanes = [list(m[:c[0]]), list(m[c[0]:c[0] + c[1]]), list(m[c[0] + c[1]:])]
        s.bpm = s.flags & 511; s.one_shot = s.flags >> 12 & 1; s.ch = (s.flags >> 15 & 1) + 1

    def pack(s):
        n = len(s.start); c = [len(l) for l in s.lanes]
        return (struct.pack('<IIHB', s.size, s.flags, s.splice, n) + struct.pack(f'<{n}i', *s.start) + struct.pack(f'<{n}i', *s.stop)
                + bytes(s.types) + struct.pack('<HHH', *c) + struct.pack(f'<{sum(c)}H', *sum(s.lanes, [])))


def read(path):
    w = wave.open(str(path)); assert w.getsampwidth() == 2 and w.getframerate() == RATE, f'{path}: not 16 bit 44.1 kHz'
    x = np.frombuffer(w.readframes(w.getnframes()), '<i2').reshape(-1, w.getnchannels())
    i = Info(Path(str(path) + '.info').read_bytes()); body = i.size // (2 * i.ch); pad = (len(x) - body) // 2
    assert i.ch == x.shape[1] and pad >= 0, f'{path}: the .info does not fit'
    return i, x[pad:pad + body].copy(), pad


def edge(x):
    """per frame, the sound with its lows taken down: attacks stand out"""
    m = x.astype(float).mean(1) / 32768; d = m - np.roll(m, 1); return d - np.roll(d, 1), m


def power(v, a, n):
    """n steps of 1 ms from frame a, in dB, round the loop's end"""
    k = (np.arange(n * Q) + a) % len(v); return 10 * np.log10((v[k] ** 2).reshape(n, Q).mean(1) + 1e-10)


def strikes(e, m, line, top):
    """Starts of strikes close before the line, in ms; loudness against the loop's"""
    n = int(FAR) + 1; h = power(e, line - (n + 8) * Q, n + 8 + 3); l = power(m, line - (n + 8) * Q, n + 8 + 3); out = []
    for k in range(8, n + 8 - int(NEAR) + 1):
        if h[k:k + 3].max() - h[k - 6:k].max() > 9 and h[k] - h[k - 6:k].max() > 2 and h[k:k + 3].max() > top - 32:
            if not out or k - out[-1][2] > 5: out.append((k - 8 - n, l[k:k + 4].max(), k))
    return [(o[0], o[1]) for o in out]


def on_line(e, m, line, marks):
    """Is there a strike on the line itself?"""
    h, l = power(e, line - 5 * Q, 14), power(m, line - 5 * Q, 14); rise = max(h[4:11].max() - h[:4].max(), l[4:11].max() - l[:4].max())
    return rise > (4 if any(abs(p - line) < 6 * MS for p in marks) else 6)


def ring_on(x, at, n, fade):
    """n + fade frames that go on from frame `at` with the sound just before it"""
    L = len(x); f = x.astype(float); w = int(8 * MS); best, pick = -2, n + 2 * fade
    k = np.arange(w); ref = f[(at - w + k) % L].mean(1)
    for back in range(n + 2 * fade, n + 2 * fade + int(40 * MS), 3):
        c = f[(at - back - w + k) % L].mean(1); r = (c * ref).sum() / np.sqrt((c * c).sum() * (ref * ref).sum() + 1e-9)
        b = (f[(at - back + np.arange((n + fade) // 88 * 88 + 88)) % L].mean(1) ** 2).reshape(-1, 88).mean(1) + 1; r -= max(0, 10 * np.log10(b.max() / (c * c).mean().clip(1))) / 6   # no strike in it
        if r > best: best, pick = r, back
    y = f[(at - pick - fade + np.arange(n + 2 * fade)) % L]         # starts one fade before `at`
    lv = lambda a, c: np.sqrt((f[(a + np.arange(c)) % L] ** 2).mean()) + 1e-9
    g = min(1.0, lv(at - int(4 * MS), int(4 * MS)) / lv(at - pick - int(4 * MS), int(4 * MS)))
    return y * np.linspace(1, .8, len(y))[:, None] * g


def clean(i, x):
    """The loop with every 1/8 line clean; what was done, per line"""
    L = len(x); e, m = edge(x); top = max(power(e, k, 4).max() for k in range(0, L, 4 * Q)); eighth = RATE * 30 / i.bpm; lines = round(L / eighth)
    assert abs(L / eighth - lines) < .01 and lines <= 255, 'not a whole number of 1/8s'
    y = x.copy(); marks = [p * 16 for l in i.lanes for p in l]; did = []
    for s in range(lines):
        line = round(s * L / lines); hit = strikes(e, m, line, top)
        if not hit: continue
        first = hit[0][0]; cut = line + int(first * MS) - Q; fade = Q; n = line - cut
        if on_line(e, m, line, marks):
            new = ring_on(x, cut, n, fade); k = np.arange(-fade, n + 0); v = new[:n + fade].copy()
            u = np.linspace(0, 1, fade)[:, None]; old = x[(cut + k) % L].astype(float)
            v[:fade] = old[:fade] * (1 - u) + v[:fade] * u; v[-fade:] = v[-fade:] * (1 - u) + old[-fade:] * u; how = 'rings on'
        else:                                                      # alone: onto the line, and back in place 30 ms on
            tail = int(30 * MS); d = n; k = np.arange(-fade, n + tail); old = x[(cut + k) % L].astype(float)
            moved = x[(cut + k - d + Q) % L].astype(float); v = old.copy(); new = ring_on(x, cut, n, fade)[:n + fade]
            u = np.linspace(0, 1, fade)[:, None]; a = n + fade - Q
            v[:a] = new[:a]; v[:fade] = old[:fade] * (1 - u) + new[:fade] * u
            v[a:] = moved[a:]; t = np.linspace(0, 1, int(8 * MS))[:, None]; v[-len(t):] = v[-len(t):] * (1 - t) + old[-len(t):] * t; how = 'moved onto the line'
        y[(cut + k) % L] = np.clip(np.round(v), -32768, 32767).astype('<i2'); did.append((s, first, hit[0][1], how))
    return y, lines, did


def kinds(i, x, lines):
    """What starts each slice: bit 0 a kick, bit 1 a snare. Lanes hold 31 markers; past a full one, by the sound of the marked ones"""
    L = len(x); m = x.astype(float).mean(1); win = np.hanning(4096)[2048:]; f = np.fft.rfftfreq(4096, 1 / RATE)
    bands = [(f >= a) & (f < b) for a, b in ((35, 130), (130, 400), (400, 1500), (1500, 5000), (5000, 15000))]
    def sound(p): s = np.abs(np.fft.rfft(m[(p + np.arange(2048)) % L] * win, 4096)) ** 2; return np.array([10 * np.log10(s[b].sum() + 1) for b in bands])
    near = lambda lane, line: any(abs(p * 16 - line) < 6 * MS for p in i.lanes[lane])
    at = [round(s * L / lines) for s in range(lines)]; out = [near(0, a) | near(1, a) << 1 for a in at]; known = []
    full = [len(i.lanes[k]) >= 31 for k in (0, 1)]; end = min([i.lanes[k][-1] * 16 for k in (0, 1) if full[k]] or [L]); guess = 0
    for a, t in zip(at, out):
        if a <= end: known.append((sound(a), t))
    for s, a in enumerate(at):
        if a > end and known:
            v = sound(a); t = min(known, key=lambda q: np.abs(q[0] - v).sum())[1]
            t = (t & 1 if full[0] else 0) | (t & 2 if full[1] else 0) | out[s]; guess += t != out[s]; out[s] = t
    return out, guess


def convert(src, dst):
    i, x, pad = read(src); assert not i.one_shot, 'a one-shot'
    y, lines, did = clean(i, x); frame = 2 * i.ch; at = [round(s * len(x) / lines) for s in range(lines + 1)]
    gone = [(at[s] + (f - 2) * MS, at[s] - NEAR * MS) for s, f, _, how in did]
    wrap = lambda p: [p, p - len(x)]
    i.lanes = [l if k < 2 else [p for p in l if not any(a <= q <= b for a, b in gone for q in wrap(p * 16))] for k, l in enumerate(i.lanes)]
    i.types, guess = kinds(i, y, lines); i.start = [a * frame for a in at[:-1]]; i.stop = [a * frame for a in at[1:]]; i.splice = 96; i.n = lines
    full = np.concatenate([y[-pad:] if pad else y[:0], y, y[:pad]])
    w = wave.open(str(dst), 'wb'); w.setparams((i.ch, 2, RATE, 0, 'NONE', '')); w.writeframes(full.astype('<i2').tobytes()); w.close()
    Path(str(dst) + '.info').write_bytes(i.pack()); return i, did, guess


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('what', choices=('check', 'make')); a.add_argument('bank', type=Path); a.add_argument('new', type=Path, nargs='?'); a = a.parse_args()
    if a.what == 'make':
        if not a.new or a.new.exists() and any(a.new.iterdir()): sys.exit('give a new, empty folder to write to')
        a.new.mkdir(parents=True, exist_ok=True)
    for f in sorted(a.bank.glob('*.0.wav'), key=lambda p: int(p.name.split('.')[0])):
        if a.what == 'check':
            i, x, _ = read(f); _, lines, did = clean(i, x); print(f.name, lines, 'lines,', len(did), 'with a strike close before:', [(s // 8 + 1, s % 8 + 1, t) for s, t, _, _ in did]); continue
        i, did, guess = convert(f, a.new / f.name); n = f.name.replace('.0.wav', '.name.json')
        if (a.bank / n).exists():
            j = json.loads((a.bank / n).read_text()); j['name'] = j['name'].replace('.wav', '_eighths.wav')
            j['audioSha256'] = hashlib.sha256((a.new / f.name).read_bytes()).hexdigest() if 'audioSha256' in j else None; (a.new / n).write_text(json.dumps(j, indent=2))
        print(f.name, i.n, 'slices,', len(did), 'cleaned', [(s // 8 + 1, s % 8 + 1, t, round(db), how[0]) for s, t, db, how in did], 'types by ear', guess)


if __name__ == '__main__': main()
