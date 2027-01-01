// AMEN and BREAK by the phrase (Ectocore fork, 0.31.0, a test). See
// docs/fork/DESIGN.md, "AMEN and BREAK by the phrase".
//
// This file decides what a bar plays; lib/groove.h plays it. Both knobs read
// the loop's drum hits on a grid of 1/16 notes: the kick, snare and other
// markers the upload tool writes. Everything heard is decided a bar ahead, for
// its place in a 4-bar phrase.
//
// AMEN is a table: for every 1/16 of the bar, the 1/16 of the loop that plays.
//   - The tempo sets its pieces (0.31.2, the owner on 31 December 2026):
//     above GROOVE_FAST BPM half bars with some quarter bars, never shorter;
//     up to it quarter bars with some 1/8s (groove_map.unit, .fine). The cuts
//     are counted from the barline, and never finer than the file's slices: a
//     loop is only clean where its maker cut it (0.31.3, BS-28). Slices of 1/8
//     give it all its pieces; with half bars it moves half bars only.
//   - A theme (0.32.0, after the owner's Long Break) is a call of one bar, an
//     answer that begins the same and ends its own way, each changed once, the
//     call in threes, and two fills: bars made of pieces of mixed length, cut
//     where the bar's groups begin (groove_tile). Each is the best of many
//     tries (groove_judge): near the loop but not a bar of it, about its own
//     syncopation and density, no hit doubled or cut short at a cut, room at
//     the end of a call, a push at the end of an answer.
//   - The form (GroovePlan_form): chapters of 8 phrases with two themes, and a
//     rise and fall of energy below the knob's place. lib/groove.h goes from
//     chapter to chapter and has the next theme written in the background.
//   - The knob lets whole moves in, one after the other (GROOVE_L_*); turning
//     back takes the same ones away.
//   - Anchors stay whatever a theme does: a kick on the one, and the snares of
//     the loop's own backbeat (only the half-bar fill plays over those).
//   - Where a slice is tied to the one before (4 added to its tag in the .info
//     file) there is no cut (groove_tied).
//   - In bars the loop was not made in (a 4/4 loop in 7/8), every bar starts
//     with the start of one of the loop's bars, and if the bar's grouping
//     holds a three, its groups start as WITCHLETS plays them: the snare on
//     the backbeat group, kicks on the others.
//
// BREAK plays effects as notes: they fill the gap between one kick or snare
// and the next, and never take a kick's or a snare's place. Most are in the
// fill at the end of the phrase, fewer in bar 2, then bar 3, and bar 1 only
// far right. The rune says which effects there are; each has its part:
//   5, 13, 14  rolls (in threes, straight, pitched)
//   7          the last beat said again
//   12         a hit backwards, leading into the next one
//   10, 11     a line of toms down or up
//   9          a ghost note on the snare
//   4          a held note (time stretch)     15  tape stop into the one
//   8          half a bar of another loop (slice tunnel)
//   0-3, 6     one colour over the whole fill; the filter opens on the one
// Two repeats (5, 7, 13, 14) never follow each other, pitched ones and 1/64
// rolls come only past 2 o'clock, at most one pitched roll a bar (owner, 31
// December 2026).
//
// Integer maths, no heap. Main loop only. Model and sound: dev/fork-sim/
// groove.py runs this very file. Host test: test/groove.

#ifndef GROOVE_PLAN_LIB
#define GROOVE_PLAN_LIB 1
#ifdef INCLUDE_ECTOCORE

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GROOVE_16TH 48       // a 1/16 in ticks
#define GROOVE_LOOP_MAX 256  // the longest loop, in 1/16s (16 bars of 4/4)
#define GROOVE_BAR_MAX 64    // the longest bar, in 1/16s
#define GROOVE_PIECES 16  // the most pieces a bar is cut into
#define GROOVE_BARS 8     // bars of the loop an idea is compared with
#define GROOVE_TRIES 150
#define GROOVE_FAST 150  // BPM: above it AMEN plays no pieces of 1/8
#define GROOVE_EVENTS 48
#define GROOVE_FX 3
#define GROOVE_RUNS 12

// what a 1/16 of the loop holds
#define GROOVE_NONE 0
#define GROOVE_KICK 1
#define GROOVE_SNARE 2
#define GROOVE_OTHER 3

// AMEN levels (1-32) at which each move comes in
#define GROOVE_L_PICKUP 2       // bar 4 ends with a pick-up
#define GROOVE_L_PICKUP2 5      // bar 2 ends as the call does
#define GROOVE_L_CALL 8         // bar 2 is the call
#define GROOVE_L_ANSWER 11      // bar 4 answers it in its second half
#define GROOVE_L_THEME_B 13     // the third phrase has a theme of its own
#define GROOVE_L_ANSWER_ALL 15  // all of bar 4 is the answer
#define GROOVE_L_CALL2 18       // bar 3: the call again, changed once
#define GROOVE_L_FILL 20        // phrases 2 and 4 end with a fill
#define GROOVE_L_THREES 22      // phrase 3, bar 3: in threes, against the beat
#define GROOVE_L_BIGFILL 24     // phrase 4 ends with half a bar of fill
#define GROOVE_L_FIRST 27       // bar 1 joins in: call, answer, call, answer

// BREAK intensity (0-256) where the extreme versions begin: 2 o'clock
#define GROOVE_EXTREME 146

// an event's flags
#define GROOVE_REV 0x80   // plays backwards
#define GROOVE_NOTE 0x40  // a BREAK note: a slice boundary leaves it alone
#define GROOVE_FLAGS 0xC0

typedef struct {
  uint8_t slot;       // BREAK slot, or 255
  uint16_t from, to;  // ticks in the bar
} GrooveFx;

// one bar: jumps in the sample, in time order, and effects that are switched
typedef struct {
  volatile int32_t bar;  // the bar's number, or -1
  uint32_t key;          // what it was made from
  uint16_t ticks;        // the bar's length
  uint8_t n;
  int32_t phase[GROOVE_EVENTS];   // PCM bytes, on the event's own time
  uint16_t at[GROOVE_EVENTS];     // ticks in the bar
  uint8_t slice[GROOVE_EVENTS];   // the slice `phase` is in
  uint8_t pitch[GROOVE_EVENTS];   // semitones * 2 + 48 (retrig_pitch)
  uint8_t level[GROOVE_EVENTS];   // loudness, 0-32, with the flags above it
  GrooveFx fx[GROOVE_FX];
} GroovePlan;

// a bar's kicks and snares, a bit for each of its first 32 1/16s
typedef struct {
  uint32_t kick, snare;
} GrooveHits;

// the sample's hits and the meter
static struct {
  uint8_t kind[GROOVE_LOOP_MAX / 4];  // two bits per 1/16
  int8_t off[GROOVE_LOOP_MAX];        // how far its hit is from the grid, ticks
  uint8_t tied[GROOVE_LOOP_MAX / 8];  // a bit per 1/16: no cut just before it
  uint16_t len;                       // 1/16s in the loop, 0: not usable
  uint16_t st;                        // ticks per slice
  int32_t bpt;                        // bytes per tick, Q8
  int32_t bpf;                        // bytes per frame
  const SampleInfo *si;
  // the meter (GroovePlan_meter)
  uint8_t bar;     // 1/16s in the bar, 0: not usable
  uint8_t groups;  // and where each starts, with the bar's end after them
  uint8_t at[BREAK_BAR_GROUPS + 1];
  uint8_t backbeat;    // the group that takes the snare
  bool grouped;        // a group holds a three
  bool native;         // the loop is whole bars of this meter
  uint8_t bars;        // bars in the loop
  // AMEN's pieces, in 1/16s
  bool whole;    // slices longer than half a bar, or not 1, 2, 4 or 8 1/16s
  uint8_t grid;  // else: every cut is on a multiple of this, and on a slice
  uint8_t unit;  // its usual piece
  uint8_t fine;  // the short ones mixed in
  uint8_t least; // nothing is shorter
  uint8_t half, last;  // the bar's half and its last group, 1/16s
  uint32_t back;       // 1/16s (of the first 32) with a backbeat snare
  // the loop's bars, to write others by: their kicks and snares (the first 32
  // 1/16s), their usual syncopation (Q8) and how many hits a bar has (times 4)
  GrooveHits hits[GROOVE_BARS];
  int16_t sync;
  uint8_t density;
  bool one;  // most start with a kick
} groove_map;

// A bar as AMEN says it: pieces of the loop, one after the other.
typedef struct {
  uint8_t n;
  uint8_t at[GROOVE_PIECES];  // where in the bar each starts, 1/16s
  uint8_t s[GROOVE_PIECES];   // and in the loop
} GrooveSay;
enum {
  GROOVE_CALL,     // what the theme says
  GROOVE_ANSWER,   // begins the same, goes its own way, comes home
  GROOVE_CALL2,    // each changed once
  GROOVE_ANSWER2,
  GROOVE_FILL,     // the answer with a fill from the last group
  GROOVE_BIGFILL,  // and from half the bar
  GROOVE_THREES,   // the call in threes of 1/8s
  GROOVE_SAYS
};
typedef struct {
  GrooveSay say[GROOVE_SAYS];
  uint8_t by;  // slices longer than a bar: how far each moves
  uint8_t id;  // counts themes, so a plan knows which it was made from
  uint32_t seed;
} GrooveTheme;

// The form: chapters of 8 phrases (32 bars), fewer when the Amen attenuverter
// asks for more that is new. A chapter has two themes, and its second is the
// next one's first. Theme 0 is the one it began with, and comes back now and
// then. One more is written in the background, for the chapter after this.
#define GROOVE_THEMES 4
typedef struct {
  uint8_t a, b;     // the themes
  uint8_t phrases;  // 8, 4 or 2
  uint8_t form;     // which row of the form
  int32_t at;       // its first phrase (phrases since the bars began)
} GrooveChapter;
static GrooveTheme groove_theme[GROOVE_THEMES];
// Bars changed for their phrase (groove_again): a bar is planned a few times.
static struct {
  GrooveSay say;
  uint32_t key;  // 0: none
} groove_kept[3];
static uint8_t groove_kept_next;

// Is the tempo fast? 2 BPM of slack, so a clock at the edge does not flutter.
static bool groove_fast;
static bool GroovePlan_tempo(uint16_t bpm) {  // true: it changed
  bool fast = bpm > GROOVE_FAST - (groove_fast ? 2 : 0);
  if (fast == groove_fast) return false;
  groove_fast = fast;
  return true;
}

// --- a generator of its own, so a bar can be planned again just the same ---
static uint32_t groove_rng = 1;
static uint32_t groove_rand(uint32_t n) {  // 0 .. n-1
  groove_rng ^= groove_rng << 13;
  groove_rng ^= groove_rng >> 17;
  groove_rng ^= groove_rng << 5;
  return n ? (groove_rng >> 8) % n : 0;
}
static void groove_seed(uint32_t s) {
  s = (s ^ (s >> 16)) * 0x45d9f3bu;
  s = (s ^ (s >> 16)) * 0x45d9f3bu;
  s ^= s >> 16;
  groove_rng = s ? s : 1;
}

// --- the hit map -----------------------------------------------------------
static inline uint8_t groove_kind(uint32_t s) {
  if (s >= groove_map.len) s %= groove_map.len;
  return (groove_map.kind[s >> 2] >> ((s & 3) * 2)) & 3;
}
static inline bool groove_strong(uint32_t s) {
  uint8_t k = groove_kind(s);
  return k == GROOVE_KICK || k == GROOVE_SNARE;
}
static void groove_kind_set(uint32_t s, uint8_t k, int32_t off) {
  if (groove_kind(s) == k) return;  // (the first of two hits in a 1/16)
  groove_map.off[s] = (int8_t)off;
  uint8_t *b = &groove_map.kind[s >> 2];
  uint8_t sh = (uint8_t)((s & 3) * 2);
  *b = (uint8_t)((*b & ~(3u << sh)) | ((uint32_t)k << sh));
}

// Must the loop play on into 1/16 `s`? A slice's tag says so (0.32.0: 4 added to
// it) where the sound cannot be cut: the slice before and this one are one.
static inline bool groove_tied(uint32_t s) {
  if (s >= groove_map.len) s %= groove_map.len;
  return groove_map.tied[s >> 3] >> (s & 7) & 1;
}

// a marker's place in the loop, in ticks, or -1
static int32_t groove_marker(uint16_t m) {
  const SampleInfo *si = groove_map.si;
  int32_t b = (int32_t)m * 16 * groove_map.bpf;
  uint8_t lo = 0, hi = si->slice_num - 1;
  if (b < si->slice_start[0] || b >= si->slice_stop[hi]) return -1;
  while (lo < hi) {
    uint8_t mid = (uint8_t)((lo + hi + 1) / 2);
    if (si->slice_start[mid] <= b)
      lo = mid;
    else
      hi = mid - 1;
  }
  int32_t len = si->slice_stop[lo] - si->slice_start[lo];
  if (len <= 0) return -1;
  int32_t in = (int32_t)((int64_t)(b - si->slice_start[lo]) * groove_map.st / len);
  if (in > groove_map.st) in = groove_map.st;
  return lo * (int32_t)groove_map.st + in;
}

static uint8_t groove_lane_n(uint8_t lane) {
  const SampleInfo *si = groove_map.si;
  uint8_t n = lane == 0   ? si->transient_num_1
              : lane == 1 ? si->transient_num_2
                          : si->transient_num_3;
  if (si->transients == NULL || si->transients[lane] == NULL) return 0;
  return n > SAMPLEINFO_TRANSIENTS_MAX ? SAMPLEINFO_TRANSIENTS_MAX : n;
}

// How far the hit in 1/16 `s` is from the grid, in ticks (0 if none).
static inline int32_t groove_offset(uint32_t s) {
  return groove_map.off[s % groove_map.len];
}

// Read the sample's hits. False if it cannot be played by the phrase: slices
// that are not on the 1/16 grid, no kick or no snare marked, too long.
static bool GroovePlan_map(const SampleInfo *si) {
  groove_map.len = 0;
  groove_map.si = si;
  if (si == NULL || si->slice_num == 0 || si->splice_variable ||
      si->one_shot || si->transients == NULL)
    return false;
  uint32_t st = si->splice_trigger;
  if (st == 0 || (st % GROOVE_16TH != 0 && GROOVE_16TH % st != 0)) return false;
  uint32_t ticks = st * si->slice_num;
  if (ticks % GROOVE_16TH != 0) return false;
  uint32_t len = ticks / GROOVE_16TH;
  if (len < 8 || len > GROOVE_LOOP_MAX) return false;
  int32_t size = si->slice_stop[si->slice_num - 1] - si->slice_start[0];
  if (size <= 0) return false;
  groove_map.st = (uint16_t)st;
  groove_map.len = (uint16_t)len;
  groove_map.bpf = 2 * (si->num_channels + 1);
  groove_map.bpt = (int32_t)((int64_t)size * 256 / ticks);
  for (uint16_t i = 0; i < GROOVE_LOOP_MAX / 4; i++) groove_map.kind[i] = 0;
  for (uint16_t i = 0; i < GROOVE_LOOP_MAX; i++) groove_map.off[i] = 0;
  for (uint16_t i = 0; i < GROOVE_LOOP_MAX / 8; i++) groove_map.tied[i] = 0;
  for (uint16_t i = 0; si->slice_type != NULL && i < si->slice_num; i++) {
    uint32_t t = i * st, s = t / GROOVE_16TH;
    if (si->slice_type[i] > 3 && (si->slice_type[i] & 4) && t % GROOVE_16TH == 0)
      groove_map.tied[s >> 3] |= (uint8_t)(1 << (s & 7));
  }
  // snares last: a snare on a kick counts as a snare
  static const uint8_t lanes[3] = {2, 0, 1};
  for (uint8_t l = 0; l < 3; l++) {
    uint8_t lane = lanes[l];
    int32_t end = -1;
    for (uint8_t i = 0, n = groove_lane_n(lane); i < n; i++) {
      uint16_t m = si->transients[lane][i];
      if (m == 0 && i > 0) continue;
      int32_t t = groove_marker(m);
      if (t < 0) continue;
      if (t > end) end = t;
      uint32_t s = (uint32_t)(t + GROOVE_16TH / 2) / GROOVE_16TH;
      groove_kind_set(s % len, lane + 1, t - (int32_t)s * GROOVE_16TH);
    }
    // a full lane may have lost the hits of the loop's end: there the slices'
    // own tags say which start on a kick or a snare
    if (lane < 2 && groove_lane_n(lane) >= SAMPLEINFO_TRANSIENTS_MAX &&
        si->slice_type != NULL) {
      for (uint16_t i = 0; i < si->slice_num; i++) {
        int32_t t = i * (int32_t)st;
        if (t > end + GROOVE_16TH && t % GROOVE_16TH == 0 &&
            (si->slice_type[i] > 0 && (si->slice_type[i] & (1 << lane))))
          groove_kind_set((uint32_t)(t / GROOVE_16TH), lane + 1, 0);
      }
    }
  }
  bool kick = false, snare = false;
  for (uint16_t s = 0; s < len; s++) {
    kick |= groove_kind(s) == GROOVE_KICK;
    snare |= groove_kind(s) == GROOVE_SNARE;
  }
  if (kick && snare) return true;
  groove_map.len = 0;
  return false;
}

// Where 1/16-grid position `t` (ticks into the loop) is in the file.
static int32_t groove_phase(int32_t t, uint8_t *slice) {
  const SampleInfo *si = groove_map.si;
  int32_t loop = groove_map.len * GROOVE_16TH;
  t %= loop;
  if (t < 0) t += loop;
  int32_t i = t / groove_map.st, in = t % groove_map.st;
  *slice = (uint8_t)i;
  int32_t len = si->slice_stop[i] - si->slice_start[i];
  int32_t b = si->slice_start[i] + (int32_t)((int64_t)len * in / groove_map.st);
  return b - b % groove_map.bpf;
}

// --- the bar ---------------------------------------------------------------
// How heavy a place in the bar is: the one 5, group starts 4, the 1/8s in a
// group 2, between them 0.
static uint8_t groove_weight(uint8_t p) {
  if (p == 0) return 5;
  uint8_t g = groove_map.groups - 1;
  while (g > 0 && p < groove_map.at[g]) g--;
  if (p == groove_map.at[g]) return 4;
  return (p - groove_map.at[g]) % 2 == 0 ? 2 : 0;
}

// the group start nearest to num/16 of the bar, never the one
static uint8_t groove_part(uint8_t num) {
  int32_t want = groove_map.bar * num, best = 1 << 20;
  uint8_t at = groove_map.bar / 2;
  for (uint8_t g = 1; g < groove_map.groups; g++) {
    int32_t d = groove_map.at[g] * 16 - want;
    if (d < 0) d = -d;
    if (d < best) best = d, at = groove_map.at[g];
  }
  return at;
}

// the 1/8 (or whole slice) that starts on `kind` nearest 1/16 `s`, looking back
// first, or -1. Not one that is tied, and (`z` 1/16s long) ends where it can.
static int32_t groove_near(uint32_t s, uint8_t kind, uint8_t z) {
  uint16_t n = groove_map.len;
  s %= n;
  for (uint16_t d = 0; d <= n / 2; d += groove_map.whole ? groove_map.unit : groove_map.grid) {
    uint16_t a = (uint16_t)((s + n - d) % n), b = (uint16_t)((s + d) % n);
    if (groove_kind(a) == kind && !groove_tied(a) && !groove_tied(a + z)) return a;
    if (groove_kind(b) == kind && !groove_tied(b) && !groove_tied(b + z)) return b;
  }
  return -1;
}

// Is there a cut in the bar `out`, or after it, where the loop is tied?
static bool groove_torn(const uint16_t *out) {
  uint16_t n = groove_map.len;
  for (uint8_t p = 1; p < groove_map.bar; p++)
    if (out[p] != (out[p - 1] + 1) % n &&
        (groove_tied(out[p]) || groove_tied((uint32_t)out[p - 1] + 1)))
      return true;
  return groove_tied((uint32_t)out[groove_map.bar - 1] + 1);
}

// Bar `b` of the loop as AMEN starts from it. With whole slices, every bar
// starts with one, or (slices longer than a bar) goes on with one. In a meter
// the loop was not made in, one it can be cut out of (the next, if `b` cannot).
static void groove_own(uint16_t b, uint16_t *out) {
  uint16_t n = groove_map.len;
  uint8_t bar = groove_map.bar, u = groove_map.whole ? groove_map.unit : groove_map.grid;
  uint8_t step = groove_map.native ? bar : u > 16 ? u : 16;
  // first with this bar's accents, then as it is, then at any price
  for (uint8_t t = 0, bars = groove_map.native ? 0 : groove_map.bars; t <= 2 * bars; t++) {
    uint16_t from = (uint16_t)((b + t) % groove_map.bars * step);
    if (!groove_map.native) from -= from % u;
    for (uint8_t p = 0; p < bar; p++) out[p] = (from + p) % n;
    if (groove_map.native) return;
    // its accents move to this bar's
    for (uint8_t g = 0; g < groove_map.groups && t < bars; g++) {
      if (g > 0 && !groove_map.grouped) break;
      uint8_t a = groove_map.at[g], z = groove_map.at[g + 1];
      uint8_t want = g == groove_map.backbeat ? GROOVE_SNARE : GROOVE_KICK;
      if (a % u != 0 || groove_kind(out[a]) == want) continue;
      if (!groove_map.whole && z - a < groove_map.least) {
        if (g > 0) continue;
        z = (uint8_t)((groove_map.least + u - 1) / u * u);
      }
      if (z % u != 0) z = (uint8_t)(z + u - z % u);  // whole slices
      if (z > bar || bar - z < groove_map.least) z = bar;
      int32_t s = groove_near(out[a], want, z - a);
      if (s < 0) continue;
      for (uint8_t p = a; p < z; p++) out[p] = (uint16_t)((s + p - a) % n);
    }
    if (!groove_torn(out)) return;
  }
}

// How long AMEN's pieces are in this bar at this tempo.
static void groove_pieces(void) {
  uint8_t n = groove_map.bar;
  uint16_t st = groove_map.st / GROOVE_16TH;
  groove_map.whole = st > 8 || (st & (st - 1)) != 0 ||
                     (st == 0 ? 0 : groove_map.st % GROOVE_16TH != 0);
  groove_map.grid = st > 2 ? (uint8_t)st : 2;
  if (groove_map.whole) {
    // (a slice of 256 1/16s is a loop of one slice: nothing to move)
    groove_map.unit = groove_map.fine = (uint8_t)(st > 255 ? 255 : st);
    groove_map.least = 1;
    groove_map.native = (groove_map.len % n == 0 || groove_map.len < 16) &&
                        (n % st == 0 || st % n == 0);
    return;
  }
  uint8_t cell = st > 1 ? (uint8_t)st : 1;
  groove_map.native = (groove_map.len % n == 0 && n % cell == 0) || groove_map.len < 16;
  bool threes = groove_map.native && cell <= 2 && n % 6 == 0;  // 6/8, 9/8, 12/8
  for (uint8_t g = 0; g <= groove_map.groups; g++)
    threes &= groove_map.at[g] == g * 6;
  groove_map.unit = threes ? 6 : groove_fast && n >= 12 ? 8 : 4;
  groove_map.fine = !groove_fast ? 2 : threes ? 6 : 4;
  groove_map.least = !groove_fast ? 2 : n & 1 ? 3 : 4;
  if (groove_map.unit < cell) groove_map.unit = cell;
  if (groove_map.fine < cell) groove_map.fine = cell;
}

// syncopation of a bar, Q8: hits followed by a heavier place left empty
static int32_t groove_sync(const uint8_t *kinds) {
  int32_t t = 0, n = 0;
  uint8_t bar = groove_map.bar;
  for (uint8_t p = 0; p < bar; p++) {
    if (kinds[p] != GROOVE_KICK && kinds[p] != GROOVE_SNARE) continue;
    n++;
    uint8_t w = groove_weight(p);
    for (uint8_t q = p + 1; q < bar; q++) {
      if (kinds[q] == GROOVE_KICK || kinds[q] == GROOVE_SNARE) break;
      uint8_t v = groove_weight(q);
      if (v > w) {
        t += v - w;
        break;
      }
    }
  }
  return n ? t * 512 / (n * 5) : 0;
}

// The meter in force (lib/break_bar.h). False: a bar that is not whole 1/16s
// (/3 and /6), or shorter than 5 or longer than 64 of them. Call after
// GroovePlan_map and GroovePlan_tempo, and again when either changes. `out`: room for GROOVE_BAR_MAX.
static bool GroovePlan_meter(uint16_t *out) {
  int32_t bar = break_bar_ticks();
  groove_map.bar = 0;
  for (uint8_t i = 0; i < 3; i++) groove_kept[i].key = 0;
  if (groove_map.len == 0 || bar % GROOVE_16TH != 0) return false;
  int32_t n = bar / GROOVE_16TH;
  if (n < 5 || n > GROOVE_BAR_MAX) return false;
  uint8_t groups = break_bar_group_n;
  if (groups < 1 || groups > BREAK_BAR_GROUPS) return false;
  for (uint8_t g = 0; g < groups; g++) {
    if (break_bar_group_at[g] % GROOVE_16TH != 0) return false;
    groove_map.at[g] = (uint8_t)(break_bar_group_at[g] / GROOVE_16TH);
  }
  groove_map.at[groups] = (uint8_t)n;
  groove_map.groups = groups;
  groove_map.grouped = break_bar_grouped;
  // WITCHLETS: the last of three groups, else the second (every second one)
  groove_map.backbeat = groups == 3 ? 2 : groups > 1 ? 1 : 255;
  groove_map.bar = (uint8_t)n;
  groove_pieces();
  uint16_t bars = groove_map.len / (groove_map.native ? n
                                    : groove_map.unit > 16 ? groove_map.unit
                                                           : 16);
  groove_map.bars = (uint8_t)(bars < 1 ? 1 : bars);
  groove_map.half = groove_part(8);
  groove_map.last = groove_part(12);
  if (n - groove_map.last > 8) groove_map.last = (uint8_t)(n - 4);
  groove_map.back = 0;
  uint8_t snares[32] = {0}, kinds[GROOVE_BAR_MAX], ones = 0;
  int32_t sync = 0, hits = 0;
  for (uint8_t b = 0; b < groove_map.bars; b++) {
    groove_own(b, out);
    GrooveHits h = {0, 0};
    for (uint8_t p = 0; p < n; p++) {
      kinds[p] = groove_kind(out[p]);
      if (p >= 32) continue;
      if (kinds[p] == GROOVE_KICK) h.kick |= 1u << p, hits++;
      if (kinds[p] == GROOVE_SNARE) h.snare |= 1u << p, hits++, snares[p]++;
    }
    ones += h.kick & 1;
    sync += groove_sync(kinds);
    if (b < GROOVE_BARS) groove_map.hits[b] = h;
  }
  groove_map.one = ones * 2 >= groove_map.bars;
  groove_map.sync = (int16_t)(sync / groove_map.bars);
  groove_map.density = (uint8_t)(hits * 4 / groove_map.bars);
  for (uint8_t p = 1; p < n && p < 32; p++)
    if (groove_weight(p) >= 4 && snares[p] * 2 >= groove_map.bars)
      groove_map.back |= 1u << p;
  return true;
}

// --- AMEN ------------------------------------------------------------------
// a random place to cut that starts on `kind` (any, if there is none)
static uint8_t groove_pick_at(uint8_t kind) {
  uint16_t n = groove_map.len / groove_map.grid, c = (uint16_t)groove_rand(n);
  for (uint16_t d = 0; d < n; d++, c = (uint16_t)((c + 1) % n))
    if (groove_kind(c * groove_map.grid) == kind && !groove_tied(c * groove_map.grid)) break;
  return (uint8_t)(c * groove_map.grid);
}
// a random 1/16 of the loop that holds `kind` (0: a kick or a snare)
static uint8_t groove_pick(uint8_t kind) {
  uint16_t n = groove_map.len, s = (uint16_t)groove_rand(n);
  for (uint16_t d = 0; d < n; d++, s = (uint16_t)((s + 1) % n))
    if (kind == 0 ? groove_strong(s) : groove_kind(s) == kind) break;
  return (uint8_t)s;
}

// How long a hit's piece may be is the tempo's (groove_pieces); where pieces
// begin is the bar's: on its groups, and on the 1/8s between them when it is
// slow. `w` gets a random cut of the bar from place `keep` on.
static void groove_tile(GrooveSay *w, uint8_t keep, bool threes) {
  uint8_t bar = groove_map.bar, g = groove_map.grid, least = groove_map.least;
  uint8_t u = groove_map.unit, from = keep;
  if (w->n == 0 || w->at[w->n - 1] != keep) w->at[w->n++] = keep;
  for (uint8_t p = (uint8_t)(keep + g); p < bar && w->n < GROOVE_PIECES; p += g) {
    uint8_t len = p - from, left = bar - p, heavy = groove_weight(p) >= 4;
    if (len < least || left < least) continue;
    uint8_t chance;
    if (groove_map.whole)
      chance = 255;
    else if (threes)
      chance = len == 6 ? 255 : 0;
    else if (heavy)
      chance = len >= u ? 225 : groove_fast ? 64 : 90;
    else  // inside a group: short pieces, or a group that is not 1/4s
      chance = groove_map.fine > 2 || g > 2 ? (len >= u && g > 4 ? 225 : 0)
               : len >= u                   ? 60
                                            : 24;
    // a long bar: what is left has to fit in the pieces that are left
    if (left > (GROOVE_PIECES - w->n) * u && len >= u) chance = 255;
    if (groove_rand(255) >= chance) continue;
    w->at[w->n++] = from = p;
  }
}

static inline uint8_t groove_end(const GrooveSay *w, uint8_t i) {
  return i + 1 < w->n ? w->at[i + 1] : groove_map.bar;
}

// Something for the piece at place `p`, `i`th of the bar: mostly what another
// bar has there, else a piece of this bar again, or one from anywhere that
// starts with the right drum.
static uint8_t groove_find(const GrooveSay *w, uint8_t i) {
  uint8_t p = w->at[i], r = (uint8_t)groove_rand(8);
  bool back = p < 32 && (groove_map.back >> p & 1);
  if (i > 0 && r < 2) return w->s[groove_rand(i)];
  if (groove_map.native && r < 6)
    return (uint8_t)((groove_rand(groove_map.bars) * groove_map.bar + p) % groove_map.len);
  uint8_t kind = p == 0                 ? GROOVE_KICK
                 : back                 ? GROOVE_SNARE
                 : groove_rand(3) == 0  ? GROOVE_SNARE
                                        : GROOVE_KICK;
  return groove_pick_at(kind);
}

// What a bar says: its kicks and snares, and each 1/16 into `c`.
static GrooveHits groove_hits(const GrooveSay *w, uint8_t *c) {
  GrooveHits h = {0, 0};
  for (uint8_t i = 0; i < w->n; i++)
    for (uint8_t p = w->at[i], z = groove_end(w, i), k = 0; p < z; p++, k++) {
      c[p] = groove_kind((uint32_t)w->s[i] + k);
      if (p < 32 && c[p] == GROOVE_KICK) h.kick |= 1u << p;
      if (p < 32 && c[p] == GROOVE_SNARE) h.snare |= 1u << p;
    }
  return h;
}
static uint8_t groove_count(uint32_t x) {
  uint8_t n = 0;
  for (; x; x &= x - 1) n++;
  return n;
}
static inline uint8_t groove_differ(GrooveHits a, GrooveHits b) {
  return groove_count((a.kick ^ b.kick) | (a.snare ^ b.snare));
}

// What a bar is written for.
typedef struct {
  const GrooveSay *to;  // the bar it answers, contrasts with or comes from
  uint8_t keep;         // as `to` up to this place
  uint8_t far;          // how many 1/16s differ from the nearest bar of the loop
  uint8_t away;         // and from `to`, at least
  int16_t sync;         // syncopation, against the loop's own (Q8)
  int8_t end;           // 1: pushes into the next bar, -1: leaves room there
  bool threes, fill;
} GrooveAim;

// What the theme being written, and the one beside it, say already. A bar that
// says the same again is no answer and no second theme.
#define GROOVE_SAME 18
static GrooveHits groove_said[2 * GROOVE_SAYS];
static uint8_t groove_said_n;
static void groove_heard(const GrooveSay *say, uint8_t n) {
  uint8_t c[GROOVE_BAR_MAX];
  for (uint8_t i = 0; i < n && groove_said_n < 2 * GROOVE_SAYS; i++)
    groove_said[groove_said_n++] = groove_hits(&say[i], c);
}

// How good a bar is for `aim`; less than -900: it cannot be played.
static int32_t groove_judge(const GrooveSay *w, const GrooveAim *aim) {
  uint8_t c[GROOVE_BAR_MAX], bar = groove_map.bar;
  int32_t score = 0;
  GrooveHits h = groove_hits(w, c);
  // what stays: the kick on the one, the backbeat (not under a fill)
  if (groove_map.one && c[0] != GROOVE_KICK) score -= 400;
  uint32_t back = groove_map.back;
  if (aim->fill && aim->keep < 32) back &= (1u << aim->keep) - 1;
  back &= ~h.snare;
  for (uint8_t i = 0; back && aim->end > 0 && groove_map.native && i < w->n; i++)
    // the loop's own late snare, in its own place, may end an answer
    if (w->at[i] >= groove_map.half && w->at[i] < 32 && w->s[i] % bar == w->at[i])
      for (uint8_t p = w->at[i], z = groove_end(w, i); p < z && p < 32; p++)
        if (back >> p & 1) back &= ~(1u << p), score -= 40;
  score -= 400 * groove_count(back);
  // the nearest bar of the loop
  uint8_t near = 255;
  for (uint8_t b = 0; b < groove_map.bars && b < GROOVE_BARS; b++) {
    uint8_t d = groove_differ(h, groove_map.hits[b]);
    if (d < near) near = d;
  }
  int32_t d = near - aim->far;
  score -= d < 0 ? -d * 70 : d * 55;
  d = groove_sync(c) - groove_map.sync - aim->sync;
  score -= (d < 0 ? -d : d) * 3 / 2;
  // as many kicks and snares as the loop plays, more in a fill
  d = (groove_count(h.kick | h.snare) - aim->fill) * 4 - groove_map.density;
  score -= (d < 0 ? -d : d) * (aim->fill ? 4 : 9);
  // snares on heavy places that are not the backbeat blur it
  for (uint8_t p = 0; p < bar && p < 32; p++)
    if ((h.snare >> p & 1) && groove_weight(p) >= 4 &&
        !(groove_map.back >> p & 1) && !(aim->fill && p >= aim->keep))
      score -= 90;
  // the cuts: each starts on a hit, and cuts none short
  bool plain = groove_map.native;
  uint8_t cuts = 0, brief = 0;
  for (uint8_t i = 0; i < w->n; i++) {
    uint8_t p = w->at[i], z = groove_end(w, i) - p;
    if (groove_map.native && w->s[i] % bar != p) plain = false;
    if (i > 0 && w->s[i] == (w->s[i - 1] + p - w->at[i - 1]) % groove_map.len)
      continue;
    if (i > 0) plain = false;
    cuts++;
    if (groove_tied(w->s[i])) score -= 400;
    if (i > 0 && groove_tied((uint32_t)w->s[i - 1] + p - w->at[i - 1])) score -= 400;
    if (z <= groove_map.fine && groove_map.fine < groove_map.unit) brief += z;
    if (c[p] == GROOVE_NONE) score -= 260;
    if (c[p] == GROOVE_OTHER) score -= 50;
    if (i == 0) continue;
    bool was = c[p - 1] == GROOVE_KICK || c[p - 1] == GROOVE_SNARE;
    if (was && c[p - 1] == c[p]) score -= 160;  // a flam nobody played
    if (was) score -= 40;
    if (w->s[i] == w->s[i - 1]) score -= aim->fill ? 0 : 130;
  }
  if (groove_tied((uint32_t)w->s[w->n - 1] + bar - w->at[w->n - 1])) score -= 400;
  if (plain) score -= 1000;  // a bar of the loop is no idea
  score -= (cuts > 2 ? cuts - 2 : 0) * 35;
  // most of a bar is long pieces, of an answer at least half
  if (brief * (aim->end > 0 ? 2 : 8) > bar * (aim->end > 0 ? 1 : 3)) score -= 300;
  // how it ends
  if (aim->end != 0) {
    uint8_t n = 0;
    for (uint8_t p = bar - (bar > 8 ? 3 : 2); p < bar; p++)
      n += c[p] == GROOVE_KICK || c[p] == GROOVE_SNARE;
    score += aim->end * (n > 2 ? 2 : n) * 55;
  }
  if (aim->to != NULL) {
    uint8_t x[GROOVE_BAR_MAX];
    d = aim->away - (int32_t)groove_differ(h, groove_hits(aim->to, x));
    if (d > 0) score -= d * 90;
  }
  uint32_t one = groove_map.half < 32 ? (1u << groove_map.half) - 1 : 0xFFFFFFFFu;
  bool again = false;
  for (uint8_t i = 0; i < groove_said_n; i++) {
    uint32_t x = (groove_said[i].kick ^ h.kick) | (groove_said[i].snare ^ h.snare);
    again |= x == 0;
    if ((x & one) == 0) score -= GROOVE_SAME;  // the same half again
    if ((x & ~one) == 0) score -= GROOVE_SAME;
  }
  if (again) score -= 250;
  return score;
}

// The best of `tries` bars for `aim`, into `out` (not `aim->to`).
static void groove_write(GrooveSay *out, const GrooveAim *aim, uint16_t tries) {
  int32_t top = INT32_MIN;
  uint8_t g = groove_map.grid, keep = (uint8_t)((aim->keep + g - 1) / g * g);
  if (keep >= groove_map.bar || groove_map.bar - keep < groove_map.least) keep = 0;
  if (groove_map.bar > 24) tries = (uint16_t)(tries * 24 / groove_map.bar);  // (slower)
  for (uint16_t t = 0; t < tries; t++) {
    GrooveSay w;
    w.n = 0;
    if (keep > 0)
      for (; w.n < aim->to->n && aim->to->at[w.n] < keep && w.n < GROOVE_PIECES - 1; w.n++)
        w.at[w.n] = aim->to->at[w.n], w.s[w.n] = aim->to->s[w.n];
    uint8_t first = w.n;
    groove_tile(&w, keep, aim->threes);
    for (uint8_t i = first; i < w.n; i++) w.s[i] = groove_find(&w, i);
    int32_t score = groove_judge(&w, aim) + (int32_t)groove_rand(100);
    if (score > top) top = score, *out = w;
  }
}

// One change that can be heard, at place `from` or later: another piece in one
// place, a long piece cut in two, two pieces made one, or the first half said
// twice. The best of a few.
static void groove_change(const GrooveSay *q, GrooveSay *out, int8_t end, uint8_t from,
                          bool fill) {
  GrooveAim aim = {.to = q, .keep = from, .far = 3, .away = 2, .end = end, .fill = fill};
  int32_t top = -900;
  uint8_t half = groove_map.half, g = groove_map.grid, bar = groove_map.bar, a = 0;
  while (a + 1 < q->n && q->at[a] < from) a++;
  *out = *q;
  for (uint8_t t = 0; t < 32; t++) {
    GrooveSay w = *q;
    uint8_t i = (uint8_t)(a + groove_rand(w.n - a)), kind = (uint8_t)groove_rand(5);
    if (kind <= 1) {
      w.s[i] = groove_find(&w, i);
    } else if (kind == 2) {
      uint8_t z = groove_end(&w, i) - w.at[i], m = (uint8_t)(z / 2 / g * g);
      uint8_t p = (uint8_t)(w.at[i] + m);
      if (w.n >= GROOVE_PIECES || m < groove_map.fine || z - m < groove_map.fine ||
          (groove_fast && groove_weight(p) < 4))
        continue;
      for (uint8_t j = w.n++; j > i + 1; j--) w.at[j] = w.at[j - 1], w.s[j] = w.s[j - 1];
      w.at[i + 1] = p;
      w.s[i + 1] = groove_find(&w, i + 1);
    } else if (kind == 3) {
      if (i == 0 || i == a) continue;
      for (w.n--; i < w.n; i++) w.at[i] = w.at[i + 1], w.s[i] = w.s[i + 1];
    } else {
      uint8_t n = 0;
      while (n < w.n && w.at[n] < half) n++;
      if (from > 0 || half % g != 0 || n == 0 || 2 * n > GROOVE_PIECES) continue;
      w.n = n;
      for (uint8_t j = 0; j < n && half + w.at[j] + groove_map.least <= bar; j++)
        w.at[w.n] = half + w.at[j], w.s[w.n++] = w.s[j];
    }
    int32_t score = groove_judge(&w, &aim) + (int32_t)groove_rand(160);
    bool same = w.n == q->n;
    for (uint8_t j = 0; same && j < w.n; j++) same = w.at[j] == q->at[j] && w.s[j] == q->s[j];
    if (!same && score > top) top = score, *out = w;
  }
}

static bool groove_held(uint8_t p, const uint16_t *own) {
  uint8_t k = groove_kind(own[p]);
  return p == 0 ? k == GROOVE_KICK
                : k == GROOVE_SNARE && p < 32 && (groove_map.back >> p & 1);
}

// Write a theme, one bar at a time (a few ms each, so the main loop goes on).
// `unlike`: the theme beside it, or NULL. Call with step 0, 1, ... until true.
static bool GroovePlan_theme(GrooveTheme *t, const GrooveTheme *unlike,
                             uint32_t seed, uint8_t step) {
  groove_seed(seed + step * 7919u);
  t->seed = seed;
  if (groove_map.unit > groove_map.bar && groove_map.whole) {
    t->by = (uint8_t)groove_rand(256);
    return true;
  }
  GrooveSay *say = t->say, *w = &say[step];
  groove_said_n = 0;
  groove_heard(say, step);
  if (unlike) groove_heard(unlike->say, GROOVE_FILL);
  uint8_t half = groove_map.half;
  GrooveAim aim;
  switch (step) {
    case GROOVE_CALL:
      // a second theme is another rhythm, and further from the loop
      aim = (GrooveAim){.to = unlike ? &unlike->say[GROOVE_CALL] : NULL, .far = unlike ? 3 : 2,
                        .away = 4, .sync = unlike ? 45 : 15, .end = -1};
      groove_write(w, &aim, GROOVE_TRIES);
      break;
    case GROOVE_ANSWER:
      aim = (GrooveAim){.to = &say[GROOVE_CALL], .keep = half, .far = 3, .away = 2,
                        .sync = -10, .end = 1};
      groove_write(w, &aim, GROOVE_TRIES / 2);
      break;
    case GROOVE_CALL2:
      groove_change(&say[GROOVE_CALL], w, -1, 0, false);
      break;
    case GROOVE_ANSWER2:
      groove_change(&say[GROOVE_ANSWER], w, 1, 0, false);
      break;
    case GROOVE_FILL:
    case GROOVE_BIGFILL: {
      bool big = step == GROOVE_BIGFILL;
      aim = (GrooveAim){.to = &say[big ? GROOVE_ANSWER : GROOVE_ANSWER2],
                        .keep = big ? half : groove_map.last, .far = big ? 5 : 4,
                        .away = big ? 3 : 1, .sync = 20, .end = 1, .fill = true};
      groove_write(w, &aim, GROOVE_TRIES / 3);
      break;
    }
    default:
      *w = say[GROOVE_CALL2];
      if (groove_map.whole || groove_map.grid > 2 || groove_map.bar < 10) break;
      aim = (GrooveAim){.to = &say[GROOVE_CALL], .far = 4, .away = 1, .sync = 60, .threes = true};
      groove_write(w, &aim, GROOVE_TRIES / 2);
  }
  return step + 1 >= GROOVE_SAYS;
}

// What a bar of the form plays: its theme, and how far AMEN goes in it. The
// energy rises and falls below where the knob is, so a peak has something to
// stand out from.
typedef struct {
  const GrooveTheme *t;
  uint8_t level;
  uint8_t role;   // the bar's place in its phrase, 0-3
  uint8_t close;  // the phrase ends: 0 open, 1 with a fill, 2 with a big one
  bool held;      // it says the call, the call changed, the call, the answer
  uint8_t turn;   // how often this theme has been heard in the chapter
} GrooveBar;
static GrooveBar GroovePlan_form(const GrooveChapter *c, int32_t phrase, uint8_t role,
                                 uint8_t level) {
  static const char forms[][9] = {"AABABBMM", "ABABAAMB", "AABBAMBM", "AABM", "ABAM", "AM", "BM"};
  static const int8_t arcs[][8] = {{-8, -3, -2, 0, -7, -3, -1, 0}, {-6, -3, -8, -2, -4, 0, -1, 0},
                                   {-7, -4, -2, 0, -9, -2, -3, 0}, {-6, -3, -1, 0}, {-7, -2, -4, 0},
                                   {-5, 0}, {-3, 0}};
  // (a slice longer than a bar goes on into the next one, so there the theme and
  // the level stay as they are)
  if (groove_map.unit > groove_map.bar && groove_map.whole)
    return (GrooveBar){&groove_theme[0], level, role, 0, false, 0};
  uint8_t n = c->phrases, row = n == 8 ? c->form % 3 : n == 4 ? 3 + c->form % 2 : 5 + c->form % 2;
  int32_t f = phrase - c->at;
  f = f < 0 ? n - 1 - (-f - 1) % n : f % n;
  char theme = forms[row][f];
  // the themes meet: one calls, the other answers
  if (level < GROOVE_L_THEME_B) theme = 'A';
  if (theme == 'M') theme = role == 1 || role == 2 ? 'B' : 'A';
  int32_t l = level + arcs[row][f] * level / 32;
  uint8_t turn = 0;
  for (int32_t k = 0; k < f; k++) turn += level < GROOVE_L_THEME_B || forms[row][k] == theme || forms[row][k] == 'M';
  return (GrooveBar){&groove_theme[theme == 'B' ? c->b : c->a], (uint8_t)(level && l < 1 ? 1 : l), role,
                     (uint8_t)(f == n - 1 ? 2 : f & 1),
                     (f + row) % 3 == 2, turn};
}

// `z` 1/16s from 1/16 `s` of the loop at place `p` of the bar. With `own`, not
// if a kick or snare that stays would be lost: false, and nothing changes.
static bool groove_put(uint16_t *cur, const uint16_t *own, uint16_t s, uint8_t p,
                       uint8_t z) {
  for (uint8_t i = 0; own != NULL && i < z; i++)
    if (groove_held(p + i, own) &&
        groove_kind((uint32_t)s + i) != groove_kind(own[p + i]))
      return false;
  for (uint8_t i = 0; i < z; i++) cur[p + i] = (uint16_t)((s + i) % groove_map.len);
  return true;
}

// The pieces of `w` that start at place `from` or later (at least its last
// one) over `cur`. Where a piece cannot go, the loop plays on; `free`: from
// that place on it can go anywhere.
static void groove_lay(uint16_t *cur, const uint16_t *own, const GrooveSay *w,
                       uint8_t from, uint8_t free) {
  for (uint8_t i = 0; i < w->n; i++) {
    uint8_t p = w->at[i], z = groove_end(w, i) - p;
    if (p < from && i + 1 < w->n) continue;
    if (!groove_put(cur, p >= free ? NULL : own, w->s[i], p, z))
      for (uint8_t x = p; x < p + z; x++) cur[x] = own[x];
  }
}

// Nothing AMEN plays is shorter than `least`, and no cut is where the loop is
// tied: there the piece before plays on, or a short one is made longer; or the
// bar stays the loop's own.
static void groove_smooth(uint16_t *cur, const uint16_t *own) {
  uint8_t bar = groove_map.bar, least = groove_map.least, g = groove_map.grid;
  uint8_t far = (uint8_t)((least + g - 1) / g * g);
  uint16_t n = groove_map.len;
  for (uint8_t a = 0, b; a < bar; a = b) {
    for (b = a + 1; b < bar && cur[b] == (cur[b - 1] + 1) % n; b++) {
    }
    bool tied = groove_tied(cur[a]) || (a > 0 && groove_tied((uint32_t)cur[a - 1] + 1));
    if (!tied && (b - a >= least || (a == 0 && b == bar))) continue;
    if (a > 0 && groove_put(cur, cur, (uint16_t)((cur[a - 1] + 1) % n), a, b - a)) {
      while (b < bar && cur[b] == (cur[b - 1] + 1) % n) b++;
      continue;
    }
    if (!tied && b < bar && a + far <= bar && groove_put(cur, cur, cur[a], a, far)) {
      b = a + far;
      while (b < bar && cur[b] == (cur[b - 1] + 1) % n) b++;
      continue;
    }
    for (uint8_t p = 0; p < bar; p++) cur[p] = own[p];
    return;
  }
  // (unless the loop's own bar cannot be left either)
  if (groove_tied((uint32_t)cur[bar - 1] + 1) && !groove_tied((uint32_t)own[bar - 1] + 1))
    for (uint8_t p = 0; p < bar; p++) cur[p] = own[p];
}

// slices longer than a bar: every fourth changes places with another, then
// every second, then all but the first of four, then all
static void groove_long(const GrooveBar *b, const uint16_t *own, uint16_t *cur) {
  uint8_t u = groove_map.unit, level = b->level;
  uint16_t n = groove_map.len / u;
  if (n < 4) return;
  uint16_t by = (uint16_t)(2 * (1 + b->t->by % (n / 2 - 1)));
  for (uint8_t p = 0; p < groove_map.bar; p++) {
    uint16_t c = own[p] / u, to = (uint16_t)((c + by) % n);
    bool on = level >= GROOVE_L_FIRST   ? true
              : level >= GROOVE_L_CALL2 ? c % 4 != 0
              : level >= GROOVE_L_CALL  ? c % 2 == 1
                                        : c % 4 == 3;
    if (on && level >= GROOVE_L_PICKUP &&
        groove_kind((uint32_t)c * u) == groove_kind((uint32_t)to * u))
      cur[p] = (uint16_t)(to * u + own[p] % u);
  }
}

// Bar `say` of a theme as it is heard the `turn`th time: the call comes back as
// it was, and of everything else one thing has changed.
static const GrooveSay *groove_again(const GrooveTheme *t, uint8_t say, uint8_t from,
                                     uint8_t turn) {
  if (turn == 0 || say == GROOVE_THREES) return &t->say[say];
  uint32_t key = (uint32_t)t->id << 24 | (uint32_t)from << 16 | (uint32_t)turn << 8 | (say + 1u);
  for (uint8_t i = 0; i < 3; i++)
    if (groove_kept[i].key == key) return &groove_kept[i].say;
  uint8_t i = groove_kept_next;
  groove_kept_next = (uint8_t)((i + 1) % 3);
  groove_seed(key ^ t->seed);
  groove_said_n = 0;
  groove_heard(t->say, GROOVE_FILL);
  bool fill = say == GROOVE_FILL || say == GROOVE_BIGFILL;
  uint8_t first = say == GROOVE_FILL ? groove_map.last : say == GROOVE_BIGFILL ? groove_map.half : 0;
  groove_change(&t->say[say], &groove_kept[i].say, say == GROOVE_CALL2 || say == GROOVE_CALL ? -1 : 1,
                from > first ? from : first, fill);
  groove_kept[i].key = key;
  return &groove_kept[i].say;
}

// What each 1/16 plays; `own` is the bar as the loop has it.
static void GroovePlan_amen(const GrooveBar *b, const uint16_t *own, uint16_t *cur) {
  for (uint8_t p = 0; p < groove_map.bar; p++) cur[p] = own[p];
  uint8_t level = b->level, role = b->role, say, from = 0, free = 255;
  if (groove_map.unit > groove_map.bar && groove_map.whole) {
    groove_long(b, own, cur);
    return;
  }
  if (role == 0) {
    if (level < GROOVE_L_FIRST) return;
    say = GROOVE_CALL;
  } else if (role == 1) {
    if (level < GROOVE_L_PICKUP2) return;
    say = level < GROOVE_L_FIRST ? GROOVE_CALL : b->held ? GROOVE_CALL2 : GROOVE_ANSWER;
    if (level < GROOVE_L_CALL) from = groove_map.bar - 1;
  } else if (role == 2) {
    if (level < GROOVE_L_CALL2) return;
    say = level >= GROOVE_L_THREES && b->close == 2 ? GROOVE_THREES
          : level >= GROOVE_L_FIRST && b->held      ? GROOVE_CALL
                                                    : GROOVE_CALL2;
  } else {
    if (level < GROOVE_L_PICKUP) return;
    say = b->close || level >= GROOVE_L_FIRST ? GROOVE_ANSWER2 : GROOVE_ANSWER;
    if (level < GROOVE_L_ANSWER)
      say = GROOVE_FILL, from = groove_map.last;
    else if (level >= GROOVE_L_BIGFILL && b->close == 2)
      say = GROOVE_BIGFILL;
    else if (level >= GROOVE_L_FILL && b->close)
      say = GROOVE_FILL;
    else if (level < GROOVE_L_ANSWER_ALL)
      from = groove_map.half;
    if (level >= GROOVE_L_BIGFILL) free = groove_map.half;
  }
  // (a call is known again by being the same, unless it is said twice in a phrase)
  uint8_t turn = say == GROOVE_CALL && role < 2 ? 0 : b->turn;
  groove_lay(cur, own, groove_again(b->t, say, from, turn), from, free);
  groove_smooth(cur, own);
}

// --- BREAK -----------------------------------------------------------------
typedef struct {
  uint8_t slot;
  uint8_t from, to;  // 1/16s
  uint8_t half;      // starts a 1/32 later
  uint8_t hit;       // 1/16 of the bar whose hit it plays (or 255: snare)
} GrooveRun;
static GrooveRun groove_runs[GROOVE_RUNS];
static uint8_t groove_run_n;

// The effects of this bar. `src`: what each 1/16 plays, `depth`: BREAK's
// intensity, 0-256, `slots`: bit per effect allowed, `tunnel`: another loop
// can answer. Sets groove_runs and the plan's fx.
static void groove_break(GroovePlan *pl, const uint16_t *src, uint8_t role,
                         int32_t depth, uint16_t slots, bool tunnel) {
  uint8_t bar = groove_map.bar, a = 0;
  groove_run_n = 0;
  // where the notes may be: always at the phrase's end, elsewhere by chance
  int32_t chance = role == 3   ? 256
                   : role == 1 ? 90 + 166 * depth / 256
                   : role == 2 ? 333 * depth / 256 - 51
                               : (depth > 179 ? 256 : 0);
  if ((int32_t)groove_rand(256) >= chance) return;
  if (role == 3)
    a = groove_part(depth < 77 ? 12 : depth < 192 ? 8 : 4);
  else if (role == 1)
    a = groove_part(depth < 77 ? 12 : 8);
  else
    a = groove_part(role == 2 && depth >= 205 ? 4 : 8);
  // in long bars at most a 4/4 bar's worth
  for (uint8_t g = 1; g < groove_map.groups && bar - a > 16; g++)
    if (groove_map.at[g] > a) a = groove_map.at[g];
  uint8_t fx = 0;
  // half a bar of another loop answers
  if ((slots >> 8 & 1) && tunnel && (role & 1) &&
      (int32_t)groove_rand(256) < 26 + 38 * depth / 256) {
    pl->fx[fx++] = (GrooveFx){8, (uint16_t)(groove_map.half * GROOVE_16TH),
                              (uint16_t)(bar * GROOVE_16TH)};
    return;
  }
  // one colour over the fill
  static const uint8_t tones[6] = {3, 3, 0, 1, 2, 6};
  uint8_t can = 0;
  for (uint8_t i = 0; i < 6; i++) can += slots >> tones[i] & 1;
  if (can && (int32_t)groove_rand(256) < (role == 3 ? 64 : 32) + depth / 2) {
    uint8_t r = (uint8_t)groove_rand(can);
    for (uint8_t i = 0; i < 6; i++) {
      if (!(slots >> tones[i] & 1)) continue;
      if (r-- > 0) continue;
      pl->fx[fx++] = (GrooveFx){tones[i], (uint16_t)(a * GROOVE_16TH),
                                (uint16_t)(bar * GROOVE_16TH)};
      break;
    }
  }
  // the gaps between strong hits, from `a` on
  bool repeat = false, pitched = false;
  uint8_t hit = 255, last = 255;
  for (uint8_t p = 0; p < a; p++)
    if (groove_strong(src[p])) hit = p;
  uint8_t g0 = a;
  while (g0 < bar && groove_run_n < GROOVE_RUNS) {
    if (groove_strong(src[g0])) {
      hit = g0++;
      continue;
    }
    uint8_t g1 = g0 + 1;
    while (g1 < bar && !groove_strong(src[g1])) g1++;
    uint8_t len = g1 - g0, from = g0, h = hit;
    bool end = g1 == bar, close = end && role == 3;
    g0 = g1;
    if (h == 255) continue;  // nothing struck yet in this bar
    bool was = repeat;
    repeat = false;
    if (!end && (int32_t)groove_rand(256) > 115 + 64 * depth / 256) continue;
    uint8_t w[16] = {0};
    if (len >= 2) {
      w[13] = 6, w[5] = 4, w[12] = 6, w[10] = w[11] = 3, w[9] = close ? 0 : 4;
      if (len >= 3 && !close) w[4] = 2;
      if (len >= 5 && from + 4 <= g1) w[7] = 4;
      if (close) w[15] = 5;
    } else {
      w[9] = close ? 0 : 6, w[13] = 2, w[10] = w[11] = 1;
      if (end) w[12] = 3;
    }
    w[14] = depth >= GROOVE_EXTREME && !pitched ? 3 : 0;
    if (was) w[5] = w[7] = w[13] = w[14] = 0;
    uint32_t total = 0;
    for (uint8_t s = 0; s < 16; s++) {
      if (!(slots >> s & 1)) w[s] = 0;
      if (s == last) w[s] = (w[s] + 1) / 2;
      total += w[s];
    }
    if (total == 0) continue;
    uint32_t r = groove_rand(total);
    uint8_t slot = 0;
    while (r >= w[slot]) r -= w[slot++];
    last = slot;
    repeat = slot == 5 || slot == 7 || slot == 13 || slot == 14;
    pitched |= slot == 14;
    uint8_t most = depth < 154 ? 4 : 6;
    if (slot == 12) most = 3;
    if (slot == 15 || slot == 4) most = 4;
    if (slot == 9) most = len, h = 255;
    if (slot == 7) {
      // from the next beat on, if the gap has room for one after it
      uint8_t b = (uint8_t)((from + 3) / 4 * 4);
      if (b + 4 <= g1) from = b;
      groove_runs[groove_run_n++] =
          (GrooveRun){7, from, (uint8_t)(from + 4), 0, h};
      continue;
    }
    if (len > most) from = g1 - most;
    if (slot == 9) g1 = from + 1;
    groove_runs[groove_run_n++] = (GrooveRun){slot, from, g1, 0, h};
    if ((slot == 4 || slot == 15) && fx < GROOVE_FX)
      pl->fx[fx++] = (GrooveFx){slot, (uint16_t)(from * GROOVE_16TH),
                                (uint16_t)(g1 * GROOVE_16TH)};
  }
  // no room before the one: the last hit's second half is a short roll
  if (role == 3 && groove_run_n < GROOVE_RUNS && hit == bar - 1 && !repeat &&
      (slots >> 13 & 1))
    groove_runs[groove_run_n++] = (GrooveRun){13, (uint8_t)(bar - 1), bar, 1, hit};
}

static bool groove_over;  // no room for the bar's events

// Adds a jump: at tick `at`, to tick `t` of the loop.
static void groove_event(GroovePlan *pl, int32_t at, int32_t t, int32_t semi,
                         uint8_t level, uint8_t flags) {
  if (at < 0) at = 0;
  uint8_t i = pl->n;
  if (i > 0 && pl->at[i - 1] >= at) i--;  // replaced at once
  if (at >= pl->ticks) return;
  if (i >= GROOVE_EVENTS) {  // GroovePlan_bar then leaves the notes out
    groove_over = true;
    return;
  }
  int32_t pitch = 48 + semi * 2;
  pl->at[i] = (uint16_t)at;
  pl->phase[i] = groove_phase(t, &pl->slice[i]);
  pl->pitch[i] = (uint8_t)(pitch < 24 ? 24 : pitch > 72 ? 72 : pitch);
  pl->level[i] = level | flags;
  pl->n = i + 1;
}

// the tick the hit in 1/16 `s` is struck on
static int32_t groove_struck(uint32_t s) {
  return (int32_t)(s % groove_map.len) * GROOVE_16TH + groove_offset(s);
}

static void groove_run(GroovePlan *pl, const GrooveRun *r, const uint16_t *src,
                       uint16_t next, int32_t depth) {
  const uint8_t bar = groove_map.bar;
  int32_t t0 = r->from * GROOVE_16TH + (r->half ? GROOVE_16TH / 2 : 0);
  int32_t t1 = r->to * GROOVE_16TH, span = t1 - t0;
  int32_t hit = r->hit < bar ? groove_struck(src[r->hit]) : 0;
  bool extreme = depth >= GROOVE_EXTREME, end = r->to == bar;
  switch (r->slot) {
    case 5:
    case 13:
    case 14: {
      static const int8_t line[4][6] = {{7, 5, 3, 0, -2, -5},
                                        {-5, -2, 0, 3, 5, 7},
                                        {0, 5, 7, 3, 0, -5},
                                        {0, -5, 0, -5, 0, -5}};
      const int8_t *l = line[groove_rand(4)];
      int32_t step = r->slot == 5 ? 32 : 24;
      uint32_t x = groove_rand(256);
      // straight: 1/16s at 10 o'clock, more 1/32s to the right. In threes:
      // 1/16 triplets, half as long only past 2 o'clock.
      if (r->slot == 13 && !r->half && span >= 96 && (int32_t)x > 60 + depth)
        step = 48;
      if (r->slot == 5 && extreme && x < 100) step = 16;
      bool faster = !r->half && end && depth > 51;
      for (int32_t t = t0, k = 0; t < t1; k++) {
        int32_t in = (t - t0) * 256 / span;
        groove_event(pl, t, hit, r->slot == 14 ? l[k > 5 ? 5 : k] : 0,
                     (uint8_t)(14 + in * 14 / 256), GROOVE_NOTE);
        int32_t s = step;
        // towards a barline the second half is twice as fast; 1/64s only
        // past 2 o'clock and only over the last 1/16
        if (faster && in >= 128 && s > 24) s /= 2;
        if (faster && extreme && r->slot == 13 && t1 - t <= GROOVE_16TH) s = 12;
        t += s;
      }
      break;
    }
    case 7: {  // the beat before, again
      for (uint8_t i = 0; i < 4 && r->from + i < bar; i++) {
        uint16_t s = src[(r->from + i + bar - 4) % bar];
        uint16_t b = i ? src[(r->from + i + bar - 5) % bar] : 0;
        if (i == 0 || s != (b + 1) % groove_map.len)
          groove_event(pl, t0 + i * GROOVE_16TH, s * GROOVE_16TH, 0, 29,
                       GROOVE_NOTE);
      }
      break;
    }
    case 9:  // a quiet snare
      groove_event(pl, t0, groove_struck(groove_pick(GROOVE_SNARE)), 0, 11,
                   GROOVE_NOTE);
      break;
    case 10:
    case 11: {
      int32_t dir = r->slot == 10 ? -1 : 1, step = span >= 192 ? 96 : 48;
      for (int32_t t = t0, k = 0; t < t1; t += step, k++)
        groove_event(pl, t, hit, dir * (2 + depth * 2 / 256 + 2 * k), 23,
                     GROOVE_NOTE);
      break;
    }
    case 12: {  // the hit it leads into, backwards
      uint16_t s = r->to < bar ? src[r->to] : next;
      groove_event(pl, t0, groove_struck(s) + span, 0, 26,
                   GROOVE_NOTE | GROOVE_REV);
      break;
    }
    default:  // held, or a tape stop: struck once more
      groove_event(pl, t0, hit, 0, 29, GROOVE_NOTE);
      break;
  }
}

// Plans one bar into `pl` (its number is left at -1 for the caller to set).
// `src`: what each 1/16 plays, `next`: the 1/16 after the bar, `seed`: this
// bar's own, `depth`: BREAK's intensity or -1 when it is off.
static void GroovePlan_bar(GroovePlan *pl, const uint16_t *src, uint16_t next,
                           uint8_t role, int32_t depth, uint16_t slots,
                           bool tunnel, uint32_t seed) {
  uint8_t bar = groove_map.bar;
  uint16_t n = groove_map.len;
  pl->n = 0;
  pl->ticks = (uint16_t)(bar * GROOVE_16TH);
  for (uint8_t i = 0; i < GROOVE_FX; i++) pl->fx[i].slot = 255;
  groove_run_n = 0;
  groove_seed(seed);
  if (depth >= 0) groove_break(pl, src, role, depth, slots, tunnel);
  uint8_t r = 0;
  bool back = true;
  groove_over = false;
  for (uint8_t p = 0; p < bar;) {
    uint16_t s = src[p];
    const GrooveRun *run = r < groove_run_n ? &groove_runs[r] : NULL;
    bool here = run != NULL && run->from == p;
    if (!here || run->half) {
      // a jump, or on a hit once a slice (at least a beat): stay with the
      // clock. It falls just before the hit that comes and the one that
      // would have come, whichever is marked earlier.
      uint16_t was = p ? (uint16_t)((src[p - 1] + 1) % n) : s;
      uint8_t u = groove_map.unit, beat = u >= 4 ? u : (uint8_t)(4 / u * u);
      if (back || s != was || (p % beat == 0 && groove_kind(s) && !groove_tied(s))) {
        int32_t o = groove_offset(s), x = groove_offset(was);
        if (x < o) o = x;
        if (o > 0) o = 0;
        if (o < -20) o = -20;
        if (p == 0) o = 0;
        groove_event(pl, p * GROOVE_16TH + o, s * GROOVE_16TH + o, 0, 32, 0);
      }
      back = false;
    }
    if (here) {
      groove_run(pl, run, src, next, depth);
      p = run->to;
      back = true;
      r++;
      continue;
    }
    p++;
  }
  if (groove_over && depth >= 0)
    GroovePlan_bar(pl, src, next, role, -1, slots, tunnel, seed);
}

#endif  // INCLUDE_ECTOCORE
#endif  // GROOVE_PLAN_LIB
