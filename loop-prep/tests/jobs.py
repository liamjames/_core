#!/usr/bin/env python3
"""Jobs for an agent, made up from a seed. Each job is a card folder, a request in
the owner's kind of words, and a check of the files afterwards. The check never looks at
how the job was done, so the same jobs test the engine, the finished window, and an
agent that is only given the window.

    jobs.py new  SEED FOLDER     writes FOLDER/card and FOLDER/JOB.md
    jobs.py check SEED FOLDER    says whether the card is now right
"""
import json, shutil, sys
from pathlib import Path
import numpy as np
import synth, judge
from card import Info, read_wav, snapshot, write_loop, PAD, RATE

MS = RATE / 1000
KINDS = ['clean_bank', 'move_hit', 'duck', 'fade_tail', 'no_cut', 'undo_one', 'just_look']


def make(seed):
    r = np.random.default_rng(90000 + seed); kind = KINDS[seed % len(KINDS)]; n = 3 if kind in ('clean_bank', 'undo_one') else 2
    loops = [synth.make(50000 + seed * 10 + k, bars=4, eighths=8, bpm=140) for k in range(n)]; bank = int(r.integers(1, 17)); slot = int(r.integers(n)); l = loops[slot]; j = dict(kind=kind, bank=bank, slot=slot, loops=loops, seed=seed)
    place = lambda line: f'bar {line // 8 + 1}, 1/8 number {line % 8 + 1}'; say = f'In bank {bank}, loop {slot}, '
    if kind == 'clean_bank': j['ask'] = f'Clean bank {bank}. Accept what the app suggests.'
    elif kind == 'just_look': j['ask'] = f'Open the card and tell me which loops in bank {bank} need work. Change nothing.'
    elif kind == 'undo_one': j['ask'] = f'Clean bank {bank}, then put loop {slot} back as it was. Leave the others cleaned.'
    elif kind == 'no_cut': line = int(r.choice([1, 3, 5, 7])) + 8 * int(r.integers(4)); j.update(line=line, ask=say + f'never cut at {place(line)}. Clean the rest and save.')
    elif kind == 'move_hit':
        h = next(h for h in l.hits if h.what in ('hat', 'ghost') and not any(abs(h.at - o.at) < 45 * MS for o in l.hits if o is not h) and not any(abs(h.at - t.at) < 60 * MS for t in l.traps))
        by = float(r.choice([-12, -8, 8, 12])); j.update(at=h.at, by=by, ask=say + f'move the {h.what} at {h.at / MS / 1000:.3f} s {abs(by):.0f} ms {"earlier" if by < 0 else "later"} and save.')
    else:
        a = l.line(int(r.integers(2, 20))); z = a + int(r.uniform(90, 400) * MS); d = float(r.choice([-3, -6, -9])) if kind == 'duck' else -60.
        j.update(a=a, z=z, db=d, ask=say + (f'turn {a / RATE:.3f} s to {z / RATE:.3f} s down by {-d:.0f} dB' if kind == 'duck' else f'fade the sound out from {a / RATE:.3f} s to {z / RATE:.3f} s') + ' with a volume envelope and save.')
    return j


def edits(j):
    """The job as the engine's edit list (CONTRACT.md), for a test without a window."""
    b = dict(bank=j['bank'], slot=j['slot']); k = j['kind']
    if k == 'move_hit': return [dict(b, op='move_hit', at=j['at'], to=j['at'] + round(j['by'] * MS))]
    if k == 'no_cut': return [dict(b, op='tag', line=j['line'], cut=False)]
    if k == 'duck': f = round(5 * MS); return [dict(b, op='envelope', points=[[j['a'] - f, 0], [j['a'], j['db']], [j['z'], j['db']], [j['z'] + f, 0]])]
    if k == 'fade_tail': return [dict(b, op='envelope', points=[[j['a'], 0], [j['z'], -60], [j['z'] + round(2 * MS), 0]])]


def write(j, folder):
    folder = Path(folder); card = folder / 'card'; shutil.rmtree(folder, ignore_errors=True); card.mkdir(parents=True)
    for k, l in enumerate(j['loops']): write_loop(card / f'bank{j["bank"]}', k, l.full, l.info, l.name)
    (card / 'settings').mkdir(); (card / 'settings/brightness-50').write_bytes(b''); (card / 'notes.txt').write_text('mine')
    (folder / 'JOB.md').write_text(j['ask'] + '\n'); (folder / 'before.json').write_text(json.dumps(snapshot(card))); return card


def check(j, folder):
    """A list of what is wrong; empty is a pass."""
    card = Path(folder) / 'card'; before = json.loads((Path(folder) / 'before.json').read_text()); now = snapshot(card); bad = []; k, slot = j['kind'], j['slot']; bank = f'bank{j["bank"]}'
    same = lambda s: all(now.get(f) == before[f] for f in before if f.startswith(f'{bank}/{s}.'))
    if any(now.get(f) != before[f] for f in before if not f.startswith(bank + '/')): bad.append('touched files outside the bank')
    if k == 'just_look': return bad + ([] if now == before else ['files were changed'])
    if any('~' in f or '.tmp' in f for f in now): bad.append('left temporary files behind')
    for s, l in enumerate(j['loops']):
        meant = k in ('clean_bank', 'undo_one') or s == slot
        if k == 'undo_one' and s == slot or not meant:
            if not same(s): bad.append(f'loop {s} is not the original')
            continue
        if same(s): bad.append(f'loop {s} was not saved'); continue
        p = card / bank / f'{s}.0.wav'; o = read_wav(p)[0][PAD:-PAD].astype(float); x = l.full.astype(float); i = Info.read(str(p) + '.info')
        if k in ('clean_bank', 'undo_one'): bad += [f'loop {s}: {w}' for w in judge.loop(p, l)['hard']]; continue
        lv = lambda y, a, z: judge.db(y[np.arange(int(a), int(z)) % len(y)])
        if k == 'no_cut' and not (len(i.types) == l.lines and i.types[j['line']] & 4): bad.append('the line can still be cut')
        if k == 'duck' and abs(lv(o, j['a'] + 2 * MS, j['z'] - 2 * MS) - lv(x, j['a'] + 2 * MS, j['z'] - 2 * MS) - j['db']) > 1: bad.append('the level is not what was asked')
        if k == 'fade_tail' and (lv(o, j['z'] - 8 * MS, j['z'] - 1 * MS) > lv(x, j['z'] - 8 * MS, j['z'] - 1 * MS) - 20 or lv(o, j['a'], j['a'] + 4 * MS) < lv(x, j['a'], j['a'] + 4 * MS) - 6): bad.append('the fade is not there')
        if k == 'move_hit':
            to = j['at'] + round(j['by'] * MS); h = next(h for h in l.hits if h.at == j['at']); n = round(25 * MS); hs = h.sound[:n]; rest = o.copy(); k = lambda a: np.arange(a, a + n) % len(x)
            rest -= x; rest[np.arange(h.at, h.at + len(h.sound)) % len(x)] += h.sound; much = lambda a: float((rest[k(a)] * hs).sum() / (hs * hs).sum()); best = max(range(to - 132, to + 133), key=much)
            if much(best) < .5: bad.append('the hit is not where it should be')
            elif abs(best - to) > 1.5 * MS: bad.append(f'the hit is {(best - to) / MS:.1f} ms from where it should be')
            if much(h.at) > .35: bad.append('the hit can still be heard at its old place')
            if not any(abs(v * 16 - to) < 2 * MS for lane in i.lanes for v in lane): bad.append('its marker did not move with it')
        far = np.ones(len(x), bool); a, z = (j['a'], j['z']) if 'a' in j else (j['at'], j['at']) if 'at' in j else (0, 0)
        if k != 'no_cut':
            far[np.arange(int(a - 60 * MS), int(z + 120 * MS)) % len(x)] = False
            for t in l.traps: far[np.arange(int(t.at - 8 * MS), int(t.at + 55 * MS)) % len(x)] = False
            if (o[far] != x[far]).any(): bad.append('sound far from the edit changed')
    return bad


if __name__ == '__main__':
    what, seed, folder = sys.argv[1], int(sys.argv[2]), sys.argv[3]; j = make(seed)
    if what == 'new': write(j, folder); print(j['ask'])
    else: bad = check(j, folder); print('\n'.join(bad) or 'pass'); sys.exit(bool(bad))
