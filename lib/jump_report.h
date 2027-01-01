// Jump report (Ectocore fork, 0.33.2). Debug builds only (BS-31).
//
// With FORK_JUMP_REPORT defined (the CI workflow's "jump_report" input), the
// audio core notes, for every jump it makes, where in the file it really began to
// read and where the piece before it ended; the main loop holds that against the
// sample's hit markers and prints it over USB serial:
//
//   [jump] slice 13 kick: starts 12.4 ms LATE, inside the hit | piece before: 13.1 ms of the next hit heard, then cut | made 4 ms after it was asked for
//   [jump] slice 13 kick: whole, starts 14.2 ms before it | piece before: clean | ...
//   [sum] OLD (as 0.33.1): 41 jumps, 37 inside a hit (mean 12.1, most 14.3 ms), 22 ran into the next hit; slowest block 41%, 0 too slow, 0 not ready
//
// Times are as heard (the tempo is taken out). Keys in the terminal:
//   o  jumps are timed as in 0.33.1 (this is how it starts)
//   n  jumps are timed as in 0.33.2, for the 28 ms the file is read ahead
//   j  a line for each jump, on or off; the sums go on
//
// Times of BREAK's own short notes are left out. RAM: about 1 KB, and nothing in the default build, where it compiles to nothing.

#ifndef JUMP_REPORT_H
#define JUMP_REPORT_H

#ifdef FORK_JUMP_REPORT

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define JUMP_REPORT_N 32
#define JUMP_REPORT_US 4000000
#define JUMP_REPORT_NEAR 450  // a hit this near belongs to the jump, ms / 10

typedef struct {
  int32_t to, from;  // bytes into the loop: where the new piece begins to sound,
                     // where the old one stopped
  uint32_t wait;     // us from the timer's asking to the audio core's doing
  uint8_t bank, sample;
  bool note, back;   // a BREAK note, played backwards
} JumpRecord;

static JumpRecord jump_ring[JUMP_REPORT_N];
static volatile uint32_t jump_w = 0, jump_r = 0;  // audio core, main loop
static volatile uint32_t jump_lost = 0;  // (jump_asked, jump_report_old: lib/globals.h)
static volatile uint32_t jump_block_max = 0, jump_block_over = 0, jump_no_buffer = 0;
static bool jump_now = false;
static uint32_t jump_waited;

// audio core: a jump is taken in this block
static inline void jump_report_applied(void) {
  jump_now = true;
  jump_waited = time_us_32() - jump_asked;
}
// audio core: the new piece is about to be read from byte `to` of the loop
static inline void jump_report_seek(int32_t to, int32_t from) {
  if (!jump_now) return;
  jump_now = false;
  uint32_t w = jump_w;
  if (w - jump_r >= JUMP_REPORT_N) {
    jump_lost++;
    return;
  }
  jump_ring[w % JUMP_REPORT_N] =
      (JumpRecord){to, from, jump_waited, sel_bank_cur, sel_sample_cur, groove.note, !phase_forward};
  __dmb();
  jump_w = w + 1;
}
// audio core: an unmuted block took `us`
static inline void jump_report_block(uint32_t us) {
  if (us > jump_block_max) jump_block_max = us;
  if (us > 1000000u * SAMPLES_PER_BUFFER / 44100u) jump_block_over++;
}

// The marked hit nearest to byte `at`, as its distance in ms / 10 as heard, or
// INT32_MAX; *lane is its kind.
static int32_t jump_report_hit(const SampleInfo *si, int32_t at, uint8_t *lane) {
  int32_t size = (int32_t)si->size, bpf = 2 * (si->num_channels + 1), best = INT32_MAX;
  uint8_t n[3] = {si->transient_num_1, si->transient_num_2, si->transient_num_3};
  for (uint8_t l = 0; l < 3; l++) {
    if (si->transients == NULL || si->transients[l] == NULL) continue;
    for (uint8_t i = 0; i < n[l] && i < SAMPLEINFO_TRANSIENTS_MAX; i++) {
      uint16_t m = si->transients[l][i];
      if (m == 0 && i > 0) continue;  // (padding)
      int32_t d = ((int32_t)m * 16 * bpf - at) % size;
      if (d > size / 2) d -= size;
      if (d < -size / 2) d += size;
      int32_t t = (int32_t)((int64_t)d * 100 * si->bpm / ((int64_t)bpf * 441 * (sf->bpm_tempo ? sf->bpm_tempo : 1)));
      int32_t a = t < 0 ? -t : t, b = best < 0 ? -best : best;
      if (a < b) best = t, *lane = l;
    }
  }
  return best;
}

static uint32_t jump_n, jump_late_n, jump_late_sum, jump_late_max, jump_ran_n;

static void jump_report_sum(void) {
  printf("[sum] %s: %lu jumps, %lu inside a hit (mean %lu.%lu, most %lu.%lu ms), %lu ran into the next hit; "
         "slowest block %lu%%, %lu too slow, %lu not ready, %lu not shown\n",
         jump_report_old ? "OLD (as 0.33.1)" : "NEW (0.33.2)", (unsigned long)jump_n, (unsigned long)jump_late_n,
         (unsigned long)(jump_late_n ? jump_late_sum / jump_late_n / 10 : 0),
         (unsigned long)(jump_late_n ? jump_late_sum / jump_late_n % 10 : 0), (unsigned long)(jump_late_max / 10),
         (unsigned long)(jump_late_max % 10), (unsigned long)jump_ran_n,
         (unsigned long)(jump_block_max / (10000u * SAMPLES_PER_BUFFER / 44100u)), (unsigned long)jump_block_over,
         (unsigned long)jump_no_buffer, (unsigned long)jump_lost);
  jump_n = jump_late_n = jump_late_sum = jump_late_max = jump_ran_n = 0;
  jump_block_max = jump_block_over = jump_no_buffer = jump_lost = 0;
}

// Main loop.
static bool jump_lines = true;
static void jump_report_poll(void) {
  static const char *const names[3] = {"kick", "snare", "other"};
  static uint32_t next = 0;
  for (uint8_t k = 0; k < 4 && jump_r != jump_w; k++) {
    __dmb();
    JumpRecord r = jump_ring[jump_r % JUMP_REPORT_N];
    jump_r = jump_r + 1;
    if (r.bank != sel_bank_cur || r.sample != sel_sample_cur || !metadata_ready(r.bank)) continue;
    const SampleInfo *si = banks[r.bank]->sample[r.sample].snd[FILEZERO];
    if (si == NULL || si->size == 0 || si->slice_num == 0 || si->bpm == 0) continue;
    int32_t size = (int32_t)si->size, d = (r.to - r.from) % size, two_ms = 176 * (si->num_channels + 1);
    if (d > size / 2) d -= size;
    if (d < -size / 2) d += size;
    if (d > -two_ms && d < two_ms && !r.back) continue;  // it only goes on
    uint8_t lane = 0, over = 0;
    int32_t hit = jump_report_hit(si, r.to, &lane), ran = jump_report_hit(si, r.from, &over);
    bool on = hit < JUMP_REPORT_NEAR && hit > -JUMP_REPORT_NEAR, late = on && hit < -20;  // (2 ms: the fade)
    bool into = ran < -20 && ran > -JUMP_REPORT_NEAR;
    if (r.note || r.back) continue;  // BREAK's notes are short on purpose
    jump_n++, jump_ran_n += into;
    if (late) {
      jump_late_n++, jump_late_sum += (uint32_t)-hit;
      if ((uint32_t)-hit > jump_late_max) jump_late_max = (uint32_t)-hit;
    }
    if (!jump_lines) continue;
    int32_t at = (r.to % size + size) % size;
    printf("[jump] slice %ld ", (long)((int64_t)at * si->slice_num / size));
    if (!on)
      printf("no hit near");
    else if (late)
      printf("%s: starts %ld.%ld ms LATE, inside the hit", names[lane], (long)(-hit / 10), (long)(-hit % 10));
    else
      printf("%s: whole, starts %ld.%ld ms before it", names[lane], (long)(hit > 0 ? hit / 10 : 0), (long)(hit > 0 ? hit % 10 : 0));
    if (into)
      printf(" | piece before: %ld.%ld ms of the next %s heard, then cut", (long)(-ran / 10), (long)(-ran % 10), names[over]);
    else
      printf(" | piece before: clean");
    printf(" | made %lu ms after it was asked for\n", (unsigned long)(r.wait / 1000));
  }
  uint32_t t = time_us_32();
  if ((int32_t)(t - next) >= 0) {
    next = t + JUMP_REPORT_US;
    if (!playback_stopped) jump_report_sum();
  }
}

static void jump_report_key(int c) {
  if (c == 'j') {
    jump_lines = !jump_lines;
  } else if (c == 'o' || c == 'n') {
    jump_report_sum();
    jump_report_old = c == 'o';
    printf("[sum] ---- now %s ----\n", jump_report_old ? "OLD (as 0.33.1)" : "NEW (0.33.2)");
  }
}

#endif  // FORK_JUMP_REPORT
#endif  // JUMP_REPORT_H
