// Extreme retriggers (Ectocore fork).
//
// When a BREAK retrigger lands on a "tight" slice (one whose hit is right at
// its start, from the sample's transient data), it is usually replaced by an
// extreme burst that lasts one or two slices and ends on the slice grid:
//
//   - constant: a very fast roll (1/64, 1/96 or as fast as the audio block
//     allows, about 80 per second);
//   - speed up: from 1/32 (or a third of the burst, if shorter) to the
//     fastest rate;
//   - slow down: the same, the other way round.
//
// The pitched retrigger also bends the pitch over the burst (up while
// speeding up, down while slowing down). With volume ramps on, speeding up
// swells in and slowing down fades out.
//
// A slice is replayed from its start, so a hit that comes late in the slice
// would leave the roll stuttering on silence. That is why only tight slices
// get these.
//
// While a burst runs, retrig_beat_num is held at RETRIG_X_HOLD so the
// sequencer stands still (as for any retrigger). At the end it rejoins where
// the pattern would have been.

#ifndef RETRIG_EXTREME_LIB
#define RETRIG_EXTREME_LIB 1
#ifdef INCLUDE_ECTOCORE

#define RETRIG_X_CONSTANT 0
#define RETRIG_X_SPEED_UP 1
#define RETRIG_X_SLOW_DOWN 2
#define RETRIG_X_HOLD 255
// a transient this close to the slice start (ms) makes the slice tight
#define RETRIG_X_TIGHT_MS 6
#define RETRIG_X_TIGHT_BEFORE_MS 2
// on a tight slice, the chance (in 256ths) that a retrigger is extreme, at
// 10 o'clock and fully right on the BREAK knob
#define RETRIG_X_CHANCE_JUNGLE 85
#define RETRIG_X_CHANCE_FULL 243

typedef struct {
  bool on;
  uint8_t kind;
  uint8_t slices;
  int64_t start;          // timer tick where the slice started
  int64_t end;            // timer tick where the burst ends (a slice boundary)
  int32_t from_q8;        // retrigger interval at the start, ticks Q8
  int32_t to_q8;          // retrigger interval at the end, ticks Q8
  int32_t countdown_q8;   // ticks until the next retrigger, Q8
  int16_t pitch_to;       // retrig_pitch index at the end
  uint8_t vol_from;       // retrig_vol at the start, percent
  uint8_t vol_to;         // retrig_vol at the end, percent
} RetrigExtreme;

RetrigExtreme retrig_x = {0};

static inline SampleInfo *retrig_x_sample(void) {
  if (!metadata_ready(sel_bank_cur)) return NULL;
  SampleInfo *si = banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO];
  if (si == NULL || si->slice_num == 0) return NULL;
  return si;
}

// Is the hit of slice `slice` right at its start? Uses the sample's transient
// data (up to SAMPLEINFO_TRANSIENTS_MAX per lane: kick, snare, other); false if
// there is none.
bool slice_is_tight(int32_t slice) {
  SampleInfo *si = retrig_x_sample();
  if (si == NULL || si->transients == NULL) return false;
  int32_t n = si->slice_num;
  slice %= n;
  if (slice < 0) slice += n;
  // slice offsets are PCM bytes, transients are frames / 16
  int32_t start = si->slice_start[slice] / (2 * (si->num_channels + 1));
  int32_t frames_per_ms = 44 * (si->oversampling + 1);
  int32_t lo = -RETRIG_X_TIGHT_BEFORE_MS * frames_per_ms;
  int32_t hi = RETRIG_X_TIGHT_MS * frames_per_ms;
  uint8_t nums[3] = {si->transient_num_1, si->transient_num_2,
                     si->transient_num_3};
  for (uint8_t lane = 0; lane < 3; lane++) {
    const uint16_t *t = si->transients[lane];
    if (t == NULL) continue;
    for (uint8_t j = 0; j < nums[lane] && j < SAMPLEINFO_TRANSIENTS_MAX; j++) {
      if (t[j] == 0) continue;
      int32_t d = (int32_t)t[j] * 16 - start;
      if (d >= lo && d <= hi) return true;
    }
  }
  return false;
}

// slice length in timer ticks
static int64_t retrig_x_slice_ticks(SampleInfo *si) {
  return si->splice_variable ? variable_splice_ticks(si)
                             : (int64_t)si->splice_trigger;
}

// Start a burst over `slices` slices (1 or 2) from the slice now playing.
// Main loop. Returns false if it could not start (then use a normal one).
bool RetrigExtreme_start(bool pitched, uint8_t slices) {
  SampleInfo *si = retrig_x_sample();
  if (si == NULL || retrig_x.on || retrig_beat_num != 0 || !phase_forward) {
    return false;
  }
  int64_t st = retrig_x_slice_ticks(si);
  if (st < 8) return false;
  int64_t now = bpm_timer_counter;
  int64_t start = si->splice_variable ? bpm_timer_counter_last : (now / st) * st;
  if (slices < 1) slices = 1;
  if (slices > 2) slices = 2;
  int64_t end = start + st * slices;
  // too little of the slice left
  if (end - now < st / 2) return false;

  // fastest: 1.25 audio blocks (a phase change takes effect once per block),
  // at least 2 ticks
  int64_t block_q8 = (int64_t)sf->bpm_tempo * 192 * 256 * SAMPLES_PER_BUFFER /
                     (60 * 44100);
  int32_t fast = (int32_t)(block_q8 * 5 / 4);
  if (fast < 2 * 256) fast = 2 * 256;
  // slowest: 1/32 note, at most a third of the burst
  int32_t slow = 24 * 256;
  if (slow > st * slices * 256 / 3) slow = (int32_t)(st * slices * 256 / 3);
  if (slow < fast * 2) slow = fast * 2;

  RetrigExtreme x = {0};
  x.kind = (uint8_t)random_integer_in_range(0, 2);
  // further right on the BREAK knob: the constant roll runs at the fastest
  // rate more often, and pitched bursts bend further
  x.slices = slices;
  x.start = start;
  x.end = end;
  x.pitch_to = PITCH_VAL_MID;
  x.vol_from = 100;
  x.vol_to = 100;
  int16_t bend = (int16_t)random_integer_in_range(
      6, break_lerp(12, 24));  // half-semitones
  switch (x.kind) {
    case RETRIG_X_SPEED_UP:
      x.from_q8 = slow;
      x.to_q8 = fast;
      if (pitched) x.pitch_to = PITCH_VAL_MID + bend;
      if (sf->do_retrig_volume_ramps) x.vol_from = 30;
      break;
    case RETRIG_X_SLOW_DOWN:
      x.from_q8 = fast;
      x.to_q8 = slow;
      if (pitched) x.pitch_to = PITCH_VAL_MID - bend;
      if (sf->do_retrig_volume_ramps) x.vol_to = 35;
      break;
    default: {
      // 1/64 or 1/96 at 10 o'clock, 1/96 or the fastest fully right
      int32_t pick[3] = {12 * 256, 8 * 256, fast};
      int32_t iv = pick[break_pick(3, 2)];
      if (iv < fast) iv = fast;
      x.from_q8 = iv;
      x.to_q8 = iv;
      if (pitched) {
        x.pitch_to = PITCH_VAL_MID +
                     (random_integer_in_range(0, 1) ? bend / 2 : -bend / 2);
      }
      break;
    }
  }
  if (x.pitch_to < 0) x.pitch_to = 0;
  if (x.pitch_to > PITCH_VAL_MAX - 1) x.pitch_to = PITCH_VAL_MAX - 1;
  // first retrigger one interval after the slice began
  // (published the read-ahead early, 0.34.0, to begin right at the hit)
  x.countdown_q8 =
      x.from_q8 - (int32_t)((now - start + seek_ahead_ticks()) * 256);
  x.on = true;
  retrig_vol = x.vol_from / 100.0f;
  retrig_pitch = PITCH_VAL_MID;
  retrig_ready = false;
  retrig_first = false;
  retrig_x = x;
  // the timer only runs the burst once both are set
  retrig_beat_num = RETRIG_X_HOLD;
  return true;
}

// Timer, every tick, before the regular retrigger. Returns true while a burst
// runs (the regular retrigger is then skipped).
bool RetrigExtreme_tick(void) {
  if (!retrig_x.on) return false;
  if (retrig_beat_num != RETRIG_X_HOLD) {
    // something else took over or reset the retrigger
    retrig_x.on = false;
    return false;
  }
  int64_t now = bpm_timer_counter;
  if (now >= retrig_x.end || now < retrig_x.start) {
    retrig_x.on = false;
    retrig_beat_num = 0;
    retrig_ready = false;
    retrig_vol = 1.0;
    retrig_pitch = PITCH_VAL_MID;
    // rejoin: the step after this moves on one slice, the burst covered
    // `slices` (the external clock and stay-in-sync find their own place)
    SampleInfo *si = retrig_x_sample();
    if (si != NULL) {
      if (retrig_x.slices > 1 && !clock_in_do && !sf->stay_in_sync) {
        // in the loop's own length (whole bars with the Amen knob, 0.17.0)
        beat_current =
            (beat_current + retrig_x.slices - 1) % ecto_loop_steps(si);
      }
      if (si->splice_variable) {
        // the retriggers restarted the variable slice deadline: step now
        bpm_timer_counter_last = now - variable_splice_ticks(si);
      }
    }
    return false;
  }
  retrig_x.countdown_q8 -= 256;
  if (retrig_x.countdown_q8 > 0) return true;
  int64_t span = retrig_x.end - retrig_x.start;
  int64_t t = now - retrig_x.start;
  int32_t iv = retrig_x.from_q8 +
               (int32_t)((int64_t)(retrig_x.to_q8 - retrig_x.from_q8) * t / span);
  retrig_x.countdown_q8 += iv;
  if (retrig_x.countdown_q8 <= 0) retrig_x.countdown_q8 = iv;
  retrig_pitch = (uint8_t)(PITCH_VAL_MID +
                           (retrig_x.pitch_to - PITCH_VAL_MID) * t / span);
  int32_t vol = retrig_x.vol_from +
                (int32_t)((retrig_x.vol_to - retrig_x.vol_from) * t / span);
  retrig_vol = vol / 100.0f;
  if (fil_is_open && debounce_quantize == 0) {
    phase_whole_ask = true;
    do_update_phase_from_beat_current();
  }
  return true;
}

#endif  // INCLUDE_ECTOCORE
#endif  // RETRIG_EXTREME_LIB
