// Clock-synced triplet beat repeat (Ectocore fork: replaces the delay FX).
//
// The timer (192 PPQN) calls TripletRepeat_clock() on every tick. When the
// effect is switched on it waits for the next triplet grid line, records one
// triplet-length window of the output, then loops that window. Every later
// grid line re-aligns the loop start to the clock.
//
// The window length comes from the measured beat length in output frames
// (timer beats counted against audio frames), not from the nominal BPM, so
// timer calibration or an external clock that does not land exactly on the
// BPM value cannot make the loop drift against the grid.
//
// The audio worker calls TripletRepeat_process() on the 32-bit stereo output.
// Timer -> audio communication uses sequence counters only, so neither side
// blocks the other.

#ifndef TRIPLETREPEAT_LIB
#define TRIPLETREPEAT_LIB 1

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

// 10240 stereo int16 frames = 40 KB, the same footprint as the tape delay it
// replaces. Fits an 1/8-note triplet down to ~88 BPM; slower tempos fall back
// to 1/16 (and then 1/32) triplets.
#define TRIPLETREPEAT_MAX_FRAMES 10240
#define TRIPLETREPEAT_PPQN 192
#define TRIPLETREPEAT_SAMPLE_RATE 44100
// Per-repeat declick ramp and dry/wet ramp, in frames.
#define TRIPLETREPEAT_FADE 48
#define TRIPLETREPEAT_MIX_STEPS 256

enum {
  TRIPLETREPEAT_OFF = 0,
  TRIPLETREPEAT_ARMED,    // waiting for the next grid line
  TRIPLETREPEAT_CAPTURE,  // recording one window (output stays dry)
  TRIPLETREPEAT_LOOP,     // playing the window
};

typedef struct TripletRepeat {
  int16_t buffer[TRIPLETREPEAT_MAX_FRAMES * 2];
  // control side (timer / update_fx)
  volatile bool active;
  volatile uint8_t ticks;       // requested grid in timer ticks (64 = 1/8T)
  volatile uint8_t grid_ticks;  // grid actually used (fits the buffer)
  volatile float bpm;
  volatile uint32_t sync_seq;   // every grid line while active
  volatile uint32_t beat_seq;   // every beat (192 ticks), always
  volatile uint32_t arm_seq;    // every switch-on
  // audio side
  uint32_t seen_seq;
  uint32_t beat_seen;
  uint32_t arm_seen;
  uint32_t frame_clock;         // output frames processed
  uint32_t beat_frame_last;     // frame_clock at the last beat
  uint32_t ref_frame;           // frame_clock at the first measured beat
  uint32_t ref_beats;           // contiguous beats since ref_frame
  float ref_bpm;
  uint8_t state;
  bool rearm;         // re-capture at the next grid line
  uint32_t length;
  uint32_t write;
  uint32_t read;
  uint32_t since_wrap;
  int32_t fade;       // >0 while fading the current repeat out before restart
  int32_t mix;        // 0 = dry, TRIPLETREPEAT_MIX_STEPS = fully repeated
} TripletRepeat;

TripletRepeat *TripletRepeat_malloc() {
  TripletRepeat *self = (TripletRepeat *)malloc(sizeof(TripletRepeat));
  if (self == NULL) return NULL;
  for (uint32_t i = 0; i < TRIPLETREPEAT_MAX_FRAMES * 2; i++) {
    self->buffer[i] = 0;
  }
  self->active = false;
  self->ticks = 64;
  self->grid_ticks = 64;
  self->bpm = 120.0f;
  self->sync_seq = 0;
  self->beat_seq = 0;
  self->seen_seq = 0;
  self->beat_seen = 0;
  self->arm_seq = 0;
  self->arm_seen = 0;
  self->frame_clock = 0;
  self->beat_frame_last = 0;
  self->ref_frame = 0;
  self->ref_beats = 0;
  self->ref_bpm = 0.0f;
  self->state = TRIPLETREPEAT_OFF;
  self->rearm = false;
  self->length = 0;
  self->write = 0;
  self->read = 0;
  self->since_wrap = 0;
  self->fade = 0;
  self->mix = 0;
  return self;
}

static inline float TripletRepeat_nominal_beat(float bpm) {
  if (bpm < 1.0f) bpm = 1.0f;
  return (float)TRIPLETREPEAT_SAMPLE_RATE * 60.0f / bpm;
}

// Largest triplet grid <= `ticks` whose window fits the buffer (2% margin).
static uint8_t TripletRepeat_fit(float bpm, uint8_t ticks) {
  float beat = TripletRepeat_nominal_beat(bpm);
  while (ticks > 8 && beat * (float)ticks * 1.02f /
                              (float)TRIPLETREPEAT_PPQN >
                          (float)TRIPLETREPEAT_MAX_FRAMES) {
    ticks /= 2;
  }
  return ticks;
}

// Called from update_fx. `ticks` must divide 192: 64 = 1/8T, 32 = 1/16T.
void TripletRepeat_set_active(TripletRepeat *self, bool on, uint8_t ticks) {
  if (self == NULL) return;
  if (on) {
    self->ticks = ticks;
    if (!self->active) self->arm_seq++;
  }
  self->active = on;
}

bool TripletRepeat_busy(TripletRepeat *self) {
  return self != NULL && (self->active || self->state != TRIPLETREPEAT_OFF);
}

// Called from the timer on every tick, after bpm_timer_counter advances.
void TripletRepeat_clock(TripletRepeat *self, int32_t bpm_timer_counter,
                         float bpm) {
  if (self == NULL || bpm_timer_counter < 0) return;
  self->bpm = bpm;
  if (bpm_timer_counter % TRIPLETREPEAT_PPQN == 0) {
    self->beat_seq++;
  }
  if (!self->active) return;
  uint8_t ticks = TripletRepeat_fit(bpm, self->ticks);
  if (bpm_timer_counter % ticks != 0) return;
  self->grid_ticks = ticks;
  self->sync_seq++;
}

// Audio side: track the beat length in output frames.
static void TripletRepeat_measure(TripletRepeat *self) {
  uint32_t bs = self->beat_seq;
  if (bs == self->beat_seen) return;
  float bpm = self->bpm;
  float nominal = TripletRepeat_nominal_beat(bpm);
  uint32_t gap = self->frame_clock - self->beat_frame_last;
  // An external clock's tempo is rounded to a whole BPM and flips by one
  // now and then; only a real tempo change (over 2 %) restarts the average.
  float dbpm = bpm - self->ref_bpm;
  if (dbpm < 0.0f) dbpm = -dbpm;
  bool contiguous = bs - self->beat_seen == 1 &&
                    dbpm <= self->ref_bpm * 0.02f &&
                    (float)gap > nominal * 0.5f && (float)gap < nominal * 1.5f;
  if (contiguous && self->ref_beats < 0xFFFF) {
    self->ref_beats++;
  } else {
    // tempo change, transport restart or a skipped beat: start again
    self->ref_bpm = bpm;
    self->ref_frame = self->frame_clock;
    self->ref_beats = 0;
  }
  self->beat_frame_last = self->frame_clock;
  self->beat_seen = bs;
}

// Window length for the grid now in use.
static uint32_t TripletRepeat_window(TripletRepeat *self) {
  float beat = TripletRepeat_nominal_beat(self->bpm);
  if (self->ref_beats >= 2) {
    beat = (float)(self->beat_frame_last - self->ref_frame) /
           (float)self->ref_beats;
  }
  float f = beat * (float)self->grid_ticks / (float)TRIPLETREPEAT_PPQN;
  if (f > (float)TRIPLETREPEAT_MAX_FRAMES) f = TRIPLETREPEAT_MAX_FRAMES;
  if (f < 4.0f * TRIPLETREPEAT_FADE) f = 4.0f * TRIPLETREPEAT_FADE;
  return (uint32_t)(f + 0.5f);
}

static inline int16_t TripletRepeat_clip16(int32_t v) {
  if (v > 32767) return 32767;
  if (v < -32768) return -32768;
  return (int16_t)v;
}

static inline void TripletRepeat_restart(TripletRepeat *self) {
  self->read = 0;
  self->since_wrap = 0;
  self->fade = 0;
  self->state = TRIPLETREPEAT_LOOP;
}

static void __not_in_flash_func(TripletRepeat_run)(TripletRepeat *self,
                                                   int32_t *samples,
                                                   unsigned int nr_samples,
                                                   bool allow_active) {
  if (self == NULL) return;
  TripletRepeat_measure(self);
  self->frame_clock += nr_samples;
  bool active = allow_active && self->active;
  if (!active && self->state == TRIPLETREPEAT_OFF) {
    self->seen_seq = self->sync_seq;
    return;
  }

  // Grid line(s) since the last block. Audio blocks are ~10 ms, so the clock
  // is seen with block granularity: a grid line seen within one block of a
  // natural wrap is the line that wrap already honoured.
  uint32_t seq = self->sync_seq;
  bool sync = seq != self->seen_seq;
  self->seen_seq = seq;
  const uint32_t ignore_window = nr_samples + TRIPLETREPEAT_FADE;

  if (!active) {
    if (self->state == TRIPLETREPEAT_ARMED ||
        self->state == TRIPLETREPEAT_CAPTURE) {
      self->state = TRIPLETREPEAT_OFF;
      self->mix = 0;
      return;
    }
  } else if (self->state == TRIPLETREPEAT_OFF) {
    self->state = TRIPLETREPEAT_ARMED;
  }
  // Switched on again while the last repeat was still fading out: capture
  // fresh audio at the next grid line instead of reviving the old window.
  if (active && self->arm_seq != self->arm_seen &&
      self->state == TRIPLETREPEAT_LOOP) {
    self->rearm = true;
  }
  self->arm_seen = self->arm_seq;

  if (sync && active) {
    switch (self->state) {
      case TRIPLETREPEAT_ARMED:
        self->length = TripletRepeat_window(self);
        self->write = 0;
        self->state = TRIPLETREPEAT_CAPTURE;
        break;
      case TRIPLETREPEAT_CAPTURE:
        // The window is sized from the measured beat, so this is the grid
        // line its end honours; seeing it a block early is only jitter.
        break;
      case TRIPLETREPEAT_LOOP:
        if (self->rearm) {
          self->rearm = false;
          self->length = TripletRepeat_window(self);
          self->write = 0;
          self->state = TRIPLETREPEAT_CAPTURE;
          break;
        }
        // Already wrapped just before this grid line: treat it as this one.
        if (self->since_wrap > ignore_window && self->fade == 0) {
          self->fade = TRIPLETREPEAT_FADE;  // fade out, then restart
        }
        break;
      default:
        break;
    }
  }

  for (unsigned int i = 0; i < nr_samples; i++) {
    int32_t dry_l = samples[i * 2 + 0];
    int32_t dry_r = samples[i * 2 + 1];
    int32_t wet_l = dry_l;
    int32_t wet_r = dry_r;
    bool wet_valid = false;

    if (self->state == TRIPLETREPEAT_CAPTURE) {
      self->buffer[self->write * 2 + 0] = TripletRepeat_clip16(dry_l >> 16);
      self->buffer[self->write * 2 + 1] = TripletRepeat_clip16(dry_r >> 16);
      self->write++;
      if (self->write >= self->length) {
        TripletRepeat_restart(self);
        // The live window just played; the first repeat begins now.
      }
    } else if (self->state == TRIPLETREPEAT_LOOP) {
      uint32_t r = self->read;
      int32_t gain = TRIPLETREPEAT_FADE;
      if (r < TRIPLETREPEAT_FADE) gain = r;
      if (self->length - r <= TRIPLETREPEAT_FADE)
        gain = (int32_t)(self->length - r) - 1;
      if (self->fade > 0 && self->fade - 1 < gain) gain = self->fade - 1;
      if (gain < 0) gain = 0;
      wet_l = ((int32_t)self->buffer[r * 2 + 0] << 16) / TRIPLETREPEAT_FADE *
              gain;
      wet_r = ((int32_t)self->buffer[r * 2 + 1] << 16) / TRIPLETREPEAT_FADE *
              gain;
      wet_valid = true;
      self->read++;
      self->since_wrap++;
      if (self->fade > 0) {
        self->fade--;
        if (self->fade == 0) {
          TripletRepeat_restart(self);
        }
      } else if (self->read >= self->length) {
        TripletRepeat_restart(self);
      }
    }

    // Dry/wet ramp: in once looping, out when switched off.
    bool want_wet = active && self->state == TRIPLETREPEAT_LOOP;
    if (want_wet) {
      if (self->mix < TRIPLETREPEAT_MIX_STEPS) self->mix++;
    } else if (self->mix > 0) {
      self->mix--;
    }
    if (wet_valid && self->mix > 0) {
      int32_t m = self->mix;
      int32_t d = TRIPLETREPEAT_MIX_STEPS - m;
      samples[i * 2 + 0] = (dry_l >> 8) * d + (wet_l >> 8) * m;
      samples[i * 2 + 1] = (dry_r >> 8) * d + (wet_r >> 8) * m;
    }
    if (!active && self->mix == 0 && self->state != TRIPLETREPEAT_OFF) {
      self->state = TRIPLETREPEAT_OFF;
    }
  }
}

// Normal output path.
void __not_in_flash_func(TripletRepeat_process)(TripletRepeat *self,
                                                int32_t *samples,
                                                unsigned int nr_samples) {
  TripletRepeat_run(self, samples, nr_samples, true);
}

// Muted output path: only lets a repeat that is already playing fade out, so
// a held repeat never keeps looping over a muted or stopped source.
void __not_in_flash_func(TripletRepeat_process_tail)(TripletRepeat *self,
                                                     int32_t *samples,
                                                     unsigned int nr_samples) {
  TripletRepeat_run(self, samples, nr_samples, false);
}

void TripletRepeat_free(TripletRepeat *self) { free(self); }

#endif /* TRIPLETREPEAT_LIB */
