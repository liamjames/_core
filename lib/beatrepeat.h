// Copyright 2023-2025 Zack Scholl, GPLv3.0

#ifndef BEATREPEAT_LIB
#define BEATREPEAT_LIB 1
#define BEATREPEAT_RINGBUFFER_SIZE 22050
#define BEATREPEAT_ZEROCROSSING_SIZE 1000
#include "fixedpoint.h"
#include "fork_ram.h"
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
#ifdef INCLUDE_ECTOCORE
  // values per frame of the source (1 mono, 2 interleaved stereo): zero
  // crossings are only taken on the first channel, so loop points always
  // fall on a frame boundary and the channels never swap (0.8.2)
  uint8_t channels;
  // a shorter loop end to take at the next wrap (BeatRepeat_halve), or -1
  int16_t pending_end;
#endif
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
#ifdef INCLUDE_ECTOCORE
  self->channels = 1;
  self->pending_end = -1;
#endif
  return self;
}

// (in RAM on the Ectocore, 0.25.2: it runs on every audio block)
void FORK_RAM(BeatRepeat_process)(BeatRepeat *self, int16_t *samples,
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
#ifdef INCLUDE_ECTOCORE
        if (self->pending_end >= 0) {
          self->repeat_end = self->pending_end;
          self->pending_end = -1;
        }
#endif
        self->repeat_index = self->repeat_start;
      } else if (self->repeat_index >= BEATREPEAT_RINGBUFFER_SIZE) {
        self->repeat_index = 0;
      }
      samples[ii] = sample;
    } else {
      // do zerocrossing detection
#ifdef INCLUDE_ECTOCORE
      bool first_channel = self->ringbuffer_index % self->channels == 0;
#else
      bool first_channel = true;
#endif
      if (first_channel && self->last < 0 && sample >= 0) {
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
      if (first_channel) self->last = sample;
    }
  }
}

void BeatRepeat_repeat(BeatRepeat *self, int16_t num_samples) {
  // fprintf(stderr, "repeat %d\n", num_samples);
#ifdef INCLUDE_ECTOCORE
  self->pending_end = -1;
#endif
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
#ifdef INCLUDE_ECTOCORE
  bool reached = false;
#endif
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
#ifdef INCLUDE_ECTOCORE
        reached = true;
#endif
        break;
      }
    }
  }
#ifdef INCLUDE_ECTOCORE
  if (!reached) {
    // Noisy material has more zero crossings than the list holds, so it
    // ran out before the requested length: a shorter loop would drift off
    // the grid. Use the exact length instead (0.8.2).
    int32_t start = (int32_t)self->repeat_end - num_samples;
    start -= start % (int32_t)self->channels;
    if (start < 0) start += BEATREPEAT_RINGBUFFER_SIZE;
    self->repeat_start = (int16_t)start;
  }
#endif
  self->repeat_index = self->repeat_start;
  // fprintf(stderr, "repeating %d->%d (%d samples used, asked for %d)\n",
  //         self->repeat_start, self->repeat_end,
  //         self->repeat_end - self->repeat_start, num_samples);
}

#ifdef INCLUDE_ECTOCORE
// The repeat owns the output (looping or fading in or out), so the audio
// does not follow the playback phase (0.8.2).
bool BeatRepeat_engaged(BeatRepeat *self) {
  return self->repeat_start > -1 && self->repeat_end > -1;
}

// The interpolation peek: the frame after a block, read from the loop
// without consuming it. Leaves the values alone unless fully looping.
void FORK_RAM(BeatRepeat_peek)(BeatRepeat *self, int16_t *values, int16_t n) {
  if (!BeatRepeat_engaged(self) || self->crossfade_in < BEATREPEAT_FADE ||
      self->crossfade_out < BEATREPEAT_FADE) {
    return;
  }
  int16_t k = self->repeat_index;
  for (int16_t i = 0; i < n; i++) {
    values[i] = self->ringbuffer[k];
    k++;
    if (k == self->repeat_end) {
      k = self->repeat_start;
    } else if (k >= BEATREPEAT_RINGBUFFER_SIZE) {
      k = 0;
    }
  }
}
#endif

#ifdef INCLUDE_ECTOCORE
// Accelerating roll (0.9.0): from the next wrap, loop the first half of the
// loop, so the hit at its start keeps playing, twice as often. The new end
// is the zero crossing nearest the half, within 1/16 of it (exact if there
// is none). Returns false if the loop would get shorter than min_len values
// or the repeat is not looping. Main loop.
bool BeatRepeat_halve(BeatRepeat *self, int32_t min_len) {
  if (!BeatRepeat_engaged(self) || self->crossfade_out < BEATREPEAT_FADE) {
    return false;
  }
  int32_t start = self->repeat_start;
  int32_t end = self->pending_end >= 0 ? self->pending_end : self->repeat_end;
  int32_t len = end - start;
  if (len <= 0) len += BEATREPEAT_RINGBUFFER_SIZE;
  int32_t want = len / 2;
  if (want < min_len) return false;
  int32_t best = -1;
  int32_t best_d = want / 16 + 1;
  for (int j = 0; j < BEATREPEAT_ZEROCROSSING_SIZE; j++) {
    int32_t z = self->zerocrossings[j];
    if (z < 0) continue;
    int32_t off = z - start;
    if (off < 0) off += BEATREPEAT_RINGBUFFER_SIZE;
    if (off <= 0 || off >= len) continue;
    int32_t d = off > want ? off - want : want - off;
    if (d < best_d) {
      best_d = d;
      best = off;
    }
  }
  if (best < 0) best = want - want % (int32_t)self->channels;
  int32_t e = start + best;
  if (e >= BEATREPEAT_RINGBUFFER_SIZE) e -= BEATREPEAT_RINGBUFFER_SIZE;
  self->pending_end = (int16_t)e;
  return true;
}
#endif

void BeatRepeat_free(BeatRepeat *self) { free(self); }

#endif /* BEATREPEAT_LIB */
