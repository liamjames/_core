# Ectocore fork: status and roadmap

Status as of 24 December 2026, fork **0.28.1** on upstream core **8.1.0**,
branch `ectocore-fx-triplet-tunnel`.

This page is the overview. The detailed per-release checklist is
[docs/fork/ROADMAP.md](docs/fork/ROADMAP.md), the full history is
[docs/fork/CHANGELOG.md](docs/fork/CHANGELOG.md), and each effect's verdict is
in [docs/fork/REVIEW.md](docs/fork/REVIEW.md).

## Where things stand

- **Hardware:** **0.12.0 is tested on the v0.3 module**: played for several
  days in December 2026 with no breaking issues. The only request was that
  repeat-type effects ran far too long at high BREAK settings, which 0.13.0
  changes. 0.9.0, 0.10.0 and the 0.11.0 OTT were also listened to with no
  bugs heard.
- **Tags:** `fx-v0.13.3` (10 December 2026), `fx-v0.17.1`, `fx-v0.21.0` (16 December 2026). **0.17.1 is tested on the
  module and approved** (12 December 2026): everything from 0.14.0 to
  0.17.1 (clean downbeats, MIDI over the jack, the crash fixes, time
  signatures, whole-bar Amen loops, MODE effects before the limiter). It
  is the next release, `fx-v0.17.1`, and is merged into `main`, which from
  here carries the fork's tested releases. **0.21.0 passed on the module**
  (16 December 2026): AMEN bars on a kick in odd meters and the slower
  boot display; 0.18.1's MIDI fixes were confirmed on 15 December.
- **0.13.0** (shorter repeats) played on the module: effects fine. It
  showed most loops starting on their second slice at boot under an
  external clock. 0.13.1 tried a fix that would have put the loop a pulse
  late against the clock; **0.13.2** withdraws it (same behaviour as
  0.13.0). A USB serial trace found the cause: with two clock pulses per
  slice, each slice was replaced on its second pulse. **0.13.3** fixes it
  and **passed on the module** (10 December 2026).
- **Branch size:** 26 commits and about 6,700 added lines over upstream
  v8.1.0, across 51 files, all behind `INCLUDE_ECTOCORE`.
- **Upstream drift:** `main` has 14 upstream commits since v8.1.0 (VCV Rack
  toolchain, sample manager fixes, CI). None change the firmware sources,
  so no rebase is needed yet. The root `Makefile` now includes
  `rack/library.mk`; check the `ectocore_beta_hardware` target still builds
  if the fork ever moves onto them.

## Work done to date

### Base (`ectocore-beta-8.1.0`, 2 December)

- CI workflow that builds only the v0.3 BETA firmware on core 8.1.0.
- Analog-style output limiter: the mix runs with headroom and is restored at
  the end, so sums above full scale no longer wrap.
- Turning the BREAK knob down now stops running grimoire effects.

### The fork, 0.1.0 to 0.15.0 (3–10 December)

| Version | What changed |
|---|---|
| 0.1–0.6 | Triplet beat repeat and slice tunnel replace delay and reverb. First OTT (later removed). Clock-locked FX. Amen knob as full-length Turing-style slice loops, weighted by kick and snare slices. Snare-weighted and extreme retriggers on tight slices. Hard limits on BREAK time stretch. |
| 0.7.0 | `break_intensity()`: the BREAK knob runs from jungle (10 o'clock) to breakcore (2 o'clock); retriggers, beat repeat and triplet repeat scale with it. Design, review, roadmap, versioning and changelog docs. Fork version in build names. |
| 0.7.1 | OTT compiled out (it made the output choppy). |
| 0.7.2 | 0.7–1.5 ms fades on slice jumps instead of 10 ms, so retriggered hits keep their attacks. |
| 0.8.0 | Amen groove evolution: kick insertion, shuffle moves, the attenuverter as a Turing mutation rate (locked at 12 o'clock). |
| 0.8.1 | Slice tunnel keeps its hits switching in and out. |
| 0.8.2 | Beat repeat runs once per block, not once per playback stream: fixes high-BREAK choppiness. Confirmed on the module. |
| 0.9.0 | Tone effects (distortion, loss, bitcrush, filter, pitch, tape stop) scale with intensity and gain variations. |
| 0.10.0 | Rhythmic BREAK edits (swing, double, skip, ghost, half time, double speed, regroup) replace the autopan. Comb kept as it is. |
| 0.11.0 | OTT rebuilt as a two-band upward compressor that never turns a hit down. |
| 0.11.1 | OTT on by default after a listen on the module. |
| 0.12.0 | Fork version on the boot LEDs, CPU headroom report build, release workflow for `fx-v*` tags. **Tested on the module.** |
| 0.19.1 | Boot version display readable on the module: red/green/blue phases for MAJOR/MINOR/PATCH, beads on every other LED (yellow 10, white 5, colour 1). **Untested.** |
| 0.20.0 | Panel sample and bank changes on the next beat 1; AMEN odd-meter rebuild in groups of 2 and 3. **Rejected on the module** (knob too slow, loops too repetitive). |
| 0.20.1 | 0.20.0 withdrawn; boot version slower (2 s per number, played twice). **Passed with 0.21.0.** |
| 0.21.0 | AMEN in odd meters: every bar starts on a kick (the nearest kick slice), otherwise as 0.17.0. **Tested and passed on the module** (16 December 2026). |
| 0.21.1 | Sample sets step 0: the `_cpu` debug build prints SD scan, read and bank-change times and free heap. Default build unchanged. Measured on the module. |
| 0.22.0 | Sample sets step 1: `sets/001` … `sets/128` on the card, CC 90 picks the set on beat 1, `index.bin` per set. **Works on the module** (owner, 18 December 2026), with a short gap on each change. |
| 0.23.0 | Sample sets step 2: the next set is read while the current one plays and swaps in on beat 1 with no gap (first sample preloaded; rest of the bank loads after). A set's first visit still has the gap. **Untested.** |
| 0.24.0 | Every set without an `index.bin` gets one at power-on (mode LEDs flash while it works), so first visits are gap-free too. **Plays on the module** (owner, 19 December 2026; set indexing not reported). |
| 0.25.0 | Up to 31 kick, snare and other markers a lane (was 16), for the ReeseGen v2.14 banks. **Broken on the module:** no sound at power-on with a full card of 32-slice banks (the bank details no longer fitted the startup memory hold). |
| 0.25.1 | 0.25.0 fix: the startup memory hold is 8 KB on the Ectocore (was 16 KB), so the 31-marker banks load. **Passed on the module** (19 December 2026). |
| 0.25.2 | Audit release: the stop save waits for the audio core to park, core 0 stack 4 KB, no stray LED driver on the audio pin, 10.75 KB of unused sequencers gone, hot audio code in RAM. **Broken on the module:** crashed at boot (ring stuck on red, no sound, no USB), the LED driver change left a pointer NULL. |
| 0.25.3 | 0.25.2 fix: the LED driver block is back as in 0.25.1; everything else from 0.25.2 stays. **Boots and plays on the module** (21 December 2026); the 0.25.2 stop checks are still open. |
| 0.26.0 | One-shots in the slice tunnel (BREAK 8): with one-shots in the bank, the tunnel drops in the start of one for one or two slices, then the loop rejoins in time. **Untested.** |
| 0.27.0 | Gap-free CC 89/90 changes to another bank: the new sample is read before beat 1 and takes over on it like a step change, effects keep running, the rest of the bank loads just after. **Untested.** |
| 0.33.0 | Branch `test-long-break-compose`, **on test** (owner, 1 January 2027): one composer after Long Break, with AMEN as invention and BREAK as energy. It changes what both knobs do, so it stays on its branch until the owner is sure. |
| 0.32.0 | Branch `test-amen-phrases`, **on test** (owner, 1 January 2027): AMEN writes themes A and B with calls and answers from pieces of mixed length, and goes on without end. Needs banks with even 1/8 slices; a tag says where not to cut. |
| 0.31.3 | Branch `test-musical-amen-break`, **on test** with banks of clean 1/8 slices (owner, 1 January 2027). AMEN never cuts finer than a loop's slices. |
| 0.31.0-0.31.2 | The same branch: AMEN and BREAK by the phrase. AMEN's cuts inside the half-bar slices doubled and clipped hits (BS-28), so the module went back to 0.30.0. |
| 0.30.0 | Test branch `test-fills-and-groups`: BREAK fills in the last group of every 4th bar and thins out in bar 1; its regroup edit plays the bar's own groups (2+2+3 in 7/8). **The current firmware** (owner, 1 January 2027), not merged yet. |
| 0.29.1 | Time stretch, rhythmic edits and extreme retriggers no longer run over beat 1 after a slice the bar cuts short (7/8 with 1/4 slices, BS-27). **Untested.** |
| 0.29.0 | Time signature, grouping and bar from WITCHLETS (CC 85, 86, 87, 102): downbeats follow it through signature changes, sections and lost clocks; BREAK and AMEN keep the groups in 7/8, 6/8 and 3+3+2. Bars per clean downbeat moved to CC 88. **Untested.** |
| 0.28.1 | Trig out follows the effects: no triggers from slices hidden under a repeat, from near-silent retriggers or fades, and a kick inside a repeat triggers each time (BS-24). **Untested.** |
| 0.28.0 | Slice mute over MIDI: CC 102 at 64-127 mutes the slices from the next step, 0-63 brings them back, with the loop running on underneath so it returns in sync. Trig out no longer misses hits after slice jumps and in retriggers (BS-23). **Untested.** |
| 0.19.0 | Bank and sample over MIDI in one CC: CC 89 (banks 1-8) and CC 90 (banks 9-16), value = bank x 16 + sample, on the next beat 1. **Untested.** |
| 0.18.1 | MIDI jack fixes: audio no longer silent with MIDI connected at power-on (clock stop now works under MIDI clock), the clock counts as stopped once the cable is out, and line noise while plugging is ignored. Fixed on the module (owner, 15 December 2026). |
| 0.18.0 | Half and double time against the MIDI clock: SD card file `midi_clock-half` or `midi_clock-double` sets the default, MODE + MULT halves it and back on the next bar line. **Half time passed on the module** (16 December 2026); double time not reported. |
| 0.17.1 | MODE layer digital effects (wavefold, smear, 8-bit, jitter, tremble, sub) run before the OTT and the output limiter. **Tested on the module; release `fx-v0.17.1`** with 0.14.0–0.17.0. |
| 0.17.0 | Time signatures: CC 87 sets the beat unit (7/8 = CC 85 7, CC 87 8); one bar length for clean downbeats, the MIDI realign and the Amen knob, whose loops are whole bars and whose moves read the meter. Tested with 0.17.1. |
| 0.16.0 | Under MIDI clock the loop realigns every 4 bars of CC 85 beats (20 in 5/4) instead of every 16 beats. Tested with 0.17.1. |
| 0.15.1 | MIDI stability: clock/start/stop out queued for the main loop instead of entering USB from interrupts; no flash save on a MIDI stop; CC 0 (Bank Select) no longer reboots into the loader; CCs on the MIDI input jack; bars under MIDI clock count from the start. Tested with 0.17.1. |
| 0.15.0 | MIDI on in the v0.3 build (USB and the MIDI input). CC 85 beats per bar, CC 86 bars per protected downbeat; CC 18 and 24 drive the Amen Turing controls. On the module: start/stop hangs and crashes, CC 85 had no audible effect (fixed in 0.15.1). |
| 0.14.0 | Clean downbeats: BREAK effects rarely start on the bar's first slice and mostly end at the barline. Tested with 0.17.1. |
| 0.13.3 | Loops stay on the external clock's grid: with two pulses per slice they ran a pulse early (upstream rounding). Clock trace debug build (`_clk`). **Tested on the module.** |
| 0.13.2 | Withdraws 0.13.1 (back to 0.13.0 behaviour). |
| 0.13.1 | Tried to start loops on slice 1 at boot under an external clock; withdrawn, it could put the loop a pulse late. |
| 0.13.0 | Beat repeat, retriggers, extreme bursts and triplet repeat mostly one slice long (two about 20 %, three rarely), at every BREAK position. Fully right they were 2–12 slices. |

## Open items

From [docs/fork/ROADMAP.md](docs/fork/ROADMAP.md):

0. **Still to try:** gap-free sample set changes (0.23.0, 0.24.0);
   CC 89/90 changes landing on beat 1; half and double time (the SD card file and MODE +
   MULT).
0. **Listen to 0.14.0** (clean downbeats) under the external clock: downbeats
   mostly dry, nothing cut harshly at the barline.
1. **Record the CPU budget (0.12.0).** Run the `_cpu` build at 180 BPM with
   BREAK fully right, and note each effect's mean and max load in
   `docs/fork/REVIEW.md`.
2. **High-BREAK choppiness follow-up (0.8.2).** Only if anything is still
   heard: use grimoire runes to enable one effect at a time at full BREAK and
   find the one responsible.
3. **1.0.0, hardware-verified:**
   - a listening pass of every effect at 10, 12, 2 o'clock and fully right,
     on Amen, Think, Apache and a long sample without transient data;
   - no audio dropouts with every effect active at once at 180 BPM;
   - Amen positions repeat exactly over 64 bars with the attenuverter at
     12 o'clock, and fully left rerolls;
   - owner sign-off, then the owner tags `fx-v1.0.0`.

## Suggested next steps

In order:

1. **Push the `fx-v0.13.3` tag** from a local clone:
   `git fetch origin && git tag fx-v0.13.3 3beaaef && git push origin fx-v0.13.3`.
2. **Run the `_cpu` build** and record the budget (open item 1). It tells
   us how much room is left before adding anything, and whether the 1.0.0
   "every effect at once" test can pass.
3. **Do the 1.0.0 listening pass** (open item 3) and note anything heard in
   `docs/fork/REVIEW.md`. Fix in PATCH releases.
4. **Planned (owner requests, 15 December 2026)**, details in
   [docs/fork/ROADMAP.md](docs/fork/ROADMAP.md):
   - one-shot samples an effect can play in place of a slice: built in
     0.26.0 (the slice tunnel plays them);
   - sample sets: steps 1 and 2 are built (0.22.0, 0.23.0; 0.24.0 indexes every set at power-on); CC 89
     changes to another bank are gap-free since 0.27.0 (one sample read
     ahead, not a second arena); next is sample manager export
     (scope: [docs/fork/SETS.md](docs/fork/SETS.md)).
5. **Optimisations from the 19 December audit**:
   [docs/fork/OPTIMISATIONS.md](docs/fork/OPTIMISATIONS.md). S1, S2, R1 and
   C1 are in 0.25.2 (S3 crashed the module at boot and is undone in
   0.25.3); the rest wait for the owner's choice. Smoother CC bank changes
   followed in 0.27.0. Budgets:
   [docs/fork/BUDGETS.md](docs/fork/BUDGETS.md).
6. **Later, from the roadmap:**
   - grimoire rune presets for the zones ("jungle", "breakcore") in the web
     tool;
   - a written rebase procedure for the next upstream core version;
   - finding transients at load time for samples with no transient data,
     so more slices count as tight.

## Known risks to watch on the module

From [docs/fork/REVIEW.md](docs/fork/REVIEW.md): the short fades may tick on
loud low notes; the OTT lifts hiss after long gaps fully right; the tone
effect loudness was measured on one synthetic break; retriggers top out at
about 80 per second (one phase change per 10 ms block); slices in long
samples may have no transient data.
