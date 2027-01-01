// CPU headroom report (Ectocore fork, 0.12.0). Debug builds only.
//
// With FORK_CPU_REPORT defined (the CI workflow's "cpu_report" input), the
// audio callback times every unmuted block and every profiled stage (the
// AP_* points in lib/audio_callback.h), and the main loop prints a report
// over USB serial every 2 s:
//
//   [cpu] fx-v0.12.0: 200 blocks, load mean 38.2% max 61.0%, 0 over budget
//   [cpu]   no BREAK effect: mean 35.1% max 40.2% (120 blocks)
//   [cpu]   BREAK 7 beat repeat: mean 41.0% max 61.0% (24 blocks)
//   [cpu]   stages mean/max %: ott 1.2/1.4 resample 9.8/14.0 ...
//   [cpu]   slowest block: BREAK 7 13
//
// Load is the callback's time as a share of one audio block (10 ms at 441
// frames). Over budget means a block took longer than that: sustained, the
// firmware mutes and switches the effects off. Per BREAK effect, the load
// is over the blocks in which that effect was running, so comparing it with
// "no BREAK effect" gives its cost. Muted blocks are not counted.
//
// Since 0.21.1 it also prints two [sd] lines for the sample sets plan
// (docs/fork/SETS.md step 0): the boot scan time, a 4 KB read, bank load
// times, the detail arena and free heap.
//
// RAM: about 0.7 KB (plus 0.5 KB of read buffer at boot). Off (the
// default), it compiles to nothing.

#ifndef CPU_REPORT_H
#define CPU_REPORT_H

#ifdef FORK_CPU_REPORT

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio_profile.h"
#include "pico/time.h"

// lib/break_knob.h (included later) defines this: > 0 while a BREAK slot runs
extern uint8_t break_fx_beat_activated[16];

#define CPU_REPORT_US 2000000
#define CPU_BLOCK_US (1000000u * SAMPLES_PER_BUFFER / 44100u)

typedef struct {
  uint32_t blocks, sum_us, max_us, over;
  uint32_t idle_blocks, idle_sum, idle_max;  // no BREAK effect running
  uint32_t fx_blocks[16], fx_sum[16], fx_max[16];
  uint32_t stage_sum[AP_COUNT], stage_max[AP_COUNT];
  uint16_t worst_fx;  // BREAK slots running in the slowest block
} CpuReport;

static CpuReport cpu_acc, cpu_snap;
static uint32_t cpu_stage_block[AP_COUNT];
static volatile bool cpu_report_request = false;
static volatile bool cpu_report_ready = false;

static const char *const cpu_fx_names[16] = {
    "distortion", "loss",        "bitcrush",      "filter",
    "time stretch", "triplet repeat", "comb",     "beat repeat",
    "slice tunnel", "rhythmic edits", "pitch down", "pitch up",
    "reverse",    "retrigger",   "retrigger pitch", "tape stop"};

// names of the AP_* stages (lib/audio_profile.h) on this fork
static const char *const cpu_stage_names[AP_COUNT] = {
    "open",     "close",  "seek",     "read",    "stretch seek",
    "stretch read", "beat repeat", "saturate", "shaper", "fuzz",
    "bitcrush", "resample", "filter", "pan",     "ott",
    "delay setup", "triplet repeat", "comb", "digital", "convert",
    "stretch"};

// audio core: a profiled stage finished
void cpu_report_stage(unsigned stage, uint32_t started) {
  if (stage < AP_COUNT) cpu_stage_block[stage] += time_us_32() - started;
}

// audio core: the start of a block
static inline void cpu_report_begin(void) {
  memset(cpu_stage_block, 0, sizeof(cpu_stage_block));
}

// audio core: an unmuted block took us microseconds
static void cpu_report_end(uint32_t us) {
  CpuReport *a = &cpu_acc;
  a->blocks++;
  a->sum_us += us;
  if (us > CPU_BLOCK_US) a->over++;
  uint16_t running = 0;
  for (uint8_t i = 0; i < 16; i++) {
    if (break_fx_beat_activated[i] == 0) continue;
    running |= (uint16_t)(1u << i);
    a->fx_blocks[i]++;
    a->fx_sum[i] += us;
    if (us > a->fx_max[i]) a->fx_max[i] = us;
  }
  if (running == 0) {
    a->idle_blocks++;
    a->idle_sum += us;
    if (us > a->idle_max) a->idle_max = us;
  }
  if (us > a->max_us) {
    a->max_us = us;
    a->worst_fx = running;
  }
  for (unsigned s = 0; s < AP_COUNT; s++) {
    a->stage_sum[s] += cpu_stage_block[s];
    if (cpu_stage_block[s] > a->stage_max[s]) {
      a->stage_max[s] = cpu_stage_block[s];
    }
  }
  if (cpu_report_request) {
    cpu_snap = cpu_acc;
    memset(&cpu_acc, 0, sizeof(cpu_acc));
    __sync_synchronize();
    cpu_report_request = false;
    cpu_report_ready = true;
  }
}

// tenths of a percent of one block
static inline uint32_t cpu_permille(uint32_t us) {
  return us * 1000u / CPU_BLOCK_US;
}

static void cpu_print_load(const char *what, uint32_t n, uint32_t sum,
                           uint32_t max) {
  uint32_t mean = n ? cpu_permille(sum / n) : 0;
  uint32_t mx = cpu_permille(max);
  printf("[cpu]   %s: mean %lu.%lu%% max %lu.%lu%% (%lu blocks)\n", what,
         (unsigned long)(mean / 10), (unsigned long)(mean % 10),
         (unsigned long)(mx / 10), (unsigned long)(mx % 10),
         (unsigned long)n);
}

// main loop: ask the audio core for a snapshot every 2 s, print it
void cpu_report_poll(void) {
  static uint32_t next = 0;
  if (cpu_report_ready) {
    __sync_synchronize();
    const CpuReport *r = &cpu_snap;
    uint32_t mean = r->blocks ? cpu_permille(r->sum_us / r->blocks) : 0;
    uint32_t mx = cpu_permille(r->max_us);
#ifdef FORK_VERSION_STR
    const char *version = FORK_VERSION_STR;
#else
    const char *version = "?";
#endif
    printf("[cpu] fx-v%s: %lu blocks, load mean %lu.%lu%% max %lu.%lu%%, "
           "%lu over budget\n",
           version, (unsigned long)r->blocks, (unsigned long)(mean / 10),
           (unsigned long)(mean % 10), (unsigned long)(mx / 10),
           (unsigned long)(mx % 10), (unsigned long)r->over);
    cpu_print_load("no BREAK effect", r->idle_blocks, r->idle_sum,
                   r->idle_max);
    for (uint8_t i = 0; i < 16; i++) {
      if (r->fx_blocks[i] == 0) continue;
      char what[32];
      snprintf(what, sizeof(what), "BREAK %u %s", i, cpu_fx_names[i]);
      cpu_print_load(what, r->fx_blocks[i], r->fx_sum[i], r->fx_max[i]);
    }
    printf("[cpu]   stages mean/max %%:");
    for (unsigned s = 0; s < AP_COUNT; s++) {
      if (r->stage_max[s] == 0) continue;
      uint32_t sm = r->blocks ? cpu_permille(r->stage_sum[s] / r->blocks) : 0;
      uint32_t sx = cpu_permille(r->stage_max[s]);
      printf(" %s %lu.%lu/%lu.%lu", cpu_stage_names[s],
             (unsigned long)(sm / 10), (unsigned long)(sm % 10),
             (unsigned long)(sx / 10), (unsigned long)(sx % 10));
    }
    printf("\n[cpu]   slowest block: BREAK");
    if (r->worst_fx == 0) printf(" none");
    for (uint8_t i = 0; i < 16; i++) {
      if (r->worst_fx & (1u << i)) printf(" %u", i);
    }
    printf("\n");
    // sample sets step 0 (docs/fork/SETS.md): SD card and bank-load costs
    printf("[sd] boot scan %lu ms for %u samples (%lu files rejected); one "
           "open + %lu B read %lu us\n",
           (unsigned long)(sd_report_scan_us / 1000),
           (unsigned)total_number_samples, (unsigned long)sd_report_rejected,
           (unsigned long)sd_report_probe_bytes,
           (unsigned long)sd_report_probe_us);
    printf("[sd] bank %lu resident, %lu loads; last load %lu ms, max %lu ms; "
           "arena %lu/%lu B; free heap %lu B, min %lu B\n",
           (unsigned long)(metadata_status.resident_bank + 1),
           (unsigned long)metadata_status.generation,
           (unsigned long)(metadata_status.transition_us / 1000),
           (unsigned long)(metadata_status.maximum_transition_us / 1000),
           (unsigned long)metadata_status.arena_used,
           (unsigned long)metadata_status.arena_capacity,
           (unsigned long)getFreeHeap(),
           (unsigned long)metadata_status.minimum_free_heap);
#ifdef INCLUDE_ECTOCORE
    // sample sets (0.22.0): the set, its catalogue index and set changes
    printf("[sd] sets %s, set %u; index: listing %lu ms, read %lu ms, "
           "file scan %lu ms, %lu loaded, %lu written; %lu set changes, last "
           "%lu ms + seek maps %lu ms\n",
           fork_sets_on ? "on" : "off", (unsigned)fork_set_cur + 1,
           (unsigned long)(metadata_index_stats.listing_us / 1000),
           (unsigned long)(metadata_index_stats.read_us / 1000),
           (unsigned long)(metadata_index_stats.scan_us / 1000),
           (unsigned long)metadata_index_stats.loaded,
           (unsigned long)metadata_index_stats.written,
           (unsigned long)fork_set_switches,
           (unsigned long)(fork_set_switch_us / 1000),
           (unsigned long)(fork_set_prepare_us / 1000));
    printf("[sd] sets at power-on: %u found, %u indexes built, %u failed, "
           "%lu ms\n",
           (unsigned)fork_sets_found, (unsigned)fork_sets_built,
           (unsigned)fork_sets_failed, (unsigned long)fork_sets_prepare_ms);
    // gap-free set changes (0.23.0, lib/fork_set_swap.h)
    printf("[sd] background sets: %lu swaps (%lu late, %lu slow path); last "
           "read %lu ms, swap %lu us, bank %lu ms\n",
           (unsigned long)fork_set_swaps, (unsigned long)fork_set_late,
           (unsigned long)fork_set_slow, (unsigned long)fork_set_ready_ms,
           (unsigned long)fork_set_swap_us, (unsigned long)fork_set_bank_ms);
    // gap-free bank changes (0.27.0, lib/fork_set_swap.h)
    printf("[sd] background banks: %lu swaps (%lu slow path); last read "
           "%lu ms, swap %lu us, bank %lu ms\n",
           (unsigned long)fork_bank_swaps, (unsigned long)fork_bank_slow,
           (unsigned long)fork_bank_ready_ms, (unsigned long)fork_bank_swap_us,
           (unsigned long)fork_bank_load_ms);
#endif
    cpu_report_ready = false;
  }
  uint32_t now = time_us_32();
  if ((int32_t)(now - next) >= 0 && !cpu_report_request &&
      !cpu_report_ready) {
    next = now + CPU_REPORT_US;
    cpu_report_request = true;
  }
}

#define CPU_REPORT_BEGIN() cpu_report_begin()
#define CPU_REPORT_END(us) cpu_report_end((uint32_t)(us))
#define CPU_REPORT_POLL() cpu_report_poll()

#else

#define CPU_REPORT_BEGIN() ((void)0)
#define CPU_REPORT_END(us) ((void)0)
#define CPU_REPORT_POLL() ((void)0)

#endif  // FORK_CPU_REPORT
#endif  // CPU_REPORT_H
