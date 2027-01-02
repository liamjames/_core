# Roadmap

Ordered by priority. Each release follows [VERSIONING.md](VERSIONING.md).
Each item traces back to a verdict in [REVIEW.md](REVIEW.md) or a principle in
[DESIGN.md](DESIGN.md).

## 0.7.0: BREAK intensity

- [x] `break_intensity()`: 0 at 10 o'clock (jungle), 146 at 2 o'clock
      (breakcore), 256 fully right, with mild-to-extreme picking.
- [x] Retriggers: rates (1/8–1/32 at 10 o'clock, up to 1/128 fully right),
      roll length, pitch-step size, chance of an extreme burst, two-slice
      bursts and burst speed and bend all scale with intensity.
- [x] Beat repeat: loop length (1/4 to 1/64) and duration scale.
- [x] Triplet repeat: smaller triplets and two-slice bursts scale. The safety
      limit now works from the burst length.
- [x] Design philosophy, effects review, roadmap, versioning, changelog,
      agent instructions.
- [x] Fork version in CI artifact names.

## 0.7.1: OTT switched off

- [x] Compile the OTT out (`ECTOCORE_OTT` in `lib/ott.h`). It made the
      output choppy during some effects.

## 0.7.2: short fades on jumps

- [x] Slice jumps, beat repeat and triplet repeat fade over 0.7–1.5 ms
      instead of 10 ms, so retriggered hits keep their attacks.

## 0.8.0: AMEN groove evolution

- [x] **Kick insertion.** From about 12 o'clock, changed steps next to
      existing kicks become kick slices: first double kicks on the off-16th
      after a kick, then rolls of two or three kicks into the snare. Nested
      thresholds, as for the other changes; the backbeat is protected.
- [x] **Attenuverter as Turing mutation rate.** Replace the non-repeating
      `probability_of_random_jump` with a per-loop mutation chance. Each pass
      of the loop may flip a register bit or redraw a step, so the loop
      drifts slowly but each pass repeats. 12 o'clock means locked.
- [x] **Shuffle moves.** Swap pairs of 16ths within a beat, and displace by
      one 16th, keeping the 8th-note feel.
- [x] Balance snare snapping against kick insertion fully right
      (`dev/fork-sim/amen3.py`).

## 0.8.1: slice tunnel fades

- [x] Sample switches on a slice jump land on a slice start with short
      fades, so the tunnel keeps its hits in and out.

## 0.8.2: high-BREAK choppiness (blocking)

New effects wait until this is confirmed fixed on hardware.

- [x] The beat repeat ran on both playback streams of every slice jump,
      which doubled hits in its recording and made it skip while looping.
      Fixed, along with loop lengths for stereo and tempo-matched samples.
- [x] Confirm on the module: BREAK fully right for several minutes on a
      few breaks (mono and stereo, tempo-matched and not). Listen for
      choppy patches and smeared hits.
- [ ] If anything remains, use the grimoire runes to enable one effect at
      a time at full BREAK and find the one responsible.

## 0.9.0: BREAK tone effects scale with intensity

- [x] Distortion (0) and loss (1): amount from `break_lerp`, nothing harsh
      at 10 o'clock.
- [x] Bitcrush (2): 12-bit sampler grit at 10 o'clock, heavy crush fully
      right.
- [x] Filter (3): sweeps over one or two slices, not static settings;
      resonance rises with intensity.
- [x] Pitch down and up (10, 11): depth from intensity. Remove the 120–180
      BPM dead zone. Make pitch up mostly a breakcore-zone effect.
- [x] Tape stop (15): stops faster at high intensity.
- [x] Every effect has variations (hold, ramps, alternate, random steps),
      and long effects are rarer than short ones.
- [x] Listen on the module at 10 o'clock, 2 o'clock and fully right:
      nothing harsh at 10 o'clock, the filter sweeps audible, the levels
      even. The loudness gains come from one synthetic break.

## 0.10.0: rhythmic BREAK effects

New random rhythmic effects for the BREAK knob. They fire from the BREAK
knob's odds and scale with `break_intensity()`, like every other BREAK
effect. The gate shortcut (TAP held + sample knob, `FX_TIGHTEN`) stays as
it is: it is a separate manual control, not part of this work.

Gating sounds unpleasant on many breaks, because it cuts each hit's body
and the room around it. None of the new effects may gate or chop the
break. Every hit stays whole.

- [x] **A pool of transient-preserving rhythmic effects**, for example:
  - half-time for one or two slices;
  - a skipped or doubled 16th;
  - a slice played twice at double speed;
  - a ghost-note echo of the last snare;
  - a swing push on off-16ths.

  Each one starts on a slice boundary with the short fades from
  `lib/slice_fade.h`, and rejoins the grid. At 10 o'clock they are jungle
  edits; further right they get denser and more chaotic.
- [x] **Autopan (9) slot.** Draw from this pool instead of panning.
      Done in 0.10.0 (`lib/break_rhythm.h`): swing, double, skip, ghost,
      half time, double speed and regroup.
- [x] Listen on the module at 10 o'clock, 2 o'clock and fully right: the
      edits in time, no flams or clicks, the ghost notes quiet but heard.
      No bugs heard on 0.10.0.
- [x] **Comb (6).** Confine it to the breakcore zone, or give its slot to
      this pool too. Decide by ear on hardware. Kept as it is (the 0.9.0
      variations), decided on the module after 0.10.0.

## 0.11.0: OTT rework

Bring the OTT back only once it passes a listening test on the module.

- [x] **Find the choppiness.** Not recorded on hardware, but the old OTT
      had five ways to move the gain on its own: settings rolled on the
      beat, the transient guard switching on retriggered onsets, loudness
      compensation, a reset to dry and 20 ms fade back in after every
      muted block (the gate, stops, CPU overruns), and 64-bit maths that
      could push the CPU into an overrun, which mutes the output. 0.11.0
      drops all five.
- [x] **Simpler design.** Done in 0.11.0 (`lib/ott.h`): a two-band upward
      compressor with no per-roll changes. Its depth follows the BREAK
      knob, and it never turns a hit down.
- [x] **Model the effects too.** `dev/fork-sim/ott5.py` runs it on
      rendered retriggers, beat repeats, the gate, tape stops and rolls.
- [x] **Hardware sign-off.** Listen under every effect at 10, 12, 2
      o'clock and fully right: no choppiness, no hiss swelling in gaps,
      hits as punchy as dry. No bugs heard on the 0.11.0 listening build;
      `ECTOCORE_OTT` is defined in the default build since 0.11.1.

## 0.12.0: tooling

- [x] Show the fork version on the LEDs at boot. Leave the sysex version
      untouched, because the web tool checks it. Done in 0.12.0: green
      ring LEDs for MINOR, blue for PATCH, red mode LEDs for MAJOR.
- [x] Release workflow: on a hardware-verified `fx-v*` tag, attach the .uf2
      to a GitHub Release. Done in 0.12.0 (the `release` job), with the
      version's changelog entry as the notes. Not yet run: it needs a tag.
- [x] A CPU headroom report from the audio profiler (`AP_MEASURE`) in a
      debug build, to keep a budget per effect. Done in 0.12.0
      (`lib/cpu_report.h`, CI input `cpu_report`).
- [ ] Record the budget: run the `_cpu` build at 180 BPM with the BREAK
      knob fully right and note each effect's mean and max load in
      [REVIEW.md](REVIEW.md).

## 0.13.0: shorter repeats (from listening to 0.12.0)

0.12.0 played on the module for several days with no breaking issues. The
one request: repeat-type effects last far too long at high BREAK settings.
Most should be one slice, and only very rarely more than two.

- [x] One length rule for the beat repeat, retriggers, extreme bursts and
      triplet repeat (`break_repeat_slices`): one slice about 80 %, two
      about 20 %, three at most about 2 % fully right.
      Model: `dev/fork-sim/replen.py`.
- [x] Listen on the module at 12, 2 o'clock and fully right: edits mostly a
      single slice, the knob still busier further right. Effects fine on
      0.13.0.

## 0.13.1: loops start on slice 1 at boot

- [x] Under an external clock, most loops started on their second slice
      after power-on (Amen fully left). The clock start's slice 0 was lost
      while the sample loaded. Fixed: the first playable pulse after a clock
      start plays slice 0. Model: `dev/fork-sim/clockstart.py`.
      **Withdrawn in 0.13.2:** it put the loop a pulse late against the
      clock when loading missed the start pulse.
- [ ] Find the real cause of the boot offset: is the loop out of time with
      the clock for the whole run, or does it only begin on slice 2 and then
      run in time? On the module: one slice EARLY for the whole run, also
      with BREAK fully left; clock started after boot. A `_clk` debug build
      (`lib/clock_debug.h`) traces it over USB serial. **Found from the
      trace and fixed in 0.13.3:** with two pulses per slice, upstream's
      rounding moved to the next slice on each slice's second pulse.
- [x] Confirm 0.13.3 on the module with the stock loops under the external
      clock. Passed on hardware (10 December 2026).

## 0.14.0: clean downbeats

Requested after 0.13.3 passed on the module: BREAK effects should avoid
the first slice of the bar in most instances. Option B of the scope: lower
start odds on the downbeat, and effects end at the barline.

- [x] Bar position of each published slice (`lib/break_bar.h`), on the
      external clock and the internal one.
- [x] Start odds 8 times lower on the downbeat; effects end at the barline
      7 times in 8. Model: `dev/fork-sim/downbeat.py`.
- [x] Listen on the module at 10, 2 o'clock and fully right: downbeats
      mostly dry, nothing cut harshly at the barline, the knob still busy
      enough. Approved with 0.17.1 (owner, 12 December 2026).
- [x] Set the time signature (`break_bar_beats`) and phrase length
      (`break_bar_phrase`) from a MIDI CC: CC 85 and 86 in 0.15.0, with MIDI
      on in the v0.3 build.

## 0.15.0: MIDI

- [x] `INCLUDE_MIDI` in the v0.3 build: USB MIDI and the MIDI input.
      Debug builds keep USB serial without MIDI.
- [x] CC 85 beats per bar, CC 86 bars per protected downbeat.
- [x] CC 18 and 24 drive the fork's Amen knob and attenuverter.
- [x] On the module over the MIDI jack: MIDI clock drives playback, CC 85
      moves the clean downbeats, CC 18 and 24 drive Amen (owner, 12 December 2026).
- [ ] On the module: the web tool connects over USB MIDI (not used yet).
- [x] Under MIDI clock, bars count from the MIDI start instead of
      upstream's 16-beat reset (0.15.1, `clock_in_bar_pulses`).

## 0.15.1: MIDI stability

- [x] MIDI clock/start/stop out queued for the main loop, never sent to
      TinyUSB from an interrupt.
- [x] No flash save on a MIDI stop.
- [x] CC 0 on channel 1 (Bank Select) no longer reboots into the loader.
- [x] CCs on the MIDI input jack; running status kept.
- [x] On the module: start and stop the sequencer with no hang or crash;
      CC 85 moves the clean downbeats (owner, 12 December 2026).

## 0.16.0: loop phrase from CC 85

- [x] Under MIDI clock, the loop realigns every 4 bars of CC 85 beats.
- [x] On the module in 5/4 (CC 85 = 5): the 4-bar realign works (owner,
      12 December 2026). 0.16.0 also fixed the 0.15.0 crashes.

## 0.17.1: MODE effects before the limiter

- [x] The MODE layer's digital effects run before the OTT and the limiter.
- [x] On the module: each MODE effect fully right sounds as strong as in
      0.17.0 but never hard-clips; fully left is off (owner, 12 December 2026).

## 0.17.0: time signatures

- [x] CC 87 sets the beat unit; `break_bar_ticks()` is the one bar length.
- [x] Amen loops are whole bars; thresholds and shuffle moves read the
      meter (model `dev/fork-sim/amen4.py`).
- [x] On the module: 7/8 (CC 85 = 7, CC 87 = 8) and 5/4 with the Amen knob
      at 10 o'clock and 2 o'clock: the loop turns over on the bar, BREAK
      effects keep off each bar's first 1/8 (owner, 12 December 2026).
- [ ] Owner tags `fx-v0.17.1` (approved for release and the merge into
      `main`).

## 0.18.0: half and double time

- [x] SD card setting `midi_clock-half` / `-double` for the MIDI clock
      rate; MODE + MULT halves it and back, on the next bar line (model
      `dev/fork-sim/midiclock.py`).
- [x] Half time passed on the module (owner, 16 December 2026; double
      time not reported).
- [ ] On the module, with the Performer in 5/4: `midi_clock-half` on the
      card plays the loop at half speed with bars twice as long; MODE +
      MULT switches to half time and back on a bar line, the ring flashes
      blue then green, and the loop restarts on its first slice.

## 0.18.1: MIDI jack fixes

- [x] Clock stop works under MIDI clock (the wait was 0 from power-on, so
      audio muted with MIDI connected at boot).
- [x] Noise guard on the MIDI input while a cable makes half contact.
- [x] On the module: power on with the Performer connected and running,
      audio plays; unplugging no longer races or chops (owner, 15 December
      2026).

## 0.19.0: bank and sample over MIDI

- [x] CC 89 (banks 1-8) and CC 90 (banks 9-16): value = bank x 16 + sample,
      on the next beat 1.
- [ ] On the module: CC 89 within a bank lands on beat 1; across banks the
      new bank comes in after a short load; CC 90 reaches banks 9-16.

## 0.19.1: readable boot version

- [x] Version in red/green/blue phases, beads on every other LED.
- [x] Superseded: 0.19.1 was too fast to read; the slower 0.20.1 timing
      passed at 0.21.0.

## 0.20.0: knob changes on beat 1, AMEN odd-meter grooves

- [x] SAMPLE / BANK changes from the panel wait for the next beat 1 (the
      CC 89/90 path); CV and stopped playback switch at once.
- [x] AMEN rebuild in odd meters from 10 o'clock: 2s and 3s, kick/snare
      group starts, fills; model `amen5.py`, C checked against it.
- [x] Owner listen (16 December 2026): both rejected. The knob felt
      slow and you could not audition samples; the AMEN loops were too
      repetitive. Withdrawn in 0.20.1.

## 0.20.1: 0.20.0 withdrawn, slower boot display

- [x] SAMPLE knob switches at once again; AMEN odd-meter rebuild removed.
- [x] Boot version: 2 s per number, 0.7 s gaps, played twice.
- [x] On the module: passed at 0.21.0 (owner, 16 December 2026).

## 0.21.0: AMEN bars start on a kick in odd meters

- [x] Owner's choice of three: keep the 0.17.0 AMEN, anchor each bar's
      first step to a kick (model `amen7.py`, C checked against it).
- [x] On the module: tested and passed (owner, 16 December 2026).

## 0.21.1: sample sets step 0, measurements

- [x] `[sd]` lines in the `_cpu` build: boot scan, 4 KB read, bank change
      times, arena, free heap.
- [x] On the module: the owner captured the `[sd]` lines (16 December
      2026): boot scan 1.44 s for 128 samples, 4 KB read 5.7 ms, bank change
      96–117 ms, arena 10.9 KB, free heap 22.8 KB. Recorded in
      `docs/fork/SETS.md`.

## 0.22.0: sample sets, step 1

- [x] `sets/NNN/` folders entered as the current directory; CC 90 picks
      the set on beat 1; bank 1 sample 1 of the new set.
- [x] `index.bin` per set, rebuilt when the bank folders change (host test
      `test/set_index`).
- [x] On the module: a card with `sets/001` and `sets/002`; boot, CC 90 = 1
      and 0 on the Performer; each change lands after beat 1 with a short
      gap. Owner, 18 December 2026: "It works well", but the gap is a
      problem for live play (0.23.0).
- [ ] On the module: a card without `sets/` plays as in 0.21.0.

## 0.23.0: sample sets, step 2 (gap-free set changes)

- [x] The next set read in the audio core's spare time (bank listing,
      `index.bin`, first sample's details), with the new folder made current
      only around each read.
- [x] Swap at the start of the beat-1 block, no fade; old sample fades out
      over 1.5 ms, new one starts on its first slice; rest of bank 1 loads
      in the background; seek maps at the next bank change or stop.
- [x] Host tests `test/set_index/test_next.c` and `test_swap.c`.
- [ ] On the module: CC 90 between them while playing, sent a beat
      or more before the bar line: the new set starts on beat 1 with no gap,
      no flam and no click.
- [ ] On the module: right after a set change, turn SAMPLE or send CC 89:
      the change follows within about a second and plays normally.
- [ ] On the module: CC 90 sent right on the bar line lands a bar later.

## 0.24.0: every set indexed at power-on

- [x] At power-on, any set in `sets/` without a sound `index.bin` gets one;
      the mode LEDs flash in turn while it works; ends in set 1.
- [x] Host tests: `test/set_index/test_index.c` (missing, damaged, sound
      index) and `test_swap.c` (the power-on pass over two sets).
- [ ] On the module: with new sets on the card (or their `index.bin`
      files deleted), power on: the mode LEDs flash for a while, then the
      module starts in set 1; the first CC 90 to each set is gap-free.
- [ ] On the module: a second power-on starts as quickly as before.

## 0.25.2: stability and memory (audit, 19 December 2026)

- [x] S1: the stop save written from the main loop with the audio core
      parked; host test in `test/set_index/test_swap.c`.
- [x] S2: core 0 stack 4 KB. ~~S3: no WS2812 driver on GPIO 23~~ (undone
      in 0.25.3).
- [x] Failed on the module (21 December 2026): ring stuck on red, no
      samples, no USB device. Cause: S3 left the global `ws2812` NULL.
- [x] R1: one shared empty sequencer record (10.75 KB of heap).
- [x] C1: OTT, beat repeat and saturation curve in RAM.
- [ ] On the module: boot print about 79 % memory; plays the 256-sample
      card; 20 or more stops from TAP and from the clock with no freeze,
      and a power-cycle comes back on the last bank and sample.
- [ ] Optional `_cpu` run: max load no higher than 0.25.1 (75 % with no
      BREAK effect).

## 0.25.3: 0.25.2 boot fix

- [x] S3 undone: the GPIO 23 WS2812 block in `main()` is back, so the
      global `ws2812` the BREAK and start/stop wheels draw through is set.
- [x] On the module: boots and plays the card (owner, 21 December 2026).
- [ ] On the module: the 0.25.2 checks above (stops, power-cycle).

## 0.26.0: one-shots in the slice tunnel

- [x] With one-shots in the bank (sample manager flag), the tunnel plays
      the start of one for one or two of the loop's slices, on the loop's
      grid, then the loop rejoins where it would be.
- [x] Model `dev/fork-sim/tunnel.py`, host test `test/slice_tunnel/`.
- [ ] On the module: mark one or two short hits in a bank as one-shot in
      the sample manager, rune with the slice tunnel on, BREAK at 10 and 2
      o'clock: the hits drop in for a slice or two and the loop comes back
      in time, on the internal clock and on the Performer's clock.
- [ ] On the module: a one-shot shorter than a slice: no click when the
      loop comes back.
- [ ] On the module: a bank without one-shots tunnels as in 0.25.

## 0.27.0: gap-free CC bank changes (owner, 19 and 21 December 2026)

- [x] CC 89/90 bank changes felt "a little jarring": the old path fades
      everything out on beat 1, is silent about 0.1 s while the bank loads
      and comes back off the grid (model `dev/fork-sim/bankchange.py`).
      Owner's choice: gap-free bank changes.
- [x] The new sample's details read in the background when the CC
      arrives, swapped in on beat 1 like a step change, the rest of the
      bank loaded after (`lib/fork_set_swap.h`, `FSJ_KIND_BANK`).
- [x] Host test `test/set_index/test_bank.c`: no block without the playing
      bank ready, the switch in the first block after beat 1, late CC waits
      a bar, cancel and retarget, failed reads take the old path.
- [ ] On the module (default build, Performer into the MIDI jack): CC 89/90
      to another bank a beat or more before the bar line: the new sample
      starts exactly on beat 1 with no gap, BREAK effects keep going
      through the change.
- [ ] On the module: right after such a change, CC to another sample of
      the new bank and another bank change on the next bar: both work.
- [ ] On the module: a CC sent right on the bar line lands a bar later.
- [ ] On the module: CC changes within one bank, and the SAMPLE knob, as
      before.

## 0.28.0: slice mute over MIDI (owner, 22 December 2026)

- [x] CC 102 mutes the slices from the next step, the loop runs on
      underneath and comes back in sync (`lib/slice_mute.h`).
- [x] Host test `test/slice_mute`.
- [ ] On the module (default build, Performer into the MIDI jack): CC 102
      at 127 a 1/16 before a bar line and 0 a 1/16 before a later one: that
      stretch is silent, no click, and the loop comes back on its beat 1
      with the full hit.
- [ ] On the module: the same with both CCs on the bar line itself: how
      much of the first hit is heard or lost.
- [ ] On the module: trig out is quiet while muted, clock out keeps going.
- [ ] On the module: muted, then stop and TAP + MULT to start: it plays.
- [x] Trig out misses no hits after slice jumps and in retriggers (owner's
      report, 22 December 2026; `lib/trig_out.h`, BS-23, host test
      `test/trigger_out`).
- [ ] On the module: H6, triggers stay with the kicks you hear. (Owner, 24
      December 2026: much better, but false triggers during effects.)

## 0.28.1: no triggers without a kick (owner, 24 December 2026)

- [x] Trig out follows the beat repeat, triplet repeat, retrigger level,
      fades and tape stop (`lib/trig_out.h`, BS-24, host test
      `test/trigger_out/test_effects.c`).
- [ ] On the module: H6 with BREAK up: no triggers without a kick, and the
      kicks inside a repeat trigger each time.

## 0.29.0: time signature and grouping from WITCHLETS (owner, 30 December 2026)

- [x] CC 86 bottom number, CC 87 grouping, CC 85 applies them, CC 102 = 1-4
      the bar of the phrase (`lib/break_bar.h`, `lib/midi_bar.h`, BS-25).
- [x] Every bar on a clock starts a slice (BS-26).
- [x] BREAK and AMEN keep the starts of groups when the grouping has a three.
- [x] Host test `test/meter`, model `dev/fork-sim/witchlets.py`.
- [ ] On the module: H7, with WITCHLETS 0.9 RC2.
- [ ] Owner's choice of what to use the grouping for next (kicks and snares by
      group, whole source bars per bar, fills by phrase).

## 0.30.0: fills by phrase, edits in the bar's own groups

- [x] Owner's pick (30 December 2026): ideas 3 and 5, on
      `test-fills-and-groups`, from 0.29.0.
- [x] 0.29.1: self-timed effects end before a slice the bar cuts short
      (BS-27). Take this into the working branch even if the ideas are not kept.
- [x] Fills by phrase (`break_bar_fill`, `break_bar_opening`), model
      `dev/fork-sim/phrase.py`.
- [x] Regroup in the bar's own groups (`break_rhythm_groups`).
- [ ] On the module: 4/4 with BREAK at 12 and 2 o'clock, a fill on beat 4 of
      every 4th bar and a lighter bar 1; 7/8 as 2+2+3, a rune with only
      slot 9, regroups in 2+2+3.
- [ ] Owner's verdict on each: merge, retune or drop.

## 0.31.0: AMEN and BREAK by the phrase

- [x] Owner's pick (31 December 2026): both knobs in one test build, on
      `test-musical-amen-break`, from 0.30.0.
- [x] AMEN: an idea from the loop's own hits, stated, answered and developed
      over 4 bars (`lib/groove_plan.h`).
- [x] BREAK: effects as notes in the gaps, by rune, with the owner's limits on
      pitched and fast repeats.
- [x] Model `dev/fork-sim/groove.py`, host test `test/groove`: every kick and
      snare struck once, on time and whole, through restarts, stutters, tunnels,
      sample changes and a drifting clock.
- [x] 0.31.1: AMEN moves whole slices only (owner: 0.31.0 was too messy at
      200 BPM; BS-28).
- [x] 0.31.2: AMEN's pieces follow the tempo: no 1/8s above 150 BPM (the
  owner's rule).
- [x] 0.31.3: AMEN never cuts finer than the loop's slices (BS-28), and a tool
      that makes banks with clean 1/8 slices (`dev/fork-slices/`).
- [ ] On the module: AMEN at 10, 12, 2 o'clock and right with BREAK off; then
      BREAK alone; then both, in 4/4 and 7/8.
- [x] (Superseded by 0.34.0.) Owner's verdict: is it more musical than 0.30.0, is AMEN too repetitive
      (as 0.20.0 was), is BREAK sparse enough at 10 and wild enough at 5
      o'clock?

## 0.32.0: AMEN without end

- [x] Themes A and B, call and answer, mixed piece lengths on the bar's groups,
      chapters of 32 bars, new themes in the background.
- [x] Tied slices: 4 added to a slice's tag, no cut before it.
- [x] Compared with 0.30.0 in the model on loops 4 to 8 of the owner's bank 1
      (docs/fork/REVIEW.md).
- [x] Host tests: 600 bars on a clock 1 % off, chapters that repeat or go on,
      no cut at a tied slice.
- [ ] On the module, BREAK off: AMEN at 10, 12, 2 o'clock and right, two minutes
      each, in 4/4 at 200 BPM, then in 7/8 and 5/8; the attenuverter at 12, then
      fully left and fully right.
- [x] (Superseded by 0.34.0.) Owner's verdict: more musical than 0.30.0? New themes too often or too
      seldom? Merge, retune or drop.

## 0.33.0 and 0.34.0: one composer, two knobs (merged 1 January 2027)

- [x] Long Break's way of composing in integers, model first: ideas from single
      hits, seven courses, five fills, effect phrases, chapters of 64 bars.
- [x] Knobs: AMEN is invention, BREAK is energy.
- [x] Examples with both knobs up beside Long Break with its edits on.
- [x] Host tests: every kick and snare written is struck on time, 600 bars on a
      clock 1 % off, no hit doubled or clipped (BS-28), 36 minutes of power-on
      time (BS-29).
- [x] 0.33.1: every effect alone on a rune is heard (BS-30); beat repeat and
      rhythmic edits work on the bar's own pattern; no swing.
- [x] 0.33.2: jumps timed for the 28 ms the file is read ahead (BS-31), and the
      `_jmp` debug build to check it.
- [x] 0.34.0: the module's own firmware on the desktop (`test/module`), and the other
      places where hits were cut: the slice tunnel, stutters, MIDI samples, Start, jumps
      on the step, and skips at each change of tempo (BS-32).
- [x] On the module (owner, 1 January 2027, by ear): "much better, to my ears the
      joins between slices sound seamless" (H10). The `_jmp` build's COM port did not
      show on the owner's PC, so there are no `[sum]` lines. USB serial is linked into
      that build and its start-up code is as in 0.27.0; the cause is not known.
- [ ] On the module, both knobs at 12 o'clock for two minutes, then BREAK at 10, 2
      and right, then AMEN at 9, 2 and right; 4/4 at 170 and 200 BPM, then 7/8.
- [x] Stutters on whole hits, and the first hit whole after stops and starts (H11),
      with BREAK at 12 o'clock (owner, 1 January 2027: "Tests pass, we can merge").
- [x] Owner's verdict: 0.34.0 takes the place of 0.30.0 and is merged.
- [ ] Decide whether the OTT, the old AMEN and BREAK or anything else can go.

## 0.34.1: what changes with a hit, changes before it (test branch)

- [x] Review of 0.34.0 in simulation, and a check for each of five faults that fails on
      0.34.0 (BS-35 to BS-39).
- [x] Fixes: BREAK's colours, the slice mute, triggers in rolls, one timing for the
      older AMEN and BREAK, the slice tunnel on loops that cannot be read.
- [ ] On the module: H6, H12 and H13, and H14 if such a loop is at hand; then H10 and H11
      again, as the jumps' code is next to what changed.
- [ ] Owner's verdict, then merge into the working branch and `main`.
- [ ] The older AMEN and BREAK on the clock, not 28 ms after it (only if the owner uses
      loops without marks, or CV into AMEN).

## 1.0.0: hardware-verified

- [ ] A listening pass on the module for every effect at 10, 12, 2 o'clock
      and fully right, with a list of breaks (Amen, Think, Apache, a long
      sample without transient data).
- [ ] No audio dropouts with every effect active at once, at 180 BPM.
- [ ] Amen positions repeat exactly over 64 bars with the attenuverter at
      12 o'clock. Fully left rerolls.
- [ ] Owner sign-off, then tag `fx-v1.0.0`.

## Planned (owner requests, 15 December 2026)

- [ ] ~~**Seamless bank and sample changes from the knobs**~~: tried in
      0.20.0, rejected by the owner (the knob must respond at once so
      samples can be auditioned while turning). Not planned. Turning SAMPLE
      (or BANK + SAMPLE) cuts the playing sample off. Switch on the next
      downbeat instead, the way CC 89/90 do since 0.19.0: in the same bank
      the new sample starts on beat 1; another bank should load before the
      barline so it lands there too.
- [x] **AMEN grooves for odd time signatures.** The 0.20.0 rebuild (kicks
      and snares in groups of 2 and 3) was too repetitive and is
      withdrawn. The owner chose the simplest of three proposals: every
      bar starts on a kick (0.21.0). From about 10 o'clock,
      rebuild the loop from the sample's own kicks and snares placed in
      groups of 2s and 3s that add up to the bar (5/4 = 2+3, 7/8 = 2+2+3),
      and fill the gaps with other slices. Towards the left: closer to the
      original pattern and less change from loop to loop; towards the right:
      freer. Model it in `dev/fork-sim/` first (amen4.py is the base).
- [ ] **Sample sets: up to 128 sets of 8 banks** (step 1 in 0.22.0, step 2 gap-free in 0.23.0). CC 90 picks the set,
      CC 89 the bank and sample in it; the new set loads in the background
      and swaps on a downbeat. One index file per set (built and kept by
      the firmware) instead of reading 128 `.info` files. Scope and steps:
      [SETS.md](SETS.md). Step 0 is measuring scan and bank-load times on
      the module.
- [x] **One-shot samples from an effect**: one-shots in the same bank
      played in place of a slice, then the loop rejoins in time. Owner
      decision (21 December 2026): the slice tunnel plays them. Built in
      0.26.0.

## Later

- Grimoire rune presets for the zones ("jungle", "breakcore") in the web
  tool.
- A rebase procedure for a new upstream core version: carry the fork patches
  and record the new core in the build name.
- Find transients at load time when a sample has no transient data, so that
  more slices can count as tight.
