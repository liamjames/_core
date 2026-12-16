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
// default; 0.17.0 added the beat unit, so 7/8 is 7 beats of 1/8 = 672
// timer ticks; 192 ticks per quarter), and only the first bar of every
// break_bar_phrase bars is protected
// (1 by default: every bar). Both are runtime settings, so a control (a
// MIDI CC, say) can change them later; the bar count runs from the same
// start whatever they are set to. The timer notes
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
// Model: dev/fork-sim/downbeat.py.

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

// beats per bar, 1-16 (CC 85), the beat's note value, 2, 4, 8 or 16
// (CC 87, 0.17.0), and bars per protected downbeat (1 = every bar, 4 = the
// start of every 4-bar phrase), 1-16 (CC 86)
volatile uint8_t break_bar_beats = 4;
volatile uint8_t break_bar_unit = 4;
volatile uint8_t break_bar_phrase = 1;

// The one definition of the bar's length, in timer ticks (192 per quarter
// note): every bar-aware part of the fork (clean downbeats, the Amen loop,
// the MIDI clock realign) reads it. Always whole ticks (768 / 16 = 48).
static inline int32_t break_bar_ticks(void) {
  uint8_t beats = break_bar_beats;
  uint8_t unit = break_bar_unit;
  if (beats < 1) beats = 1;
  if (beats > 16) beats = 16;
  if (unit != 2 && unit != 8 && unit != 16) unit = 4;
  return (int32_t)(4 * BREAK_BAR_QUARTER / unit) * beats;
}

// start of the slice now playing, in ticks since the clock or playback
// started (-1: not known yet; wraps after about 40 days), and its length in
// ticks. Written by the timer, read by the main loop.
volatile int32_t break_bar_tick = -1;
volatile int32_t break_bar_slice = 0;

// Timer: a slice was published that starts at `tick` and lasts `slice`.
static inline void break_bar_note(int64_t tick, int32_t slice) {
  if (tick < 0 || slice <= 0) {
    break_bar_tick = -1;
    return;
  }
  break_bar_slice = slice;
  break_bar_tick = (int32_t)(tick & 0x7FFFFFFF);
}

// Does step `d` (0 = the slice now playing) start on a barline?
static inline bool break_bar_downbeat(int32_t d) {
  int32_t tick = break_bar_tick;
  int32_t slice = break_bar_slice;
  if (tick < 0 || slice <= 0) return false;
  int32_t tol = slice / 4;
  if (tol > 48) tol = 48;
  uint8_t phrase = break_bar_phrase;
  if (phrase < 1) phrase = 1;
  if (phrase > 16) phrase = 16;
  int64_t period = (int64_t)break_bar_ticks() * phrase;
  int64_t start = (int64_t)tick + (int64_t)d * slice;
  int64_t pos = start % period;
  return pos <= tol || pos >= period - tol;
}

// Does step `d` start on a barline of every bar (beat 1), whatever the
// protected phrase is? Used by the CC 89/90 sample change (0.19.0).
static inline bool break_bar_line(int32_t d) {
  int32_t tick = break_bar_tick;
  int32_t slice = break_bar_slice;
  if (tick < 0 || slice <= 0) return false;
  int32_t tol = slice / 4;
  if (tol > 48) tol = 48;
  int64_t period = (int64_t)break_bar_ticks();
  int64_t pos = ((int64_t)tick + (int64_t)d * slice) % period;
  return pos <= tol || pos >= period - tol;
}

// A start chance, lowered when the effect's first slice (step `first`) is a
// downbeat.
static inline int32_t break_bar_start_chance(int32_t chance, int32_t first) {
  if (break_bar_downbeat(first)) return chance / BREAK_BAR_START_DIVIDE;
  return chance;
}

// An effect playing steps first .. first + n - 1: the number of those steps
// before the first barline inside them, or n (no barline, or one time in
// BREAK_BAR_CROSS_ONE_IN when it runs over anyway).
static inline uint8_t break_bar_clip(uint8_t n, int32_t first) {
  for (int32_t d = 1; d < n; d++) {
    if (break_bar_downbeat(first + d)) {
      if (random_integer_in_range(0, BREAK_BAR_CROSS_ONE_IN - 1) == 0) {
        return n;
      }
      return (uint8_t)d;
    }
  }
  return n;
}

#endif  // INCLUDE_ECTOCORE
#endif  // BREAK_BAR_LIB
