// BREAK knob intensity (Ectocore fork). See docs/fork/DESIGN.md.
//
// The BREAK knob runs from jungle to breakcore:
//
//   knob (300-degree pot)   0..1024   intensity
//   below ~9:30             < 252     effects off
//   10 o'clock (jungle)     307       0
//   2 o'clock (breakcore)   717       146
//   fully right             1024      256
//
// How often effects fire is set elsewhere (break_fx_update). Intensity sets
// how extreme each one is when it fires. Effects keep their choices in tables
// ordered from mild (jungle) to extreme (breakcore), and pick from a window
// of the table that slides towards the extreme end as the knob turns.

#ifndef BREAK_INTENSITY_LIB
#define BREAK_INTENSITY_LIB 1
#ifdef INCLUDE_ECTOCORE

#include <stdint.h>

// break_knob.h (included later from ectocore.h) defines this.
extern uint16_t break_knob_set_point;

#define BREAK_KNOB_JUNGLE 307     // 10 o'clock
#define BREAK_KNOB_BREAKCORE 717  // 2 o'clock

// 0 at 10 o'clock and below, 256 fully right
static inline int32_t break_intensity(void) {
  int32_t k = break_knob_set_point;
  if (k <= BREAK_KNOB_JUNGLE) return 0;
  if (k >= 1024) return 256;
  return (k - BREAK_KNOB_JUNGLE) * 256 / (1024 - BREAK_KNOB_JUNGLE);
}

// a + (b - a) * intensity
static inline int32_t break_lerp(int32_t a, int32_t b) {
  return a + (b - a) * break_intensity() / 256;
}

// An index into a table of n choices ordered mild to extreme: uniform within
// a window of `win` entries that slides from the start (10 o'clock) to the
// end (fully right).
static inline uint8_t break_pick(uint8_t n, uint8_t win) {
  if (win > n) win = n;
  if (win < 1) win = 1;
  int32_t start = break_intensity() * (n - win) / 256;
  return (uint8_t)(start + random_integer_in_range(0, win - 1));
}

// true with a chance that runs from a (10 o'clock) to b (fully right), in
// 256ths
static inline bool break_chance(int32_t a, int32_t b) {
  return random_integer_in_range(0, 255) < break_lerp(a, b);
}

// Length in slices of a repeat-type BREAK edit: the beat repeat, the
// retriggers, the extreme retrigger bursts and the triplet repeat (0.13.0,
// after listening to 0.12.0 on the module, where they ran far too long fully
// right). One slice about four times in five at every knob position, two
// slices one time in five, and three only rarely: never at 10 o'clock, about
// one in fifty fully right. The knob makes these edits faster and smaller,
// not longer. Model: dev/fork-sim/replen.py.
static inline uint8_t break_repeat_slices(void) {
  int32_t r = random_integer_in_range(0, 255);
  int32_t three = break_lerp(0, 5);
  if (r < three) return 3;
  if (r < three + 51) return 2;
  return 1;
}

#endif  // INCLUDE_ECTOCORE
#endif  // BREAK_INTENSITY_LIB
