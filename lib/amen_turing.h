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
//   - a changed step first gets a shuffle move: swapped with the other 16th
//     of its half of the beat (i^2), displaced one 16th either way, the same
//     spot one beat or half a bar away, or two slices back. Further right it
//     becomes a jump to anywhere, read from a Turing-machine style 16-bit
//     shift register (one per 16 steps, each a few bit flips away from the
//     one before, so the jumps have a repeating, self-similar shape);
//   - from about 11 o'clock, kicks are added next to existing ones (0.8.0):
//     first a double kick on the step after a kick, then rolls of one, two
//     or three kicks into a snare. Only untagged steps (hats, ghosts) become
//     kicks; the added kick is the nearest kick slice before the step. Snare
//     steps are never replaced by kicks;
//   - in any position the loop repeats exactly; only rerolling (fully left),
//     moving the knob, or the mutation rate (below) changes it.
//
// Drum tags (the slice types the upload tool writes: 1 kick, 2 snare, 3 both)
// weight the loop, so grooves stay consistent:
//   - a kick step is shifted AMEN_TURING_KICK_SHIFT levels to the right: it
//     only starts changing past 1 o'clock, and fully right three-quarters of
//     kick steps keep their kick;
//   - towards the right, changed steps snap more and more often to the
//     nearest other snare slice (up to 40 % of them fully right). Kick steps
//     never snap.
// A sample without tags gets no kick insertion and no snapping.
//
// Mutation rate (the Amen attenuverter, 0.8.0): at the start of each pass
// of the loop, with a chance set by the attenuverter, one changed step gets
// a new shuffle move or a new jump target. The loop therefore drifts slowly,
// as a Turing machine's loop does when its probability knob is just off
// "locked", but every pass between mutations repeats exactly. 12 o'clock is
// locked; fully left or right is two mutations per pass.
//
// Rerolling only happens while the original loop is playing, and mutations
// only while it is not (and only from the timer, which is also the only
// reader during playback), so the timer never reads tables that are being
// rewritten.
//
// The bar (0.17.0). The loop follows the bar set by CC 85 and CC 87
// (break_bar_ticks in lib/break_bar.h), so odd time signatures fall out of
// the knob:
//   - the loop is the most whole bars that fit in the sample (at least one
//     bar): 16 quarter-note slices make 15 in 5/4 and 14 in 7/8. In 4/4 a
//     sample of whole bars keeps its own length. The timer counts steps in
//     this loop length (ecto_loop_steps in lib/globals.h);
//   - change thresholds come from a step's place in its bar, so the bar's
//     downbeat and beats change last whatever the meter;
//   - the "same spot" shuffle moves read the meter: the other half of the
//     beat, the same spot one beat away (beats paired 1-2, 3-4, ..., an odd
//     last beat with the one before), half a bar away (beats/2 beats on),
//     always inside the bar. A beat is the bar's beat unit (an 1/8 in 7/8).
// In 4/4 with 1/16 slices the moves and threshold classes are as in 0.8.0.
//
// Odd meters (0.20.0, owner request). When the bar is not 4/4, a beat is
// whole slices and the sample has kick and snare tags, the knob from about
// 10 o'clock (level AMEN_TURING_REBUILD_FROM) rebuilds every bar from the
// sample instead of shuffling its 4/4 groove:
//   - the bar's beats are split into groups of 2 and 3 (5 = 2+3, 7 = 2+2+3,
//     6 = 3+3 or 2+2+2 ...): one split for every bar near 10 o'clock,
//     further right each bar takes its own split, one by one;
//   - each group starts with a hit, kick, snare, kick, snare ..., so beat 1
//     is always a kick. Near 10 o'clock the hit is the sample's own kick or
//     snare nearest that spot; further right, any of them;
//   - the other steps are fills: near 10 o'clock the original slice, or
//     the nearest untagged one when the original is a kick or snare (hits
//     land only on group starts); further right, step by step, a random
//     untagged slice (hats, ghosts);
//   - at 10 o'clock the loop repeats exactly; further right, up to
//     AMEN_TURING_REPICK_MAX fills per bar get a new slice at the start of
//     each pass (less change per loop to the left, as asked). The
//     attenuverter's mutations re-pick fills too.
// 4/4 and samples without tags keep the behaviour above.
//
// RAM: 8 bytes per step for 256 steps (2 KB), plus the registers; 0.20.0
// adds 1 byte per step and 2 per bar (320 bytes).
// Model: dev/fork-sim/amen5.py (odd meters), amen4.py (amen3.py for 0.8.0).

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
// only for the LED preview: a kick added by kick insertion
#define AMEN_TURING_KICK 3

// slice type bits (slice_type: 1 kick, 2 snare, 3 both)
#define AMEN_TURING_TYPE_KICK 1
#define AMEN_TURING_TYPE_SNARE 2
// kick steps change as if the knob were this many levels further left
#define AMEN_TURING_KICK_SHIFT 20
// snare snapping starts above this level, and reaches 40 % of changed steps
// fully right
#define AMEN_TURING_SNARE_FROM 16
#define AMEN_TURING_SNARE_RANGE 40
// kick insertion starts at this level (about 11 o'clock)
#define AMEN_TURING_KICK_FROM 14
// shuffle moves (near): 0-1 swap within the half beat (twice as likely),
// 2 one back, 3 one forward, 4 one beat away, 5 half a bar away, 6 two back
#define AMEN_TURING_NEAR_KINDS 7
// odd-meter rebuild (0.20.0): from this level (about 10 o'clock); fills
// re-picked per bar per pass, fully right; bars with their own split
#define AMEN_TURING_REBUILD_FROM 9
#define AMEN_TURING_REPICK_MAX 2
#define AMEN_TURING_BARS 32

typedef struct {
  uint8_t thu[AMEN_TURING_STEPS];      // change threshold, uniform 0..255;
                                       // its floor comes from the meter
  uint8_t farx[AMEN_TURING_STEPS];     // levels past it to jump anywhere
  uint8_t near[AMEN_TURING_STEPS];     // which shuffle move, 0..6
  uint8_t snare[AMEN_TURING_STEPS];    // level from which it snaps to a snare
  uint8_t salt[AMEN_TURING_STEPS];     // jump target offset (mutations)
  uint8_t kdouble[AMEN_TURING_STEPS];  // level for a double kick here
  uint8_t kroll[AMEN_TURING_STEPS];    // (snare step) level for a kick
                                       // right before it
  uint8_t kinc[AMEN_TURING_STEPS];     // (snare step) extra levels for each
                                       // earlier kick of the roll
  uint16_t reg[AMEN_TURING_BLOCKS];    // Turing register per 16 steps
  uint8_t fsalt[AMEN_TURING_STEPS];    // odd meters: fill / hit pick salt
  uint8_t gseed[AMEN_TURING_BARS];     // odd meters: bar's 2s-and-3s split
  uint8_t gthr[AMEN_TURING_BARS];      // odd meters: when it takes its own
} AmenTuring;

static AmenTuring amen_turing;
volatile uint8_t amen_turing_level = 0;
// expected mutations per pass of the loop, in hundredths (0..200)
volatile uint8_t amen_turing_mutation = 0;
static int16_t amen_turing_knob_last = -1;
static int32_t amen_turing_step_last = -1;

// The meter, from the slice length and the bar (AmenTuring_meter, timer):
// steps per beat (0 if a beat is not whole slices) and the shortest loop of
// whole bars, in steps (0: no bar loop, e.g. variable slices).
static volatile uint16_t amen_turing_spb = 4;
static volatile uint16_t amen_turing_unit = 0;
static volatile uint8_t amen_turing_beats = 4;
static volatile bool amen_turing_odd = false;  // the bar is not 4/4
static uint16_t amen_turing_meter_st = 0;
static int32_t amen_turing_meter_bar = 0;
static uint8_t amen_turing_meter_unit = 0;

static inline uint32_t AmenTuring_gcd(uint32_t a, uint32_t b) {
  while (b) {
    uint32_t t = a % b;
    a = b;
    b = t;
  }
  return a;
}

// Slices of `st` timer ticks (0: variable slices). Timer.
void AmenTuring_meter(uint16_t st) {
  int32_t bar = break_bar_ticks();
  // (the unit too: 8/8 is as long as 4/4)
  if (st == amen_turing_meter_st && bar == amen_turing_meter_bar &&
      break_bar_unit == amen_turing_meter_unit)
    return;
  amen_turing_meter_st = st;
  amen_turing_meter_bar = bar;
  amen_turing_meter_unit = break_bar_unit;
  uint8_t unit_note = break_bar_unit;
  if (unit_note != 2 && unit_note != 8 && unit_note != 16) unit_note = 4;
  int32_t beat = 4 * BREAK_BAR_QUARTER / unit_note;
  amen_turing_beats = (uint8_t)(bar / beat);
  amen_turing_odd = !(amen_turing_beats == 4 && unit_note == 4);
  if (st == 0) {
    amen_turing_unit = 0;
    amen_turing_spb = 0;
    return;
  }
  uint32_t unit = (uint32_t)bar / AmenTuring_gcd((uint32_t)bar, st);
  amen_turing_unit = (uint16_t)(unit > AMEN_TURING_STEPS ? 0 : unit);
  amen_turing_spb = (uint16_t)(beat % st == 0 ? beat / st : 0);
}

// The loop's length in steps for a sample of n slices: the most whole bars
// that fit (at least one bar).
static inline uint16_t AmenTuring_loop(uint16_t n) {
  uint16_t unit = amen_turing_unit;
  if (unit == 0 || n == 0) return n;
  return n >= unit ? (uint16_t)(n / unit * unit) : unit;
}

// Place of loop step i in its bar (0 = the downbeat); in the whole-bar loop
// when a bar is not whole steps.
static inline uint16_t AmenTuring_place(uint16_t i) {
  uint16_t spb = amen_turing_spb;
  if (spb) return (uint16_t)(i % (spb * amen_turing_beats));
  uint16_t unit = amen_turing_unit;
  return unit ? (uint16_t)(i % unit) : i;
}

// The level from which loop step i changes: 12-32 on beats, 4-32 on the
// 1/8s between, 1-32 elsewhere (by place in the bar).
static inline uint8_t AmenTuring_thr(uint16_t i) {
  uint16_t q = AmenTuring_place(i);
  uint8_t lo = (q % 4 == 0) ? 12 : (q % 2 == 0) ? 4 : 1;
  return (uint8_t)(lo + ((uint16_t)amen_turing.thu[i % AMEN_TURING_STEPS] *
                         (AMEN_TURING_LEVELS + 1 - lo) >>
                         8));
}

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
    t->thu[i] = (uint8_t)random_integer_in_range(0, 255);
    t->farx[i] = (uint8_t)random_integer_in_range(2, 20);
    t->near[i] =
        (uint8_t)random_integer_in_range(0, AMEN_TURING_NEAR_KINDS - 1);
    // none snap at the middle of the knob, 40 % of them fully right
    t->snare[i] = (uint8_t)random_integer_in_range(
        AMEN_TURING_SNARE_FROM + 1,
        AMEN_TURING_SNARE_FROM + AMEN_TURING_SNARE_RANGE);
    t->salt[i] = 0;
    t->kdouble[i] =
        (uint8_t)random_integer_in_range(AMEN_TURING_KICK_FROM, 26);
    t->kroll[i] =
        (uint8_t)random_integer_in_range(AMEN_TURING_KICK_FROM + 4, 26);
    t->kinc[i] = (uint8_t)random_integer_in_range(2, 4);
    t->fsalt[i] = (uint8_t)random_integer_in_range(0, 255);
  }
  for (uint8_t b = 0; b < AMEN_TURING_BARS; b++) {
    t->gseed[b] = (uint8_t)random_integer_in_range(0, 255);
    t->gthr[b] = (uint8_t)random_integer_in_range(0, 255);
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
// current level, kick insertion aside
static inline uint8_t AmenTuring_kind(uint16_t i, uint8_t type) {
  int16_t level = amen_turing_level;
  uint16_t k = i % AMEN_TURING_STEPS;
  if (level == 0) return AMEN_TURING_SAME;
  if (type & AMEN_TURING_TYPE_KICK) level -= AMEN_TURING_KICK_SHIFT;
  int16_t thr = AmenTuring_thr(i);
  if (level <= 0 || level < thr) return AMEN_TURING_SAME;
  if (level >= thr + amen_turing.farx[k]) return AMEN_TURING_FAR;
  return AMEN_TURING_NEAR;
}

// slice index i offset by d within a loop of n, staying in range
static inline uint16_t AmenTuring_wrap(int32_t v, uint16_t n) {
  v %= (int32_t)n;
  if (v < 0) v += n;
  return (uint16_t)v;
}

// The kick slice added at loop step i by kick insertion, or -1. Only
// untagged steps get one: the step right after a kick (a double kick), or
// one of the three steps before a snare (a roll into it, nearest first).
static inline int32_t AmenTuring_kick(uint16_t i, uint16_t n,
                                      const int8_t *types) {
  uint8_t level = amen_turing_level;
  if (types == NULL || n < 4 || level < AMEN_TURING_KICK_FROM) return -1;
  if (AmenTuring_type(types, i, n) != 0) return -1;
  bool add = (AmenTuring_type(types, AmenTuring_wrap((int32_t)i - 1, n), n) &
              AMEN_TURING_TYPE_KICK) &&
             level >= amen_turing.kdouble[i % AMEN_TURING_STEPS];
  if (!add) {
    for (uint8_t d = 1; d <= 3; d++) {
      uint16_t s = AmenTuring_wrap((int32_t)i + d, n);
      uint8_t ts = AmenTuring_type(types, s, n);
      if (ts & AMEN_TURING_TYPE_SNARE) {
        uint16_t ks = s % AMEN_TURING_STEPS;
        add = level >= amen_turing.kroll[ks] +
                           (uint16_t)(d - 1) * amen_turing.kinc[ks];
        break;
      }
      // a tagged step between here and the snare ends the roll
      if (ts) break;
    }
  }
  if (!add) return -1;
  // the nearest kick-only slice before this step
  for (uint16_t d = 1; d < n; d++) {
    uint16_t j = AmenTuring_wrap((int32_t)i - d, n);
    if (AmenTuring_type(types, j, n) == AMEN_TURING_TYPE_KICK) return j;
  }
  return -1;
}

// A "same spot" shuffle move (0, 1, 4, 5) by the meter, inside the bar;
// -1 when a beat is not whole slices (the 0.8.0 moves then apply).
static inline int32_t AmenTuring_metered(uint16_t i, uint8_t move) {
  uint16_t spb = amen_turing_spb;
  uint16_t beats = amen_turing_beats;
  if (spb == 0 || beats == 0) return -1;
  uint16_t bar = spb * beats;
  uint16_t q = i % bar;
  int32_t b0 = (int32_t)i - q;
  uint16_t beat = q / spb, p = q % spb;
  if (move <= 1 && spb >= 2) {  // the other half of the beat
    return b0 + beat * spb + (p + spb / 2) % spb;
  }
  if (beats < 2) return b0 + (q + 1) % bar;
  uint16_t ob;
  if (move <= 1 || move == 4) {  // the same spot one beat away
    ob = (beat ^ 1u) < beats ? (uint16_t)(beat ^ 1u) : (uint16_t)(beat - 1);
  } else {  // the same spot half a bar away
    ob = (uint16_t)((beat + beats / 2) % beats);
  }
  return b0 + ob * spb + p;
}

// the replacement for changed step i (before snare snapping), in a loop of
// `loop` steps over n slices
static inline uint16_t AmenTuring_target(uint16_t i, uint16_t k, uint8_t kind,
                                         uint16_t n, uint16_t loop) {
  if (kind == AMEN_TURING_FAR) {
    uint16_t r = amen_turing.reg[k / 16];
    uint8_t s = k % 16;
    if (s) r = (uint16_t)((r << s) | (r >> (16 - s)));
    uint8_t v = (uint8_t)((r >> 8) ^ amen_turing.salt[k]);
    return (uint16_t)(((uint32_t)v * n) >> 8);
  }
  uint8_t move = amen_turing.near[k];
  if (move <= 1 || move == 4 || move == 5) {
    int32_t m = AmenTuring_metered(i, move);
    if (m >= 0) return AmenTuring_wrap(AmenTuring_wrap(m, loop), n);
  }
  switch (move) {
    case 0:
    case 1:  // swapped with the other 16th of its half beat
      return AmenTuring_wrap(
          (int32_t)(i ^ 2u) < n ? (int32_t)(i ^ 2u) : (int32_t)i - 2, n);
    case 2:  // one 16th late: the slice before, again
      return AmenTuring_wrap(AmenTuring_wrap((int32_t)i - 1, loop), n);
    case 3:  // one 16th early: the next slice
      return AmenTuring_wrap(AmenTuring_wrap((int32_t)i + 1, loop), n);
    case 4:  // same spot one beat away
      return AmenTuring_wrap(
          (int32_t)(i ^ 4u) < n ? (int32_t)(i ^ 4u) : (int32_t)i - 4, n);
    case 5:  // same spot half a bar away
      return AmenTuring_wrap(
          (int32_t)(i ^ 8u) < n ? (int32_t)(i ^ 8u) : (int32_t)i - 8, n);
    default:  // two slices back
      return AmenTuring_wrap(AmenTuring_wrap((int32_t)i - 2, loop), n);
  }
}

// ---- odd-meter rebuild (0.20.0, dev/fork-sim/amen5.py) ----

// tag predicates: 0 kick, 1 snare, 2 untagged
static inline bool AmenTuring_is(uint8_t t, uint8_t what) {
  if (what == 0) return t & AMEN_TURING_TYPE_KICK;
  if (what == 1) return t & AMEN_TURING_TYPE_SNARE;
  return t == 0;
}

// has something with the uniform byte u changed at level lv?
static inline bool AmenTuring_rb_at(uint8_t u, uint8_t lv) {
  return lv >= AMEN_TURING_REBUILD_FROM + 1 +
                  ((uint16_t)u * (AMEN_TURING_LEVELS -
                                  AMEN_TURING_REBUILD_FROM) >> 8);
}

// is the rebuild on for this sample? (the tag scan stops at the first
// kick and snare, a few slices into a tagged break)
static inline bool AmenTuring_rebuild_on(uint16_t n, const int8_t *types) {
  if (!amen_turing_odd || amen_turing_spb == 0 || amen_turing_beats == 0 ||
      types == NULL ||
      amen_turing_level < AMEN_TURING_REBUILD_FROM)
    return false;
  uint8_t seen = 0;
  for (uint16_t j = 0; j < n && seen != 3; j++)
    seen |= AmenTuring_type(types, j, n);
  return seen == 3;
}

// the nearest slice to i with tag `what`, looking back first; -1 if none
static int32_t AmenTuring_nearest(const int8_t *types, uint16_t n, uint16_t i,
                                  uint8_t what) {
  for (uint16_t d = 0; d < n; d++) {
    uint16_t a = AmenTuring_wrap((int32_t)i - d, n);
    if (AmenTuring_is(AmenTuring_type(types, a, n), what)) return a;
    uint16_t b = AmenTuring_wrap((int32_t)i + d, n);
    if (AmenTuring_is(AmenTuring_type(types, b, n), what)) return b;
  }
  return -1;
}

// the slice with tag `what` at h/256 of the way through them; -1 if none
static int32_t AmenTuring_pick(const int8_t *types, uint16_t n, uint8_t h,
                               uint8_t what) {
  uint16_t c = 0;
  for (uint16_t j = 0; j < n; j++)
    if (AmenTuring_is(AmenTuring_type(types, j, n), what)) c++;
  if (c == 0) return -1;
  uint16_t m = (uint16_t)(((uint32_t)h * c) >> 8);
  for (uint16_t j = 0; j < n; j++) {
    if (AmenTuring_is(AmenTuring_type(types, j, n), what)) {
      if (m == 0) return j;
      m--;
    }
  }
  return -1;
}

// a stable 8-bit pick for step k
static inline uint8_t AmenTuring_h8(uint16_t k) {
  uint16_t r = amen_turing.reg[(k / 16) % AMEN_TURING_BLOCKS];
  uint8_t s = k % 16;
  if (s) r = (uint16_t)((r << s) | (r >> (16 - s)));
  return (uint8_t)((r >> 8) ^ amen_turing.fsalt[k] ^ (uint8_t)(k * 151u));
}

// rebuild roles
#define AMEN_TURING_RB_KICK 0
#define AMEN_TURING_RB_SNARE 1
#define AMEN_TURING_RB_FILL 2  // a new fill
#define AMEN_TURING_RB_ORIG 3  // the original slice

// The slice for loop step i (in the loop, before any wrap by n) and its
// role. Bars split into groups of 2 and 3 beats from an 8-bit seed.
static uint16_t AmenTuring_rebuild(uint16_t i, uint16_t n, const int8_t *types,
                                   uint8_t *role) {
  uint8_t lv = amen_turing_level;
  uint16_t spb = amen_turing_spb;
  uint8_t beats = amen_turing_beats;
  uint16_t bar = spb * beats;
  uint16_t b = i / bar, q = i % bar;
  uint16_t k = i % AMEN_TURING_STEPS;
  uint16_t in = i % n;
  uint8_t bb = (uint8_t)(b % AMEN_TURING_BARS);
  uint8_t seed = AmenTuring_rb_at(amen_turing.gthr[bb], lv)
                     ? amen_turing.gseed[bb]
                     : amen_turing.gseed[0];
  // walk the groups of this bar
  uint8_t rem = beats, start = 0, g = 0, bit = 0;
  while (rem) {
    uint8_t size;
    if (beats <= 3) {
      size = beats;
    } else {
      bool ok2 = rem == 2 || rem >= 4;
      bool ok3 = rem == 3 || rem >= 5;
      if (ok2 && ok3)
        size = ((seed >> (bit % 8)) & 1) ? 3 : 2;
      else
        size = ok2 ? 2 : 3;
      bit++;
    }
    if (q == (uint16_t)start * spb) {
      uint8_t what = (g % 2 == 0) ? 0 : 1;
      int32_t j = AmenTuring_rb_at(amen_turing.thu[k], lv)
                      ? AmenTuring_pick(types, n, AmenTuring_h8(k), what)
                      : AmenTuring_nearest(types, n, in, what);
      *role = what == 0 ? AMEN_TURING_RB_KICK : AMEN_TURING_RB_SNARE;
      return j >= 0 ? (uint16_t)j : in;
    }
    start += size;
    rem -= size;
    g++;
  }
  if (AmenTuring_rb_at(amen_turing.thu[k], lv)) {
    int32_t j = AmenTuring_pick(types, n, AmenTuring_h8(k), 2);
    if (j >= 0) {
      *role = AMEN_TURING_RB_FILL;
      return (uint16_t)j;
    }
  }
  if (AmenTuring_type(types, in, n) == 0) {
    *role = AMEN_TURING_RB_ORIG;
    return in;
  }
  int32_t j = AmenTuring_nearest(types, n, in, 2);
  *role = AMEN_TURING_RB_FILL;
  return j >= 0 ? (uint16_t)j : in;
}

// The slice to play for loop step `step` of a sample with n slices; `types`
// is the sample's slice_type array (may be NULL).
uint16_t AmenTuring_slice(int32_t step, uint16_t n, const int8_t *types) {
  if (n == 0) return 0;
  uint16_t loop = AmenTuring_loop(n);
  uint16_t i = AmenTuring_wrap(step, loop);
  if (AmenTuring_rebuild_on(n, types)) {
    uint8_t role;
    return AmenTuring_rebuild(i, n, types, &role);
  }
  if (i >= n) i %= n;  // a bar longer than the sample: start it again
  uint16_t k = i % AMEN_TURING_STEPS;
  int32_t kick = AmenTuring_kick(i, n, types);
  if (kick >= 0) return (uint16_t)kick;
  uint8_t type = AmenTuring_type(types, i, n);
  uint8_t kind = AmenTuring_kind(i, type);
  if (kind == AMEN_TURING_SAME) return i;
  uint16_t slice = AmenTuring_target(i, k, kind, n, loop);
  if (!(type & AMEN_TURING_TYPE_KICK) && types != NULL &&
      amen_turing_level >= amen_turing.snare[k]) {
    // the nearest other snare at or after the target
    for (uint16_t d = 0; d < n; d++) {
      uint16_t j = (uint16_t)((slice + d) % n);
      if (j != i && (AmenTuring_type(types, j, n) & AMEN_TURING_TYPE_SNARE)) {
        return j;
      }
    }
  }
  // a changed step never plays its own slice, so turning right only adds
  // changes
  if (slice == i && n > 1) slice = AmenTuring_wrap((int32_t)i - 1, n);
  return slice;
}

// For the LED preview: what loop step i does at the current level.
uint8_t AmenTuring_show(uint16_t i, uint16_t n, const int8_t *types) {
  if (n == 0) return AMEN_TURING_SAME;
  if (AmenTuring_rebuild_on(n, types)) {
    // odd meters: hits red, new fills orange, original fills dim
    uint8_t role;
    AmenTuring_rebuild(AmenTuring_wrap(i, AmenTuring_loop(n)), n, types,
                       &role);
    if (role <= AMEN_TURING_RB_SNARE) return AMEN_TURING_KICK;
    return role == AMEN_TURING_RB_FILL ? AMEN_TURING_NEAR : AMEN_TURING_SAME;
  }
  i = AmenTuring_wrap(i, n);
  if (AmenTuring_kick(i, n, types) >= 0) return AMEN_TURING_KICK;
  return AmenTuring_kind(i, AmenTuring_type(types, i, n));
}

// Odd meters: one fill that has a new slice at this level gets another.
static void AmenTuring_repick_one(uint16_t n, const int8_t *types) {
  uint16_t loop = AmenTuring_loop(n);
  for (uint8_t tries = 0; tries < 8; tries++) {
    uint16_t i = (uint16_t)random_integer_in_range(0, loop - 1);
    uint8_t role;
    AmenTuring_rebuild(i, n, types, &role);
    if (role < AMEN_TURING_RB_FILL) continue;
    uint16_t k = i % AMEN_TURING_STEPS;
    if (!AmenTuring_rb_at(amen_turing.thu[k], amen_turing_level)) continue;
    amen_turing.fsalt[k] = (uint8_t)random_integer_in_range(0, 255);
    return;
  }
}

// One mutation: a step that is changed at the current level (kick
// insertion aside) gets a new shuffle move or a new jump target; in odd
// meters a fill gets a new slice.
static void AmenTuring_mutate_one(uint16_t n, const int8_t *types) {
  if (AmenTuring_rebuild_on(n, types)) {
    AmenTuring_repick_one(n, types);
    return;
  }
  uint16_t steps = n < AMEN_TURING_STEPS ? n : AMEN_TURING_STEPS;
  for (uint8_t tries = 0; tries < 8; tries++) {
    uint16_t k = (uint16_t)random_integer_in_range(0, steps - 1);
    uint8_t kind = AmenTuring_kind(k, AmenTuring_type(types, k, n));
    if (kind == AMEN_TURING_SAME || AmenTuring_kick(k, n, types) >= 0) {
      continue;
    }
    if (kind == AMEN_TURING_FAR) {
      amen_turing.salt[k] = (uint8_t)random_integer_in_range(1, 255);
    } else {
      amen_turing.near[k] =
          (uint8_t)((amen_turing.near[k] +
                     random_integer_in_range(1, AMEN_TURING_NEAR_KINDS - 1)) %
                    AMEN_TURING_NEAR_KINDS);
    }
    return;
  }
}

// Called from the timer for every loop step, before AmenTuring_slice. At
// the start of each pass it applies the attenuverter's mutation rate.
void AmenTuring_step(int32_t step, uint16_t n, const int8_t *types) {
  if (n == 0) return;
  int32_t i = AmenTuring_wrap(step, AmenTuring_loop(n));
  bool pass = i == 0 && amen_turing_step_last != 0;
  amen_turing_step_last = i;
  if (!pass || amen_turing_level == 0) return;
  if (AmenTuring_rebuild_on(n, types)) {
    // odd meters: more fills change each pass further right
    uint16_t spb = amen_turing_spb;
    uint16_t bars = AmenTuring_loop(n) / (spb * amen_turing_beats);
    uint16_t r = (uint16_t)(amen_turing_level - AMEN_TURING_REBUILD_FROM) *
                 AMEN_TURING_REPICK_MAX * bars /
                 (AMEN_TURING_LEVELS - AMEN_TURING_REBUILD_FROM);
    for (uint16_t j = 0; j < r; j++) AmenTuring_repick_one(n, types);
  }
  uint16_t m = amen_turing_mutation;
  while (m > 0) {
    uint16_t c = m > 100 ? 100 : m;
    m -= c;
    if (random_integer_in_range(0, 99) < (int)c) {
      AmenTuring_mutate_one(n, types);
    }
  }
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

// Amen attenuverter (0..1023, no CV): the distance from 12 o'clock sets the
// mutation rate. 12 o'clock (+-24) is locked; fully left or right is two
// mutations per pass.
void AmenTuring_atten(int16_t val) {
  int32_t d = val < 512 - 24   ? (512 - 24) - val
              : val > 512 + 24 ? val - (512 + 24)
                               : 0;
  int32_t m = d * 200 / (512 - 24);
  amen_turing_mutation = (uint8_t)(m > 200 ? 200 : m);
}

#endif  // INCLUDE_ECTOCORE
#endif  // AMEN_TURING_LIB
