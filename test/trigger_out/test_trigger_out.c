// Host test of the trigger output (0.28.0, BS-23). A small model of the
// firmware's three loops: 10 ms audio blocks (core 1), the step timer at 192
// ticks a beat and the main loop at 1 ms (core 0). Each kick that is played
// must raise the pin once, and nothing else may.
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// what the firmware code uses
#define INCLUDE_ECTOCORE 1
#define FILEZERO 0
#define SAMPLES_PER_BUFFER 441
#define SAMPLEINFO_TRANSIENTS_MAX 31
#define GPIO_TRIG_OUT 18
#define __not_in_flash_func(f) f
typedef struct {
  uint32_t size;
  uint16_t slice_num;
  int32_t *slice_start, *slice_stop;
  uint8_t num_channels, oversampling;
  uint16_t transient_num_1, transient_num_2, transient_num_3;
  uint16_t **transients;
} SampleInfo;
static SampleInfo info;
static volatile int32_t phases[2];
static uint8_t ectocore_trigger_mode;
static volatile uint32_t ecto_trig_out_last;
static bool ecto_trig_rearm;

static bool slice_mute_on;  // CC 102 (lib/slice_mute.h)

static double now;  // ms
static uint32_t to_ms_since_boot(int t) {(void)t;return 1000 + (uint32_t)now;}
static int get_absolute_time(void) {return 0;}
static uint32_t save_and_disable_interrupts(void) {return 0;}
static void restore_interrupts(uint32_t i) {(void)i;}

#define MAX_EDGES 40000
static double edge[MAX_EDGES];
static int edges, pin;
static double high_ms, longest_high;
static void gpio_put(int g, int v) {
  assert(g == GPIO_TRIG_OUT);
  if (v && !pin) {
    assert(edges < MAX_EDGES);
    edge[edges++] = now;
    high_ms = now;
  }
  if (!v && pin && now - high_ms > longest_high) longest_high = now - high_ms;
  pin = v;
}

#ifdef OLD_DETECTOR
#include "ectocore_loopstart_trig.h"
typedef struct {SampleInfo *snd[1];} Sample;
typedef struct {Sample sample[1];} SampleList;
static SampleList bank0 = {{{{&info}}}};
static SampleList *banks[1] = {&bank0};
static int sel_bank_cur, sel_sample_cur;
static int32_t phase_sample_old;
static bool realtime_stretch_is_active(void) {return false;}
#include "pulse.h"
static void timer_detect(void) {
#include "detector.h"
}
static EctoLoopstartTrigState loopstart;
#else
#include "beatrepeat.h"
#include "tripletrepeat.h"
#include "trig_out.h"
#include "pulse.h"
// one block with no effect on (the effects are in test_effects.c)
static void block_hits(int32_t phase, int32_t frames, bool jumped, int slice, bool forward,
                       uint8_t lane) {
#ifdef OLD_TRIG_OUT
  (void)slice;
  TrigOut_block(&trig_out, &info, phase, frames, jumped, forward, lane);
#else
  static TripletRepeat off = {.frame_clock = 100000};
  TrigOut_begin(&trig_out);
  TrigOut_block(&trig_out, &info, phase, frames, jumped, (uint8_t)slice, forward,
                frames * 14 / 5, lane);
  off.frame_clock += SAMPLES_PER_BUFFER;
  TrigOut_finish(&trig_out, &off, SAMPLES_PER_BUFFER, 0, 0, 0);
#endif
}
#endif

// ---- a loop of 16 slices, kicks on 0, 1, 5, 8, 9 and 13 ----
#define SLICES 16
#define STEPS 1500
static const int kick_slice[] = {0, 1, 5, 8, 9, 13};
#define KICKS ((int)(sizeof kick_slice / sizeof kick_slice[0]))
static int32_t starts[SLICES], stops[SLICES];
static uint16_t kicks[SAMPLEINFO_TRANSIENTS_MAX];
static uint16_t *lanes[3] = {kicks, NULL, NULL};
static bool is_kick[SLICES];
enum {STRAIGHT, JUMPS, RETRIG, REVERSE};
static const char *names[] = {"straight", "jumps", "retrigger", "reverse"};
static double step_at[STEPS];
static int step_slice[STEPS];
static int failures;
#ifdef WHOLE  // (0.34.0: a jump begins at its hit, not the read-ahead into it)
#define AHEAD(mode, frames) ((mode) == JUMPS || (mode) == RETRIG ? (frames) * 14 / 5 : 0)
#else
#define AHEAD(mode, frames) 0
#endif

static int total_missed, total_stray;

// `offset`: marker, in frames from its slice's start; `ticks`: timer ticks a
// step (96: an 1/8); `rate`: file frames a block at this tempo and pitch
static void run(int mode, int offset, double bpm, int ticks, int channels, int os,
                double drift, bool padded) {
  const int fb = 2 * channels, scale = os + 1;
  // the file's slice is a step long at `bpm`, off by `drift` (tempo jitter)
  const int len = (int)(44100.0 * scale * 30 / bpm);
  memset(kicks, 0, sizeof kicks);
  memset(is_kick, 0, sizeof is_kick);
  for (int i = 0; i < SLICES; i++) {
    starts[i] = i * len * fb;
    stops[i] = (i + 1) * len * fb;
  }
  for (int i = 0; i < KICKS; i++) {
    int at = kick_slice[i] * len / scale + offset;
    kicks[i] = (uint16_t)((at < 0 ? 0 : at) / 16);
    is_kick[kick_slice[i]] = true;
  }
  info = (SampleInfo){.size = (uint32_t)(SLICES * len * fb), .slice_num = SLICES,
                      .slice_start = starts, .slice_stop = stops,
                      .num_channels = (uint8_t)(channels - 1), .oversampling = (uint8_t)os,
                      .transient_num_1 = (uint16_t)(padded ? 16 : KICKS), .transients = lanes};
  ectocore_trigger_mode = 0;
  ecto_trig_out_last = 0;
  phases[0] = phases[1] = 0;
  edges = pin = 0;
  longest_high = 0;
  srand(7);
#ifdef OLD_DETECTOR
  phase_sample_old = 0;
  ecto_loopstart_trig_state_init(&loopstart);
#else
  trig_out = (TrigOut){.hits = trig_out.hits, .next = -1};
#endif
  const bool forward = mode != REVERSE;
  const double tick = 60000.0 / bpm / 192;
  const int frames = (int)lround(441 * scale * drift);
  double block = 3, rendered = -1, loop = 0;
  bool change = false, step_jump = false;
  int32_t phase_new = 0;
  int slice = 0, step = 0;
  for (long n = 0; step < STEPS; n++) {
    const double until = n * tick;
    for (;;) {  // the other two loops up to this tick
      double t = block;
      int what = 0;
      if (rendered >= 0 && rendered < t) {t = rendered;what = 1;}
      if (loop < t) {t = loop;what = 2;}
      if (t > until) break;
      now = t;
      if (what == 0) {  // a block starts
        bool jumped = false;
        if (!change && phases[0] > (int32_t)info.size) {
          change = true;
          phase_new = phases[0] - (int32_t)info.size;
          step_jump = false;
        }
        if (change) {
          phases[1] = phases[0];
          phases[0] = phase_new - (step_jump ? AHEAD(mode, frames) * fb : 0);
          change = false;
          jumped = true;
        }
#ifndef OLD_DETECTOR
        block_hits(phases[0], frames, jumped, slice, forward, ectocore_trigger_mode);
#else
        (void)jumped;
#endif
        rendered = block + 6;
        block += 10;
      } else if (what == 1) {  // and has been rendered
        phases[0] += frames * fb * (forward ? 1 : -1);
        if (phases[0] < 0 && !forward) phases[0] = 0;
        rendered = -1;
      } else {
#ifdef OLD_DETECTOR
        if (ecto_trig_out_last > 0 && to_ms_since_boot(0) - ecto_trig_out_last > 50) {
          gpio_put(GPIO_TRIG_OUT, 0);
          ecto_trig_out_last = 0;
        }
        EctoLoopstartTrigEvent e = ecto_loopstart_trig_step(
            &loopstart, 1, false, (uint8_t)slice, SLICES, kicks[0] <= 28, false);
        if (e != ECTO_LOOPSTART_TRIG_NONE &&
            (ecto_trig_out_last == 0 || to_ms_since_boot(0) - ecto_trig_out_last > 8)) {
          ecto_emit_trigger();
          ecto_loopstart_trig_mark_emitted(&loopstart, e);
        }
#else
        ecto_trig_release();
#endif
        loop += 1;
      }
    }
    now = until;
#ifndef OLD_DETECTOR
    ecto_trig_step();
#endif
    if (n % ticks == 0) {
      slice = mode == STRAIGHT || mode == REVERSE ? step % SLICES
              : mode == JUMPS                     ? rand() % SLICES
                                                  : 8;
      if (mode == REVERSE) slice = SLICES - 1 - slice;
      phase_new = forward ? starts[slice] : stops[slice];
      change = step_jump = true;
      step_at[step] = now;
      step_slice[step++] = slice;
    }
#ifdef OLD_DETECTOR
    timer_detect();
#endif
  }
  // each kick step owns the first edge from its landing on
  static bool used[MAX_EDGES];
  memset(used, 0, sizeof used);
  int played = 0, missed = 0, stray = 0, first = 0;
  const double late = AHEAD(mode, 441) / 44.1;  // the marker is reached so much later
  for (int i = 0; i + 2 < STEPS; i++) {  // (the last one's may still be to come)
    if (!is_kick[step_slice[i]] || mode == REVERSE) continue;
    played++;
    double hi = late + step_at[i] + (offset > 0 ? offset / 44.1 : 0) + 10 + 10 + 2 * tick;
    bool got = false;
    while (first < edges && edge[first] < late + step_at[i] - 12) first++;
    for (int e = first; e < edges && edge[e] <= hi && !got; e++) {
      if (!used[e]) used[e] = got = true;
    }
    if (!got) missed++;
  }
  for (int e = 0; e < edges; e++) stray += !used[e] && edge[e] < step_at[STEPS - 2];
  total_missed += missed;
  total_stray += stray;
  bool bad = missed || stray || longest_high > 53;
  if (bad) {
    failures++;
    printf("FAIL: %-9s marker %+4d frames, %3.0f BPM, %2d ticks, %d ch, os %d, x%.3f: "
           "%d kicks, %d missed, %d stray, longest pulse %.0f ms\n",
           names[mode], offset, bpm, ticks, channels, os, drift, played, missed, stray,
           longest_high);
  }
}

int main(void) {
  static const int offsets[] = {-60, 0, 9, 100, 300, 430, 460, 900};
  static const double bpms[] = {85, 120, 140, 170};
  int runs = 0;
  for (unsigned o = 0; o < sizeof offsets / sizeof offsets[0]; o++) {
    for (unsigned b = 0; b < sizeof bpms / sizeof bpms[0]; b++) {
      run(STRAIGHT, offsets[o], bpms[b], 96, 2, 0, 1, false);
      run(STRAIGHT, offsets[o], bpms[b], 96, 1, 0, 1.01, true);
      run(STRAIGHT, offsets[o], bpms[b], 96, 1, 0, 0.99, false);
      run(JUMPS, offsets[o], bpms[b], 96, 2, 0, 1, false);
      run(JUMPS, offsets[o], bpms[b], 96, 1, 0, 1.01, true);
      run(RETRIG, offsets[o], bpms[b], 48, 2, 0, 1, false);
      run(RETRIG, offsets[o], bpms[b], 24, 2, 0, 1, false);  // under 50 ms at 170
      run(REVERSE, offsets[o], bpms[b], 96, 2, 0, 1, false);
      runs += 8;
    }
    run(JUMPS, offsets[o], 170, 96, 2, 1, 1, false);  // a 2x oversampled file
    runs++;
  }
#ifndef OLD_DETECTOR
  // a lane that is all padding has no hits; a lone 0 is a hit at the start
  memset(kicks, 0, sizeof kicks);
  trig_out = (TrigOut){.next = -1};
  info.transient_num_1 = 16;
  block_hits(0, 441, true, 0, true, 0);
  assert(trig_out.hits == 0);
  info.transient_num_1 = 1;
  for (int i = 0; i < 4; i++) block_hits(0, 441, false, 0, false, 0);  // 30 ms on
  block_hits(0, 441, true, 0, true, 0);
  assert(trig_out.hits == 1);
  // the other lanes are empty here, and random mode (3) reads none
  for (uint8_t lane = 1; lane < 4; lane++)
    block_hits(0, 441, true, 0, true, lane);
  assert(trig_out.hits == 1);
  // playback that goes on past a slice without a step still finds its hits
  info.transient_num_1 = 2;
  kicks[0] = 1;
  kicks[1] = (uint16_t)((starts[1] / (2 * (info.num_channels + 1)) + 32) / 32);
  for (int i = 0; i < 4; i++) block_hits(0, 441, false, 0, false, 0);
  int32_t at = 0;
  for (int i = 0; i < 40; i++, at += 882 * 2 * (info.num_channels + 1))
    block_hits(at, 882, i == 0, 0, true, 0);
  assert(trig_out.hits == 3);
  // muted (CC 102): no edge, and none left over for the unmute
  edges = pin = 0;
  ecto_trig_out_last = 0;
  ecto_trig_step();
  ecto_trig_release();
  gpio_put(GPIO_TRIG_OUT, 0);
  ecto_trig_out_last = 0;
  ecto_trig_rearm = false;
  edges = 0;
  slice_mute_on = true;
  trig_out.hits++;
  ecto_trig_step();
  assert(edges == 0 && !pin);
  slice_mute_on = false;
  ecto_trig_step();
  assert(edges == 0 && !pin);
#endif
  printf("trigger_out: %d of %d runs failed (%d kicks missed, %d stray)\n", failures, runs,
         total_missed, total_stray);
  return failures != 0;
}
