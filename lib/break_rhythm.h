// Rhythmic BREAK edits (Ectocore fork, 0.10.0). See docs/fork/DESIGN.md.
//
// The BREAK knob's slot 9 (autopan upstream) fires one of these edits. Each
// replays or moves whole 1/16 notes of the pattern, so every hit plays from
// its start and none is gated or cut short of its 1/16:
//
//   swing    the off-1/16s come late (a push of 15-45 % of a 1/16)
//   double   a 1/16 played twice (at the right, then twice more as 1/32s)
//   skip     the pattern jumps a 1/16 ahead, or drags a 1/16 behind
//   ghost    a quiet echo of the last snare on an off-1/16 (or a 1/32 later)
//   half     half time: the pattern moves at half speed, a 1/16 at a time
//   fast     a slice played twice at double speed (or four times)
//   regroup  the 1/16s regrouped in threes (3+1, 3+3+2, 3+3+3+3+4), or, in
//            a bar that holds a three, in the bar's own groups: 7/8 as 2+2+3
//            gives 2+2+3 1/16s (0.30.0, break_rhythm_groups)
//
// At 10 o'clock nearly all are swings, doubles, skips and ghosts over a
// beat or two; to the right half time, double speed and regrouping take
// over and the edits run longer (up to a bar), long ones rarer than short.
//
// How it runs. break_knob.h arms an edit (break_rhythm_arm, which picks it
// and adds its segments; BreakRhythm_finish builds its jumps). The edit starts on the next slice boundary, right after the timer
// publishes that slice (BreakRhythm_stepped), and then owns playback, as an
// extreme retrigger does: retrig_beat_num is held at BREAK_RHYTHM_HOLD so the
// sequencer stands still, and the timer publishes the edit's jumps
// (BreakRhythm_tick). It ends on a slice boundary and rejoins the pattern
// where it would have been.
//
// Each jump is published a little over one audio block early and starts that
// much before its target (a pre-roll), so the target hit lands on time and
// the jump itself falls in the quiet before a hit: a phase change only takes
// effect at the start of the next 441-frame block, so a jump published on
// time can let up to 10 ms of the next hit through first (a flam). Where the
// pattern is not in file order, the edit also jumps at each pattern slice
// boundary. dev/fork-sim/rhythm.py models it: with the pre-roll no edit adds
// flams or cut attacks over plain playback, and each rejoins exactly.
//
// Not with variable-length slices, reverse playback, time stretch, tape stop,
// a slice tunnel or random tunneling (it does not start, or stops).

#ifndef BREAK_RHYTHM_LIB
#define BREAK_RHYTHM_LIB 1
#ifdef INCLUDE_ECTOCORE

#define BREAK_RHYTHM_SWING 0
#define BREAK_RHYTHM_DOUBLE 1
#define BREAK_RHYTHM_SKIP 2
#define BREAK_RHYTHM_GHOST 3
#define BREAK_RHYTHM_HALF 4
#define BREAK_RHYTHM_FAST 5
#define BREAK_RHYTHM_REGROUP 6
#define BREAK_RHYTHM_KINDS 7

#define BREAK_RHYTHM_IDLE 0
#define BREAK_RHYTHM_ARMED 1
#define BREAK_RHYTHM_ON 2

// retrig_beat_num while an edit runs (RETRIG_X_HOLD is 255)
#define BREAK_RHYTHM_HOLD 254
#define BREAK_RHYTHM_EVENTS 48
#define BREAK_RHYTHM_SEGS 24
// retrig_pitch for double speed (pitch_vals[72] = 2.0)
#define BREAK_RHYTHM_PITCH_FAST 72
// a 1/16 note in timer ticks
#define BREAK_RHYTHM_SIXTEENTH 48

typedef struct {
  int32_t at;     // ticks from the start
  int32_t pos;    // q8 slices from the first step, or q8 into `slice`
  int16_t slice;  // -1: a pattern position; else this slice
  uint8_t pitch;  // retrig_pitch
  uint8_t vol;    // retrig_vol, percent
} BreakRhythmEvent;

typedef struct {
  volatile uint8_t state;
  volatile bool cancel;  // the main loop asks the timer to stop it
  uint8_t kind;
  uint8_t slices;  // the edit's length in slices
  uint8_t bank, sample;
  int32_t st;      // slice length, ticks
  int32_t lead;    // pre-roll, ticks
  int64_t start;   // tick it started on
  int32_t step;    // beat_current when it started
  uint16_t first;  // the slice published when it started
  uint8_t n, next;
  BreakRhythmEvent ev[BREAK_RHYTHM_EVENTS];
} BreakRhythm;

BreakRhythm break_rhythm = {0};
// the last snare slice whose hit is at its start, for ghost notes, or -1
int16_t break_rhythm_snare = -1;

// A segment: from time t (q8 1/16s from the start) play the pattern from
// position p (q8 1/16s) at `rate` (1 or 2), or slice `slice` from its start.
typedef struct {
  int32_t t, p;
  int16_t slice;
  uint8_t rate, vol;
} BreakRhythmSeg;

static BreakRhythmSeg break_rhythm_seg[BREAK_RHYTHM_SEGS];
static uint8_t break_rhythm_nseg = 0;
// the longest the next edit may run, in slices (clean downbeats, 0.14.0:
// break_knob.h sets it before arming so an edit mostly ends at the barline)
uint8_t break_rhythm_max_slices = 16;

void break_rhythm_add(int32_t t, int32_t p, uint8_t rate, uint8_t vol,
                             int16_t slice) {
  if (break_rhythm_nseg >= BREAK_RHYTHM_SEGS) return;
  BreakRhythmSeg *g = &break_rhythm_seg[break_rhythm_nseg++];
  g->t = t;
  g->p = p;
  g->rate = rate;
  g->vol = vol;
  g->slice = slice;
}

// Regroup in the bar's own groups (0.30.0, a test: owner's pick of 30
// December 2026): the bar's figure at double speed, a group of three 1/8s
// becoming three 1/16s, each cell playing the edit's first hits again. The
// figure is played `times` times if there is room (`room` ticks), else once,
// else its longest end that fits, so what is heard last before the barline is
// how the bar ends. Any 1/16 left over in the last slice is the pattern as it
// would have been. Returns the length in q8 1/16s, or 0 (the threes then):
// bars in plain twos, or no room for two groups.
static int32_t break_rhythm_groups(int32_t room, uint8_t times) {
  uint8_t n = break_bar_group_n;
  int32_t bar = break_bar_ticks();
  if (!break_bar_grouped || n < 2 || n > BREAK_BAR_GROUPS) return 0;
  uint8_t g = 0;
  while (g < n - 1 && bar - break_bar_group_at[g] > 2 * room) g++;
  if (g > n - 2) return 0;
  if (g > 0 || times * bar > 2 * room) times = 1;
  if (times * (n - g) > BREAK_RHYTHM_SEGS) times = 1;
  // at double speed the bar's 96 ticks are a 1/16, 256 in q8
  int32_t from = break_bar_group_at[g];
  for (uint8_t k = 0; k < times; k++) {
    for (uint8_t i = g; i < n; i++) {
      int32_t t = (k * bar + break_bar_group_at[i] - from) * 8 / 3;
      if (t > 0) break_rhythm_add(t, 0, 1, 100, -1);
    }
  }
  int32_t end = (times * bar - from) * 8 / 3;
  break_rhythm_add(end, end, 1, 100, -1);
  return end;
}

static void break_rhythm_event(int32_t at, int32_t pos, uint8_t rate,
                               uint8_t vol, int16_t slice) {
  BreakRhythm *r = &break_rhythm;
  if (r->n >= BREAK_RHYTHM_EVENTS) return;
  BreakRhythmEvent *e = &r->ev[r->n++];
  e->at = at;
  e->pos = pos;
  e->slice = slice;
  e->pitch = rate == 2 ? BREAK_RHYTHM_PITCH_FAST : PITCH_VAL_MID;
  e->vol = vol;
}

static inline SampleInfo *break_rhythm_sample(void) {
  if (!metadata_ready(sel_bank_cur)) return NULL;
  SampleInfo *si = banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO];
  if (si == NULL || si->slice_num == 0) return NULL;
  return si;
}

// Can an edit run now?
static bool break_rhythm_ok(void) {
  SampleInfo *si = break_rhythm_sample();
  return si != NULL && !si->splice_variable && phase_forward &&
         !playback_stopped && !realtime_stretch_is_active() &&
         break_stretch_slices == 0 && !sf->fx_active[FX_TAPE_STOP] &&
         !sf->fx_active[FX_SCRATCH] &&
         slice_tunnel_state == SLICE_TUNNEL_IDLE && tunneling_is_on == 0;
}

// Segments (in 1/16s) into jumps (in ticks and slices): each segment's start,
// and each pattern slice boundary inside a segment, since the pattern need
// not be in file order. n16q8: the edit's length in q8 1/16s.
static void break_rhythm_build(int32_t n16q8) {
  BreakRhythm *r = &break_rhythm;
  int32_t st = r->st;
  r->n = 0;
  // the segments are added in time order; keep them so
  for (uint8_t i = 1; i < break_rhythm_nseg; i++) {
    BreakRhythmSeg g = break_rhythm_seg[i];
    int8_t j = (int8_t)i - 1;
    while (j >= 0 && break_rhythm_seg[j].t > g.t) {
      break_rhythm_seg[j + 1] = break_rhythm_seg[j];
      j--;
    }
    break_rhythm_seg[j + 1] = g;
  }
  // before the first segment the pattern plays on: its slice boundaries
  int32_t first = break_rhythm_nseg > 0 ? break_rhythm_seg[0].t : n16q8;
  for (int32_t k = 1; (int64_t)k * st * 256 < (int64_t)first * 48; k++) {
    break_rhythm_event(k * st, k << 8, 1, 100, -1);
  }
  for (uint8_t i = 0; i < break_rhythm_nseg; i++) {
    BreakRhythmSeg *g = &break_rhythm_seg[i];
    int32_t t1 = i + 1 < break_rhythm_nseg ? break_rhythm_seg[i + 1].t : n16q8;
    if (t1 <= g->t) continue;  // replaced at once by the next
    int32_t at = (int32_t)((int64_t)g->t * BREAK_RHYTHM_SIXTEENTH >> 8);
    if (g->slice >= 0) {
      break_rhythm_event(at, 0, g->rate, g->vol, g->slice);
      continue;
    }
    // q8 1/16s to q8 slices
    int32_t p = (int32_t)((int64_t)g->p * BREAK_RHYTHM_SIXTEENTH / st);
    break_rhythm_event(at, p, g->rate, g->vol, -1);
    for (int32_t k = (p >> 8) + 1;; k++) {
      // when the position reaches slice k, in q8 1/16s
      int32_t tc = g->t + (int32_t)((int64_t)((k << 8) - p) * st /
                                    BREAK_RHYTHM_SIXTEENTH / g->rate);
      if (tc >= t1) break;
      break_rhythm_event(
          (int32_t)((int64_t)tc * BREAK_RHYTHM_SIXTEENTH >> 8), k << 8,
          g->rate, g->vol, -1);
    }
  }
  // in time order (crossings and segments interleave)
  for (uint8_t i = 1; i < r->n; i++) {
    BreakRhythmEvent e = r->ev[i];
    int8_t j = (int8_t)i - 1;
    while (j >= 0 && r->ev[j].at > e.at) {
      r->ev[j + 1] = r->ev[j];
      j--;
    }
    r->ev[j + 1] = e;
  }
}

// Arming, in two halves around the edit's segments (break_rhythm_arm in
// break_knob.h picks the edit and adds them). Main loop.
bool BreakRhythm_begin(void) {
  BreakRhythm *r = &break_rhythm;
  if (r->state != BREAK_RHYTHM_IDLE || !break_rhythm_ok() ||
      retrig_beat_num != 0 || retrig_x.on || planned_retrig_beat_num > 0) {
    return false;
  }
  SampleInfo *si = break_rhythm_sample();
  int32_t st = (int32_t)si->splice_trigger;
  if (st < BREAK_RHYTHM_SIXTEENTH / 2 || st > 4 * 192) return false;
  r->st = st;
  r->bank = sel_bank_cur;
  r->sample = sel_sample_cur;
  r->cancel = false;
  // pre-roll: 1.25 audio blocks, plus a tick (as RetrigExtreme_start)
  int64_t block_q8 = (int64_t)sf->bpm_tempo * 192 * 256 * SAMPLES_PER_BUFFER /
                     (60 * 44100);
  // (and the read-ahead, 0.34.0: without it a jump begins that far into its hit)
  r->lead = (int32_t)((block_q8 * 5 / 4 + 255) >> 8) + 1 + seek_ahead_ticks();
  if (r->lead > st / 2) r->lead = st / 2;
  break_rhythm_nseg = 0;
  return true;
}

// n16q8: the edit's length in q8 1/16s, rounded up to whole slices. Returns
// the length in slices; the edit starts on the next slice boundary.
uint8_t BreakRhythm_finish(uint8_t kind, int32_t n16q8) {
  BreakRhythm *r = &break_rhythm;
  int32_t st = r->st;
  int32_t slices = (int32_t)(((int64_t)n16q8 * BREAK_RHYTHM_SIXTEENTH +
                              (int64_t)st * 256 - 1) /
                             ((int64_t)st * 256));
  if (slices < 1) slices = 1;
  if (slices > 16) slices = 16;
  if (break_rhythm_max_slices >= 1 && slices > break_rhythm_max_slices) {
    // cut at the barline: drop the segments that start after it, and the
    // pattern rejoins there
    slices = break_rhythm_max_slices;
    int32_t end_q8 =
        (int32_t)((int64_t)slices * st * 256 / BREAK_RHYTHM_SIXTEENTH);
    uint8_t keep = 0;
    for (uint8_t i = 0; i < break_rhythm_nseg; i++) {
      if (break_rhythm_seg[i].t < end_q8) {
        break_rhythm_seg[keep++] = break_rhythm_seg[i];
      }
    }
    break_rhythm_nseg = keep;
  }
  break_rhythm_max_slices = 16;
  r->kind = kind;
  r->slices = (uint8_t)slices;
  break_rhythm_build((int32_t)((int64_t)slices * st * 256 /
                               BREAK_RHYTHM_SIXTEENTH));
  r->state = BREAK_RHYTHM_ARMED;
  return r->slices;
}

// Ask the timer to stop the edit, or drop it if it has not started. Main
// loop. Only the timer moves an armed or running edit's state, so the timer
// interrupt can never start an edit the main loop has just dropped (which
// would leave the sequencer held).
void BreakRhythm_cancel(void) {
  if (break_rhythm.state != BREAK_RHYTHM_IDLE) break_rhythm.cancel = true;
}

// Remember the last snare slice whose hit is at its start, for ghost notes
// (break_fx_update, each step).
void BreakRhythm_note_slice(bool snare, bool tight) {
  SampleInfo *si = break_rhythm_sample();
  if (si != NULL && snare && tight) {
    break_rhythm_snare = (int16_t)si->slice_current;
  }
}

static void break_rhythm_stop(void) {
  BreakRhythm *r = &break_rhythm;
  retrig_vol = 1.0f;
  retrig_pitch = PITCH_VAL_MID;
  if (retrig_beat_num == BREAK_RHYTHM_HOLD) retrig_beat_num = 0;
  SampleInfo *si = break_rhythm_sample();
  // (not after a transport restart, which starts the pattern again)
  if (si != NULL && sel_bank_cur == r->bank && sel_sample_cur == r->sample &&
      !clock_in_do && !sf->stay_in_sync && bpm_timer_counter >= r->start) {
    // rejoin: the next step plays where the pattern would be. On a slice
    // boundary that step is taken on this tick.
    int64_t el = (bpm_timer_counter - r->start + r->st - 1) / r->st;
    if (el < 1) el = 1;
    int64_t b = r->step + el - 1;
    // in the loop's own length (whole bars with the Amen knob, 0.17.0)
    beat_current = (int32_t)(b % ecto_loop_steps(si));
  }
  r->cancel = false;
  r->state = BREAK_RHYTHM_IDLE;
}

static void break_rhythm_publish(const BreakRhythmEvent *e, bool lead) {
  BreakRhythm *r = &break_rhythm;
  SampleInfo *si = break_rhythm_sample();
  if (si == NULL) return;
  uint16_t slice;
  int32_t frac = 0;
  if (e->slice >= 0) {
    slice = (uint16_t)e->slice;
  } else {
    int32_t k = e->pos >> 8;
    frac = e->pos & 255;
    slice = k == 0 ? r->first : slice_at_step(r->step + k);
  }
  slice %= si->slice_num;
  int32_t a = si->slice_start[slice];
  int32_t len = si->slice_stop[slice] - a;
  if (len < 0) len = 0;
  int32_t ph = a + (int32_t)(((int64_t)len * frac) >> 8);
  if (lead) {
    int32_t rate = e->pitch == BREAK_RHYTHM_PITCH_FAST ? 2 : 1;
    ph -= (int32_t)((int64_t)len * r->lead * rate / r->st);
  }
  int32_t bpf = 2 * (si->num_channels + 1);
  if (ph < 0) ph = 0;
  ph -= ph % bpf;
  retrig_pitch = e->pitch;
  retrig_vol = e->vol / 100.0f;
  phase_publish_at(slice, ph, seek_late ? PHASE_WHOLE : PHASE_AHEAD);
}

// Timer, right after the sequencer publishes a step: start an armed edit.
void BreakRhythm_stepped(void) {
  BreakRhythm *r = &break_rhythm;
  if (r->state != BREAK_RHYTHM_ARMED) return;
  SampleInfo *si = break_rhythm_sample();
  if (r->cancel || !break_rhythm_ok() || retrig_beat_num != 0 || retrig_x.on ||
      planned_retrig_beat_num > 0 || sel_bank_cur != r->bank ||
      sel_sample_cur != r->sample || (int32_t)si->splice_trigger != r->st) {
    r->state = BREAK_RHYTHM_IDLE;
    return;
  }
  r->start = bpm_timer_counter;
  r->step = beat_current;
  r->first = si->slice_current;
  r->next = 0;
  r->cancel = false;
  // jumps at the start only set the speed and level: the step is published
  while (r->next < r->n && r->ev[r->next].at == 0) {
    retrig_pitch = r->ev[r->next].pitch;
    retrig_vol = r->ev[r->next].vol / 100.0f;
    r->next++;
  }
  retrig_ready = false;
  retrig_first = false;
  r->state = BREAK_RHYTHM_ON;
  retrig_beat_num = BREAK_RHYTHM_HOLD;
}

// Timer, every tick, before the regular retrigger. Returns true while an edit
// runs (the retrigger and the sequencer step are then skipped).
bool BreakRhythm_tick(void) {
  BreakRhythm *r = &break_rhythm;
  if (r->state != BREAK_RHYTHM_ON) {
    if (r->state == BREAK_RHYTHM_ARMED && r->cancel) {
      r->cancel = false;
      r->state = BREAK_RHYTHM_IDLE;
    }
    // never leave the sequencer held without an edit
    if (retrig_beat_num == BREAK_RHYTHM_HOLD) retrig_beat_num = 0;
    return false;
  }
  int64_t now = bpm_timer_counter;
  if (r->cancel || retrig_beat_num != BREAK_RHYTHM_HOLD || retrig_x.on ||
      !break_rhythm_ok() || sel_bank_cur != r->bank ||
      sel_sample_cur != r->sample || now < r->start ||
      now >= r->start + (int64_t)r->slices * r->st) {
    break_rhythm_stop();
    return false;
  }
  if (fil_is_open && debounce_quantize == 0) {
    while (r->next < r->n &&
           now >= r->start + r->ev[r->next].at - r->lead) {
      break_rhythm_publish(&r->ev[r->next], true);
      r->next++;
    }
  }
  return true;
}

#endif  // INCLUDE_ECTOCORE
#endif  // BREAK_RHYTHM_LIB
