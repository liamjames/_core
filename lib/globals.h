// Copyright 2023-2025 Zack Scholl, GPLv3.0

#ifndef GLOBALS_LIB
#define GLOBALS_LIB 1

#ifdef INCLUDE_ECTOCORE
#include "sample_cv.h"
bool global_startup_wait = false;
void startup_playback_apply(void);
#endif

bool repeating_timer_callback(struct repeating_timer *t);
bool timer_step();
struct repeating_timer timer;
// audio_pool.h
audio_buffer_pool_t *ap;

clock_t time_of_initialization;
FIL fil_current;
char fil_current_name[32];
volatile bool fil_is_open;
uint32_t last_seeked = 1;
uint8_t cpu_utilization;
volatile int32_t phases[2];
volatile int32_t phases_old[2];
volatile int32_t phase_new;
uint16_t mem_index[2];
bool mem_use;
volatile bool phase_change;
#ifdef FORK_JUMP_REPORT  // debug builds only (lib/jump_report.h)
volatile uint32_t jump_asked = 0;     // when the timer last asked for a jump
volatile bool jump_report_old = true;  // time jumps as 0.33.1 did
#endif
unsigned int fil_bytes_read;
unsigned int fil_bytes_read2;
// uint16_t sf->bpm_tempo = 185;
uint16_t bpm_last = 185;
uint16_t global_start_tempo = 0;
volatile uint8_t sel_sample_cur = 0;
volatile uint8_t sel_sample_next = 0;
volatile uint8_t sel_bank_cur = 0;
volatile uint8_t sel_bank_next = 0;
uint8_t sel_bank_select = 0;
bool fil_current_change = false;

uint8_t banks_with_samples[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
uint8_t banks_with_samples_num = 0;
uint8_t audio_variant = 0;
uint8_t audio_variant_num = 0;
bool clock_input_present_first = false;
bool fil_current_change_force = false;

void set_audio_variant(uint8_t x) {
  if (x <= audio_variant_num && x != audio_variant) {
    audio_variant = x;
    fil_current_change_force = true;
  }
}

FRESULT fil_result;

volatile bool phase_forward = 1;
volatile bool sync_using_sdcard = false;

uint16_t total_number_samples = 0;

// one wire midi
volatile bool use_onewiremidi = false;

bool do_switch_between_clock_and_midi = false;
bool playback_was_stopped_clock = false;

SequencerHandler sequencerhandler[3];

// voice 1 + 2
// voice 1 is always an envelope UP
// voice 2 is always an envelope DOWN
// voice 1 is only voice that jumps
// voice 2 takes place of old voice and continues
Envelope2 *envelope_volume;
Envelope2 *envelope_pitch;
EnvelopeLinearInteger *envelope_filter;
Noise *noise_wobble;
Noise *noise_feedback;
Noise *noise_duration;
BeatRepeat *beatrepeat;
Delay *delay;
// Ectocore fork: clock-synced triplet beat repeat replaces the delay FX.
TripletRepeat *tripletrepeat = NULL;
#ifdef INCLUDE_ECTOCORE
#ifdef ECTOCORE_OTT
// Ectocore fork: OTT before the output limiter (BREAK knob).
Ott *ott = NULL;
#endif
// Ectocore fork: BREAK time stretch is hard-limited on the effect clock.
volatile uint8_t break_stretch_slices = 0;  // 1-2 while one is running
volatile int64_t break_stretch_end = -1;    // effect-clock tick it ends by
volatile bool break_stretch_done = false;   // timer ended it; main loop tidies
volatile uint8_t break_stretch_skipped = 0; // slices the pattern sat out
#endif
Comb *combfilter;
uint vols[2];

float vol3 = 0;
float envelope_pitch_val;
float envelope_wobble_val;
int32_t beat_current = 0;
int32_t beat_current_show = 0;
int32_t beat_total = 0;
uint debounce_quantize = 0;
uint16_t debounce_file_change = 0;
int64_t bpm_timer_counter = 0;
int64_t bpm_timer_counter_last = 0;
uint8_t retrig_beat_num = 0;
uint16_t retrig_timer_reset = 96;
bool retrig_first = false;
bool retrig_ready = false;
volatile float retrig_vol = 1.0;
float retrig_vol_step = 0;
volatile uint8_t retrig_pitch = 48;
int8_t retrig_pitch_change = 0;
int16_t retrig_filter_change = 0;
int16_t retrig_filter_original = 0;
#ifdef INCLUDE_ECTOCORE
// pitched retrigger: largest pitch step per retrigger, in 100ths of a
// half-semitone (set by the BREAK knob's intensity)
uint16_t retrig_pitch_step_max = 500;
#endif
int32_t scratch_lfo_inc = 0;
int32_t scratch_lfo_val = 0;
float scratch_lfo_hz = 0.7;
#define SCRATCH_LFO_1_HZ 9340

bool only_play_kicks = false;
bool only_play_snares = false;
int8_t do_layer_kicks = -1;

// random things
uint16_t probability_of_random_jump = 0;
uint16_t probability_of_random_retrig = 0;
uint16_t probability_of_random_tunnel = 0;
uint8_t tunneling_original_sample = 0;
uint8_t tunneling_is_on = 0;
// Ectocore fork: the reverb FX slot plays one slice tunneled from a random
// sample in the current bank, then returns.
#define SLICE_TUNNEL_IDLE 0
#define SLICE_TUNNEL_ARMED 1   // switch on the next slice boundary
#define SLICE_TUNNEL_PLAYING 2 // tunneled slice is playing
volatile uint8_t slice_tunnel_state = SLICE_TUNNEL_IDLE;
uint8_t slice_tunnel_bank = 0;
uint8_t slice_tunnel_original = 0;
uint8_t slice_tunnel_target = 0;
int16_t slice_tunnel_saved_beat = 0;
uint16_t slice_tunnel_original_slices = 1;
int16_t slice_tunnel_resume_beat = -1;
// fork 0.8.1: the original sample's slice to land on when the tunnel
// returns (-1: map the jump proportionally); see slice_switch_phase
volatile int16_t slice_tunnel_switch_slice = -1;
// 0.34.0: where the switch lands in the new file, in its own bytes, for a jump
// made ahead of its step (lib/groove.h; PHASE_NONE: none)
#define PHASE_NONE INT32_MIN
volatile int32_t slice_switch_at = PHASE_NONE;
bool slice_tunnel_timed = false;  // lib/groove.h starts and ends this tunnel
int16_t slice_tunnel_pick_oneshot(uint8_t bank, uint8_t cur);  // main.c
// 0.26.0: one-shots in the tunnel (owner decision, 21 December 2026). When
// the bank holds samples marked one-shot, the tunnel plays the start of one
// for 1-2 slices of the loop, timed on the loop's grid, then rejoins.
bool slice_tunnel_oneshot = false;     // the PLAYING target is a one-shot
uint8_t slice_tunnel_left = 0;         // slices of the window still to go
uint8_t slice_tunnel_answer = 0;       // steps to answer for (0.31.0), 0: one slice
bool slice_tunnel_hold = false;        // this step is inside the window
bool slice_tunnel_returning = false;   // this step rejoins the loop
// the loop's step to land on, set by the audio core on the return switch
// in place of its proportional rescale (-1: none)
volatile int16_t slice_tunnel_return_beat = -1;
uint8_t random_sequence_length = 0;
uint8_t random_sequence_arr[64];
void regenerate_random_sequence_arr() {
  uint8_t sequence_probability = random_integer_in_range(1, 50);
  for (uint8_t i = 0; i < 64; i++) {
    random_sequence_arr[i] = random_integer_in_range(0, 64);
    if (random_integer_in_range(1, 100) < sequence_probability && i < 60 &&
        random_sequence_arr[i] < 60) {
      random_sequence_arr[i + 1] = random_sequence_arr[i] + 1;
      random_sequence_arr[i + 2] = random_sequence_arr[i] + 2;
      i += 2;
    }
  }
}

// buttons
// mode toggles
//   mode  ==0  ==1
uint8_t mode_buttons16 = 0;
#ifdef INCLUDE_ZEPTOCORE
#define JUMP_PAGE_LOCK_DEFAULT 0
#define JUMP_PAGE_LOCK_FIRST 1
#define JUMP_PAGE_LOCK_SECOND 2
#define JUMP_PAGE_LOCK_THIRD 3
uint8_t jump_page_lock = JUMP_PAGE_LOCK_DEFAULT;
#endif
bool mode_mute = 0;
bool mode_play = 0;
bool mute_because_of_playback_type = false;
bool mode_hands_on_unmute = false;
uint32_t mode_held_duration = 0;
uint32_t mode_held_start_time = 0;
uint8_t mode_amiga_index = 0;
uint32_t mode_digital_saturation = 0;
uint8_t mode_digital_bass = 0;
uint8_t mode_digital_smear = 0;
uint8_t mode_digital_jitter = 0;
uint8_t mode_chaos_trembler = 0;
bool dual_leds_holding_mode = false;
bool dual_leds_holding_tap = false;
#define MODE_HOLD_DURATION_THRESHOLD 300

bool key3_activated = false;
int8_t single_key_on = -1;
uint8_t key3_pressed_keys[3] = {0, 0, 0};

SaveFile *sf;
#ifdef INCLUDE_ZEPTOCORE
LEDS *leds;
LEDText *ledtext;
#endif

#ifdef INCLUDE_MIDI
#define MIDIOUTS 6
MidiOut *midiout[6];
bool midi_input_activated = false;
#endif

// setup some constants for CCs
const uint8_t cc_knobx = 12;
const uint8_t cc_knoby = 13;
const uint8_t cc_knobz = 14;
const uint8_t cc_tempo = 15;
const uint8_t cc_pitch = 16;
const uint8_t cc_volume = 7;
const uint8_t cc_randsequence = 18;
const uint8_t cc_djfilter = 19;
const uint8_t cc_realtime_stretch = 20;
const uint8_t cc_sampleselect = 21;
const uint8_t cc_randtunnel = 22;
const uint8_t cc_quantize = 23;
const uint8_t cc_randjump = 24;
const uint8_t cc_randfx = 25;
const uint8_t cc_randfxbank = 26;
#ifdef INCLUDE_ECTOCORE
// Ectocore fork: the time signature, numbered as WITCHLETS sends it since
// 0.29.0 (lib/break_bar.h): top number, bottom number, grouping. CC 85 comes
// last and applies the three.
const uint8_t cc_fork_bar_beats = 85;
const uint8_t cc_fork_bar_unit = 86;
const uint8_t cc_fork_bar_groups = 87;
// bars per protected downbeat (0.15.0; CC 86 before 0.29.0)
const uint8_t cc_fork_bar_phrase = 88;
// Ectocore fork (0.19.0): bank and sample in one message. Value = bank x 16
// + sample: CC 89 for banks 1-8, CC 90 for banks 9-16 (a CC value is 7
// bits, 0-127, so one CC reaches 8 banks of 16).
const uint8_t cc_fork_select_lo = 89;
const uint8_t cc_fork_select_hi = 90;
// Ectocore fork (0.28.0): mute the slices, the loop runs on underneath
// (lib/slice_mute.h). At 1-4 it is the bar of the phrase instead (0.29.0,
// lib/midi_bar.h)
const uint8_t cc_fork_slice_mute = 102;
#endif

bool toggle_chain_play = false;
bool toggle_chain_rec = false;

int16_t dub_step_break = -1;
uint16_t dub_step_divider = 0;
uint8_t dub_step_beat = 0;

uint8_t global_brightness = 50;  // 0 - 100
bool global_amen_cv_bipolar = true;
#define AMEN_CV_BEHAVIOR_JUMP 0
#define AMEN_CV_BEHAVIOR_REPEAT 1
#define AMEN_CV_BEHAVIOR_SPLIT 2
uint8_t global_amen_cv_behavior = AMEN_CV_BEHAVIOR_JUMP;
bool global_break_cv_bipolar = true;
bool global_sample_cv_bipolar = true;
#ifdef INCLUDE_ECTOCORE
SampleCVMapping global_sample_cv_mapping = SAMPLE_CV_MAPPING_BANK;
#endif
volatile bool clock_start_stop_sync = false;
bool clock_output_trig = false;
int8_t cv_reset_override = -1;
bool cv_reset_override_active = false;
bool clock_behavior_sync_slice = false;
uint32_t clock_output_trig_time = 0;
bool grimoire_rune_effect[7][16];
uint8_t grimoire_rune = 0;
bool clock_out_do = false;
bool clock_out_ready = false;
volatile uint32_t ecto_trig_out_last = 0;
#ifdef INCLUDE_ECTOCORE
bool ecto_trig_rearm = false;  // the trigger output rises on the next tick
#endif
volatile bool clock_in_do = false;
bool clock_input_absent_zeptocore = false;
bool clock_in_ready = false;
uint8_t clock_in_activator = 0;
int32_t clock_in_beat_total = 0;
#ifdef INCLUDE_ECTOCORE
// Ectocore fork (0.15.1): clock pulses since the clock (or MIDI) started,
// like clock_in_beat_total but not reset every 16 beats under MIDI clock,
// so the clean-downbeat bars (lib/break_bar.h) keep any bar length.
volatile int32_t clock_in_bar_pulses = 0;
// Set by a MIDI stop: the timer skips the flash save of bank/sample on this
// stop (a flash erase while core 1 renders audio can crash the module).
volatile bool ecto_stop_skip_state_save = false;
// Ectocore fork (0.25.2): the timer only asks for the save on a stop; the
// main loop writes it with the audio core parked (fork_state_save_service,
// lib/fork_set_swap.h).
volatile bool ecto_state_save_pending = false;
volatile uint8_t ecto_state_save_bank = 0;
volatile uint8_t ecto_state_save_sample = 0;
// Ectocore fork (0.18.0): MIDI clocks per loop step (a 2 PPQN pulse).
// 12 = normal, 24 = half time, 6 = double time. The default comes from the
// SD card (midi_clock-half, -double or -normal, lib/sdcard_startup.h);
// MODE + MULT halves it (ecto_midi_half). lib/midicallback.h applies a
// change on the sequencer's next bar line (dev/fork-sim/midiclock.py).
// 0.19.0: a bank and sample asked for by CC 89/90, (bank << 8) | sample,
// or -1. The timer switches to it on the next beat 1 (main.c); while
// stopped the CC switches at once. The panel always switches at once.
volatile int16_t ecto_select_pending = -1;
// 0.22.0, sample sets (docs/fork/SETS.md, lib/fork_sets.h): a card with
// sets/001/ ... sets/128/ plays one set (its bank folders) at a time, and
// CC 90 picks the set. The set asked for waits for beat 1 (pending), then
// the bank transition switches to it (request).
volatile bool fork_sets_on = false;
volatile uint8_t fork_set_cur = 0;  // 0-based: set 1 is 0
volatile int16_t fork_set_pending = -1;
volatile int16_t fork_set_request = -1;
// reload the playing set the slow way (a background bank load failed, 0.23.0)
volatile bool fork_set_reload = false;
// reload the playing bank the slow way (a gap-free bank change's background
// load failed, 0.27.0, lib/fork_set_swap.h)
volatile bool fork_bank_reload = false;
uint32_t fork_set_switch_us = 0, fork_set_prepare_us = 0, fork_set_switches = 0;
// power-on indexing of every set (0.24.0, lib/fork_sets.h)
uint16_t fork_sets_found = 0, fork_sets_built = 0, fork_sets_failed = 0;
uint32_t fork_sets_prepare_ms = 0;
volatile uint8_t ecto_midi_clock_div = 12;
volatile bool ecto_midi_half = false;
static inline uint8_t ecto_midi_clock_target(void) {
  return ecto_midi_clock_div * (ecto_midi_half ? 2 : 1);
}
#endif
// Pattern reset requests are separate from ordinary tempo clock edges.
enum {
  VARIABLE_SPLICE_RESET_NONE,
  VARIABLE_SPLICE_RESET_READY,
  VARIABLE_SPLICE_RESET_CLOCK
};
volatile uint8_t variable_splice_reset = VARIABLE_SPLICE_RESET_NONE;
volatile uint32_t clock_in_diff_2x = 0;
volatile uint32_t clock_in_last_time = 0;
uint32_t clock_in_last_last_time = 0;
uint8_t led_text_time = 200;

#include "clock_stop.h"

typedef struct SampleSelection {
  uint8_t bank : 4;    // 0-15
  uint8_t sample : 4;  // 0-15
} SampleSelection;

bool global_knobx_sample_selector = false;
SampleSelection *sample_selection;
uint8_t sample_selection_num = 0;

uint8_t do_update_beat_repeat = 0;
uint8_t beat_start_retrig = 0;
bool do_retrig_at_end_of_phrase = false;

uint8_t savefile_current = 0;
bool savefile_has_data[16];

bool do_stop_playback = false;
bool do_restart_playback = true;
bool playback_stopped = true;
bool playback_restarted = false;
volatile bool audio_callback_in_mute = false;
float latency_factor = 5.6f;
#ifdef INCLUDE_ECTOCORE
// The audio core reads the file latency_factor / 2 blocks (28 ms) ahead of the
// play position, always. A jump made on the moment therefore lands that far
// into its hit (0.33.2, BS-31). 0.34.0, two ways round it:
//   - a jump known in time is published that much early, so that the file is
//     read on from there (PHASE_AHEAD: lib/groove.h, lib/break_rhythm.h);
//   - or the sound begins right at `phase_new` (PHASE_WHOLE). Stutters do, and
//     are published `seek_ahead_ticks()` early instead;
//   - a jump known only on its step (PHASE_ON_STEP: the older AMEN and BREAK, CV
//     into AMEN, a slice button) begins right at its hit as well. It and the
//     steps after it then sound 28 ms after the clock, but whole, until a jump
//     made ahead catches up (`seek_late`, kept by the audio core), or 16 steps
//     in a row go straight on (PHASE_STRAIGHT: the slice after the last one)
//     with nothing on that jumps so (steps_jump, 0.34.1).
// (PHASE_KEEP: the audio core's own, such as the end of a loop.)
enum {
  PHASE_AHEAD = 0,
  PHASE_WHOLE = 1,
  PHASE_ON_STEP = 2,
  PHASE_KEEP = 3,
  PHASE_STRAIGHT = 4
};
int16_t phase_slice_last = -1;  // the timer: the slice of the last step
uint8_t phase_straight = 0;     // and how many steps went straight on
volatile uint8_t phase_how = PHASE_KEEP;
volatile bool seek_late = false;
bool phase_whole_ask = false;  // the timer: PHASE_WHOLE for the next jump
#endif
bool do_calibration_mode = false;
bool mode_amiga = false;
bool mode_toggle_momentary = false;
bool mute_soft = false;

#ifdef INCLUDE_BASS
Bass *bass;
#endif

#ifdef INCLUDE_SINEBASS
WaveBass *wavebass;
#endif

ResonantFilter *resFilter[2];
Gate *audio_gate;
TapTempo *taptempo;
Saturation *saturation;

#define DEBOUNCE_UINT8_LED_BAR 0
#define DEBOUNCE_UINT8_LED_SPIRAL1 1
#define DEBOUNCE_UINT8_LED_WALL 2
#define DEBOUNCE_UINT8_LED_DIAGONAL 3
#define DEBOUNCE_UINT8_LED_RANDOM1 4
#define DEBOUNCE_UINT8_LED_RANDOM2 5
#define DEBOUNCE_UINT8_LED_TRIANGLE 6
#define DEBOUNCE_UINT8_LED_GRIMOIRE 7
#define DEBOUNCE_UINT8_NUM 8
DebounceUint8 *debouncer_uint8[DEBOUNCE_UINT8_NUM];
#ifdef INCLUDE_ZEPTOCORE
DebounceDigits *debouncer_digits;
#endif

bool sdcard_startup_is_starting = false;
volatile bool button_mute = false;
bool trigger_button_mute = false;

// reverb
FV_Reverb *freeverb;
bool freeverb_ready = false;
bool freeverb_inuse = false;

// lfos
int32_t lfo_pan_val = 0;
// TODO: make the lfo pan step adjustable?
int32_t lfo_pan_step = Q16_16_2PI / (96 * 5);
int32_t lfo_tremelo_val = 0;
// TODO: make the lfo tremelo step adjustable?
int32_t lfo_tremelo_step = Q16_16_2PI / (96);

#define ENVELOPE_PITCH_THRESHOLD 0.01

uint16_t global_filter_index = resonantfilter_fc_max;
uint8_t global_filter_lphp = 0;

#ifndef DJ_FILTER
#define DJ_FILTER 0
#endif

static inline void set_global_lpf_cutoff(uint32_t value, uint32_t value_max) {
  if (value_max == 0) {
    value_max = 1;
  }
  if (value > value_max) {
    value = value_max;
  }

  global_filter_index = value * resonantfilter_fc_max / value_max;
  global_filter_lphp = 0;
  for (uint8_t channel = 0; channel < 2; channel++) {
    ResonantFilter_setFilterType(resFilter[channel], global_filter_lphp);
    ResonantFilter_setFc(resFilter[channel], global_filter_index);
  }
}
// pitches derived from supercollider
/*
a=(Tuning.et(24).ratios/4)++(Tuning.et(24).ratios/2)++Tuning.et(24).ratios++[2];
a.do({ arg v;
        v.postln;
});
a.size
*/

// probability_max_values dictates how many out of every note will be activated
bool clock_did_activate = false;
bool beat_did_activate = false;
const uint8_t probability_max_values[16] = {
    // 0 = never
    // 1 = 1/64
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 24, 32, 48,
};
const uint8_t probability_max_values_off[16] = {
    // 0 = never
    // 1 = 1/64
    0, 48, 32, 28, 26, 24, 22, 20, 18, 16, 14, 12, 10, 8, 6, 4,
};
#define PITCH_VAL_MAX 73
#define PITCH_VAL_MID 48
float pitch_vals[PITCH_VAL_MAX] = {
    0.25,
    0.25732555916084,
    0.26486577358976,
    0.27262693316622,
    0.28061551207721,
    0.2888381742179,
    0.29730177875047,
    0.30601338582592,
    0.31498026247343,
    0.32420988866242,
    0.33370996354212,
    0.34348841186409,
    0.35355339059278,
    0.36391329571,
    0.37457676921856,
    0.38555270635132,
    0.39685026299132,
    0.40847886330947,
    0.42044820762598,
    0.43276828050212,
    0.44544935906914,
    0.45850202160122,
    0.47193715633965,
    0.48576597057551,
    0.5,
    0.51465111832169,
    0.52973154717953,
    0.54525386633244,
    0.56123102415443,
    0.5776763484358,
    0.59460355750095,
    0.61202677165183,
    0.62996052494685,
    0.64841977732483,
    0.66741992708425,
    0.68697682372817,
    0.70710678118557,
    0.72782659142,
    0.74915353843713,
    0.77110541270263,
    0.79370052598263,
    0.81695772661895,
    0.84089641525197,
    0.86553656100424,
    0.89089871813828,
    0.91700404320245,
    0.94387431267929,
    0.97153194115102,
    1.0,
    1.0293022366434,
    1.0594630943591,
    1.0905077326649,
    1.1224620483089,
    1.1553526968716,
    1.1892071150019,
    1.2240535433037,
    1.2599210498937,
    1.2968395546497,
    1.3348398541685,
    1.3739536474563,
    1.4142135623711,
    1.45565318284,
    1.4983070768743,
    1.5422108254053,
    1.5874010519653,
    1.6339154532379,
    1.6817928305039,
    1.7310731220085,
    1.7817974362766,
    1.8340080864049,
    1.8877486253586,
    1.943063882302,
    2,
};

// Planned retrig - a controllable stutter effect that transitions
// from specified start values to current values
float planned_retrig_start_vol = 1.0;
float planned_retrig_stop_vol = 1.0;
uint8_t planned_retrig_start_pitch = PITCH_VAL_MID;
uint8_t planned_retrig_stop_pitch = PITCH_VAL_MID;
uint8_t planned_retrig_beat_num = 0;
uint16_t planned_retrig_timer_reset = 96;
uint8_t planned_retrig_rate_divisor = 1;
bool planned_retrig_ready = false;
bool planned_retrig_first = false;
bool fuzz_auto_active = false;
bool fuzz_manual_lock = false;
int16_t planned_retrig_filter_start = 0;
int16_t planned_retrig_filter_stop = 0;
int16_t planned_retrig_filter_restore = 0;
int16_t planned_retrig_filter_change = 0;
bool planned_retrig_filter_active = false;
// Current interpolated values during playback
volatile float planned_retrig_vol = 1.0;
volatile uint8_t planned_retrig_pitch = PITCH_VAL_MID;
float planned_retrig_vol_step = 0;
int8_t planned_retrig_pitch_step = 0;
// Probability multiplier (0-100): 100 = base probability
uint8_t planned_retrig_probability = 0;

#define PLANNED_RETRIG_USE_CURRENT_VOL (-1.0f)
#define PLANNED_RETRIG_USE_CURRENT_PITCH 127

// Initialize planned retrig effect
// start_vol: starting volume (0.0-1.0)
// start_pitch: pitch offset from normal (-24 to +24, 0=normal)
// beat_num: number of retrig beats
// times: retrigs per quarter note (determines speed)
void planned_retrig_do(float start_vol, int8_t start_pitch, uint8_t beat_num,
                       uint8_t times, uint8_t rate_divisor, float end_vol,
                       int8_t end_pitch, uint8_t filter_mode,
                       uint16_t filter_low) {
  if (planned_retrig_ready || beat_num == 0 || times == 0 ||
      rate_divisor == 0) {
    return;  // Already running or invalid params
  }

  if (!sf->do_retrig_volume_ramps) {
    start_vol = 1.0f;
    end_vol = 1.0f;
  }

  planned_retrig_start_vol = start_vol;
  if (end_vol < 0.0f) {
    planned_retrig_stop_vol = retrig_vol;  // Current volume
  } else {
    planned_retrig_stop_vol = end_vol;
  }

  // Convert relative pitch offset to absolute index
  int16_t abs_pitch = PITCH_VAL_MID + start_pitch;
  if (abs_pitch < 0) {
    abs_pitch = 0;
  } else if (abs_pitch > PITCH_VAL_MAX - 1) {
    abs_pitch = PITCH_VAL_MAX - 1;
  }
  planned_retrig_start_pitch = (uint8_t)abs_pitch;
  if (end_pitch == PLANNED_RETRIG_USE_CURRENT_PITCH) {
    planned_retrig_stop_pitch = sf->pitch_val_index;  // Current pitch setting
  } else {
    int16_t abs_stop_pitch = PITCH_VAL_MID + end_pitch;
    if (abs_stop_pitch < 0) {
      abs_stop_pitch = 0;
    } else if (abs_stop_pitch > PITCH_VAL_MAX - 1) {
      abs_stop_pitch = PITCH_VAL_MAX - 1;
    }
    planned_retrig_stop_pitch = (uint8_t)abs_stop_pitch;
  }

  planned_retrig_beat_num = beat_num;
  planned_retrig_rate_divisor = rate_divisor;
  planned_retrig_timer_reset =
      (uint16_t)((96 * planned_retrig_rate_divisor) / times);
  if (planned_retrig_timer_reset == 0) {
    planned_retrig_timer_reset = 1;
  }

  // Calculate interpolation steps
  planned_retrig_vol_step =
      (planned_retrig_stop_vol - planned_retrig_start_vol) /
      (float)planned_retrig_beat_num;
  planned_retrig_pitch_step = (int8_t)((int16_t)planned_retrig_stop_pitch -
                                       (int16_t)planned_retrig_start_pitch) /
                              (int8_t)planned_retrig_beat_num;

  // Initialize current values to start
  planned_retrig_vol = planned_retrig_start_vol;
  planned_retrig_pitch = planned_retrig_start_pitch;

  planned_retrig_first = true;
  planned_retrig_ready = true;

  planned_retrig_filter_active = false;
  if (filter_mode > 0 && global_filter_index > 0) {
    planned_retrig_filter_restore = global_filter_index;
    if (filter_mode == 1) {
      planned_retrig_filter_start = filter_low;
      planned_retrig_filter_stop = planned_retrig_filter_restore;
    } else {
      planned_retrig_filter_start = planned_retrig_filter_restore;
      planned_retrig_filter_stop = filter_low;
    }
    planned_retrig_filter_change =
        (planned_retrig_filter_stop - planned_retrig_filter_start) /
        (int16_t)planned_retrig_beat_num;
    planned_retrig_filter_active = true;
    global_filter_index = planned_retrig_filter_start;
    for (uint8_t channel = 0; channel < 2; channel++) {
      ResonantFilter_setFilterType(resFilter[channel], global_filter_lphp);
      ResonantFilter_setFc(resFilter[channel], global_filter_index);
    }
  }
}

#define MODE_JUMP 0
#define MODE_MASH 1
#define MODE_BASS 2

// ignore boundaries
#define PLAY_NORMAL 0
// starts at splice start and ends at splice stop
#define PLAY_SPLICE_STOP 1
// starts at splice start, and returns to start when reaching splice boundary
#define PLAY_SPLICE_LOOP 2
// starts at splice start and ends at sample boundary
#define PLAY_SAMPLE_STOP 3
// starts at splice start and returns to start when reaching sample boundary
#define PLAY_SAMPLE_LOOP 4

#ifdef INCLUDE_ECTOCORE
#define TRIGGER_MODE_KICK 0
#define TRIGGER_MODE_SNARE 1
#define TRIGGER_MODE_HH 2
#define TRIGGER_MODE_RANDOM 3
uint8_t ectocore_trigger_mode = 0;
uint8_t cv_signals[3] = {MCP_CV_AMEN, MCP_CV_BREAK, MCP_CV_SAMPLE};
uint8_t cv_attenuate[2] = {MCP_ATTEN_AMEN, MCP_ATTEN_BREAK};
#define CV_RESET_NONE -1
#define CV_AMEN 0
#define CV_BREAK 1
#define CV_SAMPLE 2
#define CV_CLOCK 3
bool cv_plugged[3] = {false, false, false};
int8_t cv_beat_current_override = -1;

#define ECTOCORE_CLOCK_NUM_DIVISIONS 7
const uint8_t ectocore_clock_out_divisions[ECTOCORE_CLOCK_NUM_DIVISIONS] = {
    8 / 8, 8 / 4, 8 / 2, 8, 8 * 2, 8 * 4, 8 * 8,
};
uint8_t ectocore_clock_selected_division = 2;
#endif

#ifdef INCLUDE_RGBLED
WS2812 *ws2812;
#endif

#ifdef INCLUDE_ECTOCORE
// 0.31.0: AMEN and BREAK by the phrase play the loop (lib/groove.h), and the
// slice of the last step, for a stutter on it
volatile bool groove_on = false;
uint8_t groove_step_slice = 0;
#endif

uint8_t key_jump_debounce = 0;
bool do_random_jump = false;
bool jump_precedence = false;
uint32_t beat_current_last = 0;

static int64_t variable_splice_ticks(const SampleInfo *sample_info) {
  unsigned slice = sample_info->slice_current;
  int64_t bytes = (int64_t)sample_info->slice_stop[slice] -
                  sample_info->slice_start[slice];
  // Slice offsets are PCM bytes. Both channel count and source rate contribute
  // to their duration; the timer supplies 192 ticks per quarter note.
  double ticks = round(bytes * (double)sample_info->bpm * 192.0 /
                       (88200.0 * (sample_info->num_channels + 1) *
                        (sample_info->oversampling + 1) * 60.0));
  return ticks > 1.0 ? (int64_t)ticks : 1;
}

#ifdef INCLUDE_ECTOCORE
// Steps in the loop the timer counts for this sample (0.17.0): with the
// Amen knob on, the most whole bars that fit (lib/amen_turing.h), so loops
// follow the time signature; otherwise the sample's slices. Timer.
static uint16_t ecto_loop_steps(SampleInfo *si) {
  if (si == NULL || si->slice_num == 0) return 1;
  AmenTuring_meter(si->splice_variable ? 0 : si->splice_trigger, clock_in_do);
  if (amen_turing_level == 0 || random_sequence_length > 0) {
    return si->slice_num;
  }
  return AmenTuring_loop(si->slice_num);
}
#endif

#ifdef INCLUDE_ECTOCORE
// The read-ahead at this tempo, in ticks (192 a beat): how much early a jump
// has to be published. None while the steps sound late anyway.
__attribute__((noinline)) int32_t seek_ahead_ticks(void) {
  return latency_factor > 0 && !seek_late
             ? (int32_t)(latency_factor * (0.5f * SAMPLES_PER_BUFFER * 192 /
                                           (60 * 44100)) *
                             sf->bpm_tempo + 0.5f)
             : 0;
}

// How long before a step what goes with its hit has to change, for a change that
// the audio core takes up with its next block: the read-ahead, 1.25 blocks and a
// tick, as groove_lead() (0.34.1, BS-36). 0 while the steps sound late.
__attribute__((noinline)) int32_t seek_lead_ticks(void) {
  const int32_t ahead = seek_ahead_ticks();
  return ahead > 0 ? ahead + 1 +
                         (int32_t)(1.25f * SAMPLES_PER_BUFFER * 192 / (60 * 44100) *
                                   sf->bpm_tempo + 1)
                   : 0;
}

// Do steps jump on the moment now: the older AMEN or BREAK, CV into AMEN, random
// jumps? Then they stay late, all of them (0.34.1, BS-38). Catching up after 16
// steps straight on moved the loop 28 ms to and fro, many times a minute.
extern uint16_t break_knob_set_point;
static bool steps_jump(void) {
  const uint32_t k = break_knob_set_point;
  return !groove_on && (amen_turing_level > 0 || random_sequence_length > 0 ||
                        probability_of_random_jump > 0 ||
                        (cv_plugged[CV_AMEN] && cv_reset_override != CV_AMEN) ||
                        k * k / 1024 * k / 1024 >= 15);  // (as break_fx_update)
}
#endif

bool do_update_phase_from_beat_current() {
#ifdef INCLUDE_ECTOCORE
  const bool whole = phase_whole_ask;
  phase_whole_ask = false;
#endif
  if (!metadata_ready(sel_bank_cur) || !audio_media_timer_allowed()) return false;
  // printf("[do_update_phase_from_beat_current] beat_current: %d\n",
  //        beat_current);
  // printf_sysex("[global] beat_current: %d\n", beat_current);

  if (do_random_jump) {
    beat_current = random_integer_in_range(0, 15);
    do_random_jump = false;
  }
  uint16_t slice = beat_current;
  if (!jump_precedence) {
    if (random_sequence_length > 0) {
      slice = random_sequence_arr[beat_current % random_sequence_length];
#ifdef INCLUDE_ECTOCORE
    } else if (groove_on) {
      // by the phrase (0.31.0): a stutter repeats the slice it plays; in the
      // slice tunnel and on the way back, the loop's own slices
      if (retrig_beat_num > 0 || planned_retrig_beat_num > 0)
        slice = groove_step_slice;
    } else if (amen_turing_level > 0) {
      // Amen knob: Turing loop of whole bars over the sample's slices. Each
      // pass may mutate it first, at the attenuverter's rate.
      AmenTuring_meter(banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]
                               ->splice_variable
                           ? 0
                           : banks[sel_bank_cur]
                                 ->sample[sel_sample_cur]
                                 .snd[FILEZERO]
                                 ->splice_trigger,
                       clock_in_do);
      AmenTuring_step(
          beat_current,
          banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]->slice_num,
          banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]->slice_type);
      slice = AmenTuring_slice(
          beat_current,
          banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]->slice_num,
          banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]->slice_type);
#endif
    } else if (single_key_on >= 4 && mode_buttons16 == MODE_JUMP) {
      slice = (beat_current / 16) * 16 + (single_key_on - 4);
    }
  }
  if (probability_of_random_jump > 0) {
    if (random_integer_in_range(0, 100) < probability_of_random_jump) {
      beat_current = random_integer_in_range(
          0,
          banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]->slice_num -
              1);
      slice = beat_current;
    }
  }
  beat_current_last = beat_current;
  slice = slice %
          banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]->slice_num;
  beat_current_show = slice;
  banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]->slice_current =
      slice;
  if (banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]->splice_variable) {
    // Only an actual phase publication starts a new variable slice deadline.
    bpm_timer_counter_last = bpm_timer_counter;
  }
  ZV_CALL(zv_trigger(sel_bank_cur, metadata_filename_index(sel_bank_cur,sel_sample_cur), slice));
  if (phase_forward) {
    phase_new = banks[sel_bank_cur]
                    ->sample[sel_sample_cur]
                    .snd[FILEZERO]
                    ->slice_start[slice];
  } else {
    phase_new = banks[sel_bank_cur]
                    ->sample[sel_sample_cur]
                    .snd[FILEZERO]
                    ->slice_stop[slice];
  }
  mute_because_of_playback_type = false;
  CLOCK_DEBUG(CLK_PUBLISH, beat_current, slice, phase_new);
  CL_CALL(cl_phase(beat_current, phase_new));
  AR_CALL(audio_restart_publish_phase(phase_new));
#ifdef INCLUDE_ECTOCORE
  // before phase_change, so the audio side sees both together
  TripletRepeat_published(tripletrepeat);
  {
    const uint16_t n =
        banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]->slice_num;
    const bool on = phase_slice_last >= 0 &&
                    slice == (phase_slice_last + (phase_forward ? 1 : n - 1)) % n;
    phase_straight = !on || whole ? 0 : phase_straight < 16 ? phase_straight + 1 : 16;
    phase_slice_last = slice;
    phase_how = whole ? PHASE_WHOLE
                : on && (!seek_late || (phase_straight > 15 && !steps_jump()))
                    ? PHASE_STRAIGHT
                    : PHASE_ON_STEP;
  }
#endif
#ifdef FORK_JUMP_REPORT
  jump_asked = time_us_32();
#endif
  phase_change = true;
  Gate_reset(audio_gate);
#ifdef INCLUDE_ECTOCORE
  gpio_put(GPIO_LED_TAPTEMPO, beat_total % 2 == 1);
#endif

  // printf("[globals] do_update_phase_from_beat_current: %d, %d %d [%d, %d]\n",
  //        beat_current, slice, phase_new,
  //        banks[sel_bank_cur]
  //            ->sample[sel_sample_cur]
  //            .snd[FILEZERO]
  //            ->slice_start[slice],
  //        banks[sel_bank_cur]
  //            ->sample[sel_sample_cur]
  //            .snd[FILEZERO]
  //            ->slice_stop[slice]);
  jump_precedence = false;
  return true;
}

#ifdef INCLUDE_ECTOCORE
// Drum tag (bit 1 kick, bit 2 snare; 0 if untagged) of slice `slice` of the
// current sample.
uint8_t slice_type_of(int32_t slice) {
  if (!metadata_ready(sel_bank_cur)) return 0;
  SampleInfo *si = banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO];
  if (si == NULL || si->slice_num == 0) return 0;
  return AmenTuring_type(si->slice_type, AmenTuring_wrap(slice, si->slice_num),
                         si->slice_num);
}

// The slice that loop step `step` will play, mapped as
// do_update_phase_from_beat_current maps it (one-off jumps aside).
uint16_t slice_at_step(int32_t step) {
  if (!metadata_ready(sel_bank_cur)) return 0;
  SampleInfo *si = banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO];
  if (si == NULL || si->slice_num == 0) return 0;
  int32_t slice = step;
  if (random_sequence_length > 0) {
    slice = random_sequence_arr[AmenTuring_wrap(step, random_sequence_length)];
  } else if (amen_turing_level > 0 && !groove_on) {
    slice = AmenTuring_slice(step, si->slice_num, si->slice_type);
  }
  return AmenTuring_wrap(slice, si->slice_num);
}

// Drum tag of the slice that loop step `step` will play.
uint8_t slice_type_at_step(int32_t step) {
  if (!metadata_ready(sel_bank_cur)) return 0;
  return slice_type_of(slice_at_step(step));
}

// Publish a jump to `phase` (PCM bytes) inside slice `slice`, as
// do_update_phase_from_beat_current publishes a slice start. For the BREAK
// rhythmic edits (lib/break_rhythm.h), which jump inside slices. Timer.
void phase_publish_at(uint16_t slice, int32_t phase, uint8_t how) {
  if (!metadata_ready(sel_bank_cur) || !audio_media_timer_allowed()) return;
  SampleInfo *si = banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO];
  if (si == NULL || si->slice_num == 0) return;
  slice %= si->slice_num;
  beat_current_show = slice;
  si->slice_current = slice;
  ZV_CALL(zv_trigger(sel_bank_cur,
                     metadata_filename_index(sel_bank_cur, sel_sample_cur),
                     slice));
  phase_new = phase;
  mute_because_of_playback_type = false;
  CL_CALL(cl_phase(beat_current, phase_new));
  AR_CALL(audio_restart_publish_phase(phase_new));
  TripletRepeat_published(tripletrepeat);
#ifdef FORK_JUMP_REPORT
  jump_asked = time_us_32();
#endif
  phase_how = how;
  phase_slice_last = -1;
  phase_change = true;
  Gate_reset(audio_gate);
}
#endif

void key_do_jump_to_slice(int32_t slice, uint8_t sequencer_beat) {
  if(!metadata_ready(sel_bank_cur) || !audio_media_timer_allowed())return;
#ifdef INCLUDE_ZEPTOCORE
  if (clock_in_do && clock_input_absent_zeptocore && clock_in_activator >= 3) {
    // reset beats
    bpm_timer_counter = 0;
    beat_total = 0;
    key_jump_debounce = 0;
    dub_step_break = -1;
    retrig_beat_num = 0;
    beat_current = 0;
    playback_stopped = false;
    clock_in_ready = false;
    clock_in_activator = 0;
    clock_in_do = false;
  }
#endif
  // TODO: [0] should be which sequencer it is on
  if (sequencerhandler[0].recording) {
    Sequencer_add(sf->sequencers[0][sf->sequence_sel[0]], sequencer_beat,
                  bpm_timer_counter);
  }
  key_jump_debounce = 1;
  beat_current = slice;
  retrig_pitch = PITCH_VAL_MID;
  // reset filter
  if (global_filter_index != retrig_filter_original &&
      retrig_filter_original > 0) {
    global_filter_index = retrig_filter_original;
    for (uint8_t channel = 0; channel < 2; channel++) {
      ResonantFilter_setFc(resFilter[channel], global_filter_index);
    }
    retrig_filter_original = 0;
  }
  jump_precedence = true;
  do_update_phase_from_beat_current();
}

void key_do_jump(uint8_t beat) {
  if (beat < 16) {
    // printf("key_do_jump %d\n", beat);
    key_do_jump_to_slice(floor(beat_current / 16) * 16 + beat, beat);
  }
}

#ifdef INCLUDE_ZEPTOCORE
void key_do_physical_jump(uint8_t beat) {
  if (beat < 16) {
    int32_t slice = floor(beat_current / 16) * 16 + beat;
    if (jump_page_lock > JUMP_PAGE_LOCK_DEFAULT) {
      slice = (jump_page_lock - 1) * 16 + beat;
    }
    key_do_jump_to_slice(slice, beat);
  }
}
#endif

void step_sequencer_emit(uint8_t key) {
#if defined(INCLUDE_MIDI) && defined(INCLUDE_ZEPTOCORE)
  // midi out
  MidiOut_on(midiout[3], key, 127);
#endif
  key_do_jump(key);
}
void step_sequencer_stop() {}

uint8_t do_random_sequence(bool on) {
  if (on) {
    uint8_t sequence_length = random_integer_in_range(1, 8) * 2;
    regenerate_random_sequence_arr();
    random_sequence_length = sequence_length;
  } else {
    random_sequence_length = 0;
  }
  return random_sequence_length;
}

void do_random_sequence_len(uint8_t len) {
  regenerate_random_sequence_arr();
  random_sequence_length = len;
}

void update_repeating_timer_to_bpm(float bpm) {
  // calibrated
  // BPM	Beats	Time	  Measured BPM	Difference
  // 90	  160	  106.022	90.54724491	1.006080499
  // 120	96	  47.705	120.7420606	1.006183838
  // 160	160	  59.625	161.0062893	1.006289308
  // 180	160	  53	    181.1320755	1.006289308
  // average difference = 1.006210738
  // 312500 * 1.006210738 = 314441.043
  add_repeating_timer_us(-(round(314441.0f / bpm)), repeating_timer_callback,
                         NULL, &timer);
  // original
  // add_repeating_timer_us(-(round(312500.0f / bpm)), repeating_timer_callback,
  //                        NULL, &timer);
}

void timer_reset() {
  cancel_repeating_timer(&timer);
  do_restart_playback = true;
  timer_step();
  update_repeating_timer_to_bpm(sf->bpm_tempo);
  button_mute = false;
}
#endif
