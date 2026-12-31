uint16_t break_knob_set_point = 0;

uint8_t break_fx_beat_refractory_min_max[32] = {
    4,  16,  // distortion
    4,  16,  // loss
    4,  16,  // bitcrush
    4,  16,  // filter
    16, 32,  // time stretch
#ifdef INCLUDE_ECTOCORE
    8,  16,  // triplet beat repeat (replaces the delay)
#else
    4,  16,  // delay
#endif
    4,  16,  // comb
    4,  8,   // beat repeat
    8,  32,  // reverb
    2,  6,   // autopan
    8,  32,  // pitch down
    8,  32,  // pitch up
    1,  8,   // reverse
    4,  8,   // retrigger no pitch
    8,  16,  // retrigger w/ pitch
    32, 64,  // tapestop
};
uint8_t break_fx_beat_duration_min_max[32] = {
    2, 4,   // distortion
    2, 4,   // loss
    2, 4,   // bitcrush
    4, 8,   // filter
#ifdef INCLUDE_ECTOCORE
    // time stretch: the timer ends it after 1-2 slices on the effect clock;
    // this only needs to outlast that (4-32 here broke the flow for bars)
    3, 4,   // time stretch
#else
    4, 32,  // time stretch
#endif
#ifdef INCLUDE_ECTOCORE
    // triplet beat repeat: the burst times itself (one or two slices); this
    // only sets how long the FX stays flagged on. The delay's 4-96 here kept
    // a single triplet loop going for many bars.
    1, 2,   // triplet beat repeat
#else
    4, 96,  // delay
#endif
    2, 6,   // comb
    1, 4,   // beat repeat
    8, 36,  // reverb
    4, 8,   // autopan
    8, 32,  // pitch down
    8, 32,  // pitch up
    1, 8,   // reverse
    4, 8,   // retrigger no pitch
    4, 12,  // retrigger w/ pitch
    8, 16,  // tape stop
};
uint8_t break_fx_probability_scaling[16] = {
    50,  // distortion
    50,  // loss
    50,  // bitcrush
    50,  // filter
    50,  // time stretch
#ifdef INCLUDE_ECTOCORE
    40,  // triplet beat repeat
#else
    80,  // delay
#endif
    50,  // comb
    40,  // beat repeat
    40,  // reverb
    50,  // autopan
    40,  // pitch down
    30,  // pitch up
    90,  // reverse
    50,  // retirgger no pitch
    30,  // retrigger with pitch,
    10,  // tape sotp
};

uint8_t break_fx_beat_activated[16] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};
uint8_t break_fx_beat_after_activated[16] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

#ifdef INCLUDE_ECTOCORE
// Drum weighting (fork). The slices' drum tags (slice_type: 1 kick, 2 snare,
// 3 both) are read at every step:
//   - a time stretch or tape stop is BREAK_KICK_DIVIDE times less likely to
//     start on a kick slice; a stretch stays one slice if a kick comes next;
//     a BREAK tape stop lets go at once when a kick slice starts;
//   - the beat repeat (which loops what just played) is twice as likely
//     right after a snare slice, the triplet beat repeat (which captures the
//     next slice) twice as likely just before one, and the retriggers (which
//     replay the slice now playing) twice as likely on one;
//   - a retrigger on a slice whose hit is right at its start is usually an
//     extreme one (lib/retrig_extreme.h), lasting one slice, or two if no
//     kick comes next.
#define BREAK_SLICE_KICK 1
#define BREAK_SLICE_SNARE 2
#define BREAK_KICK_DIVIDE 8
uint8_t break_slice_type_prev = 0;
uint8_t break_slice_type_now = 0;
uint8_t break_slice_type_next = 0;
bool break_slice_tight_now = false;

int32_t break_fx_drum_weight(uint8_t effect, int32_t chance) {
  switch (effect) {
    case 4:   // time stretch
    case 15:  // tape stop
      if (break_slice_type_now & BREAK_SLICE_KICK) {
        return chance / BREAK_KICK_DIVIDE;
      }
      break;
    case 5:  // triplet beat repeat
      if (break_slice_type_next & BREAK_SLICE_SNARE) return chance * 2;
      break;
    case 7:  // beat repeat
      if (break_slice_type_prev & BREAK_SLICE_SNARE) return chance * 2;
      break;
    case 13:  // retrigger
    case 14:  // retrigger with pitch
      if (break_slice_type_now & BREAK_SLICE_SNARE) return chance * 2;
      break;
    default:
      break;
  }
  return chance;
}

bool grimoire_rune_is_timestretch_only() {
  if (!grimoire_rune_effect[grimoire_rune][FX_TIMESTRETCH]) {
    return false;
  }
  for (uint8_t effect = 0; effect < 16; effect++) {
    if (effect != FX_TIMESTRETCH && grimoire_rune_effect[grimoire_rune][effect]) {
      return false;
    }
  }
  return true;
}

bool grimoire_rune_timestretch_only_was_active = false;
#endif

// if (random_integer_in_range(1, 2000000) < probability_of_random_retrig) {
//   printf("[ecotocre] random retrigger\n");
//   sf->do_retrig_pitch_changes = (random_integer_in_range(1, 10) < 5);
//   go_retrigger_2key(random_integer_in_range(0, 15),
//                     random_integer_in_range(0, 15));
// }

const uint8_t retrig_timer_dividers[15] = {8, 6, 4, 4, 4, 3, 2, 2,
                                           2, 2, 2, 2, 2, 1, 1};
#ifdef INCLUDE_ECTOCORE
// retrigger rates (divider of an 1/8 note), mild to extreme: 1/8, 1/16,
// 1/16, 1/16T, 1/32, 1/32, 1/32T, 1/64, 1/96, 1/128
static const uint8_t retrig_dividers_by_intensity[10] = {1, 2, 2, 3,  4,
                                                         4, 6, 8, 12, 16};

// ---------------------------------------------------------------------------
// Effect variations (0.9.0). Each effect the BREAK knob fires picks a
// variation when it starts, which sets how its main setting moves from step
// to step:
//   hold   one setting for the whole effect
//   up     a ramp from mild to extreme, one move per step
//   down   a ramp from extreme to mild
//   alt    extreme and mild on alternate steps (rhythmic)
//   steps  a new random setting on every step
// Hold is the most common at 10 o'clock; alternate and random steps are as
// common as the ramps fully right. Each effect uses the variations that suit
// it (break_fx_modulate). The knob's intensity sets the range the setting
// moves in, read on every step, so turning the knob is heard at once.
//
// Durations are skewed (break_skew): the shortest length is the most common
// and the longest the rarest (2-8 slices: 38 % two, 7 % eight, mean 3.9
// against 5 uniform; dev/fork-sim/tone.py).
#define BREAK_MOD_HOLD 0
#define BREAK_MOD_UP 1
#define BREAK_MOD_DOWN 2
#define BREAK_MOD_ALT 3
#define BREAK_MOD_STEPS 4
#define BREAK_MOD(s) (1 << (s))
#define BREAK_MOD_ALL 0x1F
uint8_t break_mod_shape[16];
uint8_t break_mod_len[16];
uint8_t break_mod_level[16];  // the hold variation's setting
uint8_t break_mod_base[16];   // a choice made at the start, per effect
// the pitch effect (10 down, 11 up) that owns the pitch, or 255
uint8_t break_pitch_owner = 255;

// lo..hi, lo the most likely and hi the least: lo + (hi - lo + 1) * u^2
uint8_t break_skew(int32_t lo, int32_t hi) {
  if (hi < lo) hi = lo;
  uint32_t u = (uint32_t)random_integer_in_range(0, 255);
  return (uint8_t)(lo + (((uint32_t)(hi - lo + 1) * u * u) >> 16));
}

// set for one start by lib/groove.h's fills (0.31.0): the effect's length in
// steps (0: its own), and its variation (255: its own)
uint8_t break_fx_len = 0;
uint8_t break_mod_force = 255;

uint8_t break_mod_pick(uint8_t allowed) {
  if (break_mod_force != 255) return break_mod_force;
  int32_t w[5] = {break_lerp(96, 32), 48, 48, break_lerp(24, 72),
                  break_lerp(16, 64)};
  int32_t total = 0;
  for (uint8_t s = 0; s < 5; s++) {
    if (!(allowed & BREAK_MOD(s))) w[s] = 0;
    total += w[s];
  }
  if (total <= 0) return BREAK_MOD_HOLD;
  int32_t r = random_integer_in_range(0, total - 1);
  for (uint8_t s = 0; s < 5; s++) {
    if (r < w[s]) return s;
    r -= w[s];
  }
  return BREAK_MOD_HOLD;
}

// after the effect's duration is set
void break_mod_start(uint8_t effect, uint8_t allowed) {
  break_mod_shape[effect] = break_mod_pick(allowed);
  break_mod_len[effect] = break_fx_beat_activated[effect];
  break_mod_level[effect] = (uint8_t)random_integer_in_range(0, 255);
}

// the effect's step, 0 when it starts
uint8_t break_mod_k(uint8_t effect) {
  int32_t k = (int32_t)break_mod_len[effect] - break_fx_beat_activated[effect];
  if (k < 0) k = 0;
  if (k > 255) k = 255;
  return (uint8_t)k;
}

// 0 (mild) to 255 (extreme) on this step
uint8_t break_mod_value(uint8_t effect) {
  int32_t k = break_mod_k(effect);
  int32_t n = break_mod_len[effect];
  if (k > n - 1) k = n - 1;
  if (k < 0) k = 0;
  switch (break_mod_shape[effect]) {
    case BREAK_MOD_UP:
      return n <= 1 ? 255 : (uint8_t)(k * 255 / (n - 1));
    case BREAK_MOD_DOWN:
      return n <= 1 ? 0 : (uint8_t)(255 - k * 255 / (n - 1));
    case BREAK_MOD_ALT:
      return (k & 1) ? 0 : 255;
    case BREAK_MOD_STEPS:
      return (uint8_t)random_integer_in_range(0, 255);
    default:
      return break_mod_level[effect];
  }
}

static inline int32_t break_mlerp(uint8_t m, int32_t a, int32_t b) {
  return a + (b - a) * m / 255;
}

// one slice (an 1/8 note) in seconds and in audio blocks
float break_slice_seconds(void) {
  float bpm = sf->bpm_tempo;
  if (bpm < 30) bpm = 120;
  return 30.0f / bpm;
}
uint16_t break_slice_blocks(uint8_t quarters) {
  float b = (float)(BLOCKS_PER_SECOND) * break_slice_seconds() * quarters / 4;
  return b < 1 ? 1 : (uint16_t)b;
}

// pitch ratios, mild to extreme: 1, 2, 3, 5, 7 and 12 semitones
static const float break_pitch_down[6] = {0.944f, 0.891f, 0.841f,
                                          0.749f, 0.667f, 0.5f};
static const float break_pitch_up[6] = {1.059f, 1.122f, 1.189f,
                                        1.335f, 1.498f, 2.0f};

void break_pitch_glide(float ratio, float seconds) {
  if (seconds < 0.01f) seconds = 0.01f;
  // FX_REPITCH's param 0 holds the ratio (0.5-2.0) for the tape stop's return
  int32_t p = (int32_t)((ratio - 0.5f) * 170.0f + 0.5f);
  sf->fx_param[FX_REPITCH][0] = (uint8_t)util_clamp(p, 0, 255);
  Envelope2_reset(envelope_pitch, BLOCKS_PER_SECOND,
                  Envelope2_get(envelope_pitch), ratio, seconds);
}

// FX_TAPE_STOP params hold times of 0.15-6 s
uint8_t break_tape_param(float seconds) {
  int32_t p = (int32_t)((seconds - 0.15f) * 255.0f / 5.85f + 0.5f);
  return (uint8_t)util_clamp(p, 0, 255);
}

// time stretch amounts, mild to extreme (times slower)
static const uint8_t break_stretch_amounts[7] = {2, 3, 4, 6, 8, 12, 16};

// Moves the effect's setting for this step (see above). Main loop, when the
// effect starts and on each of its steps.
void break_fx_modulate(uint8_t effect) {
  if (break_fx_beat_activated[effect] == 0) return;
  uint8_t shape = break_mod_shape[effect];
  uint8_t k = break_mod_k(effect);
  switch (effect) {
    case 0: {
      // distortion: drive and mix together; a touch at 10 o'clock (mix
      // 25-63 %, little drive), all fuzz fully right
      if (!fuzz_auto_active) break;  // the volume knob's fuzz is the user's
      uint8_t m = break_mod_value(effect);
      break_tone_fuzz_drive =
          (uint8_t)break_mlerp(m, break_lerp(0, 96), break_lerp(32, 255));
      break_tone_fuzz_mix =
          (uint16_t)break_mlerp(m, break_lerp(64, 160), break_lerp(144, 256));
      break;
    }
    case 1: {
      // loss: the mix; the harsh setting (base 32-128) mixes in less
      uint8_t m = break_mod_value(effect);
      if (break_mod_base[effect] <= 128) {
        break_tone_shaper_mix = (uint16_t)break_mlerp(m, break_lerp(32, 96),
                                                      break_lerp(64, 192));
      } else {
        break_tone_shaper_mix = (uint16_t)break_mlerp(m, break_lerp(48, 128),
                                                      break_lerp(112, 256));
      }
      break;
    }
    case 2: {
      // bitcrush: 13-11 bit at 10 o'clock, down to 4 bit and a sixth of the
      // rate fully right
      uint8_t m = break_mod_value(effect);
      break_tone_crush_bits =
          (uint8_t)break_mlerp(m, break_lerp(3, 7), break_lerp(5, 12));
      break_tone_crush_hold = (uint8_t)break_mlerp(m, 1, break_lerp(1, 6));
      break;
    }
    case 3: {
      // filter: a sweep to a new cutoff, over the first sweep's 1-2 slices,
      // then on each step (hold sweeps once): over a slice for the ramps, half
      // a slice for alternate and random steps (a rhythmic wah)
      if (shape == BREAK_MOD_HOLD && k > 0) break;
      uint8_t m = break_mod_value(effect);
      // lowpass index, open (mild) to closed (extreme)
      int32_t lp = break_mlerp(m, break_lerp(75, 50), break_lerp(40, 12));
      int32_t fc;
      if (global_filter_lphp == 0) {
        // never more open than the filter knob
        fc = lp < global_filter_index ? lp : global_filter_index;
      } else {
        // highpass: the mirror image, never less than the filter knob
        fc = resonantfilter_fc_max - 1 - lp;
        if (fc < global_filter_index) fc = global_filter_index;
      }
      uint8_t quarters = 4;
      if (k == 0) {
        quarters = 4 * break_mod_base[effect];
      } else if (shape == BREAK_MOD_ALT || shape == BREAK_MOD_STEPS) {
        quarters = 2;
      }
      // resonance rises with the knob: q index 0-1 at 10 o'clock, 1-2 fully
      // right, set once per effect
      int8_t q = k == 0 ? (int8_t)break_pick(3, 2) : -1;
      break_sweep_request((int16_t)fc, break_slice_blocks(quarters), q, false);
      break;
    }
    case 4:
      // time stretch: a two-slice stretch can slow down twice as much on its
      // second slice
      if (shape == BREAK_MOD_UP && k == 1 && sf->fx_active[FX_TIMESTRETCH]) {
        uint32_t q8 = realtime_stretch_effect_q8 * 2;
        if (q8 > REALTIME_STRETCH_Q8_MAX) q8 = REALTIME_STRETCH_Q8_MAX;
        realtime_stretch_effect_q8 = q8;
      }
      break;
    case 6:
      // comb: the delays glide to a new pitch on each step (hold keeps them)
      if (shape != BREAK_MOD_HOLD) {
        Comb_retarget(combfilter, break_mod_value(effect));
      }
      break;
    case 7:
      // beat repeat: the accelerating roll halves the loop on each step,
      // keeping the hit at its start (down to about 1/128 at 170 BPM)
      if (shape == BREAK_MOD_UP && k > 0) BeatRepeat_halve(beatrepeat, 512);
      break;
    // 9, the rhythmic edits, vary inside the edit (break_rhythm_arm)
    case 10:
    case 11: {
      // pitch: hold glides to the pitch over a quarter of a slice to three
      // slices (one fully right) and stays; up steps towards it on each step
      // (stairs), down dives and steps back, alternate jumps between it and
      // normal pitch, random steps jumps between pitches
      if (break_pitch_owner != effect || sf->fx_active[FX_TAPE_STOP]) break;
      const float *table =
          effect == 10 ? break_pitch_down : break_pitch_up;
      float r = table[break_mod_base[effect]];
      float s = break_slice_seconds();
      int32_t n = break_mod_len[effect];
      if (n < 1) n = 1;
      float ratio = r;
      float glide = s / 4;
      switch (shape) {
        case BREAK_MOD_UP:
          ratio = 1.0f + (r - 1.0f) * (k + 1) / n;
          break;
        case BREAK_MOD_DOWN:
          ratio = 1.0f + (r - 1.0f) * (n - k) / n;
          break;
        case BREAK_MOD_ALT:
          ratio = (k & 1) ? 1.0f : r;
          glide = 0.03f;
          break;
        case BREAK_MOD_STEPS:
          ratio = table[break_pick(6, 3)];
          glide = 0.04f;
          break;
        default:
          if (k > 0) return;
          glide = s *
                  (float)break_mlerp(break_mod_level[effect], 25,
                                     break_lerp(300, 100)) /
                  100.0f;
          break;
      }
      break_pitch_glide(ratio, glide);
      break;
    }
    case 12:
      // reverse: alternate plays every other step backwards
      if (shape == BREAK_MOD_ALT) {
        sf->fx_active[FX_REVERSE] = !(k & 1);
        update_fx(FX_REVERSE);
      }
      break;
    case 13:
    case 14: {
      // retriggers: up speeds the roll up a rate on each step, down slows it
      if (k == 0 || retrig_x.on || !retrig_ready || retrig_beat_num == 0) {
        break;
      }
      int32_t i = break_mod_base[effect];
      if (shape == BREAK_MOD_UP) {
        i += k;
      } else if (shape == BREAK_MOD_DOWN) {
        i -= k;
      } else {
        break;
      }
      i = util_clamp(i, 0, 9);
      uint8_t divider = retrig_dividers_by_intensity[i];
      retrig_timer_reset = 96 / divider;
      retrig_beat_num = break_fx_beat_activated[effect] * divider;
      break;
    }
    case 15: {
      // tape stop, drag: slows over each even step, snaps back on each odd
      if (shape != BREAK_MOD_ALT) break;
      float base = sf->fx_active[FX_REPITCH]
                       ? 0.5f + sf->fx_param[FX_REPITCH][0] * 1.5f / 255.0f
                       : 1.0f;
      if (k & 1) {
        Envelope2_reset(envelope_pitch, BLOCKS_PER_SECOND,
                        Envelope2_get(envelope_pitch), base, 0.03f);
      } else {
        Envelope2_reset(envelope_pitch, BLOCKS_PER_SECOND,
                        Envelope2_get(envelope_pitch),
                        base * break_lerp(70, 35) / 100.0f,
                        break_slice_seconds());
      }
      break;
    }
    default:
      break;
  }
}
#endif

#ifdef INCLUDE_ECTOCORE
// Rhythmic edits (0.10.0, lib/break_rhythm.h): pick one and its variation.
// At 10 o'clock mostly swings, doubles, skips and ghost notes over a beat or
// two; to the right half time, double speed and regrouping take over and
// the edits run longer. Returns its length in slices, or 0.
static uint8_t break_rhythm_pick_kind(bool ghost_ok) {
  int32_t w[BREAK_RHYTHM_KINDS] = {
      break_lerp(72, 24),                 // swing
      break_lerp(56, 48),                 // double
      break_lerp(40, 40),                 // skip
      ghost_ok ? break_lerp(48, 24) : 0,  // ghost
      break_lerp(16, 40),                 // half
      break_lerp(4, 40),                  // fast
      // regroup; more of them in the bar's own groups (0.30.0)
      break_bar_grouped ? break_lerp(16, 80) : break_lerp(4, 40),
  };
  int32_t total = 0;
  for (uint8_t i = 0; i < BREAK_RHYTHM_KINDS; i++) total += w[i];
  int32_t x = random_integer_in_range(0, total - 1);
  for (uint8_t i = 0; i < BREAK_RHYTHM_KINDS; i++) {
    if (x < w[i]) return i;
    x -= w[i];
  }
  return BREAK_RHYTHM_SWING;
}

uint8_t break_rhythm_arm(void) {
  if (!BreakRhythm_begin()) return 0;
  // a slice in q8 1/16s
  int32_t h = break_rhythm.st * 256 / BREAK_RHYTHM_SIXTEENTH;
  bool ghost_ok = break_rhythm_snare >= 0 &&
                  !(break_slice_type_next & BREAK_SLICE_SNARE);
  uint8_t kind = break_rhythm_pick_kind(ghost_ok);
  int32_t n16 = 2;  // length in 1/16s
  int32_t n16q8 = -1;
  switch (kind) {
    case BREAK_RHYTHM_SWING: {
      // the off-1/16s pushed 15-30 % of a 1/16 at 10 o'clock, 25-45 % fully
      // right, over a beat (up to a bar to the right). The push varies:
      // held, ramping in or out, every other one, or at random.
      n16 = break_skew(2, break_lerp(2, 8)) * 2;
      int32_t d = random_integer_in_range(break_lerp(38, 64),
                                          break_lerp(77, 115));
      uint8_t shape = break_mod_pick(BREAK_MOD_ALL);
      int32_t m = n16 / 2;
      for (int32_t j = 0; j < m; j++) {
        int32_t dj = d;
        if (shape == BREAK_MOD_UP) {
          dj = d * (j + 1) / m;
        } else if (shape == BREAK_MOD_DOWN) {
          dj = d * (m - j) / m;
        } else if (shape == BREAK_MOD_ALT) {
          dj = (j & 1) ? 0 : d;
        } else if (shape == BREAK_MOD_STEPS) {
          dj = random_integer_in_range(d / 3, d);
        }
        if (dj > 0) {
          int32_t t = (2 * j + 1) << 8;
          break_rhythm_add(t, t - dj, 1, 100, -1);
        }
      }
      break;
    }
    case BREAK_RHYTHM_DOUBLE: {
      // the on-1/16 played again on the off-1/16: in every pair, every other
      // pair or at random; further right a 1/32 pair after it
      n16 = break_skew(1, break_lerp(1, 4)) * 2;
      uint8_t shape = break_mod_pick(BREAK_MOD(BREAK_MOD_HOLD) |
                                     BREAK_MOD(BREAK_MOD_ALT) |
                                     BREAK_MOD(BREAK_MOD_STEPS));
      bool dense = break_chance(0, 128);
      for (int32_t j = 0; j + 1 < n16; j += 2) {
        if (shape == BREAK_MOD_ALT && (j & 2)) continue;
        if (shape == BREAK_MOD_STEPS && j > 0 &&
            random_integer_in_range(0, 1)) {
          continue;
        }
        break_rhythm_add((j + 1) << 8, j << 8, 1, 100, -1);
        if (dense) break_rhythm_add(((j + 1) << 8) + 128, j << 8, 1, 100, -1);
      }
      break;
    }
    case BREAK_RHYTHM_SKIP:
      // a 1/16 ahead (the next hit early) or behind (a 1/16 again, then
      // late) until it rejoins
      n16 = break_skew(1, break_lerp(1, 4)) * 2;
      break_rhythm_add(1 << 8, break_chance(160, 128) ? 2 << 8 : 0, 1, 100,
                       -1);
      break;
    case BREAK_RHYTHM_GHOST: {
      // the last snare, quiet, on the off-1/16 or a 1/32 later; further
      // right sometimes a second one a 1/32 after the first
      n16 = 2;
      uint8_t vol = (uint8_t)break_lerp(35, 60);
      int32_t at = break_chance(160, 96) ? 256 : 384;
      break_rhythm_add(at, 0, 1, vol, break_rhythm_snare);
      if (at == 256 && break_chance(0, 128)) {
        break_rhythm_add(384, 0, 1, vol, break_rhythm_snare);
      }
      break;
    }
    case BREAK_RHYTHM_HALF:
      // half time over a beat (two beats further right): from the second
      // 1/16 on, the pattern moves a 1/16 every 1/8
      n16 = break_skew(1, break_lerp(1, 2)) * 4;
      for (int32_t t = 2; t < n16; t += 2) {
        break_rhythm_add(t << 8, (t / 2) << 8, 1, 100, -1);
      }
      break;
    case BREAK_RHYTHM_FAST: {
      // each slice twice at double speed (four times, further right)
      uint8_t w = break_skew(1, break_lerp(1, 2));
      bool four = break_chance(0, 96);
      n16q8 = w * h;
      for (uint8_t k = 0; k < w; k++) {
        int32_t t = k * h;
        uint8_t times = four ? 4 : 2;
        for (uint8_t q = 0; q < times; q++) {
          break_rhythm_add(t + q * h / times, t, 2, 100, -1);
        }
      }
      break;
    }
    default:
      // regroup in the bar's own groups if it holds a three (0.30.0): once,
      // or twice further right. The groups are what it plays, so it may run
      // over their starts, up to the barline.
      if (break_bar_grouped) {
        break_rhythm_max_slices = break_bar_clip_timed(16, 1, false);
        n16q8 = break_rhythm_groups(break_rhythm_max_slices * break_rhythm.st,
                                    break_skew(1, break_lerp(1, 2)));
        if (n16q8 > 0) break;
        n16q8 = -1;
      }
      // else in threes: 3+1 at 10 o'clock, 3+3+2 and 3+3+3+3+4 further right
      n16 = 4 << break_skew(0, break_lerp(1, 2));
      for (int32_t t = 3; t < n16 && t <= 12; t += 3) {
        break_rhythm_add(t << 8, 0, 1, 100, -1);
      }
      break;
  }
  if (n16q8 < 0) n16q8 = n16 << 8;
  return BreakRhythm_finish(kind, n16q8);
}
#endif

void do_do_retrigger(uint8_t effect, bool on, bool pitch_changes) {
#ifdef INCLUDE_ECTOCORE
  // on a slice whose hit is right at its start, an extreme burst: about one
  // in three at 10 o'clock, nearly always fully right
  if (on && retrig_beat_num == 0 && break_slice_tight_now &&
      !break_bar_short(0) &&
      break_chance(RETRIG_X_CHANCE_JUNGLE, RETRIG_X_CHANCE_FULL)) {
    // mostly one slice, two one time in five (0.13.0), never over a kick
    uint8_t slices = (break_slice_type_next & BREAK_SLICE_KICK)
                         ? 1
                         : (break_repeat_slices() > 1 ? 2 : 1);
    slices = break_bar_clip_timed(slices, 0, true);  // clean downbeats (0.14.0)
    if (RetrigExtreme_start(pitch_changes, slices)) return;
  }
  // pitched retriggers bend further per step further right
  retrig_pitch_step_max = (uint16_t)break_lerp(300, 900);
#endif
  // retrigger no pitch
  if (on && retrig_beat_num == 0) {
    sf->do_retrig_pitch_changes = pitch_changes;
    debounce_quantize = 0;
    retrig_first = true;
    retrig_beat_num = break_fx_beat_activated[effect];
#ifdef INCLUDE_ECTOCORE
    // 1/8-1/32 rolls at 10 o'clock, 1/32-1/128 fully right
    uint8_t rate = break_pick(10, 5);
    break_mod_base[effect] = rate;
    uint8_t divider = retrig_dividers_by_intensity[rate];
#else
    uint8_t divider = retrig_timer_dividers[random_integer_in_range(0, 14)];
#endif
    retrig_timer_reset = 96 / divider;
    retrig_beat_num = retrig_beat_num * divider;
    if (retrig_beat_num == 0) {
      retrig_beat_num = 2;
    }
    retrig_vol = 1.0;
    retrig_vol_step = 0;
    if (sf->do_retrig_volume_ramps && random_integer_in_range(0, 100) < 25) {
      retrig_vol = 0.02;
      retrig_vol_step = ((float)random_integer_in_range(15, 50) / 100.0) /
                        ((float)retrig_beat_num);
    }
    if (random_integer_in_range(0, 100) < 50) {
      beat_current = beat_current_last;
    }
    retrig_ready = true;
#ifdef INCLUDE_ECTOCORE
  } else if (!on && retrig_beat_num == BREAK_RHYTHM_HOLD) {
    // a rhythmic edit holds the sequencer, not this retrigger: leave it
#endif
  } else if (!on) {
    retrig_beat_num = 0;
    retrig_ready = false;
    retrig_vol = 1.0;
    retrig_pitch = PITCH_VAL_MID;
  }
}

#ifdef INCLUDE_ECTOCORE
// Effects that hide or move the drum hits under them (stretch, repeats,
// tunnel, edits, reverse, retriggers, tape stop); tone and pitch do not.
// They keep off the starts of groups too (lib/break_bar.h, 0.29.0).
static inline bool break_fx_hides_hits(uint8_t effect) {
  return effect == 4 || effect == 5 || (effect >= 7 && effect <= 9) ||
         effect >= 12;
}
#endif

void break_fx_toggle(uint8_t effect, bool on) {
  // if (effect != 4) {
  //   return;
  // }
  if (on) {
    // set the activation time
    break_fx_beat_activated[effect] =
        random_integer_in_range(break_fx_beat_duration_min_max[effect * 2],
                                break_fx_beat_duration_min_max[effect * 2 + 1]);
#ifdef INCLUDE_ECTOCORE
    // long effects rarer than short ones (0.9.0)
    break_fx_beat_activated[effect] =
        break_skew(break_fx_beat_duration_min_max[effect * 2],
                   break_fx_beat_duration_min_max[effect * 2 + 1]);
    // beat repeat and retriggers (in slices): mostly one slice, rarely
    // more than two (0.13.0, break_repeat_slices). Retriggers keep an extra
    // slice for the slower rolls at 10 o'clock; it is gone by 2 o'clock.
    if (effect == 7) {
      break_fx_beat_activated[effect] = break_repeat_slices();
    } else if (effect == 13 || effect == 14) {
      break_fx_beat_activated[effect] =
          break_repeat_slices() + (break_chance(256, -192) ? 1 : 0);
    }
    // clean downbeats (0.14.0): most effects end at the barline. The time
    // stretch, triplet repeat, slice tunnel and rhythmic edits time
    // themselves and are clipped where they start.
    if (break_fx_len > 0) {
      break_fx_beat_activated[effect] = break_fx_len;
    } else if (effect != 4 && effect != 5 && effect != 8 && effect != 9) {
      break_fx_beat_activated[effect] =
          break_bar_clip_at(break_fx_beat_activated[effect], 0,
                            break_fx_hides_hits(effect));
    }
#endif
    // char fx_string[16];
    // for (uint8_t i = 0; i < 16; i++) {
    //   if (sf->fx_active[i]) {
    //     fx_string[i] = '1';
    //   } else {
    //     fx_string[i] = '0';
    //   }
    // }
    // printf("[break_fx_toggle] %s %d on %d\n", fx_string, effect + 1,
    //        break_fx_beat_activated[effect]);
  } else {
    // set the refractory period
    break_fx_beat_after_activated[effect] = random_integer_in_range(
        break_fx_beat_refractory_min_max[effect * 2],
        break_fx_beat_refractory_min_max[effect * 2 + 1]);
    // char fx_string[16];
    // for (uint8_t i = 0; i < 16; i++) {
    //   if (sf->fx_active[i]) {
    //     fx_string[i] = '1';
    //   } else {
    //     fx_string[i] = '0';
    //   }
    // }
    // printf("[break_fx_toggle] %s %d off %d \n", fx_string, effect + 1,
    //        break_fx_beat_after_activated[effect]);
    // print a string of 0's and 1's for each effect that is on
  }

  switch (effect) {
    case 0:
      // distortion
      if (on) {
        if (!sf->fx_active[FX_FUZZ]) {
#ifdef INCLUDE_ECTOCORE
          break_mod_start(effect, BREAK_MOD_ALL);
          break_fx_modulate(effect);  // sets the drive before it runs
#endif
          sf->fx_active[FX_FUZZ] = true;
          fuzz_auto_active = true;
        }
      } else {
        if (fuzz_auto_active) {
          sf->fx_active[FX_FUZZ] = false;
          fuzz_auto_active = false;
        }
      }
      update_fx(FX_FUZZ);
      break;
    case 1:
      // loss
#ifdef INCLUDE_ECTOCORE
      // the gentler setting (150-255: lifts the loud parts, sinks the quiet)
      // always at 10 o'clock; the harsh one (32-128: crushes the loud parts,
      // lifts the noise) up to half the time fully right
      if (on) {
        uint8_t p0 = break_chance(0, 128) ? random_integer_in_range(32, 128)
                                          : random_integer_in_range(150, 255);
        break_mod_base[effect] = p0;
        break_tone_shaper_p0 = p0;
        break_mod_start(effect, BREAK_MOD_ALL);
        break_fx_modulate(effect);
        break_tone_shaper_on = true;
        sf->fx_active[FX_SHAPER] = true;
      } else {
        sf->fx_active[FX_SHAPER] = false;
        break_tone_shaper_on = false;
      }
#else
      if (on) {
        sf->fx_param[FX_SHAPER][0] = random_integer_in_range(0, 255);
        sf->fx_param[FX_SHAPER][1] = random_integer_in_range(0, 255);
        sf->fx_active[FX_SHAPER] = true;
      } else {
        sf->fx_active[FX_SHAPER] = false;
      }
#endif
      update_fx(FX_SHAPER);
      break;
    case 2:
      // bitcrush
#ifdef INCLUDE_ECTOCORE
      if (on) {
        break_mod_start(effect, BREAK_MOD_ALL);
        break_fx_modulate(effect);
        break_tone_crush_on = true;
        sf->fx_active[FX_BITCRUSH] = true;
      } else {
        sf->fx_active[FX_BITCRUSH] = false;
        break_tone_crush_on = false;
      }
#else
      if (on) {
        sf->fx_param[FX_BITCRUSH][0] = random_integer_in_range(220, 255);
        sf->fx_param[FX_BITCRUSH][1] = random_integer_in_range(210, 255);
        sf->fx_active[FX_BITCRUSH] = true;
      } else {
        sf->fx_active[FX_BITCRUSH] = false;
      }
#endif
      update_fx(FX_BITCRUSH);
      break;
    case 3:
      // filter
#ifdef INCLUDE_ECTOCORE
      // sweeps (lib/break_tone.h) in place of upstream's slow envelope: the
      // first over two slices more often at 10 o'clock, one fully right
      if (on) {
        break_mod_base[effect] = break_chance(160, 64) ? 2 : 1;
        break_mod_start(effect, BREAK_MOD_ALL);
        sf->fx_active[FX_FILTER] = true;
        break_fx_modulate(effect);
      } else {
        // back to the filter knob's cutoff over a slice, then its resonance
        sf->fx_active[FX_FILTER] = false;
        break_sweep_request((int16_t)global_filter_index,
                            break_slice_blocks(4), -1, true);
      }
#else
      if (on) {
        sf->fx_param[FX_FILTER][0] = random_integer_in_range(0, 128);
        sf->fx_param[FX_FILTER][1] = random_integer_in_range(0, 64);
        sf->fx_active[FX_FILTER] = true;
      } else {
        sf->fx_active[FX_FILTER] = false;
      }
      update_fx(FX_FILTER);
#endif
      break;
    case 4:
      // time stretch
      if (on) {
#ifdef INCLUDE_ECTOCORE
        // hard limit: one or two slices, ended by the timer on the clock
        if (!sf->fx_active[FX_TIMESTRETCH]) {
          break_stretch_end = -1;
          break_stretch_skipped = 0;
          // a second slice only if it is not a kick
          break_stretch_slices = (break_slice_type_next & BREAK_SLICE_KICK)
                                     ? 1
                                     : random_integer_in_range(1, 2);
          // and not over a barline, most of the time (0.14.0)
          break_stretch_slices =
              break_bar_clip_timed(break_stretch_slices, 0, true);
          // 2-4x slower at 10 o'clock, 8-16x fully right (0.9.0)
          realtime_stretch_effect_q8 =
              REALTIME_STRETCH_Q8_ONE *
              break_stretch_amounts[break_pick(7, 3)];
          break_mod_start(effect, BREAK_MOD(BREAK_MOD_HOLD) |
                                      BREAK_MOD(BREAK_MOD_UP));
        }
#endif
        sf->fx_active[FX_TIMESTRETCH] = true;
      } else {
#ifdef INCLUDE_ECTOCORE
        break_stretch_slices = 0;
        // other stretches (MIDI) get upstream's 8x
        realtime_stretch_effect_q8 = REALTIME_STRETCH_Q8_EFFECT;
#endif
        sf->fx_active[FX_TIMESTRETCH] = false;
      }
      update_fx(FX_TIMESTRETCH);
      break;
    case 5:
#ifdef INCLUDE_ECTOCORE
      // clock-synced triplet beat repeat (replaces the time-synced delay)
      sf->fx_active[FX_DELAY] = on;
      update_fx(FX_DELAY);
#else
      // time-synced delay
      if (on) {
        uint8_t faster = 1;
        uint32_t duration = 1000;
        if (random_integer_in_range(0, 100) < 25) {
          faster = 2;
        }
        if (sf->bpm_tempo > 140) {
          duration = 30 * 44100 / sf->bpm_tempo / faster;
        }
        for (uint8_t i = 0; i < 4; i++) {
          if (duration > 10000) {
            duration = duration / 2;
          } else {
            break;
          }
        }
        uint8_t feedback = random_integer_in_range(1, 4);
        if (break_fx_beat_activated[effect] > 6) {
          feedback = 2;
        }
        Delay_setFeedback(delay, feedback);
        sf->fx_active[FX_DELAY] = true;
      } else {
        sf->fx_active[FX_DELAY] = false;
      }
      update_fx(FX_DELAY);
#endif
      break;
    case 6:
      // combo
      if (on) {
#ifdef INCLUDE_ECTOCORE
        // wider spreads of pitch and more feedback further right
        sf->fx_param[FX_COMB][0] =
            random_integer_in_range(break_lerp(40, 120), break_lerp(120, 255));
        sf->fx_param[FX_COMB][1] = random_integer_in_range(0, break_lerp(20, 60));
        break_mod_start(effect, BREAK_MOD_ALL);
#else
        sf->fx_param[FX_COMB][0] = random_integer_in_range(0, 120);
        sf->fx_param[FX_COMB][1] = random_integer_in_range(0, 20);
#endif
        sf->fx_active[FX_COMB] = true;
      } else {
        sf->fx_active[FX_COMB] = false;
      }
      update_fx(FX_COMB);
      break;
    case 7:
      // beat repeat
#ifdef INCLUDE_ECTOCORE
      // hold, or an accelerating roll (break_fx_modulate)
      if (on) {
        break_mod_start(effect, BREAK_MOD(BREAK_MOD_HOLD) |
                                    BREAK_MOD(BREAK_MOD_UP));
      }
#endif
      sf->fx_active[FX_BEATREPEAT] = on;
      update_fx(FX_BEATREPEAT);
      break;
    case 8:
      // reverb
      sf->fx_active[FX_EXPAND] = on;
      update_fx(FX_EXPAND);
      break;
    case 9:
#ifdef INCLUDE_ECTOCORE
      // rhythmic edits (0.10.0) in place of the autopan: the edit times
      // itself (lib/break_rhythm.h) and starts on the next slice; the slot
      // stays on until it has ended
      if (on) {
        // clean downbeats (0.14.0): the edit starts on the next slice and
        // mostly ends at the barline
        break_rhythm_max_slices = break_bar_clip_timed(16, 1, true);
        uint8_t slices = break_rhythm_arm();
        break_fx_beat_activated[effect] = slices + 1;
      } else {
        BreakRhythm_cancel();
      }
#else
      // autopan
      sf->fx_active[FX_PAN] = on;
      uint8_t possible_speeds[3] = {2, 4, 8};
      lfo_pan_step =
          Q16_16_2PI / (48 * possible_speeds[random_integer_in_range(0, 2)]);
      update_fx(FX_PAN);
#endif
      break;
#ifdef INCLUDE_ECTOCORE
    case 10:
    case 11:
      // pitch down / up at any tempo (upstream: only 120-180 BPM). Depth:
      // 1-3 semitones at 10 o'clock, a fifth to an octave fully right.
      // break_fx_modulate moves it.
      if (on) {
        if (!sf->fx_active[FX_REPITCH] && break_pitch_owner == 255) {
          break_pitch_owner = effect;
          break_mod_base[effect] = break_pick(6, 3);
          break_mod_start(effect, BREAK_MOD_ALL);
          sf->fx_active[FX_REPITCH] = true;
        }
      } else if (break_pitch_owner == effect) {
        break_pitch_owner = 255;
        sf->fx_active[FX_REPITCH] = false;
        sf->fx_param[FX_REPITCH][0] = 85;  // normal pitch
        if (!sf->fx_active[FX_TAPE_STOP]) {
          // snap back (more often further right) or glide over half a slice
          break_pitch_glide(1.0f, break_chance(64, 192)
                                      ? 0.03f
                                      : break_slice_seconds() / 2);
        }
      }
      break;
#else
    case 10:
      // pitch down
      if (on && !sf->fx_active[FX_REPITCH]) {
        if (sf->bpm_tempo < 180 && sf->bpm_tempo > 120) {
          sf->fx_param[FX_REPITCH][0] = 0;
          sf->fx_param[FX_REPITCH][1] = random_integer_in_range(0, 100);
          sf->fx_active[FX_REPITCH] = on;
          update_fx(FX_REPITCH);
        }
      } else if (!on) {
        sf->fx_active[FX_REPITCH] = on;
        update_fx(FX_REPITCH);
      }
      break;
    case 11:
      // pitch up
      if (on && !sf->fx_active[FX_REPITCH]) {
        if (sf->bpm_tempo < 180 && sf->bpm_tempo > 120) {
          sf->fx_param[FX_REPITCH][0] = 255;
          sf->fx_param[FX_REPITCH][1] = random_integer_in_range(0, 100);
          sf->fx_active[FX_REPITCH] = on;
          update_fx(FX_REPITCH);
        }
      } else if (!on) {
        sf->fx_active[FX_REPITCH] = on;
        update_fx(FX_REPITCH);
      }
      break;
#endif
    case 12:
      // if (retrig_beat_num == 0) {
      // reverse
#ifdef INCLUDE_ECTOCORE
      if (on) {
        break_mod_start(effect, BREAK_MOD(BREAK_MOD_HOLD) |
                                    BREAK_MOD(BREAK_MOD_ALT));
      }
#endif
      sf->fx_active[FX_REVERSE] = on;
      update_fx(FX_REVERSE);
      // }
      break;
    case 13:
      // retrigger
#ifdef INCLUDE_ECTOCORE
      // hold, or a roll that speeds up or slows down a rate per step
      if (on) {
        break_mod_start(effect, BREAK_MOD(BREAK_MOD_HOLD) |
                                    BREAK_MOD(BREAK_MOD_UP) |
                                    BREAK_MOD(BREAK_MOD_DOWN));
      }
#endif
      do_do_retrigger(effect, on, false);
      break;
    case 14:
      // retrigger pitched
#ifdef INCLUDE_ECTOCORE
      if (on) {
        break_mod_start(effect, BREAK_MOD(BREAK_MOD_HOLD) |
                                    BREAK_MOD(BREAK_MOD_UP) |
                                    BREAK_MOD(BREAK_MOD_DOWN));
      }
#endif
      do_do_retrigger(effect, on, true);
      break;
    case 15:
#ifdef INCLUDE_ECTOCORE
      if (on) {
        float s = break_slice_seconds();
        break_mod_start(effect, BREAK_MOD(BREAK_MOD_HOLD) |
                                    BREAK_MOD(BREAK_MOD_ALT));
        if (break_mod_shape[effect] == BREAK_MOD_HOLD) {
          // a full stop: over 4-8 slices at 10 o'clock, 1-2 fully right;
          // then spins back up over a slice or two (more often at
          // 10 o'clock) or snaps back
          sf->fx_param[FX_TAPE_STOP][0] = break_tape_param(
              s * break_skew(break_lerp(4, 1), break_lerp(8, 2)));
          sf->fx_param[FX_TAPE_STOP][1] = break_tape_param(
              break_chance(160, 64) ? s * random_integer_in_range(1, 2)
                                    : 0.15f);
          sf->fx_active[FX_TAPE_STOP] = true;
          update_fx(FX_TAPE_STOP);
        } else {
          // a drag: slows on every other step (break_fx_modulate)
          sf->fx_param[FX_TAPE_STOP][1] = break_tape_param(0.15f);
          sf->fx_active[FX_TAPE_STOP] = true;
        }
      } else {
        sf->fx_active[FX_TAPE_STOP] = false;
        update_fx(FX_TAPE_STOP);
      }
#else
      sf->fx_param[FX_TAPE_STOP][0] = random_integer_in_range(0, 128);
      sf->fx_param[FX_TAPE_STOP][1] = random_integer_in_range(0, 128);
      sf->fx_active[FX_TAPE_STOP] = on;
      update_fx(FX_TAPE_STOP);
#endif
      break;
    default:
      break;
  }
#ifdef INCLUDE_ECTOCORE
  // the effect's first step (distortion, loss, bitcrush and filter have set
  // theirs before they start)
  if (on && effect > 3) break_fx_modulate(effect);
#endif
}

#ifdef INCLUDE_ECTOCORE
void break_fx_clear_queued_effects() {
  for (uint8_t effect = 0; effect < 16; effect++) {
    if (break_fx_beat_activated[effect] > 0) {
      break_fx_toggle(effect, false);
    }
    break_fx_beat_activated[effect] = 0;
    break_fx_beat_after_activated[effect] = 0;
  }
}

void break_fx_force_timestretch_off() {
  sf->fx_active[FX_TIMESTRETCH] = false;
  update_fx(FX_TIMESTRETCH);
}
#endif

#include "groove_fx.h"  // AMEN and BREAK by the phrase (0.31.0)

void break_fx_update() {
#ifdef INCLUDE_ECTOCORE
  bool timestretch_only = grimoire_rune_is_timestretch_only();
  if (timestretch_only) {
    if (!grimoire_rune_timestretch_only_was_active) {
      break_fx_clear_queued_effects();
    }
    break_fx_force_timestretch_off();
    grimoire_rune_timestretch_only_was_active = true;
    groove_service(-1);  // AMEN goes on by the phrase (0.31.0)
    return;
  }
  if (grimoire_rune_timestretch_only_was_active) {
    grimoire_rune_timestretch_only_was_active = false;
    set_realtime_stretch_q8(REALTIME_STRETCH_Q8_ONE);
  }
#endif
#ifdef INCLUDE_ECTOCORE
  if (break_stretch_done) {
    // the timer ended a BREAK time stretch: start its refractory period
    break_stretch_done = false;
    if (break_fx_beat_activated[4] > 0) {
      break_fx_beat_activated[4] = 0;
      break_fx_toggle(4, false);
    } else {
      update_fx(FX_TIMESTRETCH);
    }
  }
#endif
#ifdef INCLUDE_ECTOCORE
  // by the phrase, if the loop and the meter fit (0.31.0). BREAK is off below
  // about 9:30, as below.
  if (groove_service(break_knob_set_point * break_knob_set_point / 1024 *
                                     break_knob_set_point / 1024 < 15 ||
                             debounce_file_change > 0
                         ? -1
                         : break_intensity())) {
    beat_did_activate = false;
    return;
  }
#endif
  if (!beat_did_activate) {
    return;
  }
  beat_did_activate = false;
#ifdef INCLUDE_ECTOCORE
  break_slice_type_prev = break_slice_type_now;
  break_slice_type_now =
      metadata_ready(sel_bank_cur)
          ? slice_type_of(
                banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]
                    ->slice_current)
          : 0;
  break_slice_type_next = slice_type_at_step(beat_current + 1);
  break_slice_tight_now =
      metadata_ready(sel_bank_cur) &&
      slice_is_tight(banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]
                         ->slice_current);
  // the last snare for the rhythmic edits' ghost notes
  BreakRhythm_note_slice(break_slice_type_now & BREAK_SLICE_SNARE,
                         break_slice_tight_now);
  if ((break_slice_type_now & BREAK_SLICE_KICK) &&
      break_fx_beat_activated[15] > 0) {
    // a kick starts: the BREAK tape stop lets go now, and the pitch snaps
    // back so the kick plays at normal speed
    break_fx_beat_activated[15] = 0;
    break_fx_toggle(15, false);
    if (!sf->fx_active[FX_REPITCH]) {
      Envelope2_reset(envelope_pitch, BLOCKS_PER_SECOND, 1.0, 1.0, 0.02);
    }
  }
#endif
  uint16_t break_knob_set_point_scaled =
      (((break_knob_set_point * break_knob_set_point) / 1024) *
       break_knob_set_point) /
      1024;
  // printf("[break_fx_update] %d\n", break_knob_set_point_scaled);
#ifdef INCLUDE_ECTOCORE
  // fills by phrase (0.30.0, lib/break_bar.h), for effects that start on this
  // step and on the next. Model: dev/fork-sim/phrase.py.
  const bool fill[2] = {break_bar_fill(0), break_bar_fill(1)};
  const bool opening[2] = {break_bar_opening(0), break_bar_opening(1)};
#endif
  for (uint8_t effect = 0; effect < 16; effect++) {
#ifdef INCLUDE_ECTOCORE
    // if break_knob is below 15 then turn off all effects.
    // `effect` is a break-fx index (0-15), not an FX_* index, so test the
    // break-fx run counter rather than sf->fx_active[effect].
    if (break_knob_set_point_scaled < 15 || debounce_file_change > 0) {
      if (break_fx_beat_activated[effect] > 0) {
        break_fx_beat_activated[effect] = 0;
        // make the fx repitch turn off faster
        sf->fx_param[FX_REPITCH][1] = 0;
        break_fx_toggle(effect, false);
      }
      continue;
    }
#endif
    // check if the fx is allowed in the grimoire runes
    if (grimoire_rune_effect[grimoire_rune][effect] == false &&
        break_fx_beat_activated[effect] > 0) {
      // turn off if it is activated
      break_fx_beat_activated[effect] = 0;
      break_fx_toggle(effect, false);
      continue;
    }
    if (break_fx_beat_activated[effect] > 0) {
      break_fx_beat_activated[effect]--;
      if (break_fx_beat_activated[effect] == 0) {
        // turn off the fx
        break_fx_toggle(effect, false);
      }
#ifdef INCLUDE_ECTOCORE
      else {
        // the effect's next step (0.9.0)
        break_fx_modulate(effect);
      }
#endif
    } else if (break_fx_beat_after_activated[effect] > 0) {
      // don't allow to be turned on in this refractory period
      break_fx_beat_after_activated[effect]--;
    } else if (grimoire_rune_effect[grimoire_rune][effect] == true) {
      // roll a die to see if the fx is activated
      int32_t chance = (int32_t)break_knob_set_point_scaled *
                       break_fx_probability_scaling[effect] / 1024;
#ifdef INCLUDE_ECTOCORE
      chance = break_fx_drum_weight(effect, chance);
      // clean downbeats (0.14.0): rarely start on the bar's first slice.
      // The triplet repeat, tunnel and rhythmic edits start on the next one.
      const uint8_t first = (effect == 5 || effect == 8 || effect == 9) ? 1 : 0;
      chance =
          break_bar_start_chance(chance, first, break_fx_hides_hits(effect));
      // a stretch or rhythmic edit on a slice cut short by the bar would run
      // over the downbeat (0.29.1)
      if ((effect == 4 || effect == 9) && break_bar_short(first)) chance = 0;
      // pitch up mostly in the breakcore zone: a quarter as likely at
      // 10 o'clock, as before at 2 o'clock, half as likely again fully right
      if (effect == 11) chance = chance * break_lerp(64, 384) / 256;
      // more in the last group of the phrase, less in its first bar
      if (fill[first]) chance = chance * break_lerp(768, 512) / 256;
      if (opening[first] && random_integer_in_range(0, 1)) chance = 0;
#endif
      if ((int32_t)random_integer_in_range(0, 200) < chance) {
        // activate the effect
        break_fx_toggle(effect, true);
      }
    }
  }
}
