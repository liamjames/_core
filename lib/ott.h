// Tempo-synced OTT (Ectocore fork).
//
// A three-band upward + downward compressor at the end of the chain, just
// before the output limiter. The BREAK knob drives it:
//
//   - below 20 %: no new settings are rolled, and the effect is bypassed at
//     the next interval boundary;
//   - from 20 % to full right, the chance of rolling new settings at each
//     interval boundary rises from 0 to 100 %; a failed roll keeps the
//     current settings;
//   - the interval is 64 beats up to 30 %, then halves every 12 % of travel,
//     down to every beat from 90 %. Boundaries fall on multiples of the
//     interval, so they stay aligned to bars and phrases;
//   - the knob also sets the strength of what gets rolled.
//
// Strength is not applied to every parameter in a straight line. Each
// parameter has its own response curve (some open up early, some only near
// full right), is drawn independently around that curve with a spread that
// widens with strength, and at high strength can snap to the end of its
// range. Low strength gives similar, gentle settings each roll; high strength
// gives settings that differ a lot from roll to roll and often go extreme.
//
// DSP: integer only (the RP2040 has no FPU).
//   - Bands come from cascaded one-pole filters with shift coefficients:
//     low = A, mid = B - A, high = x - B. They always sum back to exactly the
//     input, with no delay, so wet/dry blending has no phase smearing.
//   - Tuned for fast, transient-rich breaks:
//     - 2.9 ms lookahead. The envelopes read the input as it arrives, while
//       the audio they act on is the same input 128 frames later. Without
//       it, the gap before each hit (lifted by the upward compression) was
//       still at full gain when the hit arrived: every hit started with a
//       burst up to ~10 dB too loud, then ducked, which sounded gated. The
//       delay line always runs, even bypassed, so the latency never jumps;
//     - attack 0.36-1.45 ms. Release 93-186 ms on the low band, 46-93 ms on
//       the mid band and 23-46 ms on the high band: the gain holds across
//       16ths rather than pumping between them, and is long against each
//       band's waveform (no grit).
//   - Per band, a stereo-linked peak envelope sets the gain. The gain curve
//     is computed in the log2 domain (Q8, 1 unit = 6.02 dB / 256) every 16
//     frames and interpolated per sample.
//   - Quiet signals are lifted only down to a floor, so silence and gaps do
//     not swell into hiss. The floor follows each band's recent peak (a
//     rolled range below it, decaying ~10 dB/s), so the noise floor of a
//     loud, hissy sample is not pulled up into its decay tails. Around the
//     floor an 8 dB soft knee first holds the lift steady, then backs the
//     boost off at 1 dB per dB. There is no plateau-then-cliff, so tails
//     decay smoothly.
//   - An attack-only transient shaper per band, at control rate in the log
//     domain: a slow-attack copy of the band level (5.8-11.6 ms, instant
//     fall) lags the fast one at onsets, and the gap becomes a short boost
//     (at most +3 dB) that puts back the punch compression squashes. It never
//     cuts, so decays follow the compressor alone. No per-sample work.
//   - Transient guard: transients are always kept. While a band is in an
//     onset (its level ahead of the shaper's slow-attack copy), its gain is
//     held so the hit comes out between its dry level (plus the shaper's
//     boost) and 3 dB above it, after loudness compensation. Gain
//     reduction left over from earlier, louder audio (a compression tail)
//     cannot squash a new hit, and the lift of a quiet gap cannot make one
//     burst. The guard fades in over the first 4 dB of the onset and back
//     out as the onset settles, and the drive and soft clipper step aside
//     in the same way. A dense, steady passage (a fast roll of the same
//     slice) has no onsets left to guard: it is compressed as a whole, and
//     the gain stays steady, so its hits keep their shape.
//   - Loudness compensation: the dry and wet power are each averaged over
//     ~0.75 s, and the wet is brought to the dry level (-18 .. +3 dB), so no
//     setting is much louder than bypass. It adapts faster for ~0.3 s after
//     each new roll. It holds while the input is near silent. It works on
//     the long-term level, so it does not undo the compression.
//   - Optional drive into a soft clipper on the wet signal for the most
//     distorted settings.
//   - Settings glide over ~10 ms and bypass fades over ~20 ms, so there are
//     no clicks at boundaries. When fully bypassed the buffer only goes
//     through the lookahead delay.

#ifndef OTT_LIB
#define OTT_LIB 1

// Fork 0.7.1: the OTT is switched off. It still made the output choppy
// during some effects. Uncomment to build it back in (see
// docs/fork/ROADMAP.md). Off, it uses no RAM or CPU and adds no latency.
// #define ECTOCORE_OTT 1

#if defined(INCLUDE_ECTOCORE) && defined(ECTOCORE_OTT)

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// break_knob.h (included later from ectocore.h) defines this.
extern uint16_t break_knob_set_point;

#define OTT_PPQN 192
// BREAK knob positions (0..1024)
#define OTT_KNOB_MIN 205   // 20 %
#define OTT_KNOB_LONG 307  // 30 %
#define OTT_KNOB_STEP 123  // 12 % per halving of the interval
// frames per control step (gain curve update)
#define OTT_CTL_SHIFT 4
#define OTT_CTL_FRAMES (1 << OTT_CTL_SHIFT)
// samples are shifted down by this before processing (nominal full scale on
// the headroom-scaled bus is 2^30, so 2^28 here)
#define OTT_PRESHIFT 2
#define OTT_FS_LOG2 28
// output soft knee (processing domain >> 13): starts at +3 dB over nominal,
// approaches +6 dB, the most the int32 bus can carry into the limiter
#define OTT_OUT_KNEE 46341
#define OTT_OUT_CEIL 65535
// mix is Q16; full fade = ~20 ms
#define OTT_MIX_ONE 65536
#define OTT_MIX_STEP (OTT_MIX_ONE / 55)
// log2 Q8 conversion: 1 dB = 256 / 6.0206
#define OTT_DB(x) ((int16_t)((x) * 42.52f))
// peak hold for the hiss floor: Q16 log2 per control step (~10 dB/s)
#define OTT_HOLD_DECAY 40
// transient shaper: ignore level wobble within 1.5 dB, limit the boost
#define OTT_TS_DEAD OTT_DB(1.5f)
#define OTT_TS_MAX OTT_DB(3.0f)
// transient guard reaches full strength this far into an onset
#define OTT_GUARD_RAMP OTT_DB(4.0f)
// lookahead in frames (power of two)
#define OTT_LOOK 128
// hiss floor: soft knee width, and boost backoff below it (Q2, 4 = 1 dB/dB)
#define OTT_FLOOR_KNEE OTT_DB(8.0f)
#define OTT_FLOOR_SLOPE 4
// loudness compensation: range, and the dry power (per 16-frame block, in
// (sample >> 16)^2 units) below which it holds (about -45 dB)
#define OTT_COMP_MIN OTT_DB(-18.0f)
#define OTT_COMP_MAX OTT_DB(3.0f)
#define OTT_LOUD_MIN (1 << 14)

// per-band envelope shifts (low, mid, high), per sample: the fastest attack,
// and the release before the rolled 0-1 extra. The release must be long
// against the band's waveform period, or the gain follows the wave.
static const uint8_t ott_atk_min[3] = {5, 4, 4};
static const uint8_t ott_rel_base[3] = {12, 11, 10};
// transient shaper slow-attack shifts, in control steps of 16 frames
// (11.6, 5.8, 2.9 ms)
static const uint8_t ott_ts_atk[3] = {5, 4, 3};

typedef struct {
  bool on;
  int16_t mix;       // Q8 wet amount, 0..256
  int16_t down_th;   // log2 Q8 re full scale
  int16_t down_k;    // Q8, 1 - 1/ratio
  int16_t up_th;     // log2 Q8
  int16_t up_k;      // Q8, 1 - 1/ratio
  int16_t lift_max;  // log2 Q8
  int16_t floor;     // log2 Q8
  int16_t range;     // log2 Q8: lift backs off below (recent peak - range)
  int16_t ts_att[3]; // Q8 transient boost per dB of onset, per band
  int16_t trim[3];   // log2 Q8 per band
  int16_t makeup;    // log2 Q8
  int16_t drive;     // log2 Q8, 0 = no drive stage
  uint8_t atk_shift;  // per-sample attack shift
  uint8_t rel_shift;  // extra release shift on top of ott_rel_base, 0..1
} OttParams;

typedef struct {
  // control side (timer)
  OttParams slot[2];
  volatile uint8_t pub;
  volatile uint32_t seq;
  bool ctl_on;
  uint32_t rolls;

  // audio side
  uint32_t seen;
  OttParams tgt;
  OttParams cur;  // smoothed copy of tgt (Q8 fields glide)
  bool running;
  bool gains_valid;
  int32_t a1[2], a2[2], b1[2], b2[2];      // band split, detection side
  int32_t la1[2], la2[2], lb1[2], lb2[2];  // band split, delayed audio
  int32_t look[OTT_LOOK][2];               // raw samples, always running
  uint16_t look_pos;
  // loudness compensation
  uint64_t acc_d, acc_w;  // power over the current control block
  int64_t pd, pw;         // averaged dry and wet power
  uint16_t loud_n;        // control steps since a reset or roll
  int32_t comp;           // log2 Q8
  int32_t comp_g, comp_dg;  // Q16 linear and per-sample step
  uint32_t env[3];
  uint8_t atk[3], rel[3];  // per-band envelope shifts (rolled, floored)
  int32_t slow[3];  // Q16 log2: transient shaper's slow envelope
  int32_t hold[3];  // Q16 log2: recent peak for the hiss floor
  int32_t g[3], dg[3];  // Q16 linear band gain and per-sample step
  int32_t drive_g, drive_dg;
  int32_t tw, tw_dg;  // Q16 transient guard weight (strongest band), for drive
  int32_t mix, mix_step;  // Q16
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
    ott_log_tab[i] = (uint16_t)(log2f(1.0f + (float)i / 256.0f) * 256.0f + 0.5f);
  }
  for (int i = 0; i < 256; i++) {
    ott_exp_tab[i] = (uint32_t)(exp2f((float)i / 256.0f) * 65536.0f + 0.5f);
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

static inline int32_t Ott_log2_64(uint64_t x) {
  uint32_t hi = (uint32_t)(x >> 32);
  if (hi) return Ott_log2(hi) + 32 * 256;
  return Ott_log2((uint32_t)x);
}

// 2^(q/256) in Q16, q clamped to [-16, +7] octaves
static inline int32_t Ott_exp2(int32_t q) {
  if (q < -16 * 256) q = -16 * 256;
  if (q > 7 * 256) q = 7 * 256;
  int32_t i = q >> 8;  // floor
  uint32_t base = ott_exp_tab[q & 0xFF];
  return i >= 0 ? (int32_t)(base << i) : (int32_t)(base >> (-i));
}

// ---------------------------------------------------------------------------
// control side

static uint8_t Ott_interval(uint16_t knob) {
  if (knob <= OTT_KNOB_LONG) return 64;
  uint16_t steps = (knob - OTT_KNOB_LONG) / OTT_KNOB_STEP + 1;
  if (steps > 6) steps = 6;
  return (uint8_t)(64 >> steps);
}

static float Ott_rand() {
  return (float)random_integer_in_range(0, 65535) / 65535.0f;
}

// One parameter's position (0 gentle .. 1 extreme): centred on its own
// response curve, spread wider and more likely to snap to an end as strength
// rises.
static float Ott_pick(float center, float s) {
  float tri = Ott_rand() + Ott_rand() - 1.0f;  // -1..1, peaked at 0
  float v = center + (0.12f + 0.55f * s) * tri;
  if (Ott_rand() < 0.6f * s * s) {
    v = Ott_rand() < 0.75f ? 1.0f : 0.0f;
  }
  if (v < 0.0f) v = 0.0f;
  if (v > 1.0f) v = 1.0f;
  return v;
}

static void Ott_roll(OttParams *p, float k) {
  // strength for this roll: up to the knob's strength
  float s = k * (0.4f + 0.6f * Ott_rand());
  float rs = sqrtf(s);
  // different response curve per parameter
  float v_mix = Ott_pick(rs, s);          // opens early
  float v_dth = Ott_pick(s, s);           // linear
  float v_ratio = Ott_pick(s * rs, s);    // s^1.5
  float v_lift = Ott_pick(s, s);          // linear
  float v_uth = Ott_pick(rs, s);          // opens early
  float v_tilt = Ott_pick(s * rs, s);     // s^1.5
  float v_speed = Ott_pick(s * s, s);     // late
  float v_drive = Ott_pick(s * s * s, s); // only near full right
  float v_punch = Ott_pick(rs, s);        // opens early
  float v_range = Ott_pick(s * s, s);     // late

  memset(p, 0, sizeof(OttParams));
  p->on = true;
  p->mix = (int16_t)(256.0f * (0.35f + 0.65f * v_mix));

  float down_th_db = -4.0f - 22.0f * v_dth;
  float down_k = 0.3f + 0.67f * v_ratio;  // ratio ~1.4:1 .. 30:1
  p->down_th = OTT_DB(down_th_db);
  p->down_k = (int16_t)(256.0f * down_k);

  // the upward threshold sits below the downward one
  p->up_th = OTT_DB(down_th_db - 4.0f - 16.0f * (1.0f - v_uth));
  p->up_k = (int16_t)(256.0f * (0.3f + 0.62f * v_lift));  // ~1.4:1 .. 12:1
  p->lift_max = OTT_DB(4.0f + 32.0f * v_lift);            // +4 .. +36 dB
  p->floor = OTT_DB(-60.0f);
  // how far below a band's recent peak quiet material still gets lifted
  p->range = OTT_DB(18.0f + 12.0f * v_range);  // 18 .. 30 dB

  // transient shaper: attack boost grows with punch (less on the low band,
  // which clips first); bands vary a little more from each other as
  // strength rises
  static const float att_band[3] = {0.6f, 0.85f, 1.0f};
  float att = 0.25f + 0.75f * v_punch;
  for (int b = 0; b < 3; b++) {
    float j = 1.0f + 0.4f * s * (Ott_rand() + Ott_rand() - 1.0f);
    p->ts_att[b] = (int16_t)(256.0f * att * att_band[b] * j);
  }

  float tilt_db = 9.0f * v_tilt;
  for (int b = 0; b < 3; b++) {
    p->trim[b] = OTT_DB(tilt_db * (Ott_rand() + Ott_rand() - 1.0f));
  }
  // band focus: one band pushed, another pulled right down
  if (Ott_rand() < 0.35f * s * s * s) {
    int up = random_integer_in_range(0, 2);
    int down = (up + random_integer_in_range(1, 2)) % 3;
    p->trim[up] += OTT_DB(6.0f * s);
    p->trim[down] -= OTT_DB(15.0f * s);
  }

  // bring the compressed peaks most of the way back up
  float makeup_db = -down_th_db * down_k * 0.5f;
  if (makeup_db > 12.0f) makeup_db = 12.0f;
  p->makeup = OTT_DB(makeup_db);

  p->drive = v_drive > 0.3f ? OTT_DB((v_drive - 0.3f) / 0.7f * 20.0f) : 0;

  // breaks: attack 1.45 .. 0.36 ms, release on the slower or faster of two
  p->atk_shift = (uint8_t)(6 - (int)(2.0f * v_speed + 0.5f));  // 6 .. 4
  p->rel_shift = (uint8_t)(1 - (int)(v_speed + 0.5f));         // 1 .. 0
}

static void Ott_publish(Ott *self, const OttParams *p) {
  uint8_t next = self->pub ^ 1;
  self->slot[next] = *p;
  self->pub = next;
  self->seq++;
}

// Called from the timer on every tick, after bpm_timer_counter++.
void Ott_clock(Ott *self, int32_t bpm_timer_counter, uint16_t knob) {
  if (self == NULL || bpm_timer_counter <= 0) return;
  if (bpm_timer_counter % OTT_PPQN != 0) return;
  uint32_t beat = (uint32_t)bpm_timer_counter / OTT_PPQN;
  if (knob > 1024) knob = 1024;
  if (beat % Ott_interval(knob) != 0) return;

  if (knob < OTT_KNOB_MIN) {
    if (self->ctl_on) {
      OttParams off;
      memset(&off, 0, sizeof(off));
      self->ctl_on = false;
      Ott_publish(self, &off);
    }
    return;
  }
  int32_t p_q10 = ((int32_t)knob - OTT_KNOB_MIN) * 1024 /
                  (1024 - OTT_KNOB_MIN);
  if (random_integer_in_range(0, 1023) >= p_q10) return;  // keep current

  OttParams p;
  Ott_roll(&p, (float)(knob - OTT_KNOB_MIN) / (float)(1024 - OTT_KNOB_MIN));
  self->ctl_on = true;
  self->rolls++;
  Ott_publish(self, &p);
}

// ---------------------------------------------------------------------------
// audio side

static inline int16_t Ott_glide(int16_t cur, int16_t tgt) {
  int16_t d = tgt - cur;
  if (d == 0) return cur;
  int16_t step = d / 8;
  if (step == 0) step = d > 0 ? 1 : -1;
  return cur + step;
}

static void Ott_reset_state(Ott *self) {
  for (int c = 0; c < 2; c++) {
    self->a1[c] = self->a2[c] = self->b1[c] = self->b2[c] = 0;
    self->la1[c] = self->la2[c] = self->lb1[c] = self->lb2[c] = 0;
  }
  self->acc_d = self->acc_w = 0;
  self->pd = self->pw = 0;
  self->loud_n = 0;
  self->comp = 0;
  self->comp_g = 65536;
  self->comp_dg = 0;
  self->tw = 0;
  self->tw_dg = 0;
  // start the envelopes at the downward threshold (neutral-ish)
  // Ott_exp2 is 2^(q/256 + 16); shift up to 2^(down_th/256 + 28)
  uint32_t e = (uint32_t)Ott_exp2(self->tgt.down_th) << (OTT_FS_LOG2 - 16);
  int32_t l16 = (Ott_log2(e) - OTT_FS_LOG2 * 256) * 256;
  for (int b = 0; b < 3; b++) {
    self->env[b] = e;
    self->slow[b] = l16;
    self->hold[b] = l16;
  }
  self->gains_valid = false;
  self->ctl_count = 0;
}

static inline uint32_t Ott_abs(int32_t x) {
  return x < 0 ? (uint32_t)(-(int64_t)x) : (uint32_t)x;
}

// max(L, fl) with a quadratic soft knee OTT_FLOOR_KNEE wide
static inline int32_t Ott_softfloor(int32_t L, int32_t fl) {
  const int32_t W = OTT_FLOOR_KNEE;
  const int32_t h = W >> 1;
  if (L >= fl + h) return L;
  if (L <= fl - h) return fl;
  int32_t u = L - fl + h;
  return fl + (u * u) / (2 * W);
}

// loudness compensation, once per control step
static void Ott_loudness(Ott *self) {
  uint8_t sh = self->loud_n < 256 ? 8 : (self->loud_n < 1024 ? 10 : 11);
  if (self->loud_n < 4096) self->loud_n++;
  self->pd += ((int64_t)self->acc_d - self->pd) >> sh;
  self->pw += ((int64_t)self->acc_w - self->pw) >> sh;
  self->acc_d = 0;
  self->acc_w = 0;
  if (self->pd > OTT_LOUD_MIN && self->pw > 0) {
    // power ratio -> amplitude: half the log
    int32_t ct = (Ott_log2_64((uint64_t)self->pd) -
                  Ott_log2_64((uint64_t)self->pw)) >> 1;
    if (ct < OTT_COMP_MIN) ct = OTT_COMP_MIN;
    if (ct > OTT_COMP_MAX) ct = OTT_COMP_MAX;
    int32_t d = ct - self->comp;
    if (d >= 32 || d <= -32) {
      self->comp += d >> 5;
    } else if (d > 0) {
      self->comp++;
    } else if (d < 0) {
      self->comp--;
    }
  }
  int32_t gt = Ott_exp2(self->comp);
  if (!self->gains_valid) self->comp_g = gt;
  self->comp_dg = (gt - self->comp_g) >> OTT_CTL_SHIFT;
}

static void Ott_control(Ott *self) {
  OttParams *c = &self->cur;
  const OttParams *t = &self->tgt;
  if (t->on) {
    c->down_th = Ott_glide(c->down_th, t->down_th);
    c->down_k = Ott_glide(c->down_k, t->down_k);
    c->up_th = Ott_glide(c->up_th, t->up_th);
    c->up_k = Ott_glide(c->up_k, t->up_k);
    c->lift_max = Ott_glide(c->lift_max, t->lift_max);
    c->floor = t->floor;
    c->range = Ott_glide(c->range, t->range);
    for (int b = 0; b < 3; b++) {
      c->trim[b] = Ott_glide(c->trim[b], t->trim[b]);
      c->ts_att[b] = Ott_glide(c->ts_att[b], t->ts_att[b]);
    }
    c->makeup = Ott_glide(c->makeup, t->makeup);
    c->drive = Ott_glide(c->drive, t->drive);
    c->atk_shift = t->atk_shift;
    c->rel_shift = t->rel_shift;
  }

  int32_t L_max = -32 * 256;
  int32_t w_max = 0;  // strongest transient guard, Q8
  for (int b = 0; b < 3; b++) {
    uint8_t atk = c->atk_shift > ott_atk_min[b] ? c->atk_shift : ott_atk_min[b];
    uint8_t rel = ott_rel_base[b] + c->rel_shift;
    self->atk[b] = atk;
    self->rel[b] = rel;

    int32_t L = Ott_log2(self->env[b]) - OTT_FS_LOG2 * 256;
    int32_t L16 = L * 256;
    if (L > L_max) L_max = L;

    // recent peak: jumps up, falls ~10 dB/s
    if (L16 > self->hold[b]) {
      self->hold[b] = L16;
    } else {
      self->hold[b] -= OTT_HOLD_DECAY;
    }
    // slow-attack copy of the level for the transient shaper; it falls with
    // the level at once, so it only ever trails at onsets
    if (L16 > self->slow[b]) {
      self->slow[b] += (L16 - self->slow[b]) >> ott_ts_atk[b];
    } else {
      self->slow[b] = L16;
    }

    // hiss floor: the higher of an absolute one and the band's recent peak
    // minus the rolled range. Lc is the level held at the floor through a
    // soft knee: the lift is computed from it, so it stops growing there,
    // and how far L is below it backs any boost off (lift, trim and makeup
    // alike), so silence, gaps and the noise under a decaying hit do not
    // swell into hiss
    int32_t fl = c->floor;
    int32_t rel_fl = (self->hold[b] >> 8) - c->range;
    if (rel_fl > fl) fl = rel_fl;
    int32_t Lc = Ott_softfloor(L, fl);

    int32_t gd = 0;
    if (L > c->down_th) {
      gd -= ((L - c->down_th) * c->down_k) >> 8;
    }
    if (Lc < c->up_th) {
      int32_t lift = ((c->up_th - Lc) * c->up_k) >> 8;
      if (lift > c->lift_max) lift = c->lift_max;
      gd += lift;
    }
    gd += c->trim[b] + c->makeup;
    if (Lc > L && gd > 0) {
      gd -= ((Lc - L) * OTT_FLOOR_SLOPE) >> 2;
      if (gd < 0) gd = 0;
    }
    // transient shaper: boost by how far the level is ahead of its
    // slow-attack copy
    int32_t D = L - (self->slow[b] >> 8);
    if (D > OTT_TS_DEAD) {
      int32_t ts = ((D - OTT_TS_DEAD) * c->ts_att[b]) >> 8;
      if (ts > OTT_TS_MAX) ts = OTT_TS_MAX;
      gd += ts;
      // transient guard: hold the gain, after loudness compensation,
      // between the dry level plus the shaper's boost and 3 dB above dry
      int32_t w = ((D - OTT_TS_DEAD) << 8) / OTT_GUARD_RAMP;
      if (w > 256) w = 256;
      int32_t lo = -self->comp + ts;
      int32_t hi = -self->comp + OTT_TS_MAX;
      int32_t gg = gd < lo ? lo : (gd > hi ? hi : gd);
      gd += ((gg - gd) * w) >> 8;
      if (w > w_max) w_max = w;
    }
    int32_t gt = Ott_exp2(gd);
    if (!self->gains_valid) self->g[b] = gt;
    self->dg[b] = (gt - self->g[b]) >> OTT_CTL_SHIFT;
  }
  // drive backs off below the floor too
  int32_t drive_q = c->drive;
  if (L_max < c->floor) {
    drive_q -= (c->floor - L_max) * 2;
    if (drive_q < 0) drive_q = 0;
  }
  // the drive steps aside for transients
  drive_q = (drive_q * (256 - w_max)) >> 8;
  int32_t tw_t = w_max << 8;
  if (!self->gains_valid) self->tw = tw_t;
  self->tw_dg = (tw_t - self->tw) >> OTT_CTL_SHIFT;
  int32_t drive_t = Ott_exp2(drive_q);
  if (!self->gains_valid) self->drive_g = drive_t;
  self->drive_dg = (drive_t - self->drive_g) >> OTT_CTL_SHIFT;
  Ott_loudness(self);
  self->gains_valid = true;

  // wet amount glides between rolls and fades in/out over ~20 ms
  int32_t mix_t = 0;
  if (t->on) {
    c->mix = Ott_glide(c->mix, t->mix);
    mix_t = (int32_t)c->mix << 8;
  }
  int32_t d = mix_t - self->mix;
  if (d > OTT_MIX_STEP) d = OTT_MIX_STEP;
  if (d < -OTT_MIX_STEP) d = -OTT_MIX_STEP;
  self->mix_step = d >> OTT_CTL_SHIFT;
  if (self->mix_step == 0 && d != 0) {
    self->mix = mix_t;  // close the last few counts
  }
}

// soft clip around nominal full scale (2^28 in the processing domain)
static inline int32_t Ott_softclip(int64_t v) {
  const uint32_t T = 1u << 15;
  uint64_t a = v < 0 ? (uint64_t)(-v) : (uint64_t)v;
  a >>= 13;
  if (a > (1u << 30)) a = 1u << 30;
  uint32_t y = T - (uint32_t)((1u << 30) / (T + (uint32_t)a));
  int32_t out = (int32_t)(y << 13);
  return v < 0 ? -out : out;
}

// soft knee on the OTT output, so a transient that slips past the envelope
// never hard-clips on the int32 bus (the limiter takes it from here)
static inline int32_t Ott_outclip(int64_t v) {
  uint64_t a = v < 0 ? (uint64_t)(-v) : (uint64_t)v;
  if (a <= ((uint64_t)OTT_OUT_KNEE << 13)) return (int32_t)v;
  const uint32_t R = OTT_OUT_CEIL - OTT_OUT_KNEE;
  uint64_t d64 = (a >> 13) - OTT_OUT_KNEE;
  uint32_t d = d64 > 0xFFFFu ? 0xFFFFu : (uint32_t)d64;
  uint32_t y = OTT_OUT_KNEE + (R * d) / (R + d);
  int32_t out = (int32_t)(y << 13);
  return v < 0 ? -out : out;
}

// The lookahead delay alone, so the latency is the same whether the OTT
// runs or not.
static void Ott_delay(Ott *self, int32_t *samples, uint16_t num_samples) {
  for (uint16_t i = 0; i < num_samples; i++) {
    for (int c = 0; c < 2; c++) {
      int32_t y = self->look[self->look_pos][c];
      self->look[self->look_pos][c] = samples[i * 2 + c];
      samples[i * 2 + c] = y;
    }
    self->look_pos = (self->look_pos + 1) & (OTT_LOOK - 1);
  }
}

// Muted path: no OTT, but the delay still runs; fade the OTT back in from
// dry afterwards (stale filter state).
void Ott_mute(Ott *self, int32_t *samples, uint16_t num_samples) {
  if (self == NULL) return;
  self->mix = 0;
  self->mix_step = 0;
  Ott_delay(self, samples, num_samples);
}

void Ott_process(Ott *self, int32_t *samples, uint16_t num_samples) {
  if (self == NULL) return;

  uint32_t seq = self->seq;
  if (seq != self->seen) {
    self->seen = seq;
    self->tgt = self->slot[self->pub];
    if (self->tgt.on && !self->running) {
      self->cur = self->tgt;
      self->cur.mix = 0;  // fade in from dry
      self->mix = 0;
      Ott_reset_state(self);
      self->running = true;
    } else if (self->tgt.on && self->loud_n > 256) {
      // new settings: let the loudness compensation catch up faster
      self->loud_n = 256;
    }
  }
  if (!self->running) {
    Ott_delay(self, samples, num_samples);
    return;
  }

  for (uint16_t i = 0; i < num_samples; i++) {
    if (self->ctl_count == 0) Ott_control(self);
    self->ctl_count = (self->ctl_count + 1) & (OTT_CTL_FRAMES - 1);

    int32_t det[3][2];   // bands of the input now (envelopes)
    int32_t band[3][2];  // bands of the input OTT_LOOK frames ago (audio)
    int32_t dry[2];
    for (int c = 0; c < 2; c++) {
      int32_t raw = samples[i * 2 + c];
      int32_t x = raw >> OTT_PRESHIFT;
      int32_t y = self->look[self->look_pos][c] >> OTT_PRESHIFT;
      self->look[self->look_pos][c] = raw;
      self->a1[c] += (x - self->a1[c]) >> 5;
      self->a2[c] += (self->a1[c] - self->a2[c]) >> 5;
      self->b1[c] += (x - self->b1[c]) >> 1;
      self->b2[c] += (self->b1[c] - self->b2[c]) >> 1;
      det[0][c] = self->a2[c];
      det[1][c] = self->b2[c] - self->a2[c];
      det[2][c] = x - self->b2[c];
      dry[c] = y;
      self->la1[c] += (y - self->la1[c]) >> 5;
      self->la2[c] += (self->la1[c] - self->la2[c]) >> 5;
      self->lb1[c] += (y - self->lb1[c]) >> 1;
      self->lb2[c] += (self->lb1[c] - self->lb2[c]) >> 1;
      band[0][c] = self->la2[c];
      band[1][c] = self->lb2[c] - self->la2[c];
      band[2][c] = y - self->lb2[c];
    }
    self->look_pos = (self->look_pos + 1) & (OTT_LOOK - 1);

    int64_t wet[2] = {0, 0};
    for (int b = 0; b < 3; b++) {
      uint32_t al = Ott_abs(det[b][0]);
      uint32_t ar = Ott_abs(det[b][1]);
      uint32_t a = al > ar ? al : ar;
      uint32_t e = self->env[b];
      if (a > e) {
        e += (a - e) >> self->atk[b];
      } else {
        e -= (e - a) >> self->rel[b];
      }
      self->env[b] = e;
      self->g[b] += self->dg[b];
      int64_t g = self->g[b];
      wet[0] += ((int64_t)band[b][0] * g) >> 16;
      wet[1] += ((int64_t)band[b][1] * g) >> 16;
    }

    self->drive_g += self->drive_dg;
    self->comp_g += self->comp_dg;
    self->tw += self->tw_dg;
    bool drive = self->cur.drive > 0 || self->drive_g > 65536;
    self->mix += self->mix_step;
    if (self->mix < 0) self->mix = 0;
    if (self->mix > OTT_MIX_ONE) self->mix = OTT_MIX_ONE;
    int64_t mix = self->mix;

    for (int c = 0; c < 2; c++) {
      int64_t w = wet[c];
      if (drive) {
        // soft clip, faded out by the transient guard
        int64_t wd = (w * self->drive_g) >> 16;
        int64_t sc = Ott_softclip(wd);
        w = sc + (((wd - sc) * self->tw) >> 16);
      }
      // loudness: measure dry and wet, then bring the wet to the dry level
      int32_t d16 = dry[c] >> 16;
      int64_t w64 = w >> 16;
      int32_t w16 = w64 > 32767 ? 32767 : (w64 < -32767 ? -32767 : (int32_t)w64);
      self->acc_d += (uint32_t)(d16 * d16);
      self->acc_w += (uint32_t)(w16 * w16);
      w = (w * self->comp_g) >> 16;
      int64_t out = dry[c] + (((w - dry[c]) * mix) >> 16);
      samples[i * 2 + c] = Ott_outclip(out) << OTT_PRESHIFT;
    }
  }

  // fully faded out and switched off: stop touching the buffer
  if (!self->tgt.on && self->mix == 0) {
    self->running = false;
  }
}

#endif  // INCLUDE_ECTOCORE && ECTOCORE_OTT
#endif  // OTT_LIB
