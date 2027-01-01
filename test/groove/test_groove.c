// Host test of AMEN and BREAK by the phrase (0.31.0): lib/groove_plan.h,
// lib/groove_compose.h, lib/groove.h and lib/groove_fx.h on a clock, with an
// audio core that takes a jump at the start of each 10 ms block, as the module
// does. Every kick and snare that was written must be struck on time, once and at
// its own level, whatever BREAK plays between them.
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INCLUDE_ECTOCORE 1
static uint32_t rng = 1;
static int random_integer_in_range(int lo, int hi) {
  rng = rng * 1664525u + 1013904223u;
  return lo + (int)((rng >> 8) % (uint32_t)(hi - lo + 1));
}
#include "break_bar.h"
#include "amen_turing.h"
#include "sampleinfo.h"

#define CHECK(c, ...) \
  do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); exit(1); } } while (0)

// --- the firmware around it -------------------------------------------------
#define PITCH_VAL_MID 48
#define SAMPLES_PER_BUFFER 441
#define BLOCKS_PER_SECOND 100
#define FILEZERO 0
#define PLAY_NORMAL 0
#define CV_AMEN 0
#define GPIO_LED_TAPTEMPO 0
#define REALTIME_STRETCH_Q8_ONE 256
enum { FX_TIMESTRETCH = 4, FX_SCRATCH = 11, FX_FILTER, FX_REPITCH, FX_REVERSE, FX_TAPE_STOP };
enum { SLICE_TUNNEL_IDLE, SLICE_TUNNEL_ARMED, SLICE_TUNNEL_PLAYING };
enum { BREAK_MOD_HOLD, BREAK_MOD_UP };
enum { BREAK_RHYTHM_IDLE };
static float pitch_vals[73];
static SampleInfo smp[2];
static struct { SampleInfo *snd[1]; } slot_[2] = {{{&smp[0]}}, {{&smp[1]}}};
static struct { __typeof__(slot_[0]) *sample; uint8_t num_samples; } bank0 = {slot_, 2}, *banks[1] = {&bank0};
static struct { uint16_t bpm_tempo; bool fx_active[24]; uint8_t fx_param[24][2]; bool stay_in_sync; } sf_, *sf = &sf_;
static struct { bool playing; } sequencerhandler[3];
static struct { bool on; } retrig_x;
static struct { uint8_t state; } break_rhythm;
static uint8_t sel_bank_cur, sel_sample_cur, sel_bank_next, sel_sample_next;
static bool fil_current_change, fil_current_change_force;
static bool playback_stopped, only_play_kicks, only_play_snares, clock_in_do, fil_is_open = true;
static bool do_random_jump, jump_precedence, cv_plugged[3], slice_tunnel_returning, break_stretch_done;
static volatile bool phase_forward = true;
static int random_sequence_length, probability_of_random_jump, tunneling_is_on, probability_of_random_tunnel;
static int8_t cv_reset_override = -1;
static int32_t clock_in_bar_pulses = -1;
static int64_t bpm_timer_counter = -1, break_stretch_end = -1;
static uint8_t break_stretch_slices;
static volatile uint8_t slice_tunnel_state;
// (lib/globals.h: how a jump is made, 0.34.0)
enum { PHASE_AHEAD, PHASE_WHOLE, PHASE_ON_STEP, PHASE_KEEP, PHASE_STRAIGHT };
#define PHASE_NONE INT32_MIN
static volatile int32_t slice_switch_at = PHASE_NONE;
static bool slice_tunnel_timed;
static uint8_t slice_tunnel_bank, slice_tunnel_original, slice_tunnel_target;
static bool slice_tunnel_oneshot;
static int tunnels_in, tunnels_out;
static int16_t slice_tunnel_pick_oneshot(uint8_t b, uint8_t c) { (void)b, (void)c; return -1; }
static bool bank_transition_busy(void) { return false; }
static volatile int16_t slice_tunnel_switch_slice = -1, ecto_select_pending = -1, fork_set_pending = -1;
static int retrig_beat_num, planned_retrig_beat_num, debounce_quantize, key_jump_debounce;
static int32_t beat_current, beat_total, beat_current_last;
static volatile float retrig_vol = 1;
static float latency_factor = 5.6f;  // (as lib/globals.h)
static volatile uint8_t retrig_pitch = PITCH_VAL_MID;
static volatile bool groove_on;
static uint8_t groove_step_slice;
static bool grimoire_rune_effect[7][16];
static uint8_t grimoire_rune;
static uint8_t global_filter_index;
static int envelope_pitch_, *envelope_pitch = &envelope_pitch_;
static int32_t seek_ahead_ticks(void) { return (int32_t)(latency_factor / 2 * SAMPLES_PER_BUFFER * 192 * sf->bpm_tempo / (60 * 44100) + 0.5f); }
static bool metadata_ready(int b) { return b == 0; }
static unsigned metadata_generation(void) { return 1; }
static bool realtime_stretch_is_active(void) { return sf->fx_active[FX_TIMESTRETCH]; }
static uint32_t save_and_disable_interrupts(void) { return 0; }
static void restore_interrupts(uint32_t s) { (void)s; }
static void gpio_put(int a, bool b) { (void)a, (void)b; }
static bool phase_change;
static int32_t phase_new;
static bool audio_media_timer_allowed(void) { return true; }
static uint8_t phase_how;
static void phase_publish_at(uint16_t s, int32_t p, uint8_t how) {
  smp[sel_sample_cur].slice_current = (uint8_t)s;
  phase_new = p, phase_change = true, phase_how = how;
}
static bool do_update_phase_from_beat_current(void) {
  SampleInfo *si = &smp[sel_sample_cur];
  phase_publish_at((uint16_t)(beat_current % si->slice_num), si->slice_start[beat_current % si->slice_num], PHASE_ON_STEP);
  return true;
}
static int tape;
#define Envelope2_reset(...) (tape = 0)
#include "groove.h"

// the effects: which are on
static bool on[16];
static int toggles[16];
static uint8_t break_fx_len, break_mod_force = 255, break_fx_beat_activated[16];
static void break_fx_toggle(uint8_t e, bool o) {
  on[e] = o, toggles[e] += o;
  break_fx_beat_activated[e] = o ? break_fx_len : 0;
  if (e == 4) sf->fx_active[FX_TIMESTRETCH] = o, break_stretch_slices = o;
}
static void break_fx_modulate(uint8_t e) { (void)e; }
static void break_fx_clear_queued_effects(void) {}
static void break_sweep_request(int16_t a, uint16_t b, int8_t c, bool d) { (void)a, (void)b, (void)c, (void)d; }
static uint8_t break_tape_param(float s) { (void)s; return 0; }
static void update_fx(int e) { if (e == FX_TAPE_STOP) tape = sf->fx_active[e], toggles[15]++; }
#include "groove_fx.h"

// --- the loops ---------------------------------------------------------------
static int32_t starts[2][256], stops[2][256];
static int8_t types[2][256];
static uint16_t lanes[2][3][31], *lp[2][3];
static double tick_frames;  // frames per tick, at the loop's own tempo
static void make(int k, const char *kinds, int per, int bpm) {
  SampleInfo *si = &smp[k];
  memset(si, 0, sizeof *si);
  int n = (int)strlen(kinds);
  double f = 44100.0 * 15 / bpm;
  si->slice_num = (uint8_t)(n / per), si->splice_trigger = (uint16_t)(per * 48), si->bpm = (unsigned)bpm & 511;
  for (int i = 0; i < n / per; i++) {
    starts[k][i] = (int32_t)(i * per * f) * 2;
    stops[k][i] = (int32_t)((i + 1) * per * f) * 2;
    types[k][i] = kinds[i * per] == 'K' ? 1 : kinds[i * per] == 'S' ? 2 : 0;
  }
  si->size = (uint32_t)stops[k][n / per - 1];
  uint8_t c[3] = {0};
  for (int i = 0; i < n; i++) {
    int l = kinds[i] == 'K' ? 0 : kinds[i] == 'S' ? 1 : kinds[i] == 'o' ? 2 : 3;
    if (l < 3 && c[l] < 31) lanes[k][l][c[l]++] = (uint16_t)(i * f / 16 + 0.5);
  }
  for (int l = 0; l < 3; l++) lp[k][l] = lanes[k][l];
  si->slice_start = starts[k], si->slice_stop = stops[k], si->slice_type = types[k], si->transients = lp[k];
  si->transient_num_1 = c[0] & 31, si->transient_num_2 = c[1] & 31, si->transient_num_3 = c[2] & 31;
  if (k == 0) tick_frames = f / 48;
}

// --- the module ---------------------------------------------------------------
static double now_f, block_f, play;  // frames: time, the next block, position
static bool dead;                    // muted by a stop or a stretch
typedef struct { double t; int s; float v; } Hit;
static Hit hits[16384];
static int nhits;
static int depth = -1, service_every = 3;
static double drift = 1;  // the timer's ticks against the clock's

// The module reads the file this far ahead of the play position, always (28 ms,
// latency_factor in lib/globals.h): straight on, a hit only sounds that much
// earlier, but a jump skips it (BS-31). In frames of output.
#define AHEAD (latency_factor / 2 * SAMPLES_PER_BUFFER)
static void (*sound)(double from, double rate, int dir, bool jumped);  // (dev/fork-sim/jumps.c)
static void block(void) {
  bool jumped = phase_change;
  double rate = pitch_vals[retrig_pitch], size = smp[sel_sample_cur].size / 2, was = play;
  if (phase_change) play = phase_new / 2, phase_change = false;
  if (jumped && phase_how == PHASE_ON_STEP) {
    // a jump made on its step begins right at its hit, unless it goes straight on
    double d = fmod(was - play + 1.5 * size, size) - size / 2;
    if (fabs(d) > AHEAD / 2) play -= AHEAD * rate;
  }
  if (jumped && fil_current_change) {
    // another loop answers, or this one comes back: on its own place, and before a hit
    sel_sample_cur = sel_sample_next, fil_current_change = false;
    CHECK(slice_switch_at != PHASE_NONE, "another loop with no place to start");
    play = slice_switch_at / 2;
    if (sel_sample_cur) {
      double near = 1e9;
      for (int i = 0; i < smp[1].slice_num; i++) near = fmin(near, fabs(starts[1][i] / 2 - play - AHEAD - 441));
      CHECK(near <= 441 + 3 * tick_frames, "another loop starts %.0f frames off a slice", near);
      tunnels_in++;
    } else tunnels_out++;
  }
  if (jumped) slice_switch_at = PHASE_NONE;
  dead = tape || realtime_stretch_is_active();
  int dir = phase_forward ? 1 : -1;
  double end = play + dir * rate * 441;
  play += dir * rate * AHEAD;
  if (sound) sound(play, rate, dir, jumped);
  // which 1/16s with a kick or a snare are struck in this block: when they sound,
  // as much later as straight on they come early
  if (sel_sample_cur == 0 && dir > 0 && !dead)
    for (int s = 0; s < groove_map.len; s++) {
      if (!groove_strong((uint32_t)s)) continue;
      double at = groove_struck((uint32_t)s) * tick_frames;
      for (int w = -1; w <= 1; w++) {
        double a = at + w * size;
        if (a >= play - 0.5 && a < play + rate * 441 - 0.5 && nhits < 16384)
          hits[nhits++] = (Hit){block_f + AHEAD + (a - play) / rate, s, retrig_vol};
      }
    }
  play = end;
  if (play >= size) play -= size;
  block_f += 441;
}
static void run_audio(void) { while (block_f <= now_f) block(); }

static int64_t tick_n;
static bool restart_;
static void timer_tick(void) {
  // main.c, timer_step: what matters here
  SampleInfo *si = &smp[0];
  bool step = false, restarted = restart_;
  if (restart_) {
    restart_ = false;
    bpm_timer_counter = -1, beat_total = -1, beat_current = -1;
    if (clock_in_do) clock_in_bar_pulses = -1;
  }
  bpm_timer_counter++;
  static double pulse_acc;
  if (restarted) pulse_acc = 96 - drift;
  if (clock_in_do) {
    pulse_acc += drift;
    if (pulse_acc >= 96) {
      pulse_acc -= 96;
      clock_in_bar_pulses++;
      int64_t b = break_bar_step((int64_t)clock_in_bar_pulses * 96, si->splice_trigger);
      static int64_t was = -1;
      if (b != was || restarted) was = b, step = true, beat_current = (int32_t)(b % smp[0].slice_num);
    }
  } else if (bpm_timer_counter % si->splice_trigger == 0) {
    step = true;
    if (retrig_beat_num == 0) beat_current = (beat_current + 1) % si->slice_num;
  }
  if (step) beat_total++;
  if (step && retrig_beat_num == 0 && !realtime_stretch_is_active() && !slice_tunnel_timed) {
    bool stepped = Groove_step(si, restarted) || do_update_phase_from_beat_current();
    if (stepped) {
      if (clock_in_do) break_bar_note((int64_t)clock_in_bar_pulses * 96, si->splice_trigger, true);
      else break_bar_note(bpm_timer_counter, si->splice_trigger, false);
    }
  }
  Groove_tick();
  slice_tunnel_switch_slice = -1;
}
static void main_loop(void) {
  if (break_stretch_done) break_stretch_done = false, break_fx_toggle(4, false);
  groove_service(depth);
}
// What each bar that was played should have struck: written down as it ends, from
// the phrase it was planned from.
typedef struct {
  int32_t bar;
  uint16_t src[GROOVE_BAR_MAX];
  uint8_t hit[GROOVE_BAR_MAX], lvl[GROOVE_BAR_MAX];
  uint8_t half;  // another loop answers from there on
} Want;
static Want wants[8192];
static int32_t noted = -1;
static void note_down(void) {
  int32_t t;
  if (!groove_on || !groove_now(&t) || (!groove_same_sample() && !groove_away())) return;
  int32_t bar = break_bar_ticks(), b = t / bar;
  Want *w = &wants[b & 8191];
  if (t % bar < bar - 30 || noted == b || !groove_plan(b)) return;
  int32_t cut = clock_in_do ? break_bar_cut(smp[0].splice_trigger) : 0;
  GrooveKnobs k = {amen_turing_level, (int16_t)depth, 0};
  for (int i = 0; i < 16; i++) if (grimoire_rune_effect[grimoire_rune][i]) k.slots |= (uint16_t)(1u << i);
  if (!GrooveForm_phrase((break_bar_base + b) >> 2)) return;
  // (a bar whose last slice is cut short: each starts where a slice does)
  groove_bar_source(b, cut ? b * (cut * smp[0].splice_trigger - bar) : groove.shift, &k, true);
  groove_finish();
  noted = w->bar = b, w->half = 255;
  memcpy(w->src, groove_out.src, sizeof w->src);
  memcpy(w->hit, groove_out.hit, sizeof w->hit);
  memcpy(w->lvl, groove_out.lvl, sizeof w->lvl);
  for (int i = 0; i < GROOVE_FX; i++) if (groove_plan(b)->fx[i].slot == 8) w->half = groove_map.half;
}

static void run(int ticks) {
  for (int i = 0; i < ticks; i++) {
    timer_tick();
    note_down();
    if (tick_n % service_every == 0) main_loop();
    tick_n++;
    now_f += tick_frames;
    run_audio();
  }
}
static void reset(bool clocked) {
  memset(&groove, 0, sizeof groove);
  groove.bank = 255, groove.stretch_to = groove.stop_to = groove.visit_to = -1, groove.tone = groove.hold = 255, groove.keep = groove.pulse = -1;
  noted = -1;
  for (int i = 0; i < 8192; i++) wants[i].bar = -1;
  for (int i = 0; i < 3; i++) groove_plans[i].bar = -1;
  groove_on = false, clock_in_do = clocked, clock_in_bar_pulses = -1, bpm_timer_counter = -1, restart_ = true;
  now_f = block_f = play = 0, nhits = 0, tick_n = 0, retrig_vol = 1, retrig_pitch = PITCH_VAL_MID, phase_forward = true;
  phase_change = false, sel_sample_cur = 0, tape = 0, memset(on, 0, sizeof on), sf->fx_active[FX_TIMESTRETCH] = false;
  slice_tunnel_state = SLICE_TUNNEL_IDLE, slice_tunnel_timed = false, slice_switch_at = PHASE_NONE;
  sel_sample_next = 0, fil_current_change = false, break_bar_base = 0, beat_current = 0, retrig_beat_num = 0;
}

// The kicks and snares asked for from tick t0 to t1 (bar lines), against those
// heard: each within 11 ms of its time, once, at its own level. Returns how many.
static int verify(const char *what, int32_t t0, int32_t t1, double f0, int32_t tick0, bool tunnels) {
  int32_t bar = break_bar_ticks();
  int n = 0;
  for (int32_t b = t0 / bar; b < t1 / bar; b++) {
    const Want *w = &wants[b & 8191];
    CHECK(w->bar == b, "%s: bar %d was not planned", what, b);
    int prev = -1;
    for (int p = 0; p < groove_map.bar; p++) {
      if (tunnels && p >= w->half) break;
      int s = w->src[p];
      float v = (w->lvl[p] & 63) / 32.0f;
      if (!groove_main(w->hit[p])) { prev = s; continue; }
      double t = f0 + (b * bar + p * 48 + groove_offset((uint32_t)s) - tick0) * tick_frames / drift;
      int found = 0;
      double off = 0;
      for (int i = 0; i < nhits; i++) {
        if (hits[i].s != s || fabsf(hits[i].v - v) > 0.02f || fabs(hits[i].t - t) > (drift == 1 ? 700 : 900)) continue;
        found++, off = hits[i].t - t;
      }
      n++;
      if (getenv("DBG") && found != 1) {
        for (int i = 0; i < nhits; i++) if (fabs(hits[i].t - t) < 9000) printf("  hit %d at %.0f level %.2f\n", hits[i].s, hits[i].t - t, hits[i].v);
        for (int q = 0; q < 8; q++) printf("  %d:%d/%d/%d", q, w->src[q], w->hit[q], w->lvl[q]);
        printf("\n");
      }
      CHECK(found == 1, "%s: bar %d 1/16 %d (loop 1/16 %d, before %d): struck %d times (%.0f)", what, b, p, s, prev, found, off);
      prev = s;
    }
  }
  return n;
}

static const char *HALF = "K..S..K.S.....K.K.....o.S..KooKoK..K..o.S..K..K.K....o..S...S.SS"
                          "K..S..K.S.....K.K.....o.S..KooKoK..K..o.S..K..K.K....o..S...S.SS";
static const char *AMEN = "KoKoSooSoSKoSooSKoKoSooSoSKoSooSKoKoSooSoSKoooSooSKoSooSoSKoooSo";

// `test N`: loop N alone (run.py runs the four side by side)
int main(int argc, char **argv) {
  int only = argc > 1 ? atoi(argv[1]) : -1;
  for (int i = 0; i < 73; i++) pitch_vals[i] = powf(2, (i - 48) / 24.0f);
  int total = 0, bars = 0;
  // the edge at 150 BPM has a little slack, so a clock that wavers does not flutter
  GroovePlan_tempo(150);
  CHECK(!groove_fast && GroovePlan_tempo(151) && !GroovePlan_tempo(150) && !GroovePlan_tempo(149) && GroovePlan_tempo(148) && !groove_fast, "the edge at 150 BPM");
  static const struct { const char *kinds; int per; } loops[] = {{0, 8}, {0, 2}, {0, 1}, {0, 4}};
  static const int sigs[][3] = {{4, 4, -1}, {7, 8, -1}, {5, 4, -1}, {6, 8, -1}, {3, 4, -1}, {7, 8, 1}, {4, 4, 3}, {11, 8, -1}};
  for (int i = 0; i < 16; i++) for (int r = 0; r < 7; r++) grimoire_rune_effect[r][i] = r == 0 ? i != 8 : r == 1 ? i == 8 : r == 2 ? i == 4 || i == 15 : i % 6 == r - 3 && i != 8;
  for (int l = 0; l < 4; l++)
    if (only < 0 || l == only)
    for (int bpm = 90; bpm <= 200; bpm += 55)
      for (int clocked = 0; clocked < 2; clocked++)
        for (int g = 0; g < 8; g++) {
          make(0, l & 1 ? AMEN : HALF, loops[l].per, bpm);
          make(1, l & 1 ? AMEN : HALF, loops[l].per, bpm);
          sf->bpm_tempo = (uint16_t)bpm;
          break_bar_set((uint8_t)sigs[g][0], (uint8_t)sigs[g][1], (int16_t)sigs[g][2]);
          for (int v = 0; v < 4; v++) {
            reset(clocked);
            rng = (uint32_t)(l * 1000 + g * 100 + v + bpm);
            grimoire_rune = (uint8_t)(v == 3 ? random_integer_in_range(2, 6) : 0);
            amen_turing_level = (uint8_t)(v == 0 ? 0 : v == 1 ? 16 : v == 2 ? 23 : 32);
            depth = v == 0 ? 256 : v == 1 ? 60 : v == 2 ? -1 : 256;
            char what[120];
            snprintf(what, sizeof what, "loop %d, %d BPM, %s, %d/%d %d, AMEN %d, BREAK %d", l, bpm, clocked ? "clock" : "own tempo",
                     sigs[g][0], sigs[g][1], sigs[g][2], amen_turing_level, depth);
            int bar = break_bar_ticks(), n = 9;
            run(n * bar);
            CHECK(groove_on, "%s: not by the phrase", what);
            total += verify(what, bar, (n - 1) * bar, 0, 0, false);
            bars += n - 2;
          }
        }
  // --- what gets in the way ---
  static const int ways[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
  for (unsigned k = 0; k < sizeof ways / sizeof *ways; k++)
    for (int l = 0; l < 4; l++)
      if (only < 0 || l == only)
      for (int clocked = 0; clocked < 2; clocked++)
        for (int v = 0; v < 12; v++) {
          int way = ways[k], g = v % 3 == 2 ? 1 : 0;
          make(0, l & 1 ? AMEN : HALF, loops[l].per, 140);
          make(1, l & 1 ? AMEN : HALF, loops[l].per, 140);
          sf->bpm_tempo = 140;
          break_bar_set((uint8_t)sigs[g][0], (uint8_t)sigs[g][1], -1);
          reset(clocked);
          rng = (uint32_t)(way * 7919 + l * 100 + v);
          grimoire_rune = 0, amen_turing_level = 16, depth = 256, drift = 1, service_every = 3, amen_turing_turn = 0;
          char what[120];
          snprintf(what, sizeof what, "way %d, loop %d, %s, round %d", way, l, clocked ? "clock" : "own tempo", v);
          int bar = break_bar_ticks();
          if (way == 0) {  // a clock a little off the tempo the timer runs at
            if (!clocked) continue;
            drift = v & 1 ? 1.01 : 0.99;
            run((int)(9 * bar / drift));
            total += verify(what, bar, 8 * bar, 0, 0, false);
          } else if (way == 1) {  // Start again, anywhere
            run(2 * bar + random_integer_in_range(0, bar));
            restart_ = true, nhits = 0;
            double f = now_f + tick_frames;
            run(6 * bar);
            // (the first bar begins with the loop's own start, and is joined after it)
            total += verify(what, bar, 5 * bar, f, 0, false);
          } else if (way == 2) {  // a stutter, anywhere
            run(2 * bar + random_integer_in_range(0, bar - 1));
            retrig_beat_num = 4;
            run(random_integer_in_range(20, 200));
            retrig_beat_num = 0, retrig_vol = 1, retrig_pitch = PITCH_VAL_MID;
            CHECK(phase_forward, "%s: left backwards", what);
            // back on the bars; the loop itself is behind when the module
            // keeps its own tempo (no clock), as with any stutter
            run(8 * bar);
            total += verify(what, 5 * bar, 9 * bar, 0, 0, false);
          } else if (way == 3) {  // another loop answers
            grimoire_rune = 1;
            run(33 * bar + 2);  // (and the step that ends one in the last bar)
            CHECK(v % 3 == 2 || l == 9 || sel_sample_cur == 0, "%s: left in the tunnel", what);
            if (groove_map.native) total += verify(what, bar, 32 * bar, 0, 0, true);
          } else if (way == 4) {  // knobs turned at random
            for (int i = 0; i < 60; i++) {
              if (random_integer_in_range(0, 1)) amen_turing_level = (uint8_t)random_integer_in_range(0, 32);
              else depth = random_integer_in_range(0, 3) ? random_integer_in_range(0, 256) : -1;
              if (random_integer_in_range(0, 9) == 0) grimoire_rune = (uint8_t)random_integer_in_range(0, 6);
              if (random_integer_in_range(0, 9) == 0) AmenTuring_reroll();
              run(random_integer_in_range(1, 150));
            }
            amen_turing_level = 23, grimoire_rune = 0;
            int32_t t;
            run(2 * bar);
            groove_now(&t);
            int32_t b = t / bar + 1;
            run(5 * bar);
            total += verify(what, b * bar, (b + 4) * bar, 0, 0, false);
          } else if (way == 5) {  // both off
            run(2 * bar + random_integer_in_range(0, bar));
            amen_turing_level = 0, depth = -1;
            run(service_every + 2);
            CHECK(!groove_on && phase_forward && !groove.note && retrig_vol == 1 && retrig_pitch == PITCH_VAL_MID && !tape &&
                  !realtime_stretch_is_active(), "%s: something stays on", what);
            for (int i = 0; i < 16; i++) CHECK(!on[i], "%s: effect %d stays on", what, i);
          } else if (way == 6) {  // another sample for a while
            run(2 * bar + random_integer_in_range(0, bar));
            sel_sample_cur = sel_sample_next = 1;
            run(random_integer_in_range(1, 3 * bar));
            CHECK(sel_sample_cur == 0 || groove.sample == 1 || !groove_same_sample(), "%s", what);
            sel_sample_cur = sel_sample_next = 0;
            run(2 * bar);
            int32_t t;
            groove_now(&t);
            int32_t b = t / bar + 1;
            run(5 * bar);
            total += verify(what, b * bar, (b + 4) * bar, 0, 0, false);
          } else if (way == 7) {  // the bars are counted again (CC 102)
            if (!clocked || g) continue;
            run(2 * bar + 96 * random_integer_in_range(1, 7) + 10);
            clock_in_bar_pulses = -1;
            run(200);
            nhits = 0;
            run(7 * bar);
            int32_t t;
            groove_now(&t);
            total += verify(what, 2 * bar, 6 * bar, now_f, t, false);
          } else if (way == 8) {  // a sample asked for over MIDI: on the bar line, and whole
            if (!clocked && 3 * bar % smp[0].splice_trigger) continue;
            int in = tunnels_in, out = tunnels_out;
            amen_turing_level = 16, grimoire_rune = 2;  // (BREAK makes no visits of its own)
            run(3 * bar - 60);
            ecto_select_pending = 1;
            run(10);
            CHECK(sel_sample_cur == 0, "%s: changed early", what);
            run(50);
            CHECK(sel_sample_cur == 1 && tunnels_in == in + 1 && ecto_select_pending < 0, "%s: not changed", what);
            run(bar - 40);
            ecto_select_pending = 1;  // (it is on already)
            run(50);
            CHECK(ecto_select_pending < 0 && !fil_current_change, "%s: asked for twice", what);
            run(bar);
            ecto_select_pending = 0;
            run(bar);
            CHECK(sel_sample_cur == 0 && tunnels_out == out + 1, "%s: not back", what);
            run(5 * bar);
            total += verify(what, 8 * bar, 10 * bar, 0, 0, false);
          } else if (way == 9) {  // a slow main loop, and one long wait
            service_every = 60;
            run(2 * bar);
            service_every = 100000;
            run(2 * bar);
            service_every = 60;
            run(6 * bar);
            total += verify(what, 6 * bar, 9 * bar, 0, 0, false);
          } else if (way == 10) {  // loops it leaves to the old AMEN and BREAK
            int c = v % 6;
            if (c == 0) smp[0].splice_variable = 1;
            if (c == 1) smp[0].transient_num_1 = 0;
            if (c == 2) smp[0].transient_num_2 = 0;
            if (c == 3) smp[0].transients = NULL;
            if (c == 4) smp[0].splice_trigger = 50;
            if (c == 5) break_bar_set(5, 6, -1);
            run(2 * bar);
            CHECK(!groove_on, "%s: takes a loop it cannot play", what);
          } else if (way == 12) {  // the tempo crosses 150 BPM: planned anew from the next bar
            run(3 * bar + random_integer_in_range(service_every + 1, bar - 100));
            int32_t t;
            groove_now(&t);
            GroovePlan *pl = groove_plan(t / bar), was;
            CHECK(pl != NULL && !groove_fast, "%s: no plan", what);
            was = *pl;
            sf->bpm_tempo = 160;
            run(2 * service_every);
            pl = groove_plan(t / bar);
            CHECK(groove_fast, "%s: still slow", what);
            CHECK(pl != NULL && pl->n == was.n && !memcmp(pl->to, was.to, sizeof was.to), "%s: the bar playing changed", what);
            run(6 * bar);
            total += verify(what, (t / bar + 2) * bar, (t / bar + 5) * bar, 0, 0, false);
          } else if (way == 13) {  // no drift: 600 bars (17 minutes in 4/4) on a clock off the timer's tempo
            if (!clocked) continue;
            drift = v & 1 ? 1.01 : 0.99;
            amen_turing_level = 32, depth = v & 2 ? 256 : -1;
            int n = v < 4 ? 600 : 126;  // (the last bars inside one chapter)
            run((int)((n - 6) * (double)bar / drift));
            nhits = 0;
            run((int)(6 * bar / drift));
            total += verify(what, (n - 5) * bar, (n - 1) * bar, 0, 0, false);
          } else {  // the attenuverter: left, the chapter repeats; right, it never does
            if (clocked && v > 3) continue;
            amen_turing_turn = v & 1 ? 511 : -512, amen_turing_level = 32;
            int n = 64, same = 0, all = 0;
            run((6 * n + 1) * bar);
            for (int b = n; b < 5 * n; b++, all++) {
              CHECK(wants[b].bar == b && wants[b + n].bar == b + n, "%s: bar %d was not planned", what, b);
              same += !memcmp(wants[b].src, wants[b + n].src, 2u * groove_map.bar);
            }
            CHECK(v & 1 ? same * 4 < all : same * 10 >= all * 9, "%s: %d of %d bars the same a chapter later", what, same, all);
            CHECK(v & 1 ? groove_form.now.n > 40 : groove_form.now.n == 0, "%s: chapter %d", what, groove_form.now.n);
            amen_turing_turn = 0;
          }
          CHECK(way == 10 || way == 5 || groove_on, "%s: not by the phrase", what);
        }
  printf("%d kicks and snares in %d bars: all struck once, on time and whole\n", total, bars);
  return 0;
}
