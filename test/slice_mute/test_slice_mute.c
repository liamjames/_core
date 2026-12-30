// Host test of the slice mute (lib/slice_mute.h, 0.28.0): a clocked loop is
// played twice, dry and with the mute, as the timer and the audio core drive
// it. Everything heard after an unmute must be the dry loop, sample for
// sample, and nothing may be heard in a muted slice.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#define INCLUDE_ECTOCORE 1
#define OTT_LOOK 64
static int random_integer_in_range(int lo, int hi) { return (void)hi, lo; }
#include "break_bar.h"  // the loop's steps on a clock (0.29.0)
#include "slice_mute.h"

#define BLOCK 441
#define US_BLOCK 10000
#define TICK_US 1838  // 170 BPM, 192 ticks a quarter
#define STEPS 64

static int slice_ticks, clocked;
static int cc_tick[8], cc_us[8], cc_on[8], ccs;
static int16_t dry[BLOCK * 2], wet[BLOCK * 2];
// per step: frames heard, frames silenced, first frame heard (from its start)
static int heard[STEPS], lost[STEPS], leaked_from[STEPS];

static void play(void) {
  slice_mute_clear();
  slice_mute_step_seen = -1;
  slice_mute_step_us = 0;
  for (int i = 0; i < STEPS; i++) heard[i] = lost[i] = 0, leaked_from[i] = -1;
  int tick = -1, pulses = -1, cc = 0, step = -1, shown = -1, at = 0;
  for (long us = 0; step < STEPS - 1; us++) {
    // the timer
    if (us % TICK_US == 0) {
      tick++;
      if (tick % 96 == 0) pulses++;
      slice_mute_tick(tick == 0, clocked, pulses, slice_ticks,
                      tick % slice_ticks == 0, (uint32_t)us + 1000000u);
      if (tick % slice_ticks == 0) step = tick / slice_ticks;
    }
    // the main loop: a CC some time after its tick
    if (cc < ccs && us >= (long)cc_tick[cc] * TICK_US + cc_us[cc])
      slice_mute_request(cc_on[cc], false, (uint32_t)us + 1000000u), cc++;
    // the audio core: the step published last is heard from frame OTT_LOOK
    if (us % US_BLOCK == 0) {
      for (int i = 0; i < BLOCK * 2; i++)
        wet[i] = dry[i] = (int16_t)(20000 - (i / 2) % 7 * 1000);
      slice_mute_process(wet, BLOCK);
      for (int i = 0; i < BLOCK; i++) {
        if (i == OTT_LOOK && shown != step) shown = step, at = 0;
        if (shown < 0) continue;
        assert(wet[2 * i] == wet[2 * i + 1]);
        if (wet[2 * i]) {
          if (!heard[shown]++) leaked_from[shown] = at;
        }
        if (wet[2 * i] != dry[2 * i]) lost[shown]++;
        at++;
      }
    }
  }
}

static void cc(int tick, int us, int on) {
  cc_tick[ccs] = tick, cc_us[ccs] = us, cc_on[ccs++] = on;
}

// steps [from, to) silent, all others as dry (up to the 0.7 ms fade in of
// step `to`, and the 1.5 ms fade out at the end of step `from` - 1)
static void expect(int from, int to) {
  for (int s = 0; s < STEPS - 2; s++) {
    if (s >= from && s < to) {
      assert(heard[s] == 0);
    } else {
      assert(heard[s] > 0);
      assert(lost[s] <= (s == to ? 32 : s == from - 1 ? 64 : 0));
      if (s == to) assert(leaked_from[s] == 0);  // from the attack
    }
  }
}

int main(void) {
  const int lengths[] = {48, 96, 192};
  for (clocked = 0; clocked < 2; clocked++) {
    for (unsigned l = 0; l < 3; l++) {
      if (clocked && lengths[l] < 96) continue;  // two slices to a pulse
      slice_ticks = lengths[l];
      // sent half a slice early: whole slices, exact at both ends
      ccs = 0;
      cc(16 * slice_ticks - slice_ticks / 2, 0, 1);
      cc(24 * slice_ticks - slice_ticks / 2, 0, 0);
      play();
      expect(16, 24);
      // changed its mind before the step: nothing happens
      ccs = 0;
      cc(16 * slice_ticks - slice_ticks / 2, 0, 1);
      cc(16 * slice_ticks - slice_ticks / 4, 0, 0);
      play();
      expect(STEPS, STEPS);
      // on the step, 20 ms after the clock (the Performer): that same step
      ccs = 0;
      cc(16 * slice_ticks, 20000, 1);
      cc(24 * slice_ticks, 20000, 0);
      play();
      for (int s = 0; s < STEPS - 2; s++) {
        if (s == 16) assert(heard[s] <= 3 * BLOCK);  // up to ~30 ms through
        else if (s > 16 && s < 24) assert(heard[s] == 0);
        else if (s == 24) assert(lost[s] <= 3 * BLOCK + 32 && heard[s] > 0);
        else assert(lost[s] <= (s == 15 ? 64 : 0) && heard[s] > 0);
      }
    }
  }
  // a quarter-note slice is not cut by the pulse half way through it
  clocked = 1, slice_ticks = 192, ccs = 0;
  cc(16 * 192 + 60, 0, 1);  // a third of the way in, before the mid pulse
  cc(20 * 192 + 60, 0, 0);
  play();
  expect(17, 21);

  // while stopped it acts at once; a MIDI start keeps it, the panel clears it
  slice_mute_clear();
  slice_mute_request(true, true, 5000000u);
  assert(slice_mute_on);
  slice_mute_tick(true, true, -1, 96, true, 6000000u);
  assert(slice_mute_on);
  slice_mute_tick(false, true, 0, 96, true, 6000100u);
  assert(slice_mute_on);
  slice_mute_clear();
  slice_mute_tick(true, false, 0, 96, true, 7000000u);
  assert(!slice_mute_on);
  puts("slice mute: silent for whole slices, back in sync sample for sample");
  return 0;
}
