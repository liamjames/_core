// Slice mute over MIDI (Ectocore fork, 0.28.0): CC 102 on channel 1, 64-127
// mutes the slices, 0-63 brings them back.
//
// The mute is a gain on the finished output and nothing else. Clock, steps,
// Amen loop, BREAK effects, OTT and limiter all run on underneath, so the
// loop comes back at the place it would have reached, at the same level, and
// the volume setting is not touched. Clock out keeps running; trig out is
// quiet with the slices (ecto_emit_trigger in main.c).
//
// Whole slices: a change waits for the loop's next step, so a slice is heard
// from its attack or not at all. A sequencer that sends the CC on the same
// step as the clock is a little late: the byte follows the clock, and the
// owner's Performer sends CCs up to 20 ms after it. A CC within
// SLICE_MUTE_LATE_US of a step therefore still counts for that step, at once,
// which clips the start of that slice (or lets it through). Sent up to a step
// early it is exact.
//
// Step grid: the clock's pulses (96 ticks) in slices on an external clock,
// the timer's slice grid otherwise. It is counted apart from the published
// steps, so a retrigger, time stretch or slice tunnel cannot hold a mute up.
//
// The OTT delays the output by OTT_LOOK frames, so a slice published for a
// block is heard from frame SLICE_MUTE_AT on: muting fades the old slice out
// up to there, unmuting starts there with the slice jump's own 0.7 ms.
//
// A MIDI start keeps the mute (a sequencer sends a CC only when it changes);
// starting from the panel clears it, so the module can always be heard
// without a sequencer.
//
// Host test: test/slice_mute. RAM: 16 B of state, no buffers.

#ifndef SLICE_MUTE_LIB
#define SLICE_MUTE_LIB 1
#ifdef INCLUDE_ECTOCORE

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define SLICE_MUTE_LATE_US 30000
#ifdef OTT_LOOK
#define SLICE_MUTE_AT OTT_LOOK
#else
#define SLICE_MUTE_AT 0
#endif

volatile bool slice_mute_want = false;  // asked for (main loop)
volatile bool slice_mute_on = false;    // in force, read by the audio core
volatile uint32_t slice_mute_step_us = 0;  // when the last step started
int32_t slice_mute_step_seen = -1;         // timer: last step on the clock

// Main loop: a mute or unmute was asked for.
static inline void slice_mute_request(bool on, bool stopped, uint32_t now) {
  slice_mute_want = on;
  if (stopped || (uint32_t)(now - slice_mute_step_us) < SLICE_MUTE_LATE_US)
    slice_mute_on = on;
}

// Main loop: play was started from the panel.
static inline void slice_mute_clear(void) {
  slice_mute_want = false;
  slice_mute_on = false;
}

// Timer, each tick while playing, before the tick's slice is published.
// `pulses` counts external clock pulses since the start, `slice` is the
// loop's slice in ticks, `grid` is true on the timer's own slice grid.
static inline void slice_mute_tick(bool restarted, bool clocked,
                                   int32_t pulses, int32_t slice, bool grid,
                                   uint32_t now) {
  bool step = grid;
  if (clocked) {
    // the slice this pulse falls in, as the clocked step in main.c
    int32_t seen = -1;
    if (slice < 1) slice = 1;
    if (pulses >= 0)
      seen = (pulses * 96 + (slice < 96 ? slice : 96) / 2 - 1) / slice;
    step = seen >= 0 && seen != slice_mute_step_seen;
    slice_mute_step_seen = seen;
  }
  if (step || restarted) {
    slice_mute_on = slice_mute_want;
    slice_mute_step_us = now;
  }
}

// Audio core, once per block on the finished stereo output.
static inline void slice_mute_process(int16_t *out, uint16_t frames) {
  static bool was = false;
  bool on = slice_mute_on;
  if (!on && !was) return;
  if (on && was) {
    memset(out, 0, (size_t)frames * 2 * sizeof(int16_t));
    return;
  }
  was = on;
  for (uint16_t i = 0; i < frames; i++) {
    // Q6: 64 frames out, 32 in, as lib/slice_fade.h
    int32_t gain = on ? 64 - (int32_t)i : ((int32_t)i + 1 - SLICE_MUTE_AT) * 2;
    if (gain < 0) gain = 0;
    if (gain > 64) gain = 64;
    out[2 * i] = (int16_t)((out[2 * i] * gain) >> 6);
    out[2 * i + 1] = (int16_t)((out[2 * i + 1] * gain) >> 6);
  }
}

#endif
#endif
