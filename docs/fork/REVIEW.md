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
| 0 | Distortion (fuzz) | Tone, breakcore | A touch of drive at 25–63 % mix, level matched | Full fuzz; drive and mix ramp, alternate or jump per step | **Retuned in 0.9.0** |
| 1 | Loss (shaper) | Tone | Gentle setting at 19–44 % mix, level matched | The harsh setting up to half the time, mix up to full | **Retuned in 0.9.0** |
| 2 | Bitcrush | Sampler grit, jungle-friendly | 13–11-bit grit | Down to 4 bits and a sixth of the rate; moves per step | **Retuned in 0.9.0.** Stereo channels no longer bleed |
| 3 | Filter | Jungle staple | Sweeps over 1–2 slices, gentle cutoffs, low resonance | Lower cutoffs, more resonance, ramps and a rhythmic wah | **Retuned in 0.9.0** |
| 4 | Time stretch | Edit | 1–2 slices, avoids kicks, 2–4x | 8–16x, can slow further on the second slice | **Keep** (scaled in 0.9.0) |
| 5 | Triplet beat repeat (fork) | Edit, jungle fills | Full-size triplets; one slice about 80 %, two 20 % | Smaller triplets (halved, quartered), same lengths | **Keep** (scaled in 0.7.0; shorter in 0.13.0) |
| 6 | Comb | Metallic tone | Narrow spread, low feedback | Wide spread, more feedback; pitch glides per step | **Keep** (decided by ear after 0.10.0). Not a jungle idiom, but it stays as varied in 0.9.0 |
| 7 | Beat repeat | Edit | 1/4 to 1/16 loops; one slice about 80 %, two 20 % | 1/16 to 1/64 loops; one slice about 80 %, two 20 %, three about 2 %. Accelerating rolls (0.9.0) need two slices | **Keep** (scaled in 0.7.0). 0.8.2 fixed it running on both playback streams of a slice jump. 0.13.0 cut fully-right lengths from 2–8 slices to mostly one, after a listen on the module |
| 8 | Slice tunnel (fork, reverb slot) | Edit (break swap) | One slice from another sample, then back; since 0.26.0, with one-shots in the bank, the start of a one-shot for one or two slices instead | Same | **Keep.** It is momentary and returns, so it stays BREAK rather than Amen. 0.8.1 keeps its hits when switching in and out. 0.26.0 one-shots (owner decision) land on the loop's grid and rejoin in time; untested on the module |
| 9 | Rhythmic edits (fork, autopan slot) | Edit, jungle to breakcore | Swing, doubles, skips and ghost snares over a beat or two | Half time, double speed and regroups in threes up to a bar | **New in 0.10.0.** Replaces the autopan. Every hit stays whole; jumps are pre-rolled so they land without flams. **0.30.0 (on test):** in 7/8, 6/8 or 3+3+2 the regroup plays the bar's own groups. Listen for 2+2+3 in 7/8 |
| 10 | Pitch down | Jungle staple | 1–3 semitones, glides | A fifth to an octave; stairs, dives, octave jumps | **Retuned in 0.9.0.** Works at any tempo |
| 11 | Pitch up | Breakcore-ish | A quarter as likely as before, 1–3 semitones | 1.5 times as likely, up to an octave | **Retuned in 0.9.0** |
| 12 | Reverse | Jungle staple | 1–8 slices (short ones most often), the most frequent effect (scaling 90) | Can flip on alternate steps | **Keep.** Could be slice-aligned more strictly |
| 13 | Retrigger | Edit | 1/8 to 1/32 rolls, mostly two slices (up to three); extreme bursts on 33 % of tight slices | 1/32 to 1/128 rolls, mostly one slice (two 20 %, three about 2 %); extreme bursts on 94 %, two slices 20 % | **Keep** (scaled in 0.7.0). 0.13.0 cut fully-right lengths from 4–12 slices, after a listen on the module |
| 14 | Retrigger with pitch | Edit, breakcore | As 13, gentle bends | As 13, steps up to 9 per retrigger | **Keep** (scaled in 0.7.0; shorter in 0.13.0) |
| 15 | Tape stop | Jungle/DnB staple | Rare (scaling 10). Stops over 4–8 slices, often spins back up. Lets go when a kick starts | Stops over 1–2 slices; drag variation | **Keep** (scaled in 0.9.0) |
| – | Gate (TAP held + sample knob, `FX_TIGHTEN`) | Not a BREAK effect: a manual control | Cuts every slice short after a set time | Same | **Keep as is.** A deliberate manual effect; checked on hardware, it is not the cause of the choppiness at high BREAK settings |
| – | OTT | Production layer | Tails and ghost notes lifted about 1 dB | Lifted about 5 dB, up to 18 dB in gaps | **Rebuilt in 0.11.0** as a two-band upward compressor that never turns a hit down. On by default since 0.11.1, after a listen on the module |

**0.31.0** plays these 16 slots as notes in the gaps between kicks
and snares, planned a bar ahead (DESIGN.md, "AMEN and BREAK by the phrase").
The table above still holds for loops it cannot read. Verdict: **merged with 0.34.0.**
Listen for: too few notes at 10 o'clock, too few or too tame fully right, and
whether pitched repeats are now rare enough. **0.33.0** makes phrases of
them, and BREAK also sets how dense the bars are and how long the fills: 10 and 11
% of the bars have effects at 10 o'clock, 19 and 20 % at 12, 28 % at 2, 50 % fully
right (a clean Amen and loop 6 of the owner's bank 1, AMEN at 12 o'clock).
**0.33.1:** beat repeat (7) and rhythmic edits (9) work on the bar's own pattern, and
each effect alone on a rune is heard: in the model 1 to 14 % of the bars at 10
o'clock and 13 to 52 % fully right. Swing is out (owner, 1 January 2027).
**0.33.2:** jumps no longer begin inside their hit (BS-31); nothing else changed.
**0.34.0:** nor do the slice tunnel (8), stutters, extreme retriggers (13, 14),
rhythmic edits (9) and the old AMEN and BREAK (BS-32).
**0.34.1:** the colours (0, 1, 2, 3, 6) start with a fill's first hit and end before the
next beat 1; they were 20 to 33 ms late (BS-35). Listen again: a fill is a little more
coloured than before.

## AMEN knob

| Aspect | Current behaviour | Verdict |
|---|---|---|
| Original fully left, reroll there | Yes | **Keep** |
| Nested, one-direction evolution | Per-step thresholds drawn once per reroll | **Keep** |
| Full-length loop that repeats exactly | Yes, without the attenuverter (next row). Since 0.17.0 the loop is the most whole bars of the CC 85/86 bar that fit in the sample (the sample's own length in 4/4) | **Keep** |
| Attenuverter | Before 0.8.0 it set non-repeating random jumps (`probability_of_random_jump`). Since 0.8.0 it is a Turing mutation rate: locked at 12 o'clock, up to two changed steps re-drawn per pass at either end | **Fixed in 0.8.0** |
| Faster kick patterns | Since 0.8.0, kick insertion from about 11 o'clock: double kicks after kicks, then rolls of up to three kicks into snares. In the model, a 2-bar break with 8 kicks plays about 11 at 12 o'clock and 13–14 from 2 o'clock | **Fixed in 0.8.0** |
| Shuffled loops | Since 0.8.0: swap within the half beat (the most common move), one 16th late or early, one beat or half a bar away, two back | **Fixed in 0.8.0** |
| More random slices | Turing-register jumps rise towards the right | **Keep** |
| Snares fully right | Changed steps snap to other snares, up to 40 % of them fully right (half before 0.8.0). In the model, fully right plays about 10 snares and 13–14 kicks in 32 steps, against 4 and 8 in the original | **Keep.** Check the density by ear |
| Downbeats change last | Yes (thresholds 12–32 on beats; since 0.17.0 by place in the bar, so in any meter) | **Keep** |
| Odd meters (not 4/4) | 0.20.0's rebuild in groups of 2 and 3 was too repetitive (withdrawn in 0.20.1). Since 0.21.0, off fully left, each bar's first step plays a kick (the nearest kick slice); everything else as 0.17.0 | **New in 0.21.0.** Listen in 5/4 and 7/8 |
| Groups of three (CC 87) | Since 0.29.0 group starts take the place of beats: they change last and swap only with each other. Kicks and snares are not placed by group | **New in 0.29.0.** Listen in 7/8 as 2+2+3 and 4/4 as 3+3+2 |
| Themes (0.32.0) | Calls and answers from pieces of mixed length, two themes a chapter, new ones without end. Replaces shuffles, kick insertion and jumps where the loop fits. Model, loops 4 to 8 of the owner's bank 1, 8 rerolls, 32 bars, fully right, 0.30.0 on the half-bar banks against 0.32.0 on clean 1/8s: bars that begin with a kick 89 and 100 % in 4/4, 94 and 100 % in 7/8; backbeat kept 89 and 97 %, 76 and 95 %; bars left as the loop has them 31 and 6 %, 16 and 6 %; different bars in 32: 8 and 22 (by their slices), and then new ones. 0.30.0 on the same 1/8 bank keeps 62 % of the backbeat in 4/4 and 30 % in 7/8 | **On test.** Numbers say the rules hold, not that it sounds better: the owner's ears decide |
| Composing with single hits (0.33.0) | Takes the place of 0.32.0's pieces: ideas, answers, figures across the beat and fills, each note a marked hit. Hits doubled or clipped in 96 bars, AMEN at 12 o'clock and fully right, against 0.32.0 fully right: loop 6 of the owner's bank 1 at 200 BPM 1 / 2 and 3 / 3 against 14 / 14; a clean Amen 2 / 5 and 4 / 7 against 14 / 0; loop 5 in 7/8, whose grace notes have no marks, 38 / 34 and 25 / 21 against 1 / 0. Loudness within 0.5 dB of the loop | **On test.** Listen with both knobs up |
| CV plugged into Amen | Upstream CV start/stop behaviour | **Keep.** Separate mode, not part of the knob's philosophy |

## Known risks

- **Extreme retrigger speed.** A phase change takes effect once per 10 ms
  audio block, so retriggers top out at about 80 per second.
- **Transient data.** It is limited to 16 per lane (kick, snare, other).
  Slices in long samples may have none recorded, so they never count as
  tight.
- **Model the whole path.** The OTT was blamed for the compressed sound on
  stutters, but the cause was the playback engine's 10 ms crossfade on
  every jump (fixed in 0.7.2). The OTT models before 0.11.0 only ever saw
  the dry break. Model an effect together with the engine around it, and
  still listen on hardware.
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
- **Tone levels.** The distortion and loss loudness gains (0.9.0) were
  measured on one synthetic break. Real breaks with more or less headroom
  may come out a little louder or quieter.
- **Shared pitch envelope.** Pitch, tape stop and the tape stop's kick
  release all move one envelope. A pitch effect pauses its steps while a
  tape stop runs, and only the pitch effect that started it hands the
  pitch back.
- **Rhythmic edits and the sequencer.** An edit holds the sequencer as an
  extreme retrigger does (`retrig_beat_num` at `BREAK_RHYTHM_HOLD`). Anything
  that resets the retrigger meanwhile (a phrase-end retrigger) stops it, and
  it rejoins where the pattern would be. Jumps on the module's CV or keys
  during an edit wait until it ends.
- **Ghost-note level.** The ghost's volume changes for a whole audio block,
  starting with the jump into it. The old slice's 1.5 ms fade-out plays at
  the new level, which could tick on a loud sound.
- **OTT level and hiss.** The 0.11.0 OTT makes the output up to about 2 dB
  louder fully right, and after a second or more without hits it starts to
  lift hiss (about 4 dB after 1.7 s in the model). A noisy sample may need
  less depth than the model suggests.
- **Hardware status.** 0.9.0, 0.10.0 and the 0.11.0 OTT were listened to on
  the module (no bugs heard), and 0.12.0 was played for several days with no
  breaking issues. Its only finding, repeats running too long at high BREAK
  settings, is fixed in 0.13.0. Nothing is tagged yet.
