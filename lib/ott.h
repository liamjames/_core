// OTT (Ectocore fork, rebuilt in 0.11.0).
//
// A two-band upward compressor at the end of the chain, just before the
// output limiter. The BREAK knob sets its depth: off below 20 %, gentle at
// 10 o'clock, heavy fully right. It lifts the material between hits (tails,
// ghost notes, room) towards the hits, so the break gets denser to the
// right. It never turns anything down: every band gain is 0 dB or more, so
// a hit always leaves at its dry level or louder and is never squashed.
//
// The 0.2.0-0.7.0 OTT (three bands, downward and upward compression, random
// settings rolled on the beat, a transient shaper and guard, loudness
// compensation and drive) made the output choppy on hardware during some
// effects. This one drops everything that could move the gain on its own:
//   - no random rolls, and no tempo sync: the settings follow the knob
//     alone, gliding over ~25 ms when it moves;
//   - no downward compression, transient shaper or guard, and no loudness
//     compensation: the gain only depends on the level of the music;
//   - the muted path (gate, stop, CPU overrun) runs through the same code,
//     so a mute no longer resets it to dry and fades it back in;
//   - 32-bit arithmetic only, four multiplies per frame (the old one ran
//     64-bit multiplies across three bands, and a CPU overrun mutes the
//     output and switches the effects off).
//
// DSP (integer only; the RP2040 has no FPU):
//   - Bands: low = two cascaded one-pole low-passes (~220 Hz), high = input
//     minus low. Only the change is computed at reduced precision and added
//     to the untouched input, so at 0 dB the output is bit-exact.
//   - Levels: per band, the stereo-linked peak over each 16-frame control
//     step, held over a window (11.6-23 ms low, 2.9-5.8 ms high) so the
//     release does not follow the waveform between its peaks (bass ripple
//     under 0.15 dB in the model). Instant attack, release 80-200 dB/s low,
//     150-400 dB/s high.
//   - 1.45 ms lookahead: the level is read from the input as it arrives and
//     the gain acts on the same input 64 frames later, so the gain is back
//     at 0 dB about 1 ms before each hit and a lifted gap never makes a hit
//     burst.
//   - Gain, in the log2 domain (Q8, 256 = 6.02 dB) every 16 frames and
//     interpolated per sample: material below a threshold under the band's
//     recent peak is lifted by (1 - 1/ratio) per dB, up to a maximum.
//   - Hiss floor: lift stops a set range under the recent peak (which falls
//     4 dB/s) and under -50 dB, through an 8 dB soft knee, and below that the
//     boost backs off 1 dB per dB, so silence and noise are not swelled.
//
// Model: dev/fork-sim/ott5.py (also on rendered effect output).

#ifndef OTT_LIB
#define OTT_LIB 1

// On since 0.11.1, after a listening test on the module. Comment it out to
// build without it: then it uses no RAM or CPU and adds no latency.
// Ectocore builds only: the zeptocore builds have no OTT (0.17.1 docs fix:
// defined everywhere, it broke `make zeptocore`).
#ifdef INCLUDE_ECTOCORE
#define ECTOCORE_OTT 1
#endif

#if defined(INCLUDE_ECTOCORE) && defined(ECTOCORE_OTT)

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// break_knob.h (included later from ectocore.h) defines this.
extern uint16_t break_knob_set_point;

// BREAK knob position (0..1024) below which the OTT is off (20 %)
#define OTT_KNOB_MIN 205
// frames per control step
#define OTT_CTL_SHIFT 4
#define OTT_CTL_FRAMES (1 << OTT_CTL_SHIFT)
// lookahead in frames (power of two)
#define OTT_LOOK 64
// the filters run on raw >> 8: nominal full scale (2^30 on the bus) is 2^22
#define OTT_FS_LOG2 22
// log2 Q8: 1 dB = 256 / 6.0206
#define OTT_DB(x) ((int32_t)((x) * 42.52f + ((x) < 0 ? -0.5f : 0.5f)))
// a rate in dB/s as Q16 log2 per control step
#define OTT_RATE(dbs) \
  ((int32_t)((dbs) * 42.52f * 256.0f * OTT_CTL_FRAMES / 44100.0f))
#define OTT_HOLD_DECAY OTT_RATE(4.0f)
#define OTT_FLOOR OTT_DB(-50.0f)
#define OTT_KNEE OTT_DB(8.0f)
// lowest level the envelopes hold (Q16 log2), so they never wrap
#define OTT_LEVEL_MIN (-32 * 65536)
// bypass fade: Q8 per control step (~19 ms)
#define OTT_FADE_STEP 5
// knob depth, Q16; glides with this shift per control step (~23 ms)
#define OTT_DEPTH_GLIDE 6

// level hold window per band (low, high): two buckets of this many steps
static const uint8_t ott_hold_steps[2] = {32, 8};

typedef struct {
  int32_t raw[2];  // input sample per channel
  int32_t lo[2];   // its low band (raw >> 8 domain)
} OttTap;

typedef struct {
  OttTap look[OTT_LOOK];
  uint16_t look_pos;
  int32_t a1[2], a2[2];      // low-pass states per channel
  uint32_t peak[2];          // per band, this control step
  uint32_t bk[2], bprev[2];  // level hold buckets
  uint8_t bn;
  int32_t env[2];   // Q16 log2 re nominal full scale
  int32_t hold[2];  // Q16 log2: recent peak
  int32_t g[2], dg[2];  // Q16 linear gain and per-sample step
  int32_t depth;        // Q16, 0 at 20 % .. 65536 fully right
  int16_t fade;         // Q8
  uint8_t ctl_count;
} Ott;

// log2 of 1 + i/256 in Q8 (0..256), and 2^(i/256) in Q16
static uint16_t ott_log_tab[257];
static uint32_t ott_exp_tab[256];

Ott *Ott_malloc() {
  Ott *self = (Ott *)malloc(sizeof(Ott));
  if (self == NULL) return NULL;
  memset(self, 0, sizeof(Ott));
  for (int i = 0; i <= 256; i++) {
    ott_log_tab[i] =
        (uint16_t)(log2f(1.0f + (float)i / 256.0f) * 256.0f + 0.5f);
  }
  for (int i = 0; i < 256; i++) {
    ott_exp_tab[i] = (uint32_t)(exp2f((float)i / 256.0f) * 65536.0f + 0.5f);
  }
  for (int b = 0; b < 2; b++) {
    self->env[b] = OTT_LEVEL_MIN;
    self->hold[b] = OTT_LEVEL_MIN;
    self->g[b] = 65536;
  }
  return self;
}

// log2(x) in Q8 (x > 0); returns -32*256 for 0
static inline int32_t Ott_log2(uint32_t x) {
  if (x == 0) return -32 * 256;
  int n = 31 - __builtin_clz(x);
  uint32_t m = n >= 8 ? (x >> (n - 8)) & 0xFF : (x << (8 - n)) & 0xFF;
  return n * 256 + ott_log_tab[m];
}

// 2^(q/256) in Q16, q clamped to [-16, +7] octaves
static inline int32_t Ott_exp2(int32_t q) {
  if (q < -16 * 256) q = -16 * 256;
  if (q > 7 * 256) q = 7 * 256;
  int32_t i = q >> 8;  // floor
  uint32_t base = ott_exp_tab[q & 0xFF];
  return i >= 0 ? (int32_t)(base << i) : (int32_t)(base >> (-i));
}

static inline uint32_t Ott_abs(int32_t x) {
  return x < 0 ? (uint32_t)(-(int64_t)x) : (uint32_t)x;
}

// max(L, fl) with a quadratic soft knee OTT_KNEE wide
static inline int32_t Ott_softfloor(int32_t L, int32_t fl) {
  const int32_t W = OTT_KNEE;
  const int32_t h = W >> 1;
  if (L >= fl + h) return L;
  if (L <= fl - h) return fl;
  int32_t u = L - fl + h;
  return fl + (u * u) / (2 * W);
}

// a + (b - a) * depth; |b - a| < 2^11 here, so the product fits
static inline int32_t Ott_lerp(int32_t a, int32_t b, int32_t depth) {
  return a + (((b - a) * depth) >> 16);
}

// once per control step
static void Ott_control(Ott *self, bool on, int32_t depth_t) {
  self->depth += (depth_t - self->depth) >> OTT_DEPTH_GLIDE;
  if (on) {
    self->fade += OTT_FADE_STEP;
    if (self->fade > 256) self->fade = 256;
  } else {
    self->fade -= OTT_FADE_STEP;
    if (self->fade < 0) self->fade = 0;
  }
  int32_t d = self->depth;
  // 1 - 1/ratio, Q8: 1.5:1 .. 4:1
  int32_t k = Ott_lerp(90, 192, d);
  int32_t lift_max = Ott_lerp(OTT_DB(4.0f), OTT_DB(18.0f), d);
  // threshold under the recent peak, and how far under it lift goes on
  int32_t below = Ott_lerp(OTT_DB(8.0f), OTT_DB(3.0f), d);
  int32_t range = Ott_lerp(OTT_DB(24.0f), OTT_DB(30.0f), d);
  int32_t rel[2] = {Ott_lerp(OTT_RATE(80.0f), OTT_RATE(200.0f), d),
                    Ott_lerp(OTT_RATE(150.0f), OTT_RATE(400.0f), d)};

  for (int b = 0; b < 2; b++) {
    if (self->peak[b] > self->bk[b]) self->bk[b] = self->peak[b];
    self->peak[b] = 0;
    uint32_t m = self->bk[b] > self->bprev[b] ? self->bk[b] : self->bprev[b];
    int32_t L16 = (Ott_log2(m) - OTT_FS_LOG2 * 256) * 256;
    if (L16 > self->env[b]) {
      self->env[b] = L16;
    } else {
      self->env[b] -= rel[b];
      if (self->env[b] < OTT_LEVEL_MIN) self->env[b] = OTT_LEVEL_MIN;
    }
    if (L16 > self->hold[b]) {
      self->hold[b] = L16;
    } else {
      self->hold[b] -= OTT_HOLD_DECAY;
      if (self->hold[b] < OTT_LEVEL_MIN) self->hold[b] = OTT_LEVEL_MIN;
    }
    int32_t E = self->env[b] >> 8;
    int32_t H = self->hold[b] >> 8;
    int32_t fl = H - range;
    if (fl < OTT_FLOOR) fl = OTT_FLOOR;
    int32_t Lc = Ott_softfloor(E, fl);
    int32_t T = H - below;
    int32_t lift = 0;
    if (Lc < T) {
      lift = ((T - Lc) * k) >> 8;
      if (lift > lift_max) lift = lift_max;
    }
    if (Lc > E && lift > 0) {
      lift -= Lc - E;
      if (lift < 0) lift = 0;
    }
    lift = (lift * self->fade) >> 8;
    int32_t gt = Ott_exp2(lift);
    self->dg[b] = (gt - self->g[b]) >> OTT_CTL_SHIFT;
  }
  self->bn++;
  for (int b = 0; b < 2; b++) {
    if (self->bn % ott_hold_steps[b] == 0) {
      self->bprev[b] = self->bk[b];
      self->bk[b] = 0;
    }
  }
  if (self->bn >= ott_hold_steps[0]) self->bn = 0;
}

// Runs on every block, muted or not, so the latency never changes and a
// mute does not reset it. Bypassed (knob below 20 %), the gains sit at 0 dB
// and the output is the input delayed by OTT_LOOK frames, bit for bit.
// In RAM since 0.25.2 (it runs on every audio block; docs/fork/BUDGETS.md).
void __not_in_flash_func(Ott_process)(Ott *self, int32_t *samples,
                                      uint16_t num_samples) {
  if (self == NULL) return;
  uint16_t knob = break_knob_set_point;
  if (knob > 1024) knob = 1024;
  bool on = knob >= OTT_KNOB_MIN;
  // the depth holds while it fades out
  int32_t depth_t =
      on ? (int32_t)(((uint32_t)(knob - OTT_KNOB_MIN) << 16) /
                     (1024 - OTT_KNOB_MIN))
         : self->depth;

  for (uint16_t i = 0; i < num_samples; i++) {
    if (self->ctl_count == 0) Ott_control(self, on, depth_t);
    self->ctl_count = (self->ctl_count + 1) & (OTT_CTL_FRAMES - 1);
    self->g[0] += self->dg[0];
    self->g[1] += self->dg[1];
    // Q10 gain minus 1: the part added to the input
    int32_t gl = (self->g[0] >> 6) - 1024;
    int32_t gh = (self->g[1] >> 6) - 1024;
    OttTap *tap = &self->look[self->look_pos];
    for (int c = 0; c < 2; c++) {
      int32_t raw = samples[i * 2 + c];
      int32_t xs = raw >> 8;
      self->a1[c] += (xs - self->a1[c]) >> 5;
      self->a2[c] += (self->a1[c] - self->a2[c]) >> 5;
      int32_t lo = self->a2[c];
      uint32_t al = Ott_abs(lo);
      uint32_t ah = Ott_abs(xs - lo);
      if (al > self->peak[0]) self->peak[0] = al;
      if (ah > self->peak[1]) self->peak[1] = ah;

      int32_t draw = tap->raw[c];
      int32_t dlo = tap->lo[c];
      tap->raw[c] = raw;
      tap->lo[c] = lo;
      int32_t out = draw;
      if (gl != 0 || gh != 0) {
        // |dlo >> 6| <= 2^17, |dhi >> 6| <= 2^18, and the gains stay at or
        // under +18 dB (gl, gh <= 7110), so neither product overflows
        int32_t dhi = (draw >> 8) - dlo;
        int32_t delta =
            (((dlo >> 6) * gl) >> 10) + (((dhi >> 6) * gh) >> 10);
        int64_t v = (int64_t)draw + ((int64_t)delta << 14);
        if (v > INT32_MAX) v = INT32_MAX;
        if (v < INT32_MIN) v = INT32_MIN;
        out = (int32_t)v;
      }
      samples[i * 2 + c] = out;
    }
    self->look_pos = (self->look_pos + 1) & (OTT_LOOK - 1);
  }
}

#endif  // INCLUDE_ECTOCORE && ECTOCORE_OTT
#endif  // OTT_LIB
