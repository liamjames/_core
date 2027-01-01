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
//   - An idea is two or three pieces that each start as near a kick or a snare
//     as they come. With fewer than four pieces a bar it is a whole bar, each
//     piece in its place (groove_big). GROOVE_TRIES are tried, the best kept:
//     not too near the loop nor too far, uneven gaps, about the loop's own
//     syncopation, a snare in it, leading into the next strong hit.
//   - The idea answers in bar 2, comes back changed in bars 3 and 4, and bar 4
//     closes with a fill of its own pieces. The short pieces are the pick-ups
//     and the fill, so most of the bar stays in long ones.
//   - The knob lets whole moves in, one after the other (GROOVE_L_*); turning
//     back takes the same ones away.
//   - Anchors stay whatever the idea does: a kick on the one, and the snares
//     of the loop's own backbeat (only the half-bar fill plays over those).
//   - Loops of 8 bars or more play the idea developed once in their second
//     four bars. Shorter loops repeat to fill the four bars.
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
#define GROOVE_IDEA_MAX 12
#define GROOVE_TRIES 180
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
#define GROOVE_L_PICKUP 2    // a pick-up in bars 2 and 4
#define GROOVE_L_PICKUP2 5   // and a second one
#define GROOVE_L_IDEA 8      // the idea in bar 2
#define GROOVE_L_FILL 11     // a one-beat fill in bar 4
#define GROOVE_L_ANSWER 15   // the idea and its answer in bar 4
#define GROOVE_L_DEVELOP 18  // bar 3: the idea developed
#define GROOVE_L_THREES 22   // bar 3: in threes of 1/8s, home on the last group
#define GROOVE_L_BIGFILL 24  // a half-bar fill in bar 4
#define GROOVE_L_FIRST 27    // bar 1 joins in
#define GROOVE_L_ECHO 29     // bar 2 says it twice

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

// the sample's hits and the meter
static struct {
  uint8_t kind[GROOVE_LOOP_MAX / 4];  // two bits per 1/16
  int8_t off[GROOVE_LOOP_MAX];        // how far its hit is from the grid, ticks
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
  uint8_t slots; // usual pieces in the bar (a rest shorter than `least` joins)
  uint16_t cuts; // and in the loop
  uint8_t half, last;  // the bar's half and its last group, 1/16s
  uint32_t back;       // 1/16s (of the first 32) with a backbeat snare
} groove_map;

// AMEN's ideas: for bars 1-4 and 5-8, the idea and the idea changed once
static struct {
  uint8_t q[2][GROOVE_IDEA_MAX];
  uint8_t d[2][GROOVE_IDEA_MAX];
  uint8_t len;
  uint8_t pick[2];  // pick-ups for bars 4 and 2: where in the loop, 1/16s
} groove_idea;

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
// first, or -1
static int32_t groove_near(uint32_t s, uint8_t kind) {
  uint16_t n = groove_map.len;
  s %= n;
  for (uint16_t d = 0; d <= n / 2; d += groove_map.whole ? groove_map.unit : groove_map.grid) {
    uint16_t a = (uint16_t)((s + n - d) % n), b = (uint16_t)((s + d) % n);
    if (groove_kind(a) == kind) return a;
    if (groove_kind(b) == kind) return b;
  }
  return -1;
}

// Bar `b` of the loop as AMEN starts from it. With whole slices, every bar
// starts with one, or (slices longer than a bar) goes on with one.
static void groove_own(uint16_t b, uint16_t *out) {
  uint16_t n = groove_map.len;
  uint8_t bar = groove_map.bar, u = groove_map.whole ? groove_map.unit : groove_map.grid;
  uint16_t from = (uint16_t)((b % groove_map.bars) *
                             (groove_map.native ? bar
                              : u > 16         ? u
                                               : 16));
  if (!groove_map.native) from -= from % u;
  for (uint8_t p = 0; p < bar; p++) out[p] = (from + p) % n;
  if (groove_map.native) return;
  // a loop made in another meter: its accents move to this bar's
  for (uint8_t g = 0; g < groove_map.groups; g++) {
    if (g > 0 && !groove_map.grouped) break;
    uint8_t a = groove_map.at[g], z = groove_map.at[g + 1];
    uint8_t want = g == groove_map.backbeat ? GROOVE_SNARE : GROOVE_KICK;
    if (a % u != 0 || groove_kind(out[a]) == want) continue;
    if (!groove_map.whole && z - a < groove_map.least) {
      if (g > 0) continue;
      z = (uint8_t)((groove_map.least + u - 1) / u * u);
    }
    int32_t s = groove_near(out[a], want);
    if (s < 0) continue;
    if (z % u != 0) z = (uint8_t)(z + u - z % u);  // whole slices
    if (z > bar || bar - z < groove_map.least) z = bar;
    for (uint8_t p = a; p < z; p++) out[p] = (uint16_t)((s + p - a) % n);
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
    groove_map.slots = (uint8_t)((n + st - 1) / st);
    groove_map.cuts = (uint16_t)(groove_map.len / groove_map.unit);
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
  uint8_t u = groove_map.unit, r = n % u;
  groove_map.slots = (uint8_t)(n / u + (r >= groove_map.least || n < u));
  groove_map.cuts = groove_map.native
                        ? (uint16_t)(groove_map.len < n ? groove_map.slots
                                                        : groove_map.len / n * groove_map.slots)
                        : (uint16_t)(groove_map.len / u);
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
  uint8_t snares[32] = {0};
  for (uint8_t b = 0; b < groove_map.bars; b++) {
    groove_own(b, out);
    for (uint8_t p = 1; p < n && p < 32; p++)
      snares[p] += groove_kind(out[p]) == GROOVE_SNARE;
  }
  for (uint8_t p = 1; p < n && p < 32; p++)
    if (groove_weight(p) >= 4 && snares[p] * 2 >= groove_map.bars)
      groove_map.back |= 1u << p;
  return true;
}

// --- AMEN ------------------------------------------------------------------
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

// Where in the loop piece `c` starts, 1/16s. Pieces are counted from the
// loop's own barlines.
static uint16_t groove_from(uint16_t c) {
  uint8_t u = groove_map.unit, per = groove_map.slots;
  if (groove_map.whole || !groove_map.native) return (uint16_t)(c * u);
  return (uint16_t)((c / per * groove_map.bar + c % per * u) % groove_map.len);
}
// a random piece that starts on a kick or a snare (or `kind`)
static uint8_t groove_pick_cut(uint8_t kind) {
  uint16_t n = groove_map.cuts, c = (uint16_t)groove_rand(n);
  for (uint16_t d = 0; d < n; d++, c = (uint16_t)((c + 1) % n)) {
    uint8_t k = groove_kind(groove_from(c));
    if (kind == 0 ? (k == GROOVE_KICK || k == GROOVE_SNARE) : k == kind) break;
  }
  return (uint8_t)c;
}
// a random place to cut that starts on `kind` (any, if there is none)
static uint8_t groove_pick_at(uint8_t kind) {
  uint16_t n = groove_map.len / groove_map.grid, c = (uint16_t)groove_rand(n);
  for (uint16_t d = 0; d < n; d++, c = (uint16_t)((c + 1) % n))
    if (groove_kind(c * groove_map.grid) == kind) break;
  return (uint8_t)(c * groove_map.grid);
}
// a random 1/16 of the loop that holds `kind` (0: a kick or a snare)
static uint8_t groove_pick(uint8_t kind) {
  uint16_t n = groove_map.len, s = (uint16_t)groove_rand(n);
  for (uint16_t d = 0; d < n; d++, s = (uint16_t)((s + 1) % n))
    if (kind == 0 ? groove_strong(s) : groove_kind(s) == kind) break;
  return (uint8_t)s;
}

// Ideas are rows of pieces; which 1/16 place `i` of one plays:
static inline uint16_t groove_in(const uint8_t *q, uint8_t i) {
  uint8_t j = i / groove_map.unit;
  if (j >= groove_map.slots) j = groove_map.slots - 1;
  return (uint16_t)((groove_from(q[j]) + i - j * groove_map.unit) % groove_map.len);
}
// does piece `c` start on a kick or a snare?
static inline bool groove_cut_strong(uint8_t c) {
  return groove_strong(groove_from(c));
}
// Fewer than four pieces a bar: an idea is then a whole bar, piece for piece,
// and each piece keeps its place in the bar.
static inline bool groove_big(void) { return groove_map.slots < 4; }

static uint8_t groove_row(void) {  // the idea in pieces
  uint8_t n = (uint8_t)((groove_idea.len + groove_map.unit - 1) / groove_map.unit);
  return n > groove_map.slots ? groove_map.slots : n;
}

// Where the bar's last short piece starts (it may be a whole one).
static uint8_t groove_tail(void) {
  uint8_t at = (uint8_t)((groove_map.slots - 1) * groove_map.unit);
  uint8_t n = (uint8_t)((groove_map.bar - at) / groove_map.fine);
  return n > 1 ? (uint8_t)(at + (n - 1) * groove_map.fine) : at;
}

static void groove_make_idea(uint16_t *own) {
  static const uint8_t lens[6] = {8, 6, 10, 7, 12, 5};
  uint8_t bar = groove_map.bar, n = bar;
  uint8_t base[GROOVE_BAR_MAX], c[GROOVE_BAR_MAX];
  // the loop's own syncopation, on average
  int32_t own_sync = 0;
  uint8_t bars = groove_map.bars > 8 ? 8 : groove_map.bars;
  for (uint8_t b = bars; b-- > 0;) {
    groove_own(b, own);
    for (uint8_t p = 0; p < n; p++) base[p] = groove_kind(own[p]);
    own_sync += groove_sync(base);
  }
  int32_t want = own_sync / bars * 154 / 256 + 77;  // (base: bar 1 now)
  int32_t top = INT32_MIN;
  uint8_t u = groove_map.unit, slots = groove_map.slots;
  bool big = groove_big();
  groove_idea.len = bar;
  for (uint8_t i = 0; i < GROOVE_IDEA_MAX; i++)
    groove_idea.q[0][i] = (uint8_t)(i % groove_map.cuts);
  for (uint16_t t = 0; t < GROOVE_TRIES; t++) {
    uint8_t src[GROOVE_IDEA_MAX], k = 0, cuts = 0, row = slots, len = bar;
    if (!big) {
      row = (uint8_t)((lens[groove_rand(6)] + u / 2) / u);
      if (row < 2) row = 2;
      if (row > slots - 1) row = slots - 1;
      len = (uint8_t)(row * u);
    }
    while (k < row) {
      uint8_t kind = k == 0 ? GROOVE_KICK : big ? base[k * u] : 0;
      src[k++] = groove_pick_cut(kind);
      cuts++;
    }
    uint8_t hits = 0, snares = 0, same = 0, ones = 0, wrong = 0, far = 0;
    int8_t prev = -1;
    uint8_t gap0 = 0;
    bool varied = false;
    for (uint8_t i = 0; i < n; i++) {
      c[i] = i < len ? groove_kind(groove_in(src, i)) : base[i];
      if (i >= len) continue;
      if (c[i] != base[i]) far++;
      if (c[i] != GROOVE_KICK && c[i] != GROOVE_SNARE) continue;
      hits++;
      if (c[i] == GROOVE_SNARE) {
        snares++;
        if (groove_weight(i) >= 4 && !(i < 32 && (groove_map.back >> i & 1)))
          wrong++;
      }
      if (prev >= 0) {
        uint8_t gap = (uint8_t)(i - prev);
        if (gap0 && gap != gap0) varied = true;
        gap0 = gap;
        ones += gap == 1;
        same += c[prev] == c[i];
      }
      prev = (int8_t)i;
    }
    int32_t bad = 0;
    // (long pieces leave less to choose from: take the best)
    if (hits < 3 || hits * 100 > len * 62 || snares == 0) bad = 1024;
    // a piece that would lose the kick on the one or a backbeat snare is not
    // played there; one that plays there anyway is no change
    for (uint8_t i = 0; i < len; i++)
      if ((i == 0 ? base[0] == GROOVE_KICK
                  : i < 32 && (groove_map.back >> i & 1)) &&
          c[i] != (i == 0 ? GROOVE_KICK : GROOVE_SNARE))
        bad += 300;
    for (uint8_t i = 0; i < row; i++)
      for (uint8_t b = 1; b < 4; b += 2)
        if (groove_map.native && u <= bar) {
          uint16_t at = (uint16_t)(b % groove_map.bars * bar + i * u);
          bool as = true;
          for (uint8_t j = 0; j < u && as; j++)
            as = groove_kind(at + j) == groove_kind((uint32_t)groove_from(src[i]) + j);
          if (as) bad += big ? 1000 : 200;
        }
    int32_t away = far * 256 / len - 108;
    int32_t sync = groove_sync(c) - want;
    if (away < 0) away = -away;
    if (sync < 0) sync = -sync;
    int32_t score = (varied ? 179 : 0) - away * 410 / 256 - sync * 3 / 2 -
                    same * 77 - (cuts - 2) * 64 - wrong * 102 -
                    (ones > 1 ? 102 : 0) + (int32_t)groove_rand(128) - bad;
    bool lead = c[len - 1] == GROOVE_KICK || c[len - 1] == GROOVE_SNARE;
    if (lead && len < bar && (base[len] == GROOVE_KICK || base[len] == GROOVE_SNARE))
      score += 90;
    if (score <= top) continue;
    top = score;
    groove_idea.len = len;
    for (uint8_t i = 0; i < row; i++) groove_idea.q[0][i] = src[i];
  }
}

// One change that can be heard: the last hit goes, a pick-up comes at the
// end, the last hit moves to the other drum, or it comes late. `any`: not
// always the last hit.
static void groove_develop(const uint8_t *q, uint8_t *w, bool any) {
  uint8_t len = groove_row(), u = groove_map.unit;
  uint16_t n = groove_map.cuts;
  for (uint8_t tries = 0; tries < 20; tries++) {
    uint8_t hit = 0, count = 0;
    for (uint8_t i = 0; i < len; i++) {
      w[i] = q[i];
      if (i > 0 && groove_cut_strong(q[i])) hit = i, count++;
    }
    if (groove_big()) {
      // another slice of the same kind in one place, its snares where they are
      uint8_t j = (uint8_t)groove_rand(len);
      w[j] = groove_pick_cut(groove_kind(groove_from(q[j])));
      bool ok = w[j] != q[j];
      for (uint8_t i = 0; i < u && j * u + i < 32; i++)
        if ((groove_map.back >> (j * u + i) & 1) &&
            groove_kind((uint32_t)groove_from(q[j]) + i) == GROOVE_SNARE &&
            groove_kind((uint32_t)groove_from(w[j]) + i) != GROOVE_SNARE)
          ok = false;
      if (ok) return;
      continue;
    }
    if (any && count > 1)
      for (uint8_t k = (uint8_t)groove_rand(count); k > 0; k--)
        do hit--;
        while (!groove_cut_strong(q[hit]));
    switch (groove_rand(4)) {
      case 0:
        if (count < 3) continue;
        for (uint8_t i = hit; i < len && (i == hit || !groove_cut_strong(q[i])); i++)
          w[i] = (uint8_t)((w[i - 1] + 1) % n);
        break;
      case 1:
        w[len - 1] = groove_pick_cut(GROOVE_KICK);
        break;
      case 2: {
        if (!hit) continue;
        uint8_t a = groove_pick_cut(groove_kind(groove_from(q[hit])) == GROOVE_KICK
                                        ? GROOVE_SNARE
                                        : GROOVE_KICK);
        for (uint8_t i = hit; i < len && (i == hit || !groove_cut_strong(q[i])); i++)
          w[i] = (uint8_t)((a + i - hit) % n);
        break;
      }
      default:
        if (!hit || hit + 1 >= len) continue;
        if (groove_cut_strong(q[hit + 1])) continue;
        w[hit] = (uint8_t)((q[hit - 1] + 1) % n);
        if (groove_cut_strong(w[hit])) w[hit] = q[hit - 1];
        w[hit + 1] = q[hit];
        break;
    }
    bool same = true;
    for (uint8_t i = 0; i < len; i++) same &= w[i] == q[i];
    if (!same) return;
  }
  for (uint8_t i = 0; i < len; i++) w[i] = q[i];
}

static bool groove_held(uint8_t p, const uint16_t *own) {
  uint8_t k = groove_kind(own[p]);
  return p == 0 ? k == GROOVE_KICK
                : k == GROOVE_SNARE && p < 32 && (groove_map.back >> p & 1);
}

// Pick-up `k` (0 for bar 4, 1 for bar 2): another short piece for the bar's
// end, from a kick, or a snare where the backbeat is. `own`: room for a bar.
static void groove_pick_up(uint8_t k, uint16_t *own) {
  uint8_t p = groove_tail();
  groove_own(k ? 1 : 3, own);
  uint8_t want = groove_held(p, own) ? GROOVE_SNARE : GROOVE_KICK;
  for (uint8_t t = 0; t < 12; t++) {
    uint8_t s = groove_pick_at(want);
    groove_idea.pick[k] = s;
    for (uint8_t i = 0; p + i < groove_map.bar; i++)
      if (groove_kind((uint32_t)s + i) != groove_kind(own[p + i])) return;
  }
}

// A new idea and all that follows from it. `own`: room for a bar.
static void GroovePlan_reroll(uint32_t seed, uint16_t *own) {
  groove_seed(seed);
  groove_make_idea(own);
  groove_develop(groove_idea.q[0], groove_idea.d[0], false);
  groove_develop(groove_idea.q[0], groove_idea.q[1], false);
  groove_develop(groove_idea.q[1], groove_idea.d[1], false);
  if (groove_map.whole) return;
  groove_pick_up(0, own);
  groove_pick_up(1, own);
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

// Lay `len` 1/16s of the idea `q` over `cur` from place `at` to `to`, piece by
// piece. Where a piece cannot go, the loop plays on.
static void groove_lay(uint16_t *cur, const uint16_t *own, const uint8_t *q,
                       uint8_t len, uint8_t at, uint8_t to) {
  uint8_t u = groove_map.unit, row = groove_row(), i = at / u;
  bool big = groove_big();
  if (i >= groove_map.slots) i = groove_map.slots - 1;
  for (uint8_t j = big ? i : 0; i < groove_map.slots; i++, j++) {
    uint8_t p = (uint8_t)(i * u);
    uint8_t z = i + 1 < groove_map.slots ? u : (uint8_t)(groove_map.bar - p);
    if (j >= row || (!big && j * u >= len) || p + z > to) break;
    if (!groove_put(cur, own, groove_from(q[j]), p, z))
      for (uint8_t x = p; x < p + z; x++) cur[x] = own[x];
  }
}

// From `at` to the bar's end: the idea's first two hits in turn, in pieces
// that get shorter towards the one. A backbeat snare stays (`own` given).
static void groove_fill(uint16_t *cur, const uint16_t *own, const uint8_t *q,
                        uint8_t at) {
  uint16_t from[2] = {0, 0};
  uint8_t k = 0, u = groove_map.unit, f = groove_map.fine, bar = groove_map.bar;
  for (uint8_t i = 0; i < groove_row() && k < 2; i++)
    if (groove_cut_strong(q[i])) from[k++] = groove_from(q[i]);
  if (k == 0) from[0] = groove_from(q[0]);
  if (k < 2) from[1] = from[0];
  if (!groove_map.whole) at -= at % groove_map.grid;
  // it starts a short piece or more into a long one, or with it
  uint8_t in = at / u < groove_map.slots ? at / u : groove_map.slots - 1;
  in = (uint8_t)(in * u);
  if (at + f > bar) at = groove_tail();
  if (at - in < f) at = in;
  if (at == 0 || (groove_map.whole && own != NULL && groove_big())) return;
  for (uint8_t i = 0, p = at; p < bar; i++) {
    uint8_t left = bar - p, z = left >= u + 2 * f ? u : f;
    if (left < z + f) z = left;
    if (!groove_put(cur, own, from[i & 1], p, z) &&
        !groove_put(cur, own, from[~i & 1], p, z) &&
        (groove_map.whole || !groove_put(cur, own, groove_idea.pick[i & 1], p, z)))
      for (uint8_t x = p; x < p + z; x++) cur[x] = own[x];
    p += z;
  }
}

// Nothing AMEN plays is shorter than `least`: where two cuts come closer, the
// piece before plays on, or this one does; or the bar stays the loop's own.
static void groove_smooth(uint16_t *cur, const uint16_t *own) {
  uint8_t bar = groove_map.bar, least = groove_map.least, g = groove_map.grid;
  uint8_t far = (uint8_t)((least + g - 1) / g * g);
  uint16_t n = groove_map.len;
  for (uint8_t a = 0, b; a < bar; a = b) {
    for (b = a + 1; b < bar && cur[b] == (cur[b - 1] + 1) % n; b++) {
    }
    if (b - a >= least || (a == 0 && b == bar)) continue;
    if (a > 0 && groove_put(cur, cur, (uint16_t)((cur[a - 1] + 1) % n), a, b - a)) {
      while (b < bar && cur[b] == (cur[b - 1] + 1) % n) b++;
      continue;
    }
    if (b < bar && a + far <= bar && groove_put(cur, cur, cur[a], a, far)) {
      b = a + far;
      while (b < bar && cur[b] == (cur[b - 1] + 1) % n) b++;
      continue;
    }
    for (uint8_t p = 0; p < bar; p++) cur[p] = own[p];
    return;
  }
}

static void groove_moves(uint8_t level, uint8_t role, bool second,
                         const uint16_t *own, uint16_t *cur) {
  const uint8_t *q = groove_idea.q[second], *d = groove_idea.d[second];
  uint8_t bar = groove_map.bar, len = groove_idea.len, u = groove_map.unit;
  uint8_t half = groove_map.half, last = groove_map.last;
  bool big = groove_big(), whole = groove_map.whole;
  if (u > bar && whole) {
    // slices longer than a bar: every fourth changes places with another, then
    // every second, then all but the first of four, then all
    uint16_t n = groove_map.cuts;
    if (n < 4) return;
    uint16_t by = (uint16_t)(2 * (1 + q[0] % (n / 2 - 1)));
    for (uint8_t p = 0; p < bar; p++) {
      uint16_t c = own[p] / u, to = (uint16_t)((c + by) % n);
      bool on = level >= GROOVE_L_FIRST     ? true
                : level >= GROOVE_L_DEVELOP ? c % 4 != 0
                : level >= GROOVE_L_IDEA    ? c % 2 == 1
                                            : c % 4 == 3;
      if (on && level >= GROOVE_L_PICKUP &&
          groove_kind((uint32_t)c * u) == groove_kind((uint32_t)to * u))
        cur[p] = (uint16_t)(to * u + own[p] % u);
    }
    return;
  }
  uint8_t tail = groove_tail(), end = (uint8_t)(bar - tail);
  if (role == 0) {
    if (level >= GROOVE_L_FIRST)
      groove_lay(cur, own, q, len < 8 ? len : 8, 0, bar);
  } else if (role == 2) {
    if (level < GROOVE_L_DEVELOP) return;
    groove_lay(cur, own, d, len, 0, bar);
    if (level < GROOVE_L_THREES || whole || groove_map.grid > 2) return;
    for (uint8_t p = 0, i = 0; p + 6 <= last && last >= 12; p += 6, i ^= 1)
      groove_put(cur, own, groove_from(q[i % groove_row()]), p, 6);
  } else if (role == 1) {
    if (level >= GROOVE_L_IDEA) groove_lay(cur, own, q, len, 0, bar);
    if (level >= GROOVE_L_ECHO)
      groove_lay(cur, own, big ? d : q, len < 6 ? len : 6, half, bar);
    if (level < GROOVE_L_PICKUP2) return;
    if (!whole)
      groove_put(cur, own, groove_idea.pick[1], tail, end);
    else if (level < GROOVE_L_IDEA)  // no pick-ups: the last slice changes
      groove_lay(cur, own, q, len, bar - 1, bar);
  } else if (level < GROOVE_L_FILL) {
    if (level < GROOVE_L_PICKUP) return;
    if (!whole)
      groove_put(cur, own, groove_idea.pick[0], tail, end);
    else
      groove_lay(cur, own, d, len, bar - 1, bar);
  } else {
    groove_lay(cur, own, q, len, 0, level < GROOVE_L_ANSWER ? last : bar);
    if (level >= GROOVE_L_ANSWER)
      groove_lay(cur, own, d, len < 8 ? len : 8, half, bar);
    bool all = level >= GROOVE_L_BIGFILL;
    groove_fill(cur, all ? NULL : own, q, all ? half : last);
  }
}

// What each 1/16 plays: `own` is the bar as the loop has it, `role` its place
// in the phrase (0-3), `second` the second four bars.
static void GroovePlan_amen(uint8_t level, uint8_t role, bool second,
                            const uint16_t *own, uint16_t *cur) {
  for (uint8_t p = 0; p < groove_map.bar; p++) cur[p] = own[p];
  if (level == 0) return;
  groove_moves(level, role, second, own, cur);
  if (!groove_map.whole) groove_smooth(cur, own);
}

// The rhythm of the phrase at this level, as a number.
static uint32_t groove_heard(uint8_t level, uint16_t *own, uint16_t *cur) {
  uint32_t h = 0;
  for (uint8_t b = 0; b < (groove_map.bars >= 8 ? 8 : 4); b++) {
    groove_own(b, own);
    GroovePlan_amen(level, b & 3, b > 3, own, cur);
    for (uint8_t p = 0; p < groove_map.bar; p++)
      h = h * 31 + cur[p];
  }
  return h;
}

// One mutation (the Amen attenuverter): one change to something heard at this
// level: the pick-ups, the idea, or its other form. `own`, `cur`: room for a
// bar each.
static void GroovePlan_mutate(uint8_t level, uint16_t *own, uint16_t *cur) {
  uint32_t h = groove_heard(level, own, cur);
  for (uint8_t tries = 0; tries < 10; tries++) {
    if (!groove_map.whole && (level < GROOVE_L_IDEA || groove_rand(4) == 0)) {
      // (from the fill on, bar 4's pick-up is not heard)
      uint8_t k = level >= GROOVE_L_FILL      ? 1
                  : level >= GROOVE_L_PICKUP2 ? (uint8_t)groove_rand(2)
                                              : 0;
      uint8_t old = groove_idea.pick[k];
      groove_pick_up(k, own);
      if (groove_heard(level, own, cur) != h) return;
      groove_idea.pick[k] = old;
      continue;
    }
    uint8_t was[GROOVE_IDEA_MAX];
    uint8_t second = groove_map.bars >= 8 ? (uint8_t)groove_rand(2) : 0;
    uint8_t *w = (level >= GROOVE_L_ANSWER || groove_big()) && groove_rand(3) == 0
                     ? groove_idea.d[second]
                     : groove_idea.q[second];
    for (uint8_t i = 0; i < GROOVE_IDEA_MAX; i++) was[i] = w[i];
    groove_develop(was, w, true);
    if (groove_heard(level, own, cur) != h) return;
    for (uint8_t i = 0; i < GROOVE_IDEA_MAX; i++) w[i] = was[i];
  }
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
      if (back || s != was || (p % beat == 0 && groove_kind(s))) {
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
