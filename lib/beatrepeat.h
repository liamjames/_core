// Copyright 2023-2025 Zack Scholl, GPLv3.0

#ifndef BEATREPEAT_LIB
#define BEATREPEAT_LIB 1
#define BEATREPEAT_RINGBUFFER_SIZE 22050
#define BEATREPEAT_ZEROCROSSING_SIZE 1000
#include "fixedpoint.h"
//
#if SAMPLES_PER_BUFFER == 64
#include "crossfade4_64.h"
#endif
#if SAMPLES_PER_BUFFER == 128
#include "crossfade4_128.h"
#endif
#if SAMPLES_PER_BUFFER == 160
#include "crossfade4_160.h"
#endif
#if SAMPLES_PER_BUFFER == 192
#include "crossfade4_192.h"
#endif
#if SAMPLES_PER_BUFFER == 256
#include "crossfade4_256.h"
#endif
#if SAMPLES_PER_BUFFER == 441
#include "crossfade4_441.h"
#endif
#include "stdbool.h"

// Crossfade into and out of the repeat. Upstream fades linearly over a whole
// 441-frame block (10 ms), which cost the hit after a repeat ~12 dB of its
// attack in the model (dev/fork-sim/xfade.py). On the Ectocore fork it is
// 32 frames (0.7 ms), so the first repeated hit and the hit after the repeat
// keep their attacks (see lib/slice_fade.h). The loop points sit on zero
// crossings, so the repeat itself needs no fade.
#ifdef INCLUDE_ECTOCORE
#define BEATREPEAT_FADE 32
#define BEATREPEAT_LINE(i) \
  crossfade3_line[((i) * (CROSSFADE3_LIMIT - 1)) / (BEATREPEAT_FADE - 1)]
#else
#define BEATREPEAT_FADE CROSSFADE3_LIMIT
#define BEATREPEAT_LINE(i) crossfade3_line[i]
#endif

typedef struct BeatRepeat {
  // buffer for holding original samples
  int16_t ringbuffer[BEATREPEAT_RINGBUFFER_SIZE];
  int16_t ringbuffer_index;
  // repeat state
  int16_t repeat_start;
  int16_t repeat_end;
  int16_t repeat_index;
  // crossfading repeats
  int16_t crossfade_in;
  int16_t crossfade_out;
  // zerocrossings for selecting best repeat
  int16_t zerocrossings[BEATREPEAT_ZEROCROSSING_SIZE];
  int16_t zerocrossings_index;
  int16_t last;
} BeatRepeat;

BeatRepeat *BeatRepeat_malloc() {
  BeatRepeat *self = (BeatRepeat *)malloc(sizeof(BeatRepeat));
  self->ringbuffer_index = 0;
  for (int i = 0; i < BEATREPEAT_RINGBUFFER_SIZE; i++) {
    self->ringbuffer[i] = 0;
  }
  self->repeat_start = -1;
  self->repeat_end = -1;
  self->repeat_index = 0;
  self->crossfade_in = BEATREPEAT_FADE;
  self->crossfade_out = BEATREPEAT_FADE;

  self->zerocrossings_index = 0;
  for (int i = 0; i < BEATREPEAT_ZEROCROSSING_SIZE; i++) {
    self->zerocrossings[i] = -1;
  }
  return self;
}

void BeatRepeat_process(BeatRepeat *self, int16_t *samples,
                        int16_t num_samples) {
  for (int ii = 0; ii < num_samples; ii++) {
    int16_t sample = samples[ii];
    // do beat repeat
    if (self->repeat_start > -1 && self->repeat_end > -1) {
      int16_t sample2 = self->ringbuffer[self->repeat_index];
      if (self->crossfade_in < BEATREPEAT_FADE) {
        sample = q16_16_fp_to_int16(
            q16_16_multiply(BEATREPEAT_LINE(self->crossfade_in),
                            q16_16_int16_to_fp(sample)) +
            q16_16_multiply(Q16_16_1 - BEATREPEAT_LINE(self->crossfade_in),
                            q16_16_int16_to_fp(sample2)));
        self->crossfade_in++;
      } else if (self->crossfade_out < BEATREPEAT_FADE) {
        sample = q16_16_fp_to_int16(
            q16_16_multiply(Q16_16_1 - BEATREPEAT_LINE(self->crossfade_out),
                            q16_16_int16_to_fp(sample)) +
            q16_16_multiply(BEATREPEAT_LINE(self->crossfade_out),
                            q16_16_int16_to_fp(sample2)));
        self->crossfade_out++;
        if (self->crossfade_out == BEATREPEAT_FADE) {
          self->repeat_start = -1;
          self->repeat_end = -1;
          self->crossfade_in = BEATREPEAT_FADE;
          self->crossfade_out = BEATREPEAT_FADE;
        }
      } else {
        sample = sample2;
      }
      self->repeat_index++;
      if (self->repeat_index == self->repeat_end) {
        self->repeat_index = self->repeat_start;
      } else if (self->repeat_index >= BEATREPEAT_RINGBUFFER_SIZE) {
        self->repeat_index = 0;
      }
      samples[ii] = sample;
    } else {
      // do zerocrossing detection
      if (self->last < 0 && sample >= 0) {
        self->zerocrossings[self->zerocrossings_index] = self->ringbuffer_index;
        self->zerocrossings_index++;
        if (self->zerocrossings_index >= BEATREPEAT_ZEROCROSSING_SIZE) {
          self->zerocrossings_index = 0;
        }
      }
      self->ringbuffer[self->ringbuffer_index] = sample;
      self->ringbuffer_index++;
      if (self->ringbuffer_index >= BEATREPEAT_RINGBUFFER_SIZE) {
        self->ringbuffer_index = 0;
      }
      self->last = sample;
    }
  }
}

void BeatRepeat_repeat(BeatRepeat *self, int16_t num_samples) {
  // fprintf(stderr, "repeat %d\n", num_samples);
  if (num_samples == 0) {
    if (self->repeat_start > -1 && self->repeat_end > -1) {
      self->crossfade_in = BEATREPEAT_FADE;
      self->crossfade_out = 0;
    }
    return;
  }
  if (self->zerocrossings_index < 2) {
    return;
  }
  self->crossfade_in = 0;
  self->crossfade_out = BEATREPEAT_FADE;

  self->repeat_end = self->zerocrossings[self->zerocrossings_index - 1];
  // find the first repeat_start that exceeds the requested num_samples
  for (int j = 0; j < BEATREPEAT_ZEROCROSSING_SIZE; j++) {
    int i = self->zerocrossings_index - j - 1;
    if (i < 0) {
      i += BEATREPEAT_ZEROCROSSING_SIZE;
    }
    if (self->zerocrossings[i] > -1) {
      self->repeat_start = self->zerocrossings[i];
      int16_t diff = self->repeat_end - self->repeat_start;
      if (diff < 0) {
        diff += BEATREPEAT_RINGBUFFER_SIZE;
      }
      if (diff > num_samples) {
        break;
      }
    }
  }
  self->repeat_index = self->repeat_start;
  // fprintf(stderr, "repeating %d->%d (%d samples used, asked for %d)\n",
  //         self->repeat_start, self->repeat_end,
  //         self->repeat_end - self->repeat_start, num_samples);
}

void BeatRepeat_free(BeatRepeat *self) { free(self); }

#endif /* BEATREPEAT_LIB */
