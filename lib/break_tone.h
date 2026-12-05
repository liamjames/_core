// BREAK tone effects (Ectocore fork, 0.9.0). See docs/fork/DESIGN.md.
//
// The BREAK knob's distortion, loss and bitcrush, and its filter sweeps.
// break_knob.h sets the levels below on every step (from the knob's
// intensity and the effect's variation, see break_fx_modulate); the audio
// callback reads them.
//
// - Distortion and loss mix the effect with the dry signal and level it to
//   the dry loudness (dev/fork-sim/tone.py measured the gains), so at
//   10 o'clock they colour the break rather than replace it.
// - The bitcrush holds whole frames, so stereo channels never bleed into
//   each other (upstream held single values, which on interleaved stereo
//   copied the left channel into the right).
// - The filter sweep moves the cutoff a little every block, so it can sweep
//   over one or two slices (upstream moved one note per block at most) and
//   sets the resonance for the sweep.
//
// The effects run on source values per playback head (process_source_fx)
// and keep no state between blocks, so running them once per head is safe.

#ifndef BREAK_TONE_LIB
#define BREAK_TONE_LIB 1
#ifdef INCLUDE_ECTOCORE

// set by break_knob.h when the BREAK knob turned the effect on; otherwise
// the upstream effect runs with sf->fx_param
volatile bool break_tone_shaper_on = false;
volatile bool break_tone_crush_on = false;

// distortion: drive 0..255, mix 0..256 (256 all wet)
volatile uint8_t break_tone_fuzz_drive = 0;
volatile uint16_t break_tone_fuzz_mix = 256;
// loss: the shaper's setting (as FX_SHAPER param 0), mix 0..256
volatile uint8_t break_tone_shaper_p0 = 200;
volatile uint16_t break_tone_shaper_mix = 256;
// bitcrush: frames held (1..8), low bits dropped (0..12)
volatile uint8_t break_tone_crush_hold = 1;
volatile uint8_t break_tone_crush_bits = 4;

// Wet gains (q8) that bring the effect back to the dry loudness on the test
// break: the fuzz by drive (every 32), the shaper by its setting (every 16).
// From dev/fork-sim/tone.py.
static const uint8_t break_tone_fuzz_gain[9] = {126, 87, 78, 74, 72,
                                                70,  69, 68, 68};
static const uint8_t break_tone_shaper_gain[17] = {
    255, 255, 202, 165, 143, 127, 117, 110, 105,
    86,  91,  96,  102, 109, 118, 127, 135};

static inline int32_t break_tone_table(const uint8_t *t, uint32_t x,
                                       uint8_t shift) {
  uint32_t i = x >> shift;
  int32_t f = x & ((1u << shift) - 1);
  return t[i] + (((int32_t)t[i + 1] - t[i]) * f >> shift);
}

static inline int16_t break_tone_mix(int32_t dry, int32_t wet, int32_t mix) {
  return util_clamp(dry + (((wet - dry) * mix) >> 8), -32767, 32767);
}

void __not_in_flash_func(BreakTone_fuzz)(int16_t *values, uint16_t n) {
  int32_t pre = 16 + break_tone_fuzz_drive * 240 / 255;
  int32_t gain = break_tone_table(break_tone_fuzz_gain, break_tone_fuzz_drive, 5);
  int32_t mix = break_tone_fuzz_mix;
  for (uint16_t i = 0; i < n; i++) {
    int32_t d = values[i];
    int32_t v = util_clamp(d * pre / 16, -32767, 32767);
    int32_t w = v >= 0 ? fuzz_samples[v] : -fuzz_samples[-v];
    values[i] = break_tone_mix(d, (w * gain) >> 8, mix);
  }
}

void __not_in_flash_func(BreakTone_shaper)(int16_t *values, uint16_t n) {
  uint8_t p0 = break_tone_shaper_p0;
  // above 128: compress over the threshold, expand under it; otherwise the
  // other way round (as upstream's two shapers)
  bool over = p0 > 128;
  int32_t threshold = over ? (p0 - 128) << 6 : p0 << 6;
  int32_t gain = break_tone_table(break_tone_shaper_gain, p0, 4);
  int32_t mix = break_tone_shaper_mix;
  for (uint16_t i = 0; i < n; i++) {
    int32_t d = values[i];
    int32_t a = d < 0 ? -d : d;
    if (a > 32767) a = 32767;
    int32_t y = ((a > threshold) == over) ? compress_curve_data[a]
                                          : expand_curve_data[a];
    if (d < 0) y = -y;
    values[i] = break_tone_mix(d, (y * gain) >> 8, mix);
  }
}

// ch: values per frame (1 mono, 2 interleaved stereo)
void __not_in_flash_func(BreakTone_crush)(int16_t *values, uint16_t n,
                                          uint8_t ch) {
  uint8_t hold = break_tone_crush_hold;
  uint8_t bits = break_tone_crush_bits;
  if (hold < 1) hold = 1;
  if (ch < 1 || ch > 2) ch = 1;
  int16_t held[2] = {0, 0};
  uint8_t k = 0;
  for (uint16_t i = 0; i + ch <= n; i += ch) {
    if (k == 0) {
      for (uint8_t c = 0; c < ch; c++) {
        held[c] = (int16_t)((values[i + c] >> bits) << bits);
      }
    }
    for (uint8_t c = 0; c < ch; c++) values[i + c] = held[c];
    if (++k >= hold) k = 0;
  }
}

// Filter sweep. The main loop asks for a sweep (break_sweep_request); the
// audio callback starts it on its next block and moves the cutoff once per
// block, linearly in notes, from where the filter is to the target.
volatile bool break_sweep_req = false;
volatile int16_t break_sweep_req_to = 0;
volatile uint16_t break_sweep_req_blocks = 1;
volatile int8_t break_sweep_req_q = -1;     // resonance index to set, or -1
volatile bool break_sweep_req_release = false;  // hand back when done

static int16_t break_sweep_from = 0;
static int16_t break_sweep_to = 0;
static uint16_t break_sweep_t = 0;
static uint16_t break_sweep_n = 0;
static bool break_sweep_active = false;
static bool break_sweep_release = false;

void break_sweep_request(int16_t to, uint16_t blocks, int8_t q, bool release) {
  if (to < 0) to = 0;
  if (to > resonantfilter_fc_max) to = resonantfilter_fc_max;
  if (blocks < 1) blocks = 1;
  break_sweep_req_to = to;
  break_sweep_req_blocks = blocks;
  break_sweep_req_q = q;
  break_sweep_req_release = release;
  break_sweep_req = true;
}

// audio callback, once per block
void __not_in_flash_func(BreakSweep_update)(void) {
  if (break_sweep_req) {
    break_sweep_from = resFilter[0]->fc;
    if (resFilter[0]->passthrough) break_sweep_from = resonantfilter_fc_max;
    break_sweep_to = break_sweep_req_to;
    break_sweep_n = break_sweep_req_blocks;
    break_sweep_t = 0;
    break_sweep_release = break_sweep_req_release;
    if (break_sweep_req_q >= 0) {
      for (uint8_t ch = 0; ch < 2; ch++) {
        ResonantFilter_setQ(resFilter[ch], (uint8_t)break_sweep_req_q);
      }
    }
    // the sweep sets the cutoff every block: let the filter follow it
    resonantfilter_step_max = 12;
    break_sweep_active = true;
    break_sweep_req = false;
  }
  if (!break_sweep_active) return;
  break_sweep_t++;
  int32_t fc = break_sweep_from + (int32_t)(break_sweep_to - break_sweep_from) *
                                      break_sweep_t / break_sweep_n;
  for (uint8_t ch = 0; ch < 2; ch++) {
    ResonantFilter_setFilterType(resFilter[ch], global_filter_lphp);
    ResonantFilter_setFc(resFilter[ch], (uint8_t)fc);
  }
  if (break_sweep_t >= break_sweep_n) {
    break_sweep_active = false;
    if (break_sweep_release) {
      // back where the filter knob left it: normal resonance and speed
      break_sweep_release = false;
      for (uint8_t ch = 0; ch < 2; ch++) ResonantFilter_setQ(resFilter[ch], 0);
      resonantfilter_step_max = 1;
    }
  }
}

#endif  // INCLUDE_ECTOCORE
#endif  // BREAK_TONE_LIB
