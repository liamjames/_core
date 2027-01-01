# The autonomous loop

For an agent that builds or improves the app without anyone watching. It ends when
every gate passes on loops it has never seen and the optimisation review is done.

## Each round

1. `python3 loop.py status`, then read the last report's failing seeds. Pick **one**
   fault: the one that costs the most score.
2. Say what causes it before changing anything: `synth.make(SEED)` gives the loop and
   the truth. Write the cause into the note.
3. Make one change. Build.
4. `python3 loop.py try "cause, change" -- ENGINE`. It scores the engine on the fixed
   loops, on every seed that ever failed, and on 24 loops nobody has seen.
5. Kept: commit, with the ledger. Refused: take the change back out. Do not argue with
   it, and do not change a test to get through.
6. Three refusals in a row: stop tuning. Write down what the failing seeds share and
   take a different approach.

Every failing fresh seed joins `corpus.json`, so the tests get harder as the app gets
better and no fault comes back unseen.

## The gates

| Gate | Needs |
|---|---|
| Format rules broken, or the firmware's own reader refuses a file | 0 |
| Early strikes neither mended nor shown as unsure | 0 |
| Sound changed where nothing was wrong | 0 lines |
| Strikes left to the owner | 15 % at most |
| Sound lines called unsure | 1 in 2 loops at most |
| Main kicks and snares marked; anything else marked as one | 99 %; 0 |
| Cuts that 0.32.0 and 0.33.1 really make that double or clip a strike | 0.5 % |
| File handling: undo, twice, stopped at any moment, disk full, refusals | all |
| Jobs in plain words, checked on the files | all |
| Time per loop | 1 s |

A perfect result scores 0.3 % on the cuts, so 0.5 % is hard but possible.

## Agent jobs

`tests/jobs.py new SEED FOLDER` writes a card and a request such as "move the hat at
0.644 s 8 ms later and save". An agent does it **in the window**, by what it sees there,
with no access to the engine, the tests or this file. `jobs.py check SEED FOLDER` then
looks only at the files. A job that passes by command but not in the window is a fault in
the window: a label nobody finds, a handle too small, a step too many. Record the steps
and the wrong turns, and mend the worst one.

Run 7 jobs (one of each kind) after every change to the window, 21 before a release.

## When tests may change

Only to add a fault the tests missed, or to mend a test that is wrong. Never in the same
commit as the engine. `tests/selftest.py` must pass: it holds a perfect loop, an untouched
one and deliberately bad ones against the judge. Then score the best version again, since
old scores no longer compare.

What the made-up loops cannot tell is whether it sounds right. Listening by the owner
overrules any score: what they report becomes a new kind of trap in `tests/synth.py` first,
and is mended second.

## Optimisation review

After all gates pass, with the gates as the fence:

1. Measure: a card of 128 loops checked and processed, peak memory, time to open, frames
   per second while dragging over 8 bars, size of the program.
2. Take the slowest thing first. Keep a change only if it is at least 10 % better at what
   it was for and every gate still passes.
3. Read the code once for what can go: dead paths, things written twice, settings nobody
   needs.
4. Done when two rounds find nothing worth keeping, or these hold: 128 loops in 30 s, 60
   frames a second, under 300 MB of memory, open in 1 s, under 20 MB.

## Never

- Commit audio, or anything about the owner's banks beyond counts. This repository is public.
- Write to a real card or to the owner's folders. Tests work on copies.
