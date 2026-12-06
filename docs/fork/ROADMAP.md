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
- [ ] Listen on the module at 10 o'clock, 2 o'clock and fully right: the
      edits in time, no flams or clicks, the ghost notes quiet but heard.
- [ ] **Comb (6).** Confine it to the breakcore zone, or give its slot to
      this pool too. Decide by ear on hardware.

## 0.11.0: OTT rework

Bring the OTT back only once it passes a listening test on the module.
0.7.2 found that the slow crossfades on jumps, not the OTT, made
stutters sound compressed. So first build 0.7.2 with `ECTOCORE_OTT`
defined and listen again. The OTT may be fine as it is.

- [ ] **Find the choppiness first.** Record the output with the OTT on and
      off, under each effect (retriggers and extreme bursts, beat repeat,
      triplet repeat, tape stop, reverse, time stretch, slice tunnel), and
      note which ones chop. Likely causes to check:
  - gain changing at each new roll boundary (settings glide or bypass
    fades landing mid-effect);
  - the transient guard switching on and off on retriggered onsets;
  - the loudness compensation pumping on bursts;
  - the lookahead delay interacting with the mute path;
  - CPU overruns (`AP_MEASURE`) when it runs with the busiest effects.
- [ ] **Simpler design.** Consider a fixed, slow two-band glue compressor
      with no per-roll changes, or hold the settings still while a BREAK
      effect is running.
- [ ] **Model the effects too.** Run the model on rendered effect output,
      not only on the dry break.
- [ ] **Hardware sign-off** under every effect at 10, 12, 2 o'clock and
      fully right before `ECTOCORE_OTT` is defined again.

## 0.12.0: tooling

- [ ] Show the fork version on the LEDs at boot. Leave the sysex version
      untouched, because the web tool checks it.
- [ ] Release workflow: on a hardware-verified `fx-v*` tag, attach the .uf2
      to a GitHub Release.
- [ ] A CPU headroom report from the audio profiler (`AP_MEASURE`) in a
      debug build, to keep a budget per effect.

## 1.0.0: hardware-verified

- [ ] A listening pass on the module for every effect at 10, 12, 2 o'clock
      and fully right, with a list of breaks (Amen, Think, Apache, a long
      sample without transient data).
- [ ] No audio dropouts with every effect active at once, at 180 BPM.
- [ ] Amen positions repeat exactly over 64 bars with the attenuverter at
      12 o'clock. Fully left rerolls.
- [ ] Owner sign-off, then tag `fx-v1.0.0`.

## Later

- Grimoire rune presets for the zones ("jungle", "breakcore") in the web
  tool.
- A rebase procedure for a new upstream core version: carry the fork patches
  and record the new core in the build name.
- Find transients at load time when a sample has no transient data, so that
  more slices can count as tight.
