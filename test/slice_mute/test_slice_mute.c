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

// 0.34.1 (BS-36): a step's slice is rendered AHEAD ticks before the step, and the
// timer is told LEAD: that, 1.25 blocks and a tick. 0: steps that sound late.
#define AHEAD 15
#define LEAD (AHEAD + 12500 / TICK_US + 2)
static int slice_ticks, clocked, early;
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
      slice_mute_tick(tick == 0, clocked, pulses, tick, early ? LEAD : 0, slice_ticks,
                      (uint32_t)us + 1000000u);
      step = (tick + (early ? AHEAD : 0)) / slice_ticks;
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
// step `to`, and the 1.5 ms fade out at the end of step `from` - 1; where the
// change is made ahead of the slice, up to 2 blocks of the one before it)
static void expect(int from, int to) {
  for (int s = 0; s < STEPS - 2; s++) {
    const int spare = early ? 2 * BLOCK : 0;
    if (s >= from && s < to) {
      assert(heard[s] <= (s == to - 1 ? spare : 0));
    } else {
      assert(heard[s] > 0);
      assert(lost[s] <= (s == to ? (early ? 0 : 32) : s == from - 1 ? 64 + spare : 0));
      if (s == to) assert(leaked_from[s] == 0);  // from the attack
    }
  }
}

int main(void) {
  const int lengths[] = {48, 96, 192};
  for (int k = 0; k < 4; k++) {
    clocked = k & 1, early = k >> 1;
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
      cc(16 * slice_ticks - slice_ticks / 3, 0, 0);
      play();
      if (slice_ticks / 3 > LEAD || !early) expect(STEPS, STEPS);
      // on the step, 20 ms after the clock (the Performer): that same step
      ccs = 0;
      cc(16 * slice_ticks, 20000, 1);
      cc(24 * slice_ticks, 20000, 0);
      play();
      for (int s = 0; s < STEPS - 2; s++) {
        // up to ~30 ms through, and the read-ahead
        if (s == 16) assert(heard[s] <= (early ? 6 : 3) * BLOCK);
        else if (s > 16 && s < 24) assert(heard[s] == 0);
        else if (s == 24) assert(lost[s] <= (early ? 6 : 3) * BLOCK + 32 && heard[s] > 0);
        else assert(lost[s] <= (s == 15 ? 64 : 0) && heard[s] > 0);
      }
    }
  }
  // a quarter-note slice is not cut by the pulse half way through it
  for (early = 0; early < 2; early++) {
    clocked = 1, slice_ticks = 192, ccs = 0;
    cc(16 * 192 + 60, 0, 1);  // a third of the way in, before the mid pulse
    cc(20 * 192 + 60, 0, 0);
    play();
    expect(17, 21);
  }
  // just before its step, after the slice is on its way: that step, at once
  slice_ticks = 96, ccs = 0;
  cc(16 * 96 - LEAD / 2, 0, 1);
  cc(24 * 96 - LEAD / 2, 0, 0);
  play();
  assert(heard[16] <= 2 * BLOCK && heard[17] == 0 && lost[24] <= 2 * BLOCK && lost[25] == 0);

  // while stopped it acts at once; a MIDI start keeps it, the panel clears it
  slice_mute_clear();
  slice_mute_request(true, true, 5000000u);
  assert(slice_mute_on);
  slice_mute_tick(true, true, -1, 0, 0, 96, 6000000u);
  assert(slice_mute_on);
  slice_mute_tick(false, true, 0, 1, 0, 96, 6000100u);
  assert(slice_mute_on);
  slice_mute_clear();
  slice_mute_tick(true, false, 0, 0, 0, 96, 7000000u);
  assert(!slice_mute_on);
  puts("slice mute: silent for whole slices, back in sync sample for sample");
  return 0;
}
