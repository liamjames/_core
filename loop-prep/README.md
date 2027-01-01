# Ectocore Loop Prep

Tests and workflow for an app that prepares loops for the Ectocore fork's firmware, 0.32
and later. The app itself is not built yet.

    python3 tests/selftest.py                          are the tests themselves right?
    python3 tests/run.py python3 engines/baseline.py   score an engine
    python3 loop.py status                             where the improvement loop stands

Needs Python 3.11 or later, numpy and a C compiler, on Linux.

- `tests/synth.py` makes loops with known faults; `judge.py` compares the result with the
  sound that should have been there; `fw.py` runs the firmware's own reader and composer
  (copies in `tests/firmware/`, each with its commit) to see where it cuts.
- `tests/jobs.py` makes jobs in plain words for an agent using the window.
- `engines/baseline.py` is the prototype `dev/fork-slices/slices.py` from branch
  `test-musical-amen-break`, with safe file handling around it.
- [CONTRACT.md](CONTRACT.md): what an engine must do. [WORKFLOW.md](WORKFLOW.md): the loop.
