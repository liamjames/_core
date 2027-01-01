#!/usr/bin/env python3
"""The prototype's sound work (slices.py, unchanged) inside the safe file handling
the brief asks for. It is the score to beat, and it proves the tests can be passed.

    baseline.py check|process|undo|recover CARD --backup DIR [--bank N] [--slot N] [--edits FILE]

Prints one JSON object. See ../CONTRACT.md. --careless drops the safety on purpose:
the tests must catch it."""
import argparse, hashlib, json, os, shutil, sys, time
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import prototype_slices as P

VERSION = 'baseline 1'
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()
trio = lambda slot: [f'{slot}.0.wav', f'{slot}.0.wav.info', f'{slot}.name.json']


def put(path, data):
    t = Path(str(path) + '.tmp~')
    with open(t, 'wb') as f: f.write(data); f.flush(); os.fsync(f.fileno())
    os.replace(t, path)


def record(folder): p = folder / 'clean-slices.json'; return json.loads(p.read_text()) if p.exists() else dict(app=VERSION, loops={})
def save(bank, folder, r): d = json.dumps(r, indent=1).encode(); put(folder / 'clean-slices.json', d); put(bank / 'clean-slices.json', d)


def refuse(bank, slot):
    if len(list(bank.glob(f'{slot}.*.wav'))) > 1: return 'has extra versions'
    i = P.Info((bank / f'{slot}.0.wav.info').read_bytes())
    if i.one_shot: return 'a one-shot'
    if i.splice >> 15: return 'uneven slices'
    try: _, x, _ = P.read(bank / f'{slot}.0.wav')
    except Exception as e: return f'not a 16 bit 44.1 kHz loop ({e})'
    n = len(x) / (P.RATE * 30 / i.bpm)
    return None if abs(n - round(n)) < .01 and round(n) <= 255 else 'not a whole number of 1/8s'


def process(bank, folder, slot, careless):
    f = trio(slot); why = refuse(bank, slot)
    if why: return dict(status='cannot', why=why)
    folder.mkdir(parents=True, exist_ok=True); r = record(folder); was = r['loops'].get(str(slot)); now = sha(bank / f[0])
    if was and was['state'] == 'done' and was['new'][f[0]] == now: return dict(status='done', lines=was['lines'])
    if careless: P.convert(bank / f[0], bank / f[0]); return dict(status='done', lines=[])
    keep = folder / f'{slot}-{now[:12]}'
    if not all((keep / n).exists() and sha(keep / n) == sha(bank / n) for n in f if (bank / n).exists()):
        part = folder / f'{slot}-part~'; shutil.rmtree(part, ignore_errors=True); part.mkdir()
        for n in f:
            if (bank / n).exists(): shutil.copyfile(bank / n, part / n); assert sha(part / n) == sha(bank / n), 'the backup differs'
        os.replace(part, keep)
    new = [bank / (n + '.new~') for n in f]; tmp = folder / 'work.wav'; _, did, _ = P.convert(keep / f[0], tmp)
    shutil.copyfile(tmp, new[0]); shutil.copyfile(str(tmp) + '.info', new[1]); tmp.unlink(); Path(str(tmp) + '.info').unlink(); notes = []
    if (keep / f[2]).exists():
        j = json.loads((keep / f[2]).read_text())
        if j.get('audioSha256') != sha(keep / f[0]): notes.append('the name file had the wrong hash')
        j['audioSha256'] = sha(new[0]); new[2].write_text(json.dumps(j, indent=2))
    for n in new:
        if n.exists():
            with open(n, 'rb+') as h: os.fsync(h.fileno())
    lines = [dict(line=s, ms=ms, db=round(float(db)), state='fixed', how=how) for s, ms, db, how in did]
    e = r['loops'][str(slot)] = dict(state='replacing', backup=keep.name, original={n: sha(keep / n) for n in f if (keep / n).exists()}, new={n.name[:-5]: sha(n) for n in new if n.exists()}, lines=lines, time=time.time())
    save(bank, folder, r); swap(bank, e); e['state'] = 'done'; save(bank, folder, r); return dict(status='done', lines=lines, notes=notes)


def swap(bank, e):
    for n in e['new']:
        t = bank / (n + '.new~')
        if t.exists(): os.replace(t, bank / n)


def recover(bank, folder):
    r = record(folder); did = 0
    for slot, e in r['loops'].items():
        if e['state'] != 'replacing': continue
        have = {n: bank / (n + '.new~') if (bank / (n + '.new~')).exists() else bank / n for n in e['new']}
        if all(p.exists() and sha(p) == e['new'][n] for n, p in have.items()): swap(bank, e); e['state'] = 'done'
        else: restore(bank, folder, e); e['state'] = 'undone'
        did += 1
    for p in [*bank.glob('*~'), *(folder.glob('work.wav*') if folder.exists() else [])]: p.unlink()
    if did: save(bank, folder, r)
    return did


def restore(bank, folder, e):
    for n in e['original']: put(bank / n, (folder / e['backup'] / n).read_bytes())


def main():
    a = argparse.ArgumentParser(); a.add_argument('what'); a.add_argument('card', type=Path); a.add_argument('--backup', type=Path); a.add_argument('--bank', type=int); a.add_argument('--slot', type=int); a.add_argument('--edits'); a.add_argument('--careless', action='store_true'); a = a.parse_args()
    if a.edits: print(json.dumps(dict(error='no edits in this engine'))); return 3
    out = []
    for b in range(1, 17):
        bank = a.card / f'bank{b}'
        if a.bank and a.bank != b or not bank.is_dir(): continue
        folder = (a.backup or a.card.parent / 'Ectocore-originals') / bank.name
        if a.what != 'check' and not a.careless: recover(bank, folder)
        for slot in range(16):
            if a.slot is not None and a.slot != slot or not (bank / f'{slot}.0.wav.info').exists() or a.what == 'recover': continue
            try:
                if a.what == 'process': d = process(bank, folder, slot, a.careless)
                elif a.what == 'undo':
                    r = record(folder); e = r['loops'].pop(str(slot), None); d = dict(status='original')
                    if e: restore(bank, folder, e); (save(bank, folder, r) if r['loops'] else [(x / 'clean-slices.json').unlink(missing_ok=True) for x in (bank, folder)])
                else:
                    w = refuse(bank, slot); i, x, _ = (None, None, None) if w else P.read(bank / f'{slot}.0.wav'); did = [] if w else P.clean(i, x)[2]
                    d = dict(status='cannot', why=w) if w else dict(status='needs work' if did else 'clean', lines=[dict(line=s, ms=ms, db=round(float(v)), state='early') for s, ms, v, _ in did])
            except OSError as e: recover(bank, folder); d = dict(status='failed', why=str(e))
            out.append(dict(bank=b, slot=slot, **d))
    print(json.dumps(dict(engine=VERSION, loops=out)))


if __name__ == '__main__': sys.exit(main())
