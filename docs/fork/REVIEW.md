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
| 7 | Beat repeat | Edit | 1/4 to 1/16 loops, 1–2 slices | 1/16 to 1/64 loops, up to 8 slices | **Keep** (scaled in 0.7.0) |
| 8 | Slice tunnel (fork, reverb slot) | Edit (break swap) | One slice from another sample, then back | Same | **Keep.** It is momentary and returns, so it stays BREAK rather than Amen. Could tunnel more often or for two slices at high intensity |
| 9 | Autopan | Stereo movement | Pans 2–8 beats | Same | **Rethink:** neither jungle nor breakcore, and inaudible on a mono rig. Replace with a dropout/gate (muting the break for a slice or beat is a core jungle move; fast gating suits breakcore) |
| 10 | Pitch down | Jungle staple | Random depth | Same | **Retune:** depth from intensity. It also silently does nothing outside 120–180 BPM, which is wrong for slow or very fast breaks |
| 11 | Pitch up | Breakcore-ish | Same as fully right | Same | **Retune:** mostly a breakcore effect; same tempo dead zone |
| 12 | Reverse | Jungle staple | 1–8 slices, the most frequent effect (scaling 90) | Same | **Keep.** Could be slice-aligned more strictly |
| 13 | Retrigger | Edit | 1/8 to 1/32 rolls of 2–4 slices; extreme bursts on 33 % of tight slices | 1/32 to 1/128 rolls of up to 12 slices; extreme bursts on 94 % | **Keep** (scaled in 0.7.0) |
| 14 | Retrigger with pitch | Edit, breakcore | As 13, gentle bends | As 13, steps up to 9 per retrigger | **Keep** (scaled in 0.7.0) |
| 15 | Tape stop | Jungle/DnB staple | Rare (scaling 10). Lets go when a kick starts | Same | **Keep.** Rarity is right. Could stop faster at high intensity |
| – | OTT | Production layer | Glue | Crushed | **Removed in 0.7.1.** On hardware it still made the output choppy during some effects. Compiled out (`ECTOCORE_OTT`); see the roadmap |

## AMEN knob

| Aspect | Current behaviour | Verdict |
|---|---|---|
| Original fully left, reroll there | Yes | **Keep** |
| Nested, one-direction evolution | Per-step thresholds drawn once per reroll | **Keep** |
| Full-length loop that repeats exactly | Yes, without the attenuverter (next row) | **Keep** |
| **Attenuverter adds random jumps** | Away from 12 o'clock the Amen attenuverter sets `probability_of_random_jump`, up to 100 % per step. These jumps never repeat, which breaks the exact-repeat rule | **Rethink:** repurpose as a Turing mutation rate (how often the loop drifts, like a Turing machine's probability knob), or confine to its own mode |
| Faster kick patterns | **Missing.** Existing kicks are protected, but no kicks are added | **Rethink:** add kick insertion (roadmap 0.8.0) |
| Shuffled loops | Partly: local edits (the slice before, one beat away, half a bar away, two back) | **Retune:** shuffle moves that keep the 8th-note feel, plus a swing/displacement option |
| More random slices | Turing-register jumps rise towards the right | **Keep** |
| Snares fully right | Changed steps snap to snares, up to half of them fully right (requested in 0.5.0) | **Keep, but balance:** with kick insertion, fully right becomes kick and snare dense. Check that it does not turn into all snares |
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
- **Untested.** Nothing since 0.1.0 has been checked on hardware.
