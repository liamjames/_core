// Clock and slice trace (Ectocore fork). Debug builds only.
//
// With FORK_CLOCK_DEBUG defined (the CI workflow's "clock_debug" input), the
// clock input, the timer and the audio callback log what they do with each
// clock pulse and slice into a small ring, and the main loop prints it over
// USB serial. It was added to find why loops run one slice early against an
// external clock. Lines look like:
//
//   [clk] 1234567 start   total=0 open=1 meta=1
//   [clk] 1234570 publish beat=0 slice=0 total=0 phase=44
//   [clk] 1234580 applied phase=44 neg=0
//   [clk] 1500012 pulse   total=1 beat=1 new=1
//
// The first number is time_us_32(). Events are logged from the timer, the
// input loop and the audio core, so the ring is guarded by a critical
// section; printing happens only from the main loop. If the ring overflows,
// the oldest lines are dropped and a "lost" count is printed.
//
// The default build does not include it: the macros compile to nothing.

#ifndef CLOCK_DEBUG_H
#define CLOCK_DEBUG_H

#ifdef FORK_CLOCK_DEBUG

#include <stdint.h>
#include <stdio.h>

#include "pico/sync.h"
#include "pico/time.h"

#define CLOCK_DEBUG_N 128

enum {
  CLK_START = 0,   // clock_handling_start: a = total, b = fil_is_open, c = meta
  CLK_PULSE,       // clock_in_do_update counted a pulse: a = total
  CLK_EARLY,       // timer_step returned before the beat logic: a = reason
  CLK_RESTART,     // timer_step consumed a restart: a = beat, b = clock_in_do
  CLK_CLOCKSTEP,   // clock path: a = total, b = new beat, c = 1 if published
  CLK_PUBLISH,     // do_update_phase_from_beat_current: a = beat, b = slice,
                   // c = phase
  CLK_APPLIED,     // audio callback applied a phase: a = phase
  CLK_SEEK,        // audio callback seek: a = phase, b = negative latency
  CLK_INFO,        // at a clock start: a = latency_factor x 100,
                   // b = splice_trigger, c = slice_num
};

typedef struct {
  uint32_t t;
  uint8_t kind;
  int32_t a, b, c;
} ClockDebugEvent;

static ClockDebugEvent clock_debug_ring[CLOCK_DEBUG_N];
static volatile uint32_t clock_debug_w = 0;
static uint32_t clock_debug_r = 0;
static uint32_t clock_debug_lost = 0;
static critical_section_t clock_debug_cs;
static bool clock_debug_ready = false;

static inline void clock_debug_init(void) {
  if (clock_debug_ready) return;
  critical_section_init(&clock_debug_cs);
  clock_debug_ready = true;
}

static inline void clock_debug_log(uint8_t kind, int32_t a, int32_t b,
                                   int32_t c) {
  if (!clock_debug_ready) return;
  critical_section_enter_blocking(&clock_debug_cs);
  ClockDebugEvent *e = &clock_debug_ring[clock_debug_w % CLOCK_DEBUG_N];
  e->t = time_us_32();
  e->kind = kind;
  e->a = a;
  e->b = b;
  e->c = c;
  clock_debug_w++;
  critical_section_exit(&clock_debug_cs);
}

static inline void clock_debug_poll(void) {
  if (!clock_debug_ready) return;
  for (uint8_t n = 0; n < 16; n++) {
    ClockDebugEvent e;
    critical_section_enter_blocking(&clock_debug_cs);
    uint32_t w = clock_debug_w;
    if (clock_debug_r == w) {
      critical_section_exit(&clock_debug_cs);
      return;
    }
    if (w - clock_debug_r > CLOCK_DEBUG_N) {
      clock_debug_lost += w - clock_debug_r - CLOCK_DEBUG_N;
      clock_debug_r = w - CLOCK_DEBUG_N;
    }
    e = clock_debug_ring[clock_debug_r % CLOCK_DEBUG_N];
    clock_debug_r++;
    critical_section_exit(&clock_debug_cs);
    if (clock_debug_lost) {
      printf("[clk] lost %lu\n", (unsigned long)clock_debug_lost);
      clock_debug_lost = 0;
    }
    switch (e.kind) {
      case CLK_START:
        printf("[clk] %lu start   total=%ld open=%ld meta=%ld\n",
               (unsigned long)e.t, (long)e.a, (long)e.b, (long)e.c);
        break;
      case CLK_PULSE:
        printf("[clk] %lu pulse   total=%ld\n", (unsigned long)e.t, (long)e.a);
        break;
      case CLK_EARLY:
        printf("[clk] %lu early   reason=%ld\n", (unsigned long)e.t, (long)e.a);
        break;
      case CLK_RESTART:
        printf("[clk] %lu restart beat=%ld clock=%ld\n", (unsigned long)e.t,
               (long)e.a, (long)e.b);
        break;
      case CLK_CLOCKSTEP:
        printf("[clk] %lu step    total=%ld new=%ld published=%ld\n",
               (unsigned long)e.t, (long)e.a, (long)e.b, (long)e.c);
        break;
      case CLK_PUBLISH:
        printf("[clk] %lu publish beat=%ld slice=%ld phase=%ld\n",
               (unsigned long)e.t, (long)e.a, (long)e.b, (long)e.c);
        break;
      case CLK_APPLIED:
        printf("[clk] %lu applied phase=%ld\n", (unsigned long)e.t, (long)e.a);
        break;
      case CLK_INFO:
        printf("[clk] %lu info    latency_factor=%ld/100 splice_trigger=%ld "
               "slices=%ld\n",
               (unsigned long)e.t, (long)e.a, (long)e.b, (long)e.c);
        break;
      case CLK_SEEK:
        printf("[clk] %lu seek    phase=%ld neg=%ld\n", (unsigned long)e.t,
               (long)e.a, (long)e.b);
        break;
    }
  }
}

#define CLOCK_DEBUG_INIT() clock_debug_init()
#define CLOCK_DEBUG(kind, a, b, c) \
  clock_debug_log((kind), (int32_t)(a), (int32_t)(b), (int32_t)(c))
#define CLOCK_DEBUG_POLL() clock_debug_poll()

#else

#define CLOCK_DEBUG_INIT() ((void)0)
#define CLOCK_DEBUG(kind, a, b, c) ((void)0)
#define CLOCK_DEBUG_POLL() ((void)0)

#endif  // FORK_CLOCK_DEBUG
#endif  // CLOCK_DEBUG_H
