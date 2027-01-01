// AMEN and BREAK by the phrase (Ectocore fork, 0.31.0, a test). See
// docs/fork/DESIGN.md, "AMEN and BREAK by the phrase".
//
// This file reads the loop and plans a bar; lib/groove_compose.h writes the music,
// lib/groove.h plays it. Both knobs go by the loop's drum hits on a grid of 1/16
// notes: the kick, snare and other markers the upload tool writes. Everything
// heard is decided a bar ahead, for its place in a 4-bar phrase.
//
//   - The map (GroovePlan_map): what each 1/16 of the loop holds, how far the hit is
//     from the grid, where the first mark in it is (a grace note) and where the
//     loop is tied: 4 added to a slice's tag says it is not to be cut there.
//   - The meter (GroovePlan_meter): the bar, its groups, the loop's own backbeat. In
//     bars the loop was not made in (a 4/4 loop in 7/8), every bar starts with the
//     start of one of the loop's bars, and if the grouping holds a three, its groups
//     start as WITCHLETS plays them: the snare on the backbeat group, kicks on the
//     others (groove_own).
//   - The bar (GroovePlan_bar): the cells the composer wrote become jumps
//     (groove_finish) and its effect phrases runs of notes (groove_play).
//
// A cut always lands on a marked hit, or just before it where the hit is early,
// goes back to the loop's own bar, or lands in a tail (0.33.0, BS-28: 0.31.0 cut
// through hits, 0.31.3 and 0.32.0 only where the slices do).
//
// BREAK's effects are hits in their own right, each with a length and a pitch, and
// they never take a kick's or a snare's place: a roll begins with it. The rune says
// which there are; each has its part:
//   5, 13, 14  rolls (in threes, straight, pitched) and, 13, a falling ball
//   7          the last beat said again
//   12         a hit backwards, leading into the next one
//   10, 11     a line of toms down or up
//   9          a ghost note on the snare
//   4          a held note (time stretch)     15  tape stop into the one
//   8          half a bar of another loop (slice tunnel)
//   0-3, 6     one colour over the whole fill; the filter opens on the one
// Two repeats (5, 7, 13, 14) never follow each other (one may go on through the
// bar's own hits), pitched ones and 1/64 rolls come only past 2 o'clock, at most one
// pitched roll a bar (owner, 31 December 2026).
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
#define GROOVE_FAST 150  // BPM: above it there are fewer cuts
#define GROOVE_EVENTS 64  // (one for each 1/16 of the longest bar)
#define GROOVE_FX 3
#define GROOVE_RUNS 12

// what a 1/16 of the loop holds
#define GROOVE_NONE 0
#define GROOVE_KICK 1
#define GROOVE_SNARE 2
#define GROOVE_OTHER 3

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
  uint16_t at[GROOVE_EVENTS];     // ticks in the bar
  uint16_t to[GROOVE_EVENTS];     // where it jumps to, ticks in the loop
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
  int8_t lead[GROOVE_LOOP_MAX];       // and the first mark there (a grace note)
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
  int16_t sync;
  bool one;  // most start with a kick
} groove_map;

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
  if (off < groove_map.lead[s]) groove_map.lead[s] = (int8_t)off;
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
  for (uint16_t i = 0; i < GROOVE_LOOP_MAX; i++) groove_map.off[i] = groove_map.lead[i] = 0;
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
  int32_t sync = 0;
  for (uint8_t b = 0; b < groove_map.bars; b++) {
    groove_own(b, out);
    for (uint8_t p = 0; p < n; p++) {
      kinds[p] = groove_kind(out[p]);
      if (p >= 32) continue;
      snares[p] += kinds[p] == GROOVE_SNARE;
    }
    ones += kinds[0] == GROOVE_KICK;
    sync += groove_sync(kinds);
  }
  groove_map.one = ones * 2 >= groove_map.bars;
  groove_map.sync = (int16_t)(sync / groove_map.bars);
  for (uint8_t p = 1; p < n && p < 32; p++)
    if (groove_weight(p) >= 4 && snares[p] * 2 >= groove_map.bars)
      groove_map.back |= 1u << p;
  return true;
}

#include "groove_compose.h"

// --- what the bar plays ------------------------------------------------------
// The cells of groove_work, as the player wants them: for every 1/16 the 1/16 of
// the loop that sounds, and what is struck on it.
typedef struct {
  uint8_t slot;
  uint8_t from, to;  // 1/16s
  uint8_t kept;      // the bar's own kick or snare at `from` starts it
  uint8_t hit;       // 1/16 of the bar whose hit it plays (or 255: snare)
  GrooveMove m;
  uint8_t a, z;      // the move it is a part of, and
  uint8_t move;      // which that is
} GrooveRun;
// (memory: groove_dress works in the same place, before these are made)
static union {
  struct {
    GrooveRun runs[GROOVE_RUNS];
    struct {
      uint16_t src[GROOVE_BAR_MAX];
      uint8_t hit[GROOVE_BAR_MAX];  // the drum that is heard there, or 0
      uint8_t lvl[GROOVE_BAR_MAX];  // with GROOVE_NEW on a strike
      int8_t bend[GROOVE_BAR_MAX];
    } out;
  };
  GrooveChoice choice;
} groove_room;
static GrooveChoice *groove_choice(void) { return &groove_room.choice; }
#define groove_runs groove_room.runs
#define groove_out groove_room.out
static uint8_t groove_run_n;
#define GROOVE_NEW 0x80
static inline bool groove_big(uint8_t p) { return groove_main(groove_out.hit[p]); }

// A hit of kind `v` that rings at least `gap` 1/16s, as near to `s` in the loop as
// can be, and not where the loop is tied. -1: none.
static int32_t groove_longer(uint32_t s, uint8_t v, uint8_t gap) {
  uint16_t n = groove_map.len;
  for (uint16_t d = 0; d <= n / 2; d++)
    for (uint8_t x = 0; x < 2; x++) {
      uint16_t a = (uint16_t)((x ? s + d : s + n - d) % n);
      if (groove_kind(a) == v && !groove_tied(a) && groove_ring(a) >= gap) return a;
    }
  return -1;
}

// How long a hit must ring to fill `gap` 1/16s: played higher it runs faster, and
// the loop's next hit would come early.
static inline uint8_t groove_need_ring(uint8_t gap, int8_t bend) {
  return bend > 0 ? (uint8_t)(gap + (gap * bend + 9) / 10) : gap;
}

// Cells into what plays. Where nothing is struck the hit before rings on; if the
// loop would strike a kick or a snare there, a hit with a longer tail is taken.
static void groove_finish(void) {
  GrooveCell *c = groove_work.c;
  uint8_t bar = groove_map.bar, lvl = 32;
  uint16_t n = groove_map.len;
  bool own = true;
  int8_t bend = 0;
  for (uint8_t p = 0; p < bar; p++) {
    uint16_t s;
    uint8_t v = c[p].v, now = 0;
    if (v) {
      uint8_t gap = 1;
      while (p + gap < bar && !c[p + gap].v) gap++;
      own = c[p].how & GROOVE_OWN;
      s = c[p].s, lvl = c[p].lvl, bend = c[p].bend, now = GROOVE_NEW;
      if (bend > 0) gap = groove_need_ring(gap, bend), own = false;
      // (the loop's own bar may jump where it was put together)
      uint8_t room = groove_ring(s);
      if (groove_tied(s) && p && s != (groove_out.src[p - 1] + 1) % n) room = 0, own = false;
      if (room < gap && !own) {
        int32_t x = groove_longer(s, v == GROOVE_SOFT ? GROOVE_SNARE : v, gap);
        if (x < 0 && room == 0) x = groove_longer(s, v == GROOVE_SOFT ? GROOVE_SNARE : v, 1);
        if (x >= 0) s = (uint16_t)x;
      } else if (room < gap && groove_work.own[p + room] == (s + room) % n) {
        int32_t x = groove_longer(s, v, gap);
        if (x >= 0) s = (uint16_t)x, own = false;
      }
    } else {
      s = own ? groove_work.own[p] : (uint16_t)((groove_out.src[p - 1] + 1) % n);
      if (p == 0 ? false : groove_strong(s)) {  // (no such hit: a hat, or its tail)
        uint8_t gap = 1;
        while (p + gap < bar && !c[p + gap].v) gap++;
        int32_t x = groove_longer(s, GROOVE_OTHER, gap);
        if (x < 0) x = groove_longer(s, GROOVE_NONE, gap);
        if (x < 0) x = groove_longer(s, GROOVE_OTHER, 1);
        if (x < 0) x = groove_longer(s, GROOVE_NONE, 1);
        if (x >= 0) s = (uint16_t)x, own = false, now = GROOVE_NEW, lvl = 32, bend = 0;
      }
      v = groove_kind(s);
    }
    groove_out.src[p] = s, groove_out.hit[p] = v, groove_out.lvl[p] = lvl | now, groove_out.bend[p] = bend;
  }
}

// The last kick or snare before place `p`, or the first after it; `other`: a
// different drum than that, if the bar has one.
static uint8_t groove_drum(uint8_t p, bool other) {
  uint8_t bar = groove_map.bar, first = 255;
  for (uint8_t i = 1; i <= bar; i++) {
    uint8_t q = (uint8_t)((p + bar - i) % bar);
    if (!groove_big((uint8_t)(q))) continue;
    if (first == 255) first = q;
    if (!other || groove_out.hit[q] != groove_out.hit[first]) return q;
  }
  return first;
}

// Plays a phrase so that it ends at place `z`, from place `a` on. Each kick and
// snare of the bar is struck in its place, and a move goes from one of them to
// the next: a roll begins with the hit itself.
static void groove_play(GroovePlan *pl, uint16_t next, const GrooveLine *g,
                        uint8_t a, uint8_t z, int32_t depth, uint16_t slots, bool answer) {
  uint8_t bar = groove_map.bar, total = 0, fx = 0;
  int16_t ended = -1;  // where the last repeat did
  bool pitched = false;
  while (fx < GROOVE_FX && pl->fx[fx].slot != 255) fx++;
  for (uint8_t i = 0; i < g->n; i++) total += g->m[i].len;
  int16_t p = (int16_t)(z - total);
  for (uint8_t i = 0; i < g->n && groove_run_n < GROOVE_RUNS; i++) {
    GrooveMove m = g->m[i];
    int16_t s = p, e = (int16_t)(p + m.len);
    p = e;
    if (s < a) s = a;
    if (e <= s) continue;
    if (answer) {
      m.bend = (int8_t)-m.bend;
      if (m.shape) m.shape = (uint8_t)(3 - m.shape);
    }
    if (m.act == GROOVE_KEEP) {
      // a ghost note in the last gap of it
      if (!(slots >> 9 & 1) || m.draw > 130 || e == bar) continue;
      for (int16_t q = e; q-- > s;)
        if (q > 0 && !groove_big((uint8_t)(q)) && !groove_big((uint8_t)(q - 1))) {
          groove_runs[groove_run_n++] = (GrooveRun){9, (uint8_t)q, (uint8_t)(q + 1), 0, 255, m, (uint8_t)q, (uint8_t)(q + 1), i};
          break;
        }
      continue;
    }
    if (m.act == GROOVE_STAB) {  // toms in all the gaps, a step or two each
      uint8_t every = m.len > 4 && depth < 128 ? 2 : 1, k = 0, n = (uint8_t)((e - s + every - 1) / every);
      for (int16_t q = s; q < e && groove_run_n < GROOVE_RUNS; q += every, k++) {
        if (groove_big((uint8_t)(q))) continue;
        uint8_t to = (uint8_t)(q + 1);
        while (to < q + every && to < e && !groove_big((uint8_t)(to))) to++;
        if (m.len > 2) m.bend = groove_pitch(answer ? 1 : 0, k, n);
        if (m.bend == 0) m.bend = -2;
        uint8_t slot = m.bend < 0 ? 10 : 11;
        if (!(slots >> slot & 1)) slot = (uint8_t)(21 - slot);
        groove_runs[groove_run_n++] =
            (GrooveRun){slot, (uint8_t)q, to, 0, groove_drum((uint8_t)q, false), m, (uint8_t)q, (uint8_t)(q + 1), i};
      }
      continue;
    }
    // the part it plays over: the longest from one strong hit to the next, or
    // the last, for a move that leads on
    int16_t from = s, to = s;
    bool last = m.act == GROOVE_PULL || m.act == GROOVE_DIVE || e == bar;
    for (int16_t q = s, r; q < e; q = r) {
      for (r = (int16_t)(q + 1); r < e && !groove_big((uint8_t)(r));) r++;
      if (last || r - q >= to - from) from = q, to = r;
    }
    bool kept = groove_big((uint8_t)(from));
    // no room for it, or nothing to lead into: a tom instead
    uint8_t into = to < bar ? groove_out.hit[to] : groove_kind(next);
    if ((m.act == GROOVE_PULL && (into == GROOVE_NONE || to - from <= kept)) ||
        ((m.act == GROOVE_DRAW || m.act == GROOVE_DIVE) &&
         (to - from - kept < (m.act == GROOVE_DRAW ? 2 : 1) || fx >= GROOVE_FX))) {
      int16_t q = (int16_t)(from + kept);
      if (q < to && (slots >> 10 & 3)) {
        m.bend = m.draw & 1 ? -3 : 4;
        uint8_t slot = m.bend < 0 ? 10 : 11;
        if (!(slots >> slot & 1)) slot = (uint8_t)(21 - slot);
        groove_runs[groove_run_n++] =
            (GrooveRun){slot, (uint8_t)q, (uint8_t)(q + 1), 0, groove_drum((uint8_t)q, false), m, (uint8_t)q, (uint8_t)(q + 1), i};
      }
      continue;
    }
    uint8_t slot = 255, hit = kept ? (uint8_t)from : groove_drum((uint8_t)from, m.draw > 200);
    if (hit == 255) continue;
    if (m.act == GROOVE_PULL) {
      if (kept) from++;
      if (to - from > 3) from = (int16_t)(to - 3);
      groove_runs[groove_run_n++] = (GrooveRun){12, (uint8_t)from, (uint8_t)to, 0, hit, m, (uint8_t)from, (uint8_t)to, i};
      continue;
    }
    if (m.act == GROOVE_DRAW || m.act == GROOVE_DIVE) {
      slot = m.act == GROOVE_DRAW ? 4 : 15;
      if (kept) from++;
      pl->fx[fx++] = (GrooveFx){slot, (uint16_t)(from * GROOVE_16TH), (uint16_t)(to * GROOVE_16TH)};
      groove_runs[groove_run_n++] = (GrooveRun){slot, (uint8_t)from, (uint8_t)to, 0, hit, m, (uint8_t)from, (uint8_t)to, i};
      continue;
    }
    // repeats: never one after the other, and one pitched one a bar
    bool room = ended < 0 || g->one;
    for (int16_t q = ended; q >= 0 && q < from; q++) room |= !groove_big((uint8_t)(q));
    if (!room) continue;
    if (to < bar && to - from > 1 && groove_out.hit[to] == GROOVE_NONE) to--;
    if (m.act == GROOVE_AGAIN && !kept && to - from >= 4 && from >= 4) {
      slot = 7, to = (int16_t)(from + 4);
    } else if (m.act == GROOVE_BALL && to - from >= 3 && (slots >> 13 & 1)) {
      slot = 13, m.shape = 3;
    } else {
      // one roll goes on through the bar's own hits, from drum to drum, as long
      // as the move is; on the left only from one of them to the next
      if ((depth >= 40 || g->one) && m.act == GROOVE_ROLL) {
        from = s, to = e;
        while (from < to && !groove_big((uint8_t)(from)) && to - from > 4) from++;
        if (to < bar && to - from > 1 && groove_out.hit[to] == GROOVE_NONE) to--;
      } else if (to - from > 4) {
        to = (int16_t)(from + 4);
      }
      room = ended < 0 || g->one;
      for (int16_t q = ended; q >= 0 && q < from; q++) room |= !groove_big((uint8_t)(q));
      if (!room) continue;
      bool threes = true;  // does a 1/16 triplet fit from hit to hit?
      for (int16_t q = from + 1, t = from; q <= to; q++)
        if (q == to || groove_big((uint8_t)(q))) threes &= (q - t) % 2 == 0, t = q;
      if ((slots >> 14 & 1) && depth >= GROOVE_EXTREME && (!pitched || g->one) && m.bend && (g->one || (m.draw & 1)))
        slot = 14, pitched = true;
      else if ((slots >> 5 & 1) && (threes || depth >= GROOVE_EXTREME || !(slots >> 13 & 1)) &&
               (m.draw >> 1 & 3) == 0 && !g->one)
        slot = 5;
      else
        slot = slots >> 13 & 1 ? 13 : slots >> 5 & 1 ? 5 : 255;
      if (slot == 255) continue;
      if (m.shape == 3) m.shape = 1;
      // the line's pitch: a shade of it, and past 2 o'clock one roll in full
      if (slot != 14) m.bend = slots >> 14 & 1 ? (int8_t)(m.bend * (depth < 128 ? depth : 128) / 300) : 0;
    }
    ended = to;
    for (int16_t q = from, t; q < to && groove_run_n < GROOVE_RUNS; q = t) {
      for (t = (int16_t)(q + 1); t < to && (slot == 7 || !groove_big((uint8_t)(t)));) t++;
      kept = groove_big((uint8_t)(q)) && slot != 7;
      if (kept)
        hit = (uint8_t)q;
      else if (q != from)
        hit = groove_drum((uint8_t)q, false);
      groove_runs[groove_run_n++] =
          (GrooveRun){slot, (uint8_t)q, (uint8_t)t, kept, hit, m, g->one ? a : (uint8_t)from,
                      g->one ? z : (uint8_t)to, g->one ? 0 : i};
    }
  }
}

// The effects of the bar in groove_work, into groove_runs and the plan's fx.
// `depth`: how far BREAK lets them go here, 0-256. `tunnel`: another loop can answer.
static void groove_effects(GroovePlan *pl, const GroovePhrase *ph, uint16_t next, uint8_t role,
                           int32_t depth, uint16_t slots, bool tunnel) {
  uint8_t bar = groove_map.bar, fill = groove_work.fill, a = fill != 255 ? fill : groove_work.gest;
  int32_t e = groove_work.e;
  if (a == 255) return;
  // half a bar of another loop answers
  groove_seed(groove_hash(ph->seed, 300u + role));
  if ((slots >> 8 & 1) && tunnel && groove_odds(20 + depth / 8)) {
    pl->fx[0] = (GrooveFx){8, (uint16_t)(groove_map.half * GROOVE_16TH), (uint16_t)(bar * GROOVE_16TH)};
    return;
  }
  // one colour over it
  static const uint8_t tones[6] = {3, 3, 0, 1, 2, 6};
  if (groove_odds(fill != 255 ? 40 + depth / 2 : 12 + depth / 4)) {
    uint8_t n = 0, r;
    for (uint8_t i = 0; i < 6; i++) n += slots >> tones[i] & 1;
    r = n ? (uint8_t)groove_rand(n) : 0;
    for (uint8_t i = 0; n && i < 6; i++) {
      if (!(slots >> tones[i] & 1) || r-- > 0) continue;
      pl->fx[0] = (GrooveFx){tones[i], (uint16_t)(a * GROOVE_16TH), (uint16_t)(bar * GROOVE_16TH)};
      break;
    }
  }
  GrooveLine *g = &groove_work.tail;
  if (fill == 255) {  // an effect phrase
    uint8_t z = a;
    for (uint8_t i = 0; i < groove_work.g.n; i++) z += groove_work.g.m[i].len;
    groove_play(pl, next, &groove_work.g, a, z < bar ? z : bar, depth, slots, groove_work.answers);
    return;
  }
  // how the fill ends
  *g = (GrooveLine){.n = 0};
  uint8_t end = bar;
  if (groove_work.hold != 255) {
    a = groove_work.hold;
    for (end = a + 1; end < bar && !groove_out.hit[end];) end++;
    g->m[g->n++] = (GrooveMove){GROOVE_DRAW, (uint8_t)(end - a), 0, 0, 0, false};
    groove_play(pl, next, g, a, end, depth, slots, false);
    g->n = 0;
  }
  if (groove_work.dive != 255) {
    a = groove_work.dive;
    g->m[g->n++] = (GrooveMove){GROOVE_DIVE, (uint8_t)(bar - a), 0, 0, 0, false};
  } else if (groove_work.ball != 255) {
    a = groove_work.ball;
    g->m[g->n++] = (GrooveMove){GROOVE_BALL, (uint8_t)(bar - a), 0, 0, 0, false};
  } else if (groove_work.pull != 255) {
    a = groove_work.pull;
    g->m[g->n++] = (GrooveMove){GROOVE_PULL, (uint8_t)(bar - a), 0, 0, 0, false};
  } else if (groove_work.roll != 255) {
    // one roll up to the one, in notes of a step or two, each with a speed and a
    // pitch of its own; the last ones are the fastest, or the highest
    a = groove_work.roll;
    uint8_t size = bar - a >= 4 && groove_rand(2) ? 2 : 1;
    bool tuned = groove_odds(90 + e / 2), quicker = groove_odds(128 + e * 3 / 10), slow = groove_rand(2);
    for (uint8_t p = a; p < bar && g->n < GROOVE_MOVES; p += size)
      g->m[g->n++] = (GrooveMove){GROOVE_ROLL, (uint8_t)(bar - p < size ? bar - p : size),
                                  quicker ? p * 2 >= a + bar ? 0 : slow ? 255 : 30 : 30, 0, 0, true};
    g->line = (uint8_t)groove_rand(4);
    g->one = true;
    if (tuned) groove_tune(g);
  } else {
    return;
  }
  groove_play(pl, next, g, a, bar, depth, slots, false);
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
  int32_t loop = groove_map.len * GROOVE_16TH;
  pl->to[i] = (uint16_t)((t % loop + loop) % loop);
  pl->pitch[i] = (uint8_t)(pitch < 24 ? 24 : pitch > 72 ? 72 : pitch);
  pl->level[i] = level | flags;
  pl->n = i + 1;
}

// the tick the hit in 1/16 `s` is struck on
static int32_t groove_struck(uint32_t s) {
  return (int32_t)(s % groove_map.len) * GROOVE_16TH + groove_offset(s);
}

static void groove_run(GroovePlan *pl, const GrooveRun *r, uint16_t next, int32_t depth) {
  const uint16_t *src = groove_out.src;
  const uint8_t bar = groove_map.bar;
  int32_t t0 = r->from * GROOVE_16TH, t1 = r->to * GROOVE_16TH, span = t1 - t0;
  int32_t early = groove_offset(r->to < bar ? src[r->to] : next);  // (the hit it runs into)
  int32_t would = groove_map.lead[(src[r->to - 1] + 1u) % groove_map.len];
  if (would < early) early = would;
  if (early < 0) t1 += early < -20 ? -20 : early;
  int32_t hit = r->hit < bar ? groove_struck(src[r->hit]) : 0;
  bool extreme = depth >= GROOVE_EXTREME;
  switch (r->slot) {
    case 5:
    case 13:
    case 14: {
      int32_t bend = r->kept ? 0 : r->m.bend, step = 24, top = r->kept ? 24 : 28;
      // where it is in the whole move, which may be in parts
      int32_t m0 = r->a * GROOVE_16TH, mlen = (r->z - r->a) * GROOVE_16TH;
      if (r->m.shape == 3) {  // a ball: each gap 3/4 of the one before
        int32_t gap = span * 3 / 10, least = extreme ? 14 : 24;
        for (int32_t t = t0, k = 0; t < t1 && (k == 0 || t1 - t >= (extreme ? 12 : 18)); k++) {
          if (k > 0 || !r->kept)
            groove_event(pl, t, hit, 0, (uint8_t)(top - 11 * (t - t0) / span), GROOVE_NOTE);
          t += gap;
          gap = gap * 3 / 4 < least ? least : gap * 3 / 4;
        }
        break;
      }
      // straight: 1/16s at 10 o'clock, more 1/32s to the right. In threes: 1/16
      // triplets, half as long only past 2 o'clock.
      if (r->slot == 5)
        step = span % 96 || (extreme && r->m.draw < 100) ? extreme ? 16 : 24 : 32;
      else if ((mlen >= 96 && r->m.draw > 60 + depth) || r->m.draw == 255)
        step = 48;
      else if (r->m.draw == 0 && extreme && bar - r->from <= 2)
        step = 12;
      for (int32_t t = t0, k = 0; t < t1; k++) {
        int32_t in = (t - m0) * 256 / mlen, s = step;
        // (the bar's own hit stands out, and the roll leaves it or leads away)
        int32_t v = r->m.up ? top * (128 + in / 2) / 256 : top * (256 - in * 7 / 16) / 256;
        if (k > 0 && t1 - t < (extreme ? 12 : 18)) break;  // room for the next hit
        if (k > 0 || !r->kept) groove_event(pl, t, hit, bend, (uint8_t)v, GROOVE_NOTE);
        bool quick = r->m.shape == 1 ? in >= 128 : r->m.shape == 2 && in < 128;
        if (quick && (s > 24 || extreme)) s /= 2;
        // 1/64s past 2 o'clock only, and no more than a 1/8 of them
        if (s < 16 && (r->m.shape == 1 ? m0 + mlen - t > 2 * GROOVE_16TH : t - m0 >= 2 * GROOVE_16TH)) s = 24;
        if (k == 0 && r->kept && s < 24) s = 24;  // the bar's own hit is heard whole
        t += s < 12 ? 12 : s;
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
      groove_event(pl, t0, groove_struck((uint32_t)groove_longer(src[r->from], GROOVE_SNARE, 1)), 0, 11,
                   GROOVE_NOTE);
      break;
    case 10:
    case 11:  // a tom
      if (r->hit < bar && r->m.bend > 0) {
        int32_t x = groove_longer(src[r->hit], groove_kind(src[r->hit]), groove_need_ring(r->to - r->from, r->m.bend));
        if (x >= 0) hit = groove_struck((uint32_t)x);
      }
      groove_event(pl, t0, hit, r->m.bend, 25, GROOVE_NOTE);
      break;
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

// Plans the bar in groove_work into `pl` (its number is left at -1 for the caller
// to set). `ph`: its phrase, `role`: its place there, `next`: the 1/16 of the loop
// that comes after the bar, `tunnel`: another loop can answer.
static void GroovePlan_bar(GroovePlan *pl, const GroovePhrase *ph, uint8_t role, uint16_t next,
                           const GrooveKnobs *k, bool tunnel) {
  uint8_t bar = groove_map.bar;
  uint16_t n = groove_map.len;
  const uint16_t *src = groove_out.src;
  groove_finish();
  int32_t depth = k->depth < 0 ? 0 : k->depth * (176 + groove_work.e * 80 / 256) / 256;
  for (uint8_t notes = k->depth >= 0 ? 2 : 1; notes-- > 0;) {
    pl->n = 0;
    pl->ticks = (uint16_t)(bar * GROOVE_16TH);
    for (uint8_t i = 0; i < GROOVE_FX; i++) pl->fx[i].slot = 255;
    groove_run_n = 0;
    if (notes || k->depth < 0) groove_over = false;
    if (notes) groove_effects(pl, ph, next, role, depth, k->slots, tunnel);
    uint8_t r = 0, lvl = 32, beat = groove_map.unit >= 4 ? groove_map.unit : 4 / groove_map.unit * groove_map.unit;
    int8_t bend = 0;
    bool back = true;
    for (uint8_t p = 0; p <= bar;) {
      // (the last time round: the next bar's first hit, when it comes early)
      bool over = p == bar;
      uint16_t s = over ? next : src[p], was = p ? (uint16_t)((src[p - 1] + 1) % n) : s;
      const GrooveRun *run = r < groove_run_n ? &groove_runs[r] : NULL;
      bool here = !over && run != NULL && run->from == p;
      if (!here || run->kept) {
        // a jump, a change of level or pitch, or on a hit once a slice (at least a
        // beat): stay with the clock. It falls just before the hit that comes and
        // the one that would have come, whichever is marked earlier.
        uint8_t l = over ? 32 : groove_out.lvl[p] & 0x3F;
        int8_t b = over ? 0 : groove_out.bend[p];
        bool jump = back || here || s != was || l != lvl || b != bend ||
                    (!over && (groove_out.lvl[p] & GROOVE_NEW) && (l < 32 || b));
        if (jump || (!over && p % beat == 0 && groove_kind(s) && !groove_tied(s))) {
          int32_t o = groove_offset(s), x = groove_map.lead[was];
          if (x < o) o = x;
          if (o > 0) o = 0;
          if (o < -20) o = -20;
          if (p == 0) o = 0;
          if (!over)
            groove_event(pl, p * GROOVE_16TH + o, s * GROOVE_16TH + o, b, l, l < 32 || b ? GROOVE_NOTE : 0);
          else if (o < 0 && s != was)
            groove_event(pl, p * GROOVE_16TH + o, s * GROOVE_16TH + o, 0, 32, 0);
        }
        back = false;
        lvl = l, bend = b;
      }
      if (here) {
        groove_run(pl, run, next, depth);
        p = run->to;
        back = true;
        r++;
        if (p == bar) break;  // (a roll or a swell runs into the one)
        continue;
      }
      p++;
    }
    if (!groove_over) return;  // (else again, without the notes)
    groove_over = false;
  }
}

#endif  // INCLUDE_ECTOCORE
#endif  // GROOVE_PLAN_LIB
