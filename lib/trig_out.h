// Ectocore fork: trigger output on drum hits (0.28.0).
//
// The trigger follows the audio that is really rendered. For every 10 ms
// block the audio core (core 1) calls TrigOut_block() with the block's start
// in the file; a kick / snare / other marker (the lane of the trigger mode)
// inside the block counts one hit. The timer (core 0) turns new hits into
// pulses (ecto_trig_step in main.c), at most one tick later.
//
// Upstream compared the play position between timer ticks, 10 ms ahead. A
// jump (AMEN, retriggers, rhythmic edits) lands on the slice start, so with
// that lead every marker in the slice's first 10 ms was already behind and
// its trigger was lost; and the lead fired the next slice's hit even when a
// jump then went elsewhere (test/trigger_out, BS-23).
//
//   - Past its slice's end a block leaves the next slice's markers alone:
//     the step that starts it, or jumps away, lands a block or so later. If
//     none comes within TRIG_OUT_LATE, playback goes on and they count.
//   - A marker up to TRIG_OUT_PRE frames before a slice belongs to it:
//     onsets are often marked a touch early, and stored in steps of 16.
//   - Nothing fires in reverse or under a time stretch, as before.
//
// State 20 bytes. TrigOut_block runs from RAM (it is on the audio path).

#ifndef TRIG_OUT_H
#define TRIG_OUT_H 1

#define TRIG_OUT_PRE 88      // 2 ms at 44.1 kHz
#define TRIG_OUT_LATE 441    // 10 ms: a step may be this late (tempo drift)
#define TRIG_OUT_PULSE_MS 50  // pulse length

typedef struct TrigOut {
  volatile uint32_t hits;  // hits rendered (written by the audio core only)
  const SampleInfo *si;    // sample of the last block
  int32_t next;            // where the last block ended (-1: nowhere)
  int32_t from;            // first frame not looked at yet
  int32_t stop;            // end of the slice's own markers
} TrigOut;

static TrigOut trig_out = {0, NULL, -1, 0, 0};

// end of the markers of the slice that frame `p` is in
static inline int32_t trig_out_slice_stop(const SampleInfo *si, int32_t p,
                                          int32_t frame_bytes, int32_t pre) {
  int32_t best = -1, stop = INT32_MAX;
  for (uint16_t i = 0; i < si->slice_num; i++) {
    int32_t s = si->slice_start[i] / frame_bytes;
    if (s - pre <= p && s > best) {
      best = s;
      stop = si->slice_stop[i] / frame_bytes - pre;
    }
  }
  return stop > p ? stop : INT32_MAX;  // between or after the slices
}

// One rendered block: `frames` file frames from byte `phase`. `jumped`: a
// slice jump was applied in this block. `lane`: 0 kick, 1 snare, 2 other;
// any other value (random mode) only keeps the position. Audio core.
static void __not_in_flash_func(TrigOut_block)(TrigOut *t,
                                               const SampleInfo *si,
                                               int32_t phase, int32_t frames,
                                               bool jumped, bool forward,
                                               uint8_t lane) {
  if (!forward || si == NULL || si->transients == NULL || frames <= 0) {
    t->next = -1;
    return;
  }
  const int32_t scale = si->oversampling + 1;
  const int32_t frame_bytes = 2 * (si->num_channels + 1);
  const int32_t pre = TRIG_OUT_PRE * scale;
  const int32_t p = phase / frame_bytes;
  if (jumped && si == t->si && t->next >= 0 &&
      p == t->next - (int32_t)(si->size / frame_bytes)) {
    // the audio core wrapped at the end of the file, a little before the
    // step that starts the next slice: wait for that step
    t->from = -pre;
    t->stop = trig_out_slice_stop(si, p, frame_bytes, pre);
    t->next = p + frames;
    return;
  }
  if (jumped || si != t->si || p != t->next) {
    t->from = jumped ? p - pre : p;
    t->stop = trig_out_slice_stop(si, p, frame_bytes, pre);
  } else if (p >= t->stop + TRIG_OUT_LATE * scale) {
    // played on into the next slice: its first markers are still to do
    t->stop = trig_out_slice_stop(si, p, frame_bytes, pre);
  }
  t->si = si;
  t->next = p + frames;
  int32_t end = t->next < t->stop ? t->next : t->stop;
  if (end <= t->from) return;
  if (lane < 3 && si->transients[lane] != NULL) {
    const uint16_t *m = si->transients[lane];
    uint8_t n = lane == 0   ? si->transient_num_1
                : lane == 1 ? si->transient_num_2
                            : si->transient_num_3;
    if (n > SAMPLEINFO_TRANSIENTS_MAX) n = SAMPLEINFO_TRANSIENTS_MAX;
    for (uint8_t i = 0; i < n; i++) {
      // the web tool pads a lane with zeros: a 0 is a hit only when it comes
      // first and the lane is not all padding
      if (m[i] == 0 && (i > 0 || (n > 1 && m[1] == 0))) continue;
      int32_t at = (int32_t)m[i] * 16 * scale;
      if (at >= t->from && at < end) {
        t->hits++;
        break;  // one pulse a block is all the output can show
      }
    }
  }
  t->from = end;
}

#endif
