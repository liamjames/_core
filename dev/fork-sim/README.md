# Fork simulation models

Python models of fork DSP and pattern logic, used to check a change before it
is written in C (see `AGENTS.md`). Plain Python 3, no dependencies. Run from
this folder, for example `python tg.py`.

| File | Models |
|---|---|
| `ott5.py` | `lib/ott.h` since 0.11.0: the two-band upward compressor on the break and on rendered effects (hits against dry, onset bursts, lift, level, bass ripple, hiss, bypass, overflow) |
| `ottlib.py` | Fixed-point helpers shared by the pre-0.11.0 OTT models (log2/exp2 tables, clips, roll picks) |
| `ott4.py` | The OTT before 0.11.0: lookahead, soft floor, loudness compensation, transient guard |
| `brk.py` | A synthetic 170 BPM break over hiss, plus measurement helpers |
| `tr.py` | Transient preservation under retriggers, beat repeats and compression tails (pre-0.11.0 OTT) |
| `tg.py` | The pre-0.11.0 OTT transient guard against the break: hit level against dry |
| `amen4.py` | `lib/amen_turing.h` since 0.17.0: loops of whole bars in any time signature (CC 85/86), meter-aware thresholds and shuffle moves; checks 4/4 against 0.8.0, bars, range, nesting |
| `amen3.py` | `lib/amen_turing.h` from 0.8.0 to 0.16.0: kick insertion, shuffle moves, mutation rate, nesting and range checks |
| `amen.py`, `amen2.py` | Earlier versions (0.4.0, 0.5.0) of the Amen loop |
| `burst.py` | `lib/tripletrepeat.h`: the burst control path, block by block |
| `brep.py` | The beat repeat inside the playback engine: run on both streams of a slice jump (0.8.1) against once per block (0.8.2) |
| `tone.py` | `lib/break_tone.h` and the 0.9.0 variations: distortion and loss loudness and gains, bitcrush error, duration skew, variation odds |
| `rhythm.py` | `lib/break_rhythm.h`: the rhythmic edits against the block-quantised playback engine; flams, cut attacks and rejoin, with and without the pre-roll |
| `replen.py` | Lengths of the repeat-type BREAK edits (beat repeat, retriggers, extreme bursts, triplet repeat): 0.12.0 against 0.13.0 at each knob zone |
| `clockstart.py` | Boot under a running external clock: the first slices played when pulses arrive before the sample is ready (0.13.0 against 0.13.1) |
| `clockslice.py` | External clock pulse to slice mapping: upstream's rounding (a pulse early with two pulses per slice) against the fork's (0.13.3) |
| `amen5.py` | Withdrawn (in 0.20.0 only, too repetitive on the module): the odd-meter rebuild (groups of 2 and 3, kick/snare hits, fills, per-pass re-picks); checks hits, beat 1, fills, range, nesting and 4/4 against amen4 |
| `amen7.py` | `lib/amen_turing.h` since 0.21.0: in odd meters each bar starts on a kick (the nearest kick slice), everything else amen4; checks beat 1, other steps, 4/4 and range |
| `amen6.py` | Proposed 16 December 2026, not chosen (not in the firmware): AMEN in odd meters by splicing whole beats of the break, a kick-led beat on every beat 1, splices keep the opening hit; amen4 moves on top; checks beat 1, range, roles, nesting and 4/4 against amen4 |
| `midiclock.py` | MIDI clock rate (0.18.0): half, normal and double time, the switch on a bar line, and the 4-bar realign at every rate and meter |
| `downbeat.py` | Clean downbeats (0.14.0): how often BREAK effects play on the bar's first slice, before and after |
| `witchlets.py` | The bar from WITCHLETS over MIDI (0.29.0): the sequencer's downbeats that are the module's clean beat 1, 0.28.1 against 0.29.0, and BREAK edits over the groups of 7/8 |
| `phrase.py` | Fills by phrase (0.30.0): BREAK's dice with the real chance, length and rest tables over the 4-bar phrase, in 4/4 and 7/8, with and without the fill rule |
| `jumps.py` | What is left of each hit where the module jumps (BS-31): `jumps.c` runs AMEN and BREAK by the phrase (and 0.30.0's AMEN) with the audio core's blocks, fades and 28 ms read-ahead on real loops, with the timing of 0.33.1 and of 0.33.2; `--out DIR` renders both |
| `groove.py` | AMEN and BREAK by the phrase (since 0.33.0 one composer for both knobs, `lib/groove_compose.h`): runs the firmware's own code (compiled by `test/groove/host.c`) on made-up loops, or on a WAV with its `.info`, in 14 meters at 140 and 200 BPM and 11 places of the knobs. Checks exact repeats, that nothing sounds that was not written, where cuts land, the one and the backbeat, that every kick and snare is struck, and the limits on repeats; `--out DIR LOOP.wav` renders it, `--bpm 200` at another tempo and `--slices 8,16` as if it had been saved with longer slices |
| `bankchange.py` | CC 89/90 to another bank on beat 1 (0.27.0): the old path's fade, load gap and off-grid return against the gap-free swap, and how early the CC must come |
| `tunnel.py` | The slice tunnel with one-shots (0.26.0): the one-shot's window on the loop's grid, the rejoin slice on both clocks, both directions and with the Amen loop, short one-shots, the barline clip |
| `xfade.py` | The playback crossfade on slice jumps and the beat repeat fades, against each hit's attack |

For the whole firmware rather than a model of one part, use `test/module/run.py`: it
compiles the renderer, the timer and the control loop for the desktop and logs every
read of the sample file.

Keep a model in step with its C header when either changes.
