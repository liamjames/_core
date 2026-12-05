# Effects review: purity of purpose

This review checks every effect against [DESIGN.md](DESIGN.md) as of fork
`0.7.0` (core 8.1.0). It asks whether the effect serves its control's job,
behaves right at 10 o'clock (jungle) and at 2 o'clock and beyond (breakcore),
and keeps the principles (grid, transients, loudness).

Verdicts:

- **Keep:** fits as it is.
- **Retune:** right effect, wrong range or no intensity scaling.
- **Rethink:** does not serve the knob's job; replace it or confine it.

Nothing here has been verified on hardware yet. All checks are from the code
and the Python models.

## BREAK knob

### How often effects fire

At 10 o'clock the cubic curve gives about 1.5 activations per bar across all
effects (before refractory periods). That matches "one or two edits per bar".
At 2 o'clock refractory periods are the limit: constant edits. **Keep.**

Effects stop below about 9:30 (25 %). Between 9:30 and 10 o'clock effects fire
at their mildest settings, a gentle lead-in to the jungle zone. **Keep.**

### Per effect

The index is the BREAK effect slot, which is also the grimoire rune bit.

| # | Effect | Fit | At 10 o'clock | At 2 o'clock and beyond | Verdict |
|---|---|---|---|---|---|
| 0 | Distortion (fuzz) | Tone, breakcore | Same drive as fully right | Same | **Retune:** confine to 12 o'clock and beyond, or scale drive with intensity |
| 1 | Loss (shaper) | Tone | Random 0–255 amount, can be harsh at jungle settings | Same | **Retune:** amount from `break_lerp` |
| 2 | Bitcrush | Sampler grit, jungle-friendly | Mild (bits/rate 210–255) | Same mild amount | **Retune:** jungle 12-bit grit, breakcore heavy crush |
| 3 | Filter | Jungle staple | Static random cutoff for 4–8 steps | Same | **Retune:** jungle filter *moves* (sweeps over a slice or two), more resonance at breakcore |
| 4 | Time stretch | Edit | 1–2 slices, avoids kicks | Same | **Keep.** Could later pick a more extreme stretch ratio with intensity |
| 5 | Triplet beat repeat (fork) | Edit, jungle fills | Full-size triplets, 2 slices 42 % | Smaller triplets (halved, quartered), 2 slices up to 78 % | **Keep** (scaled in 0.7.0) |
| 6 | Comb | Metallic tone | Same as fully right | Same | **Rethink:** not a jungle idiom. Confine to the breakcore zone, or replace with a rhythmic effect |
| 7 | Beat repeat | Edit | 1/4 to 1/16 loops, 1–2 slices | 1/16 to 1/64 loops, up to 8 slices | **Keep** (scaled in 0.7.0). 0.8.2 fixed it running on both playback streams of a slice jump (doubled hits, skipping loops), which is the likely cause of the choppiness at high BREAK settings |
| 8 | Slice tunnel (fork, reverb slot) | Edit (break swap) | One slice from another sample, then back | Same | **Keep.** It is momentary and returns, so it stays BREAK rather than Amen. 0.8.1 keeps its hits when switching in and out. Could tunnel more often or for two slices at high intensity |
| 9 | Autopan | Stereo movement | Pans 2–8 beats | Same | **Rethink:** neither jungle nor breakcore, and inaudible on a mono rig. Replace with a transient-preserving rhythmic effect, not a gate (see the gate row) |
| 10 | Pitch down | Jungle staple | Random depth | Same | **Retune:** depth from intensity. It also silently does nothing outside 120–180 BPM, which is wrong for slow or very fast breaks |
| 11 | Pitch up | Breakcore-ish | Same as fully right | Same | **Retune:** mostly a breakcore effect; same tempo dead zone |
| 12 | Reverse | Jungle staple | 1–8 slices, the most frequent effect (scaling 90) | Same | **Keep.** Could be slice-aligned more strictly |
| 13 | Retrigger | Edit | 1/8 to 1/32 rolls of 2–4 slices; extreme bursts on 33 % of tight slices | 1/32 to 1/128 rolls of up to 12 slices; extreme bursts on 94 % | **Keep** (scaled in 0.7.0) |
| 14 | Retrigger with pitch | Edit, breakcore | As 13, gentle bends | As 13, steps up to 9 per retrigger | **Keep** (scaled in 0.7.0) |
| 15 | Tape stop | Jungle/DnB staple | Rare (scaling 10). Lets go when a kick starts | Same | **Keep.** Rarity is right. Could stop faster at high intensity |
| – | Gate (TAP held + sample knob, `FX_TIGHTEN`) | Not a BREAK effect: a manual control | Cuts every slice short after a set time | Same | **Keep as is.** A deliberate manual effect; checked on hardware, it is not the cause of the choppiness at high BREAK settings |
| – | OTT | Production layer | Glue | Crushed | **Removed in 0.7.1.** On hardware it still made the output choppy during some effects. Compiled out (`ECTOCORE_OTT`); see the roadmap |

## AMEN knob

| Aspect | Current behaviour | Verdict |
|---|---|---|
| Original fully left, reroll there | Yes | **Keep** |
| Nested, one-direction evolution | Per-step thresholds drawn once per reroll | **Keep** |
| Full-length loop that repeats exactly | Yes, without the attenuverter (next row) | **Keep** |
| Attenuverter | Before 0.8.0 it set non-repeating random jumps (`probability_of_random_jump`). Since 0.8.0 it is a Turing mutation rate: locked at 12 o'clock, up to two changed steps re-drawn per pass at either end | **Fixed in 0.8.0** |
| Faster kick patterns | Since 0.8.0, kick insertion from about 11 o'clock: double kicks after kicks, then rolls of up to three kicks into snares. In the model, a 2-bar break with 8 kicks plays about 11 at 12 o'clock and 13–14 from 2 o'clock | **Fixed in 0.8.0** |
| Shuffled loops | Since 0.8.0: swap within the half beat (the most common move), one 16th late or early, one beat or half a bar away, two back | **Fixed in 0.8.0** |
| More random slices | Turing-register jumps rise towards the right | **Keep** |
| Snares fully right | Changed steps snap to other snares, up to 40 % of them fully right (half before 0.8.0). In the model, fully right plays about 10 snares and 13–14 kicks in 32 steps, against 4 and 8 in the original | **Keep.** Check the density by ear |
| Downbeats change last | Yes (thresholds 12–32 on quarter notes) | **Keep** |
| CV plugged into Amen | Upstream CV start/stop behaviour | **Keep.** Separate mode, not part of the knob's philosophy |

## Known risks

- **Extreme retrigger speed.** A phase change takes effect once per 10 ms
  audio block, so retriggers top out at about 80 per second.
- **Transient data.** It is limited to 16 per lane (kick, snare, other).
  Slices in long samples may have none recorded, so they never count as
  tight.
- **Model the whole path.** The OTT was blamed for the compressed sound on
  stutters, but the cause was the playback engine's 10 ms crossfade on
  every jump (fixed in 0.7.2). The OTT models only ever saw the dry break.
  Model an effect together with the engine around it, and still listen on
  hardware.
- **Short fades and clicks.** The 0.7–1.5 ms fades can tick when they cut a
  loud low note mid-cycle. The model puts the worst case at +3.8 dB over
  the note's own largest step. If ticks are audible, lengthen the fade-out
  first and leave the fade-in short.
- **Per-stream source effects.** Effects in `process_source_fx` run once
  per playback stream, so twice in a block with a slice jump. That is only
  safe for effects with no memory between calls. Since 0.8.2 the beat
  repeat runs outside it. Any new effect with state must run once per
  block.
- **Beat repeat during time stretch.** The stretch path feeds the beat
  repeat output-rate stereo, while normal playback feeds it source-rate
  values. A repeat that spans the start or end of a stretch mixes the two.
  This is rare and only affects that one repeat.
- **Untested.** Nothing since 0.1.0 has been checked on hardware.
