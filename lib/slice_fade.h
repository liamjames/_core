// Ectocore fork: short crossfades on slice jumps, so retriggers keep their
// attacks.
//
// Upstream, every phase change (each sequencer step, each retrigger, each
// beat-repeat jump) crossfades over the whole 441-frame audio block (10 ms):
// the new slice fades in on a quarter sine, and the old one fades out under
// it. A drum hit at the start of the slice therefore loses its attack. In
// the model (dev/fork-sim/xfade.py), a retriggered snare loses up to 9.5 dB
// in its first millisecond, and the old slice's tail smears over the next
// hit. At retrigger rates, where the 10 ms fade is a large part of each
// repeat, this sounds like heavy compression.
//
// After a jump, the new head now fades in over 32 frames (0.7 ms) and the
// old head fades out over 64 frames (1.5 ms). In the model every
// retriggered hit stays within 1 dB of dry. Cutting a loud bass note
// mid-cycle gives a largest step of +3.8 dB over the note's own, so there is
// no audible click.
//
// The first block after a mute gets the same short fade-in when it starts
// on a slice jump (for example a gate reopening on the next step). Unmuting
// in the middle of the sound keeps the full-block fade-in. All fade-outs to
// silence (mute, gate) keep the full block.
//
// RAM: none (indexes the existing crossfade tables). CPU: one table lookup
// and one multiply for the first 64 frames of a block after a jump.

#ifndef SLICE_FADE_LIB
#define SLICE_FADE_LIB 1
#ifdef INCLUDE_ECTOCORE

#include <stdbool.h>
#include <stdint.h>

#define SLICE_FADE_IN 32
#define SLICE_FADE_OUT 64

static inline int16_t slice_fade_in(int16_t v, uint16_t i) {
  if (i >= SLICE_FADE_IN) return v;
  return (int16_t)((crossfade3_cos_in[(i * (CROSSFADE3_LIMIT - 1)) /
                                      (SLICE_FADE_IN - 1)] *
                    (int32_t)v) >>
                   16);
}

static inline int16_t slice_fade_out(int16_t v, uint16_t i) {
  if (i >= SLICE_FADE_OUT) return 0;
  return (int16_t)((crossfade3_cos_out[(i * (CROSSFADE3_LIMIT - 1)) /
                                       (SLICE_FADE_OUT - 1)] *
                    (int32_t)v) >>
                   16);
}

// The fade for frame i of the block from `head`: 0 is the new phase, 1 is
// the old one during a crossfade. `jumped` means a phase change was applied
// in this block. The order of the flags follows the upstream code.
static inline int16_t slice_fade(int16_t v, uint16_t i, int8_t head,
                                 bool crossfade, bool fade_in, bool fade_out,
                                 bool jumped) {
  if (crossfade && !fade_in) {
    if (jumped) return head == 0 ? slice_fade_in(v, i) : slice_fade_out(v, i);
    return head == 0 ? crossfade3_in(v, i, CROSSFADE3_COS)
                     : crossfade3_out(v, i, CROSSFADE3_COS);
  }
  if (fade_out) return crossfade3_out(v, i, CROSSFADE3_COS);
  if (fade_in) {
    return jumped ? slice_fade_in(v, i) : crossfade3_in(v, i, CROSSFADE3_COS);
  }
  return v;
}

#endif  // INCLUDE_ECTOCORE
#endif  // SLICE_FADE_LIB
