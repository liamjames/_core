// Ectocore fork: host test of the MIDI input jack parser (lib/onewiremidi2.h)
// for build scenarios BS-07 and BS-09 (docs/fork/BUILD_SCENARIOS.md).
//
// BS-07 (0.15.0, fixed 0.15.1): CCs on the jack were never passed on, and
//   running status timed out after 1 ms of loop time, so a CC sent once a
//   bar between clock bytes was dropped.
// BS-09 (0.18.0, fixed 0.18.1): plugging or unplugging the cable chattered
//   the line; noise framed as clocks raced the slices and stray CCs changed
//   settings. After a framing error the parser must drop every byte for
//   300 ms and forget any half-received message.
//
// The PIO, the UART program and the clock are stubbed: bytes are fed into a
// fake RX FIFO and time is set by hand.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define INCLUDE_ECTOCORE 1
typedef unsigned int uint;
typedef struct fake_pio *PIO;
typedef void (*callback_void)(void);
typedef void (*callback_int)(int);
typedef void (*callback_int_int)(int, int);
typedef void (*callback_uint8_uint8_uint8)(uint8_t, uint8_t, uint8_t);

static uint8_t fifo[256];
static unsigned fifo_head, fifo_tail;
static bool framing_irq;
static uint32_t now_us = 1000000;

static uint32_t time_us_32(void) { return now_us; }
static bool pio_sm_is_rx_fifo_empty(PIO pio, uint sm) {
  (void)pio, (void)sm;
  return fifo_head == fifo_tail;
}
static uint8_t uart_rx_program_getc(PIO pio, uint sm) {
  (void)pio, (void)sm;
  return fifo[fifo_tail++ & 255];
}
static bool pio_interrupt_get(PIO pio, uint irq) {
  (void)pio, (void)irq;
  return framing_irq;
}
static void pio_interrupt_clear(PIO pio, uint irq) {
  (void)pio, (void)irq;
  framing_irq = false;
}
static const int uart_rx_program = 0;
static uint pio_add_program(PIO pio, const int *p) {
  (void)pio, (void)p;
  return 0;
}
static void uart_rx_program_init(PIO pio, uint sm, uint off, uint pin,
                                 uint baud) {
  (void)pio, (void)sm, (void)off, (void)pin, (void)baud;
}

#define main onewiremidi_unused_main
#include "onewiremidi2.h"
#undef main

static int clocks, starts, stops, ccs;
static uint8_t last_cc, last_val;
static void on_clock(void) { clocks++; }
static void on_start(void) { starts++; }
static void on_stop(void) { stops++; }
static void on_cc(uint8_t ch, uint8_t cc, uint8_t val) {
  (void)ch;
  ccs++;
  last_cc = cc;
  last_val = val;
}

static void feed(const uint8_t *b, unsigned n) {
  for (unsigned i = 0; i < n; i++) fifo[fifo_head++ & 255] = b[i];
}
static void drain(Onewiremidi *m) {
  while (fifo_head != fifo_tail) Onewiremidi_receive(m);
}
static void reset_counts(void) { clocks = starts = stops = ccs = 0; }

static int failures;
#define CHECK(cond, ...)               \
  do {                                 \
    if (!(cond)) {                     \
      printf("FAIL: " __VA_ARGS__);    \
      printf("\n");                    \
      failures++;                      \
    }                                  \
  } while (0)

int main(void) {
  Onewiremidi *m = Onewiremidi_new(NULL, 0, 15, NULL, NULL, on_start, NULL,
                                   on_stop, on_clock, on_cc);

  // BS-07: a CC on the jack reaches the callback (channel 1)
  reset_counts();
  feed((const uint8_t[]){0xb0, 85, 5}, 3);
  drain(m);
  CHECK(ccs == 1 && last_cc == 85 && last_val == 5,
        "BS-07: CC 85 = 5 on the jack was not passed on (ccs %d)", ccs);

  // BS-07: running status survives long loop gaps between clock bytes
  // (the Performer sends CC 85 once a bar, between clocks)
  reset_counts();
  for (int bar = 0; bar < 4; bar++) {
    for (int c = 0; c < 96; c++) {
      feed((const uint8_t[]){0xf8}, 1);
      drain(m);
      now_us += 20000;  // 125 BPM: ~20 ms per clock, far over 1 ms
    }
    feed((const uint8_t[]){85, 5}, 2);  // running status: data bytes only
    drain(m);
  }
  CHECK(clocks == 384, "BS-07: %d of 384 clocks read", clocks);
  CHECK(ccs == 4, "BS-07: %d of 4 running-status CCs read across clock gaps",
        ccs);

  // BS-07: a message split across two loop passes 2 ms apart
  reset_counts();
  feed((const uint8_t[]){0xb0, 86}, 2);
  drain(m);
  now_us += 2000;
  feed((const uint8_t[]){4}, 1);
  drain(m);
  CHECK(ccs == 1 && last_cc == 86 && last_val == 4,
        "BS-07: a CC split over two loop passes was dropped");

  // BS-07: CC 0 and 1 stay USB-only (CC 0 rebooted into the loader, BS-05)
  reset_counts();
  feed((const uint8_t[]){0xb0, 0, 0, 0xb0, 1, 0}, 6);
  drain(m);
  CHECK(ccs == 0, "BS-07: CC 0/1 on the jack were passed on");

  // BS-09: a framing error drops every byte for 300 ms, clocks and CCs too
  reset_counts();
  now_us += 1000000;
  framing_irq = true;
  for (int i = 0; i < 50; i++) {
    feed((const uint8_t[]){0xf8, 0xf8, 0xb0, 18, 127}, 5);
    drain(m);
    now_us += 5000;  // 250 ms in all
  }
  CHECK(clocks == 0 && ccs == 0,
        "BS-09: noise read as %d clocks and %d CCs inside 300 ms", clocks,
        ccs);
  // a data byte left over from the noise must not complete a CC afterwards
  now_us += 60000;  // past 300 ms
  feed((const uint8_t[]){64}, 1);
  drain(m);
  CHECK(ccs == 0, "BS-09: a half-received message survived the noise");
  // then the input reads normally again
  feed((const uint8_t[]){0xf8, 0xfa, 0xb0, 24, 64, 0xfc}, 6);
  drain(m);
  CHECK(clocks == 1 && starts == 1 && stops == 1 && ccs == 1 && last_cc == 24,
        "BS-09: input did not recover after the noise (clocks %d, starts %d, "
        "stops %d, ccs %d)",
        clocks, starts, stops, ccs);

  Onewiremidi_destroy(m);
  if (failures) return 1;
  printf("DIN MIDI parser: CCs, running status, noise drop OK\n");
  return 0;
}
