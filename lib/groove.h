// AMEN and BREAK by the phrase, on the module (Ectocore fork, 0.31.0, a
// test). lib/groove_plan.h decides what a bar plays; this plays it.
//
// The main loop (groove_service in lib/break_knob.h) plans the bar that is
// playing and the next one. The timer plays them (Groove_tick): each jump is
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

typedef struct {
  // the sample and the meter the map was read for
  uint8_t bank, sample;
  unsigned gen;
  bool mapped, metered;
  uint8_t bar_gen;
  uint8_t amen_gen;       // amen_turing_gen when the idea was made
  uint32_t seed, salt;    // the themes', BREAK's
  GrooveChapter now, was; // the chapter of the next bar, and the one before it
  bool anew;              // the form begins again with the bar that plays
  uint16_t themes;        // written since then
  uint8_t slot, step;     // the theme being written, and how far it is
  bool next;              // it is ready
  uint8_t ids;            // counts themes
  int32_t keep;           // the bar a change of tempo leaves as it is, or -1
  // the timer
  int32_t done;           // ticks: played up to here
  volatile int32_t shift; // ticks from the bar count to the loop
  int32_t pulse;          // the clock pulse last seen, and the timer then
  int64_t pulse_at;
  volatile bool dirty;    // join the pattern again on the next 1/16
  bool note;              // a BREAK note is sounding
  bool back;              // and it plays backwards
  int32_t last_phase, last_t;  // the last jump, to know where playback is
  volatile int32_t stretch_to;  // where a held note ends, or -1
  volatile int32_t stop_to;     // where a tape stop ends, or -1
  // main loop: the effects that are on (255: none)
  uint8_t tone, hold;
  int32_t tone_step;
} Groove;

static Groove groove = {.bank = 255, .stretch_to = -1, .stop_to = -1, .tone = 255,
                        .hold = 255, .keep = -1, .pulse = -1};
static GroovePlan groove_plans[3] = {{.bar = -1}, {.bar = -1}, {.bar = -1}};
static int16_t groove_depth[3];
static uint16_t groove_own_[GROOVE_BAR_MAX], groove_cur[GROOVE_BAR_MAX];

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
         slice_tunnel_switch_slice >= 0;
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

// pre-roll: 1.25 audio blocks and a tick, as BreakRhythm_begin
static inline int32_t groove_lead(void) {
  int64_t block_q8 = (int64_t)sf->bpm_tempo * 192 * 256 * SAMPLES_PER_BUFFER /
                     (60 * 44100);
  return (int32_t)((block_q8 * 5 / 4 + 255) >> 8) + 1;
}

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

// Jump to `phase` in slice `slice` for tick `t`, `lead` ticks early.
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
  phase_publish_at(slice, phase);
}

// The pattern at tick `t`: into *phase and *slice. False inside a BREAK note.
static bool groove_at(int32_t t, int32_t *phase, uint8_t *slice) {
  int32_t bar = break_bar_ticks();
  GroovePlan *pl = groove_plan(t / bar);
  int32_t in = t % bar;
  if (pl == NULL || pl->n == 0) {
    *phase = groove_phase(t + groove.shift, slice);
    return true;
  }
  uint8_t i = pl->n - 1;
  while (i > 0 && pl->at[i] > in) i--;
  if (pl->level[i] & GROOVE_NOTE) return false;
  int32_t p = pl->phase[i] + groove_bytes(in - pl->at[i]);
  int32_t size = groove_bytes(groove_map.len * GROOVE_16TH);
  if (p >= size) p -= size;
  *phase = p;
  *slice = pl->slice[i];
  const SampleInfo *si = groove_map.si;
  while (*slice + 1 < si->slice_num && p >= si->slice_stop[*slice]) ++*slice;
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
      groove_jump(t, pl->phase[at], pl->slice[at], pl->pitch[at],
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
    if (groove.note || groove.back) groove_plain();
    if (groove.stretch_to >= 0) groove.stretch_to = -1;
    return;
  }
  int32_t t;
  if (!groove_now(&t) || !groove_same_sample()) {
    groove.dirty = true;
    return;
  }
  int32_t lead = groove_lead();
  // a held note lets go two blocks before its end, so playback is back when
  // the next hit is published
  if (groove.stretch_to >= 0 && t >= groove.stretch_to - 2 * lead) {
    groove.stretch_to = -1;
    sf->fx_active[FX_TIMESTRETCH] = false;
    break_stretch_done = true;
  }
  // a tape stop lets go a block before the hit it runs into, even when the
  // main loop is busy
  if (groove.stop_to >= 0 && t >= groove.stop_to - lead) groove_tape_off();
  int32_t x = t + lead;
  // never past the next pulse
  if (clock_in_do && x > (groove.pulse + 1) * 96) x = (groove.pulse + 1) * 96;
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
  // the last event in (from, x]
  int32_t bar = break_bar_ticks();
  for (int32_t b = x / bar; b >= 0 && b >= (from + 1) / bar; b--) {
    GroovePlan *pl = groove_plan(b);
    if (pl == NULL) continue;
    for (uint8_t i = pl->n; i-- > 0;) {
      int32_t e = b * bar + pl->at[i];
      if (e > x) continue;
      if (e <= from) break;
      if (groove_yields(e)) {
        groove.dirty = true;
        return;
      }
      groove_jump(e, pl->phase[i], pl->slice[i], pl->pitch[i], pl->level[i],
                  lead + e - x);
      return;
    }
  }
  if (!groove.dirty || x / GROOVE_16TH == from / GROOVE_16TH) return;
  // join the pattern again on this 1/16, unless playback is there already
  int32_t e = x / GROOVE_16TH * GROOVE_16TH, ph;
  uint8_t slice;
  if (groove_yields(e) || !groove_at(e, &ph, &slice)) return;
  if (groove.last_t >= 0 && !groove.note && e - groove.last_t < 4 * bar) {
    int32_t size = groove_bytes(groove_map.len * GROOVE_16TH);
    int32_t off = groove.last_phase + groove_bytes(e - groove.last_t) - ph;
    off %= size;
    if (off < 0) off += size;
    int32_t near = groove_bytes(3);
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
  if (!groove_same_sample()) {
    if (groove_away() && groove.mapped) return true;  // back in a moment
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
    GroovePlan_meter(groove_own_);
    groove.metered = true;
    idea = true;
  }
  if (groove_map.bar == 0) return false;
  if (GroovePlan_tempo(sf->bpm_tempo)) {
    // AMEN's pieces are longer or shorter from the next bar on
    int32_t t;
    if (groove_now(&t)) groove.keep = t / break_bar_ticks();
    GroovePlan_meter(groove_own_);
    idea = true;
  }
  if (groove.amen_gen != amen_turing_gen || groove.seed == 0) {
    groove.amen_gen = amen_turing_gen;
    groove.seed = (uint32_t)random_integer_in_range(1, 0x3FFFFFFF);
    groove.salt = (uint32_t)random_integer_in_range(1, 0x3FFFFFFF);
    idea = true;
  }
  if (idea) {
    // the first theme at once; the others while it plays
    for (uint8_t s = 0; !GroovePlan_theme(&groove_theme[0], NULL, groove.seed, s); s++) {
    }
    groove_theme[0].id = ++groove.ids;
    groove.now = (GrooveChapter){0, 0, 8, (uint8_t)(groove.seed & 127), 0};
    groove.anew = true;
    groove.next = false;
    groove.themes = 1;
    groove.slot = 1, groove.step = 0;
  }
  return true;
}

// Phrases in a chapter, as the Amen attenuverter asks; 0: this one again and
// again.
static uint8_t groove_pace(void) {
  int16_t turn = amen_turing_turn;
  return turn < -340 ? 0 : turn <= 170 ? 8 : turn <= 400 ? 4 : 2;
}

// One bar of the next theme, when there is nothing else to do.
static void groove_compose(int32_t phrase) {
  if (groove.next || phrase < groove.now.at) return;
  GrooveTheme *t = &groove_theme[groove.slot];
  const GrooveTheme *beside = &groove_theme[groove.now.b];
  if (!GroovePlan_theme(t, beside, groove.seed + groove.themes * 40503u, groove.step++)) return;
  t->id = ++groove.ids;
  groove.themes++;
  groove.next = true;
}
// A slot no chapter needs (the first theme keeps its own).
static uint8_t groove_spare(void) {
  uint8_t s = 1;
  while (s == groove.now.a || s == groove.now.b) s++;
  return s;
}

// Does a chapter begin with the phrase `phrase`? Its first theme is the second
// of the one before; the other is new, or now and then the one from the start.
static void groove_turn(int32_t phrase) {
  GrooveChapter *c = &groove.now;
  if (groove.next && c->a == c->b) {  // the second theme of the first chapter
    c->b = groove.slot;
    groove.next = false;
    groove.slot = groove_spare(), groove.step = 0;
    return;
  }
  uint8_t pace = groove_pace();
  if (pace == 0 || !groove.next || phrase - c->at < pace) return;
  groove.was = *c;
  groove_seed(groove.seed + (uint32_t)groove.themes * 7919u + (uint32_t)phrase);
  bool home = c->a != 0 && c->b != 0 && groove_rand(100) < 35;
  c->a = c->b;
  c->b = home ? 0 : groove.slot;
  c->phrases = pace;
  c->form = (uint8_t)groove_rand(128);
  c->at = phrase;
  if (home) return;  // the new one waits
  groove.next = false;
  groove.slot = groove_spare(), groove.step = 0;
}

// What bar `b` plays into groove_cur; `t0` its first tick, `shift` as
// groove.shift. Returns a number that says what went into it.
static uint32_t groove_bar_source(int32_t b, int32_t shift, uint8_t level,
                                  uint8_t *role, GrooveBar *form, bool make) {
  int32_t bar = groove_map.bar, n = groove_map.len;
  int32_t phrase = break_bar_base + b;
  *role = (uint8_t)(phrase & 3);
  const GrooveChapter *c = (phrase >> 2) < groove.now.at ? &groove.was : &groove.now;
  GrooveBar f = GroovePlan_form(c, phrase >> 2, *role, level);
  *form = f;
  // what BREAK goes by, too
  uint32_t way = (uint32_t)f.close << 14 | (uint32_t)f.t->id << 16 | (uint32_t)f.held << 24 |
                 (uint32_t)f.turn << 25;
  int32_t at = (int32_t)((((int64_t)b * bar * GROOVE_16TH + shift) /
                          GROOVE_16TH) % n);
  if (level == 0) {
    if (make)
      for (int32_t p = 0; p < bar; p++) groove_cur[p] = (uint16_t)((at + p) % n);
    return (uint32_t)at | way;
  }
  uint16_t own = (uint16_t)(groove_map.native ? at / bar % groove_map.bars
                                              : b % groove_map.bars);
  if (make) {
    groove_own(own, groove_own_);
    GroovePlan_amen(&f, groove_own_, groove_cur);
  }
  return own | (uint32_t)f.level << 8 | way;
}

// Plans the bar playing at tick `t` or the next one, if it is missing or no
// longer right. `depth`: BREAK's intensity, -1 off. At most one bar a call.
static void Groove_plan_ahead(int32_t t, int32_t depth, uint16_t slots) {
  int32_t ticks = groove_map.bar * GROOVE_16TH;
  uint8_t level = amen_turing_level;
  int32_t now = t / ticks, next = break_bar_base + now + 1;
  if (groove.keep != now) groove.keep = -1;
  if (groove.anew) {
    groove.anew = false;
    groove.now.at = (break_bar_base + now) >> 2;
    groove.was = groove.now;
  } else if (groove.now.at > (next >> 2) + 1) {  // the bars were counted again
    groove.now.at = groove.was.at = next >> 2;
  }
  if ((next & 3) == 0 || groove.now.a == groove.now.b) groove_turn(next >> 2);
  // where a bar's last slice is cut short, the next starts a slice early
  int32_t cut = break_bar_cut_now;
  int32_t skip = cut > 0 ? cut * groove_map.st - ticks : 0;
  for (int32_t b = now; b <= now + 1; b++) {
    int32_t shift = groove.shift + (b - now) * skip;
    uint8_t role, i;
    GrooveBar form;
    uint32_t key = groove_bar_source(b, shift, level, &role, &form, false);
    key = key * 2654435761u ^ (uint32_t)slots << 8 ^ role;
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
    uint8_t next_role;
    groove_bar_source(b + 1, shift + skip, level, &next_role, &form, true);
    uint16_t next = groove_cur[0];
    groove_bar_source(b, shift, level, &role, &form, true);
    // a buffer that holds neither this bar nor the next
    uint8_t w = 0;
    while (w < 2 && (groove_plans[w].bar == now || groove_plans[w].bar == now + 1))
      w++;
    GroovePlan *pl = &groove_plans[w];
    pl->bar = -1;
    GroovePlan_bar(pl, groove_cur, next, &form, depth, slots,
                   banks[sel_bank_cur]->num_samples > 1,
                   groove.salt);
    pl->key = key;
    groove_depth[w] = (int16_t)depth;
    uint32_t irq = save_and_disable_interrupts();
    if (i < 3) groove_plans[i].bar = -1;
    pl->bar = b;
    if (b == now) groove.dirty = true;
    restore_interrupts(irq);
    return;
  }
  groove_compose((break_bar_base + now) >> 2);
}

// For the LEDs: does 1/16 `i` of the phrase's last bar change with AMEN here?
// 0 no, 1 yes, 2 it becomes a kick. -1: ask AmenTuring_show.
static int8_t Groove_show(uint8_t i) {
  if (i == 0) {
    if (!Groove_ready()) return -1;
    groove_own(3, groove_own_);
    GrooveBar f = {&groove_theme[groove.now.a], amen_turing_level, 3, 0, false, 0, 0, 0};
    GroovePlan_amen(&f, groove_own_, groove_cur);
  }
  if (i >= groove_map.bar || groove_cur[i] == groove_own_[i]) return 0;
  return groove_kind(groove_cur[i]) == GROOVE_KICK ? 2 : 1;
}

#endif  // INCLUDE_ECTOCORE
#endif  // GROOVE_LIB
