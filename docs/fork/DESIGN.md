# Ectocore fork: design philosophy

The fork turns the Ectocore into a break-mangling instrument for jungle and
breakcore. Each control has one job, and every effect has to serve the job of
the control it belongs to. If a change does not fit the job of any control, it
does not belong in the fork.

Agents and contributors: read this before changing how any control or effect
behaves. [REVIEW.md](REVIEW.md) checks the current effects against this
document. [ROADMAP.md](ROADMAP.md) lists the planned work, and
[VERSIONING.md](VERSIONING.md) explains how releases are numbered.

## Principles (apply to everything)

1. **Groove first.** The original break's kicks and snares are the reference.
   Every edit stays on the clock grid. It is bounded in slices or clock ticks,
   and the pattern rejoins where it would have been had the edit not happened.
   An effect that drifts off the grid or loses the downbeat is a bug.
2. **Transients are always kept.** No processing may leave a hit quieter than
   its dry level, apart from what the effect itself deliberately does, such as
   a filter. No gating, no clicks, no compression tail that squashes the next
   hit. Any compressor or dynamics stage must prove this in a model first.
   Fades at a jump (retrigger, repeat, slice change) are short: about 0.7 ms
   in and 1.5 ms out, never a whole 10 ms audio block (see
   `lib/slice_fade.h`).
3. **Loudness neutral.** Any setting stays within about 1 dB of bypass on
   average. Turning a knob up makes things more extreme, not louder.
4. **One direction per knob.** Turning a knob further right only ever adds
   more of its one quality. A position always has the same character: it may
   be random, but the position sets the odds.
5. **Predictable where it should be.** The Amen knob is deterministic: a
   position repeats exactly until you reroll. The BREAK knob is stochastic,
   and its position sets the odds.
6. **Upstream untouched.** All fork behaviour sits behind `INCLUDE_ECTOCORE`.
   Zeptocore builds are unchanged, so fork patches can be carried to new
   upstream versions.
7. **RP2040 budget.** The audio path uses integer DSP, with no per-sample
   floats. Work runs at control rate (every 16 frames) where possible. Each
   new buffer's RAM cost is noted in its header.
8. **Clean downbeats.** The bar's first slice mostly plays dry: BREAK
   effects rarely start on it and mostly end at the barline (0.14.0,
   `lib/break_bar.h`). Edits are fills into the downbeat, not over it.
   When the bar's grouping holds a three (7/8, 6/8, 3+3+2), the start of
   every group is kept too, more loosely (0.29.0). Over a 4-bar phrase the
   fill goes in the last group of bar 4, and bar 1 has fewer edits (0.30.0,
   on test).

## Knob positions

The pots turn through about 300 degrees, from 7 o'clock to 5 o'clock. Knob
values run from 0 to 1024.

| Clock | Travel | Value |
|---|---|---|
| 7:00 | 0 % | 0 |
| 9:30 | 25 % | 251 |
| 10:00 | 30 % | 307 |
| 12:00 | 50 % | 512 |
| 2:00 | 70 % | 717 |
| 5:00 | 100 % | 1024 |

## BREAK knob: from jungle to breakcore

**Its job:** momentary events that mangle the break as it plays, then hand
back to it. It never changes the loop itself; that is the Amen knob's job.

**Zones:**

- **Off (below 9:30).** No effects.
- **10 o'clock: jungle.** What a 1994–97 jungle producer does to a break in a
  sampler:
  - 1/16 and 1/32 rolls, and short beat repeats (1/8 to 1/16);
  - reverses, pitch-downs, filter moves and tape stops;
  - a time-stretched slice or a triplet fill now and then.

  Expect about one or two edits per bar. The tone runs from clean to sampler
  grit, with no harsh distortion.
- **10 to 2 o'clock.** Effects get more frequent and more extreme together.
- **2 o'clock and beyond: breakcore.** Constant edits:
  - retrigger buzzes from 1/64 to 1/128;
  - rolls that bend in pitch, speed up or slow down;
  - long stutters, smaller triplets, heavy distortion and bitcrush.
- **Fully right.** Maximum chaos, still locked to the grid.

**Direction:** turning BREAK right makes the sound denser, more aggressive
and more chaotic, but it always keeps the groove. Edits stay on the grid
and rejoin the pattern, the kick and snare hits stay whole and in time, and
the loop is still recognisable under the mangling. Chaos means more and
harder edits, never smeared, chopped or lost hits. Anything that blurs
transients or breaks the pulse at high settings is a bug, not character.

**How it is built:**

- **Frequency** comes from the cubic curve in `break_fx_update`, times each
  effect's `break_fx_probability_scaling`.
- **Extremeness** comes from `break_intensity()` in `lib/break_intensity.h`.
  It is 0 at 10 o'clock, 146 at 2 o'clock and 256 fully right. Each effect
  keeps its choices in a table ordered from mild to extreme. It picks with
  `break_pick()`, whose window slides from the jungle end to the breakcore end.
  It sizes continuous parameters with `break_lerp()` and odds with
  `break_chance()`. A new effect must have a mild version and an extreme
  version.
- **Variations** (0.9.0). When an effect starts, it picks how its main
  setting moves over its steps (`break_fx_modulate`):
  - hold;
  - a ramp up or down;
  - extreme and mild on alternate steps;
  - a random setting each step.

  Further right, holds get rarer and the rhythmic kinds more common. Each
  effect lists the variations that suit it. The knob's intensity sets the
  range the setting moves in, and it is read on every step. A new effect
  should have at least one moving variation besides hold.
- **Durations** are skewed with `break_skew()`, so the shortest length is
  the most common and the longest the rarest.
- **Tone effects** (distortion, loss) mix with the dry break and are
  levelled to its loudness (`lib/break_tone.h`). The tone stays clean to
  gritty at 10 o'clock.
- **Drum awareness** comes from the slice tags (`slice_type`: 1 kick,
  2 snare):
  - time stretch and tape stop avoid kicks;
  - repeats and retriggers favour snares;
  - extreme retrigger bursts only play on slices whose hit is right at the
    start ("tight" slices, from the transient data).
- **Rhythmic edits** (0.10.0, `lib/break_rhythm.h`, slot 9) replay or move
  whole 1/16s: swing, doubles, skips, ghost snares, half time, double speed
  and regrouping in threes (in the bar's own groups when it holds a three,
  0.30.0, on test). They own playback while they run (as an extreme
  retrigger does) and publish each jump a block early with a pre-roll, so
  hits land on time without flams. A new edit must keep every hit whole and
  rejoin the pattern.
- **Bounds.** Every edit is one or two slices, or a clock-quantised length,
  and rejoins the pattern. Rhythmic edits run a beat or two at 10 o'clock
  and up to a bar fully right.
- **OTT** (rebuilt in 0.11.0, on since 0.11.1) is the BREAK knob's production layer: a
  two-band upward compressor that lifts the material between hits, gently
  at jungle settings and hard at breakcore settings. It never turns a hit
  down (principle 2). It cannot be loudness neutral without turning the
  hits down, so it bends principle 3: the output is 0.2 dB louder at
  10 o'clock and about 2 dB louder fully right, and the limiter takes the
  rest. Its gain follows only the music and the knob: nothing rolled at
  random, and nothing that resets on a mute.

## AMEN knob: evolving the groove

**Its job:** the loop itself. Fully left plays the original sample loop and
rerolls the variations. Turning right evolves it cleanly towards three things:

1. **faster kick patterns:** double kicks, then kick rolls into the snare;
2. **more shuffled loops:** local rearrangements of nearby slices;
3. **more random slices:** jumps anywhere, from a Turing-style register.

**Rules:**

- **Nested.** A step that has changed at one position stays changed at every
  position further right, and turning back removes the same changes.
  Thresholds are drawn once per reroll.
- **Full length, exact repeats.** Every position plays a full-length loop that
  repeats exactly. Randomness lives only in the reroll, never in playback.
- **Downbeats and backbeat change last.** The kick on the one and the snares
  on 2 and 4 are the skeleton. Existing kicks are protected (shifted 20
  levels), and added kicks build on them rather than replacing them. Snare
  steps never become kicks.
- **How it is built** (`lib/amen_turing.h`, model `dev/fork-sim/amen3.py`):
  - shuffle moves come first: swap with the other 16th of the half beat,
    one 16th late or early, one beat or half a bar away;
  - kick insertion starts around 11 o'clock: double kicks after existing
    kicks, then rolls of up to three kicks into a snare, using the
    sample's own kick slices;
  - jumps anywhere from the Turing register come last;
  - snare snapping (up to 40 % of changed steps fully right) keeps the
    chaotic end on the backbeat without turning it into all snares.
- **The attenuverter is the mutation rate.** It is locked at 12 o'clock.
  Turning it either way raises the chance that one changed step gets a new
  move at the start of each pass, up to two per pass. The loop drifts like
  a Turing machine just off "locked", and every pass between mutations
  repeats exactly.
- **Whole slices only.** AMEN never cuts inside a slice: that doubles and
  clips hits (0.31.0 and 0.31.2, BS-28). Finer moves need a loop with finer
  slices on the card, cut where no hit starts just before the line
  (`dev/fork-slices/`).
- **Not its job:** tone, momentary effects, anything that does not repeat.

## AMEN and BREAK by the phrase (0.31.0, on test)

On loops it can read, both knobs work by musical places in the phrase
(`lib/groove_compose.h`, `lib/groove_plan.h`, `lib/groove.h`,
`lib/groove_fx.h`). The zones and
principles above still hold; this is another way to reach them.

- **The map.** The kick, snare and other markers of the sample, on a 1/16
  grid, with how far each hit is from the grid. The bar comes from the time
  signature and grouping: kick on the one, snare on the backbeat group.
- **The plan.** The main loop plans each bar before it starts: a list of jumps
  and effects with their ticks. The timer plays the list, each jump early
  enough for the next audio block, so hits land without flams. The sequencer
  counts on underneath, so when anything takes over (stutter, tunnel, sample
  change, both knobs off) the loop is where it would have been.
- **One composer, two knobs** (0.33.0, `lib/groove_compose.h`, after the owner's
  Long Break). It writes with single hits over the loop's own bar. Its one and
  backbeat hold, the loop's hats go on underneath, and the rest may change.
  0.31.0 to 0.32.0 had two systems side by side, AMEN moving pieces of the loop and
  BREAK filling gaps, and neither could answer the other.
- **AMEN is invention:** how far from the loop the writing goes. Left: an idea in
  the second half of a bar now and then. 12 o'clock: as Long Break comes. Right:
  nearly every bar, with the loop's bars as the place it returns to.
- **BREAK is energy:** density, syncopation, the size of the fills, and how often
  a phrase is said in effects. Jungle at 10 o'clock and breakcore from 2 o'clock
  hold as before; the extreme versions begin at 2.
- **An idea** is a rhythm of 5 to 12 1/16s, a piece of the loop's own with one to
  three changes. It is developed one change at a time, so it stays known. Four bars
  take one of seven courses (idea, echo, answer, a figure across the beat, the
  loop), and a judge keeps the best of 12 versions.
- **An effect is a hit** with a length, a speed and a pitch, and effects make
  phrases as drums do. They are said, then answered with the pitches turned round.
  A roll begins with the kick or snare it is on and never covers the next one.
- **The grimoire chooses the means, not the music.** A rune with one effect still
  has that effect in every kind of phrase, from 10 o'clock on. Beat repeat and the
  rhythmic edits work on the bar's own pattern, so the backbeat holds. No swing
  (owner, 1 January 2027).
- **The form has no end.** Chapters of 64 bars with an energy line of their own hold
  two themes, and the second goes on into the next chapter, so there is always
  something known beside something new. Old themes come back. The attenuverter says
  how soon; fully left, never.
- **Everything comes from a seed,** so a bar can be planned again just the same
  when a knob moves, and a phrase needs only the number of its best version.
- **Where to cut.** A cut lands on a marked hit (and just before it, where it is
  early or has a grace note), goes back to the loop's own bar, or lands in a tail:
  never through a hit, whatever the slices are. Every attack in the file needs its
  mark, grace notes among the "other" hits, or it can double or clip. Above 150 BPM
  the writing prefers hits that follow each other in the loop, so there are fewer
  cuts.
- **Mixed slice lengths are even slices, some of them tied** (0.32.0). Slices
  that differ in length drift on an external clock. A 1/8 slice is one clock
  pulse, so a loop keeps even 1/8s and a tag says where not to cut. In each
  4/4 bar of the file these must stay free: beats 1 and 3, beat 2 or 4, and two
  of the off-beat 1/8s (a bar of 5/8 or 7/8 ends on one).
- **Repeats are for fills and effect phrases.** Never two in a row; pitched ones
  and 1/64s only from 2 o'clock, a pitched one at most once a bar.
- **When it does not fit** (no kick or snare markers, mixed slices, slices off
  the grid, a CV in AMEN) the two knobs work as in the sections above.

## Changing or adding an effect: checklist

1. Which control's job does it serve, and in which zone? What are its mild
   and its extreme versions?
2. Is it bounded (slices or clock) and does it rejoin the pattern?
3. Does it keep transients and loudness (principles 2 and 3)?
4. Is it under `INCLUDE_ECTOCORE`? What does it cost in CPU and RAM?
5. Has the DSP been simulated in Python first? There is no host C compiler or
   pico-sdk locally, so firmware builds run in GitHub CI.
6. Have you bumped `FORK_VERSION`, added a `docs/fork/CHANGELOG.md` entry, and
   updated REVIEW and ROADMAP if the verdict or plan changed?
