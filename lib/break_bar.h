// Clean downbeats for the BREAK knob (Ectocore fork, 0.14.0). See
// docs/fork/DESIGN.md.
//
// BREAK effects keep off the first slice of the bar most of the time:
//
//   - an effect is BREAK_BAR_START_DIVIDE times less likely to start when
//     the first slice it plays on is a downbeat;
//   - an effect that would run over a barline ends at it, except one time
//     in BREAK_BAR_CROSS_ONE_IN (so the downbeat is not rigidly bare).
//
// The bar is break_bar_beats beats of 1/break_bar_unit notes (4/4 by
// default; 7/8 is 7 beats of 1/8 = 672 timer ticks; 192 ticks per quarter),
// in groups of two and three (below), and only the first bar of every
// break_bar_phrase bars is protected (1 by default: every bar). The timer notes
// where each published slice starts (break_bar_note): on the external clock
// in pulses since the clock started (96 ticks each, so TAP+MODE's reset to
// beat 1 also moves the bar), otherwise in timer ticks since playback
// restarted. A slice is a downbeat when it starts within a quarter of its
// length (at most half a pulse) of a barline.
//
// Steps are counted from the slice now playing: 0 is the current slice, 1
// the next. Effects that start at once begin on step 0; the triplet repeat,
// slice tunnel and rhythmic edits begin on step 1.
//
// The time signature as WITCHLETS sends it (0.29.0; before, CC 86 was the
// phrase and CC 87 the bottom number, so its 7/8 was read as 7/4 and its 4/4
// kept one downbeat in four clean):
//   CC 86  bottom number: 1, 2, 3, 4, 6 or 8 (16 by hand)
//   CC 87  grouping: bit k set = group k + 1 is a three, clear = a two
//   CC 85  top number, 1-16: the three apply together when it comes
// A group counts in eighths, or in the bottom number's own note in /3, /6
// (and /16). A sequencer that sends CC 85 alone gets WITCHLETS' own default
// grouping: twos with a three last, or threes in 6/8, 9/8, 12/8 and /6.
//
// Groups that hold a three (7/8 as 2+2+3, 4/4 as 3+3+2) are heard only if
// their first hits stay. In such a bar the start of every group is kept too,
// more loosely than beat 1: an effect that hides the hits is
// BREAK_GROUP_START_DIVIDE times less likely to start there, and one that
// would run into it ends there every other time. A bar in plain twos is as
// it was before 0.29.0.
//
// The phrase (0.30.0, a test: owner's pick of 30 December 2026). BREAK plays
// fills by it: in the last group of its last bar an effect is 3 times as
// likely to start (twice, fully right), and in its first bar half as likely.
// The phrase is the 4 bars WITCHLETS counts in CC 102; without CC 102, 4 bars
// from Start (or TAP + MODE). lib/midi_bar.h keeps the two in step.
//
// Bars that are not whole slices (7/8 with 1/4 slices): on a clock, each bar
// starts a new slice and the one before is cut short (break_bar_cut), so
// every downbeat has an attack. 4/4 is never cut.
//
// Models: dev/fork-sim/downbeat.py, witchlets.py and phrase.py. Host test:
// test/meter. RAM: about 50 B of state, no buffers.

#ifndef BREAK_BAR_LIB
#define BREAK_BAR_LIB 1
#ifdef INCLUDE_ECTOCORE

#include <stdbool.h>
#include <stdint.h>

#define BREAK_BAR_QUARTER 192
// a downbeat start is this many times less likely
#define BREAK_BAR_START_DIVIDE 8
// one effect in this many still runs over the barline
#define BREAK_BAR_CROSS_ONE_IN 8

// at the start of a group (not beat 1), an effect that hides hits is this
// many times less likely
#define BREAK_GROUP_START_DIVIDE 3
// more groups than this (only long bars set by hand) count as plain twos
#define BREAK_BAR_GROUPS 16

// top number, 1-16 (CC 85), bottom number, 1, 2, 3, 4, 6, 8 or 16 (CC 86),
// and bars per protected downbeat, 1-16 (1 = every bar, 4 = the start of
// every 4-bar phrase; CC 88, CC 86 before 0.29.0)
volatile uint8_t break_bar_beats = 4;
volatile uint8_t break_bar_unit = 4;
volatile uint8_t break_bar_phrase = 1;
// the groups: their number, where each starts in the bar (ticks), and
// whether one of them is a three. Written with interrupts held off.
volatile uint8_t break_bar_group_n = 4;
volatile uint16_t break_bar_group_at[BREAK_BAR_GROUPS] = {0, 192, 384, 576};
volatile uint16_t break_bar_group_unit = 96;  // what a group counts in, ticks
volatile bool break_bar_grouped = false;
volatile uint8_t break_bar_gen = 0;  // counts changes, for amen_turing.h

// The one definition of the bar's length, in timer ticks (192 per quarter
// note): every bar-aware part of the fork (clean downbeats, the Amen loop,
// the MIDI clock's bar) reads it. Always whole ticks (768 / 16 = 48).
static inline int32_t break_bar_ticks(void) {
  return (int32_t)(4 * BREAK_BAR_QUARTER / break_bar_unit) * break_bar_beats;
}

static inline bool break_bar_unit_valid(uint8_t unit) {
  return unit == 1 || unit == 2 || unit == 3 || unit == 4 || unit == 6 ||
         unit == 8 || unit == 16;
}

// A new time signature: `beats` over `unit`, `bits` as CC 87 or -1 for the
// default grouping. Nothing changes if it is the one in force. Call with
// interrupts held off (the timer reads all of it).
static void break_bar_set(uint8_t beats, uint8_t unit, int16_t bits) {
  if (beats < 1 || beats > 16 || !break_bar_unit_valid(unit)) return;
  uint16_t bar = (uint16_t)(4 * BREAK_BAR_QUARTER / unit * beats);
  uint16_t one = (unit == 3 || unit == 6 || unit == 16)
                     ? (uint16_t)(4 * BREAK_BAR_QUARTER / unit)
                     : BREAK_BAR_QUARTER / 2;
  uint16_t units = bar / one;
  bool threes = unit > 4 && units % 3 == 0;
  uint16_t at[BREAK_BAR_GROUPS];
  uint8_t n = 0;
  bool grouped = false;
  for (uint16_t u = 0; u < units && n < BREAK_BAR_GROUPS; n++) {
    at[n] = u * one;
    bool three = bits < 0 ? threes || units - u == 3
                          : n < 7 && ((bits >> n) & 1);
    // never a single unit left over (bits that do not fit the bar)
    if (units - u == 3) three = true;
    if (units - u == 4) three = false;
    grouped |= three;
    u += three ? 3 : 2;
    if (u < units && n + 1 == BREAK_BAR_GROUPS) grouped = false;  // no room
  }
  if (units == 3 && n == 1) grouped = false;  // one group: beat 1 is all
  bool same = beats == break_bar_beats && unit == break_bar_unit &&
              n == break_bar_group_n && grouped == break_bar_grouped;
  for (uint8_t g = 0; g < n && same; g++) same = at[g] == break_bar_group_at[g];
  if (same) return;
  break_bar_beats = beats;
  break_bar_unit = unit;
  break_bar_group_n = n;
  for (uint8_t g = 0; g < n; g++) break_bar_group_at[g] = at[g];
  break_bar_group_unit = one;
  break_bar_grouped = grouped;
  break_bar_gen++;
}

// Slices per bar when slices of `slice` ticks do not fill the bar, the last
// one cut short; 0 when they do (within an eighth of a slice: some samples'
// slices are a few ticks off) and in 4/4.
static inline int32_t break_bar_cut(int32_t slice) {
  int32_t bar = break_bar_ticks();
  if (slice <= 0 || bar == 4 * BREAK_BAR_QUARTER) return 0;
  int32_t r = bar % slice;
  if (r > slice - r) r = slice - r;
  if (r <= slice / 8) return 0;
  return bar / slice + 1;
}

// The loop step a clock pulse falls in, `ticks` after the loop's start: the
// floor, with a tolerance just under half a pulse (and half a slice) for a
// slice a few ticks long (0.13.3, dev/fork-sim/clockslice.py).
static inline int64_t break_bar_step(int64_t ticks, int32_t slice) {
  if (slice < 1) slice = 1;
  int32_t tol = (slice < 96 ? slice : 96) / 2 - 1;
  if (tol < 0) tol = 0;
  int32_t cut = break_bar_cut(slice);
  if (cut == 0) return (ticks + tol) / slice;
  int32_t bar = break_bar_ticks();
  int64_t k = (ticks % bar + tol) / slice;
  if (k >= cut) k = cut - 1;
  return ticks / bar * cut + k;
}

// start of the slice now playing, in ticks since the clock or playback
// started (-1: not known yet; wraps after about 40 days), and its length in
// ticks. Written by the timer, read by the main loop.
volatile int32_t break_bar_tick = -1;
volatile int32_t break_bar_slice = 0;
// steps per bar if the last is cut short, 0 if not (break_bar_cut)
volatile int32_t break_bar_cut_now = 0;
// bars in the phrase, in the loop's own bars (half time: 2, double: 8), and
// the bar of the phrase that tick 0 is (only where the pulse count starts
// over inside a phrase). Set by lib/midi_bar.h with interrupts held off.
volatile uint8_t break_bar_phrase_bars = 4;
volatile uint8_t break_bar_base = 0;

// Timer: a slice was published that starts at `tick` and lasts `slice`;
// `clocked`: on an external clock with fixed slices.
static inline void break_bar_note(int64_t tick, int32_t slice, bool clocked) {
  if (tick < 0 || slice <= 0) {
    break_bar_tick = -1;
    return;
  }
  if (!clocked) {
    break_bar_phrase_bars = 4;
    break_bar_base = 0;
  }
  break_bar_slice = slice;
  break_bar_cut_now = clocked ? break_bar_cut(slice) : 0;
  break_bar_tick = (int32_t)(tick & 0x7FFFFFFF);
}

// Where step `d` (0 = the slice now playing) starts: ticks into its bar, or
// -1 if not known, and the bar's number in *bars.
static inline int32_t break_bar_place(int32_t d, int32_t *bars) {
  int32_t tick = break_bar_tick;
  int32_t slice = break_bar_slice;
  int32_t cut = break_bar_cut_now;
  int32_t bar = break_bar_ticks();
  if (tick < 0 || slice <= 0) return -1;
  int32_t tol = slice / 4;
  if (tol > 48) tol = 48;
  if (cut > 0) {
    int32_t k = (tick % bar + tol) / slice;
    if (k >= cut) k = cut - 1;
    k += d;
    *bars = break_bar_base + tick / bar + k / cut;
    return k % cut * slice;
  }
  int64_t start = (int64_t)tick + (int64_t)d * slice;
  int32_t pos = (int32_t)(start % bar);
  *bars = break_bar_base + (int32_t)(start / bar);
  if (pos > tol && pos < bar - tol) return pos;
  if (pos > tol) ++*bars;  // just before the barline
  return 0;
}

// Does step `d` start on a barline of every bar (beat 1), whatever the
// protected phrase is? Used by the CC 89/90 sample change (0.19.0).
static inline bool break_bar_line(int32_t d) {
  int32_t bars = 0;
  return break_bar_place(d, &bars) == 0;
}

// Does step `d` start on a protected barline?
static inline bool break_bar_downbeat(int32_t d) {
  int32_t bars = 0;
  uint8_t phrase = break_bar_phrase;
  if (phrase < 1) phrase = 1;
  return break_bar_place(d, &bars) == 0 && bars % phrase == 0;
}

// Does step `d` start a group other than the bar's first, in a bar that
// holds a group of three (0.29.0)?
static inline bool break_bar_group_start(int32_t d) {
  if (!break_bar_grouped) return false;
  int32_t bars = 0;
  int32_t pos = break_bar_place(d, &bars);
  if (pos <= 0) return false;
  int32_t tol = break_bar_slice / 4;
  if (tol > 48) tol = 48;
  for (uint8_t g = 1; g < break_bar_group_n && g < BREAK_BAR_GROUPS; g++) {
    int32_t away = pos - break_bar_group_at[g];
    if (away >= -tol && away <= tol) return true;
  }
  return false;
}

// Does step `d` start in the last group of the phrase's last bar (or is it
// that bar's last step, when slices are longer than the group)?
static inline bool break_bar_fill(int32_t d) {
  int32_t bars = 0;
  int32_t pos = break_bar_place(d, &bars);
  int32_t n = break_bar_phrase_bars;
  if (pos < 0 || n < 1 || bars % n != n - 1) return false;
  int32_t bar = break_bar_ticks();
  int32_t tol = break_bar_slice / 4;
  if (tol > 48) tol = 48;
  int32_t from = break_bar_group_at[break_bar_group_n - 1];
  // bars with more groups than there is room for
  if (from < bar - 3 * break_bar_group_unit) from = bar - 2 * break_bar_group_unit;
  return pos >= from - tol || pos + break_bar_slice >= bar - tol;
}

// Is step `d` in the first bar of the phrase?
static inline bool break_bar_opening(int32_t d) {
  int32_t bars = 0;
  int32_t n = break_bar_phrase_bars;
  return n > 1 && break_bar_place(d, &bars) >= 0 && bars % n == 0;
}

// A start chance, lowered when the effect's first slice (step `first`) is a
// downbeat, or starts a group and the effect `hides` the hits under it.
static inline int32_t break_bar_start_chance(int32_t chance, int32_t first,
                                             bool hides) {
  if (break_bar_downbeat(first)) return chance / BREAK_BAR_START_DIVIDE;
  if (hides && break_bar_group_start(first))
    return chance / BREAK_GROUP_START_DIVIDE;
  return chance;
}

// An effect playing steps first .. first + n - 1: the number of those steps
// before the first barline inside them, or n (no barline, or one time in
// BREAK_BAR_CROSS_ONE_IN when it runs over anyway). With `hides`, also every
// other time before the start of a group.
static inline uint8_t break_bar_clip_at(uint8_t n, int32_t first, bool hides) {
  for (int32_t d = 1; d < n; d++) {
    if (break_bar_downbeat(first + d)) {
      if (random_integer_in_range(0, BREAK_BAR_CROSS_ONE_IN - 1) == 0) {
        return n;
      }
      return (uint8_t)d;
    }
    if (hides && break_bar_group_start(first + d) &&
        random_integer_in_range(0, 1) == 0) {
      return (uint8_t)d;
    }
  }
  return n;
}
static inline uint8_t break_bar_clip(uint8_t n, int32_t first) {
  return break_bar_clip_at(n, first, true);
}

// Is step `d` the slice a bar cuts short (break_bar_cut)? An effect that
// times itself in whole slices and holds the sequencer (time stretch,
// rhythmic edits, extreme retriggers) would run on over the next downbeat
// from there, so it does not start on it and ends before it (0.29.1, BS-27).
static inline bool break_bar_short(int32_t d) {
  int32_t bars = 0;
  int32_t cut = break_bar_cut_now;
  return cut > 0 && break_bar_place(d, &bars) == (cut - 1) * break_bar_slice;
}

// break_bar_clip_at for those effects. At least 1.
static inline uint8_t break_bar_clip_timed(uint8_t n, int32_t first,
                                           bool hides) {
  n = break_bar_clip_at(n, first, hides);
  for (int32_t d = 1; d < n; d++) {
    if (break_bar_short(first + d)) return (uint8_t)d;
  }
  return n;
}

#endif  // INCLUDE_ECTOCORE
#endif  // BREAK_BAR_LIB
