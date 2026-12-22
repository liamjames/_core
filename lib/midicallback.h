#ifndef LIB_MIDI_CALLBACK_H
#define LIB_MIDI_CALLBACK_H 1

// #define DEBUG_MIDI 1
#define MIDI_MAX_NOTES 128
#define MIDI_MAX_TIME_ON 10000  // 10 seconds
#define MIDI_RESET_EVERY_BEAT 16
#define MIDI_CLOCK_MULTIPLIER 2

uint32_t note_hit[MIDI_MAX_NOTES];
int midi_bpm_detect[7];
uint8_t midi_bpm_detect_i = 0;
bool note_on[MIDI_MAX_NOTES];
uint32_t midi_last_time = 0;
uint32_t midi_delta_sum = 0;
uint32_t midi_delta_count = 0;
#define MIDI_DELTA_COUNT_MAX 32
uint32_t midi_timing_count = 0;
const uint8_t midi_timing_modulus = 24;
#ifdef INCLUDE_ECTOCORE
// Ectocore fork (0.16.0): under MIDI clock the loop realigns to its first
// slice every MIDI_PHRASE_BARS bars (break_bar_ticks: CC 85 beats of CC 87
// notes), instead of upstream's fixed 16 beats. 4/4 is unchanged (16
// beats); 5/4 realigns every 20 quarters, 7/8 every 14. Always on a 2 PPQN
// pulse (4 bars of 1/16 beats are whole 1/8s). MIDI clocks since the last
// realign, 0 = realign on the next clock.
#define MIDI_PHRASE_BARS 4
uint32_t midi_phrase_ticks = 0;
// 0.18.0: MIDI clocks per loop step now in use (ecto_midi_clock_div in
// lib/globals.h: 12 normal, 24 half, 6 double, 48 half of half), and the
// MIDI clock's place in the sequencer's bar (the CC 85/87 bar at the
// sequencer's own tempo). A new rate waits for a bar line where its pulse
// grid lines up (every bar in 4/4 and 5/4; 7/8 to half time every 2), then
// restarts the loop and the bar there. All four rates divide 384, the
// clock count at a start, so the grids stay locked to the start.
uint8_t midi_div_now = 12;
uint32_t midi_bar_clock = 0;
// 0.18.1: time of the last loop step (pulse) from the MIDI clock, 0 = none
// since the start. Each pulse sets clock_in_diff_2x from the step, as the
// analog clock does, so "clock stop" (clock_stop_sync) notices a MIDI
// clock that goes away. It was never set under MIDI clock: at 0, a MIDI
// clock present from power-on muted the audio after every pulse.
uint32_t midi_pulse_last_us = 0;
#define MIDI_CLOCK_DIFF_2X_START 1000000  // until two pulses are measured
#endif

#include "midi_note_key.h"

void midi_start() {
#ifdef INCLUDE_ECTOCORE
  // Ectocore fork (0.15.1): this runs in the main loop, but the clock input
  // interrupt and the timer also step and restart the timer. Keep them out
  // while the timer is cancelled, stepped and re-armed, so the two cannot
  // interleave (as timer_step does when it runs in its own interrupt).
  uint32_t irq = save_and_disable_interrupts();
  clock_in_bar_pulses = -1;  // the first pulse after start is pulse 0
  midi_phrase_ticks = 0;     // realign on the first clock
  midi_bar_clock = 0;        // the first clock is the sequencer's beat 1
  midi_div_now = ecto_midi_clock_target();
  midi_pulse_last_us = 0;
  if (clock_in_diff_2x < MIDI_CLOCK_DIFF_2X_START)
    clock_in_diff_2x = MIDI_CLOCK_DIFF_2X_START;
  ecto_stop_skip_state_save = false;
#endif
  midi_timing_count = 24 * MIDI_RESET_EVERY_BEAT - 1;
  cancel_repeating_timer(&timer);
  do_restart_playback = true;
  timer_step();
  update_repeating_timer_to_bpm(sf->bpm_tempo);
  button_mute = false;
  trigger_button_mute = false;
#ifdef INCLUDE_ECTOCORE
  restore_interrupts(irq);
#endif
}
void midi_continue() { midi_start(); }
void midi_stop() {
#ifdef INCLUDE_ECTOCORE
  uint32_t irq = save_and_disable_interrupts();
  // no flash save on a MIDI stop (main.c, 0.15.1)
  if (!playback_stopped) ecto_stop_skip_state_save = true;
  midi_phrase_ticks = 0;
#endif
  midi_timing_count = 24 * MIDI_RESET_EVERY_BEAT - 1;
  trigger_button_mute = true;
  do_stop_playback = true;
#ifdef INCLUDE_ECTOCORE
  restore_interrupts(irq);
#endif
}

void midi_control_change (uint8_t channel, uint8_t control, uint8_t value) {
  // printf("chan/cc/value: %d/%d/%d\n", channel, control, value);
  uint8_t new_adcvalue = (value * 2) ;
  switch (control) {
#if defined(SEEK_TEST_CONTROLS) && SEEK_TEST_CONTROLS
  // Explicit test firmware only. These invoke the ordinary musical controls;
  // the read-only SWD diagnostic service cannot send them or change playback.
  case 110:
    sf->fx_active[FX_REVERSE] = value != 0;
    update_fx(FX_REVERSE);
    break;
  case 111:
    key_do_jump_to_slice(value, value % 16);
    break;
  case 112:
    sf->fx_active[FX_TIMESTRETCH] = value != 0;
    update_fx(FX_TIMESTRETCH);
    break;
  case 113:
    set_audio_variant(value);
    break;
  case 114:
    // Exercise the ordinary acknowledged save/reopen path, only in an empty
    // preset slot. Never replace an existing preset through this test control.
    if(value<16&&!savefile_has_data[value]) {
      uint8_t previous=savefile_current;
      savefile_current=value;
      savefile_do_save();
      savefile_current=previous;
    }
    break;
  case 115:
    if(value<16&&savefile_has_data[value]) {
      uint8_t previous=savefile_current;
      savefile_current=value;
      savefile_do_load();
      savefile_current=previous;
    }
    break;
#endif
  case cc_volume: { // volume
      uint8_t new_vol = new_adcvalue; // is it 256 total?
      if (new_vol != sf->vol) {
        sf->vol = new_vol;
      }
      break;
  }
  case cc_realtime_stretch:
      set_realtime_stretch_knob((uint16_t)value * 4095 / 127);
      break;
  case cc_tempo: { // tempo
      uint8_t new_bpm = new_adcvalue ; // what is range?
      if (new_bpm != sf->bpm_tempo) {
        sf->bpm_tempo = new_bpm;
        // printf("sf-vol: %d\n", sf->vol);
      }
      break;
  }
  case cc_pitch: // pitch
          // if (adc < 2048 - 200) {
          //   sf->pitch_val_index = adc * PITCH_VAL_MID / (2048 - 200);
          // } else if (adc > 2048 + 200) {
          //   adc -= 2048 + 200;
          //   sf->pitch_val_index =
          //       adc * (PITCH_VAL_MAX - PITCH_VAL_MID) / (2048 - 200) +
          //       PITCH_VAL_MID;
          // } else {
          //   sf->pitch_val_index = PITCH_VAL_MID;
          // }

      if (new_adcvalue < 127 - 10) {
        sf->pitch_val_index = new_adcvalue * PITCH_VAL_MID / (127 - 10);
      } else if (new_adcvalue > 127 + 10) {
        new_adcvalue -= 127 + 10;
        sf->pitch_val_index =
          new_adcvalue * (PITCH_VAL_MAX - PITCH_VAL_MID) / (127 - 10) +
          PITCH_VAL_MID;
      } else {
        sf->pitch_val_index = PITCH_VAL_MID;
      }
      if (sf->pitch_val_index >= PITCH_VAL_MAX)
        sf->pitch_val_index = PITCH_VAL_MAX - 1;
      break;
  case cc_sampleselect: { // sample
    if(!sample_selection_num || !sample_selection)return;
    uint8_t new_sample = new_adcvalue ; // what is range?
    uint8_t sample_selection_index = 0;
    sample_selection_index = new_sample * (sample_selection_num - 1) / 255;
    uint8_t f_sel_bank_next = sample_selection[sample_selection_index].bank;
    uint8_t f_sel_sample_next = sample_selection[sample_selection_index].sample;
    if (f_sel_bank_next != sel_bank_cur ||
        f_sel_sample_next != sel_sample_cur) {
      sel_bank_next = f_sel_bank_next;
      sel_sample_next = f_sel_sample_next;
      ZD_CALL(zd_switch_request(((uint16_t)f_sel_bank_next<<12)|
          ((uint16_t)metadata_filename_index(f_sel_bank_next,f_sel_sample_next)<<8)|(audio_variant * 2)));
      fil_current_change = true;
      }
      break;
  }
  case cc_quantize: { // Qunatize
    const uint8_t quantizations[10] = {1, 6, 12, 24, 48, 64, 96, 144, 192, 192};
      Sequencer_quantize(
          sf->sequencers[mode_buttons16][sf->sequence_sel[mode_buttons16]],
          quantizations[new_adcvalue * 9 / 255]);
      break;
  }
  case cc_randtunnel: // Random Tunnel
      probability_of_random_tunnel = new_adcvalue * 1000 / 256;
      // if (probability_of_random_tunnel < 100) {
      if ((new_adcvalue) < 20) {
        probability_of_random_tunnel = 0;
      }
      break;
  case cc_djfilter: // Filter
#ifdef INCLUDE_ZEPTOCORE
#if DJ_FILTER
      for (uint8_t channel = 0; channel < 2; channel++) {
        int filter_spacing = 16;
        for (uint8_t channel = 0; channel < 2; channel++) {
          if (new_adcvalue < 128 - filter_spacing) {
            global_filter_index =
              new_adcvalue * (resonantfilter_fc_max) / (128 - filter_spacing);
            global_filter_lphp = 0;
          ResonantFilter_setFilterType(resFilter[channel], global_filter_lphp);
            ResonantFilter_setFc(resFilter[channel], global_filter_index);
          } else if (value >= 64 + filter_spacing) {
            global_filter_index = (new_adcvalue - (128 + filter_spacing)) *
                      (resonantfilter_fc_max) /
                      (128 - filter_spacing);
            global_filter_lphp = 1;
          ResonantFilter_setFilterType(resFilter[channel], global_filter_lphp);
            ResonantFilter_setFc(resFilter[channel], global_filter_index);
          } else {
            global_filter_index = resonantfilter_fc_max;
            global_filter_lphp = 0;
          ResonantFilter_setFilterType(resFilter[channel], global_filter_lphp);
            ResonantFilter_setFc(resFilter[channel], resonantfilter_fc_max);
          }
        }
      }
#else
      set_global_lpf_cutoff(new_adcvalue, 255);
#endif
#else
      for (uint8_t channel = 0; channel < 2; channel++) {
        int filter_spacing = 16;
        for (uint8_t channel = 0; channel < 2; channel++) {
          if (new_adcvalue < 128 - filter_spacing) {
            global_filter_index =
              new_adcvalue * (resonantfilter_fc_max) / (128 - filter_spacing);
            global_filter_lphp = 0;
          ResonantFilter_setFilterType(resFilter[channel], global_filter_lphp);
            ResonantFilter_setFc(resFilter[channel], global_filter_index);
          } else if (value >= 64 + filter_spacing) {
            global_filter_index = (new_adcvalue - (128 + filter_spacing)) *
                      (resonantfilter_fc_max) /
                      (128 - filter_spacing);
            global_filter_lphp = 1;
          ResonantFilter_setFilterType(resFilter[channel], global_filter_lphp);
            ResonantFilter_setFc(resFilter[channel], global_filter_index);
          } else {
            global_filter_index = resonantfilter_fc_max;
            global_filter_lphp = 0;
          ResonantFilter_setFilterType(resFilter[channel], global_filter_lphp);
            ResonantFilter_setFc(resFilter[channel], resonantfilter_fc_max);
          }
        }
      }
#endif
      break;
  case cc_randfxbank: // Grimoire
      // change the grimoire rune
      grimoire_rune = new_adcvalue * 7 / 255;
      break;
  case cc_randfx: // Grimoire Probability = "Break"
      break_knob_set_point = new_adcvalue * 1024 / 255;
      break;
#ifdef INCLUDE_ECTOCORE
  // Ectocore fork (0.15.0): bar settings for clean downbeats
  // (lib/break_bar.h). The value is the number itself, 1-16; 0 is ignored.
  case cc_fork_bar_beats:  // beats (quarter notes) per bar
    if (value >= 1 && value <= 16) break_bar_beats = value;
    break;
  case cc_fork_bar_phrase:  // bars per protected downbeat
    if (value >= 1 && value <= 16) break_bar_phrase = value;
    break;
  case cc_fork_bar_unit:  // the beat's note value: 2, 4, 8 or 16 (0.17.0)
    if (value == 2 || value == 4 || value == 8 || value == 16)
      break_bar_unit = value;
    break;
  case cc_fork_slice_mute:  // 64-127 mutes the slices, in sync (0.28.0)
    slice_mute_request(value >= 64, playback_stopped, time_us_32());
    break;
  case cc_fork_select_lo:  // bank 1-8 and sample: value = bank x 16 + sample
  case cc_fork_select_hi: {  // the same for banks 9-16 (0.19.0)
    if (control == cc_fork_select_hi && fork_sets_on) {
      // 0.22.0, a card with sets/: CC 90 picks the set, 0-127 = set 1-128
      // (lib/fork_sets.h), on the next beat 1 (at once while stopped)
      ecto_select_pending = -1;
      if (playback_stopped) {
        fork_set_pending = -1;
        fork_set_request = value;
      } else {
        fork_set_pending = value;
      }
      break;
    }
    uint8_t bank = (value >> 4) + (control == cc_fork_select_hi ? 8 : 0);
    uint8_t sample = value & 15;
    // a bank or sample that is not on the card is ignored
    if (!metadata_selection_valid(bank, sample)) break;
    if (playback_stopped) {
      ecto_select_pending = -1;
      if (bank != sel_bank_cur || sample != sel_sample_cur) {
        sel_bank_next = bank;
        sel_sample_next = sample;
        fil_current_change = true;
      }
    } else {
      ecto_select_pending = (int16_t)((bank << 8) | sample);  // on beat 1
    }
    break;
  }
  // The Amen knob and attenuverter are Turing loops on this fork
  // (lib/amen_turing.h), so their CCs drive those instead of upstream's
  // random sequences and random jumps.
  case cc_randsequence:  // Amen knob
    random_sequence_length = 0;
    do_retrig_at_end_of_phrase = false;
    AmenTuring_knob((int16_t)value * 1023 / 127);
    break;
  case cc_randjump:  // Amen attenuverter: mutation rate, 64 = locked
    sf->stay_in_sync = true;
    probability_of_random_jump = 0;
    AmenTuring_atten((int16_t)value * 1023 / 127);
    break;
#else
  case cc_randsequence: // Random sequencer
    if (new_adcvalue > 255)
      new_adcvalue = 255;
      if (new_adcvalue < 32) {
        // normal
        do_retrig_at_end_of_phrase = false;
        random_sequence_length = 0;
      } else if (new_adcvalue < 255 - 32) {
        do_retrig_at_end_of_phrase = false;
        uint8_t sequence_lengths[11] = {
            1, 2, 4, 6, 8, 12, 16, 24, 32, 48, 64,
        };
        random_sequence_length =
          sequence_lengths[((int16_t)(new_adcvalue - 32) * 11 / (255 - 32)) %
                           11];
      } else {
        // new random sequence
        regenerate_random_sequence_arr();
        random_sequence_length = 8;
        do_retrig_at_end_of_phrase = true;
      }
      break;
  case cc_randjump: // Random Jump - "Amen"
        if (new_adcvalue < 128) {
          sf->stay_in_sync = true;
          probability_of_random_jump = new_adcvalue * 100 / 128;
        } else if (new_adcvalue >= 128) {
          sf->stay_in_sync = false;
          probability_of_random_jump = (255 - new_adcvalue) * 100 / 128;
        }
      break;
#endif
  default:
    return;
  }
}
// Comparator function for qsort
int compare_ints(const void *a, const void *b) {
  return (*(int *)a - *(int *)b);
}

// Function to find the median of an array with 7 elements
int findMedian(int arr[], uint8_t size) {
  // Create a copy of the array to avoid modifying the original
  int arrCopy[size];
  memcpy(arrCopy, arr, sizeof(int) * size);

  // Sort the copy of the array
  qsort(arrCopy, size, sizeof(int), compare_ints);

  // Return the middle element from the sorted copy

  return arrCopy[size / 2];
}

void midi_timing() {
#ifdef INCLUDE_ECTOCORE
  // the clock input interrupt updates the same pulse count (0.15.1)
  uint32_t irq = save_and_disable_interrupts();
#endif
  midi_timing_count++;
#ifdef INCLUDE_ECTOCORE
  {
    // the sequencer's bar in MIDI clocks: 24 clocks per 192-tick quarter
    uint32_t ticks = (uint32_t)break_bar_ticks();
    bool seq_bar = midi_bar_clock == 0;
    if (++midi_bar_clock >= ticks / 8) midi_bar_clock = 0;
    uint8_t target = ecto_midi_clock_target();
    if (target != midi_div_now && seq_bar && midi_timing_count % target == 0) {
      // new rate from this bar line: tempo now, loop and bar restart here
      uint32_t bpm = (uint32_t)sf->bpm_tempo * midi_div_now / target;
      if (bpm >= 20 && bpm <= 500) sf->bpm_tempo = bpm;
      // the step length changes with the rate: so does the clock-stop wait
      clock_in_diff_2x = clock_in_diff_2x / midi_div_now * target;
      midi_div_now = target;
      midi_phrase_ticks = 0;
      clock_in_bar_pulses = -1;
    }
    // 4 bars of the loop, at its own rate, in MIDI clocks
    uint32_t phrase = ticks * MIDI_PHRASE_BARS * midi_div_now / 96;
    if (midi_phrase_ticks == 0) {
      // realign: the next pulse is the loop's first
      clock_in_beat_total = -1;
    }
    if (++midi_phrase_ticks >= phrase) midi_phrase_ticks = 0;
  }
#else
  if (midi_timing_count % (24 * MIDI_RESET_EVERY_BEAT) == 0) {
    // reset
    clock_in_beat_total = -1;
  }
#endif
#ifdef INCLUDE_ECTOCORE
  if (midi_timing_count % midi_div_now == 0) {
    uint32_t now_us = time_us_32();
    uint32_t step = now_us - midi_pulse_last_us;
    if (midi_pulse_last_us != 0 && step < 4000000) {
      // bytes are read in the main loop, so a step can read short by a
      // loop stall: wait three steps plus 50 ms rather than the analog two
      clock_in_diff_2x = 3 * step + 50000;
    } else if (clock_in_diff_2x < MIDI_CLOCK_DIFF_2X_START) {
      clock_in_diff_2x = MIDI_CLOCK_DIFF_2X_START;
    }
    midi_pulse_last_us = now_us;
#else
  if (midi_timing_count % (midi_timing_modulus / MIDI_CLOCK_MULTIPLIER) == 0) {
#endif
    // soft sync
    clock_in_do_update();
  }
#ifdef INCLUDE_ECTOCORE
  restore_interrupts(irq);
#endif
  uint32_t now_time = time_us_32();
  if (midi_last_time > 0) {
    midi_delta_sum += now_time - midi_last_time;
    midi_delta_count++;
    if (midi_delta_count == MIDI_DELTA_COUNT_MAX) {
      midi_bpm_detect[midi_bpm_detect_i] =
          (int)round(1250000.0 * MIDI_CLOCK_MULTIPLIER * MIDI_DELTA_COUNT_MAX /
                     (float)(midi_delta_sum));
      midi_bpm_detect_i++;
      if (midi_bpm_detect_i == 7) {
        midi_bpm_detect_i = 0;
      }
      // sort midi_bpm_detect

      int bpm_new = findMedian(midi_bpm_detect, 7);
#ifdef INCLUDE_ECTOCORE
      // the loop's tempo at its rate (0.18.0): half time plays at half BPM
      bpm_new = bpm_new * 12 / midi_div_now;
      if (bpm_new >= 20 && bpm_new <= 500 && bpm_new != sf->bpm_tempo) {
#else
      if (bpm_new > 60 && bpm_new < 260 && bpm_new != sf->bpm_tempo) {
#endif
        sf->bpm_tempo = bpm_new;
      }
      //   if (bpm_input - 7 != bpm_set) {
      //     // set bpm
      //   }
      midi_delta_count = 0;
      midi_delta_sum = 0;
    }
  }
  midi_last_time = now_time;
}
#endif
