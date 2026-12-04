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
//   - Per band, a stereo-linked peak envelope sets the gain. The gain curve
//     is computed in the log2 domain (Q8, 1 unit = 6.02 dB / 256) every 16
//     frames and interpolated per sample.
//   - Quiet signals are lifted only down to a floor, so silence and gaps do
//     not swell into hiss. The floor follows each band's recent peak (a
//     rolled range below it, decaying ~20 dB/s), so the noise floor of a
//     loud, hissy sample is not pulled up into its decay tails.
//   - Each band's envelope has a release floor long enough not to follow the
//     waveform (bass at fast settings was turning to grit).
//   - A transient shaper per band, at control rate in the log domain: a slow
//     envelope of the band level is compared with the fast one. Above it
//     (an onset) the band gets an attack boost; below it (a decay) the band
//     is tightened. This puts back the punch that compression squashes and
//     keeps lifted tails short. It adds no per-sample work.
//   - Optional drive into a soft clipper on the wet signal for the most
//     distorted settings.
//   - Settings glide over ~10 ms and bypass fades over ~20 ms, so there are
//     no clicks at boundaries. When fully bypassed the buffer is untouched.

#ifndef OTT_LIB
#define OTT_LIB 1
#ifdef INCLUDE_ECTOCORE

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
// peak hold for the hiss floor: Q16 log2 per control step (~20 dB/s)
#define OTT_HOLD_DECAY 80
// transient shaper: ignore level wobble within +/-1.5 dB, limit its gain
#define OTT_TS_DEAD OTT_DB(1.5f)
#define OTT_TS_MAX OTT_DB(9.0f)
#define OTT_TS_MIN OTT_DB(-18.0f)

// per-band envelope floors (low, mid, high): the release must be long
// against the band's waveform period, or the gain follows the wave
static const uint8_t ott_atk_min[3] = {4, 2, 2};
static const uint8_t ott_rel_min[3] = {13, 11, 7};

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
  int16_t ts_sus[3]; // Q8 cut per dB of decay, per band
  int16_t trim[3];   // log2 Q8 per band
  int16_t makeup;    // log2 Q8
  int16_t drive;     // log2 Q8, 0 = no drive stage
  uint8_t atk_shift;
  uint8_t rel_shift;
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
  int32_t a1[2], a2[2], b1[2], b2[2];
  uint32_t env[3];
  uint8_t atk[3], rel[3];  // per-band envelope shifts (rolled, floored)
  int32_t slow[3];  // Q16 log2: transient shaper's slow envelope
  int32_t hold[3];  // Q16 log2: recent peak for the hiss floor
  int32_t g[3], dg[3];  // Q16 linear band gain and per-sample step
  int32_t drive_g, drive_dg;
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
  float v_tight = Ott_pick(s, s);         // linear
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
  // which clips first), decay tightening with tight; bands vary a little
  // more from each other as strength rises
  static const float att_band[3] = {0.6f, 0.85f, 1.0f};
  float att = 0.3f + 1.2f * v_punch;
  float sus = 0.2f + 1.0f * v_tight;
  for (int b = 0; b < 3; b++) {
    float j = 1.0f + 0.4f * s * (Ott_rand() + Ott_rand() - 1.0f);
    p->ts_att[b] = (int16_t)(256.0f * att * att_band[b] * j);
    p->ts_sus[b] = (int16_t)(256.0f * sus * j);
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

  p->atk_shift = (uint8_t)(7 - (int)(5.0f * v_speed + 0.5f));   // 7 .. 2
  p->rel_shift = (uint8_t)(12 - (int)(6.0f * v_speed + 0.5f));  // 12 .. 6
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
  }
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
      c->ts_sus[b] = Ott_glide(c->ts_sus[b], t->ts_sus[b]);
    }
    c->makeup = Ott_glide(c->makeup, t->makeup);
    c->drive = Ott_glide(c->drive, t->drive);
    c->atk_shift = t->atk_shift;
    c->rel_shift = t->rel_shift;
  }

  int32_t L_max = -32 * 256;
  for (int b = 0; b < 3; b++) {
    uint8_t atk = c->atk_shift > ott_atk_min[b] ? c->atk_shift : ott_atk_min[b];
    uint8_t rel = c->rel_shift > ott_rel_min[b] ? c->rel_shift : ott_rel_min[b];
    self->atk[b] = atk;
    self->rel[b] = rel;

    int32_t L = Ott_log2(self->env[b]) - OTT_FS_LOG2 * 256;
    int32_t L16 = L * 256;
    if (L > L_max) L_max = L;

    // recent peak: jumps up, falls ~20 dB/s
    if (L16 > self->hold[b]) {
      self->hold[b] = L16;
    } else {
      self->hold[b] -= OTT_HOLD_DECAY;
    }
    // slow envelope for the transient shaper: attack ~2x the fast one's
    // (in control steps of 16 frames), release ~4x
    {
      int32_t s = self->slow[b];
      uint8_t k = L16 > s ? (uint8_t)(atk + 1) : (uint8_t)(rel - 2);
      s += (L16 - s) >> k;
      self->slow[b] = s;
    }

    int32_t gd = 0;
    if (L > c->down_th) {
      gd -= ((L - c->down_th) * c->down_k) >> 8;
    }
    if (L < c->up_th) {
      int32_t lift = ((c->up_th - L) * c->up_k) >> 8;
      if (lift > c->lift_max) lift = c->lift_max;
      if (lift > 0) gd += lift;
    }
    gd += c->trim[b] + c->makeup;
    // below the floor, back any boost off (lift, trim and makeup alike) so
    // silence, gaps and the noise under a decaying hit do not swell into
    // hiss. The floor is the higher of an absolute one and the band's
    // recent peak minus the rolled range.
    int32_t fl = c->floor;
    int32_t rel_fl = (self->hold[b] >> 8) - c->range;
    if (rel_fl > fl) fl = rel_fl;
    if (L < fl && gd > 0) {
      gd -= (fl - L) * 3;
      if (gd < 0) gd = 0;
    }
    // transient shaper
    {
      int32_t D = L - (self->slow[b] >> 8);
      int32_t ts = 0;
      if (D > OTT_TS_DEAD) {
        ts = ((D - OTT_TS_DEAD) * c->ts_att[b]) >> 8;
      } else if (D < -OTT_TS_DEAD) {
        ts = ((D + OTT_TS_DEAD) * c->ts_sus[b]) >> 8;
      }
      if (ts > OTT_TS_MAX) ts = OTT_TS_MAX;
      if (ts < OTT_TS_MIN) ts = OTT_TS_MIN;
      gd += ts;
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
  int32_t drive_t = Ott_exp2(drive_q);
  if (!self->gains_valid) self->drive_g = drive_t;
  self->drive_dg = (drive_t - self->drive_g) >> OTT_CTL_SHIFT;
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

// Fade from silence after the muted path (stale filter state).
void Ott_mute(Ott *self) {
  if (self == NULL) return;
  self->mix = 0;
  self->mix_step = 0;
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
    }
  }
  if (!self->running) return;

  for (uint16_t i = 0; i < num_samples; i++) {
    if (self->ctl_count == 0) Ott_control(self);
    self->ctl_count = (self->ctl_count + 1) & (OTT_CTL_FRAMES - 1);

    int32_t band[3][2];
    int32_t dry[2];
    for (int c = 0; c < 2; c++) {
      int32_t x = samples[i * 2 + c] >> OTT_PRESHIFT;
      dry[c] = x;
      self->a1[c] += (x - self->a1[c]) >> 5;
      self->a2[c] += (self->a1[c] - self->a2[c]) >> 5;
      self->b1[c] += (x - self->b1[c]) >> 1;
      self->b2[c] += (self->b1[c] - self->b2[c]) >> 1;
      band[0][c] = self->a2[c];
      band[1][c] = self->b2[c] - self->a2[c];
      band[2][c] = x - self->b2[c];
    }

    int64_t wet[2] = {0, 0};
    for (int b = 0; b < 3; b++) {
      uint32_t al = Ott_abs(band[b][0]);
      uint32_t ar = Ott_abs(band[b][1]);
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
    bool drive = self->cur.drive > 0 || self->drive_g > 65536;
    self->mix += self->mix_step;
    if (self->mix < 0) self->mix = 0;
    if (self->mix > OTT_MIX_ONE) self->mix = OTT_MIX_ONE;
    int64_t mix = self->mix;

    for (int c = 0; c < 2; c++) {
      int64_t w = wet[c];
      if (drive) {
        w = Ott_softclip((w * self->drive_g) >> 16);
      }
      int64_t out = dry[c] + (((w - dry[c]) * mix) >> 16);
      samples[i * 2 + c] = Ott_outclip(out) << OTT_PRESHIFT;
    }
  }

  // fully faded out and switched off: stop touching the buffer
  if (!self->tgt.on && self->mix == 0) {
    self->running = false;
  }
}

#endif  // INCLUDE_ECTOCORE
#endif  // OTT_LIB
