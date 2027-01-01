#!/usr/bin/env python3
"""Tests of the tests: a perfect result must pass, and known-bad ones must be caught."""
import subprocess, sys, tempfile, copy, json
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).parent)); sys.path.insert(0, str(Path(__file__).parent.parent / 'engines'))
import card, fw, jobs, judge, synth, prototype_slices as P
MS = 44.1


def perfect(l, tag=()):
    i = copy.deepcopy(l.info); f = 2 * l.ch; at = [round(k * l.frames / l.lines / 2) * 2 * f for k in range(l.lines + 1)]; main = [[h.at for h in l.hits if h.main and h.lane == k] for k in (0, 1)]
    i.splice, i.start, i.stop = 96, at[:-1], at[1:]; i.lanes = [sorted({a // 16 for a in m})[:31] for m in main] + [i.lanes[2]]
    near = lambda k, n: any(abs((a // 16 * 16 - l.line(n) + l.frames / 2) % l.frames - l.frames / 2) < 6 * MS for a in main[k]); i.types = [near(0, n) | near(1, n) << 1 | (4 if n in tag else 0) for n in range(l.lines)]; return i


def judged(l, x, i):
    with tempfile.TemporaryDirectory() as d:
        card.write_loop(Path(d) / 'bank1', 0, x, i, 'x'); p = Path(d) / 'bank1/0.0.wav'; w = fw.accepts(d); assert w['rejected'] == 0 and w['banks']['1']['loads'], w; return judge.loop(p, l), judge.played(p, l)


n = 0
for seed in range(8):
    l = synth.make(seed); assert np.array_equal(l.full, synth.make(seed).full), 'not the same twice'; i = perfect(l)
    r, good = judged(l, l.base, i); assert not r['hard'] and all(t['how'] == 'fixed' for t in r['traps']) and not r['harm'] and not r['marks'][2] and r['marks'][0] == r['marks'][1], (seed, 'a perfect loop fails', r)
    r, raw = judged(l, l.full, i); assert not r['hard'] and all(t['how'] in ('missed', 'masked') for t in r['traps']) and any(t['how'] == 'missed' for t in r['traps']), (seed, 'an untouched loop passes', r['traps'])
    s = lambda p: sum(v[0] for v in p.values() if v); assert s(good) <= s(raw), (seed, 'the firmware cuts worse in the perfect loop', good, raw)
    r, _ = judged(l, l.full, perfect(l, [t.line for t in l.traps])); assert all(t['how'] in ('flagged', 'masked') for t in r['traps'])
    y = l.full.copy(); a = l.line(5) + 3000; y[a:a + 200] //= 2; assert judged(l, y, i)[0]['harm'] or any(abs(t.at - a) < 4000 for t in l.traps), 'damage is not seen'
    h = next(h for h in l.hits if h.main and not any(0 <= (h.at - t.at) % l.frames < 30 * MS for t in l.traps)); y = l.full.copy(); k = np.arange(h.at, h.at + 400) % l.frames; y[k] = y[k] // 2; assert judged(l, y, i)[0]['hard'], 'a spoiled attack is not seen'
    b = copy.deepcopy(i); b.types = [t ^ 1 if k == 2 else t for k, t in enumerate(b.types)]; assert 'tags and markers disagree' in judged(l, l.base, b)[0]['hard']; n += 7


def do(j, l):
    """One plain way to do a job, to show that it can be done and that its check agrees."""
    i = perfect(l, [j['line']] if 'line' in j else ()); x = l.base.astype(float).copy(); N = len(x)
    if 'a' in j:
        pts = jobs.edits(j)[0]['points']; g = np.interp(np.arange(N), *zip(*pts), left=0, right=0); x *= (10 ** (g / 20))[:, None]
    if 'by' in j:
        w, d, fade = round(40 * MS), round(j['by'] * MS), 44; a = j['at'] - fade; piece = l.base[a:a + w].astype(float); fill = P.ring_on(l.base, a, w + 400, fade)[fade:fade + w]; u = np.minimum(1, np.minimum(np.arange(w), w - 1 - np.arange(w)) / fade)[:, None]
        x[a:a + w] = x[a:a + w] * (1 - u) + fill * u; b = a + d; x[b:b + w] = x[b:b + w] * (1 - u) + piece * u; to = j['at'] + d; i.lanes[2] = sorted({m for m in i.lanes[2] if abs(m * 16 - j['at']) > 3 * MS} | {to // 16})[:31]
        if to // 16 not in i.lanes[2]: i.lanes[2] = sorted(i.lanes[2][:-1] + [to // 16])
    return np.clip(np.round(x), -32768, 32767).astype('<i2'), i


for seed in range(21):
    j = jobs.make(seed)
    if j['kind'] in ('clean_bank', 'undo_one', 'just_look'): continue
    with tempfile.TemporaryDirectory() as d:
        root = jobs.write(j, d); assert jobs.check(j, d), (seed, 'a job passes before it is done'); l = j['loops'][j['slot']]; x, i = do(j, l); card.write_loop(root / f'bank{j["bank"]}', j['slot'], x, i, l.name); bad = jobs.check(j, d); assert not bad, (seed, j['kind'], j['ask'], bad); n += 2
c = subprocess.run([sys.executable, str(Path(__file__).parent / 'run.py'), sys.executable, str(Path(P.__file__).parent / 'baseline.py'), '--careless', '--only', 'files', '--out', '/tmp/careless.json'], capture_output=True, text=True); f = json.loads(Path('/tmp/careless.json').read_text())['files']
for k in ('undo brings back every byte', 'stopped at any moment, every loop is whole', 'with the disk full, every loop is whole'): assert f[k] != 'pass', ('the careless engine passes', k); n += 1
print(f'the tests hold: {n} checks')
