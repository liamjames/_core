// Host test of the time signature from WITCHLETS (0.29.0): lib/break_bar.h,
// lib/midi_bar.h and lib/amen_turing.h on the messages its firmware sends
// (Engine::tickMeterCcs, TimeSignature::groupingBits). Reference sheet:
// CC 86 bottom number, CC 87 grouping, CC 85 top number (applies the three),
// CC 102 bar 1-4 of the phrase just after each downbeat's clock.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INCLUDE_ECTOCORE 1
static uint32_t rng = 1;
static int random_integer_in_range(int lo, int hi) {
  rng = rng * 1664525u + 1013904223u;
  return lo + (int)((rng >> 8) % (uint32_t)(hi - lo + 1));
}
#include "break_bar.h"
#include "amen_turing.h"

// the firmware around lib/midi_bar.h
static bool playback_stopped = false;
static int32_t clock_in_beat_total, clock_in_bar_pulses;
static uint8_t rate = 12;
static int steps_played;
static uint8_t ecto_midi_clock_target(void) { return rate; }
static void clock_in_do_update(void) {
  clock_in_beat_total++;
  clock_in_bar_pulses++;
  steps_played++;
  if (playback_stopped) clock_in_beat_total = clock_in_bar_pulses = 0;
}
#include "midi_bar.h"

// the firmware around lib/break_rhythm.h: one sample, slices of `st` ticks
#include "sampleinfo.h"
#define PITCH_VAL_MID 60
#define SAMPLES_PER_BUFFER 441
#define FILEZERO 0
#define FX_TAPE_STOP 0
#define FX_SCRATCH 1
enum { SLICE_TUNNEL_IDLE };
static SampleInfo smp;
static struct { SampleInfo *snd[1]; } smp_slot[1] = {{{&smp}}};
static struct { __typeof__(smp_slot[0]) *sample; } bank0 = {smp_slot}, *banks[1] = {&bank0};
static struct { uint16_t bpm_tempo; bool fx_active[2], stay_in_sync; } sf_, *sf = &sf_;
static struct { bool on; } retrig_x;
static int sel_bank_cur, sel_sample_cur, tunneling_is_on, slice_tunnel_state;
static int retrig_beat_num, planned_retrig_beat_num, break_stretch_slices, debounce_quantize;
static int32_t beat_current;
static int64_t bpm_timer_counter;
static bool phase_forward = true, clock_in_do, fil_is_open = true, retrig_ready, retrig_first;
static float retrig_vol;
static uint8_t retrig_pitch;
static bool metadata_ready(int b) { return b == 0; }
static bool realtime_stretch_is_active(void) { return false; }
static uint16_t ecto_loop_steps(SampleInfo *si) { return si->slice_num; }
static uint16_t slice_at_step(int32_t s) { return (uint16_t)(s % 16); }
enum { PHASE_AHEAD, PHASE_WHOLE };
static bool seek_late;
static int32_t seek_ahead_ticks(void) { return 0; }
static void phase_publish_at(uint16_t s, int32_t p, uint8_t how) { (void)s, (void)p, (void)how; }
#include "break_rhythm.h"

#define CHECK(c, ...) \
  do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); exit(1); } } while (0)

// --- the module: one byte of news at a time --------------------------------
static void module_start(void) {
  clock_in_bar_pulses = -1;
  midi_bar_start();
}
static void module_clock(void) {
  uint8_t from;
  if (midi_bar_clock(&from)) clock_in_do_update();
}
static void module_cc(int cc, int v) {  // midi_control_change
  if (cc == 86 && break_bar_unit_valid((uint8_t)v)) midi_sig_unit = (int16_t)v;
  if (cc == 87) midi_sig_bits = (int16_t)v;
  if (cc == 85) midi_bar_signature((uint8_t)v);
  if (cc == 102 && v >= 1 && v <= 4) midi_bar_downbeat((uint8_t)(v - 1));
}
static void module_reset(void) {
  rate = 12;
  midi_sig_unit = midi_sig_bits = -1;
  break_bar_set(4, 4, -1);
  break_bar_phrase = 1;
  playback_stopped = false;
}

// --- the sequencer ----------------------------------------------------------
typedef struct { int beats, note, bits; } Sig;
static Sig sig;
static int origin, bar, fresh, only85, no102;
static int clocks_of(Sig s) { return s.beats * 96 / s.note; }
static void send_sig(void) {
  if (!only85) module_cc(86, sig.note), module_cc(87, sig.bits);
  module_cc(85, sig.beats);
}
static void seq_start(Sig s) {
  sig = s;
  origin = 0, bar = -1, fresh = 1;
  module_start();
  send_sig();
}
// one clock at time t, with a change of signature or section landing on it.
// Returns true on a downbeat. `lose`: the clock never arrives; `late`: the
// CCs come after that many more clocks.
static int late_left = -1, late_bar;
static bool late_sig;
static bool seq_clock(int t, const Sig *change, bool section, bool lose, int late) {
  bool moved = change && clocks_of(*change) != clocks_of(sig);
  if (change) sig = *change;
  if (moved) origin = t;
  bool down = (t - origin) % clocks_of(sig) == 0;
  if (!lose) module_clock();
  if (late_left > 0 && --late_left == 0) {
    if (late_sig) send_sig();
    module_cc(102, late_bar);
  }
  if (down) bar = moved || section ? 0 : (bar + 1) % 4;
  bool again = change || (down && bar == 0 && !fresh);
  if (down) fresh = 0;
  if (late > 0 && down) {
    late_left = late, late_bar = bar + 1, late_sig = again;
    return down;
  }
  if (again) send_sig();
  if (down && !no102) module_cc(102, bar + 1);
  return down;
}

// Is the module on the downbeat: is the step it plays, or the next clock's,
// the first of a bar for every slice length?
static void check_down(const char *what, int t) {
  static const int slices[] = {48, 96, 192};
  int32_t ticks = clock_in_bar_pulses * 96;
  CHECK(midi_bar_pos == 0, "%s: %d/%d clock %d: %d clocks off the downbeat", what,
        sig.beats, sig.note, t, midi_bar_pos);
  CHECK(ticks % break_bar_ticks() == 0, "%s: %d/%d clock %d: step %d is not beat 1",
        what, sig.beats, sig.note, t, clock_in_bar_pulses);
  for (unsigned i = 0; i < 3; i++) {
    int32_t cut = break_bar_cut(slices[i]);
    int64_t step = break_bar_step((int64_t)clock_in_beat_total * 96, slices[i]);
    if (cut) CHECK(step % cut == 0, "%s: slice of %d inside beat 1", what, slices[i]);
    // a new slice starts here, not one that began before the barline
    if (clock_in_beat_total > 0 && midi_loop_pos > 0)
      CHECK(break_bar_step((int64_t)(clock_in_beat_total - 1) * 96, slices[i]) < step,
            "%s: %d/%d: beat 1 falls inside a slice of %d", what, sig.beats,
            sig.note, slices[i]);
    break_bar_note(ticks, slices[i], true);
    CHECK(break_bar_downbeat(0) && break_bar_line(0), "%s: beat 1 is not protected", what);
  }
}

// ticks from the start of the last group to the end of the bar, as sent
static int last_group(Sig s) {
  int unit = s.note % 3 ? 96 : 768 / s.note, units = clocks_of(s) * 8 / unit, at = 0;
  for (int i = 0; at < units; i++) {
    int p = i < 7 && (s.bits >> i & 1) ? 3 : 2;
    if (at + p >= units) break;
    at += p;
  }
  return (units - at) * unit;
}

// BREAK's phrase on the step now playing: a fill in the last group of the
// sequencer's bar 4 and an opening in its bar 1, at any clock rate
static int fills;
static void check_phrase(const char *what, int seqbar, int t) {
  int x = 12, all = 4 * clocks_of(sig) * 8, end = all / 4;
  int at = seqbar * end + (t - origin) % clocks_of(sig) * 8;
  break_bar_note((int64_t)clock_in_bar_pulses * 96, 96, true);
  if (rate == 24) x = 24; else if (rate == 6) x = 6;
  // the loop's own ticks and bars, 4 of the sequencer's at half or double speed
  int own = at * 12 / x, left = all * 12 / x - own;
  bool fill = break_bar_fill(0), opening = break_bar_opening(0);
  // a step longer than the last group counts too, when it is the bar's last
  bool want = left <= last_group(sig) || left <= 96;
  CHECK(fill == want, "%s: %d/%d rate %d bar %d, %d ticks left: fill %d", what,
        sig.beats, sig.note, rate, seqbar, left, fill);
  CHECK(opening == (own < break_bar_ticks()), "%s: %d/%d rate %d bar %d: opening %d",
        what, sig.beats, sig.note, rate, seqbar, opening);
  fills += fill;
}

// every signature and grouping WITCHLETS has (up to 2 whole notes)
static const int notes[] = {1, 2, 3, 4, 6, 8};
typedef void (*Visit)(Sig s, const int *parts, int n);
static void groupings(Sig s, int left, int *parts, int n, Visit visit) {
  if (left == 0) {
    s.bits = 0;
    for (int i = 0; i < n; i++) if (parts[i] == 3) s.bits |= 1 << i;
    visit(s, parts, n);
    return;
  }
  for (int p = 2; p <= 3; p++)
    if (p <= left) parts[n] = p, groupings(s, left - p, parts, n + 1, visit);
}
static int all_sigs(Visit visit) {
  int count = 0;
  for (int k = 0; k < 6; k++)
    for (int b = 1; b <= notes[k] * 2; b++, count++) {
      Sig s = {b, notes[k], 0};
      int parts[16] = {1};
      int units = s.note % 3 ? b * 8 / s.note : b;
      if (units == 1) visit(s, parts, 1);
      else groupings(s, units, parts, 0, visit);
    }
  return count;
}

static int seen;
static void reads_back(Sig s, const int *parts, int n) {
  module_reset();
  module_cc(86, s.note), module_cc(87, s.bits);
  CHECK(break_bar_beats == 4 && break_bar_unit == 4 && !break_bar_grouped,
        "CC 86 and 87 acted before CC 85");
  module_cc(85, s.beats);
  CHECK(break_bar_ticks() == clocks_of(s) * 8, "%d/%d: bar of %d ticks", s.beats,
        s.note, break_bar_ticks());
  int unit = s.note % 3 ? 96 : 768 / s.note, at = 0, three = 0;
  CHECK(break_bar_group_n == n, "%d/%d: %d groups, not %d", s.beats, s.note,
        break_bar_group_n, n);
  for (int i = 0; i < n; at += parts[i++]) {
    CHECK(break_bar_group_at[i] == at * unit, "%d/%d group %d", s.beats, s.note, i);
    three |= parts[i] == 3;
  }
  CHECK(break_bar_grouped == (three && n > 1), "%d/%d grouped", s.beats, s.note);
  seen++;
}

static void steady(Sig s, const int *parts, int n) {
  (void)parts, (void)n;
  for (int half = 0; half < 3; half++) {
    module_reset();
    rate = half == 0 ? 12 : half == 1 ? 24 : 6;
    seq_start(s);
    int len = clocks_of(s), plain = 0;
    steps_played = 0;
    for (int t = 0; t < len * 9; t++) {
      int before = steps_played;
      bool down = seq_clock(t, NULL, false, false, 0);
      CHECK(steps_played - before <= 1, "%d/%d: CC 102 moved a loop in time",
            s.beats, s.note);
      if (half == 0 && down) check_down("steady", t);
      if (steps_played > before && t < len * 8) check_phrase("steady", t / len % 4, t);
      plain += t % len % 12 == 0;
    }
    if (half == 0) CHECK(steps_played == plain, "%d/%d: %d steps, not %d", s.beats,
                         s.note, steps_played, plain);
  }
}

// CC 102 held up on every other downbeat: the count must not follow it
static void held_up(Sig s, const int *parts, int n) {
  (void)parts, (void)n;
  module_reset();
  late_left = -1;
  seq_start(s);
  int len = clocks_of(s), plain = 0;
  if (len < 12) return;
  steps_played = 0;
  for (int t = 0; t < len * 9; t++) {
    seq_clock(t, NULL, false, false, t / len % 2 ? 1 + t / len % 4 / 2 : 0);
    plain += t % len % 12 == 0;
    CHECK(midi_bar_pos == t % len, "%d/%d: a late CC 102 moved the bar", s.beats, s.note);
  }
  CHECK(steps_played == plain, "%d/%d: a late CC 102 added steps", s.beats, s.note);
}

static Sig any_sig(void) {
  Sig s = {0, notes[random_integer_in_range(0, 5)], 0};
  s.beats = random_integer_in_range(1, s.note * 2);
  int left = s.note % 3 ? s.beats * 8 / s.note : s.beats;
  for (int i = 0; left > 1; i++) {
    int p = left == 2 || left == 4 ? 2 : left == 3 ? 3 : random_integer_in_range(2, 3);
    if (p == 3) s.bits |= 1 << i;
    left -= p;
  }
  return s;
}

// a song: signature changes on any clock, sections, clocks lost, CCs held up
// behind other MIDI
static void song(int lost_in, int late_in) {
  module_reset();
  late_left = -1;
  seq_start(any_sig());
  int doubt = 0;  // downbeats until the module must be right again
  for (int t = 0; t < 6000; t++) {
    Sig next = any_sig();
    bool change = t && random_integer_in_range(0, 400) == 0 && late_left <= 0;
    bool lose = lost_in && random_integer_in_range(0, lost_in) == 0;
    int late = late_in && random_integer_in_range(0, late_in) == 0
                   ? random_integer_in_range(1, 2) : 0;
    if (clocks_of(change ? next : sig) < 12) late = 0;
    if (late) doubt = 2;  // a lost clock is made good by the next downbeat
    bool section = random_integer_in_range(0, 5) == 0;
    int before = steps_played;
    bool down = seq_clock(t, change ? &next : NULL, section, lose, late);
    if (!lost_in && !late_in && steps_played > before) check_phrase("song", bar, t);
    if (!down || late) continue;
    if (doubt > 0 && --doubt > 0) continue;
    check_down("song", t);
    CHECK(midi_bar_num == bar, "song: bar %d of the phrase, not %d", midi_bar_num, bar);
    if (bar == 0) CHECK(clock_in_beat_total == 0, "song: a phrase starts on step %d",
                        clock_in_beat_total);
  }
}

// --- groups in BREAK --------------------------------------------------------
static void break_groups(void) {
  module_reset();
  module_cc(86, 8), module_cc(87, 1), module_cc(85, 7);  // 3+2+2
  int starts[7] = {8, 1, 1, 3, 1, 3, 1};
  for (int bars = 0; bars < 3; bars++)
    for (int s = 0; s < 7; s++) {
      break_bar_note((bars * 7 + s) * 96, 96, true);
      CHECK(break_bar_start_chance(240, 0, true) == 240 / starts[s], "3+2+2 step %d", s);
      CHECK(break_bar_start_chance(240, 0, false) == (s ? 240 : 30), "tone, step %d", s);
      CHECK(break_bar_start_chance(240, 1, true) == 240 / starts[(s + 1) % 7],
            "3+2+2 next step %d", s);
    }
  // cut bars: 7/8 in 1/4 slices is 4 steps, the last an 1/8
  for (int s = 0; s < 8; s++) {
    static const int at[] = {0, 2, 4, 6, 7, 9, 11, 13};
    break_bar_note(at[s] * 96, 192, true);
    for (int d = 0; d < 6; d++)
      CHECK(break_bar_downbeat(d) == ((s + d) % 4 == 0), "cut bar step %d + %d", s, d);
  }
  // effects that time themselves in whole slices end by the short one
  for (int s = 0; s < 8; s++) {
    static const int at[] = {0, 2, 4, 6, 7, 9, 11, 13};
    break_bar_note(at[s] * 96, 192, true);
    for (int d = 0; d < 6; d++) {
      int k = (s + d) % 4;
      CHECK(break_bar_short(d) == (k == 3), "short slice, step %d + %d", s, d);
      for (int i = 0; i < 50 && k < 3; i++) {
        int n = break_bar_clip_timed(16, d, true);
        CHECK(n >= 1 && k + n <= 3, "a timed effect runs over the downbeat");
      }
    }
  }
  // plain twos: groups change nothing, 5/4 or 4/4
  for (int b = 4; b <= 5; b++) {
    module_cc(86, 4), module_cc(87, 0), module_cc(85, b);
    for (int s = 0; s < b * 2; s++) {
      break_bar_note(s * 96, 96, true);
      CHECK(break_bar_start_chance(240, 0, true) == (s ? 240 : 30), "%d/4 step %d", b, s);
      CHECK(!break_bar_short(s), "%d/4 has no short slices", b);
    }
  }
}

// --- groups in AMEN ---------------------------------------------------------
static void amen_groups(Sig s, const int *parts, int n) {
  if (n < 2) return;
  module_reset();
  module_cc(86, s.note), module_cc(87, s.bits), module_cc(85, s.beats);
  int8_t types[32] = {0};
  for (int st = 48; st <= 96; st += 48) {
    AmenTuring_meter((uint16_t)st, true);
    if (!break_bar_grouped || break_bar_group_unit % st) {
      CHECK(amen_turing_spu == 0, "%d/%d: groups without a three", s.beats, s.note);
      continue;
    }
    int per = break_bar_ticks() / st;
    bool start[256] = {0};
    for (int i = 0, at = 0; i < n; at += parts[i++]) start[at * (break_bar_group_unit / st)] = true;
    AmenTuring_reroll();
    uint16_t loop = AmenTuring_loop(32);
    CHECK(loop % per == 0, "loop of %d steps", loop);
    for (int i = 0; i < loop && i < 256; i++) {
      CHECK(AmenTuring_group_start((uint16_t)i) == start[i % per], "group start %d", i);
      int thr = AmenTuring_thr((uint16_t)i);
      CHECK(!start[i % per] || thr >= 12, "a group start changes at level %d", thr);
      for (uint8_t mv = 0; mv < AMEN_TURING_NEAR_KINDS; mv++) {
        amen_turing.near[i] = mv;
        uint16_t j = AmenTuring_target((uint16_t)i, (uint16_t)i, AMEN_TURING_NEAR, 256, loop);
        CHECK(j < 256, "slice %d", j);
        if (start[i % per]) CHECK(start[j % per], "%d/%d: group start %d plays %d", s.beats, s.note, i, j);
        if (mv <= 1 || mv == 4 || mv == 5) CHECK(j / per == i / per, "move leaves the bar");
      }
    }
    for (amen_turing_level = 0; amen_turing_level <= 32; amen_turing_level++)
      for (int i = 0; i < 64; i++)
        CHECK(AmenTuring_slice(i, 32, types) < 32, "slice out of range");
    amen_turing_level = 0;
  }
  seen++;
}

// --- BREAK's regroup in the bar's own groups ---------------------------------
static int figures, whole;
static void regroup(Sig s, const int *parts, int n) {
  module_reset();
  module_cc(86, s.note), module_cc(87, s.bits), module_cc(85, s.beats);
  int unit = s.note % 3 ? 96 : 768 / s.note, bar = clocks_of(s) * 8;
  static int32_t starts[256];
  sf->bpm_tempo = 170, smp.slice_num = 16, smp.slice_start = smp.slice_stop = starts;
  for (int st = 48; st <= 192; st *= 2)
    for (int room = 1; room <= 16; room++)
      for (int times = 1; times <= 2; times++) {
        smp.splice_trigger = (uint16_t)st;
        break_rhythm.state = BREAK_RHYTHM_IDLE;
        CHECK(BreakRhythm_begin(), "begin");
        break_rhythm_max_slices = (uint8_t)room;
        int32_t len = break_rhythm_groups(room * st, (uint8_t)times);
        // the longest end of the figure that fits, by hand
        int g = 0, tail = bar;
        while (g < n && tail > 2 * room * st) tail -= parts[g++] * unit;
        if (!break_bar_grouped || g > n - 2) {
          CHECK(len == 0 && break_rhythm_nseg == 0, "%d/%d: a figure without room", s.beats, s.note);
          continue;
        }
        int reps = g == 0 && times * bar <= 2 * room * st && times * n <= 24 ? times : 1;
        int k = 0, at = 0;  // half ticks
        for (int r = 0; r < reps; r++)
          for (int i = g; i < n; i++) {
            if (at) {
              BreakRhythmSeg *x = &break_rhythm_seg[k++];
              CHECK(x->t == at * 8 / 3 && x->p == 0, "%d/%d cell %d", s.beats, s.note, k);
            }
            at += parts[i] * unit;
          }
        CHECK(break_rhythm_seg[k].t == len && break_rhythm_seg[k].p == len &&
              k + 1 == break_rhythm_nseg && len == at * 8 / 3, "%d/%d end", s.beats, s.note);
        int slices = BreakRhythm_finish(BREAK_RHYTHM_REGROUP, len);
        CHECK(slices <= room && slices * st * 2 >= at - 1, "%d slices of %d", slices, room);
        CHECK(break_rhythm.n < BREAK_RHYTHM_EVENTS, "jumps full");
        // every jump is a cell's start, a slice boundary, or the pattern itself
        int in = 0;
        for (int e = 0; e < break_rhythm.n; e++) {
          BreakRhythmEvent *v = &break_rhythm.ev[e];
          CHECK(v->at < slices * st, "a jump past the end");
          if (v->pos == 0) in++;
          if (v->at * 2 >= at) CHECK(abs(v->pos - v->at * 256 / st) <= 6, "%d/%d: the rest is not the pattern", s.beats, s.note);
        }
        CHECK(in == k, "%d/%d: %d cells start over, not %d", s.beats, s.note, in, k);
        figures++, whole += g == 0;
      }
}

int main(void) {
  int sigs = all_sigs(reads_back);
  printf("%d time signatures, %d groupings read back\n", sigs, seen);

  // CC 85 alone: the default groupings, and a repeat every bar moves nothing
  module_reset();
  only85 = no102 = 1;
  seq_start((Sig){5, 4, 0});
  for (int t = 0; t < 120 * 9; t++) {
    bool down = seq_clock(t, NULL, false, false, 0);
    if (down) check_down("CC 85 alone", t), send_sig();
    CHECK(clock_in_beat_total == t % 480 / 12, "CC 85 every bar moved the loop");
  }
  only85 = no102 = 0;
  module_cc(86, 8), midi_sig_bits = -1;
  module_cc(85, 7);
  CHECK(break_bar_group_n == 3 && break_bar_group_at[2] == 384, "7/8 default is 2+2+3");
  module_cc(85, 9);
  CHECK(break_bar_group_n == 3 && break_bar_group_at[1] == 288, "9/8 default is 3+3+3");

  all_sigs(steady);
  puts("steady: every downbeat on beat 1, CC 102 only confirms it");

  for (int i = 0; i < 400; i++) song(0, 0);
  puts("songs: signature changes and sections land on their own clock");
  for (int i = 0; i < 400; i++) song(300, 0);
  puts("lost clocks: right again by the next downbeat");
  all_sigs(held_up);
  for (int i = 0; i < 400; i++) song(300, 6);
  puts("CCs one or two clocks late do not move the bar");

  // switched on mid-song, at any place in the phrase
  for (int from = 0; from < 336; from++) {
    module_reset();
    seq_start((Sig){7, 8, 4});
    int ok = 0;
    for (int t = 0; t < 336 * 3; t++) {
      if (t == from) module_reset(), module_start();
      bool down = seq_clock(t, NULL, false, t < from, 0);
      if (t > from && down && bar == 0) ok = 1;
      if (ok && down) check_down("joined mid-song", t);
    }
  }
  // TAP + MODE moved beat 1: the next downbeat puts it back
  module_reset();
  seq_start((Sig){7, 8, 4});
  for (int t = 0; t < 336; t++) {
    bool down = seq_clock(t, NULL, false, false, 0);
    if (t == 100) clock_in_beat_total = clock_in_bar_pulses = -1;
    if (t > 100 && down) check_down("after TAP + MODE", t);
  }
  // stopped: nothing plays
  playback_stopped = true;
  module_cc(85, 5), module_cc(102, 1);
  CHECK(clock_in_beat_total == 0 || steps_played, "stopped");
  puts("mid-song start, TAP + MODE and stop");

  break_groups();
  seen = 0;
  all_sigs(amen_groups);
  printf("groups kept in BREAK, and in AMEN over %d groupings\n", seen);
  printf("BREAK's phrase follows the sequencer's: %d fill steps\n", fills);
  all_sigs(regroup);
  printf("%d regroups, %d of the whole bar\n", figures, whole);
  return 0;
}
