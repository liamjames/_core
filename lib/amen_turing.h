// Turing-style slice loops for the Amen knob (Ectocore fork).
//
// The Amen knob no longer picks short random sequences. It keeps a
// full-length loop (one step per slice of the sample, so the loop is as long
// as the original) and replaces some of its steps:
//
//   - fully left: the original loop, and the variations are rerolled each
//     time the knob arrives here;
//   - from there to the right, 32 levels. Each step has its own threshold
//     level, so turning right only ever adds changed steps (and turning back
//     takes the same ones away again). Downbeats have high thresholds and
//     change last, off-beats first, so the left half keeps most of the
//     original groove;
//   - a changed step first gets a local edit (the slice before it again, the
//     same spot one beat or half a bar away, or two slices back); further
//     right it becomes a jump to anywhere, read from a Turing-machine style
//     16-bit shift register (one per 16 steps, each a few bit flips away
//     from the one before, so the jumps have a repeating, self-similar
//     shape);
//   - in any position the loop repeats exactly; only rerolling (fully left)
//     or moving the knob changes it.
//
// Drum tags (the slice types the upload tool writes: 1 kick, 2 snare, 3 both)
// weight the loop, so grooves stay consistent:
//   - a kick step is shifted AMEN_TURING_KICK_SHIFT levels to the right: it
//     only starts changing past the middle of the knob, and even fully right
//     most kick steps keep their kick;
//   - towards the right, changed steps snap more and more often to the
//     nearest snare slice (a quarter of them three-quarters right, half fully
//     right), so the chaotic end is snare-heavy. Kick steps never snap.
// A sample without tags behaves as before.
//
// Rerolling only happens while the original loop is playing, so the timer
// never reads tables that are being rewritten.

#ifndef AMEN_TURING_LIB
#define AMEN_TURING_LIB 1
#ifdef INCLUDE_ECTOCORE

#include <stdbool.h>
#include <stdint.h>

#define AMEN_TURING_LEVELS 32
#define AMEN_TURING_STEPS 256
#define AMEN_TURING_BLOCKS (AMEN_TURING_STEPS / 16)
// knob (0..1023): below this the original loop plays
#define AMEN_TURING_KNOB_ORIGINAL 57
// leave the original zone only this far past its edge (no reroll chatter)
#define AMEN_TURING_KNOB_HYST 10

#define AMEN_TURING_SAME 0
#define AMEN_TURING_NEAR 1
#define AMEN_TURING_FAR 2

// slice type bits (slice_type: 1 kick, 2 snare, 3 both)
#define AMEN_TURING_TYPE_KICK 1
#define AMEN_TURING_TYPE_SNARE 2
// kick steps change as if the knob were this many levels further left
#define AMEN_TURING_KICK_SHIFT 16
// snare snapping starts above this level
#define AMEN_TURING_SNARE_FROM 16

typedef struct {
  uint8_t thr[AMEN_TURING_STEPS];   // level from which the step changes
  uint8_t far[AMEN_TURING_STEPS];   // level from which it jumps anywhere
  uint8_t near[AMEN_TURING_STEPS];  // which local edit, 0..3
  uint8_t snare[AMEN_TURING_STEPS]; // level from which it snaps to a snare
  uint16_t reg[AMEN_TURING_BLOCKS]; // Turing register per 16 steps
} AmenTuring;

static AmenTuring amen_turing;
volatile uint8_t amen_turing_level = 0;
static int16_t amen_turing_knob_last = -1;

void AmenTuring_reroll(void) {
  AmenTuring *t = &amen_turing;
  uint16_t r = (uint16_t)random_integer_in_range(1, 65535);
  for (uint8_t b = 0; b < AMEN_TURING_BLOCKS; b++) {
    t->reg[b] = r;
    // the next 16 steps get a variation of this register, as a Turing
    // machine's loop drifts when its bits are occasionally flipped
    uint8_t flips = (uint8_t)random_integer_in_range(0, 2);
    for (uint8_t f = 0; f < flips; f++) {
      r ^= (uint16_t)(1u << random_integer_in_range(0, 15));
    }
  }
  for (uint16_t i = 0; i < AMEN_TURING_STEPS; i++) {
    uint8_t lo = (i % 4 == 0) ? 12 : (i % 2 == 0) ? 4 : 1;
    t->thr[i] = (uint8_t)random_integer_in_range(lo, AMEN_TURING_LEVELS);
    t->far[i] = t->thr[i] + (uint8_t)random_integer_in_range(2, 20);
    t->near[i] = (uint8_t)random_integer_in_range(0, 3);
    // AMEN_TURING_SNARE_FROM+1 .. +32: none snap at the middle of the knob,
    // half of them fully right
    t->snare[i] = (uint8_t)random_integer_in_range(
        AMEN_TURING_SNARE_FROM + 1, AMEN_TURING_SNARE_FROM + 32);
  }
}

// drum tag of slice i (0 if the sample has no tags)
static inline uint8_t AmenTuring_type(const int8_t *types, uint16_t i,
                                      uint16_t n) {
  if (types == NULL || i >= n) return 0;
  int8_t t = types[i];
  return (t > 0 && t <= 3) ? (uint8_t)t : 0;
}

// what happens to loop step i (whose own slice has drum tag `type`) at the
// current level
static inline uint8_t AmenTuring_kind(uint16_t i, uint8_t type) {
  int16_t level = amen_turing_level;
  uint16_t k = i % AMEN_TURING_STEPS;
  if (level == 0) return AMEN_TURING_SAME;
  if (type & AMEN_TURING_TYPE_KICK) level -= AMEN_TURING_KICK_SHIFT;
  if (level <= 0 || level < amen_turing.thr[k]) return AMEN_TURING_SAME;
  if (level >= amen_turing.far[k]) return AMEN_TURING_FAR;
  return AMEN_TURING_NEAR;
}

// slice index i offset by d within a loop of n, staying in range
static inline uint16_t AmenTuring_wrap(int32_t v, uint16_t n) {
  v %= (int32_t)n;
  if (v < 0) v += n;
  return (uint16_t)v;
}

// the replacement for changed step i (before snare snapping)
static inline uint16_t AmenTuring_target(uint16_t i, uint16_t k, uint8_t kind,
                                         uint16_t n) {
  if (kind == AMEN_TURING_FAR) {
    uint16_t r = amen_turing.reg[k / 16];
    uint8_t s = k % 16;
    if (s) r = (uint16_t)((r << s) | (r >> (16 - s)));
    return (uint16_t)(((uint32_t)(r >> 8) * n) >> 8);
  }
  switch (amen_turing.near[k]) {
    case 0:  // the slice before, again (a stutter)
      return AmenTuring_wrap((int32_t)i - 1, n);
    case 1:  // same spot one beat away
      return AmenTuring_wrap(
          (int32_t)(i ^ 4u) < n ? (int32_t)(i ^ 4u) : (int32_t)i - 4, n);
    case 2:  // same spot half a bar away
      return AmenTuring_wrap(
          (int32_t)(i ^ 8u) < n ? (int32_t)(i ^ 8u) : (int32_t)i - 8, n);
    default:  // two slices back
      return AmenTuring_wrap((int32_t)i - 2, n);
  }
}

// The slice to play for loop step `step` of a sample with n slices; `types`
// is the sample's slice_type array (may be NULL).
uint16_t AmenTuring_slice(int32_t step, uint16_t n, const int8_t *types) {
  if (n == 0) return 0;
  uint16_t i = AmenTuring_wrap(step, n);
  uint16_t k = i % AMEN_TURING_STEPS;
  uint8_t type = AmenTuring_type(types, i, n);
  uint8_t kind = AmenTuring_kind(i, type);
  if (kind == AMEN_TURING_SAME) return i;
  uint16_t slice = AmenTuring_target(i, k, kind, n);
  if (!(type & AMEN_TURING_TYPE_KICK) && types != NULL &&
      amen_turing_level >= amen_turing.snare[k]) {
    // the nearest snare at or after the target (the target if there is none)
    for (uint16_t d = 0; d < n; d++) {
      uint16_t j = (uint16_t)((slice + d) % n);
      if (AmenTuring_type(types, j, n) & AMEN_TURING_TYPE_SNARE) {
        return j;
      }
    }
  }
  return slice;
}

// Amen knob moved (0..1023). Returns 0 if nothing changed, 1 if the level
// changed, 2 if the knob arrived fully left (original loop, rerolled).
uint8_t AmenTuring_knob(int16_t val) {
  bool original = val < AMEN_TURING_KNOB_ORIGINAL ||
                  (amen_turing_level == 0 && amen_turing_knob_last >= 0 &&
                   val < AMEN_TURING_KNOB_ORIGINAL + AMEN_TURING_KNOB_HYST);
  if (original) {
    bool arrived = amen_turing_level > 0 || amen_turing_knob_last < 0;
    amen_turing_level = 0;
    amen_turing_knob_last = val;
    if (!arrived) return 0;
    AmenTuring_reroll();
    return 2;
  }
  int32_t level = 1 + (int32_t)(val - AMEN_TURING_KNOB_ORIGINAL) *
                          AMEN_TURING_LEVELS /
                          (1024 - AMEN_TURING_KNOB_ORIGINAL);
  if (level > AMEN_TURING_LEVELS) level = AMEN_TURING_LEVELS;
  if (level == amen_turing_level) return 0;
  // hysteresis: a one-level change needs the knob to really move
  int32_t moved = val - amen_turing_knob_last;
  if (moved < 0) moved = -moved;
  int32_t dl = level - amen_turing_level;
  if (dl < 0) dl = -dl;
  if (amen_turing_level > 0 && dl == 1 && moved < 12) return 0;
  amen_turing_level = (uint8_t)level;
  amen_turing_knob_last = val;
  return 1;
}

#endif  // INCLUDE_ECTOCORE
#endif  // AMEN_TURING_LIB
