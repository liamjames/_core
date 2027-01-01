#!/usr/bin/env python3
"""The self-improving loop's memory and its judge. An agent makes one change at a
time; this decides whether it stays. See WORKFLOW.md.

    loop.py try  "what was changed and why" -- ENGINE...    score it, keep or refuse it
    loop.py status

A change is kept when nothing that passed before fails now, the score is better,
and loops it was never tuned on are no worse. Seeds that fail join corpus.json for
good, so a fault that was mended once stays mended."""
import json, shutil, subprocess, sys, tempfile, time
from pathlib import Path

HERE = Path(__file__).parent; BEST, CORPUS, LEDGER = HERE / 'best.json', HERE / 'corpus.json', HERE / 'ledger.jsonl'
load = lambda p, d: json.loads(p.read_text()) if p.exists() else d
UP = ('marks_found', 'jobs_passed', 'files_passed')
SCALE = dict(hard_failures=24, harm=100, wrong_kick_snare=20, false_flags_per_loop=5, flagged_share=1, missed_share=1, spoiled_cuts=.1, seconds_per_loop=10)


def score(r):
    """How far it is from passing every gate: 0 is done."""
    return sum((max(0, g['need'] - g['value']) if k in UP else max(0, g['value'] - g['need'])) / SCALE.get(k, 1) for k, g in r['gates'].items())


def gate(engine, *args):
    out = Path(tempfile.mktemp(suffix='.json')); p = subprocess.run([sys.executable, str(HERE / 'tests/run.py'), *engine, *args, '--out', str(out)], capture_output=True, text=True)
    if not out.exists(): sys.exit('the gate itself failed:\n' + p.stderr[-2000:])
    return json.loads(out.read_text())


def main():
    rows = [json.loads(x) for x in LEDGER.read_text().splitlines()] if LEDGER.exists() else []; best = load(BEST, None); corpus = load(CORPUS, [])
    if sys.argv[1:] == ['status'] or len(sys.argv) < 2:
        print('no version yet' if not best else f'best: round {best["round"]}, {best["score"]:.4f} from done, held-out {best["held_score"]:.4f}'); [print(f'{r["round"]:4} {r["verdict"]:8} {r["score"]:.4f}  {r["note"]}') for r in rows[-12:]]; return 0
    note = sys.argv[2]; engine = sys.argv[sys.argv.index('--') + 1:]; n = len(rows) + 1
    known = [s for s in corpus if s >= 24]; r = gate(engine, '--seeds', '0:24', '--extra', ','.join(map(str, known))); s = score(r); why = []
    # loops nobody has tuned on: another window every round, and the best version is scored on the same one
    lo = 1000 + n * 24; fresh = f'{lo}:{lo + 24}'; h = gate(engine, '--only', 'sound', '--seeds', fresh); hs = score(h)
    if best:
        lost = [k for k, g in r['gates'].items() if not g['passed'] and best['gates'].get(k, {}).get('passed')]
        if lost: why.append('no longer passes: ' + ', '.join(lost))
        if s >= best['score'] - 1e-6: why.append(f'not better ({s:.4f}, best {best["score"]:.4f})')
        b = score(gate(best['engine'], '--only', 'sound', '--seeds', fresh)) if Path(best['engine'][-1]).exists() else best['held_score']
        if hs > b + .01: why.append(f'worse on fresh loops ({hs:.4f}, best {b:.4f})')
    kept = not why; dry = 0 if kept else 1 + next((i for i, x in enumerate(reversed(rows)) if x['verdict'] == 'kept'), len(rows))
    with LEDGER.open('a') as f: f.write(json.dumps(dict(round=n, time=time.strftime('%Y-%m-%d %H:%M'), note=note, verdict='kept' if kept else 'refused', why=why, score=round(s, 5), held_score=round(hs, 5), gates={k: g['value'] for k, g in r['gates'].items()})) + '\n')
    new = sorted({*corpus, *h['failing_seeds'][:4]}); CORPUS.write_text(json.dumps(new) + '\n')
    if kept and Path(engine[-1]).is_file() and not engine[-1].endswith('.py'):         # a built program: keep a copy, so the next one has something to be compared with
        keep = HERE / '.best'; keep.mkdir(exist_ok=True); engine = [*engine[:-1], shutil.copy2(engine[-1], keep)]
    if kept: BEST.write_text(json.dumps(dict(round=n, note=note, engine=engine, score=s, held_score=hs, gates=r['gates']), indent=1) + '\n')
    print('kept' if kept else 'refused: ' + '; '.join(why)); print(f'score {s:.4f}, fresh {hs:.4f}')
    if kept and r['passed'] and h['passed']: print('ALL GATES PASS, also on fresh loops: go to the optimisation review')
    if dry >= 3: print(f'{dry} rounds without a gain: stop tuning this idea. Read the failing seeds, write down what they share, and try a different approach')
    return 0 if kept else 1


if __name__ == '__main__': sys.exit(main())
