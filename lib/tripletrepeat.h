// Clock-synced triplet beat repeat (Ectocore fork: replaces the delay FX).
//
// Each trigger plays one short burst lasting one or two slices:
//
//   1. armed: waits for the next slice to start (the audio block in which a
//      newly published slice phase is applied, so the burst starts exactly
//      on the slice, which follows the external clock when there is one);
//   2. capture: the first triplet window of that slice plays live and is
//      recorded. The window is a triplet of the burst, (slice length x
//      slices) / 3, halved `shift` times (smaller triplets further right on
//      the BREAK knob), so a burst is one live window plus 2, 5 or 11
//      repeats;
//   3. loop: the window repeats until the burst's last slice ends, then it
//      fades out under the next slice and switches itself off.
//
// The window is sized from the measured beat length in output frames (timer
// beats counted against audio frames), not the nominal BPM, so timer
// calibration or a rounded external-clock tempo cannot make it miss the slice.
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
// replaces. Longer windows fall back to half (then quarter) length.
#define TRIPLETREPEAT_MAX_FRAMES 10240
#define TRIPLETREPEAT_PPQN 192
#define TRIPLETREPEAT_SAMPLE_RATE 44100
// Per-repeat declick ramp and dry/wet ramp, in frames.
#define TRIPLETREPEAT_FADE 48
#define TRIPLETREPEAT_MIX_STEPS 256
// dry/wet ramp per frame: 256 / 8 = 32 frames (0.7 ms; was 256 frames), so
// the first repeat and the slice after the burst keep their attacks
// (lib/slice_fade.h)
#define TRIPLETREPEAT_MIX_RATE 8

enum {
  TRIPLETREPEAT_OFF = 0,
  TRIPLETREPEAT_ARMED,    // waiting for the next slice
  TRIPLETREPEAT_CAPTURE,  // recording one window (output stays dry)
  TRIPLETREPEAT_LOOP,     // playing the window
};

typedef struct TripletRepeat {
  int16_t buffer[TRIPLETREPEAT_MAX_FRAMES * 2];
  // control side (timer / update_fx)
  volatile float bpm;
  volatile uint32_t beat_seq;     // every beat (192 ticks), always
  volatile uint32_t arm_seq;      // every trigger
  volatile uint8_t req_slices;    // burst length in slices (1 or 2)
  volatile uint16_t req_ticks;    // window in timer ticks
  volatile uint32_t req_burst;    // whole burst in timer ticks
  volatile uint32_t publish_seq;  // every published slice phase
  // audio side
  uint32_t beat_seen;
  uint32_t arm_seen;
  uint32_t publish_seen;
  bool onset_block;               // this block starts a newly published slice
  uint32_t frame_clock;           // output frames processed
  uint32_t beat_frame_last;       // frame_clock at the last beat
  uint32_t ref_frame;             // frame_clock at the first measured beat
  uint32_t ref_beats;             // contiguous beats since ref_frame
  float ref_bpm;
  uint8_t state;
  bool releasing;                 // burst over: fade out, then off
  uint8_t slices_left;
  uint16_t ticks;
  uint32_t waited;                // frames spent armed
  uint32_t burst_frames;          // frames since the burst started
  uint32_t burst_max;             // safety limit for burst_frames
  uint32_t length;
  uint32_t write;
  uint32_t read;
  int32_t mix;  // 0 = dry, TRIPLETREPEAT_MIX_STEPS = fully repeated
} TripletRepeat;

TripletRepeat *TripletRepeat_malloc() {
  TripletRepeat *self = (TripletRepeat *)malloc(sizeof(TripletRepeat));
  if (self == NULL) return NULL;
  for (uint32_t i = 0; i < TRIPLETREPEAT_MAX_FRAMES * 2; i++) {
    self->buffer[i] = 0;
  }
  self->bpm = 120.0f;
  self->beat_seq = 0;
  self->arm_seq = 0;
  self->req_slices = 1;
  self->req_ticks = 32;
  self->publish_seq = 0;
  self->beat_seen = 0;
  self->arm_seen = 0;
  self->publish_seen = 0;
  self->onset_block = false;
  self->frame_clock = 0;
  self->beat_frame_last = 0;
  self->ref_frame = 0;
  self->ref_beats = 0;
  self->ref_bpm = 0.0f;
  self->state = TRIPLETREPEAT_OFF;
  self->releasing = false;
  self->slices_left = 0;
  self->ticks = 32;
  self->waited = 0;
  self->burst_frames = 0;
  self->burst_max = 0;
  self->req_burst = 0;
  self->length = 0;
  self->write = 0;
  self->read = 0;
  self->mix = 0;
  return self;
}

static inline float TripletRepeat_nominal_beat(float bpm) {
  if (bpm < 1.0f) bpm = 1.0f;
  return (float)TRIPLETREPEAT_SAMPLE_RATE * 60.0f / bpm;
}

// Largest window <= `ticks` (halving) that fits the buffer (2% margin).
static uint16_t TripletRepeat_fit(float bpm, uint16_t ticks) {
  float beat = TripletRepeat_nominal_beat(bpm);
  while (ticks > 8 && beat * (float)ticks * 1.02f /
                              (float)TRIPLETREPEAT_PPQN >
                          (float)TRIPLETREPEAT_MAX_FRAMES) {
    ticks /= 2;
  }
  return ticks;
}

// Called from update_fx: start one burst of `slices` slices (1 or 2), each
// `slice_ticks` timer ticks long. The window is a triplet of the burst,
// halved `shift` times.
void TripletRepeat_trigger(TripletRepeat *self, uint8_t slices,
                           uint16_t slice_ticks, uint8_t shift) {
  if (self == NULL) return;
  if (slices < 1) slices = 1;
  if (shift > 3) shift = 3;
  self->req_burst = (uint32_t)slice_ticks * slices;
  uint32_t ticks = ((uint32_t)slice_ticks * slices / 3) >> shift;
  if (ticks < 8) ticks = 8;
  if (ticks > 1024) ticks = 1024;
  self->req_slices = slices;
  self->req_ticks = (uint16_t)ticks;
  self->arm_seq++;
}

// Called from do_update_phase_from_beat_current, before phase_change is set.
void TripletRepeat_published(TripletRepeat *self) {
  if (self != NULL) self->publish_seq++;
}

// Called by the audio callback when it applies a phase change.
void TripletRepeat_phase_applied(TripletRepeat *self) {
  if (self == NULL) return;
  uint32_t seq = self->publish_seq;
  if (seq != self->publish_seen) {
    self->publish_seen = seq;
    self->onset_block = true;  // a new slice starts at this block
  }
}

bool TripletRepeat_busy(TripletRepeat *self) {
  return self != NULL &&
         (self->state != TRIPLETREPEAT_OFF || self->arm_seq != self->arm_seen);
}

// Called from the timer whenever the effect clock position advances.
void TripletRepeat_clock(TripletRepeat *self, int32_t pos, float bpm) {
  if (self == NULL || pos < 0) return;
  self->bpm = bpm;
  if (pos % TRIPLETREPEAT_PPQN == 0) {
    self->beat_seq++;
  }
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

// Beat length in frames: measured, or nominal until there is a measurement.
static float TripletRepeat_beat(TripletRepeat *self) {
  float beat = TripletRepeat_nominal_beat(self->bpm);
  if (self->ref_beats >= 2) {
    beat = (float)(self->beat_frame_last - self->ref_frame) /
           (float)self->ref_beats;
  }
  return beat;
}

// Window length in frames for `ticks`.
static uint32_t TripletRepeat_window(TripletRepeat *self, uint16_t ticks) {
  float beat = TripletRepeat_beat(self);
  float f = beat * (float)ticks / (float)TRIPLETREPEAT_PPQN;
  if (f > (float)TRIPLETREPEAT_MAX_FRAMES) f = TRIPLETREPEAT_MAX_FRAMES;
  if (f < 4.0f * TRIPLETREPEAT_FADE) f = 4.0f * TRIPLETREPEAT_FADE;
  return (uint32_t)(f + 0.5f);
}

static inline int16_t TripletRepeat_clip16(int32_t v) {
  if (v > 32767) return 32767;
  if (v < -32768) return -32768;
  return (int16_t)v;
}

static void __not_in_flash_func(TripletRepeat_run)(TripletRepeat *self,
                                                   int32_t *samples,
                                                   unsigned int nr_samples,
                                                   bool allow_active) {
  if (self == NULL) return;
  TripletRepeat_measure(self);
  self->frame_clock += nr_samples;
  bool onset = self->onset_block;
  self->onset_block = false;

  // new trigger: arm for the next slice (ignored while a burst is running)
  uint32_t arm = self->arm_seq;
  if (arm != self->arm_seen) {
    self->arm_seen = arm;
    if (self->state == TRIPLETREPEAT_OFF && allow_active) {
      self->state = TRIPLETREPEAT_ARMED;
      self->slices_left = self->req_slices;
      self->ticks = TripletRepeat_fit(self->bpm, self->req_ticks);
      self->waited = 0;
      self->releasing = false;
      // a slice starting in this very block is too late to catch whole
      onset = false;
    }
  }
  if (self->state == TRIPLETREPEAT_OFF) return;

  if (!allow_active) {
    // muted or stopped source: drop an unstarted burst, fade a playing one
    if (self->state != TRIPLETREPEAT_LOOP) {
      self->state = TRIPLETREPEAT_OFF;
      self->mix = 0;
      return;
    }
    self->releasing = true;
  }

  if (self->state == TRIPLETREPEAT_ARMED) {
    if (onset) {
      self->length = TripletRepeat_window(self, self->ticks);
      self->write = 0;
      self->burst_frames = 0;
      // the burst's own length, plus a quarter, however small the window
      self->burst_max = (uint32_t)(TripletRepeat_beat(self) *
                                   (float)self->req_burst * 1.25f /
                                   (float)TRIPLETREPEAT_PPQN);
      self->state = TRIPLETREPEAT_CAPTURE;
    } else {
      self->waited += nr_samples;
      // no slice within two beats (stretching, one-shot, stopped): give up
      if ((float)self->waited > 2.0f * TripletRepeat_nominal_beat(self->bpm)) {
        self->state = TRIPLETREPEAT_OFF;
      }
      return;
    }
  } else if (onset && !self->releasing) {
    // a slice of the burst has ended
    if (self->slices_left > 0) self->slices_left--;
    if (self->slices_left == 0) {
      if (self->state == TRIPLETREPEAT_CAPTURE) {
        // the slice ended before one window was recorded
        self->state = TRIPLETREPEAT_OFF;
        self->mix = 0;
        return;
      }
      self->releasing = true;
    }
  }
  // safety: never outlast the burst by much, even if no slice change comes
  self->burst_frames += nr_samples;
  if (self->burst_frames > self->burst_max + 2 * nr_samples) {
    self->releasing = true;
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
        // the live window just played; the first repeat begins now
        self->read = 0;
        self->state = TRIPLETREPEAT_LOOP;
      }
    } else if (self->state == TRIPLETREPEAT_LOOP) {
      uint32_t r = self->read;
      int32_t gain = TRIPLETREPEAT_FADE;
      if (r < TRIPLETREPEAT_FADE) gain = r;
      if (self->length - r <= TRIPLETREPEAT_FADE)
        gain = (int32_t)(self->length - r) - 1;
      if (gain < 0) gain = 0;
      wet_l = ((int32_t)self->buffer[r * 2 + 0] << 16) / TRIPLETREPEAT_FADE *
              gain;
      wet_r = ((int32_t)self->buffer[r * 2 + 1] << 16) / TRIPLETREPEAT_FADE *
              gain;
      wet_valid = true;
      self->read++;
      if (self->read >= self->length) self->read = 0;
    }

    // Dry/wet ramp: in once looping, out when the burst is over.
    bool want_wet = self->state == TRIPLETREPEAT_LOOP && !self->releasing;
    if (want_wet) {
      self->mix += TRIPLETREPEAT_MIX_RATE;
      if (self->mix > TRIPLETREPEAT_MIX_STEPS) self->mix = TRIPLETREPEAT_MIX_STEPS;
    } else if (self->mix > 0) {
      self->mix -= TRIPLETREPEAT_MIX_RATE;
      if (self->mix < 0) self->mix = 0;
    }
    if (wet_valid && self->mix > 0) {
      int32_t m = self->mix;
      int32_t d = TRIPLETREPEAT_MIX_STEPS - m;
      samples[i * 2 + 0] = (dry_l >> 8) * d + (wet_l >> 8) * m;
      samples[i * 2 + 1] = (dry_r >> 8) * d + (wet_r >> 8) * m;
    }
    if (self->releasing && self->mix == 0) {
      self->state = TRIPLETREPEAT_OFF;
      self->releasing = false;
      break;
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
