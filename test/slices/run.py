"""Ectocore fork: dev/fork-slices/slices.py makes banks with clean 1/8 slices.
Made-up loops with loose hats just before the kicks and snares: after the tool
no strike is left close before a line (BS-28), every kick and snare is as it
was, and the firmware's own parser (lib/bank_metadata.c) reads the slices."""
from pathlib import Path
import os, shutil, struct, subprocess, sys, tempfile, wave
import numpy as np

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / 'dev/fork-slices'))
import slices as S  # noqa: E402

BEATS, EIGHTH, LINES, PAD = 'K.S.K.S.K.SSK.S.', 9450, 64, 22050


def loop(path, ch, early, seed):
    """8 bars at 140; `early`: {line: ms} hats before (or, on a line with no hit, for) a line"""
    r = np.random.default_rng(seed); L = LINES * EIGHTH; x = np.zeros(L); lanes = [[], [], []]; t = np.arange(8000) / 44100
    def put(p, y): np.add.at(x, (p + np.arange(len(y))) % L, y)
    hat = np.diff(r.normal(size=3001)) * np.exp(-np.arange(3000) / 900) * .09
    for s in range(LINES):
        k = BEATS[s % 16]; p = s * EIGHTH + 40
        if k == 'K': put(p, np.sin(2 * np.pi * (50 * t - 6 * np.exp(-t * 60))) * np.exp(-t * 18) * .7)
        elif k == 'S': put(p, (np.sin(2 * np.pi * 190 * t) * .4 + r.normal(size=8000) * .22) * np.exp(-t * 25))
        elif s not in early: put(p, hat)
        if s in early: put(s * EIGHTH - int(early[s] * 44.1), hat)
        m = 0 if k == 'K' else 1 if k == 'S' else 2
        if len(lanes[m]) < 31: lanes[m].append(p // 16)
    x += r.normal(size=L) * 2e-4; y = np.round(np.stack([x, x * .8][:ch], 1) * 28000).astype('<i2')
    w = wave.open(str(path), 'wb'); w.setparams((ch, 2, 44100, 0, 'NONE', '')); w.writeframes(np.concatenate([y[-PAD:], y, y[:PAD]]).tobytes()); w.close()
    half = 4 * EIGHTH * 2 * ch; n = 16
    Path(str(path) + '.info').write_bytes(struct.pack('<IIHB', L * 2 * ch, 140 | 1 << 13 | (ch - 1) << 15 | 1 << 16, 384, n)
        + struct.pack(f'<{n}i', *(i * half for i in range(n))) + struct.pack(f'<{n}i', *((i + 1) * half for i in range(n))) + bytes([3] * n)
        + struct.pack('<HHH', *map(len, lanes)) + struct.pack(f'<{sum(map(len, lanes))}H', *sum(lanes, [])))


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp); src = tmp / 'src'; card = tmp / 'card'; src.mkdir()
    early = [{2: 12, 4: 18, 6: 7, 9: 15, 20: 25, 33: 9, 0: 14, 62: 10}, {1: 6, 10: 20, 12: 9, 31: 12}, {}]
    for k, e in enumerate(early): loop(src / f'{k}.0.wav', 1 + k % 2, e, k)
    before = {p.name: p.read_bytes() for p in src.iterdir()}
    subprocess.run([sys.executable, str(root / 'dev/fork-slices/slices.py'), 'make', str(src), str(card / 'bank1')], check=True, stdout=subprocess.DEVNULL)
    assert before == {p.name: p.read_bytes() for p in src.iterdir()}, 'the source was changed'
    for k, e in enumerate(early):
        i, x, _ = S.read(src / f'{k}.0.wav'); j, y, _ = S.read(card / f'bank1/{k}.0.wav'); q = S.clean(i, x)[2]
        assert {h[0] for h in q} == set(e), (k, 'found', sorted(h[0] for h in q), 'made', sorted(e))
        assert S.clean(j, y)[2] == [], (k, 'a strike is left close before a line', S.clean(j, y)[2])
        assert j.splice == 96 and j.n == LINES and j.start == tuple(a * EIGHTH * 2 * j.ch for a in range(LINES)) and j.stop[:-1] == j.start[1:] and j.stop[-1] == j.size == i.size
        assert j.types == [{'K': 1, 'S': 2, '.': 0}[BEATS[s % 16]] for s in range(LINES)], j.types
        assert j.lanes[:2] == i.lanes[:2] and len(x) == len(y)
        same = (x == y).all(1); ok = np.ones(len(x), bool)
        for s, ms in e.items():
            hit = BEATS[s % 16] != '.'; a = s * EIGHTH - int((ms + 4) * 44.1); ok[np.arange(a, s * EIGHTH + (1 if hit else int(45 * 44.1))) % len(x)] = False
        assert same[ok].all(), (k, 'changed away from the lines', np.flatnonzero(ok & ~same)[:5])
        raw = wave.open(str(card / f'bank1/{k}.0.wav')); z = np.frombuffer(raw.readframes(1 << 30), '<i2').reshape(-1, j.ch)
        assert (z[:PAD] == y[-PAD:]).all() and (z[-PAD:] == y[:PAD]).all(), 'the padding is not the loop going round'
        assert (card / f'bank1/{k}.0.wav').read_bytes()[36:40] == b'data'
    exe = str(tmp / 'test_card')
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined', '-D_DEFAULT_SOURCE',
                    '-Itest/oneshot', '-Ilib', 'test/oneshot/test_card.c', '-lm', '-o', exe], cwd=root, check=True)
    subprocess.run([exe, str(card)], input='1 1 1 0\n1 2 2 0\n1 3 1 0\n', text=True, check=True)
print('slices tool: 1/8 cuts clean, hits kept, read by the firmware parser')
