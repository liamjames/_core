// Copyright 2023-2025 Zack Scholl, GPLv3.0

#include "lib/includes.h"

// static uint8_t dub_step_numerator[] = {1, 1, 1, 1, 1, 1, 1, 1};
// static uint8_t dub_step_denominator[] = {2, 3, 4, 8, 8, 12, 12, 16};
// static uint8_t dub_step_steps[] = {8, 12, 16, 32, 16, 16};
bool repeating_timer_callback_playback_stopped = false;
uint64_t repeating_timer_callback_playback_counter = 0;
int32_t phase_sample_old = 0;
// timer

#ifdef INCLUDE_ECTOCORE
void startup_playback_apply(void) {
  if (!global_startup_wait) return;
  do_restart_playback = false;
  do_stop_playback = false;
  playback_stopped = true;
  playback_restarted = false;
  button_mute = true;
  trigger_button_mute = false;
  // Boot is already stopped, rather than a user Stop transition. In particular,
  // do not save the bank/sample to flash on the first timer tick.
  repeating_timer_callback_playback_stopped = true;
  gpio_put(GPIO_CLOCK_OUT, 0);
  gpio_put(GPIO_TRIG_OUT, 0);
  clock_output_trig_time = 0;
  ecto_trig_out_last = 0;
}

// Start a trigger pulse (the main loop ends it after TRIG_OUT_PULSE_MS).
// Timer only. A hit while the last pulse is still high drops the output for
// one tick, so it is a new edge and not just a longer pulse (0.28.0).
static void ecto_emit_trigger(void) {
  if (slice_mute_on) return;  // quiet with the slices (0.28.0)
  bool high = ecto_trig_out_last > 0;
  ecto_trig_out_last = to_ms_since_boot(get_absolute_time());
  gpio_put(GPIO_TRIG_OUT, high ? 0 : 1);
  ecto_trig_rearm = high;
}

// Every timer tick: hits the audio core has rendered become pulses
// (lib/trig_out.h).
static __attribute__((noinline)) void ecto_trig_step(void) {
  static uint32_t seen = 0;
  if (ecto_trig_rearm) {
    ecto_trig_rearm = false;
    if (ecto_trig_out_last > 0) gpio_put(GPIO_TRIG_OUT, 1);
  }
  uint32_t hits = trig_out.hits;
  if (hits != seen) {
    seen = hits;
    ecto_emit_trigger();
  }
}

// Main loop: end the pulse. The timer may start one meanwhile, so the check
// and the release are one step.
static void ecto_trig_release(void) {
  uint32_t irq = save_and_disable_interrupts();
  if (ecto_trig_out_last > 0 &&
      to_ms_since_boot(get_absolute_time()) - ecto_trig_out_last >
          TRIG_OUT_PULSE_MS) {
    gpio_put(GPIO_TRIG_OUT, 0);
    ecto_trig_out_last = 0;
    ecto_trig_rearm = false;
  }
  restore_interrupts(irq);
}
#endif

#ifdef INCLUDE_ECTOCORE
// Slice tunnel (the reverb FX slot on this fork). Runs on each slice
// boundary. ARMED: jump to a random slice of a random other sample in the
// current bank. PLAYING: one slice later, go back to the original sample at
// the slice it would have reached. Returns true while it owns the selection.
//
// One-shots (0.26.0, owner decision of 21 December 2026): when the bank
// holds samples marked one-shot in the sample manager, the tunnel plays the
// start of one of them instead, for one slice of the loop or two (as often
// as the beat repeat plays two, and not over a barline most of the time).
// The timer keeps the loop's grid meanwhile (sample_info is the loop's),
// nothing jumps inside the one-shot, and the loop comes back on the slice
// it would be playing. A one-shot shorter than the window ends in silence.
// Model: dev/fork-sim/tunnel.py.
static uint8_t slice_tunnel_window = 1;

// one other sample of `bank` marked one-shot, at random; -1 if none
int16_t slice_tunnel_pick_oneshot(uint8_t bank, uint8_t cur) {
  uint8_t n = banks[bank]->num_samples;
  uint8_t found[16];
  uint8_t count = 0;
  for (uint8_t i = 0; i < n && i < 16; i++) {
    SampleInfo *s = banks[bank]->sample[i].snd[FILEZERO];
    if (i != cur && s != NULL && s->one_shot) found[count++] = i;
  }
  if (count == 0) return -1;
  return found[random_integer_in_range(0, count - 1)];
}

static __attribute__((noinline)) bool slice_tunnel_step(bool stretching) {
  slice_tunnel_resume_beat = -1;
  slice_tunnel_switch_slice = -1;
  slice_tunnel_hold = false;
  if (slice_tunnel_timed) {
    // between the steps, by lib/groove.h (0.34.0): this step changes nothing
    slice_tunnel_hold = true;
    return true;
  }
  if (slice_tunnel_state == SLICE_TUNNEL_ARMED) {
    const uint8_t answer = slice_tunnel_answer;
    slice_tunnel_answer = 0;
    uint8_t bank = sel_bank_cur;
    if (stretching || fil_current_change || fil_current_change_force ||
        sel_bank_next != bank || bank_transition_busy() ||
        !metadata_ready(bank) || banks[bank]->num_samples == 0) {
      // a selection change is already in flight: skip this one
      slice_tunnel_state = SLICE_TUNNEL_IDLE;
      return false;
    }
    uint8_t n = banks[bank]->num_samples;
    uint8_t cur = sel_sample_cur % n;
    uint16_t slices = banks[bank]->sample[cur].snd[FILEZERO]->slice_num;
    slice_tunnel_bank = bank;
    slice_tunnel_original = cur;
    slice_tunnel_saved_beat = beat_current;
    slice_tunnel_original_slices = slices > 0 ? slices : 1;
    int16_t shot = slice_tunnel_pick_oneshot(bank, cur);
    if (shot >= 0) {
      // the one-shot from its start, for one or two of the loop's slices
      slice_tunnel_target = (uint8_t)shot;
      slice_tunnel_oneshot = true;
      slice_tunnel_window = break_bar_clip(break_repeat_slices() > 1 ? 2 : 1, 1);
      slice_tunnel_left = slice_tunnel_window;
      slice_tunnel_switch_slice = 0;
      slice_tunnel_return_beat = -1;
      sel_sample_next = (uint8_t)shot;
      fil_current_change = true;
      slice_tunnel_state = SLICE_TUNNEL_PLAYING;
      return true;
    }
    slice_tunnel_oneshot = false;
    uint8_t target = cur;
    if (n > 1) {
      target = random_integer_in_range(0, n - 2);
      if (target >= cur) target++;
    }
    slice_tunnel_target = target;
    if (target != cur) {
      sel_sample_next = target;
      fil_current_change = true;
    }
    slice_tunnel_window = 1;
    if (answer > 0) {
      // the other loop answers for a few slices, in the same place (0.31.0,
      // lib/groove.h): kick for kick when both loops are cut alike
      slice_tunnel_window = answer;
    } else {
      do_random_jump = true;  // land on a random slice
    }
    slice_tunnel_left = slice_tunnel_window;
    slice_tunnel_state = SLICE_TUNNEL_PLAYING;
    return true;
  }
  if (slice_tunnel_state == SLICE_TUNNEL_PLAYING && slice_tunnel_oneshot) {
    bool ours = sel_bank_next == slice_tunnel_bank &&
                sel_sample_next == slice_tunnel_target;
    if (ours && slice_tunnel_left > 1) {
      // inside the window: the one-shot plays on, unbroken
      slice_tunnel_left--;
      slice_tunnel_hold = true;
      return true;
    }
    slice_tunnel_state = SLICE_TUNNEL_IDLE;
    slice_tunnel_oneshot = false;
    // a bank/sample change made meanwhile wins
    if (!ours) return false;
    sel_sample_next = slice_tunnel_original;
    fil_current_change = true;
    // On the timer's grid: the slice after the window, counted from the
    // one before it. On the external clock the pulse count already says
    // where the loop is (the caller drops this). The landing slice is set
    // from the final step just before the phase is published
    // (slice_tunnel_returning, below).
    SampleInfo *orig =
        banks[slice_tunnel_bank]->sample[slice_tunnel_original].snd[FILEZERO];
    int32_t total = orig != NULL ? ecto_loop_steps(orig) : 1;
    if (total < 1) total = 1;
    int32_t resume = slice_tunnel_saved_beat +
                     (phase_forward ? 1 : -1) * (slice_tunnel_window + 1);
    slice_tunnel_resume_beat = (int16_t)(((resume % total) + total) % total);
    slice_tunnel_returning = true;
    return true;
  }
  if (slice_tunnel_state == SLICE_TUNNEL_PLAYING) {
    if (slice_tunnel_left > 1 && sel_bank_next == slice_tunnel_bank &&
        sel_sample_next == slice_tunnel_target) {
      slice_tunnel_left--;  // plays on, slice by slice (0.31.0)
      return true;
    }
    slice_tunnel_state = SLICE_TUNNEL_IDLE;
    // Only undo our own selection: a bank/sample change made meanwhile wins.
    if (sel_bank_next != slice_tunnel_bank ||
        sel_sample_next != slice_tunnel_target) {
      return false;
    }
    if (slice_tunnel_target != slice_tunnel_original) {
      sel_sample_next = slice_tunnel_original;
      fil_current_change = true;
    }
    // Resume on the slice the original would be on now (two slices on from
    // the one before the tunnel), in units of the sample still playing; the
    // audio worker rescales it when the original reopens.
    int32_t total = slice_tunnel_original_slices;
    int32_t resume = slice_tunnel_saved_beat +
                     (phase_forward ? 1 : -1) * (slice_tunnel_window + 1);
    resume = ((resume % total) + total) % total;
    // The audio worker lands the switch back on this slice of the original
    // (its Amen loop step, if the Amen knob is on), so the hit is exact.
    {
      SampleInfo *orig =
          banks[slice_tunnel_bank]->sample[slice_tunnel_original].snd[FILEZERO];
      int32_t s = resume;
      if (orig != NULL && random_sequence_length == 0 && !groove_on &&
          amen_turing_level > 0 && orig->slice_num > 0) {
        s = AmenTuring_slice(resume, orig->slice_num, orig->slice_type);
      }
      slice_tunnel_switch_slice = (int16_t)s;
    }
    uint16_t playing =
        banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]->slice_num;
    if (playing > 0 && playing != total) {
      resume = resume * playing / total;
    }
    slice_tunnel_resume_beat = resume;
    return true;
  }
  return false;
}

// The step that rejoins the loop after a one-shot (0.26.0), just before its
// phase is published: the loop's slice for this step (its Amen loop step,
// if the Amen knob is on) and the step itself for the audio core.
static __attribute__((noinline)) void slice_tunnel_land(void) {
  if (!slice_tunnel_returning) return;
  slice_tunnel_returning = false;
  SampleInfo *o =
      banks[slice_tunnel_bank]->sample[slice_tunnel_original].snd[FILEZERO];
  if (o == NULL || o->slice_num == 0 || beat_current < 0) return;
  int32_t s = beat_current % o->slice_num;
  if (random_sequence_length == 0 && amen_turing_level > 0 && !groove_on) {
    s = AmenTuring_slice(beat_current, o->slice_num, o->slice_type);
  }
  slice_tunnel_switch_slice = (int16_t)s;
  slice_tunnel_return_beat = (int16_t)beat_current;
}
#endif

#ifdef INCLUDE_ECTOCORE
// Effect clock position in 192 PPQN ticks, for the triplet repeat and OTT.
// On the internal clock it is the timer counter. Under an external clock the
// timer only borrows the tempo (rounded to a whole BPM, restarted whenever
// that changes) and is never lined up with the pulses, so the position is
// re-anchored to every incoming pulse (2 PPQN = 96 ticks) and timer ticks
// only interpolate between pulses, never running past the next one.
static int64_t fx_clock_pos = -1;
static int32_t fx_clock_pulse_seen = INT32_MIN;
static int32_t fx_clock_offset = 0;

static __attribute__((noinline)) bool fx_clock_advance(void) {
  if (!clock_in_do) {
    fx_clock_pulse_seen = INT32_MIN;
    if (fx_clock_pos == bpm_timer_counter) return false;
    fx_clock_pos = bpm_timer_counter;
    return true;
  }
  int32_t pulse = clock_in_beat_total;
  if (pulse != fx_clock_pulse_seen) {
    fx_clock_pulse_seen = pulse;
    fx_clock_offset = 0;
    fx_clock_pos = (int64_t)pulse * 96;
    return true;
  }
  if (fx_clock_offset >= 95) return false;  // wait for the pulse
  fx_clock_offset++;
  fx_clock_pos++;
  return true;
}

// BREAK time stretch hard limit. It ends one or two slices after the slice
// it started in, on the effect clock (so on the external clock's grid when
// there is one). It is switched off a little (~25 ms) before that slice
// boundary, so the audio has left stretching when the timer publishes the
// boundary's slice and playback rejoins the pattern on time.
static __attribute__((noinline)) void break_stretch_tick(SampleInfo *si, bool variable_splicing) {
  if (break_stretch_slices == 0 || fx_clock_pos < 0) return;
  int64_t slice = variable_splicing ? variable_splice_ticks(si)
                                    : (int64_t)si->splice_trigger;
  if (slice < 8) slice = 8;
  if (break_stretch_end < 0) {
    break_stretch_end = (fx_clock_pos / slice + break_stretch_slices) * slice;
  }
  int64_t lead = 1 + (int64_t)(sf->bpm_tempo * (192.0f * 0.025f / 60.0f));
  if (lead > slice / 2) lead = slice / 2;
  if (fx_clock_pos >= break_stretch_end - lead) {
    sf->fx_active[FX_TIMESTRETCH] = false;
    break_stretch_slices = 0;
    break_stretch_end = -1;
    break_stretch_done = true;
  }
}
#endif

bool __not_in_flash_func(timer_step)() {
  const bool clock_input_stopped = clock_input_should_stop(time_us_32());
#ifdef INCLUDE_ECTOCORE
  ecto_trig_step();
  const bool clock_output_stopped = clock_input_stopped;
  if (clock_output_stopped) {
    // Release a high clock even when media/transport checks return early.
    gpio_put(GPIO_CLOCK_OUT, 0);
    clock_output_trig_time = 0;
  }
#endif
#ifdef FORK_CLOCK_DEBUG
  // log only when the reason changes, not on every tick
  static int8_t clk_early_last = -1;
  int8_t clk_early = (!audio_media_timer_allowed() ||
                      !metadata_ready(sel_bank_cur))
                         ? 1
                         : (!fil_is_open ? 2 : 0);
  if (clk_early != clk_early_last) {
    clk_early_last = clk_early;
    CLOCK_DEBUG(CLK_EARLY, clk_early, 0, 0);
  }
#endif
  if(!audio_media_timer_allowed() || !metadata_ready(sel_bank_cur))return true;
  if (!fil_is_open) {
    return true;
  }
  SampleInfo *sample_info =
      banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO];
#ifdef INCLUDE_ECTOCORE
  // a one-shot in the slice tunnel (0.26.0) plays on the loop's grid: its
  // slices, steps and loop length are the original's until it rejoins
  if (slice_tunnel_state == SLICE_TUNNEL_PLAYING && slice_tunnel_oneshot &&
      sel_bank_cur == slice_tunnel_bank) {
    SampleInfo *loop =
        banks[slice_tunnel_bank]->sample[slice_tunnel_original].snd[FILEZERO];
    if (loop != NULL && loop->splice_trigger > 0) sample_info = loop;
  }
#endif
  const bool variable_splicing = sample_info->splice_variable != 0;
  static unsigned splice_timing_generation;
  static uint8_t splice_timing_bank = 255, splice_timing_sample = 255;
  if (splice_timing_generation != metadata_generation() ||
      splice_timing_bank != sel_bank_cur || splice_timing_sample != sel_sample_cur) {
    splice_timing_generation = metadata_generation();
    splice_timing_bank = sel_bank_cur;
    splice_timing_sample = sel_sample_cur;
    bpm_timer_counter_last = bpm_timer_counter;
    variable_splice_reset = VARIABLE_SPLICE_RESET_NONE;
  }
  static unsigned transient_metadata_generation;
  if(transient_metadata_generation!=metadata_generation()) {
    transient_metadata_generation=metadata_generation();
    phase_sample_old=0;
  }
  if (bpm_last != sf->bpm_tempo) {
    bpm_last = sf->bpm_tempo;
    cancel_repeating_timer(&timer);
    update_repeating_timer_to_bpm(sf->bpm_tempo);
  }
  bool transport_restarted_this_step = false;
  if (do_restart_playback) {
    do_restart_playback = false;
    transport_restarted_this_step = true;
    CLOCK_DEBUG(CLK_RESTART, beat_current, clock_in_do, 0);
    playback_restarted = true;
    bpm_timer_counter = -1;
    bpm_timer_counter_last = bpm_timer_counter;
    variable_splice_reset = variable_splicing ? VARIABLE_SPLICE_RESET_READY :
                                               VARIABLE_SPLICE_RESET_NONE;
    beat_total = -1;
    key_jump_debounce = 0;
    dub_step_break = -1;
    retrig_beat_num = 0;
    beat_current = -1;
    playback_stopped = false;
    // restart the sequencers
    for (uint8_t i = 0; i < 3; i++) {
      if (sequencerhandler[i].playing) {
        Sequencer_play(sf->sequencers[i][sf->sequence_sel[i]], true);
      }
    }
  }
  if (do_stop_playback) {
    beat_current = 0;
    do_stop_playback = false;
    playback_stopped = true;
  }

#ifdef INCLUDE_ECTOCORE
  uint8_t ecto_do_clock_trig = 0;
#endif

#ifdef INCLUDE_MIDI
  // always send out MIDI clock signal at 24 pulses per quarter note
  repeating_timer_callback_playback_counter++;
  if (repeating_timer_callback_playback_counter % 8 == 0) {
    send_midi_clock();
  }
#endif
  if (playback_stopped) {
    if (!repeating_timer_callback_playback_stopped) {
      repeating_timer_callback_playback_stopped = true;
#ifdef INCLUDE_MIDI
      send_midi_stop();
#endif
#ifdef INCLUDE_ECTOCORE
      // Save current bank and sample to flash when playback stops; not on
      // a MIDI stop (0.15.1): sequencers stop often. Since 0.25.2 the timer
      // only asks: the erase runs from the main loop with the audio core
      // parked in RAM (fork_state_save_service in lib/fork_set_swap.h), not
      // in this interrupt while core 1 may be running code from flash.
      if (ecto_stop_skip_state_save) {
        ecto_stop_skip_state_save = false;
      } else {
        ecto_state_save_bank = sel_bank_cur;
        ecto_state_save_sample =
            slice_tunnel_state == SLICE_TUNNEL_PLAYING &&
                    sel_bank_cur == slice_tunnel_bank
                ? slice_tunnel_original
                : sel_sample_cur;
        __dmb();
        ecto_state_save_pending = true;
      }
#endif
    }
    return true;
  }
  if (repeating_timer_callback_playback_stopped) {
    repeating_timer_callback_playback_stopped = false;
#ifdef INCLUDE_MIDI
    send_midi_start();
#endif
  }

  bpm_timer_counter++;
#ifdef INCLUDE_ECTOCORE
  if (fx_clock_advance()) {
    TripletRepeat_clock(tripletrepeat, (int32_t)fx_clock_pos, sf->bpm_tempo);
    break_stretch_tick(sample_info, variable_splicing);
  }
  // a hit played backwards by BREAK leaves the pattern going forwards (0.31.0)
  const bool step_forward = phase_forward || groove.back;
  // Under an external clock, slices change on the clock pulses (below), so
  // the slice tunnel steps there rather than on the timer's own slice grid.
  const bool tunnel_on_clock = clock_in_do && !variable_splicing;
#endif

#ifdef INCLUDE_ECTOCORE
  // the same sample as banks[sel_bank_cur]->sample[sel_sample_cur], except
  // under a one-shot in the slice tunnel (the loop's grid, 0.26.0)
  bool do_splice_trigger =
      (bpm_timer_counter % sample_info->splice_trigger) == 0;
#else
  bool do_splice_trigger = (bpm_timer_counter % (banks[sel_bank_cur]
                                                     ->sample[sel_sample_cur]
                                                     .snd[FILEZERO]
                                                     ->splice_trigger)) == 0;
#endif

// ectocore clocking
#ifdef INCLUDE_ECTOCORE
  // a slice mute asked for over MIDI starts or ends with a step (0.28.0), as
  // early as that step's slice is rendered (0.34.1)
  slice_mute_tick(transport_restarted_this_step, clock_in_do,
                  clock_in_bar_pulses, bpm_timer_counter, seek_lead_ticks(),
                  sample_info->splice_trigger, time_us_32());
  if (!clock_output_stopped && clock_behavior_sync_slice) {
    if (bpm_timer_counter %
            (banks[sel_bank_cur]
                 ->sample[sel_sample_cur]
                 .snd[FILEZERO]
                 ->splice_trigger *
             ectocore_clock_out_divisions[ectocore_clock_selected_division] /
             8) ==
        0) {
      ecto_do_clock_trig++;
      gpio_put(GPIO_CLOCK_OUT, 1);
      clock_output_trig_time = to_ms_since_boot(get_absolute_time());
    } else if (!clock_output_trig &&
               bpm_timer_counter % (banks[sel_bank_cur]
                                        ->sample[sel_sample_cur]
                                        .snd[FILEZERO]
                                        ->splice_trigger *
                                    ectocore_clock_out_divisions
                                        [ectocore_clock_selected_division] /
                                    8 / 2) ==
                   0) {
      // if clock output trig mode is on, then it will be switched off in the
      // main loop
      gpio_put(GPIO_CLOCK_OUT, 0);
    }
  } else if (!clock_output_stopped) {
    if (bpm_timer_counter %
            (192 *
             ectocore_clock_out_divisions[ectocore_clock_selected_division] /
             8) ==
        0) {
      ecto_do_clock_trig++;
      gpio_put(GPIO_CLOCK_OUT, 1);
      clock_output_trig_time = to_ms_since_boot(get_absolute_time());
    } else if (!clock_output_trig &&
               bpm_timer_counter % (192 *
                                    ectocore_clock_out_divisions
                                        [ectocore_clock_selected_division] /
                                    8 / 2) ==
                   0) {
      // if clock output trig mode is on, then it will be switched off in the
      // main loop
      gpio_put(GPIO_CLOCK_OUT, 0);
    }
  }

#endif
  // trigger clock out if it is going
  if (do_splice_trigger) {
    beat_total++;
    beat_did_activate = true;
#ifdef INCLUDE_ECTOCORE
    if (ectocore_trigger_mode == TRIGGER_MODE_RANDOM &&
        cv_reset_override == CV_AMEN && (beat_total + 1) % 64 == 0) {
      ecto_emit_trigger();
    }
#endif

    // retriggering at end of a phrase
    if (do_retrig_at_end_of_phrase) {
      if (beat_start_retrig == 0) {
#ifdef INCLUDE_ECTOCORE
        beat_start_retrig = random_integer_in_range(2, 8);
#else
        beat_start_retrig = random_integer_in_range(2, 10);
#endif
      }
      if (((beat_start_retrig >= 4 &&
            beat_total % 64 == (64 - beat_start_retrig)) ||
           (beat_start_retrig < 4 &&
            beat_total % 32 == (32 - beat_start_retrig))) &&
          !retrig_ready && !retrig_first) {
        // do retriggering if beat_current is at the end of 32 beats
        uint8_t time_multiplier[6] = {1, 2, 2, 2, 4, 4};
        uint8_t time_multiplier_index = random_integer_in_range(0, 5);
        debounce_quantize = 0;
        retrig_first = true;
        retrig_beat_num =
            beat_start_retrig * time_multiplier[time_multiplier_index];
        retrig_timer_reset = 96 / time_multiplier[time_multiplier_index];
        retrig_vol_step =
            sf->do_retrig_volume_ramps ? 1.0 / ((float)retrig_beat_num) : 0.0;
        retrig_ready = true;
        beat_start_retrig = 0;
        do_random_jump = true;
      }
      if (beat_total % 64 == 0 && random_sequence_length > 0) {
        regenerate_random_sequence_arr();
        random_sequence_length = random_integer_in_range(1, 16) * 4;
      }
    }
    Gate_reset(audio_gate);
    clock_out_ready = true;
    clock_did_activate = true;
#ifdef INCLUDE_ECTOCORE
    ecto_do_clock_trig++;
#endif

    // check if need to do tunneling
    bool slice_tunnel_owns = false;
#ifdef INCLUDE_ECTOCORE
    // slices the pattern sits out under a BREAK time stretch
    if (break_stretch_slices > 0 && realtime_stretch_is_active() &&
        break_stretch_skipped < 255) {
      break_stretch_skipped++;
    }
    if (tunnel_on_clock) {
      // stepped on the clocked slices; keep random tunneling out meanwhile
      slice_tunnel_owns = slice_tunnel_state != SLICE_TUNNEL_IDLE;
    } else {
      slice_tunnel_owns = slice_tunnel_step(realtime_stretch_is_active());
    }
#endif
    // Let granular stretching advance its own source position.
    if (!realtime_stretch_is_active() && !slice_tunnel_owns) {
      if (tunneling_is_on > 0) {
        if (tunneling_is_on < 4 && probability_of_random_tunnel > 750) {
          tunneling_is_on++;
        } else if (tunneling_is_on < 3 && probability_of_random_tunnel > 500) {
          tunneling_is_on++;
        } else if (tunneling_is_on < 2) {
          tunneling_is_on++;
        } else if (random_integer_in_range(1, 1000) >
                   probability_of_random_tunnel) {
          // deactivate tunneling
          tunneling_is_on = 0;
          sel_sample_next = tunneling_original_sample;
          fil_current_change = true;
        }
      } else {
        if (random_integer_in_range(1, 1000) < probability_of_random_tunnel) {
          // activate tunneling
          tunneling_is_on = 1;
          tunneling_original_sample = sel_sample_cur;
          sel_sample_next =
              random_integer_in_range(0, 15) % banks[sel_bank_cur]->num_samples;
          fil_current_change = true;
        }
      }
    }
  }
  for (uint8_t i = 0; i < 3; i++) {
    if (sequencerhandler[i].playing) {
      Sequencer_step(sf->sequencers[i][sf->sequence_sel[i]], bpm_timer_counter);
    }
  }
#ifdef INCLUDE_ECTOCORE
  // (how early a stutter's repeats are published; the same for all of them)
  static int32_t retrig_ahead = 0;
  if (retrig_beat_num <= 0 && planned_retrig_beat_num <= 0) {
    retrig_ahead = seek_ahead_ticks();
  }
  if (RetrigExtreme_tick()) {
    // an extreme retrigger burst (lib/retrig_extreme.h) owns this tick
  } else if (BreakRhythm_tick()) {
    // a rhythmic BREAK edit (lib/break_rhythm.h) owns this tick
  } else
#endif
  if (retrig_beat_num > 0) {
#ifdef INCLUDE_ECTOCORE
    // 0.34.0: each repeat is published the read-ahead early and begins right
    // at its hit, so it is whole and on time
    if ((bpm_timer_counter + retrig_ahead) % retrig_timer_reset == 0) {
#else
    if (bpm_timer_counter % retrig_timer_reset == 0) {
#endif
      if (retrig_ready) {
        if (retrig_first) {
          // generate random value between 0 and 1
#ifdef INCLUDE_ECTOCORE
#else
          retrig_vol = sf->do_retrig_volume_ramps
                           ? (float)random_integer_in_range(0, 50) / 100
                           : 1.0;
#endif
          retrig_pitch = PITCH_VAL_MID;
          if (sf->do_retrig_pitch_changes &&
              random_integer_in_range(1, 100) < 70) {
#ifdef INCLUDE_ECTOCORE
            retrig_pitch_change = round(
                (float)random_integer_in_range(100, retrig_pitch_step_max) /
                100);
#else
            retrig_pitch_change =
                round((float)random_integer_in_range(100, 500) / 100);
#endif
            if (random_integer_in_range(1, 10) < 5) {
              retrig_pitch_change = -1 * retrig_pitch_change;
            }
          } else {
            retrig_pitch_change = 0;
          }
          retrig_filter_change = 0;
          if (random_integer_in_range(1, 100) < 35) {
            // create filter ramp
            if (retrig_filter_original == 0) {
              retrig_filter_original = global_filter_index;
            }
            global_filter_index =
                random_integer_in_range(1, global_filter_index / 2);
            retrig_filter_change =
                (retrig_filter_original - global_filter_index) /
                retrig_beat_num;
          }
        }
        retrig_beat_num--;
        if (retrig_beat_num == 0) {
          retrig_ready = false;
          retrig_vol = 1.0;
          retrig_pitch = PITCH_VAL_MID;
          // reset filter
          if (retrig_filter_original > 0) {
            if (global_filter_index != retrig_filter_original) {
              global_filter_index = retrig_filter_original;
              for (uint8_t channel = 0; channel < 2; channel++) {
                ResonantFilter_setFc(resFilter[channel], global_filter_index);
              }
            }
            retrig_filter_original = 0;
          }
        }
        if (sf->do_retrig_volume_ramps && retrig_vol < 1.0) {
          retrig_vol += retrig_vol_step;
          // printf("retrig_vol: %f\n", retrig_vol);
          if (retrig_vol > 1.0) {
            retrig_vol = 1.0;
          }
        }
        if (global_filter_index < retrig_filter_original) {
          global_filter_index += retrig_filter_change;
          if (global_filter_index > retrig_filter_original) {
            global_filter_index = retrig_filter_original;
          }
          for (uint8_t channel = 0; channel < 2; channel++) {
            ResonantFilter_setFilterType(resFilter[channel],
                                         global_filter_lphp);
            ResonantFilter_setFc(resFilter[channel], global_filter_index);
          }
        }
        if (retrig_pitch > 0 && retrig_pitch < PITCH_VAL_MAX - 1) {
          retrig_pitch += retrig_pitch_change;
          if (retrig_pitch < 0) {
            retrig_pitch = 0;
          } else if (retrig_pitch > PITCH_VAL_MAX - 1) {
            retrig_pitch = PITCH_VAL_MAX - 1;
          }
        }
        if (fil_is_open && debounce_quantize == 0) {
#ifdef INCLUDE_ECTOCORE
          phase_whole_ask = true;
#endif
          do_update_phase_from_beat_current();
          // mem_use = true;
        }
        retrig_first = false;
      }
    }
  }

  // Planned retrig - controllable stutter effect
  if (planned_retrig_beat_num > 0) {
#ifdef INCLUDE_ECTOCORE
    if ((bpm_timer_counter + retrig_ahead) % planned_retrig_timer_reset == 0) {
#else
    if (bpm_timer_counter % planned_retrig_timer_reset == 0) {
#endif
      if (planned_retrig_ready) {
        planned_retrig_beat_num--;

        if (planned_retrig_beat_num == 0) {
          // Done: set to final values and restore normal playback
          planned_retrig_ready = false;
          planned_retrig_vol = planned_retrig_stop_vol;
          planned_retrig_pitch = planned_retrig_stop_pitch;
          if (planned_retrig_filter_active) {
            global_filter_index = planned_retrig_filter_restore;
            for (uint8_t channel = 0; channel < 2; channel++) {
              ResonantFilter_setFilterType(resFilter[channel],
                                           global_filter_lphp);
              ResonantFilter_setFc(resFilter[channel], global_filter_index);
            }
            planned_retrig_filter_active = false;
          }
          retrig_vol = 1.0;
          retrig_pitch = PITCH_VAL_MID;
        } else {
          // Interpolate toward stop values
          planned_retrig_vol += planned_retrig_vol_step;
          if ((planned_retrig_vol_step > 0 &&
               planned_retrig_vol > planned_retrig_stop_vol) ||
              (planned_retrig_vol_step < 0 &&
               planned_retrig_vol < planned_retrig_stop_vol)) {
            planned_retrig_vol = planned_retrig_stop_vol;
          }

          planned_retrig_pitch += planned_retrig_pitch_step;
          if ((planned_retrig_pitch_step > 0 &&
               planned_retrig_pitch > planned_retrig_stop_pitch) ||
              (planned_retrig_pitch_step < 0 &&
               planned_retrig_pitch < planned_retrig_stop_pitch)) {
            planned_retrig_pitch = planned_retrig_stop_pitch;
          }
          // Clamp pitch to valid range
          if (planned_retrig_pitch > PITCH_VAL_MAX - 1) {
            planned_retrig_pitch = PITCH_VAL_MAX - 1;
          }

          if (planned_retrig_filter_active) {
            if (global_filter_index != planned_retrig_filter_stop) {
              global_filter_index += planned_retrig_filter_change;
              if ((planned_retrig_filter_change > 0 &&
                   global_filter_index > planned_retrig_filter_stop) ||
                  (planned_retrig_filter_change < 0 &&
                   global_filter_index < planned_retrig_filter_stop)) {
                global_filter_index = planned_retrig_filter_stop;
              }
              for (uint8_t channel = 0; channel < 2; channel++) {
                ResonantFilter_setFilterType(resFilter[channel],
                                             global_filter_lphp);
                ResonantFilter_setFc(resFilter[channel], global_filter_index);
              }
            }
          }
        }

        // Apply to global retrig values so audio callback uses them
        retrig_vol = planned_retrig_vol;
        retrig_pitch = planned_retrig_pitch;

        // Restart slice playback
        if (fil_is_open && debounce_quantize == 0 && retrig_beat_num == 0) {
#ifdef INCLUDE_ECTOCORE
          phase_whole_ask = true;
#endif
          do_update_phase_from_beat_current();
        }
        planned_retrig_first = false;
      }
    }
  }

  if (retrig_beat_num > 0 || planned_retrig_beat_num > 0) {
    // Retrig active - skip normal beat processing
  } else if (sequencerhandler[0].playing &&
             banks[sel_bank_cur]
                     ->sample[sel_sample_cur]
                     .snd[FILEZERO]
                     ->play_mode != PLAY_NORMAL) {
  } else if (((!sample_info->one_shot && !clock_in_do) ||
              (clock_in_ready && clock_in_do) ||
              (variable_splicing && (clock_in_do || transport_restarted_this_step)))
             && (!variable_splicing || !clock_input_stopped)
             // TODO if splice_trigger is 0, but we are sequencing, then need to
             // continue here!

             // Let granular stretching advance without beat retriggering.
             && !realtime_stretch_is_active()) {
#ifdef INCLUDE_ECTOCORE
    // (a BREAK note has its own level and pitch, lib/groove.h)
    if (!groove_on)
#endif
    {
      retrig_vol = 1.0;
      retrig_pitch = PITCH_VAL_MID;
    }
    retrig_pitch_change = 0;
    // reset filter
    if (retrig_filter_original > 0) {
      if (global_filter_index != retrig_filter_original) {
        global_filter_index = retrig_filter_original;
        for (uint8_t channel = 0; channel < 2; channel++) {
          ResonantFilter_setFc(resFilter[channel], global_filter_index);
        }
      }
      retrig_filter_original = 0;
    }

    const bool variable_reset = variable_splicing &&
        (transport_restarted_this_step ||
         variable_splice_reset == VARIABLE_SPLICE_RESET_READY);
    if (variable_splicing) {
      // Incoming edges set tempo; individual slice deadlines can fall anywhere
      // between them. Consume the edge without selecting a fixed-grid slice.
      clock_in_ready = false;
      do_splice_trigger = variable_reset ||
          (bpm_timer_counter - bpm_timer_counter_last >=
           variable_splice_ticks(sample_info));
    }

    if (sequencerhandler[0].playing) {
      // already done
    } else if ((clock_in_do && clock_in_ready) || do_splice_trigger) {
      clock_in_ready = false;
      mem_use = false;
      // keep to the beat
      bool should_update_phase = true;
      if (variable_splicing &&
          (key_jump_debounce > 0 || sf->fx_active[FX_SCRATCH])) {
        // Leave both the logical beat and its deadline alone while a phase
        // publication is suppressed, rather than skipping slices on retry.
        if (key_jump_debounce > 0) key_jump_debounce--;
      } else if (fil_is_open && debounce_quantize == 0) {
        if (variable_reset) {
          beat_current = 0;
          beat_did_activate = true;
        } else if (clock_in_do && !variable_splicing) {
          uint16_t splice_trigger_val = banks[sel_bank_cur]
                                            ->sample[sel_sample_cur]
                                            .snd[FILEZERO]
                                            ->splice_trigger;
#ifdef INCLUDE_ECTOCORE
          splice_trigger_val = sample_info->splice_trigger;  // 0.26.0
#endif
          uint8_t slice_num_val = banks[sel_bank_cur]
                                      ->sample[sel_sample_cur]
                                      .snd[FILEZERO]
                                      ->slice_num;
          // External clock is 2 pulses per beat (quarter note)
          // Convert: clock_in_beat_total (2 PPQN) -> internal ticks (192 PPQN)
          // -> slices clock_in_beat_total * (192/2) / splice_trigger =
          // clock_in_beat_total * 96 / splice_trigger
#ifdef INCLUDE_ECTOCORE
          // Ectocore fork (0.13.3): the slice the pulse falls in. Rounding to
          // the nearest slice (upstream) jumped to the next slice half way
          // through it when a slice lasts two pulses (splice_trigger 192),
          // so the loop ran a pulse early against the clock. A tolerance
          // just under half a pulse (and half a slice) absorbs a
          // splice_trigger a few ticks long. dev/fork-sim/clockslice.py
          int64_t clk_ticks =
              (int64_t)(clock_in_beat_total > 0 ? clock_in_beat_total : 0) * 96;
          // 0.29.0: in a bar that is not whole slices, every bar starts a new
          // slice (break_bar_step in lib/break_bar.h)
          // counted in the loop's own length: whole bars with the Amen knob
          // on (0.17.0), else the sample's slices
          (void)slice_num_val;
          int new_beat_current =
              (int)(break_bar_step(clk_ticks, splice_trigger_val) %
                    ecto_loop_steps(sample_info));
#else
          float raw_calc =
              (float)clock_in_beat_total * 96.0f / (float)splice_trigger_val;
          int new_beat_current = (int)roundf(raw_calc) % slice_num_val;
#endif

          // Only update if beat_current actually changed
          static int last_beat_current = -1;
          CLOCK_DEBUG(CLK_CLOCKSTEP, clock_in_beat_total, new_beat_current,
                      new_beat_current != last_beat_current ||
                          transport_restarted_this_step);
          if (new_beat_current != last_beat_current ||
              transport_restarted_this_step) {
            beat_current = new_beat_current;
            last_beat_current = beat_current;
            beat_did_activate = true;  // Set flag for LED display update
#ifdef INCLUDE_ECTOCORE
            // the clock's slice index already rejoins after a stretch
            break_stretch_skipped = 0;
            if (tunnel_on_clock) {
              // one clocked slice in, one clocked slice back; the clock's
              // slice index already says where the original should be
              slice_tunnel_step(realtime_stretch_is_active());
              slice_tunnel_resume_beat = -1;
            }
#endif
          } else {
            // Skip updating phase - same slice
            should_update_phase = false;
          }
        } else if (key3_activated && mode_buttons16 == MODE_JUMP) {
          uint8_t lo = key3_pressed_keys[0] - 4;
          uint8_t hi = key3_pressed_keys[1] - 4;
          if (lo > hi) {
            uint8_t tmp = lo;
            lo = hi;
            hi = tmp;
            beat_current--;
          } else {
            beat_current++;
          }
          if (beat_current > hi) {
            beat_current = lo;
          } else if (beat_current < lo) {
            beat_current = hi;
          }
          beat_current = beat_current % banks[sel_bank_cur]
                                            ->sample[sel_sample_cur]
                                            .snd[FILEZERO]
                                            ->slice_num;
        } else if (sf->stay_in_sync && !variable_splicing) {
#ifdef INCLUDE_ECTOCORE
          // in the loop's own length (whole bars with the Amen knob, 0.17.0)
          beat_current = beat_total % ecto_loop_steps(sample_info);
          if (!step_forward) {
            beat_current = ecto_loop_steps(sample_info) - beat_current;
          }
#else
          beat_current = beat_total % banks[sel_bank_cur]
                                          ->sample[sel_sample_cur]
                                          .snd[FILEZERO]
                                          ->slice_num;
          if (!phase_forward) {
            beat_current = banks[sel_bank_cur]
                               ->sample[sel_sample_cur]
                               .snd[FILEZERO]
                               ->slice_num -
                           beat_current;
          }
#endif
        } else {
#ifdef INCLUDE_ECTOCORE
          // in the loop's own length (whole bars with the Amen knob, 0.17.0)
          if (beat_current == 0 && !step_forward) {
            beat_current =
                ecto_loop_steps(sample_info) - (variable_splicing ? 1 : 0);
          } else {
            beat_current += (step_forward * 2 - 1);
            if (step_forward && beat_current >= ecto_loop_steps(sample_info))
              beat_current = 0;
          }
          if (beat_current < 0) {
            beat_current += ecto_loop_steps(sample_info);
          }
#else
          if (beat_current == 0 && !phase_forward) {
            beat_current = banks[sel_bank_cur]
                               ->sample[sel_sample_cur]
                               .snd[FILEZERO]
                               ->slice_num - (variable_splicing ? 1 : 0);
          } else {
            beat_current += (phase_forward * 2 - 1);
          }
          if (beat_current < 0) {
            beat_current += banks[sel_bank_cur]
                                ->sample[sel_sample_cur]
                                .snd[FILEZERO]
                                ->slice_num;
          }
#endif
#ifdef INCLUDE_ECTOCORE
          if (break_stretch_skipped > 0) {
            // back from a BREAK time stretch: rejoin where the pattern
            // would be had it kept going
            int32_t n = ecto_loop_steps(sample_info);
            if (n > 0) {
              int32_t b = beat_current + (step_forward ? 1 : -1) *
                                             (int32_t)break_stretch_skipped;
              beat_current = ((b % n) + n) % n;
            }
            break_stretch_skipped = 0;
          }
          if (slice_tunnel_resume_beat >= 0) {
            // back from a slice tunnel: rejoin where the original would be
            beat_current = slice_tunnel_resume_beat;
            slice_tunnel_resume_beat = -1;
          }
#endif

          if (only_play_kicks) {
            // check if beat_current is a kick, if not try to find one
            for (uint16_t i = 0; i < banks[sel_bank_cur]
                                         ->sample[sel_sample_cur]
                                         .snd[FILEZERO]
                                         ->slice_num;
                 i++) {
              uint16_t j = (beat_current + i) % sample_info->slice_num;
              if (banks[sel_bank_cur]
                          ->sample[sel_sample_cur]
                          .snd[FILEZERO]
                          ->slice_type[j] == 1 ||
                  banks[sel_bank_cur]
                          ->sample[sel_sample_cur]
                          .snd[FILEZERO]
                          ->slice_type[j] == 3) {
                beat_current = j;
                break;
              }
            }
          } else if (only_play_snares) {
            // check if beat_current is a kick, if not try to find one
            for (uint16_t i = 0; i < banks[sel_bank_cur]
                                         ->sample[sel_sample_cur]
                                         .snd[FILEZERO]
                                         ->slice_num;
                 i++) {
              uint16_t j = (beat_current + i) % sample_info->slice_num;
              if (banks[sel_bank_cur]
                          ->sample[sel_sample_cur]
                          .snd[FILEZERO]
                          ->slice_type[j] == 2 ||
                  banks[sel_bank_cur]
                          ->sample[sel_sample_cur]
                          .snd[FILEZERO]
                          ->slice_type[j] == 3) {
                beat_current = j;
                break;
              }
            }
          }
        }
#ifdef INCLUDE_ECTOCORE
        if (cv_beat_current_override > 0) {
          beat_current = cv_beat_current_override;
          cv_beat_current_override = -1;
          // printf("[main] cv_beat_current_override: %d\n", beat_current);
        }
#endif
        // printf("beat_current: %d\n", beat_current);
#ifdef INCLUDE_ECTOCORE
        // a one-shot in the slice tunnel (0.26.0): nothing is published
        // inside its window; on the way back the loop lands on the slice of
        // this step, which the audio core also takes as beat_current (its
        // proportional rescale would lose it: the one-shot has 1 slice)
        if (slice_tunnel_hold) {
          should_update_phase = false;
          slice_tunnel_hold = false;
        }
        slice_tunnel_land();
#endif
        if (should_update_phase && key_jump_debounce == 0 &&
            !sf->fx_active[FX_SCRATCH]) {
          // printf("[main] beat_current: %d, beat_total: %d\n", beat_current,
          //        beat_total);
#ifdef INCLUDE_ECTOCORE
          // AMEN and BREAK by the phrase have already played what starts
          // here (0.31.0, lib/groove.h), or leave the slice to the sequencer
          bool stepped = Groove_step(sample_info, transport_restarted_this_step) ||
                         do_update_phase_from_beat_current();
#else
          bool stepped = do_update_phase_from_beat_current();
#endif
          if (stepped && variable_reset)
            variable_splice_reset = VARIABLE_SPLICE_RESET_NONE;
#ifdef INCLUDE_ECTOCORE
          // where this slice sits in the bar, for clean BREAK downbeats
          // (lib/break_bar.h): on the external clock in pulses since it
          // started (not reset every 16 beats under MIDI clock, 0.15.1),
          // otherwise in timer ticks since playback restarted
          if (stepped) {
            if (clock_in_do && !variable_splicing) {
              break_bar_note((int64_t)clock_in_bar_pulses * 96,
                             (int32_t)sample_info->splice_trigger, true);
            } else {
              break_bar_note(bpm_timer_counter,
                             variable_splicing
                                 ? (int32_t)variable_splice_ticks(sample_info)
                                 : (int32_t)sample_info->splice_trigger,
                             false);
            }
          }
          // a bank/sample asked for over MIDI (CC 89/90, 0.19.0) switches
          // with the slice that starts the bar, in the same block, so a
          // sample in this bank starts exactly on beat 1 (lib/audio_callback.h
          // lands a switch that arrives with a slice jump on a slice start).
          // Another bank fades out and loads from here.
          // a sample set asked for by CC 90 changes here too: read in the
          // background, it swaps in at the start of the next block (0.23.0,
          // lib/fork_set_swap.h); otherwise the bank transition fades out,
          // enters it and starts its first sample (0.22.0)
          if (stepped && fork_set_pending >= 0 &&
              (break_bar_tick < 0 || break_bar_line(0))) {
            fork_set_beat1();
          }
          // 0.27.0: to another bank, with its sample read in the
          // background, the swap is armed here instead (fork_bank_beat1)
          if (stepped && ecto_select_pending >= 0 &&
              (break_bar_tick < 0 || break_bar_line(0)) &&
              !fork_bank_beat1()) {
            int16_t sel = ecto_select_pending;
            ecto_select_pending = -1;
            uint8_t bank = (uint8_t)(sel >> 8), sample = (uint8_t)(sel & 255);
            if (bank != sel_bank_cur || sample != sel_sample_cur) {
              sel_bank_next = bank;
              sel_sample_next = sample;
              fil_current_change = true;
            }
          }
          // an armed rhythmic edit starts on the step just published
          if (stepped) BreakRhythm_stepped();
#endif
        } else {
          if (key_jump_debounce > 0) {
            key_jump_debounce--;
          }
        }
      }
      if (debounce_quantize > 0) {
        debounce_quantize--;
      }
    }
  }
#ifdef INCLUDE_ECTOCORE
  // the jumps between and on the steps (0.31.0)
  Groove_tick();
#endif
  // update lfos
  lfo_pan_val += lfo_pan_step;
  if (lfo_pan_val > Q16_16_2PI) {
    lfo_pan_val -= Q16_16_2PI;
  }
  lfo_tremelo_val += lfo_tremelo_step;
  if (lfo_tremelo_val > Q16_16_2PI) {
    lfo_tremelo_val -= Q16_16_2PI;
  }

#ifdef LED_TOP_GPIO
  gpio_put(LED_TOP_GPIO, beat_total % 2 == 0 ? 1 : 0);
#endif

  // check to see if a phase crossed a boundary of a transient
  // only check if not timestretching
  if (!realtime_stretch_is_active()) {
#ifndef INCLUDE_ECTOCORE  // the Ectocore: lib/trig_out.h (0.28.0)
    int32_t phase_sample = phases[0] / 2 /
                               (banks[sel_bank_cur]
                                    ->sample[sel_sample_cur]
                                    .snd[FILEZERO]
                                    ->num_channels +
                                1) +
                           440;
    if (phase_sample != phase_sample_old) {
      uint16_t transient_nums[3] = {banks[sel_bank_cur]
                                        ->sample[sel_sample_cur]
                                        .snd[FILEZERO]
                                        ->transient_num_1,
                                    banks[sel_bank_cur]
                                        ->sample[sel_sample_cur]
                                        .snd[FILEZERO]
                                        ->transient_num_2,
                                    banks[sel_bank_cur]
                                        ->sample[sel_sample_cur]
                                        .snd[FILEZERO]
                                        ->transient_num_3};
      for (uint8_t i = 0; i < 3; i++) {
        for (uint8_t j = 0; j < transient_nums[i]; j++) {
          if (banks[sel_bank_cur]
                  ->sample[sel_sample_cur]
                  .snd[FILEZERO]
                  ->transients[i][j] == 0) {
            continue;
          }
          if (phase_sample_old < (banks[sel_bank_cur]
                                      ->sample[sel_sample_cur]
                                      .snd[FILEZERO]
                                      ->transients[i][j] *
                                  16) &&
              phase_sample >= (banks[sel_bank_cur]
                                   ->sample[sel_sample_cur]
                                   .snd[FILEZERO]
                                   ->transients[i][j] *
                               16) &&
              (phase_sample - phase_sample_old < 881)) {
#ifdef INCLUDE_ZEPTOCORE
#ifdef INCLUDE_CUEDSOUNDS
            if (do_layer_kicks > -1) {
              if (i == 0) {
                // is kick
                cuedsounds_do_play = do_layer_kicks;
              }
            }
#endif
#endif
          }
        }
      }

      phase_sample_old = phase_sample;
    }
#endif
#ifdef INCLUDE_ECTOCORE
    // random transients
    if (ectocore_trigger_mode == TRIGGER_MODE_RANDOM &&
        cv_reset_override != CV_AMEN) {
      if (to_ms_since_boot(get_absolute_time()) - ecto_trig_out_last > 100 &&
          random_integer_in_range(1, 6000) < 10) {
        ecto_emit_trigger();
      }
    }
#endif
  }

  return true;
}

bool __not_in_flash_func(repeating_timer_callback)(struct repeating_timer *t) {
  return timer_step();
}

#ifdef INCLUDE_ZEPTOCORE
#include "lib/zeptocore.h"
#endif
#ifdef INCLUDE_ECTOCORE
#include "lib/ectocore.h"
#endif
#ifdef INCLUDE_BOARDCORE
#include "lib/zeptoboard.h"
#endif

int main() {
  CLOCK_DEBUG_INIT();  // debug builds only (lib/clock_debug.h)
  // Set PLL_USB 96MHz
  const uint32_t main_line = 96;
  pll_init(pll_usb, 1, main_line * 16 * MHZ, 4, 4);
  clock_configure(clk_usb, 0, CLOCKS_CLK_USB_CTRL_AUXSRC_VALUE_CLKSRC_PLL_USB,
                  main_line * MHZ, main_line / 2 * MHZ);
  // Change clk_sys to be 96MHz.
  clock_configure(clk_sys, CLOCKS_CLK_SYS_CTRL_SRC_VALUE_CLKSRC_CLK_SYS_AUX,
                  CLOCKS_CLK_SYS_CTRL_AUXSRC_VALUE_CLKSRC_PLL_USB,
                  main_line * MHZ, main_line * MHZ);
  // CLK peri is clocked from clk_sys so need to change clk_peri's freq
  clock_configure(clk_peri, 0, CLOCKS_CLK_PERI_CTRL_AUXSRC_VALUE_CLK_SYS,
                  main_line * MHZ, main_line * MHZ);
  // Reinit uart now that clk_peri has changed
  stdio_init_all();
  // overclocking!!!
  // note that overclocking >200Mhz requires setting sd_card_sdio
  // rp2040_sdio_init(sd_card_t, 2);
// otherwise clock divider of 1 is fine
// set_sys_clock_khz(270000, true);
#ifdef DO_OVERCLOCK
#ifdef INCLUDE_BOARDCORE
  set_sys_clock_khz(150000, true);
#else
#ifdef INCLUDE_ZEPTOCORE
  set_sys_clock_khz(225000, true);
#else
  set_sys_clock_khz(200000, true);
#endif
#endif
#else
  set_sys_clock_khz(125000, true);
#endif
  ZD_CALL(zd_init(clock_get_hz(clk_sys), SAMPLES_PER_BUFFER));
  sleep_ms(75);

  // DCDC PSM control
  // 0: PFM mode (best efficiency)
  // 1: PWM mode (improved ripple)
  gpio_init(PIN_DCDC_PSM_CTRL);
  gpio_set_dir(PIN_DCDC_PSM_CTRL, GPIO_OUT);
  gpio_put(PIN_DCDC_PSM_CTRL, 1);  // PWM mode for less Audio noise

#ifdef INCLUDE_ZEPTOCORE
  i2c_init(i2c_default, 50 * 1000);
  gpio_set_function(I2C_SDA_PIN, GPIO_FUNC_I2C);
  gpio_set_function(I2C_SCL_PIN, GPIO_FUNC_I2C);
  gpio_pull_up(I2C_SDA_PIN);
  gpio_pull_up(I2C_SCL_PIN);
  sleep_ms(5);
  // detect if 0x61 exists
  uint8_t rxdata;
  int ret = i2c_read_timeout_us(i2c_default, 0x61, &rxdata, 1, false, 2000);
  if (ret < 0) {
    // normal
    is_arcade_box = false;
  } else {
    // arcade box
    is_arcade_box = true;
    led_text_time = 50;
    mcp23017_init(i2c_default, MCP23017_ADDR1);
    mcp23017_init(i2c_default, MCP23017_ADDR2);
    // addr1
    // set all as inputs
    mcp23017_set_dir_gpioa(i2c_default, MCP23017_ADDR1, 0b11111111);
    sleep_ms(1);
    mcp23017_set_dir_gpiob(i2c_default, MCP23017_ADDR1, 0b11111111);
    sleep_ms(1);
    mcp23017_set_pullup_gpioa(i2c_default, MCP23017_ADDR1, 0b11111111);
    sleep_ms(1);
    mcp23017_set_pullup_gpioa(i2c_default, MCP23017_ADDR1, 0b11111111);
    sleep_ms(1);
    mcp23017_set_pullup_gpiob(i2c_default, MCP23017_ADDR1, 0b11111111);
    sleep_ms(1);
    // addr2
    // set B as outputs and A as inputs
    mcp23017_set_dir_gpioa(i2c_default, MCP23017_ADDR2, 0b11111111);
    sleep_ms(1);
    mcp23017_set_dir_gpiob(i2c_default, MCP23017_ADDR2, 0b00000000);
    sleep_ms(1);
    mcp23017_set_pullup_gpioa(i2c_default, MCP23017_ADDR2, 0b11111111);
    sleep_ms(1);
  }
#endif

#ifdef LED_TOP_GPIO
  gpio_init(LED_TOP_GPIO);
  gpio_set_dir(LED_TOP_GPIO, GPIO_OUT);
#endif

#ifdef INCLUDE_ECTOCORE
  gpio_init(GPIO_BTN_BANK);
  gpio_set_dir(GPIO_BTN_BANK, GPIO_IN);
  gpio_pull_up(GPIO_BTN_BANK);
  gpio_init(GPIO_BTN_TAPTEMPO);
  gpio_set_dir(GPIO_BTN_TAPTEMPO, GPIO_IN);
  gpio_pull_up(GPIO_BTN_TAPTEMPO);
  sleep_ms(1000);
  printf("checking calibration mode\n");
  do_calibration_mode =
      (gpio_get(GPIO_BTN_BANK) == 0 && gpio_get(GPIO_BTN_TAPTEMPO) == 0);
  if (do_calibration_mode) {
    sleep_ms(500);
    do_calibration_mode =
        do_calibration_mode &&
        (gpio_get(GPIO_BTN_BANK) == 0 && gpio_get(GPIO_BTN_TAPTEMPO) == 0);
    printf("entering calibration mode\n");
  }
#endif
  if (!do_calibration_mode) {
    ap = init_audio();
  }

  // Implicitly called by disk_initialize,
  // but called here to set up the GPIOs
  // before enabling the card detect interrupt:
  sd_init_driver();

#ifdef INCLUDE_ZEPTOCORE
  // initialize adcs
  adc_init();
  adc_gpio_init(26);
  adc_gpio_init(27);
  adc_gpio_init(28);
#endif

  // init timers
  // Negative delay so means we will call repeating_timer_callback, and call
  // it again 500ms later regardless of how long the callback took to execute
  // add_repeating_timer_ms(-1000, repeating_timer_callback, NULL, &timer);
  // cancel_repeating_timer(&timer);
  // Start the playback timer after the persistent state has been allocated.
  // initialize random library
  random_initialize();

  // initialize message sync

  // intialize beat repeater
  beatrepeat = BeatRepeat_malloc();

#ifdef INCLUDE_ECTOCORE
  // the delay FX slot is a clock-synced triplet beat repeat on this fork
  tripletrepeat = TripletRepeat_malloc();
#ifdef ECTOCORE_OTT
  // OTT at the end of the chain (BREAK knob)
  ott = Ott_malloc();
#endif
#else
  // initialize delay
  delay = Delay_malloc();
  Delay_setActive(delay, false);
  Delay_setDuration(delay, 8018);
#endif

  combfilter = Comb_malloc();
  Comb_setActive(combfilter, false, 10, 10);

  // initialize saturation
  saturation = Saturation_malloc();

  // initialize debouncers
  for (uint8_t i = 0; i < DEBOUNCE_UINT8_NUM; i++) {
    debouncer_uint8[i] = DebounceUint8_malloc();
  }

#ifdef INCLUDE_ZEPTOCORE
  debouncer_digits = DebounceDigits_malloc();
  leds = LEDS_create();
  ledtext = LEDText_create();
#endif

#ifdef INCLUDE_SINEBASS
  // init_sinewaves();
  wavebass = WaveBass_malloc();
#endif

  // intialize tap tempo
  taptempo = TapTempo_malloc();

  // LEDText_display(ledtext, "HELLO");
  // show X in case the files aren't loaded
  // LEDS_show_blinking_z(leds, 2);

  sel_sample_next = 0;
  sel_bank_cur = 0;
  sel_sample_cur = 0;

  // printf("startup!\n");
  sdcard_startup();
  update_repeating_timer_to_bpm(sf->bpm_tempo);

  // TODO
  // load chain from SD card
  //   Chain_load(chain, &sync_using_sdcard);

#ifdef INCLUDE_FILTER
  resFilter[0] = ResonantFilter_create(0);
  resFilter[1] = ResonantFilter_create(0);
#endif
#ifdef INCLUDE_RGBLED
  // (Ectocore fork, 0.25.3: keep this on the Ectocore too. The global
  // ws2812 it makes is drawn on by set_cv_start_stop() and break_set();
  // 0.25.2 left it NULL and the module crashed at boot.)
  ws2812 = WS2812_new(23, pio0, 2);
  sleep_ms(1);
  WS2812_fill(ws2812, 0, 0, 0, 0);
  sleep_ms(1);
  WS2812_show(ws2812);
  // for (uint8_t i = 0; i < 255; i++) {
  //   WS2812_fill(ws2812, i, 0, 0);
  //   WS2812_show(ws2812);
  //   sleep_ms(4);
  // }
  // for (uint8_t i = 0; i < 255; i++) {
  //   WS2812_fill(ws2812, 0, i, 0);
  //   WS2812_show(ws2812);
  //   sleep_ms(4);
  // }
  // for (uint8_t i = 0; i < 255; i++) {
  //   WS2812_fill(ws2812, 0, 0, i);
  //   WS2812_show(ws2812);
  //   sleep_ms(4);
  // }
  // WS2812_fill(ws2812, 20, 20, 0);
  // WS2812_show(ws2812);
#endif

  fil_current_change = true;

#ifdef INCLUDE_ZEPTOCORE

  mode_buttons16 = MODE_JUMP;

  // EnvelopeLinearInteger_reset(
  //     envelope_filter, BLOCKS_PER_SECOND,
  //     EnvelopeLinearInteger_update(envelope_filter, NULL), 5, 1.618);
  // sf->fx_active[FX_FUZZ] = true;
  // sf->fx_active[FX_SATURATE] = true;
  // sf->fx_active[FX_SHAPER] = true;

#endif

  // blocking
  input_handling();
}
