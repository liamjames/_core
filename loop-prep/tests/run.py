#!/usr/bin/env python3
"""The gate. Runs an engine over made-up loops and jobs and writes one report.

    run.py ENGINE... [--seeds 0:24] [--jobs 0:14] [--only files|sound|jobs] [--out report.json]

ENGINE is the command, e.g. `python3 ../engines/baseline.py`. Exit 0: all gates pass."""
import argparse, collections, json, os, shutil, subprocess, sys, tempfile, time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import numpy as np
import card, fw, jobs, judge, synth

ap = argparse.ArgumentParser(); ap.add_argument('engine', nargs='+'); ap.add_argument('--seeds', default='0:24'); ap.add_argument('--extra', default=''); ap.add_argument('--jobs', default='0:14'); ap.add_argument('--only'); ap.add_argument('--out', type=Path)
A, more = ap.parse_known_args(); A.engine += more
HERE = Path(__file__).parent; span = lambda s: range(*map(int, s.split(':')))
# the gates: what must be true before a version may be called done
GATES = dict(hard_failures=0, missed_share=.0, harm=0, wrong_kick_snare=0, marks_found=.99, false_flags_per_loop=.5, flagged_share=.15, spoiled_cuts=.005, jobs_passed=1., files_passed=1., seconds_per_loop=1.)


def run(root, what, *args, env=None):
    p = subprocess.run([*A.engine, what, str(root / 'card'), '--backup', str(root / 'originals'), *map(str, args)], capture_output=True, text=True, env={**os.environ, **(env or {})}, timeout=300)
    try: return p.returncode, json.loads(p.stdout)
    except ValueError: return p.returncode, dict(error=(p.stderr or p.stdout)[-400:])


def one_sound(seed):
    l = synth.make(seed)
    with tempfile.TemporaryDirectory() as d:
        d = Path(d); card.write_loop(d / 'card/bank1', 0, l.full, l.info, l.name); before = judge.played(d / 'card/bank1/0.0.wav', l); t = time.time(); code, said = run(d, 'process'); t = time.time() - t; got = (said.get('loops') or [{}])[0]
        if got.get('status') not in ('done', 'unsure'): return dict(seed=seed, hard=[f'not processed: {got.get("why") or said.get("error") or got}'], traps=[dict(kind=x.kind, how='missed') for x in l.traps], harm=[], false_flags=[], marks=(0, 1, 0), thin_bars=[], played={}, before=before, seconds=t)
        r = judge.loop(d / 'card/bank1/0.0.wav', l, {x['line']: x['state'] for x in got.get('lines', [])})
        w = fw.accepts(d / 'card'); 
        if w['rejected'] or not all(b['loads'] for b in w['banks'].values()): r['hard'].append('the firmware refuses the file')
        return dict(seed=seed, **r, played=judge.played(d / 'card/bank1/0.0.wav', l), before=before, seconds=t)


# --- file handling ---------------------------------------------------------
def small(d, n=2):
    ls = [synth.make(70000 + k, bars=2, eighths=8, bpm=140, ch=1) for k in range(n)]
    for k, l in enumerate(ls): card.write_loop(d / 'card/bank3', k, l.full, l.info, l.name)
    (d / 'card/settings').mkdir(); (d / 'card/settings/midi_channel').write_text('1\n'); (d / 'card/mine.txt').write_text('keep me')
    return ls


loops_of = lambda s: {k: v for k, v in s.items() if 'clean-slices' not in k}
def whole(d, before, done):
    """Every loop on the card is all original or all finished, never a mix, and nothing is left lying about."""
    now = card.snapshot(d / 'card')
    for s in range(2):
        f = [f'bank3/{s}.0.wav', f'bank3/{s}.0.wav.info', f'bank3/{s}.name.json']; v = [now.get(x) for x in f]
        if v not in ([before[x] for x in f], [done[x] for x in f]): return f'loop {s} is a mix of old and new files'
    return None if set(loops_of(now)) == set(before) else 'files left over or gone: ' + ', '.join(sorted(set(loops_of(now)) ^ set(before)))


def shim():
    so = HERE / f'.stopper-{os.getpid()}.so'; subprocess.run(['cc', '-shared', '-fPIC', '-w', '-o', str(so), str(HERE / 'stopper.c'), '-ldl'], check=True); return so


def files():
    res = {}
    def test(name):
        def go(f):
            with tempfile.TemporaryDirectory() as d:
                try: res[name] = f(Path(d)) or 'pass'
                except Exception as e: res[name] = f'{type(e).__name__}: {str(e)[:200]}'
        return go
    @test('looking changes nothing')
    def _(d):
        small(d); a = card.snapshot(d); code, r = run(d, 'check'); return None if code == 0 and len(r['loops']) == 2 and card.snapshot(d) == a else 'check changed a file or failed'
    @test('undo brings back every byte')
    def _(d):
        small(d); a = card.snapshot(d / 'card'); run(d, 'process'); b = card.snapshot(d / 'card'); run(d, 'undo'); return 'nothing was processed' if a == loops_of(b) else None if card.snapshot(d / 'card') == a else 'not the same bytes'
    @test('a second run changes nothing')
    def _(d):
        small(d); run(d, 'process'); a = card.snapshot(d); run(d, 'process'); return None if card.snapshot(d) == a else 'files changed'
    @test('what it cannot do is left alone, with a reason')
    def _(d):
        for k, how in enumerate(('one', 'uneven', 'odd', 'variant', 'rate')):
            l = synth.make(71000 + k, bars=2, eighths=8, bpm=140, ch=1); i = l.info; x = l.full
            if how == 'one': i.one_shot = 1
            if how == 'uneven': i.variable = 1
            if how == 'odd': x = x[:-3000]; i.size = len(x) * 2; i.stop[-1] = i.size
            card.write_loop(d / 'card/bank1', k, x, i, l.name); p = d / f'card/bank1/{k}.0.wav'
            if how == 'variant': shutil.copy(p, d / f'card/bank1/{k}.1.wav')
            if how == 'rate': b = bytearray(p.read_bytes()); b[24:28] = (48000).to_bytes(4, 'little'); p.write_bytes(b)
        a = card.snapshot(d / 'card'); _, r = run(d, 'process'); bad = [x['slot'] for x in r['loops'] if x['status'] != 'cannot' or not x.get('why')]; return f'loops {bad} were not refused' if bad or len(r['loops']) != 5 else None if loops_of(card.snapshot(d / 'card')) == a else 'files changed'
    @test('a wrong hash in a name file is reported and mended')
    def _(d):
        small(d, 1); p = d / 'card/bank3/0.name.json'; j = json.loads(p.read_text()); j['audioSha256'] = '0' * 64; p.write_text(json.dumps(j)); _, r = run(d, 'process'); n = json.loads(p.read_text())
        return None if r['loops'][0].get('notes') and n['name'] == j['name'] and n['audioSha256'] == card.snapshot(d / 'card')['bank3/0.0.wav'] else 'not reported, or the new hash is wrong'
    @test('a loop swapped by another program is a new loop')
    def _(d):
        small(d, 1); run(d, 'process'); l = synth.make(70009, bars=2, eighths=8, bpm=140, ch=1); card.write_loop(d / 'card/bank3', 0, l.full, l.info, l.name); a = card.snapshot(d / 'card'); run(d, 'process'); b = card.snapshot(d / 'card'); run(d, 'undo'); c = loops_of(card.snapshot(d / 'card'))
        return 'the new loop was not processed' if a['bank3/0.0.wav'] == b['bank3/0.0.wav'] else None if c == loops_of(a) else 'undo gave the wrong loop'
    @test('a set\'s index is removed only where a loop changed')
    def _(d):
        for s in ('001', '002'): (d / f'card/sets/{s}').mkdir(parents=True); (d / f'card/sets/{s}/index.bin').write_bytes(b'x')
        l = synth.make(70001, bars=2, eighths=8, bpm=140, ch=1); card.write_loop(d / 'card/sets/001/bank1', 0, l.full, l.info, l.name); run(d, 'process'); return None if not (d / 'card/sets/001/index.bin').exists() and (d / 'card/sets/002/index.bin').exists() else 'index.bin is wrong'
    so = shim()
    def stopped(d, var, points):
        small(d); before = card.snapshot(d / 'card'); shutil.copytree(d / 'card', d / 'fresh'); run(d, 'process', env=dict(LD_PRELOAD=str(so), STOP_COUNT=str(d / 'n'))); n = int((d / 'n').read_text()); done = card.snapshot(d / 'card'); bad = []
        if done == before or n < 10: return 'nothing was processed'
        for k in sorted({int(x) for x in np.linspace(1, n, points)}):
            shutil.rmtree(d / 'card'); shutil.rmtree(d / 'originals', ignore_errors=True); shutil.copytree(d / 'fresh', d / 'card'); run(d, 'process', env={'LD_PRELOAD': str(so), var: str(k)})
            if var == 'STOP_AT': run(d, 'recover')
            w = whole(d, before, done)
            if w: bad.append(f'at change {k} of {n}: {w}'); continue
            run(d, 'undo')
            if loops_of(card.snapshot(d / 'card')) != before: bad.append(f'at change {k} of {n}: undo does not give the originals')
        return '; '.join(bad[:3]) + (f' (and {len(bad) - 3} more)' if len(bad) > 3 else '') if bad else None
    test('stopped at any moment, every loop is whole')(lambda d: stopped(d, 'STOP_AT', 40)); test('with the disk full, every loop is whole')(lambda d: stopped(d, 'FULL_AT', 12)); so.unlink(); return res


def one_job(seed):
    j = jobs.make(seed)
    with tempfile.TemporaryDirectory() as d:
        d = Path(d); jobs.write(j, d); e = jobs.edits(j); k = j['kind']; sel = ['--bank', j['bank']]
        if e: (d / 'edits.json').write_text(json.dumps(e)); sel += ['--slot', j['slot'], '--edits', d / 'edits.json']
        code, r = run(d, 'check' if k == 'just_look' else 'process', *sel)
        if k == 'undo_one': run(d, 'undo', *sel, '--slot', j['slot'])
        return k, seed, ([r['error']] if 'error' in r else []) or jobs.check(j, d)


def main():
    seeds = [*span(A.seeds), *[int(x) for x in A.extra.split(',') if x]]; rep = dict(engine=' '.join(A.engine), seeds=len(seeds)); g = {}; t0 = time.time(); pool = ProcessPoolExecutor(os.cpu_count())
    fw.accepts('/nonexistent'); [fw.cuts(synth.make(0).info, v) for v in fw.VERSIONS]                                       # build once, before the workers start; the firmware keeps its state in globals, so each needs a process
    if A.only in (None, 'sound'):
        R = list(pool.map(one_sound, seeds)); T = [t for r in R for t in r['traps']]; c = collections.Counter(t['how'] for t in T); by = collections.defaultdict(collections.Counter); [by[t['kind']].update([t['how']]) for t in T]
        heard = max(1, len(T) - c['masked']); cut = lambda k: {v: [sum(p[i] for r in R for n, p in r[k].items() if p and n.startswith(v)) for i in (0, 1)] for v in fw.VERSIONS}
        g.update(hard_failures=sum(bool(r['hard']) for r in R), missed_share=c['missed'] / heard, flagged_share=c['flagged'] / heard, harm=sum(len(r['harm']) for r in R), false_flags_per_loop=sum(len(r['false_flags']) for r in R) / len(R), wrong_kick_snare=sum(r['marks'][2] for r in R), marks_found=sum(r['marks'][0] for r in R) / max(1, sum(r['marks'][1] for r in R)), seconds_per_loop=float(np.median([r['seconds'] for r in R])))
        b, a = cut('before'), cut('played'); g['spoiled_cuts'] = max((x / max(1, n) for x, n in a.values())); rep.update(traps={k: dict(v) for k, v in by.items()}, cuts_before=b, cuts_after=a, hard=dict(collections.Counter(w.split(' at ')[0] for r in R for w in r['hard'])), failing_seeds=[r['seed'] for r in R if r['hard'] or r['harm'] or any(t['how'] == 'missed' for t in r['traps'])])
    if A.only in (None, 'files'): rep['files'] = files(); g['files_passed'] = sum(v == 'pass' for v in rep['files'].values()) / len(rep['files'])
    if A.only in (None, 'jobs'): J = list(pool.map(one_job, span(A.jobs))); rep['jobs'] = [dict(kind=k, seed=s, wrong=w) for k, s, w in J]; g['jobs_passed'] = sum(not w for _, _, w in J) / len(J)
    ok = {k: (v >= GATES[k] if k in ('marks_found', 'jobs_passed', 'files_passed') else v <= GATES[k]) for k, v in g.items()}; rep.update(gates={k: dict(value=round(v, 4), need=GATES[k], passed=ok[k]) for k, v in g.items()}, passed=all(ok.values()), seconds=round(time.time() - t0))
    if A.out: A.out.write_text(json.dumps(rep, indent=1))
    for k, v in rep['gates'].items(): print(f'{"pass" if v["passed"] else "FAIL":5}{k:24}{v["value"]:<10} need {v["need"]}')
    for k in ('hard', 'traps', 'cuts_before', 'cuts_after', 'files'): 
        if k in rep: print(k, json.dumps(rep[k]))
    for j in rep.get('jobs', []): print('job', j['kind'], j['seed'], 'pass' if not j['wrong'] else j['wrong'][:2])
    return 0 if rep['passed'] else 1


if __name__ == '__main__': sys.exit(main())
