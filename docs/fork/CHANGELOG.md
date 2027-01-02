# Changelog

All versions are on core 8.1.0. 0.12.0 was played on the module for
several days with no breaking issues (December 2026). Tagged, so tested on the
module and released: `fx-v0.13.3`, `fx-v0.17.1` and `fx-v0.21.0`. 0.34.0 passed on
the module too and is in `main`, without a tag. Versions before 0.7.0 were assigned after the fact, so their
builds carry the old name `ectocore_beta_hardware_v8.1.0`.

## 0.34.1

On a test branch of its own, `test-0.34.1-timing`, from 0.34.0. A review of 0.34.0 in
the desktop simulation (`test/module`) found five faults (BS-35 to BS-39); four come
from the same 28 ms the file is read ahead. None was heard on the module first, and
the fixes have not been played on it yet.

- **BREAK's colours (distortion, loss, bitcrush, filter, comb) start with a fill's first
  hit and end before the next one.** They came 20 to 33 ms late: the first attack was
  dry, and the first 30 ms of the next beat 1 still had the effect.
- **CC 102 mutes and unmutes whole hits** when it is sent a 1/16 early. About 25 ms of
  the first muted hit was heard, and the first hit back had no attack. It has to come
  about 45 ms before its step now; a later one still acts at once.
- **Trig out follows every kick in fast rolls.** With BREAK fully right, one kick in six
  to nine of the rolls (5, 13 and 14 alone on a rune) gave no trigger. Nor did one in a
  triplet repeat of less than 30 ms.
- **The older AMEN and BREAK keep one timing.** On loops the new ones cannot read (no
  kick or snare marks, mixed slices, bars in 3 or 6), with CV into AMEN and with random
  jumps, the loop moved between on the clock and 28 ms after it, 16 times a minute with
  AMEN at 10 o'clock. It now stays 28 ms after the clock from the first jump until both
  knobs are fully left again.
- **The slice tunnel on such loops, and in such bars,** no longer switches the new BREAK
  on by mistake, which cut other effects short and came back to the tunnel 1.4 to 3.6
  times too often (since 0.31.0).

## 0.34.0

On the same test branch, and in place of 0.33.2, which was not sent to the owner. The
module's own firmware now runs on the desktop (`test/module`), and it found the other
places where a jump cut its hit (BS-32).

- **The slice tunnel (BREAK 8) goes to the other loop and comes back early enough:**
  it lost 28 ms of the hit each way. The bar it comes back to is planned while it is
  away. It starts only where a slice begins.
- **Stutters, extreme retriggers and rhythmic edits** strike each repeat whole and in
  time; they lost up to 28 ms of each.
- **A sample of the same bank asked for over MIDI** starts whole on beat 1.
- **Jumps that are only known on their step** (the old AMEN and BREAK on loops the
  phrase player cannot read, CV into AMEN) begin right at the hit. They then sound
  28 ms after the clock, until a jump made ahead of time or 16 steps straight on.
- **No skips when the speed changes:** the read-ahead was worked out again in every
  block, so each change of the clock's tempo or of a pitch moved the sound by 0.2 to
  4 ms with a click. It is now set at a jump and kept.
- **Start:** the 28 ms are made up 40 ms after the first hit, not 10 ms into it, and
  the pattern joins on a 1/8, so the first kick is not cut short.
- The SAMPLE knob still switches at once, in the middle of a slice, as before.
- The zeptocore builds again: the trigger output of 0.28.0 is kept to the Ectocore
  (BS-34). The Ectocore firmware itself does not change.

## 0.33.2

On the same test branch. The owner heard clipped slices with 0.33.1 wherever a slice
jumps (BS-31).

- **Jumps begin before their hit, not inside it:** the module reads the file 28 ms
  ahead of the play position, and a jump was not timed for that, so about 11 ms of
  the attack was missing at 140 BPM and a scrap of another hit came before it. Hits
  stay on the clock as they were.
- **`_jmp` debug build** (workflow input `jump_report`, `lib/jump_report.h`): prints
  over USB serial where each jump really starts, and switches between the timing of
  0.33.1 (key `o`, how it starts) and 0.33.2 (key `n`) while it plays. No MIDI, as in
  the other debug builds.
- The host test of the phrase player now reads ahead as the module does, and
  `dev/fork-sim/jumps.py` renders and measures the jumps on real loops.

## 0.33.1

0.33.0 was not sent to the owner: three effects did nothing, or next to nothing,
on a rune of their own (BS-30).

- **Beat repeat (7) says the last beat again:** the bar's own hits from the last
  strong one on, to the end of the bar, in phrases and now and then as the fill.
  Past 2 o'clock its end can be in shorter pieces. The backbeat stays in place.
- **Rhythmic edits (9) turn the bar's own pattern:** in threes, at double speed or,
  from 12 o'clock on, at half speed, to the end of the bar. The quiet ghost notes
  stay too. No swing (owner, 1 January 2027: "it complicates everything hugely").
- **Pitched retrigger (14) alone on a rune** rolls with a gentle bend before 2
  o'clock, and as before past it.
- **A rune with only colours (0 to 3, 6) or the slice tunnel (8)** uses them on most
  phrases and fills. Tape stop (15) alone also comes inside phrases.

## 0.33.0

On a test branch of its own, `test-long-break-compose`, from `test-amen-phrases`
(owner, 1 January 2027: "Long Break has a highly musical approach to edits",
"as hits in their own right with pitch and length that are used to assemble
phrases"; "BREAK and AMEN should be used to influence the composition, but not
necessarily in the same way as they are currently used"). It changes what both
knobs do. 0.30.0 stays the current firmware until the owner is sure.

- **Both knobs now steer one composer** (`lib/groove_compose.h`), which works as
  the owner's Long Break does, in integers. It writes with single hits: an idea of
  5 to 12 1/16s is laid over the loop's own bar, and every note gets a kick, snare
  or ghost note of the loop that suits its length and place. Ideas come back with
  one change at a time, are answered with the drums changed round, or run across
  the beat. Each phrase of four bars is the best of 12 versions.
- **AMEN is invention:** how far the drumming goes from the loop. In the model, on
  a clean Amen: at 9 o'clock an idea takes the second half of some bars, at 12
  o'clock about two bars in three hold one, fully right about one bar in six is
  still the loop's own (one in ten with BREAK right too).
- **BREAK is energy:** how dense and off the beat the bars are, how long the fills
  are and how often there is one, and how often a phrase is said in rolls, toms,
  reverses and held notes. Bars with effects: about 1 in 10 at 10 o'clock, 1 in 5
  at 12, a little over 1 in 4 at 2, half fully right.
- **Five kinds of fill** close the phrases: a drive, a figure three times, a
  descent, an open bar with a pick-up, a stop. Each leads into the one.
- **Effects are phrases too:** a line of moves, each a note with a length, a
  speed and a pitch, said once in eight bars or so and answered with its pitches
  turned round. Pitched rolls in full and 1/64s still wait for 2 o'clock, one
  pitched roll a bar; no repeat follows another; kicks and snares keep their place.
- **Chapters are 64 bars,** with a rise and fall of energy and two themes that
  take turns and meet at the height. The second theme opens the next chapter, or an
  old one returns. The Amen attenuverter: 12 o'clock 64 bars, from about 2 o'clock
  32, then 16, fully right 8; fully left the same chapter again.
- **Cuts land on marked hits, wherever they are** (BS-28 has a new check). A grace
  note marked with the "other" hits is cut before, not through. Tied slices are
  still never cut into.
- **A hit played higher runs faster,** so it is now taken from where the loop
  leaves room: the loop's next hit came in up to 15 ms before its own beat.
- **Fix, older than this branch (0.25.2 to 0.32.0, BS-29):** between 36 and 72
  minutes after power-on, and every other 36 minutes after that, stopping did not
  save the bank and sample.

## 0.32.0

On its own test branch, `test-amen-phrases` (owner, 1 January 2027: "assemble
bars in the same way as Long Break does, creating A and B phrases, call and
response", and "a fast, intelligent break shuffling system like Long Break's
endless mode"). 0.30.0 stays the current firmware until the owner finds this
more musical.

- **AMEN writes themes.** A theme is a call, an answer that begins the same and
  ends its own way, each changed once, a call in threes, and two fills. Every
  bar is put together from pieces of the loop of mixed length, cut where the
  time signature's groups begin, and is the best of up to 150 tries: near the
  loop but not a bar of it, its kick on the one and its backbeat kept, no hit
  doubled at a cut, room at the end of a call, a push at the end of an answer.
- **What comes back has changed.** The call returns as it was, so it is known
  again. Every other bar of a theme has one thing changed each time its phrase
  returns, and no bar of a theme says the same as another (tried on a clean
  Amen break, where a four-bar loop left the themes too alike: 32 bars fully
  right hold 15 to 18 different ones, 10 to 11 before this).
- **The loop's own late snare may end a phrase.** From 2 o'clock on, bar 4 can
  play the second half of a bar where the loop itself moves the backbeat, as the
  Amen does in its bars 3 and 4. Before, every backbeat was held.
- **The form goes on without end.** Two themes, A and B, share a chapter of 32
  bars (A A B A, then B, then both together), with the energy rising and
  falling below the knob's place. The next chapter keeps B and brings a new
  theme, or now and then the first one back. Themes are written in the
  background while the music plays.
- **The Amen attenuverter sets how soon new themes come** (on loops AMEN plays
  by the phrase): 12 o'clock every 32 bars, right of 2 o'clock every 16, fully
  right every 8, fully left never: the 32 bars repeat exactly. It was the
  mutation rate, and still is on other loops.
- **Slices can be tied.** 4 added to a slice's tag in the `.info` file (4, 5 or
  6) says the loop must not be cut before it, so even 1/8 slices act as a mix
  of long and short ones and still keep to the clock.
- The pieces' lengths are as before: no 1/8s above 150 BPM, never shorter than
  the loop's slices.
- Checked with 600 bars on a clock 1 % off the module's own tempo: every kick
  and snare still on time.

## 0.31.3

The test branch is open again (owner, 1 January 2027: loops need clean 1/8
slices anyway for x/8 time signatures, so the branch is judged on banks that
have them). 0.30.0 stays the current firmware until the owner has heard it.

- **AMEN never cuts finer than the loop's own slices** (BS-28). Loops with 1/8
  slices get every piece 0.31.2 had: half and quarter bars above 150 BPM,
  quarter bars and 1/8s up to it. Loops with half-bar slices move by half bars
  only, at any tempo, so the banks in use now stay clean.
- **New tool, `dev/fork-slices/slices.py`:** copies a bank with even, clean 1/8
  slices. A hat that starts 5 to 28 ms before a line leaves a doubled or
  clipped hit at the cut; the tool takes it away or moves it onto the line and
  leaves the rest of the loop bit for bit as it was.

## 0.31.2

- **AMEN's pieces follow the tempo** (owner, 31 December 2026: "For fast speeds
  a half bar is safe; I think you could get away with some quarter bar slices
  mixed into it but not 1/8th bars. For slow loops I think 1/4 or even some
  1/8th", and "it's safe to treat anything above 150bpm as unsuitable for 1/8
  slices on most drum loops"). Above 150 BPM AMEN moves half bars, with quarter
  bars in the pick-ups and the fill. At 150 and below it moves quarter bars,
  with 1/8s there. The cuts are counted from the barline, so the banks need not
  be saved again.
- **A loop saved in slices longer than half a bar still moves by whole slices
  only**, at any tempo: the way to keep a busy loop calmer. Shorter slices no
  longer make AMEN's pieces shorter.
- Bar 3 in threes (2 o'clock) is now 3 + 3 + 2 in 1/8s, not in 1/16s.
- When the tempo crosses 150 BPM the new pieces start with the next bar. Going
  down, the change comes at 148, so a clock at the edge does not flutter.

## 0.31.1

- **Fix: AMEN plays whole slices** (owner, on the module, 31 December 2026:
  "AMEN is too messy at 200bpm; loop slices have been kept deliberately large
  to avoid this"). 0.31.0 cut the loop at any kick or snare, down to 1/16s,
  whatever its slices were. Now a slice is the smallest piece AMEN moves
  (BS-28). The 4-bar phrase stays: the idea, its answer, the fill and the rest
  are built of slices, so how much AMEN changes depends on how finely the loop
  is cut. With half-bar slices each half bar comes from another bar, and the
  half-bar fill plays a kick half in place of the snare half.
- A tape stop (15) now lets go on the timer, so the hit after it plays even
  when the main loop is busy.

## 0.31.0

A test build on branch `test-musical-amen-break`, from 0.30.0. The owner
picked "Both in one test build" on 31 December 2026 from the write-up
"AMEN and BREAK by the phrase". Not merged until it has been heard on the
module.

- **Both knobs work on hits, not slices.** They read the sample's kick, snare
  and other markers on a 1/16 grid, whatever the slices are (a loop cut in
  half-bar slices could only change on beats 1 and 3 before), and each bar is
  planned before it plays, in any time signature.
- **AMEN builds a 4-bar phrase** from one short idea made of the loop's own
  hits, and turning right adds whole moves: pick-ups in bars 2 and 4, the idea
  in bar 2, a one-beat fill in bar 4, the idea's answer, bar 3 developed, then
  in threes, a half-bar fill, and at the far right bar 1 too. Kick on the one,
  and the backbeat snares stay except under the half-bar fill. Every pass of
  the phrase is the same until a reroll or a mutation. A loop of one or two
  bars becomes four.
- **The attenuverter** still mutates: each change is one that can be heard at
  the knob's position (another rhythm, not another slice of the same).
- **BREAK's effects are notes in the gaps** between kicks and snares, with a
  length and a pitch, mostly up to a beat long, most of them at the phrase's
  turns. The kicks and snares AMEN plays are never covered. The runes choose
  the effects as before; 9 is now a ghost snare, 7 plays the beat before
  again, 8 lets another loop answer for half a bar, 12 swells backwards into a
  hit, and 10 and 11 play the hit as a falling or rising tom.
- **Fewer extreme repeats** (owner, 31 December 2026, on the sound example:
  "too many extreme pitched beat repeats"). Repeats that change pitch (14)
  only from 2 o'clock, one a bar at most even fully right; 1/64s only from
  2 o'clock over the last 1/16 before a barline; no 1/128 buzz; never two
  repeats one after the other.
- **Falls back to 0.30.0's AMEN and BREAK** where a loop cannot be read this
  way: no kick or no snare markers, slices of mixed length or off the 1/16
  grid, one-shots, loops under half a bar or over 16 bars of 4/4, CV in the
  AMEN jack, the sequencer, and bars that are not whole 1/16s. With both knobs
  off, playback is exactly as before.
- Code `lib/groove_plan.h` (plans), `lib/groove.h` (timer), `lib/groove_fx.h`
  (main loop); model `dev/fork-sim/groove.py`, which runs the same C; host
  test `test/groove`. RAM and CPU: `docs/fork/BUDGETS.md`.
- The build scenarios run the host tests side by side (49 s, was 117 s).

## 0.30.0

A test build on branch `test-fills-and-groups`: ideas 3 and 5 from the
grouping write-up, picked by the owner on 30 December 2026 ("I would like a
branch with your suggestions 3 and 5 for me to test"). Not merged until they
have been heard on the module.

- **Fills by phrase.** Over each 4-bar phrase, BREAK plays more in the last
  group of bar 4 and less in bar 1:
  - in the last group of bar 4 (beat 4 in 4/4, the three in 7/8 as 2+2+3)
    every effect is 3 times as likely to start at 10 o'clock, falling to
    twice fully right;
  - in bar 1 an effect that would start is dropped half the time;
  - bars 2 and 3, the clean beat 1 and the group rule stay as they were.
  - In the model, at 2 o'clock in 4/4, that last beat is under an edit 74 %
    of the time instead of 53 %, and bar 1 24 % instead of 41 %.
  - The phrase is the one CC 102 gives. Without CC 102 it is 4 bars from
    Start, or from TAP + MODE. In half and double time it is still the
    sequencer's 4 bars.
- **Edits in the bar's own groups.** When the grouping holds a three, the
  regroup in BREAK 9 (rhythmic edits) plays the bar's own figure at double
  speed, so 7/8 as 2+2+3 gives 2+2+3 1/16s, not 3+3+2. With less room before
  the barline it plays the end of the figure (2+3). In those bars the regroup
  is also picked about twice as often (19 % of rhythmic edits at 2 o'clock,
  was 10 %). Bars in plain twos still regroup in threes.
- Models `dev/fork-sim/phrase.py` and `rhythm.py` (no added flams, exact
  rejoin); host test `test/meter`. RAM: see `docs/fork/BUDGETS.md`. Not yet
  heard on the module.

## 0.29.1

- **Fix: the time stretch, rhythmic edits and extreme retriggers no longer
  run over beat 1** in a bar whose last slice is cut short (7/8 with 1/4
  slices, 0.29.0). They end before the short slice and do not start on it
  (BS-27). 4/4, and any bar of whole slices, plays as in 0.29.0. Found in
  the code, not reported from the module.

## 0.29.0

- **Time signature, grouping and bar from WITCHLETS** (owner's request of 30
  December 2026: "ensure that time signature and grouping is read and
  interpreted effectively from these CCs, protecting all downbeats and any
  groove"). Channel 1, jack or USB:
  - **CC 86 is the bottom number and CC 87 the grouping** (a bit per group:
    1 = three, 0 = two); **CC 85, the top number, applies the three.** Before,
    CC 86 was the bars per clean downbeat and CC 87 the bottom number, so
    WITCHLETS' 7/8 was read as 7/4 and its 4/4 kept one downbeat in four
    clean (BS-25). Bars per clean downbeat moved to **CC 88**.
  - **CC 102 = 1 to 4** just after a downbeat says which bar of the phrase it
    is. The module's own count runs on, and this confirms it or puts it
    right: after a lost clock, when switched on mid-song, after TAP + MODE,
    and when a section starts the phrase over. CC 102 at 0, 5-63 and 64-127
    is still the slice mute; 1-4 no longer unmutes.
  - A new bar length while playing starts the bar and the loop there.
  - CC 85 alone (WITCHLETS 0.9 RC1 and before) works as it did. The grouping
    is then WITCHLETS' default for that signature.
  - /1, /3 and /6 are read too. In /3 and /6 bars that are not whole 1/8s,
    the loop starts over with every bar.
- **Every downbeat has an attack on a clock** (BS-26). In a bar that is not
  whole slices (7/8 with 1/4 slices) each bar now starts a new slice and the
  one before is cut short; before, every other downbeat fell inside a slice.
  4/4 is never cut.
- **Groups are kept** when the grouping holds a three (7/8, 6/8, 4/4 as
  3+3+2). Bars in plain twos play exactly as in 0.28.1 (checked in 2/4, 3/4,
  4/4, 5/4 and 6/4, slice for slice).
  - **BREAK:** the effects that hide or move hits (stretch, repeats, tunnel,
    rhythmic edits, reverse, retriggers, tape stop) are 3 times less likely to
    start on a group's first slice, and end before one every other time.
    Tone and pitch effects are as before. In the model, 7/8 as 2+2+3 has an
    edit on 8 % of those slices instead of 18-24 %, and on 14 % of all slices
    instead of 17 %.
  - **AMEN:** group starts change last, as beats do, and when shuffled they
    play another group's start; other shuffles stay inside a group or go to
    the same place in another. No kicks or snares are placed by the groups
    (0.20.0 did that and was too repetitive).
- The MIDI jack is read more often in the main loop: a burst at a phrase
  start (clock, four CCs, drums) could fill its 8-byte buffer, which reads as
  line noise and drops 300 ms of clocks. Found in the code, not reported.
- RAM: 0.6 KB less heap, about 12 KB left with a full card. Model
  `dev/fork-sim/witchlets.py`; host test `test/meter`. Not yet heard on the module.

## 0.28.1

- **Fix: false triggers during effects** (owner, 24 December 2026: "a lot
  of false positive kick triggers, where there's something output but the
  kick itself isn't being heard"). 0.28.0 triggered on every hit of the
  slice being played, also when an effect covered it. The trigger output
  now follows what is left to hear (`lib/trig_out.h`):
  - **Beat repeat and triplet repeat** (BREAK 7 and 5): the slices running
    on under the loop no longer trigger; a kick inside the loop triggers
    each time it comes round.
  - **Quiet retriggers and fades:** a hit more than 10 dB down, in a block
    that fades out, or in a tape stop below half speed does not trigger.
  - **Rhythmic edits** (BREAK 9): the hit an edit jumps to triggers on
    time, and the end of the slice in front of it does not.
  - **Extreme retriggers:** hits closer than 30 ms, which sound as a buzz,
    share a trigger: at most about 33 a second.
  - Snare and other triggers work the same way. Random mode is unchanged.
- RAM: 1.6 KB less heap (1.5 KB of RAM code, 80 B of state), about 13 KB
  left with a full card.
- Scenario BS-24, host test `test/trigger_out/test_effects.c`: the
  firmware's repeats and trigger code against the finished audio. 0.28.0
  fails 24 of 40 runs, this version none. Not yet heard on the module.

## 0.28.0

- **Slice mute over MIDI: CC 102** (channel 1, jack or USB; owner's request
  of 22 December 2026: "mute slices, not pause ... the loop needs to
  continue in sync"). 64-127 mutes the slices, 0-63 brings them back. Only
  the finished output is muted (`lib/slice_mute.h`): the clock, the steps,
  the Amen loop and the BREAK effects run on underneath, so the loop comes
  back where it would have been, and the volume is not touched. Clock out
  keeps running; trig out is quiet with the slices.
  - A change starts on the loop's next step, so whole slices are muted and
    the first one back has its attack. Send the CC up to a step early for an
    exact edge. One that comes within 30 ms after a step (a sequencer that
    sends its CC on the step, behind the clock) acts at once, and that
    slice's first moments are heard (mute) or missing (unmute).
  - While stopped it acts at once. A MIDI start keeps the mute; starting
    from the panel (TAP, or TAP + MULT) clears it, and so does power-on.
- RAM: 0.6 KB more RAM code, 16 B of state. Host test `test/slice_mute`: muted
  slices are silent, the rest matches the unmuted loop sample for sample,
  and the mute is wired to the output and trig out only.
- **Fix: trig out missed hits** (owner, 22 December 2026: "some kicks
  don't seem to be passed through"). A hit in the first 10 ms of a slice
  sent no trigger when playback jumped to that slice, which AMEN and the
  retriggers do all the time; and a hit could trigger although a jump then
  skipped it. The detector now follows the audio blocks that are really
  rendered (`lib/trig_out.h`), instead of comparing the play position 10 ms
  ahead between timer ticks. In the host test every kick played triggers
  once, through random slice jumps and 1/16 and 1/32 retriggers, with no
  strays.
  - Two hits less than 50 ms apart are two pulses: the output drops for one
    timer tick (1.8 ms at 170 BPM) before the second. Before, the first
    pulse just got longer. The pulse is still 50 ms, with no cooldown.
  - Markers in 2x oversampled files are read at the right place.
  - Still no kick, snare or other triggers in reverse or a time stretch;
    random mode is unchanged.
  - Scenario BS-23, host test `test/trigger_out`. The loop-start fallback
    (`lib/ectocore_loopstart_trig.h`) is no longer needed and is gone.

## 0.27.0

- **Gap-free CC 89/90 changes to another bank** (owner's request after
  0.25.1: bank changes by CC felt "a little jarring"; owner's choice of
  21 December 2026, "Gap-free bank changes"). Until now a CC change to
  another bank faded the whole output, effects included, on beat 1, went
  silent for about 0.1 s while the new bank's slice data loaded, and came
  back up to a step off the grid: beat 1's hit was lost
  (`dev/fork-sim/bankchange.py`). Now, when the CC arrives, the new
  sample's slice data is read in the audio core's spare time; on beat 1
  the new sample takes over like a sample change on a step (the old one
  fades over 1.5 ms, effects keep running, the downbeat on time), and the
  rest of the bank loads in the background just after. Other samples of
  that bank, and further bank changes, wait those 0.1–0.2 s (a request is
  kept, not dropped). Same machinery as the gap-free set changes of 0.23.0
  (`lib/fork_set_swap.h`, `FSJ_KIND_BANK`; `lib/bank_metadata.c`
  `metadata_next_start_sample`, `_publish_sample`, `metadata_commit_sample`).
  With sets on the card it works within the playing set (CC 89).
- The CC has to arrive about 20 ms before the bar line; a later one waits
  for the next beat 1 (as for sets). A sample whose data cannot be read,
  and a CC sent while the module is stopped, take the old path. Changes
  within the playing bank, and the knobs, are as before.
- RAM: 304 B more RAM code (timer, main loop, audio callback), 28 B of
  state; while a change is pending, one sample's slice data (under 2.5 KB)
  on the heap. Host test `test/set_index/test_bank.c`.

## 0.26.0

- **One-shots in the slice tunnel** (BREAK effect 8; owner decision of 21
  December 2026, "Slice tunnel plays one-shots"). When the bank holds
  samples marked one-shot in the sample manager, the tunnel plays the
  start of one of them, at random, in place of one slice of the loop, or
  two slices about one time in five (as often as the beat repeat plays
  two; a two-slice window that would run over beat 1 is cut to one slice,
  7 times in 8). The loop then comes back on the slice it would be
  playing. A bank without one-shots tunnels as before.
  - The one-shot plays from its start, unbroken, at the speed its tempo
    match setting in the sample manager gives it. One shorter than
    the window ends in silence rather than looping. In reverse it plays
    backwards from the end of its first slice.
  - The timer keeps the loop's grid meanwhile: the one-shot's own slices,
    speed and length play no part in the timing, on the internal and the
    external clock.
  - A one-shot that is itself the playing sample is never picked.
  - Model `dev/fork-sim/tunnel.py`; host test `test/slice_tunnel/`.

## 0.25.3

Fixes the 0.25.2 boot failure (21 December 2026: ring stuck on red, no
samples, no USB device on the owner's module).

- **Fix: 0.25.2 crashed at boot** (S3 undone). Skipping upstream's
  GPIO 23 WS2812 block in `main()` left the global `ws2812` NULL, but
  `set_cv_start_stop()` and `break_set()` draw the start/stop and BREAK
  wheels through that global (on the same PIO state machine as the ring,
  which `input_handling` re-points to GPIO 7). The first knob read then
  wrote through a NULL pointer. The block is back on the Ectocore, exactly
  as in 0.25.1. Everything else from 0.25.2 stays.

## 0.25.2

Stability and memory release from the 19 December 2026 audit
(`docs/fork/OPTIMISATIONS.md`; owner's choice: stability plus heap and CPU
wins). Nothing should sound different.

- **Fix: the flash save on a stop no longer runs while the audio core
  plays** (S1). A stop from the module saved the bank and sample from the
  timer interrupt, erasing flash while core 1 could be running code from
  flash (the OTT, the beat repeat, FatFs): a possible freeze at a stop. The
  timer now only asks; the main loop writes the save with the audio core
  held at the start of its next block (the sample-set swap's park, now
  `fork_core1_hold` in `lib/fork_set_swap.h`), and only while still
  stopped. A save asked for and overtaken by a restart waits for the next
  stop. A MIDI stop still does not save. Host test in
  `test/set_index/test_swap.c`.
- **Core 0 stack 4 KB** (S2, was the 2 KB default): its worst paths (save
  files, settings) reach about 3.3 KB plus interrupts and were running into
  unused scratch RAM. `PICO_STACK_SIZE=0x1000`; no RAM cost.
- **No stray LED driver on the audio data line at power-on** (S3): an
  upstream block in `main()` made a WS2812 driver on GPIO 23, the I2S data
  pin on this board, and sent it a frame. Skipped on the Ectocore; may
  remove a click at power-on.
- **10.75 KB more heap** (R1): the 48 save-file sequencers the Ectocore can
  neither record nor play are one shared empty record (`lib/savefile.h`).
  Save files keep their layout (48 empty records written, the file's
  records skipped on load).
- **Hot audio code in RAM** (C1): `Ott_process`, `BeatRepeat_process`,
  `BeatRepeat_peek` and the saturation curve `transfer_doublesine` run from
  RAM on the Ectocore (`lib/fork_ram.h`, `FORK_RAM`), so the audio core no
  longer waits on flash for them every block. About 2.3 KB of RAM.
- RAM, net: about 8.5 KB more free heap than 0.25.1 (heap 161.5 KB, about
  22 KB free in steady state with a 256-sample card, estimate); the boot
  print should read about 79 % (was 84.7 %). R5 from the audit is not
  needed: FatFs already uses a fixed name buffer, not the heap.

## 0.25.1

- **Fix: 0.25.0 played nothing with the ReeseGen v2.14 card** (owner report,
  19 December 2026; 0.24.0 plays the same card). Every `.info` file was read,
  but bank 1's details were never loaded, so the first sample could not open
  ("The physical drive cannot work" in the `_cpu` log). Startup holds memory
  back for the rest of initialisation while it reserves the metadata arena,
  and upstream holds 16 KB. With 256 samples and 32-slice banks keeping up to
  31 markers a lane, the arena grew to about 6.8 KB (about 0.5 KB more than
  0.24.0) and the two no longer fitted the free heap (about 25 KB, most likely not in one
  piece). The fork never builds the reverb, so the rest of startup needs only
  the seek-map state (about 3.7 KB), the filters and the controls: the hold is
  now 8 KB on the Ectocore (`lib/sdcard_startup.h`). Zeptocore builds keep
  16 KB. When the arena still does not fit, startup now says so on serial with
  the free heap.

## 0.25.0

- **Up to 31 transient markers a lane** (owner request, 19 December 2026,
  for the ReeseGen v2.14 banks: fast slice effects missed hits because the
  firmware only knew 16 kicks and 16 snares in an 8-bar loop). The `.info`
  kick, snare and other lanes are now read up to 31 entries each (was 16;
  31 is the most the 5-bit kick and snare counts in `SampleInfo` hold), so
  `slice_is_tight` (extreme retrigger bursts) and the transient trigger
  outputs see every marked hit. `SAMPLEINFO_TRANSIENTS_MAX` in
  `lib/sampleinfo.h` (31 in the fork, 16 upstream, so Zeptocore builds are
  unchanged). Files with 16 or fewer markers behave exactly as before; a
  lane with more than 31 keeps its first 31.
  - The sample-set index (`index.bin`) records the counts, so its magic is
    now `ESI2`: an `ESI1` index from 0.24.0 is rebuilt at power-on like a
    damaged one (about 1.5 s per 128 samples, once).
  - The host engine's card reader (`lib/core_engine/card_format.c`, VCV
    Rack) accepts up to 31 a lane.
  - RAM: up to 90 bytes more per sample in the metadata arena (about 1.4 KB
    for a bank of 16 loops with full lanes).
  - Host tests: `test/set_index` fixtures now carry 3, 31 and 40 kick
    markers and check what is kept.

## 0.24.0

- **Every set is indexed at power-on** (owner request, 18 December 2026:
  "can the firmware ready each set on startup so I don't have to do
  that?"). After the settings are read, the module looks through `sets/`
  and builds `index.bin` for any set that has none (or a damaged one), so
  a set's first CC 90 visit is gap-free too. A set that has its index
  costs one small read at power-on; building one reads all the set's
  `.info` files, about 1.5 s for 128 samples, so a card of new sets takes
  a while the first time. The two mode LEDs flash in turn while it works.
  - The index is checked against the samples (its listing fingerprint)
    when the set is read, as before: a set changed on a PC since its index
    was written still takes the 0.22.0 path on its next visit, once.
  - New `metadata_index_build_missing()` in `lib/bank_metadata.c` and
    `fork_sets_prepare()` in `lib/fork_sets.h`; host tests in
    `test/set_index/`. The `_cpu` report has a `[sd] sets at power-on`
    line.

## 0.23.0

- **Sample set changes without a gap** (`docs/fork/SETS.md` step 2, owner
  request of 18 December 2026: "the short gap will be a problem during live
  play. Is there any way the first sample can be pre-loaded in memory?").
  - After CC 90, while the current set keeps playing, the audio core reads
    the new set in the time each block leaves over (one file operation at
    a time, only while the block has used under half its time): the bank
    listing, the set's `index.bin` into a second catalogue, and the details
    of its first sample (bank 1 sample 1). The new set's folder is made
    current around each read by swapping FatFs's current-directory fields,
    so the playing set is not disturbed.
  - On beat 1 the new set swaps in at the start of the next audio block,
    with no fade: the audio core waits a few microseconds while the main
    loop swaps the catalogues and the folder. The old sample fades out
    over 1.5 ms and the new one starts on its first slice, as on a sample
    change on a step. The main loop waits for beat 1 from the step before
    it (still reading MIDI), so the swap lands on the block that plays
    beat 1; if it is late, the old sample's slice carries on for that block
    instead of playing its beat 1 (no flam).
  - The rest of bank 1 then loads in the background. Other samples or banks
    asked for in that time play once it is in.
  - The new set's seek maps are prepared at the next bank change or when
    the transport stops.
  - **A set needs its `index.bin` for this**, so its first visit still
    takes the 0.22.0 path (short gap; index and seek maps written). A CC
    that comes too close to beat 1 waits for the next one; if the set is
    still not read by the second beat 1, or has no valid index, the change
    takes the 0.22.0 path. A CC 90 while stopped takes it too (no gap to
    hear then).
  - New `lib/fork_set_swap.h`; `lib/bank_metadata.c` gains the background
    reader (`metadata_next_*`) and a background bank load
    (`metadata_bg_*`). The main loop's MIDI polling moved into
    `ectocore_midi_poll()` (no change in behaviour).
  - RAM: the second catalogue (7.2 KB for 128 samples) while a change is
    pending; the first sample's details (under 2.5 KB) stay with the
    catalogue.
  - The `_cpu` build adds a fourth `[sd]` line (swaps, late swaps, slow
    path changes, reading, swap and bank load times); that build has no
    MIDI, so set changes are tested with the default build.
  - Host tests: `test/set_index/test_next.c` and `test_swap.c` (two
    threads standing in for the two cores).

## 0.22.0

Owner, 18 December 2026: "It works well", apart from the short gap on a
set change (0.23.0 removes it).

- **Sample sets, step 1** (`docs/fork/SETS.md`, owner request): up to 128
  sets of banks on one card. Card layout: `sets/001/` … `sets/128/`, each
  like the card root today (`bank1/` … `bank8/`, up to `bank16/`). A card
  without `sets/001` works exactly as before.
  - The module plays one set at a time by making its folder the current
    directory (`f_chdir`), so samples, `.info` files, seek maps
    (`.core_seek`) and savefiles are per set, with no path changes
    elsewhere. Settings files are read from the root first. A remount goes
    back into the playing set. It starts in set 1 at power-on.
  - **CC 90 picks the set** (0–127 = set 1–128) when `sets/` is on the
    card; CC 89 picks bank 1–8 and sample in it. The change waits for the
    next beat 1 (at once while stopped). The bank transition fades out,
    enters the set, reads its catalogue, loads its first bank, prepares its
    seek maps and starts bank 1 sample 1 from the top (owner decision). A
    missing or empty set folder is ignored and the playing set carries on.
  - **`index.bin` per set** (`lib/bank_metadata.c`): 16-byte header and a
    32-byte record per sample (4 KB for 128 samples). Trusted while a
    fingerprint of the bank folders' listings (names, sizes, dates, times)
    is unchanged; otherwise the `.info` files are scanned as before and the
    index is rewritten. A damaged or half-written index is never trusted.
    Host test `test/set_index` (build, read, a replaced, added and removed
    sample, damage, a failed write, index off).
  - Power-on with `sets/` reads set 1's index instead of every `.info`
    file once it exists (1.44 s before on the owner's card).
  - The `_cpu` build adds a third `[sd]` line: sets on or off, the set,
    index listing, read and scan times, set changes and their time, and
    the seek maps' preparation time.
  - New `lib/fork_sets.h`. RAM: none beyond the catalogue.

## 0.21.1

- **Sample sets, step 0: measurements** (`docs/fork/SETS.md`). The `_cpu`
  debug build (CI input `cpu_report`) now also prints two `[sd]` lines
  every 2 s over USB serial: the power-on scan time for all `.info`
  files, the time for one open and a 4 KB read (what one set's index file
  would cost), the last and longest bank change, the detail arena in use
  and its size, and free heap now and at its lowest. The default build is
  unchanged.

## 0.21.0

Tested on the module and passed (owner, 16 December 2026), with the
0.20.1 boot display. Half time against the MIDI clock (0.18.0) passed the
same day.

- **AMEN: every bar starts on a kick in odd time signatures** (owner's
  choice, 16 December 2026, of three proposals). AMEN is otherwise exactly
  as in 0.17.0. When the bar is not 4/4 (CC 85/87), a beat is whole slices
  and AMEN is off its original loop (anywhere right of fully left, where
  the loop is whole bars), the first step of each bar plays the slice
  AMEN picked if it is a kick, else the kick slice nearest it (looking
  back first). In the model about half of the bar starts move, on the
  Amen-like test break in 5/4. The LED preview shows a moved bar start
  red, like an added kick. 4/4, fully left and samples without kick tags
  are unchanged. Model `dev/fork-sim/amen7.py`; the C matches it on 943,800
  cases. No new RAM.
- `dev/fork-sim/amen6.py`: the splice proposal that was not chosen, kept
  as a record.

## 0.20.1

Owner listened to 0.20.0 (16 December 2026): none of its changes worked
well. This version takes them back and slows the boot display.

- **The SAMPLE knob switches at once again**, as up to 0.19.1. Waiting for
  beat 1 made it feel slow, and you could no longer hear each sample while
  turning before letting go. A knob change now also drops a CC 89/90
  change still waiting for beat 1. CC 89/90 keep switching on beat 1.
- **The AMEN odd-meter rebuild is withdrawn.** The loops in groups of 2
  and 3 sounded too repetitive. AMEN is back to the 0.17.0 behaviour in
  every meter (whole-bar loops, meter-aware shuffles). `amen5.py` stays
  in `dev/fork-sim/` as a record. The 8/8 meter fix from 0.20.0 stays.
- **Boot version display slower:** each number holds 2 s with a 0.7 s dark
  gap (was 1.1 s and 0.25 s), and the whole version plays twice. A knob
  display in the first second (knobs settling at boot) only pauses it. 0.20.1
  shows yellow, yellow (MINOR 20), then one blue (PATCH 1), twice, in about
  11 s.

## 0.20.0

- **Knob sample and bank changes land on beat 1** (owner request). Turning
  SAMPLE, BANK + SAMPLE or a BANK change no longer cuts the playing sample
  off: the change waits for the next beat 1 of the bar and goes through the
  CC 89/90 path from 0.19.0 (`ecto_select_pending`, renamed from
  `ecto_midi_select`). A sample in the same bank starts exactly on beat 1;
  another bank fades out there and plays once it has loaded. Turning back
  to the playing sample before beat 1 cancels the change. While stopped,
  and for the SAMPLE CV input, it still switches at once.
- **AMEN grooves for odd time signatures** (owner request). When the bar
  is not 4/4 (CC 85/87), a beat is whole slices and the sample has kick
  and snare tags, the Amen knob from about 10 o'clock rebuilds each bar
  from the sample's own slices:
  - the beats are split into groups of 2 and 3 (5 = 2+3 or 3+2, 7 =
    2+2+3 ...). Near 10 o'clock every bar uses the same split; further
    right bars take their own, one by one;
  - every group starts on a hit, kick then snare in turn, so beat 1 is
    always a kick. Near 10 o'clock it is the sample's kick or snare nearest
    that spot; further right, any of them;
  - the steps between are fills: near 10 o'clock the original slice (or
    the nearest untagged one, so hits fall only on group starts); further
    right, more and more steps get a random untagged slice (hats, ghosts);
  - at 10 o'clock the loop repeats exactly. Further right, up to 2 fills per
    bar get a new slice each pass (fully right), even with the attenuverter
    at 12 o'clock; the attenuverter adds more on top. In odd meters a
    mutation changes a fill.
  - The LED preview: red hits, orange new fills, dim original fills.
  - 4/4, untagged samples and the knob left of 10 o'clock are unchanged.
    Model `dev/fork-sim/amen5.py`; the C matches it on 1,061,775 cases
    (slices and roles, 11 meters, 9 levels, 4 tag sets). RAM: +320 bytes.
- Fix: the Amen meter now notices a change of beat unit alone (4/4 to 8/8
  have the same bar length, so the beat count stayed stale).

## 0.19.1

- **A boot version display you can read.** The old display lit up to 16
  touching LEDs (green MINOR from one end, blue PATCH from the other), hard
  to count on the owner's module, where the ring is partly hidden. Now
  MAJOR, MINOR and PATCH play in turn, about a second each with a short
  dark gap, in red, green and blue (a 0 is skipped). Each number is counted
  in beads on every other LED: yellow = 10, white = 5, and each LED in the
  number's colour = 1 (up to 39). 0.19.1 shows yellow, white, four green,
  then one blue. `fork_version_hold()` in `lib/ectocore.h` draws each
  phase; checked on the host for 0.19.0, 0.19.1, 1.0.3 and 0.39.23.
- Owner decisions for the planned sample sets (`docs/fork/SETS.md`): a set
  change goes to bank 1 sample 1; no ring display for the set.

## 0.19.0

- **Bank and sample over MIDI, in one message.** CC 89 (channel 1, jack
  or USB): value = bank × 16 + sample, banks 1–8 (0 = bank 1 sample 1,
  127 = bank 8 sample 16). CC 90: the same for banks 9–16. A CC value is 7
  bits (0–127), which is why one CC reaches 8 banks of 16; the firmware
  itself has 16.
  - The switch waits for the next beat 1 of the CC 85/87 bar
    (`break_bar_line()` in `lib/break_bar.h`), then the timer asks for it
    with the slice that starts the bar (`main.c`). A sample in the same bank
    switches in that block on a slice start (the 0.8.1 path the slice
    tunnel uses), so it starts on beat 1. Another bank fades out there and
    plays once its data has loaded.
  - While stopped it switches at once. A bank or sample that is not on the
    card is ignored. A later CC before beat 1 replaces an earlier one.
- CC 21 (upstream's sample across all banks) does nothing on the Ectocore:
  its sample list is built for the zeptocore only. The manual said
  otherwise; corrected.
- Owner confirmed 0.18.1 fixed the MIDI-at-power-on, cable-out and
  plug-noise issues (15 December 2026).

## 0.18.1

Fixes for the MIDI input jack, from the owner's test of 0.18.0:

- **Silent with MIDI connected at power-on.** With "Clock stop" on (the
  sample manager's default), the module mutes when the clock stops: when
  no pulse has come for `clock_in_diff_2x`. Only the analog clock set that
  wait. Under MIDI clock it stayed 0 from power-on, so the audio muted
  after every pulse while the LEDs kept time. (It worked when the analog
  clock had set the wait earlier.) Each MIDI step now sets it, as the
  analog clock does: three steps plus 50 ms, as bytes are read in the main
  loop and can arrive late. A half or double time switch scales it.
- **Cable out:** the MIDI clock now counts as stopped about three steps
  after its last pulse. With Clock stop on, the module mutes as with the
  analog clock, and one tap of TAP returns to the internal clock; with it
  off, the module plays on at the last tempo. Before, the loop kept
  stepping on a clock that had gone, which is likely the choppy slices.
- **Half contact while plugging or unplugging:** the line chatters, and
  some of the noise frames as MIDI bytes: a flood of clocks raced through
  the slices, and stray CCs could change settings. The UART flags each
  byte with a bad stop bit; on one, the parser now drops every byte for
  300 ms and forgets any half-received message (`lib/onewiremidi2.h`).
- Host checks: the MIDI clock path still matches `dev/fork-sim/midiclock.py`
  clock for clock (192 cases); a 170 BPM clock read up to 20 ms late never
  trips the clock stop at any rate; the DIN parser drops noise for 300 ms
  and then reads clocks, CCs and running status again.

## 0.18.0

- **Half and double time against the MIDI clock.** The loop used to play
  one step every 12 MIDI clocks (a 1/8 note), fixed. Now:
  - an empty file named `midi_clock-half` or `midi_clock-double` in the SD
    card's root or `settings/` folder sets the default at power-on
    (`midi_clock-normal`, or no file, is as before);
  - **MODE + MULT** halves the current rate and switches back
    (normal to half, double to normal, half to quarter). The ring flashes
    blue for half time and green for back. MODE + MULT did nothing in this
    build before (it plays a voice clip upstream, and voice clips are off).
  - A change waits for the sequencer's next bar line (the CC 85/87 bar)
    where the new step grid lines up: every bar in 4/4 and 5/4, every 2
    bars from 7/8 into half time. There the loop and the bar restart on
    their first slice, and the tempo changes at once.
  - The loop's bars play at its own rate: in half time one loop bar spans
    two sequencer bars. Clean downbeats, Amen loops and the 4-bar realign
    all count loop bars.
- MIDI clock only. The analog clock input stays 2 PPQN; the internal clock
  is unchanged.
- Code: `lib/midicallback.h` (`midi_div_now`, `midi_bar_clock`),
  `lib/globals.h` (`ecto_midi_clock_div`, `ecto_midi_half`),
  `lib/sdcard_startup.h`, `lib/ectocore.h`. Model:
  `dev/fork-sim/midiclock.py` (every meter and rate: the realign stays on a
  step and a bar line; a switch lands on a bar line and restarts the loop).
  The C port matches the model clock for clock in 192 cases.

## 0.17.1

**Release `fx-v0.17.1`**: tested on the module and approved, 12 December
2026. Everything since `fx-v0.13.3`:

- **Clean downbeats** (0.14.0): BREAK effects rarely start on the bar's
  first slice and mostly end at the barline.
- **MIDI** (0.15.0, 0.15.1): MIDI clock, start/stop and CCs over the MIDI
  jack (and USB). Fixes for the start/stop crashes and hangs: no flash
  write on a MIDI stop, no USB writes from interrupts, start/stop/clock
  kept apart from the clock interrupt. CC 0 (Bank Select) no longer reboots
  into the loader.
- **Time signatures** (0.16.0, 0.17.0): CC 85 beats per bar and CC 87 the
  beat's note value (7/8 = 7 and 8); CC 86 bars per protected downbeat.
  Under MIDI clock the loop realigns every 4 bars. Amen loops are whole
  bars, and the Amen knob's thresholds and shuffles read the meter.
- **Amen over MIDI**: CC 18 drives the Amen knob, CC 24 its attenuverter.
- **MODE effects before the limiter** (this version, below).

Flash: hold BOOTSEL, copy the .uf2 to RPI-RP2. At boot the ring shows 16
green (the count stops at 16), the last one cyan (PATCH 1).

### 0.17.1 changes

- **The MODE layer's digital effects run before the limiter.** Wavefold,
  smear, 8-bit, jitter, tremble and the sub boost (MODE held) ran after the
  output limiter (upstream), so they could clip the output and bypassed its
  loudness control. They now run on the mix bus before the OTT and the
  limiter (`lib/audio_callback.h`). The bus runs 6 dB low there
  (`OUTPUT_LIMITER_HEADROOM_SHIFT`), so the wavefold's fold point and the
  8-bit grid are scaled to match: each sounds as before against the output
  level, without the clipping.
- Not changed: the planned TAP + BREAK-attenuverter stutter may land on
  downbeats (owner's decision); the clean downbeats only govern the BREAK
  knob's own effects.

## 0.17.0

Time signatures. The fork has one bar, set over MIDI, and everything that
works in bars follows it.

- **CC 87: the beat's note value** (2, 4, 8 or 16; 4 by default), next to
  CC 85's beats per bar. 7/8 is CC 85 = 7, CC 87 = 8. `break_bar_ticks()`
  in `lib/break_bar.h` is the one definition of the bar's length, read by
  the clean downbeats, the Amen loop and the MIDI clock realign.
- **Amen loops are whole bars.** With the Amen knob off its original loop
  (about 6 % and up, as before), the loop is the most whole bars that fit
  in the sample, at least one bar: a 16-beat break plays 15 quarters in
  5/4 and 14 in 7/8 (16 in 4/4, as before). The timer counts steps in that
  length on the internal clock, the analog clock and MIDI clock, and the
  BREAK rejoins (retrigger bursts, rhythmic edits, time stretch) land in it.
- **The Amen knob reads the meter.** Change thresholds come from a step's
  place in its bar (the bar's downbeat and beats change last), and the
  "same spot" shuffle moves (the other half of the beat, one beat away,
  half a bar away) stay inside the bar, with a beat being the bar's beat
  unit (an 1/8 in 7/8). In 4/4 with 1/16 slices every move and threshold
  class is as before. Model: `dev/fork-sim/amen4.py`; the C matches it on
  52,640 cases.
- **The MIDI realign** is 4 bars of the CC 85/87 bar (14 quarters in 7/8),
  always on a clock pulse.
- Downbeat protection (BREAK) and its barline cuts use the same bar, so in
  7/8 they honour the first 1/8 of every bar.

## 0.16.0

- **CC 85 sets the loop's phrase under MIDI clock.** The loop realigns to
  its first slice every 4 bars of CC 85 beats (`MIDI_PHRASE_BARS` in
  `lib/midicallback.h`) instead of upstream's fixed 16 beats: 4/4 is
  unchanged (16 beats), 5/4 realigns every 20 beats, 3/4 every 12. The
  realign follows a new CC 85 value from the next phrase. The analog clock
  input is unchanged.

## 0.15.1

MIDI stability. 0.15.0 could hang or crash the module when a sequencer
started and stopped, and CC 85 seemed to do nothing.

- **MIDI clock, start and stop out no longer touch USB from an interrupt.**
  The timer and the clock input sent them straight into TinyUSB, which may
  only be entered from the main loop (upstream only guards this in its
  visualizer build). A write from the interrupt could deadlock or corrupt
  the USB stack while the main loop was reading incoming MIDI. They now go
  through a 32-byte queue that the main loop sends (`midi_rt_flush` in
  `lib/midi_comm.h`).
- **A MIDI stop no longer writes flash.** Every stop saved the bank and
  sample by erasing a flash sector from the timer interrupt while core 1
  kept rendering audio from flash, which can crash the module. A MIDI stop
  now skips the save (the TAP+MULT stop still saves, as before).
- **CC 0 on channel 1 (Bank Select) no longer reboots into the firmware
  loader.** Upstream uses it as the web tool's bootloader command, but DAWs
  and sequencers send it on their own, often at start. Flash by holding
  BOOTSEL.
- **MIDI start, stop and clock run with interrupts held off** for their few
  microseconds, so they cannot interleave with the clock input interrupt or
  the timer (both restart and step the same timer).
- **CCs on the MIDI input jack work.** The serial parser never passed CCs
  on (only notes), so CC 85, 86, 18 and 24 only worked over USB. It now
  passes channel-1 CCs, as USB does. Running status no longer times out
  after 1 ms of loop time, which dropped a CC sent once a bar between clock
  bytes, and the whole 8-byte input FIFO is read each loop pass.
- **Bars under MIDI clock count from the MIDI start**
  (`clock_in_bar_pulses`), not from upstream's 16-beat pulse reset, so
  CC 85 = 3 or 5 keeps its bars. The loop itself still realigns every 16
  beats, as upstream.
- CC 85 sets beats per bar for the clean downbeats only (where BREAK
  effects hold off); it does not change the loop's length.

## 0.15.0

- **MIDI is on in the v0.3 BETA build.** USB MIDI (the web tool, MIDI
  clock, notes and CCs, as upstream) and the MIDI input on `GPIO_MIDI_IN`.
  USB serial and USB MIDI cannot share the port in this build, so the
  default build prints over UART only; the `_cpu` and `_clk` debug builds
  keep USB serial and leave MIDI out (`FORK_DEBUG_SERIAL` in CI).
- **New CCs for clean downbeats** (`lib/break_bar.h`), any channel; the
  value is the number itself:
  - **CC 85:** beats per bar, 1-16 (4 = 4/4, 3 = 3/4);
  - **CC 86:** bars per protected downbeat, 1-16 (1 = every bar, 4 = every
    4-bar phrase).
- **Amen CCs drive the fork's Amen controls.** CC 18 (upstream's random
  sequencer) now moves the Amen knob's Turing loop level, and CC 24
  (upstream's random jump) the attenuverter's mutation rate (64 = locked).
  Upstream's random sequences and random jumps would undo the fork's Amen
  design.
- Not changed: under MIDI clock, upstream resets the pulse count every 16
  beats, so bars stay aligned in 4/4 and 2/4 but drift in 3/4 until the next
  reset. Under the analog clock input the bars run from the clock start.

## 0.14.0

- **Clean downbeats.** BREAK effects now keep off the first slice of the
  bar most of the time (`lib/break_bar.h`):
  - an effect is 8 times less likely to start when its first slice is a
    downbeat (`BREAK_BAR_START_DIVIDE`);
  - an effect that would run over a barline ends at it, except one time in
    8 (`BREAK_BAR_CROSS_ONE_IN`). This covers every effect: the tone
    effects, pitch, reverse, tape stop, beat repeat and retriggers through
    their run length, and the time stretch, extreme bursts, triplet repeat
    and rhythmic edits through their own lengths (a rhythmic edit drops the
    moves after the barline and rejoins the pattern there).
- The bar is 4/4 by default. Beats per bar (`break_bar_beats`, 1-16) and
  how many bars between protected downbeats (`break_bar_phrase`, 1 = every
  bar, 4 = every 4-bar phrase) are runtime settings, ready for a MIDI CC
  later. On the external clock the bars count from when the clock starts,
  in pulses, so TAP+MODE's reset to beat 1 also moves them; on the internal
  clock they count from playback start.
- How often effects fire elsewhere is unchanged, so slightly fewer
  effect-slices play overall (effects are cut at barlines).
- Model: `dev/fork-sim/downbeat.py`. Downbeats with no effect go from about
  23 % to 84 % in a busy setting; effects per downbeat slice drop from 1.2
  to 0.17.

## 0.13.3

- **Loops stay on the external clock's grid.** On samples whose slices
  last two clock pulses (`splice_trigger` 192, a quarter note per slice,
  as many stock loops are), each slice was replaced by the next one on its
  second pulse, so the whole loop ran a pulse (half a slice) early and
  seemed to start on slice 2. Found with the `_clk` serial trace on the
  module: pulse 1 published slice 1, pulse 3 slice 2, and so on. The cause
  is upstream's rounding of pulses × 96 / `splice_trigger` to the nearest
  slice (halves round up). The fork now takes the slice the pulse falls in,
  with a tolerance just under half a pulse for a `splice_trigger` a few
  ticks long. Samples with one pulse per slice (`splice_trigger` 96) were
  already right and are unchanged.
- Model: `dev/fork-sim/clockslice.py` (upstream against fork mapping for
  48 to 384 ticks per slice).

## 0.13.2

- **0.13.1's clock-start change is withdrawn.** It made the first pulse
  that could play after a clock start play slice 0. If loading missed the
  start pulse, pulse 2 then played slice 0, and the whole loop ran one
  pulse late against the clock. The clock mapping is back to upstream's:
  pulse N plays slice N - 1 (slices of one pulse), counted from the clock
  start, so the loop stays on the clock's grid even when the first slice
  is missed. Behaviour is the same as 0.13.0. The boot offset is still
  being diagnosed.

## 0.13.1 (withdrawn in 0.13.2)

- **Loops start on their first slice at boot under an external clock.** On
  the module most loops started on their second slice after power-on with a
  running external clock (Amen fully left); the 8.1.0 base build did it
  with one sample. The clock's first edge resets the pulse count and asks
  for slice 0, but while the sample is still loading the timer skips its
  work, so that slice never plays and the pulses counted meanwhile shift the
  loop. Now the first pulse that can play after a clock start plays slice 0,
  and the count runs on from there (`clock_restart_unplayed`). A slower
  startup in the fork is the likely reason it hit more samples; this fix
  does not depend on startup time.
- Model: `dev/fork-sim/clockstart.py` (first slices with 0 to 3 pulses
  before the sample is ready).

## 0.13.0

- **Repeat-type BREAK edits are much shorter.** After days on the module
  with 0.12.0, the beat repeat, retriggers, extreme retrigger bursts and
  triplet repeat ran far too long at high BREAK settings. They now share
  one length rule (`break_repeat_slices` in `lib/break_intensity.h`): one
  slice about 80 % of the time at every knob position, two slices about
  20 %, and three only rarely (never at 10 o'clock, about 2 % fully right).
  The knob still makes them faster and smaller; it no longer makes them
  longer.
  - **Beat repeat (7):** fully right was 2–8 slices (mean 3.9), never one.
    Now mean 1.2 slices.
  - **Retriggers (13, 14):** fully right was 4–12 slices (mean 6.5). Now
    mean 1.2. At 10 o'clock the slower rolls keep an extra slice (mostly
    two slices, was 2–4); that extra slice is gone by 2 o'clock.
  - **Extreme bursts:** two slices 75 % of the time fully right before, now
    about 20 % at every position.
  - **Triplet repeat (5):** two-slice bursts 43–78 % before, now about
    20 %.
- How often the effects fire is unchanged, so the knob gives more, shorter
  edits per bar than before. The beat repeat's accelerating roll needs two
  slices, so it is heard less often.
- Model: `dev/fork-sim/replen.py` (0.12.0 against 0.13.0 lengths at 10, 12,
  2 o'clock and fully right).

## 0.12.0

- **The fork version shows on the LEDs at boot**, for 2.5 s once startup
  is done (turning a knob ends it early). MINOR lights that many ring LEDs
  green, clockwise from the first slice's LED. PATCH lights that many blue,
  counting back from the last LED. MAJOR lights the two mode LEDs red from
  1.0.0 on. So 0.12.0 is twelve green LEDs. The version is also printed
  over USB serial at boot. The sysex version is unchanged.
- **CPU headroom report** in a debug build (CI input `cpu_report`, artifact
  name ending `_cpu`). Every 2 s it prints over USB serial the callback
  load (mean and max share of a 10 ms block, and blocks over budget), the
  load while each BREAK effect runs against no BREAK effect, and each
  profiled stage (OTT, beat repeat, filter, resampling and more). The
  default build does not include it.
- **Releases:** a `fx-v*` tag (made by the owner after testing on
  hardware) now publishes a GitHub Release with the .uf2 and that
  version's changelog entry.
- `FORK_VERSION` is compiled in (`FORK_VERSION_MAJOR`, `_MINOR`, `_PATCH`,
  `_STR`); the build fails if it is not `MAJOR.MINOR.PATCH`.

## 0.11.1

- **The OTT is on in the default build.** The 0.11.0 listening build had no
  audible bugs on the module. The listening-build option in CI is gone.
- **Comb (BREAK effect 6) stays as it is** (the 0.9.0 variations), decided
  by ear on the module.

## 0.11.0

- **The OTT is rebuilt, and still off in the default build.** It stays
  compiled out until it passes a listening test on the module. A listening
  build with it on comes from the CI workflow's `ott` input (artifact name
  ending `_ott`).
- **New design: a two-band upward compressor.** It lifts the material
  between hits (tails, ghost notes, room) and never turns anything down,
  so every hit leaves at its dry level or louder. The BREAK knob sets the
  depth: off below 9 o'clock (20 %), the lift between hits about 1 dB at
  10 o'clock and 5 dB fully right (up to 18 dB in a gap). The whole output
  is 0.2 dB louder at 10 o'clock and about 2 dB louder fully right.
- **Removed everything that could chop:** the random settings rolled on the
  beat, downward compression, the transient shaper and guard, loudness
  compensation and drive. The gain now depends only on the music's level
  and the knob.
- **A mute no longer resets it.** The old OTT dropped to dry on every muted
  block (the gate, stops, CPU overruns) and faded back in over 20 ms. It
  now runs on the muted path too.
- **Much cheaper.** 32-bit arithmetic with four multiplies per frame and
  no library calls in the sample loop. The old one ran 64-bit multiplies
  across three bands, and a CPU overrun mutes the output and switches the
  effects off.
- Model: `dev/fork-sim/ott5.py`, on the break and on rendered retriggers,
  beat repeats, the gate, tape stops and rolls. No hit comes out under its
  dry level, onsets never burst (the gain settles about 1 ms before each
  hit), held bass ripples the gain by under 0.15 dB, and hiss is lifted
  only fully right after a second or more without hits.

## 0.10.0

- **New rhythmic BREAK edits replace the autopan (BREAK effect 9).** Each
  edit replays or moves whole 1/16 notes, so every hit plays from its start
  and nothing is gated:
  - **swing:** the off-1/16s come late, by 15–30 % of a 1/16 at
    10 o'clock and 25–45 % fully right. The push can hold, ramp in or out,
    fall on every other off-1/16, or vary at random;
  - **double:** a 1/16 played again on the next 1/16, in every pair, every
    other pair or at random. Further right a 1/32 pair follows;
  - **skip:** the pattern jumps a 1/16 ahead (the next hit early) or drags
    a 1/16 behind, until it rejoins;
  - **ghost:** a quiet echo (35–60 %) of the last snare on an off-1/16 or a
    1/32 later. Further right sometimes two;
  - **half time:** the pattern moves a 1/16 every 1/8 for a beat, or two
    beats further right;
  - **double speed:** a slice played twice at double speed, or four times
    further right;
  - **regroup:** the 1/16s regrouped in threes: 3+1, 3+3+2, or
    3+3+3+3+4 over a bar.

  At 10 o'clock about 90 % are swings, doubles, skips and ghosts over a
  beat or two. Fully right half time, double speed and regrouping make up
  nearly half, and edits run up to a bar, long ones rarer than short. Each starts on a
  slice boundary and rejoins the pattern where it would have been.
- **Jumps land on time without flams.** A slice jump takes effect at the
  next 10 ms audio block, so a jump inside a slice could let the start of
  the next hit through first. The edits publish each jump a block early
  and start that much before the target (a pre-roll). In the model no edit
  adds flams or cut attacks over plain playback; without the pre-roll,
  half time and regrouping flammed.
- Not with variable-length slices, reverse playback, time stretch, tape
  stop or a slice tunnel: the edit does not start, or stops and rejoins.
- Model: `dev/fork-sim/rhythm.py` (flams, cut attacks and rejoin for every
  edit, with 1/8 and 1/16 slices, in order and shuffled).

## 0.9.0

- **Every BREAK effect now has variations.** When an effect starts it
  picks how its main setting moves over its steps:
  - **hold:** one setting;
  - **up / down:** a ramp, one move per step;
  - **alternate:** extreme and mild on alternate steps (rhythmic);
  - **random steps:** a new setting on every step.

  At 10 o'clock 41 % of effects hold. Fully right only 12 % hold, and the
  alternating and random kinds make up half. The knob sets the range the
  setting moves in on every step, so turning it is heard at once.
- **Long effects are rarer than short ones.** Durations are skewed towards
  the minimum (for 2–8 slices: 38 % two, 7 % eight, mean 3.9 against 5).
- **Distortion and loss** are mixed with the dry break and levelled to its
  loudness:
  - 10 o'clock: a touch of drive at 25–63 % mix;
  - fully right: full fuzz. The harsh loss setting appears from noon, up
    to half the time fully right.

  Upstream's distortion and loss changed the level by −21 to +12 dB.
- **Bitcrush:**
  - 10 o'clock: 13–11-bit grit;
  - fully right: down to 4 bits and a sixth of the rate.

  It holds whole frames, so stereo channels no longer bleed into each
  other. Upstream copied the left channel into the right.
- **Filter:** sweeps instead of static settings:
  - the first sweep runs over one or two slices;
  - then on each step: ramps open or close; alternate and random steps
    give a rhythmic wah;
  - resonance rises with the knob (two new resonance settings);
  - it never opens past the filter knob, and highpass gets a mirrored
    sweep;
  - at the end it sweeps back over a slice.

  Upstream moved one note per block, too slow to sweep within a slice.
- **Pitch down and up** work at any tempo. Upstream did nothing outside
  120–180 BPM.
  - depth: 1–3 semitones at 10 o'clock, a fifth to an octave fully right;
  - variations: glide and hold, stairs, a dive that steps back, octave
    jumps on alternate steps, random intervals;
  - return: a snap back, more often further right, or a glide;
  - pitch up is a quarter as likely at 10 o'clock and 1.5 times as likely
    fully right as before.
- **Tape stop:**
  - full stop over 4–8 slices at 10 o'clock and 1–2 fully right, then a
    spin back up or a snap back;
  - new drag variation: slows on every other step and snaps back.
- **Time stretch:** 2–4x at 10 o'clock up to 8–16x fully right, where it
  was always 8x. A two-slice stretch can slow twice as much on its second
  slice.
- **Beat repeat:** a new accelerating roll halves the loop on each step,
  keeping the hit at its start.
- **Retriggers:** rolls can speed up or slow down a rate per step.
- **Comb:** the delays glide to a new pitch on each step. Spread and
  feedback grow with the knob.
- **Autopan:**
  - 10 o'clock: slow and shallow, 1 bar to 1/4-note cycles at 60 % depth;
  - fully right: fast and full, 1/4 to 1/16;
  - the cycle starts on the step, and its speed can ramp or jump.
- **Reverse** can flip on alternate steps.
- Model: `dev/fork-sim/tone.py` (loudness, distortion, crush error,
  duration skew, variation odds).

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
