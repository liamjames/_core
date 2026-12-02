// Copyright 2023-2025 Zack Scholl, GPLv3.0
//
// Output limiter for Ectocore.
//
// The int32 audio bus carries 16-bit audio in its top bits, so it has no
// headroom: any sum above full scale (crossfading heads, resonant filter,
// reverb, comb, delay, cued sounds) wraps around, which is the harshest
// possible distortion. To avoid that, the main mix is run
// OUTPUT_LIMITER_HEADROOM_SHIFT bits (6 dB per bit) below its old level, and
// this stage restores the level at the end of the chain:
//
//   1. peak envelope follower (stereo-linked, near-instant attack, ~190 ms
//      release) rides the gain down so peaks sit at the knee;
//   2. make-up gain restores the original level (signals below the knee come
//      out at the same level as before, give or take an LSB);
//   3. a soft clipper rounds off anything the envelope did not catch (attack
//      overshoot), approaching but never reaching full scale, like an analog
//      output stage running out of rail.
//
// Build with NO_OUTPUT_LIMITER defined to disable it (restores the old,
// unprotected gain staging exactly).

#ifndef OUTPUT_LIMITER_LIB
#define OUTPUT_LIMITER_LIB 1

#include <stdint.h>

#if defined(INCLUDE_ECTOCORE) && !defined(NO_OUTPUT_LIMITER)
#define OUTPUT_LIMITER 1
#endif

#ifdef OUTPUT_LIMITER

// headroom given to the internal mix (1 = 6 dB)
#define OUTPUT_LIMITER_HEADROOM_SHIFT 1
// knee / limit threshold in output 16-bit units (27525 = 0.84 FS = -1.5 dBFS)
#define OUTPUT_LIMITER_KNEE 27525
#define OUTPUT_LIMITER_CEIL 32767
// envelope attack: 2^2 = 4 samples (~0.1 ms) time constant
#define OUTPUT_LIMITER_ATTACK_SHIFT 2
// envelope release: 2^13 = 8192 samples (~190 ms) time constant
#define OUTPUT_LIMITER_RELEASE_SHIFT 13

// knee expressed on the internal (headroom-scaled) int32 bus
#define OUTPUT_LIMITER_KNEE_INTERNAL \
  (((uint32_t)OUTPUT_LIMITER_KNEE << 16) >> OUTPUT_LIMITER_HEADROOM_SHIFT)

static uint32_t output_limiter_env = 0;

static inline uint32_t output_limiter_abs(int32_t x) {
  return x < 0 ? (uint32_t)(-(int64_t)x) : (uint32_t)x;
}

// soft clip an already make-up-gained sample (int64, may exceed int32)
static inline int32_t output_limiter_softclip(int64_t v) {
  const uint32_t knee32 = (uint32_t)OUTPUT_LIMITER_KNEE << 16;
  uint64_t a = v < 0 ? (uint64_t)(-v) : (uint64_t)v;
  if (a <= knee32) {
    return (int32_t)v;
  }
  // above the knee: y = K + R*d/(R+d), slope 1 at the knee, -> CEIL as d->inf
  const uint32_t R = OUTPUT_LIMITER_CEIL - OUTPUT_LIMITER_KNEE;
  uint64_t d64 = (a >> 16) - OUTPUT_LIMITER_KNEE;
  uint32_t d = d64 > 0xFFFFu ? 0xFFFFu : (uint32_t)d64;
  uint32_t y = OUTPUT_LIMITER_KNEE + (R * d) / (R + d);
  int32_t out = (int32_t)(y << 16);
  return v < 0 ? -out : out;
}

// process an interleaved stereo int32 buffer in place
static inline void output_limiter_process(int32_t *samples,
                                          uint16_t num_samples) {
  const uint32_t knee = OUTPUT_LIMITER_KNEE_INTERNAL;
  uint32_t env = output_limiter_env;
  for (uint16_t i = 0; i < num_samples; i++) {
    int32_t l = samples[i * 2 + 0];
    int32_t r = samples[i * 2 + 1];
    uint32_t al = output_limiter_abs(l);
    uint32_t ar = output_limiter_abs(r);
    uint32_t a = al > ar ? al : ar;

    // peak envelope
    if (a > env) {
      env += (a - env) >> OUTPUT_LIMITER_ATTACK_SHIFT;
    } else {
      env -= (env - a) >> OUTPUT_LIMITER_RELEASE_SHIFT;
    }

    // gain (Q16) that brings the envelope down to the knee
    int64_t vl = l;
    int64_t vr = r;
    if (env > knee) {
      // 32-bit divide (hardware divider on RP2040)
      uint32_t g = (uint32_t)((knee >> 16) << 16) / (env >> 16);
      vl = (vl * g) >> 16;
      vr = (vr * g) >> 16;
    }

    // make-up gain, then soft clip
    samples[i * 2 + 0] =
        output_limiter_softclip(vl << OUTPUT_LIMITER_HEADROOM_SHIFT);
    samples[i * 2 + 1] =
        output_limiter_softclip(vr << OUTPUT_LIMITER_HEADROOM_SHIFT);
  }
  output_limiter_env = env;
}

#endif  // OUTPUT_LIMITER

#endif  // OUTPUT_LIMITER_LIB
