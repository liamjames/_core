// AMEN and BREAK by the phrase, on the module (Ectocore fork, 0.31.0, a
// test). lib/groove_plan.h decides what a bar plays; this plays it.
//
// The main loop (groove_service in lib/groove_fx.h) has the next phrase written,
// a step at a time, and plans the bar that is playing and the one after it
// (0.33.0: lib/groove_compose.h). The timer plays them (Groove_tick): each jump is
// published a little over one audio block early and that much before its hit,
// as the rhythmic edits do (lib/break_rhythm.h), so hits land on time and
// whole. The sequencer keeps counting its slices, but a step only publishes a
// slice when no jump has been made for it (Groove_step).
//
// The place in the bar is read from the clock every tick: pulses since Start
// (96 ticks each) with the timer between them, or the timer alone. After a
// stutter, a slice tunnel, a new sample or a turned knob the pattern is
// joined again on the next 1/16.
//
// It takes over only while AMEN or BREAK is up and the loop and the meter fit
// (Groove_fits); otherwise AMEN (lib/amen_turing.h) and BREAK
// (lib/break_knob.h) are as in 0.30.0.

#ifndef GROOVE_LIB
#define GROOVE_LIB 1
#ifdef INCLUDE_ECTOCORE

#include "groove_plan.h"

static bool bank_transition_busy(void);  // lib/bank_transition.h

typedef struct {
  // the sample and the meter the map was read for
  uint8_t bank, sample;
  unsigned gen;
  bool mapped, metered;
  uint8_t bar_gen;
  uint8_t amen_gen;       // amen_turing_gen when the form was begun
  uint32_t seed;          // all of the music is drawn from it
  bool anew;              // the form begins again with the bar that plays
  int32_t keep;           // the bar a change of tempo leaves as it is, or -1
  // the timer
  int32_t done;           // ticks: played up to here
  volatile int32_t shift; // ticks from the bar count to the loop
  int32_t shift_at;       // and the tick it was seen at
  int32_t pulse;          // the clock pulse last seen, and the timer then
  int64_t pulse_at;
  volatile bool dirty;    // join the pattern again on the next 1/16
  bool note;              // a BREAK note is sounding
  bool back;              // and it plays backwards
  int32_t last_phase, last_t;  // the last jump, to know where playback is
  volatile int32_t stretch_to;  // where a held note ends, or -1
  volatile int32_t stop_to;     // where a tape stop ends, or -1
  // another loop answers (BREAK's slice tunnel) from and up to these ticks
  // (0.34.0); `visit_to` -1: none
  int32_t visit_from;
  volatile int32_t visit_to;
  // main loop: the effects that are on (255: none)
  uint8_t tone, hold;
  int32_t tone_step;
} Groove;

static Groove groove = {.bank = 255, .stretch_to = -1, .stop_to = -1, .visit_to = -1, .tone = 255,
                        .hold = 255, .keep = -1, .pulse = -1};
static GroovePlan groove_plans[3] = {{.bar = -1}, {.bar = -1}, {.bar = -1}};
static int16_t groove_depth[3];

// Can the loop now playing go by the phrase? Main loop and timer.
static bool Groove_fits(void) {
  if (!metadata_ready(sel_bank_cur)) return false;
  SampleInfo *si = banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO];
  if (si == NULL || si->play_mode != PLAY_NORMAL || playback_stopped ||
      sequencerhandler[0].playing || random_sequence_length > 0 ||
      probability_of_random_jump > 0 || tunneling_is_on > 0 ||
      probability_of_random_tunnel > 0 || only_play_kicks ||
      only_play_snares || sf->fx_active[FX_SCRATCH] ||
      sf->fx_active[FX_REVERSE] || (!phase_forward && !groove.back))
    return false;
  // CV into AMEN picks slices itself
  if (cv_plugged[CV_AMEN] && cv_reset_override != CV_AMEN) return false;
  // on a clock, slices that begin between two pulses are played late
  uint16_t st = si->splice_trigger;
  if (clock_in_do &&
      (clock_in_bar_pulses < 0 || st == 0 || (st % 96 != 0 && 96 % st != 0)))
    return false;
  return true;
}

static inline bool groove_same_sample(void) {
  return groove.mapped && groove.bank == sel_bank_cur &&
         groove.sample == sel_sample_cur && groove.gen == metadata_generation();
}

// Out in a slice tunnel, or just on the way back?
static inline bool groove_away(void) {
  return slice_tunnel_state == SLICE_TUNNEL_PLAYING || slice_tunnel_returning ||
         slice_tunnel_switch_slice >= 0 || slice_switch_at != PHASE_NONE ||
         (sel_sample_cur != groove.sample && sel_sample_next == groove.sample &&
          sel_bank_cur == groove.bank && sel_bank_next == groove.bank);
}

// Ticks since the bars began, or false when not known.
static bool groove_now(int32_t *t) {
  if (!clock_in_do) {
    if (bpm_timer_counter < 0) return false;
    *t = (int32_t)(bpm_timer_counter & 0x7FFFFFFF);
    return true;
  }
  int32_t pulse = clock_in_bar_pulses;
  if (pulse < 0) return false;
  if (pulse != groove.pulse) {
    groove.pulse = pulse;
    groove.pulse_at = bpm_timer_counter;
  }
  int64_t in = bpm_timer_counter - groove.pulse_at;
  if (in < 0) in = 0, groove.pulse_at = bpm_timer_counter;
  if (in > 95) in = 95;  // wait for the pulse
  *t = (int32_t)(((int64_t)pulse * 96 + in) & 0x7FFFFFFF);
  return true;
}

// How long before its hit a jump is published: 1.25 audio blocks and a tick, as
// BreakRhythm_begin, so it is applied in time, and as long as the audio core
// reads the file ahead of the play position (0.33.2, BS-31: 2.8 blocks,
// latency_factor). Without that the piece begins that far into its hit.
static volatile int32_t groove_ahead_q8 = 717;  // blocks; Groove_ready keeps it
static inline int32_t groove_blocks(int32_t q8) {  // in ticks, and one more
  int64_t block_q8 = (int64_t)sf->bpm_tempo * 192 * 256 * SAMPLES_PER_BUFFER /
                     (60 * 44100);
  return (int32_t)((block_q8 * q8 / 256 + 255) >> 8) + 1;
}
static inline int32_t groove_lead(void) { return groove_blocks(320 + groove_ahead_q8); }

static GroovePlan *groove_plan(int32_t bar) {
  for (uint8_t i = 0; i < 3; i++)
    if (groove_plans[i].bar == bar)
      return groove_plans[i].ticks == break_bar_ticks() ? &groove_plans[i]
                                                        : NULL;
  return NULL;
}

static inline int32_t groove_bytes(int32_t ticks) {
  int32_t b = (int32_t)(((int64_t)ticks * groove_map.bpt) >> 8);
  return b - b % groove_map.bpf;
}

// Back to plain playback (the end of a note, or of all this).
static void groove_plain(void) {
  if (groove.back) phase_forward = true;
  groove.back = false;
  if (groove.note) {
    retrig_vol = 1.0f;
    retrig_pitch = PITCH_VAL_MID;
  }
  groove.note = false;
}

// Jump to `phase` in slice `slice` for tick `t`, `lead` ticks early. With
// groove_home, the sample changes back to this loop with it.
static bool groove_home = false;
static void groove_jump(int32_t t, int32_t phase, uint8_t slice, uint8_t pitch,
                        uint8_t level, int32_t lead) {
  bool rev = level & GROOVE_REV;
  if (lead > 0) {
    int32_t b = groove_bytes(lead);
    if (pitch != PITCH_VAL_MID) {
      b = (int32_t)(b * pitch_vals[pitch]);
      b -= b % groove_map.bpf;
    }
    // (before the first slice is the loop's end: the files are padded so)
    phase += rev ? b : -b;
  }
  groove.note = level & GROOVE_NOTE;
  retrig_pitch = pitch;
  retrig_vol = (level & ~GROOVE_FLAGS) / 32.0f;
  if (rev != groove.back) {
    groove.back = rev;
    phase_forward = !rev;
  }
  groove.last_phase = phase;
  groove.last_t = t - lead;
  groove.dirty = false;
  if (groove_home) {
    groove_home = false;
    slice_switch_at = phase;
    fil_current_change = true;
  }
  // (made on the step itself, with no time to read ahead: whole)
  phase_publish_at(slice, phase, lead > 0 ? PHASE_AHEAD : PHASE_ON_STEP);
}

// The loop's own place at tick `t` (this bar or the next: where a bar's last
// slice is cut short, the next starts a slice early).
static int32_t groove_place(int32_t t, uint8_t *slice) {
  int32_t bar = break_bar_ticks(), cut = break_bar_cut_now;
  int32_t skip = cut > 0 ? cut * groove_map.st - bar : 0;
  return groove_phase(t + groove.shift + (t / bar - groove.shift_at / bar) * skip, slice);
}

// The pattern at tick `t`: into *phase and *slice. False inside a BREAK note.
static bool groove_at(int32_t t, int32_t *phase, uint8_t *slice) {
  int32_t bar = break_bar_ticks();
  GroovePlan *pl = groove_plan(t / bar);
  int32_t in = t % bar;
  if (pl == NULL || pl->n == 0) {
    *phase = groove_place(t, slice);
    return true;
  }
  uint8_t i = pl->n - 1;
  while (i > 0 && pl->at[i] > in) i--;
  if (pl->level[i] & GROOVE_NOTE) return false;
  int32_t p = groove_phase(pl->to[i], slice) + groove_bytes(in - pl->at[i]);
  int32_t size = groove_bytes(groove_map.len * GROOVE_16TH);
  if (p >= size) p -= size;
  *phase = p;
  const SampleInfo *si = groove_map.si;
  if (p < si->slice_start[*slice]) *slice = 0;  // (past the loop's end)
  while (*slice + 1 < si->slice_num && p >= si->slice_stop[*slice]) ++*slice;
  return true;
}

// --- to another sample, on time (0.34.0) ------------------------------------
// The sample changes with a jump that is published as early as any other, so its
// first hit is whole. The sequencer's own changes are made on the step, and lose
// the read-ahead (BS-31).

// Are both loops cut alike, so that a place in one is the same in the other?
static bool groove_alike(const SampleInfo *a, const SampleInfo *b) {
  return a != NULL && b != NULL && !b->one_shot && !b->splice_variable &&
         a->slice_num == b->slice_num && a->splice_trigger == b->splice_trigger &&
         a->num_channels == b->num_channels;
}

// To sample `to` of this bank for tick `e`, `lead` ticks early, at the same
// place in the loop (a one-shot: at its start).
static void groove_switch(uint8_t to, int32_t e, int32_t lead) {
  const SampleInfo *nw = banks[sel_bank_cur]->sample[to].snd[FILEZERO];
  uint8_t slice;
  int32_t ph = groove_place(e, &slice);
  if (nw->one_shot) {
    slice_switch_at = nw->slice_start[0];
  } else {
    const SampleInfo *si = groove_map.si;
    // (bytes in the new file for the ticks past, or still before, the slice's
    // start: both have the same ticks in a slice, not always the same bytes)
    int32_t len = nw->slice_stop[slice] - nw->slice_start[slice];
    int32_t in = (int32_t)((int64_t)(ph - si->slice_start[slice]) * len /
                           (si->slice_stop[slice] - si->slice_start[slice])) -
                 (int32_t)((int64_t)lead * len / groove_map.st);
    slice_switch_at = nw->slice_start[slice] + in - in % (2 * (nw->num_channels + 1));
  }
  sel_sample_next = to;
  fil_current_change = true;
  groove_plain();
  // (the step at `e` has been played; the pattern is joined after it)
  groove.last_phase = slice_switch_at;
  groove.last_t = e - lead;
  groove.dirty = true;
  phase_publish_at(slice, ph, PHASE_AHEAD);
}

// The other loop (or one-shot) that answers, or -1.
static int16_t groove_visit_to(void) {
  uint8_t bank = sel_bank_cur, cur = sel_sample_cur, found[16], n = 0;
  if (realtime_stretch_is_active() || fil_current_change || fil_current_change_force ||
      sel_bank_next != bank || sel_sample_next != cur || bank_transition_busy() ||
      !metadata_ready(bank))
    return -1;
  int16_t shot = slice_tunnel_pick_oneshot(bank, cur);
  if (shot >= 0) return shot;
  for (uint8_t i = 0; i < banks[bank]->num_samples && i < 16; i++)
    if (i != cur && groove_alike(groove_map.si, banks[bank]->sample[i].snd[FILEZERO]))
      found[n++] = i;
  return n ? found[random_integer_in_range(0, n - 1)] : -1;
}

// Timer, every tick. True: the other loop has the sound.
// (only where a slice of the loop begins: the other one has a hit there too)
static bool groove_on_slice(int32_t t) {
  uint8_t slice;
  return groove_place(t, &slice) == groove_map.si->slice_start[slice];
}
static bool groove_visit(int32_t t) {
  if (groove.visit_to < 0) return false;
  int32_t lead = groove_lead(), x = t + lead;
  if (!slice_tunnel_timed) {
    if (x < groove.visit_from) return false;
    int16_t to = -1;
    if (x <= groove.visit_from + GROOVE_16TH / 2 && groove_same_sample() &&
        retrig_beat_num == 0 && planned_retrig_beat_num == 0 &&
        groove_on_slice(groove.visit_from))
      to = groove_visit_to();
    if (to < 0) {
      groove.visit_to = -1;
      return false;
    }
    // a one-shot has nothing before its hit to come in on: as a stutter, it is
    // asked for the read-ahead early and begins right at it
    if (banks[sel_bank_cur]->sample[to].snd[FILEZERO]->one_shot &&
        t < groove.visit_from - seek_ahead_ticks())
      return true;
    slice_tunnel_bank = sel_bank_cur;
    slice_tunnel_original = sel_sample_cur;
    slice_tunnel_target = (uint8_t)to;
    slice_tunnel_oneshot = banks[sel_bank_cur]->sample[to].snd[FILEZERO]->one_shot;
    slice_tunnel_timed = true;
    slice_tunnel_state = SLICE_TUNNEL_PLAYING;
    groove_switch((uint8_t)to, groove.visit_from, lead + groove.visit_from - x);
    return true;
  }
  if (x < groove.visit_to && t >= groove.visit_from - lead - 8) return true;
  // back to the pattern (or the clock began again)
  int32_t e = groove.visit_to;
  bool on_time = x < e + GROOVE_16TH / 2 && x >= e;
  groove.visit_to = -1;
  slice_tunnel_timed = slice_tunnel_oneshot = false;
  // a sample chosen meanwhile wins
  if (sel_bank_next == slice_tunnel_bank && sel_sample_next == slice_tunnel_target &&
      sel_bank_cur == slice_tunnel_bank) {
    uint8_t slice;
    int32_t ph;
    on_time = on_time && groove.mapped && groove.bank == sel_bank_cur &&
              groove.sample == slice_tunnel_original;
    sel_sample_next = slice_tunnel_original;
    if (on_time) {
      // (on the bar line, as it is struck there; or as the pattern has it)
      const GroovePlan *pl = groove_plan(e / break_bar_ticks());
      uint8_t pitch = PITCH_VAL_MID, level = 32;
      if (pl != NULL && pl->n && pl->at[0] == e % break_bar_ticks()) {
        ph = groove_phase(pl->to[0], &slice);
        pitch = pl->pitch[0];
        level = pl->level[0];
      } else if (!groove_at(e, &ph, &slice)) {
        ph = groove_place(e, &slice);
      }
      groove.done = x;
      groove_home = true;
      groove_jump(e, ph, slice, pitch, level, lead + e - x);
    } else {
      fil_current_change = true;
    }
  }
  slice_tunnel_state = SLICE_TUNNEL_IDLE;
  return true;
}

// Something else is about to change the sample on this step (a sample asked
// for over MIDI, on the bar line; an armed slice tunnel): it needs the
// slice's own start.
static inline bool groove_yields(int32_t t) {
  int32_t in = t % break_bar_ticks();
  return ((ecto_select_pending >= 0 || fork_set_pending >= 0) && in == 0 &&
          (clock_in_do || t % groove_map.st == 0)) ||
         (slice_tunnel_state == SLICE_TUNNEL_ARMED && in % groove_map.st == 0);
}

// Timer, for a sequencer step, before it publishes its slice. True: the step
// is played here. `restart`: the first step after Start.
bool Groove_step(const SampleInfo *si, bool restart) {
  if (!groove_on) return false;
  int32_t t;
  bool known = groove_now(&t);
  bool here = known && groove_same_sample() && !groove_away();
  if (here) {
    int32_t loop = groove_map.len * GROOVE_16TH;
    int32_t s = (int32_t)(((int64_t)beat_current * si->splice_trigger - t) % loop);
    groove.shift = s < 0 ? s + loop : s;
    groove.shift_at = t;
  }
  if (!here || do_random_jump || jump_precedence || groove_yields(t) ||
      playback_stopped) {
    // the sequencer publishes the slice; the pattern is joined after it
    groove_plain();
    if (known) groove.done = t;
    groove.dirty = true;
    groove.last_t = -1;
    return false;
  }
  int32_t ph;
  uint8_t slice;
  bool struck = !restart && groove.done >= t && groove.done < t + 192 &&
                (!groove.dirty || (groove.last_t >= 0 &&
                                   groove.last_t >= t - 2 * groove_lead()));
  if (!struck) {
    // no plan yet, or the clock came early: the step's own place now
    int32_t bar = break_bar_ticks();
    GroovePlan *pl = groove_plan(t / bar);
    groove.done = t;
    int8_t at = -1;
    for (uint8_t i = 0; pl != NULL && i < pl->n && pl->at[i] <= t % bar; i++)
      at = (int8_t)i;
    if (at >= 0 && pl->at[at] == t % bar) {
      ph = groove_phase(pl->to[at], &slice);
      groove_jump(t, ph, slice, pl->pitch[at],
                  pl->level[at], 0);
    } else if (groove_at(t, &ph, &slice)) {
      groove_jump(t, ph, slice, PITCH_VAL_MID, 32, 0);
    }
  }
  beat_current_last = beat_current;
  groove_step_slice =
      (uint8_t)(banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]
                    ->slice_current);
  gpio_put(GPIO_LED_TAPTEMPO, beat_total % 2 == 1);
  return true;
}

static void groove_tape_off(void) {
  groove.stop_to = -1;
  sf->fx_active[FX_TAPE_STOP] = false;
  Envelope2_reset(envelope_pitch, BLOCKS_PER_SECOND, 1.0, 1.0, 0.02);
}

// Timer, every tick, after the sequencer.
void Groove_tick(void) {
  if (!groove_on) {
    if (slice_tunnel_timed) groove_visit(INT32_MIN / 2);  // (end it now)
    groove.visit_to = -1;
    if (groove.note || groove.back) groove_plain();
    if (groove.stretch_to >= 0) groove.stretch_to = -1;
    return;
  }
  int32_t t;
  if (!groove_now(&t)) {
    groove.dirty = true;
    return;
  }
  if (groove_visit(t)) return;
  if (!groove_same_sample()) {
    groove.dirty = true;
    return;
  }
  int32_t lead = groove_lead();
  // a held note lets go a block before the next hit is published, so playback
  // is back by then
  if (groove.stretch_to >= 0 && t >= groove.stretch_to - lead - groove_blocks(320)) {
    groove.stretch_to = -1;
    sf->fx_active[FX_TIMESTRETCH] = false;
    break_stretch_done = true;
  }
  // a tape stop lets go a block before the hit it runs into, even when the
  // main loop is busy
  if (groove.stop_to >= 0 && t >= groove.stop_to - lead) groove_tape_off();
  // (on a clock too, past the next pulse: a hit just after it needs its whole
  // lead. `t` waits for the pulse, so it goes no further than that, 0.33.2)
  int32_t x = t + lead;
  if (x < groove.done) {
    if (x > groove.done - 96) return;
    groove.done = x - 1;  // the bars were counted again
    groove.dirty = true;
  } else if (x > groove.done + 192) {
    groove.done = x - 1;
    groove.dirty = true;
  }
  int32_t from = groove.done;
  if (x <= from) return;
  groove.done = x;
  // a stutter, a tunnel, a stretch or a stop has the sound
  if (retrig_beat_num > 0 || planned_retrig_beat_num > 0 || groove_away() ||
      realtime_stretch_is_active() || playback_stopped || !fil_is_open ||
      debounce_quantize > 0 || key_jump_debounce > 0) {
    if (retrig_beat_num > 0 || groove_away()) {
      if (groove.back) phase_forward = true;
      groove.back = groove.note = false;
    }
    groove.dirty = true;
    return;
  }
  int32_t bar = break_bar_ticks();
  // a sample of this bank asked for over MIDI: early too, for the bar line
  if (ecto_select_pending >= 0 && fork_set_pending < 0 && x / bar != from / bar &&
      ecto_select_pending >> 8 == sel_bank_cur && !fil_current_change &&
      sel_bank_next == sel_bank_cur && sel_sample_next == sel_sample_cur) {
    uint8_t to = (uint8_t)(ecto_select_pending & 255);
    if (to == sel_sample_cur) {
      ecto_select_pending = -1;  // (it is on already)
    } else if (to < banks[sel_bank_cur]->num_samples &&
        groove_alike(groove_map.si, banks[sel_bank_cur]->sample[to].snd[FILEZERO])) {
      ecto_select_pending = -1;
      groove_switch(to, x / bar * bar, lead - x % bar);
      return;
    }
  }
  // the last event in (from, x]
  for (int32_t b = x / bar; b >= 0 && b >= (from + 1) / bar; b--) {
    GroovePlan *pl = groove_plan(b);
    if (pl == NULL) continue;
    for (uint8_t i = pl->n; i-- > 0;) {
      int32_t e = b * bar + pl->at[i];
      if (e > x) continue;
      if (e <= from) break;
      // (the next bar's first hit, marked early, gives way with its bar)
      bool first = pl->at[i] >= bar - 20 && !(pl->level[i] & GROOVE_NOTE);
      if (groove_yields(e) || (first && groove_yields((b + 1) * bar))) {
        groove.dirty = true;
        return;
      }
      uint8_t slice;
      int32_t ph = groove_phase(pl->to[i], &slice);
      groove_jump(e, ph, slice, pl->pitch[i], pl->level[i],
                  lead + e - x);
      return;
    }
  }
  // join the pattern again on this 1/8 (0.34.0; on a 1/16 it cut hits short),
  // unless playback is there already
  int32_t grid = groove_map.st % 96 ? GROOVE_16TH : 96;
  if (!groove.dirty || x / grid == from / grid) return;
  int32_t e = x / grid * grid, ph;
  uint8_t slice;
  if (groove_yields(e) || !groove_at(e, &ph, &slice)) return;
  if (groove.last_t >= 0 && !groove.note && e - groove.last_t < 4 * bar) {
    int32_t size = groove_bytes(groove_map.len * GROOVE_16TH);
    int32_t off = groove.last_phase + groove_bytes(e - groove.last_t) - ph;
    off %= size;
    if (off < 0) off += size;
    int32_t near = groove_bytes(1);
    if (off <= near || off >= size - near) {
      groove.dirty = false;
      return;
    }
  }
  groove_jump(e, ph, slice, PITCH_VAL_MID, 32, lead + e - x);
}

// --- planning, main loop ---------------------------------------------------
// Reads the sample and the meter if they changed. False: not by the phrase.
static bool Groove_ready(void) {
  if (!Groove_fits()) return false;
  // (a file negativelatency-N on the card changes it)
  int32_t ahead = latency_factor > 0 ? (int32_t)(latency_factor * 128.0f + 0.5f) : 0;
#ifdef FORK_JUMP_REPORT
  if (jump_report_old) ahead = 0;
#endif
  groove_ahead_q8 = ahead;
  if (!groove_same_sample()) {
    // back in a moment: as before, which for a loop or a bar that cannot be read
    // is not by the phrase (0.34.1, BS-39: it came on, and divided by its length, 0)
    if (groove_away() && groove.mapped)
      return groove_map.len != 0 && groove_map.bar != 0;
    uint32_t irq = save_and_disable_interrupts();
    for (uint8_t i = 0; i < 3; i++) groove_plans[i].bar = -1;
    groove.mapped = false;
    restore_interrupts(irq);
    groove.bank = sel_bank_cur;
    groove.sample = sel_sample_cur;
    groove.gen = metadata_generation();
    groove.metered = false;
    if (!GroovePlan_map(
            banks[groove.bank]->sample[groove.sample].snd[FILEZERO])) {
      groove.mapped = true;  // (read, and not usable)
      return false;
    }
    groove.mapped = true;
  }
  if (groove_map.len == 0) return false;
  bool idea = false;
  if (!groove.metered || groove.bar_gen != break_bar_gen) {
    uint32_t irq = save_and_disable_interrupts();
    for (uint8_t i = 0; i < 3; i++) groove_plans[i].bar = -1;
    restore_interrupts(irq);
    groove.bar_gen = break_bar_gen;
    GroovePlan_meter(groove_work.own);
    groove.metered = true;
    idea = true;
  }
  if (groove_map.bar == 0) return false;
  // (the themes go on when the tempo crosses GROOVE_FAST: the next bar is planned
  // again, with hits that follow each other in the loop more often, or less)
  if (GroovePlan_tempo(sf->bpm_tempo)) {
    int32_t t;
    if (groove_now(&t)) groove.keep = t / break_bar_ticks();
    GroovePlan_meter(groove_work.own);
  }
  if (groove.amen_gen != amen_turing_gen || groove.seed == 0) {
    groove.amen_gen = amen_turing_gen;
    groove.seed = (uint32_t)random_integer_in_range(1, 0x3FFFFFFF);
    idea = true;
  }
  if (idea) groove.anew = true;
  return true;
}

// Phrases in a chapter, as the Amen attenuverter asks; 0: this one again and
// again.
static uint8_t groove_pace(void) {
  int16_t turn = amen_turing_turn;
  return turn < -340 ? 0 : turn <= 170 ? 16 : turn <= 340 ? 8 : turn <= 450 ? 4 : 2;
}

// The phrase `f` must be there now: a new sample, or the bars were counted again.
// About 20 ms at most, and the timer plays on meanwhile. In the middle of a phrase
// (`hurry`) the best of a few versions will do.
static void groove_need(int32_t f, int32_t keep, const GrooveKnobs *k, bool hurry) {
  if (hurry) groove_form.most = 4;
  while (!GrooveForm_step(f, keep, k)) {
  }
  groove_form.most = GROOVE_DRAFTS;
}

// What bar `b` plays, into groove_work; `shift` as groove.shift. Returns a number
// that says what goes into it; `make` false: only that.
static uint32_t groove_bar_source(int32_t b, int32_t shift, const GrooveKnobs *k, bool make) {
  int32_t bar = groove_map.bar, n = groove_map.len;
  int32_t at = (int32_t)((((int64_t)b * bar * GROOVE_16TH + shift) / GROOVE_16TH) % n);
  // (AMEN at 0 stays with the sequencer, wherever that is)
  int32_t own = groove_map.native ? at / bar % groove_map.bars : b % groove_map.bars;
  int32_t phrase = break_bar_base + b;
  if (make) GrooveForm_bar(phrase, k, (uint16_t)own, k->amen ? -1 : at);
  const GroovePhrase *ph = GrooveForm_phrase(phrase >> 2);
  return groove_hash((ph ? ph->seed + ph->draft * 16u + (phrase & 3) : 0), (uint32_t)(k->amen ? k->amen < 8 ? own : 0 : at) | (uint32_t)k->amen << 16);
}

// Plans the bar playing at tick `t` or the next one, if it is missing or no
// longer right. `depth`: BREAK's intensity, -1 off. At most one bar a call.
static void Groove_plan_ahead(int32_t t, int32_t depth, uint16_t slots) {
  int32_t ticks = groove_map.bar * GROOVE_16TH;
  GrooveKnobs k = {amen_turing_level, (int16_t)depth, slots};
  int32_t now = t / ticks, phrase = (break_bar_base + now) >> 2;
  if (groove.anew) {
    groove.anew = false;
    GrooveForm_start(groove.seed, phrase, groove_pace());
  }
  groove_form.pace = groove_pace();
  if (groove.keep != now) groove.keep = -1;
  // where a bar's last slice is cut short, the next starts a slice early
  int32_t cut = break_bar_cut_now;
  int32_t skip = cut > 0 ? cut * groove_map.st - ticks : 0;
  for (int32_t b = now; b <= now + 1; b++) {
    int32_t shift = groove.shift + (b - now) * skip;
    int32_t f = (break_bar_base + b) >> 2;
    uint8_t i;
    if (!GrooveForm_phrase(f)) groove_need(f, phrase, &k, b == now);
    uint32_t key = groove_bar_source(b, shift, &k, false);
    key = groove_hash(key, (uint32_t)slots << 1 | groove_fast);
    // (the first hit of the bar after it, once that is written)
    bool after = GrooveForm_phrase((break_bar_base + b + 1) >> 2) != NULL;
    key ^= after;
    for (i = 0; i < 3 && groove_plans[i].bar != b; i++) {
    }
    if (i < 3 && b == groove.keep) continue;
    if (i < 3 && groove_plans[i].key == key) {
      // BREAK turned: the next bar follows at once, this one a large turn
      int32_t d = depth - groove_depth[i];
      if (d < 0) d = -d;
      if ((depth < 0) == (groove_depth[i] < 0) && d < (b == now ? 24 : 6))
        continue;
    }
    // the 1/16 after this bar, for a note that leads into it
    uint16_t next = (uint16_t)((((int64_t)(b + 1) * ticks + shift + skip) / GROOVE_16TH) % groove_map.len);
    if (after) {
      groove_bar_source(b + 1, shift + skip, &k, true);
      groove_finish();
      next = groove_out.src[0];
    }
    groove_bar_source(b, shift, &k, true);
    // a buffer that holds neither this bar nor the next
    uint8_t w = 0;
    while (w < 2 && (groove_plans[w].bar == now || groove_plans[w].bar == now + 1))
      w++;
    GroovePlan *pl = &groove_plans[w];
    pl->bar = -1;
    GroovePlan_bar(pl, GrooveForm_phrase(f), (uint8_t)((break_bar_base + b) & 3), next, &k,
                   banks[sel_bank_cur]->num_samples > 1);
    pl->key = key;
    groove_depth[w] = (int16_t)depth;
    uint32_t irq = save_and_disable_interrupts();
    if (i < 3) groove_plans[i].bar = -1;
    pl->bar = b;
    if (b == now) groove.dirty = true;
    restore_interrupts(irq);
    return;
  }
  // nothing else to do: the next phrase
  GrooveForm_step(phrase + 1, phrase, &k);
}

// For the LEDs: does 1/16 `i` of the phrase's last bar change with AMEN here?
// 0 no, 1 yes, 2 it becomes a kick. -1: ask AmenTuring_show.
static int8_t Groove_show(uint8_t i) {
  static bool there;
  if (i == 0) {
    int32_t t;
    if (!Groove_ready()) return -1;
    GrooveKnobs k = {amen_turing_level, -1, 0};
    there = !groove.anew && groove_now(&t);
    if (there) {
      int32_t b = t / (groove_map.bar * GROOVE_16TH);
      b += 3 - ((break_bar_base + b) & 3);
      there = GrooveForm_phrase((break_bar_base + b) >> 2) != NULL;
      if (there) groove_bar_source(b, groove.shift, &k, true), groove_finish();
    }
  }
  if (!there || i >= groove_map.bar || groove_out.src[i] == groove_work.own[i]) return 0;
  return groove_kind(groove_out.src[i]) == GROOVE_KICK ? 2 : 1;
}

#endif  // INCLUDE_ECTOCORE
#endif  // GROOVE_LIB
