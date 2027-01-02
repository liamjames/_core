# Build test scenarios

Every bug found in a fork build is recorded here as a scenario, and every
new build is checked against all of them before it goes to the owner
(owner's rule, 21 December 2026). Each scenario names the build that had
the bug, what the owner saw, the cause, the fix and how it is checked now.

## The rule

1. **Before sending a build**, it must pass
   `python3 test/build_scenarios/run.py --elf build/_core.elf`. CI runs this
   after every firmware build (`build-ectocore-beta.yml`, step "Build test
   scenarios"), so a build that fails a scenario fails its run and is never
   sent. Link the owner to a run where that step is green.
2. **When a build fails** (on the module, in CI or in a host test), add a
   scenario here with its cause, and a check in
   `test/build_scenarios/run.py`, in the same commit as the fix. The runner
   fails if a scenario has no check or a check has no scenario.
3. A check must catch the build it was written for: run it with
   `--root` on a checkout of the failing commit (see "Proof" below).
4. **Hardware smoke test:** the steps below cover what only the module can
   show. List the ones that apply in the message that sends the build; a
   release candidate (before an `fx-v*` tag) gets all of them.

Run it locally:

```
python3 test/build_scenarios/run.py --quick              # source checks, a second
python3 test/build_scenarios/run.py                      # + host tests, about a minute
python3 test/build_scenarios/run.py --elf build/_core.elf   # + the built firmware
```

The host tests need a C compiler whose sanitizers link: clang (as in CI) or
gcc (the runner wraps it; set `CC` to override). The `--elf` checks need
`arm-none-eabi-binutils` and `gdb-multiarch`.

Check kinds: **src** reads the source with the v0.3 BETA build's
definitions applied to `#if` blocks; **host** compiles and runs a host test;
**elf** reads the linked firmware; **pr** is covered by the PR checks into
`main` (`build.yml`); **hw** is a hardware smoke test step.

## Hardware smoke test

| Step | What to do | Scenarios |
|---|---|---|
| H1 | Power on with the usual card. The version plays on the ring (2 s a number, twice), the ring is not stuck on red, bank 1 sample 1 plays. Turn SAMPLE: it switches at once. After 40 minutes on, change the sample, stop, then power off and on: that sample comes back. | BS-01, BS-02, BS-22, BS-29 |
| H2 | With the full ReeseGen card (16 banks, 31 markers a lane), change to a bank from 9 to 16 (BANK, or CC 90). It plays. | BS-02 |
| H3 | Start and stop the Performer 20 times, some quick pairs. Stop with TAP+MULT 5 times while playing. No hang, no freeze. | BS-03, BS-06 |
| H4 | Power on with the Performer connected and running: sound. Pull the MIDI cable: it stops, one tap of TAP plays on. Wiggle the plug while playing: no racing slices. | BS-08, BS-09 |
| H5 | Send CC 18 (Amen) and CC 85 = 5 from the Performer: both act. | BS-07 |
| H6 | Trig out into a drum or envelope, MODE on kick. With AMEN and BREAK fully left every kick triggers; then turn AMEN up, then BREAK: the triggers stay with the kicks you hear, also in repeats: none while a repeat has no kick in it. Then BREAK fully right on a rune with only 5, 13 or 14: the rolls of kicks trigger too. | BS-23, BS-24, BS-37 |
| H7 | WITCHLETS 0.9 RC2 with `timesig_cc`, `timesig_note_cc`, `timesig_group_cc` and `bar_cc` in `CONFIG.INI`, into the MIDI jack. Play 7/8 (2+2+3), BREAK and then AMEN at 2 o'clock, against its kick or metronome: beat 1 stays on beat 1, also after five minutes (any drift is a fail: owner, 1 January 2027). Change to 4/4 and back while playing: the loop starts over on the new beat 1. In 4/4 it sounds as before. | BS-25, BS-26, BS-27 |
| H8 | A loop of half-bar slices at 200 BPM and again at 140, BREAK off: turn AMEN to 12, 2 o'clock and right. Then the same with a bank of clean 1/8 slices, in 4/4 and 7/8. From 0.33.0 also with BREAK at 2 o'clock. Outside the rolls every hit is whole: none doubled, clipped or chopped. | BS-28 |
| H9 | BREAK at 12 o'clock, then 2. Turn the BREAK attenuverter through runes that have few effects on: each is heard within a few 4-bar phrases. | BS-30 |
| H10 | A bank of clean 1/8 slices at 140 BPM, AMEN at 12 o'clock, BREAK off, then BREAK at 12: every kick and snare has its attack where the slices jump, and no scrap of another hit comes just before. With the `_jmp` build in a serial terminal: key `n`, then the `[sum]` lines count no jumps inside a hit. | BS-31 |
| H11 | The same bank at 140 BPM, AMEN at 12 o'clock. Turn the stutter chance up (TAP + BREAK attenuverter): each repeat has its attack, then turn it down. Turn BREAK to a rune with only the slice tunnel (8): the other loop comes in and goes out on a whole hit. Stop and start the clock five times: the first kick is whole. | BS-32 |
| H12 | BREAK at 2 o'clock, a rune with one colour only (0, 1, 2, 3 or 6). Listen to the fills at the end of a phrase: their first hit has the effect, and the next beat 1 is clean from its attack. | BS-35 |
| H13 | From the Performer, CC 102 = 127 a 1/16 before beat 1 and CC 102 = 0 a 1/16 before a later beat 1: silent from beat 1, with no click of the kick, and back with the whole kick. AMEN at 12 o'clock and fully left. | BS-36 |
| H14 | A loop whose kicks and snares are not marked (or CV into AMEN), against a metronome: AMEN at 10 o'clock for a minute. It sounds a little late (28 ms) once it jumps, and stays so. | BS-38 |

## Scenarios

### BS-01 0.25.2: crashed at boot (ring stuck red, no sound, no USB)

- **Found:** owner's module, 21 December 2026.
- **Cause:** 0.25.2 skipped upstream's GPIO 23 `WS2812_new` block in
  `main()` on the Ectocore (audit item S3), which left the global `ws2812`
  NULL. `set_cv_start_stop()` and `break_set()` in `lib/ectocore.h` draw
  through that global, so the first knob read wrote through a NULL pointer.
- **Fix:** 0.25.3 (`af8fad5`) puts the block back.
- **Lesson:** an upstream "stray" global may be used elsewhere. Before
  removing or guarding any upstream init, grep every use of what it sets.
- **Checks:** src, `main()` assigns `ws2812` in the v0.3 build; elf, the
  built `main()` calls `WS2812_new`; hw H1.

### BS-02 0.25.0: silent at power-on with the full card

- **Found:** owner's module, 19 December 2026 (0.24.0 played the same card).
- **Cause:** startup held 16 KB back while it reserved the metadata arena.
  With 256 samples and 32-slice banks keeping 31 markers a lane, the arena
  grew to about 6.8 KB, and hold plus arena no longer fitted the free heap
  (about 25 KB, not in one piece). Bank 1's details never loaded and the
  first sample could not open.
- **Fix:** 0.25.1 (`f486dd0`) holds 8 KB on the Ectocore.
- **Checks:** src, the hold is at most 8 KB; elf, the heap left at boot
  with the owner's card (256 samples, 6.8 KB arena) after the hold is at
  least 2 KB. It is an estimate from the ELF's heap and the sizes of the
  boot objects: it reads about -3.2 KB for 0.25.0 (silent on the module),
  +5.0 KB for 0.25.1 (played) and +15.7 KB for 0.26.0. hw H1, H2.

### BS-03 Flash erased while the audio core plays (freeze on a stop)

- **Found:** 0.15.0 on the owner's module (12 December 2026: crashes when
  the sequencer stopped); the same hazard on a TAP+MULT stop in the 19
  December audit (0.25.1).
- **Cause:** a stop saved the bank and sample by erasing a flash sector
  from the timer interrupt while core 1 kept running code from flash.
- **Fix:** 0.15.1 (a MIDI stop does not save); 0.25.2 (the save runs in
  the main loop with the audio core parked, only while stopped).
- **Checks:** src, flash is written only through
  `fork_state_save_service()`, which parks the audio core first and waits
  for a stop, and `midi_stop()` skips the save; host, `test/set_index`; hw H3.

### BS-04 0.15.0: MIDI out touched USB from interrupts (hangs)

- **Found:** owner's module, 12 December 2026 (hangs on start and stop).
- **Cause:** the timer and the clock input interrupt sent MIDI clock,
  start and stop straight into TinyUSB, which may only run in the main loop.
- **Fix:** 0.15.1, a 32-byte queue the main loop sends (`midi_rt_flush`).
- **Checks:** src, `send_midi_clock/start/stop` only queue; host,
  `test/midi`.

### BS-05 0.15.0: CC 0 rebooted the module into the firmware loader

- **Found:** 12 December 2026, reading the code after the owner's crash
  report (sequencers send Bank Select on start).
- **Fix:** 0.15.1 ignores CC 0 on the Ectocore (the web tool's SysEx
  bootloader command stays).
- **Checks:** src, the CC 0 branch returns before `reset_usb_boot`; host,
  `test/midi` asserts no reset.

### BS-06 0.15.0: MIDI start, stop and clock raced the clock interrupt

- **Found:** 12 December 2026, with BS-03 and BS-04.
- **Cause:** MIDI start/stop/clock cancel, step and re-arm the same timer
  as the clock input interrupt and the timer itself.
- **Fix:** 0.15.1 runs them with interrupts held off.
- **Checks:** src, `midi_start/stop/timing` hold interrupts off; hw H3.

### BS-07 0.15.0: CCs on the MIDI jack did nothing

- **Found:** owner, 12 December 2026 (CC 85 changed nothing).
- **Cause:** the jack's parser (`lib/onewiremidi2.h`) only passed notes,
  clock and start/stop on; running status timed out after 1 ms of loop
  time, which dropped a CC sent once a bar between clocks.
- **Fix:** 0.15.1.
- **Checks:** host, `test/build_scenarios/test_din_midi.c` (CCs, running
  status across clock gaps, a CC split over two loop passes, CC 0/1 stay
  USB-only); hw H5.

### BS-08 0.18.0: silent with MIDI at power-on; choppy after the cable is pulled

- **Found:** owner's module, 15 December 2026.
- **Cause:** "Clock stop" mutes when no pulse has come for
  `clock_in_diff_2x`, which only the analog clock set. Under MIDI clock from
  power-on it stayed 0, so the audio muted after every pulse; and with the
  cable pulled the loop kept stepping on a clock that had gone.
- **Fix:** 0.18.1, each MIDI step sets the wait (three steps plus 50 ms).
- **Checks:** src, `midi_timing()` sets `clock_in_diff_2x` from the step
  and the clock stop reads it; hw H4.

### BS-09 0.18.0: plugging the MIDI cable raced the slices

- **Found:** owner's module, 15 December 2026.
- **Cause:** half contact chatters the line; noise framed as clocks and
  stray CCs.
- **Fix:** 0.18.1, after a framing error the parser drops every byte for
  300 ms and forgets any half-received message.
- **Checks:** host, `test_din_midi.c` (noise dropped, no half message
  survives, input reads again); hw H4.

### BS-10 Core 0 stack too small (2 KB)

- **Found:** 19 December 2026 audit (worst paths about 3.3 KB plus
  interrupts ran into scratch RAM).
- **Fix:** 0.25.2, `PICO_STACK_SIZE=0x1000`.
- **Checks:** src, the v0.3 cmake file; elf, the linked stack is 4 KB.

### BS-11 0.23.0: the firmware did not compile in CI

- **Found:** CI, 18 December 2026 (`do_open_file_ready` undeclared; fixed
  in `fc6d9be`). Host tests passed, the firmware had never been compiled.
- **Checks:** elf, the ELF is a fresh build of this tree with its
  `FORK_VERSION`; pr, compile locally before pushing (`docs/fork/BUDGETS.md`
  "Measuring again").

### BS-12 Host tests broken and not run before a build was sent

- **Found:** `test/midi` failed from 0.25.2 to 0.25.3 (the main loop's new
  `fork_state_save_service` was not stubbed; fixed in 0.26.0, `570388c`);
  the clock-debug build broke a host test at 0.17.1.
- **Checks:** host, every fork host suite in `test/` passes, and the
  runner fails when a new suite is not listed.

### BS-13 0.17.1: the fork broke the zeptocore build

- **Found:** the checks on PR 1 into `main`, 12 December 2026 (the OTT
  leaked into non-Ectocore builds; fixed in `af6ebcc`).
- **Checks:** pr, `build.yml` builds every upstream target on each PR into
  `main`; merge only when it is green. Fork code goes behind
  `INCLUDE_ECTOCORE` (AGENTS.md).

### BS-14 0.8.1: choppy sound and smeared hits at high BREAK

- **Found:** owner, on the module (intermittent chop).
- **Cause:** the beat repeat ran once per playback stream, and a slice jump
  renders two streams in a block, so it recorded and read twice per step.
- **Fix:** 0.8.2 runs it once per block.
- **Checks:** src, `process_source_fx()` does not run the beat repeat.

### BS-15 0.7.1: retriggered hits sounded heavily compressed

- **Found:** owner, on the module.
- **Cause:** every slice jump crossfaded over a whole 10 ms block (up to
  9.5 dB lost in a snare's first millisecond).
- **Fix:** 0.7.2, 0.7 ms in and 1.5 ms out (`lib/slice_fade.h`).
- **Checks:** src, the fades stay under 1 ms in and 2 ms out.

### BS-16 0.8.0: the slice tunnel lost its hits

- **Found:** owner, on the module.
- **Cause:** a sample switch faded the old sample out for a block and the
  new one in for the next, part way into a slice.
- **Fix:** 0.8.1, a switch that arrives with a slice jump happens in that
  block on a slice start.
- **Checks:** src, the in-block switch (`slice_switch_phase`); host,
  `test/slice_tunnel`.

### BS-17 0.13.2: loops ran a pulse early on the external clock

- **Found:** owner's module with the `_clk` trace (loops seemed to start on
  slice 2).
- **Cause:** upstream rounded pulses x 96 / `splice_trigger` to the nearest
  slice, so two-pulse slices switched half way through.
- **Fix:** 0.13.3, the slice the pulse falls in (`dev/fork-sim/clockslice.py`).
- **Checks:** src, the floor-plus-tolerance mapping in `main.c`.

### BS-18 0.13.1: the loop ran a pulse late after a clock start

- **Found:** owner's module; withdrawn in 0.13.2.
- **Checks:** src, `clock_restart_unplayed` stays out.

### BS-19 The OTT made the output choppy and squashed hits

- **Found:** owner, 0.2.0 to 0.7.0 (choppy release, 0.3.0; 13 dB squash
  from the lookahead, 0.6.1; choppy during effects, 0.7.0).
- **Fix:** 0.11.0 rebuilt it as an upward compressor with no lookahead.
- **Checks:** src, no lookahead in `lib/ott.h`; hw, any OTT change needs
  `dev/fork-sim/ott5.py` and a listen (standing rule).

### BS-20 0.12.0: repeat-type BREAK edits ran far too long

- **Found:** owner, after days with 0.12.0 (and long triplet stutters in
  0.2.0).
- **Fix:** 0.13.0, one shared length rule (`break_repeat_slices`).
- **Checks:** src, `lib/break_knob.h` uses it.

### BS-21 0.20.0: the Amen meter missed a change of beat unit

- **Found:** 0.20.0 (4/4 to 8/8 has the same bar length, so the beat count
  stayed stale).
- **Checks:** src, `AmenTuring_meter()` compares the beat unit.

### BS-22 0.20.0: the owner rejected the build

- **Found:** owner, 16 December 2026: the boot version flashed too fast to
  read; the SAMPLE knob waiting for beat 1 felt slow; the AMEN 2s-and-3s
  rebuild sounded too repetitive. 0.20.1 took them back.
- **Checks:** src, no knob path sets a pending beat-1 change, the boot
  display holds 2 s a number and plays twice; hw H1.

### BS-23 0.27.0 and earlier: trig out missed kicks

- **Found:** owner, 22 December 2026 ("some kicks don't seem to be passed
  through").
- **Cause:** upstream's detector (`timer_step` in `main.c`) fired when the
  play position, taken 10 ms ahead, crossed a marker between two timer
  ticks. A jump lands on the slice start, so markers in the slice's first
  10 ms were already behind it and never crossed; the same lead fired the
  next slice's hit when a jump then skipped it. A second hit within the
  50 ms pulse made no new edge.
- **Fix:** 0.28.0, `lib/trig_out.h`: the audio core counts the markers in
  each block it renders, and the timer makes the pulses.
- **Checks:** src, the detector runs in the audio callback for the block
  being rendered and the old one is out of the Ectocore build; host,
  `test/trigger_out` (its `run.py --root` runs an older checkout's own
  detector); hw H6.

### BS-24 0.28.0: trig out fired with no kick to hear

- **Found:** owner, 24 December 2026 ("during effects ... a lot of false
  positive kick triggers, where there's something output but the kick
  itself isn't being heard").
- **Cause:** `lib/trig_out.h` counted the markers of the slice being
  played, before the effects. The beat repeat and the triplet repeat
  replace that audio with a loop, so the slices under it kept firing and
  the kicks in the loop did not; retriggers that start almost silent, and
  blocks fading out, fired too. Found from the code and the host test, not
  measured on the module.
- **Fix:** 0.28.1, the hit is taken through the repeats, level, fade and
  speed of its block before it counts, and a loop fires the hits recorded
  in it.
- **Checks:** src, the audio callback passes the hit through each of those
  steps in order; host, `test/trigger_out/test_effects.c` compares the
  triggers with the finished audio; hw H6.

### BS-25 0.28.1 and earlier: WITCHLETS' time signature was misread

- **Found:** code review against the owner's WITCHLETS MIDI sheet, 30
  December 2026. Not heard on the module: WITCHLETS sent only CC 85 so far.
- **Cause:** the fork numbered its own bar CCs (0.15.0, 0.17.0) before
  WITCHLETS had them. CC 86 was the bars per clean downbeat and CC 87 the
  bottom number, so 7/8 as 2+2+3 (CC 86 = 8, CC 87 = 4) was read as 7/4 with
  one bar in eight protected, and 4/4 kept one downbeat in four clean. CC
  102 = 1 to 4 on each downbeat was a slice unmute (0.28.0), so a mute could
  not last past the next downbeat.
- **Fix:** 0.29.0 takes WITCHLETS' numbering (`lib/break_bar.h`); CC 102 is
  told apart by value (1-4 the bar, the rest the mute).
- **Checks:** src, the CC numbers and the two uses of CC 102; host,
  `test/meter` (all 48 time signatures and 386 groupings); hw H7.

### BS-26 0.17.0 to 0.28.1: downbeats lost inside slices and after a change

- **Found:** the same review and host test, 30 December 2026.
- **Cause:** (1) on a clock, slices were counted straight through a bar that
  is not whole slices, so in 7/8 with 1/4 slices every other downbeat fell
  inside a slice, with no attack. (2) The bar was counted from Start and
  never checked, so a lost clock or a time signature changed while playing
  moved every later downbeat. (3) The pulse grid ran from Start, so a bar
  that is not whole 1/8s (/3, /6) started between two steps.
- **Fix:** 0.29.0, `break_bar_step()` starts a slice with every bar, and
  `lib/midi_bar.h` follows CC 85 and CC 102 and counts steps from the bar.
- **Checks:** src, both are in use; host, `test/meter` (songs with random
  signature changes, sections, lost clocks and late CCs); hw H7.

### BS-27 0.29.0: self-timed effects ran over a downbeat after a short slice

- **Found:** code review while adding the 0.30.0 fills, 30 December 2026.
  Not reported from the module.
- **Cause:** since 0.29.0 a bar that is not whole slices (7/8 with 1/4
  slices) ends in a short one (BS-26). The time stretch, the rhythmic edits
  and the extreme retriggers time themselves in whole slices and hold the
  sequencer, so one that reached the short slice ran on for up to an 1/8
  over the next beat 1. Bars of whole slices (4/4, or 7/8 with 1/8 slices)
  were not affected.
- **Fix:** 0.29.1, they do not start on the short slice and end before it
  (`break_bar_short()`, `break_bar_clip_timed()`).
- **Checks:** src, all three use them; host, `test/meter`; hw H7.

### BS-28 0.31.0 and 0.31.2: AMEN cut inside the slices

- **Found:** the owner. 0.31.0, 31 December 2026, on the module: "AMEN is too
  messy at 200bpm; loop slices have been kept deliberately large to avoid this".
  0.31.2, 1 January 2027: "not clean enough because the banks are only sliced
  into half bars, and slicing into quarters or eighths results in double
  transients or clipped transients".
- **Cause:** both made their own cuts on a grid, 0.31.0 at any 1/16 and 0.31.2
  at quarter bars and 1/8s. A loop is only known to be clean where its maker cut
  it. In the eight loops of the owner's bank 1, 1 of the 96 kicks and snares at
  a slice start has sound at a third of the hit's level in the 30 ms before the
  cut; at the quarter bars between slices it is 5 of 109, at the 1/8s 28 of 102.
  Such a cut leaves the start of one hit behind, or plays it just before
  another.
- **Why the tests passed:** they followed the hit markers, which say where a hit
  is, not the sound round the cut.
  The firmware also jumps about one block (10 ms) before the line, so what
  the file has just before a line is heard too: a hat 5 to 20 ms before the
  kick on it sounds twice, or alone.
- **Fix:** the module went back to 0.30.0, where AMEN only picks slices. On
  branch `test-musical-amen-break`, 0.31.3 never cuts finer than the slices.
  Its finer pieces need a bank with 1/8 slices, and
  `dev/fork-slices/slices.py` makes one whose cuts are clean.
- **Also** (found before 0.32.0 was built): with slices longer than a bar (1/1
  in 2/4) AMEN changed theme in the middle of a slice and cut it. There the
  theme and level now stay as they are; `amen_whole_slices.c` covers it over 32
  bars.
- **Also** (0.32.0): a slice whose tag has 4 added is tied to the one before,
  and AMEN never cuts there.
- **Changed in 0.33.0:** the composer cuts on single hits, as the owner's Long
  Break does, so a cut may be inside a slice. What must not come back is what the
  owner heard, so the check follows the sound: every attack of a made-up loop, some
  early, some late, some with a grace note, through every jump. None may be cut off
  within 18 ms, and no two of different pieces may be closer than 45 ms. Rolls are
  left out. It sees only marked attacks: one without a mark can still double.
- **Lesson:** never cut a loop where nobody has said it is clean: at a slice
  line with nothing just before it, or at a marked hit.
- **Checks:** src, AMEN jumps to the start of a slice it picked; host,
  `test/build_scenarios/amen_whole_slices.c`, for 0.31.0 to 0.32.0, and
  `test/build_scenarios/amen_hits.c` from 0.33.0, which also looks for cuts at a
  tied slice; host, `test/slices`, no strike is left just before a cut the tool
  makes; hw H8.

### BS-29 0.25.2 to 0.32.0: bank and sample not saved from 36 minutes after power-on

- **Found:** `test/set_index` failed on 1 January 2027 on a PC that had been on
  for 46 minutes. Nobody had noticed it on the module.
- **Cause:** after a failed try the stop save waits 100 ms. The time to wait for
  starts at 0, and a 32-bit microsecond timer compared with 0 looks like "not yet"
  between 2^31 and 2^32 us, 36 to 72 minutes after power-on. In that time, and in
  every second stretch of 36 minutes after it, stopping saved nothing, so the next
  power-on came back with an older bank and sample.
- **Fix:** 0.33.0 only waits when a try has failed.
- **Lesson:** a wait needs a flag that it is on. 0 is not "no time". Tests that read
  the PC's clock must set their own start, or they pass and fail by its uptime.
- **Checks:** src, the wait is only looked at after a failed try; host,
  `test/set_index` at power-on, 40 minutes later and as the timer wraps; hw H1.

### BS-30 0.33.0: effects that did nothing on a rune of their own

- **Found:** 1 January 2027, when the owner asked whether all effects can still be
  reached through the grimoire. The build had not been sent.
- **Cause:** the composer played beat repeat (7) only in a gap of a whole beat with
  no kick or snare, which hardly exists: under 1 bar in 100. Rhythmic edits (9) had
  become one ghost note beside other moves, so alone there was none. Pitched
  retrigger (14) waited for 2 o'clock. The model only ever ran with all effects on.
- **Fix:** 0.33.1 gives 7 and 9 the bar's own pattern, and 14 a gentle roll.
- **Checks:** host, `dev/fork-sim/groove.py --runes`: each of the 16 alone, at four
  places of BREAK, in 4/4 and 7/8, in enough bars and by all the other rules; hw H9.

### BS-31 0.33.1 and earlier: a jump skipped the start of its hit

- **Found:** the owner, 1 January 2027, on the module with 0.33.1 and a new bank of
  clean 1/8 slices: "clipping slices and sounds bad even at tempos of 140bpm or
  lower", on every loop; with AMEN and BREAK fully left it is fine, "the issue arises
  when the slice jumps". The same bank was clean in a shuffle on a PC.
- **Cause (from the code and the model; 0.34.0 on the module sounds seamless, owner,
  1 January 2027):** the audio core reads the file 2.8 blocks, 28 ms, ahead of the play
  position, always (`latency_factor`, upstream's, so the sound is on the clock in
  spite of the output's buffers). Straight on that is only a shift. But a jump to a
  hit then begins 28 ms into it, and the piece before has by then played 28 ms into
  whatever follows it in the file. The phrase player publishes a jump 1.25 blocks
  early, which hid only part of it. In the model (`dev/fork-sim/jumps.py`) on ten of
  the owner's loops at 140 BPM and AMEN at 12 o'clock, 96 % of the pieces that start on
  a hit begin 11 ms into it (median), and two in three are preceded by about 13 ms of a hit that
  is then cut off.
- **Older builds too:** AMEN up to 0.30.0 jumps on the step itself, so it loses the whole
  28 ms (27 in the model). It jumped less often, in half-bar slices. Part of what was
  put down to the cuts in BS-28 was probably this.
- **Why the tests passed:** `test/groove`, `amen_hits.c` and `groove.py` had the sound
  begin where the jump was published. `lib/trig_out.h` has known the read-ahead since
  0.28.0, and nobody held it against the attacks.
- **Fix:** 0.33.2 publishes a jump earlier by the read-ahead (`groove_lead` in
  `lib/groove.h`), also just after a clock pulse. Hits stay where they were in time.
- **Left open there:** jumps made outside the phrase player (BS-32).
- **Lesson:** a model of playback has to begin at the file position the audio core
  seeks to, not at the one that was asked for.
- **Checks:** src, the lead has the read-ahead in it; host, `test/groove` with the
  file read 28 ms ahead: every kick and snare is struck, once, on time; hw H10.

### BS-32 0.33.2 and earlier: other jumps cut their hits, and the sound skipped

- **Found:** in simulation, 1 January 2027, before 0.33.2 was sent: the module's own
  firmware on the desktop (`test/module`), on the owner's 128 loops.
- **Cause:** as BS-31, the audio core reads 28 ms ahead, and these jumps were asked for
  on the moment: the slice tunnel both ways (27 ms lost), each repeat of a stutter, an
  extreme retrigger or a rhythmic edit (up to 28 ms), a sample asked for over MIDI, and
  every step of the old AMEN and BREAK. After Start the pattern joined on the next 1/16
  and cut the first kick after 50 to 70 ms. And the read-ahead was worked out in every
  block from the speed, so each change of tempo or pitch moved the read position by 0.2
  to 4 ms with no crossfade.
- **Fix:** 0.34.0. Jumps known in time are published early (`lib/groove.h`,
  `seek_ahead_ticks()`); repeats, and jumps known only on their step, begin right at the
  hit (`phase_how` in `lib/globals.h`); the read-ahead is set at a jump and kept
  (`seek_ahead` in `lib/audio_callback.h`).
- **On the way:** the new tunnel came back to the loop's own slice, not the pattern,
  when the next bar was not planned yet or began with a BREAK note; in 7/8 on long
  slices it could start inside a slice. `test/groove` found these and checks them.
- **Lesson:** fix a timing fault in every path that makes a jump, and prove it on the
  firmware itself, not on a model of the part that was changed.
- **Checks:** src, the read-ahead is kept between jumps and repeats are published early;
  host, `test/module`: 11 ways to jump, fewer than 1 in 100 later than 3 ms into a hit
  and no skip; hw H10 and H11.

### BS-33 0.34.0, first CI build: a test that only ran on a newer Python

- **Found:** CI, 1 January 2027 (`a56283d`); nothing was uploaded.
- **Cause:** `test/module/run.py` used the same quotes inside an f-string, which Python
  3.12 allows and CI's 3.11 does not. It had only been run on 3.13. The firmware was fine.
- **Fix:** plain formatting there.
- **Lesson:** run the scenarios with CI's Python (`.venv/bin/python`) before pushing.
- **Checks:** src, every script in `test/` and `dev/fork-*` compiles on Python 3.11.

### BS-34 0.28.0 to 0.34.0: the zeptocore did not build

- **Found:** `build.yml` on the working branch before the merge into `main`, 1 January
  2027 (`45d945b`, run 53215384034). `main` never had it.
- **Cause:** `lib/trig_out.h` (0.28.0) was not behind `INCLUDE_ECTOCORE` and, since
  0.28.1, uses fields of the beat repeat that only the Ectocore has. BS-13 again: the
  working branch only builds the v0.3 firmware, so nobody saw it for four releases.
- **Fix:** the whole header is behind `INCLUDE_ECTOCORE`. The Ectocore firmware is the
  same.
- **Checks:** elf, `main.c` compiles with the definitions of the zeptocore, ezeptocore
  (and its MIDI build), production Ectocore and zeptoboard, in a few seconds after
  every firmware build; pr, `build.yml` on the working branch before a merge into `main`:
  `gh workflow run build.yml --repo liamjames/_core --ref ectocore-fx-triplet-tunnel`.

### BS-35 0.31.0 to 0.34.0: BREAK's colours came after their hit

- **Found:** in simulation, 2 January 2027, in a review of 0.34.0 (`test/module`). Not
  reported from the module.
- **Cause:** the main loop switched distortion, loss, bitcrush, the filter and the comb
  on the tick where the plan has them (`groove_service`). The hits of that tick are
  rendered 20 to 28 ms before it, since the file is read ahead (BS-31). So every fill
  began with a dry attack, and the next beat 1 began with the effect still on.
- **Fix:** 0.34.1. The colours go by the place that is being rendered,
  `groove_lead()` ticks on, and over the barline into the next bar's plan. Held notes
  and tape stops keep their timing: they start with their own jump and end early.
- **Lesson:** when a jump's timing changes, everything that is switched with it has to
  move too: effects, mutes and triggers (BS-36, BS-37).
- **Checks:** src; host, `test/module/onhit.py --only colour`: each colour alone on a
  rune, every change next to a hit comes before it, and under 32 ms before; hw H12.

### BS-36 0.28.0 to 0.34.0: a slice mute began and ended inside a hit

- **Found:** in simulation, 2 January 2027, in the same review. CC 102 has no module test
  on record.
- **Cause:** the mute is a gain on the finished output, changed on the loop's step. The
  step's slice was rendered 20 to 28 ms before, so the start of the first muted hit
  was heard and the first hit back had lost its attack, however early the CC came. Its
  host test drew the slice on its step, without the read-ahead.
- **Fix:** 0.34.1. `slice_mute_tick()` is told how early a step is rendered
  (`seek_lead_ticks()`) and foresees the next clock pulse. Steps that sound late (the
  older AMEN) are still muted on the step.
- **Checks:** src; host, `test/module/onhit.py --only mute`: CC 102 sent a 1/16 and a 1/32
  early at four settings of the knobs, 60 changes each, and `test/slice_mute` with the
  read-ahead; hw H13.

### BS-37 0.28.0 to 0.34.0: kicks in fast rolls gave no trigger

- **Found:** in simulation, 2 January 2027, in the same review: BREAK fully right, one
  kick in six (rune 5), nine (13) or nine (14) without a trigger; none missed up to 12
  o'clock.
- **Cause:** a trigger fired when the play position reached the kick's marker, 28 ms
  after the kick sounds. A roll jumps on before that. The same in a triplet repeat with a
  window under 28 ms. The host test's jumps began 28 ms into the hit, as before 0.34.0,
  so it did not show; with the jumps of 0.34.0 it fails.
- **Fix:** 0.34.1. An attack that sounds for over 15 ms is owed its trigger, at the same
  moment as before, whatever playback does meanwhile (`owed` in `lib/trig_out.h`).
- **Checks:** host, `test/module/onhit.py --only trig`: all effects and six runes, fewer
  than 1 in 100 kicks without a trigger and no trigger without a kick, and
  `test/trigger_out`; hw H6.

### BS-38 0.34.0: the older AMEN and BREAK went to and fro by 28 ms

- **Found:** in simulation, 2 January 2027, in the same review, on loops without kick or
  snare marks: 16 changes a minute with AMEN at 10 o'clock.
- **Cause:** 0.34.0 plays a jump that is only known on its step whole but 28 ms late, and
  caught up after 16 steps straight on, or where a jump happened to land on the right
  place. With a few jumps in each pass that is a loop that moves against the clock.
- **Fix:** 0.34.1. While something jumps on the step (`steps_jump()` in `lib/globals.h`),
  the steps stay late. Publishing these jumps ahead of time would put them on the clock;
  that is not done yet, as the owner's banks do not need it.
- **Checks:** host, `test/module/onhit.py --only older`: the timing changes once at most in 40
  s, at seven settings; hw H14.

### BS-39 0.31.0 to 0.34.0: the slice tunnel switched the phrase player on

- **Found:** in simulation, 2 January 2027, in the same review: the firmware stopped on
  the desktop with a division by zero. The RP2040's division returns a number instead,
  so the module plays on.
- **Cause:** while another loop answers, `Groove_ready()` said yes without asking if the
  loop, or the bar (in 3 or 6), could be read at all. AMEN and BREAK by the phrase came
  on with a loop of length 0, and ended the older BREAK's effects.
- **Fix:** 0.34.1. Away from the loop the answer is the one it had before.
- **Checks:** src; host, `test/module/onhit.py --only tunnel`: unmarked loops, 4/3 and
  7/6, where a division by zero stops the test.

## Proof

Each check was run on a checkout of the build it was written for
(`--root`, and `--elf` on a local build of that commit) and failed there,
and passes on 0.26.0 (`570388c`):

| Scenario | Build with the bug | Result there |
|---|---|---|
| BS-01 | 0.25.2 `4d9cbe1` | src and elf fail |
| BS-02 | 0.25.0 `2aefa21` | src and elf fail (0.25.1 `f486dd0` passes) |
| BS-03 | 0.15.0 `70afab8`, 0.25.1 `f486dd0` | src fails |
| BS-04, BS-05, BS-06, BS-07 | 0.15.0 `70afab8` | fail |
| BS-08, BS-09 | 0.18.0 `f378e7a` | fail |
| BS-10 | 0.25.1 `f486dd0` | src and elf fail |
| BS-12 | 0.25.3 `af8fad5` | host fails (`test/midi`) |
| BS-14 | 0.8.1 `18e41cc` | src fails |
| BS-15 | 0.7.1 `77fc7a3` | src fails |
| BS-16 | 0.8.0 `376a501` | src fails |
| BS-17 | 0.13.2 `29ea778` | src fails |
| BS-18 | 0.13.1 `5750d77` | src fails |
| BS-19 | 0.6.1 `05d62c2`, 0.6.2 `3267eb0` | src fails |
| BS-20 | 0.12.0 `4d27cb4` | src fails |
| BS-21 | 0.19.1 `515eca7` | src fails |
| BS-22 | 0.20.0 `fdf3325` | src fails |
| BS-23 | 0.27.0 `b587b7d` | src and host fail |
| BS-24 | 0.28.0 `72b6862` | src and host fail |
| BS-25 | 0.28.1 `9626883` | src and host fail (no `test/meter` there) |
| BS-26 | 0.28.1 `9626883` | src fails |
| BS-27 | 0.29.0 `e535799` | src fails |
| BS-28 | 0.31.0 `89e9966`, 0.31.2 `c265ae1` | host fails |
| BS-28, 0.33.0's check | 0.33.0 with the early marks, the grace notes or the tied slices ignored | host fails, each |
| BS-30 | 0.33.0 `76f39f5` | host fails (its model has no `--runes`; counted by hand 0.3, 0 and 0 % of bars) |
| BS-31 | 0.33.1 `9cb7acd` | src and host fail |
| BS-32 | 0.33.2 `cbea6e5`, 0.33.1 `9cb7acd` | src and host fail |
| BS-33 | 0.34.0 `a56283d` | src fails |
| BS-34 | 0.34.0 `45d945b` | elf fails (zeptocore, zeptoboard) |
| BS-35, BS-36, BS-39 | 0.34.0 `399d705` | src and host fail |
| BS-37, BS-38 | 0.34.0 `399d705` | host fails |
| BS-29 | 0.32.0 `e0d31d0` | src fails; host fails with 0.33.0's test on 0.32.0's code |

BS-11 and BS-13 are process checks (a fresh build, the PR checks into
`main`); the CI run itself is their test.
