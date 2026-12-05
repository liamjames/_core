# Changelog

All versions are on core 8.1.0 and none is hardware-verified yet (no
`fx-v*` tags). Versions before 0.7.0 were assigned after the fact, so their
builds carry the old name `ectocore_beta_hardware_v8.1.0`.

## 0.8.2

- **Fixed the beat repeat (BREAK effect 7), the likely cause of the
  intermittent choppy sound and smeared hits at high BREAK settings.** It
  ran once for each playback stream, and every slice jump renders two
  streams in one block (the old position fading out, the new one fading
  in). So at every step:
  - its recording took in an extra 10 ms block of the old slice, which
    doubled and smeared the hits in any loop captured later;
  - while looping, it read the loop twice per step, so the repeat skipped
    ahead about 10 ms and crossfaded against itself.

  At high BREAK settings the repeat is longer and more frequent, and there
  are more jumps under it. In the model (`dev/fork-sim/brep.py`), playback
  differed from a continuous loop by as much as the signal itself (up to
  +2 dB error at 1/64). It now repeats cleanly (−21 to −32 dB).
- The beat repeat now runs once per block, on the new stream only. While
  it owns the output, slice jumps need no crossfade.
- It no longer consumes the frame read ahead for interpolation. That
  skipped one loop frame per block.
- **Loop lengths** are measured in the sample's own frames: its own tempo
  when tempo-matched, its oversampling, and two values per stereo frame.
  They used the playback tempo, so loops drifted off the grid whenever the
  two tempos differed, and stereo loops came out half as long. A length
  that does not fit the buffer is halved, so it stays musical.
- **Stereo:** zero crossings are taken on the first channel only, so loop
  points fall on whole frames and the channels never swap.
- **Noisy material** can run out of stored zero crossings before the
  requested length. The loop then uses the exact length instead of a
  shorter, off-grid one.
- Docs: the gate shortcut stays as it is, and the new rhythmic effects
  (0.10.0) belong to the BREAK knob. The BREAK direction is now written
  down: denser, more aggressive and more chaotic, always keeping the
  groove.

## 0.8.1

- **Slice tunnel keeps its hits.** A sample switch used to fade the old
  sample out over one 10 ms block. It then faded the new sample in over the
  next block, starting part way into a slice. The tunnelled slice lost its
  hit, the level dipped for 20 ms, and the return lost the next hit too.
- Now a switch that arrives with a slice jump happens in that same block.
  It lands on a slice start of the new sample and crossfades from the old
  sample with the short jump fades (`lib/slice_fade.h`). This covers the
  tunnel's way in and back, and sample changes that fall on a step.
- The way back lands on the original's exact slice, its Amen step when the
  Amen knob is on, instead of a rounded one.
- Switches that do not fall on a jump (mid-slice sample changes, or during
  time stretch) keep the old two-block fade, as they start mid-sound.

## 0.8.0

- **Amen groove evolution** (`lib/amen_turing.h`, model
  `dev/fork-sim/amen3.py`):
  - **Kick insertion** from about 11 o'clock: double kicks on the step
    after a kick, then rolls of one, two or three kicks into a snare. Only
    untagged steps (hats, ghosts) take a kick, using the nearest kick slice
    of the sample. Snare steps never become kicks. Samples without drum
    tags get no kick insertion.
  - **Shuffle moves** replace the old local edits: swap with the other 16th
    of the half beat (the most common), one 16th late or early, one beat or
    half a bar away, two back.
  - **The attenuverter is a Turing mutation rate.** It no longer makes
    non-repeating random jumps or takes the loop out of sync. At 12 o'clock
    the loop is locked. Turning it either way raises the chance that a
    changed step gets a new move at the start of each pass, up to two per
    pass.
  - **Balance:** existing kicks are protected for longer (shift 20 levels,
    was 16), and snare snapping peaks at 40 % of changed steps (was 50 %).
  - A changed step never falls back to its own slice, so turning right only
    adds changes.
  - The LED preview shows added kicks in red.
  - RAM: +1 KB for the new per-step tables.
- Roadmap: the gate (TAP held + sample knob) is to be replaced with random
  rhythmic effects that keep every hit whole. The autopan replacement will
  not be a gate either.

## 0.7.2

- Retriggered hits keep their attacks. Every jump to a slice (sequencer
  step, retrigger, extreme burst) used to crossfade over a whole 10 ms audio
  block. Each repeated hit faded in slowly under the tail of the one before,
  which sounded like heavy compression. The model put the loss at up to
  9.5 dB in a snare's first millisecond. Jumps now fade in over 0.7 ms and
  the old slice fades out over 1.5 ms (`lib/slice_fade.h`). Hits stay within
  1 dB of dry.
- **Beat repeat:** the fades into and out of the repeat go from 10 ms to
  0.7 ms. The old exit fade cost the hit after a repeat about 12 dB.
- **Triplet repeat:** the dry/wet ramp goes from 5.8 ms to 0.7 ms.
- Model: `dev/fork-sim/xfade.py`.
- This, not the OTT, is the likely cause of the compressed sound on
  stutters. The OTT stays off for now.

## 0.7.1

- The OTT is switched off. On hardware it still made the output choppy
  during some effects. It is compiled out behind `ECTOCORE_OTT` in
  `lib/ott.h`, so it uses no RAM or CPU and adds no latency. The code
  stays for a later rework (see the roadmap).

## 0.7.0

- BREAK knob intensity (`lib/break_intensity.h`): 0 at 10 o'clock (jungle),
  146 at 2 o'clock (breakcore), 256 fully right.
- **Retriggers:**
  - rates from 1/8–1/32 up to 1/32–1/128;
  - rolls of 2–4 slices up to 4–12;
  - pitched steps up to 9 half-semitones per retrigger;
  - extreme bursts on 33 % of tight slices at 10 o'clock, up to 94 % fully
    right;
  - more two-slice bursts, faster constant rolls and wider bends further
    right.
- **Beat repeat:**
  - loops from 1/4–1/16 up to 1/16–1/64;
  - 1–2 slices up to 2–8;
  - the length is clamped to the ring buffer. It could overflow before at
    slow tempos.
- **Triplet repeat:**
  - halved and quartered triplets towards the right;
  - two-slice bursts from 42 % up to 78 %;
  - the safety limit now works from the burst length.
- Docs: design philosophy, effects review, roadmap, versioning
  (`docs/fork/`), and agent instructions (`AGENTS.md`).
- CI names builds `fx-v<version>[-dev.<sha>]_core-<core>`.
- Python simulation models are in `dev/fork-sim/`.

## 0.6.2 (3267eb0)

- OTT transient guard: during an onset a band's gain holds the hit between
  its dry level (plus the shaper's boost) and 3 dB above it. Leftover
  compression can no longer squash a hit.

## 0.6.1 (05d62c2): do not use

- OTT: 2.9 ms lookahead (no burst at the start of each hit), timings tuned
  for breaks, soft-knee hiss floor, loudness compensation.
- Superseded by 0.6.2: the lookahead let compression squash transients by up
  to 13 dB.

## 0.6.0 (2daa5ec)

- Retriggers twice as likely on snare slices.
- Extreme retrigger bursts (constant, speed up, slow down) on tight slices.

## 0.5.0 (78a700f)

- The Amen loop protects kicks and snaps changed steps to snares fully
  right.
- BREAK: time stretch and tape stop avoid kicks. Beat repeat and triplet
  repeat favour snares.

## 0.4.0 (b095220)

- The Amen knob plays full-length Turing-style slice loops. Fully left is the
  original loop and rerolls.

## 0.3.1 (7c01a34)

- OTT: fixed the choppy release (attack-only transient shaper, softer hiss
  floor).

## 0.3.0 (b9a3566)

- OTT: hiss floor, per-band transient shaper, less bass grit.

## 0.2.3 (bcd0274), 0.2.2 (6499071), 0.2.1 (fded6a5)

- BREAK time stretch hard-limited to 1–2 slices.
- Triplet repeat plays one- or two-slice bursts.
- Long triplet stutters stopped, and effects locked to the external clock.

## 0.2.0 (75ea850)

- Tempo-synced OTT driven by the BREAK knob.

## 0.1.0 (dab15e5)

- The triplet beat repeat replaces the delay, and the slice tunnel replaces
  the reverb.
- Includes the earlier fork patches:
  - analog-style output limiter (6be2c14);
  - turning the BREAK knob down stops running grimoire effects (546ee9f);
  - BETA hardware CI (b7aecf1).
