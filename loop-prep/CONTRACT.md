# What an engine must do

The engine is one command. The window calls the same code, so what the tests prove
about the command holds for the window. Every call prints one JSON object.

    prep check   CARD --backup DIR [--bank N] [--slot N]
    prep process CARD --backup DIR [--bank N] [--slot N] [--edits FILE]
    prep undo    CARD --backup DIR [--bank N] [--slot N]
    prep recover CARD --backup DIR

`CARD` holds `bank1` to `bank16`, or `sets/NNN/bank1` and so on. `check` never writes.

    {"loops": [{"bank": 1, "slot": 0,
                "status": "clean | needs work | unsure | done | original | cannot | failed",
                "why": "the reason, for cannot and failed",
                "notes": ["things mended or worth knowing"],
                "lines": [{"line": 5, "ms": -12, "db": -20,
                           "state": "early | fixed | moved | uncut | unsure | kept"}]}]}

`line` counts 1/8 lines from 0. Frames count from the start of the loop, without the
half-second copies.

Edits, in the order they were made:

| op | fields | what it does |
|---|---|---|
| `move_hit` | `at`, `to` (frames) | moves one hit and its marker, and fills the place it left |
| `envelope` | `points`: `[frame, dB]` | straight lines in dB between the points, 0 dB outside them |
| `tag` | `line`, `cut` (bool), `kick`, `snare` | `cut: false` adds 4 to the slice's tag |
| `marker` | `lane`, `at`, `to` (either may be null) | adds, moves or removes a marker |
| `repair` | `line`, `how`: `remove`, `move`, `keep` | overrules the suggestion at one line |
