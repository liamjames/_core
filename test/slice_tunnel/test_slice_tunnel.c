// Host test of the slice tunnel's one-shot path (0.26.0): slice_tunnel_step
// and slice_tunnel_land from main.c, driven the way the timer drives them.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// what the extracted code uses from the firmware
#define FILEZERO 0
#define SLICE_TUNNEL_IDLE 0
#define SLICE_TUNNEL_ARMED 1
#define SLICE_TUNNEL_PLAYING 2
typedef struct {
  uint16_t slice_num, splice_trigger;
  uint8_t one_shot;
  int8_t slice_type[16];
} SampleInfo;
typedef struct {SampleInfo *snd[1];} Sample;
typedef struct {Sample sample[16];uint8_t num_samples;} SampleList;
static SampleInfo infos[16];
static SampleList bank0;
static SampleList *banks[16] = {&bank0};
static volatile uint8_t sel_bank_cur, sel_sample_cur, sel_bank_next, sel_sample_next;
static volatile bool fil_current_change, fil_current_change_force, do_random_jump;
static int32_t beat_current;
static bool phase_forward = true;
static uint8_t random_sequence_length, amen_turing_level;
static volatile uint8_t slice_tunnel_state;
static uint8_t slice_tunnel_bank, slice_tunnel_original, slice_tunnel_target;
static int16_t slice_tunnel_saved_beat, slice_tunnel_resume_beat = -1;
static uint16_t slice_tunnel_original_slices;
static volatile int16_t slice_tunnel_switch_slice = -1, slice_tunnel_return_beat = -1;
static bool slice_tunnel_oneshot, slice_tunnel_hold, slice_tunnel_returning;
static uint8_t slice_tunnel_left, slice_tunnel_answer;
static bool slice_tunnel_timed;  // lib/groove.h has this one (0.34.0)
static bool groove_on;  // AMEN and BREAK by the phrase (0.31.0)
static uint32_t rng_state = 1;
static int32_t random_integer_in_range(int32_t lo, int32_t hi) {
  rng_state = rng_state * 1103515245u + 12345u;
  return lo + (int32_t)((rng_state >> 8) % (uint32_t)(hi - lo + 1));
}
static bool bank_transition_busy(void) {return false;}
static bool metadata_ready(uint8_t b) {(void)b;return true;}
static int32_t ecto_loop_steps(SampleInfo *s) {return s->slice_num;}
static uint16_t amen_perm[16];
static uint16_t AmenTuring_slice(int32_t step, uint16_t n, const int8_t *t) {
  (void)t;return amen_perm[step % n] % n;
}
static uint8_t repeat_slices = 1, clip_to = 0;
static uint8_t break_repeat_slices(void) {return repeat_slices;}
static uint8_t break_bar_clip(uint8_t n, int32_t first) {
  (void)first;return clip_to && clip_to < n ? clip_to : n;
}
#include "slice_tunnel_step.h"

// ---- a minimal timer and audio core ----
#define N 16
static int playing_shot;     // the one-shot is the playing sample
static int heard[64];        // per step: loop slice, or -1 for the one-shot
static void audio_switch(void) {
  // the audio core's in-block switch (lib/audio_callback.h)
  if (!fil_current_change) return;
  fil_current_change = false;
  if (sel_sample_next == sel_sample_cur) return;
  int32_t s = slice_tunnel_switch_slice;
  SampleInfo *nw = banks[0]->sample[sel_sample_next].snd[0];
  uint16_t n_old = banks[0]->sample[sel_sample_cur].snd[0]->slice_num;
  if (slice_tunnel_return_beat >= 0) beat_current = slice_tunnel_return_beat;
  else beat_current = beat_current * nw->slice_num / n_old;
  sel_sample_cur = sel_sample_next;
  playing_shot = nw->one_shot;
  if (playing_shot) assert(s == 0);  // from its start
  else heard[0] = s;                 // the landing slice, checked below
  slice_tunnel_switch_slice = slice_tunnel_return_beat = -1;
}
static int shot_steps, first_shot;
static void run(bool clocked, bool forward, int arm_at, int steps) {
  shot_steps = 0;first_shot = -1;
  int d = forward ? 1 : -1;
  phase_forward = forward;
  beat_current = clocked ? 0 : ((-d) % N + N) % N;
  sel_sample_cur = sel_sample_next = 0;
  slice_tunnel_state = SLICE_TUNNEL_IDLE;
  playing_shot = 0;
  for (int k = 0; k < steps; ++k) {
    if (k == arm_at) slice_tunnel_state = SLICE_TUNNEL_ARMED;
    bool publish = true;
    if (clocked) {
      // the pulse count gives the loop's slice (the loop's grid: sample_info)
      beat_current = ((k * d) % N + N) % N;
      slice_tunnel_step(false);
      slice_tunnel_resume_beat = -1;
    } else {
      slice_tunnel_step(false);
      beat_current = ((beat_current + d) % N + N) % N;
      if (slice_tunnel_resume_beat >= 0) {
        beat_current = slice_tunnel_resume_beat;
        slice_tunnel_resume_beat = -1;
      }
    }
    if (slice_tunnel_hold) {publish = false;slice_tunnel_hold = false;}
    slice_tunnel_land();
    int dry = ((k * d) % N + N) % N;
    int want = amen_turing_level ? amen_perm[dry] : dry;
    heard[0] = -2;
    if (publish) {
      audio_switch();
      if (heard[0] == -2) heard[0] = playing_shot ? -1 : (amen_turing_level ? amen_perm[beat_current] : beat_current);
    } else {
      assert(playing_shot);  // inside the window, nothing published
      heard[0] = -1;
    }
    if (playing_shot) {
      assert(heard[0] == -1);
      if (first_shot < 0) first_shot = k;
      shot_steps++;
    } else {
      assert(heard[0] == want);
    }
  }
}

int main(void) {
  // bank 0: a loop of 16 slices, another loop, two one-shots (1 slice)
  for (int i = 0; i < 4; ++i) {
    infos[i] = (SampleInfo){.slice_num = i < 2 ? N : 1, .splice_trigger = 48, .one_shot = i >= 2};
    bank0.sample[i].snd[0] = &infos[i];
  }
  bank0.num_samples = 4;
  for (int i = 0; i < N; ++i) amen_perm[i] = (uint16_t)((i * 7 + 3) % N);
  int cases = 0;
  for (int clocked = 0; clocked < 2; ++clocked)
    for (int forward = 0; forward < 2; ++forward)
      for (int amen = 0; amen < 2; ++amen)
        for (int w = 1; w <= 2; ++w)
          for (int arm = 1; arm < 30; ++arm) {
            amen_turing_level = (uint8_t)amen;
            repeat_slices = (uint8_t)(w == 2 ? 2 : 1);
            run(clocked, forward, arm, 40);
            assert(first_shot == arm && shot_steps == w);  // on the next slice, w slices long
            assert(slice_tunnel_state == SLICE_TUNNEL_IDLE && !slice_tunnel_oneshot);
            cases++;
          }
  // the window: 3 from break_repeat_slices plays 2; a barline clips it to 1
  repeat_slices = 3;
  fil_current_change = false;slice_tunnel_state = SLICE_TUNNEL_ARMED;sel_sample_cur = sel_sample_next = 0;
  slice_tunnel_step(false);assert(slice_tunnel_window == 2 && slice_tunnel_oneshot);
  assert(sel_sample_next == 2 || sel_sample_next == 3);
  slice_tunnel_state = SLICE_TUNNEL_IDLE;slice_tunnel_oneshot = false;
  clip_to = 1;fil_current_change = false;slice_tunnel_state = SLICE_TUNNEL_ARMED;sel_sample_next = 0;
  slice_tunnel_step(false);assert(slice_tunnel_window == 1);
  clip_to = 0;slice_tunnel_state = SLICE_TUNNEL_IDLE;slice_tunnel_oneshot = false;
  // a sample change inside the window wins: the tunnel lets go
  repeat_slices = 2;sel_sample_cur = sel_sample_next = 0;
  fil_current_change = false;slice_tunnel_state = SLICE_TUNNEL_ARMED;slice_tunnel_step(false);
  sel_sample_next = 1;
  assert(!slice_tunnel_step(false) && slice_tunnel_state == SLICE_TUNNEL_IDLE && sel_sample_next == 1);
  assert(!slice_tunnel_oneshot && !slice_tunnel_hold && !slice_tunnel_returning);
  // the one-shot playing itself is never picked: with one one-shot only and
  // it playing, the ordinary tunnel runs (another loop, a random slice)
  infos[3].one_shot = 0;infos[3].slice_num = N;
  sel_sample_cur = sel_sample_next = 2;do_random_jump = false;
  fil_current_change = false;slice_tunnel_state = SLICE_TUNNEL_ARMED;slice_tunnel_step(false);
  assert(!slice_tunnel_oneshot && do_random_jump && sel_sample_next != 2);
  // no one-shots in the bank: the ordinary tunnel, unchanged
  infos[2].one_shot = 0;infos[2].slice_num = N;
  sel_sample_cur = sel_sample_next = 0;do_random_jump = false;
  fil_current_change = false;slice_tunnel_state = SLICE_TUNNEL_ARMED;slice_tunnel_step(false);
  assert(!slice_tunnel_oneshot && do_random_jump && slice_tunnel_switch_slice == -1);
  // the answer (0.31.0): another loop for a few slices, in the same place, and
  // back on the slice the loop would be on
  int answers = 0;
  for (int forward = 0; forward < 2; ++forward)
    for (int w = 1; w <= 8; ++w)
      for (int arm = 1; arm < 20; ++arm) {
        int d = forward ? 1 : -1, away = 0;
        phase_forward = forward, groove_on = true, amen_turing_level = 1, do_random_jump = false;
        sel_sample_cur = sel_sample_next = 0, fil_current_change = false, slice_tunnel_state = SLICE_TUNNEL_IDLE;
        beat_current = ((-d) % N + N) % N;
        for (int k = 0; k < 40; ++k) {
          if (k == arm) slice_tunnel_state = SLICE_TUNNEL_ARMED, slice_tunnel_answer = (uint8_t)w;
          slice_tunnel_step(false);
          beat_current = ((beat_current + d) % N + N) % N;
          if (slice_tunnel_resume_beat >= 0) beat_current = slice_tunnel_resume_beat;
          int dry = ((k * d) % N + N) % N;
          assert(beat_current == dry && !do_random_jump && slice_tunnel_answer == 0);
          if (fil_current_change) {
            assert(slice_tunnel_switch_slice == (sel_sample_next ? -1 : dry));  // AMEN's old map stays out
            fil_current_change = false, sel_sample_cur = sel_sample_next;
          }
          assert((sel_sample_cur != 0) == (k >= arm && k < arm + w));
          away += sel_sample_cur != 0;
        }
        assert(away == w);
        answers++;
      }
  // one that cannot start leaves nothing behind for the next tunnel
  slice_tunnel_state = SLICE_TUNNEL_ARMED, slice_tunnel_answer = 4;
  assert(!slice_tunnel_step(true) && slice_tunnel_answer == 0);
  printf("slice tunnel answers: %d passed\n", answers);
  printf("slice tunnel one-shots: %d timer runs (clocks, directions, Amen, windows) and edge cases passed\n", cases);
  return 0;
}
