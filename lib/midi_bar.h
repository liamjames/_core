// The sequencer's bar under MIDI clock (Ectocore fork, 0.29.0): where the
// last clock sits in the bar and in the 4-bar phrase, and the loop's steps
// (pulses) that follow from it.
//
// Before, the bar was counted in clocks from Start and never checked, so a
// lost clock, a time signature changed while playing or a module switched on
// mid-song left the downbeats wrong until the next Start. WITCHLETS says
// where they are (its docs/spec-meter-midi.md; channel 1):
//   CC 86, 87, 85  the time signature (lib/break_bar.h), just after the clock
//                  it lands on. A new bar length makes that clock a downbeat
//                  and starts the phrase over.
//   CC 102 = 1-4   just after a downbeat's clock: which bar of the phrase.
//                  It is back at 1 early when a song section starts.
//
// The count here runs on by itself, so the loop steps on time and CC 102
// normally only confirms it. When it disagrees, the loop goes to the place
// it says at once (midi_bar_land). A CC can be held up behind other MIDI: up
// to MIDI_BAR_LATE clocks past a downbeat it still means that downbeat.
//
// Loop steps are pulses of 12 clocks (an 1/8; 24 in half time, 6 in double),
// counted from the start of each bar. Every WITCHLETS bar in /1, /2, /4 and
// /8 is whole pulses, and there the loop runs on for 4 bars. In /3 and /6 a
// bar can end part way through a pulse; the loop then starts over with every
// bar, so each downbeat is on time and plays the loop's first slice.
//
// Main loop only, with interrupts held off by the caller. RAM: about 24 B.
// Model: dev/fork-sim/witchlets.py. Host test: test/meter.

#ifndef MIDI_BAR_LIB
#define MIDI_BAR_LIB 1
#ifdef INCLUDE_ECTOCORE

#define MIDI_PHRASE_BARS 4
#define MIDI_BAR_LATE 2

int32_t midi_bar_pos = -2;    // clocks since the downbeat; -1 from Start to
                              // the first clock, -2 with no MIDI clock yet
uint8_t midi_bar_num = 0;     // bar of the sequencer's phrase, 0-3
int32_t midi_loop_pos = -1;   // clocks since the loop's own 4 bars began
uint32_t midi_grid_count = 0;  // clocks, for the bar line a new rate fits
// MIDI clocks per pulse in use (0.18.0, ecto_midi_clock_target): 12 normal,
// 24 half, 6 double, 48 half of half
uint8_t midi_div_now = 12;
// the bottom number and grouping that wait for CC 85 (-1: never sent)
int16_t midi_sig_unit = -1;
int16_t midi_sig_bits = -1;

static inline int32_t midi_bar_clocks(void) { return break_bar_ticks() / 8; }
// the loop's own bar in MIDI clocks (twice the sequencer's in half time)
static inline int32_t midi_loop_bar(void) {
  return midi_bar_clocks() * midi_div_now / 12;
}
// the loop runs on over this many clocks, then starts over
static inline int32_t midi_loop_len(void) {
  int32_t bar = midi_loop_bar();
  return bar % midi_div_now == 0 ? bar * MIDI_PHRASE_BARS : bar;
}

// For lib/break_bar.h: the phrase in the loop's own bars, and which of them
// pulse 0 is, when `pulse0` clocks into the phrase.
static void midi_bar_phrase(int32_t pulse0) {
  int32_t n = 4 * 12 / midi_div_now;
  break_bar_phrase_bars = n < 1 ? 1 : (uint8_t)n;
  break_bar_base = (uint8_t)(pulse0 / midi_loop_bar());
}

static void midi_bar_start(void) {
  midi_bar_pos = -1;
  midi_bar_num = 0;
  midi_loop_pos = -1;
  midi_grid_count = 0;
  midi_div_now = ecto_midi_clock_target();
  midi_bar_phrase(0);
}

// One MIDI clock. Returns true when a loop step (a pulse) starts on it.
// *rate_from: the rate before, if a new one starts here, else 0.
static bool midi_bar_clock(uint8_t *rate_from) {
  *rate_from = 0;
  if (midi_bar_pos < 0) {
    midi_bar_pos = 0;
  } else {
    midi_grid_count++;
    if (++midi_bar_pos >= midi_bar_clocks()) {
      midi_bar_pos = 0;
      midi_bar_num = (midi_bar_num + 1) % MIDI_PHRASE_BARS;
    }
  }
  midi_loop_pos++;
  // a new rate waits for a bar line where its pulse grid lines up (every bar
  // in 4/4 and 5/4; 7/8 to half time every 2), then restarts the loop there
  uint8_t target = ecto_midi_clock_target();
  if (target != midi_div_now && midi_bar_pos == 0 &&
      midi_grid_count % target == 0) {
    *rate_from = midi_div_now;
    midi_div_now = target;
    midi_loop_pos = 0;
    clock_in_bar_pulses = -1;
    midi_bar_phrase(midi_bar_num * midi_bar_clocks());
  }
  int32_t len = midi_loop_len();
  if (midi_loop_pos >= len) midi_loop_pos = 0;
  if (midi_loop_pos == 0) {
    clock_in_beat_total = -1;  // the next pulse is the loop's first
    if (len == midi_loop_bar()) {
      clock_in_bar_pulses = -1;
      midi_bar_phrase(midi_bar_num * midi_bar_clocks() + midi_bar_pos);
    }
  }
  return midi_loop_pos % midi_loop_bar() % midi_div_now == 0;
}

// The last clock is `late` clocks past the start of bar `num` (0-3): put the
// loop there. A step that began on that downbeat plays now.
// (Stopped: only the count moves.)
static void midi_bar_land(uint8_t num, int32_t late) {
  int32_t from = num * midi_bar_clocks();
  midi_bar_num = num;
  midi_bar_pos = late;
  midi_grid_count = (uint32_t)(from + late);
  int32_t len = midi_loop_len();
  int32_t down = from % len;  // the downbeat, in the loop
  midi_loop_pos = down + late;
  midi_bar_phrase(from - down);
  if (playback_stopped) return;
  int32_t in = down % midi_loop_bar();
  int32_t pulses = down / midi_loop_bar() * (midi_loop_bar() / midi_div_now) +
                   in / midi_div_now;
  if (in % midi_div_now == 0) {
    clock_in_beat_total = pulses - 1;
    clock_in_bar_pulses = pulses - 1;
    clock_in_do_update();
  } else {  // half time: this bar starts inside a step
    clock_in_beat_total = pulses;
    clock_in_bar_pulses = pulses;
  }
}

// Is the loop's step count off this bar (TAP + MODE moved it)?
static bool midi_bar_moved(void) {
  int32_t bar = midi_loop_bar();
  int32_t steps = (bar + midi_div_now - 1) / midi_div_now;
  return clock_in_bar_pulses % steps != midi_loop_pos % bar / midi_div_now;
}

// CC 102 = 1-4: the clock just gone (or a few back) was the downbeat of bar
// `num` (0-3) of the phrase.
static void midi_bar_downbeat(uint8_t num) {
  if (midi_bar_pos < -1) return;
  bool near = midi_bar_pos >= 0 && midi_bar_pos <= MIDI_BAR_LATE;
  int32_t late = near ? midi_bar_pos : 0;  // not near: clocks were lost
  if (near && num == midi_bar_num &&
      (playback_stopped || !midi_bar_moved()))
    return;
  midi_bar_land(num, late);
}

// CC 85: the time signature is complete. Unknown parts take the defaults.
static void midi_bar_signature(uint8_t beats) {
  int32_t was = break_bar_ticks();
  break_bar_set(beats, midi_sig_unit > 0 ? (uint8_t)midi_sig_unit : 4,
                midi_sig_bits);
  if (break_bar_ticks() == was || midi_bar_pos < 0) return;
  midi_bar_land(0, 0);
}

#endif  // INCLUDE_ECTOCORE
#endif  // MIDI_BAR_LIB
