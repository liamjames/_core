// Ectocore fork: trigger output on drum hits (0.28.0, 0.28.1).
//
// The trigger follows the drum hits that are heard. The audio core (core 1)
// takes each 10 ms block it renders through these steps, in the order of the
// audio itself; the timer (core 0) turns new hits into pulses
// (ecto_trig_step in main.c), at most one tick later.
//
//   TrigOut_begin    a new block, no hit yet
//   TrigOut_block    a kick / snare / other marker (the trigger mode's lane)
//                    of the slice being played, inside this block
//   TrigOut_repeat   the beat repeat: while it loops, the slices under it
//                    are not heard, and the hits recorded in its loop are
//   TrigOut_level    faded out, very quiet or slowed almost to a stop: none
//   TrigOut_finish   the triplet repeat, as the beat repeat; then the hit
//                    counts, unless one came under TRIG_OUT_GAP before it
//
// 0.28.0 stopped after the second step, so the slices under a repeat, a tape
// stop or a fade kept firing with no kick to hear, and the kicks inside a
// repeat did not fire (test/trigger_out, BS-24).
//
// Upstream compared the play position between timer ticks, 10 ms ahead. A
// jump (AMEN, retriggers, rhythmic edits) lands on the slice start, so with
// that lead every marker in the slice's first 10 ms was already behind and
// its trigger was lost; and the lead fired the next slice's hit even when a
// jump then went elsewhere (BS-23).
//
//   - An attack that is heard fires, `ahead` after it sounds, which is when its
//     marker is reached if playback goes straight on. Until 0.34.1 it fired at
//     the marker, so a jump in those 28 ms took the trigger with it: one kick in
//     six had none in fast rolls (BS-37). If it is cut off under
//     TRIG_OUT_CLICK it is no hit, and does not fire.
//   - A landing behind an attack (0.33 and before, and a marker a touch before
//     its slice) fires at the marker. Past its slice's end a block leaves the
//     next slice's markers alone: the step that starts it lands a block later.
//   - A marker up to TRIG_OUT_PRE frames before a slice belongs to it:
//     onsets are often marked a touch early, and stored in steps of 16.
//   - The rhythmic edits land a little before their slice (a pre-roll): the
//     end of the slice in front of it does not count.
//   - Nothing fires in reverse or under a time stretch, as before.
//
// The file is read about 28 ms ahead of the play position (`ahead`, from
// latency_factor). Played straight on, a kick sounds that long before its
// marker is reached; at a jump that long of it is skipped, and it is heard
// from the landing on. So a loop holds two kinds of hits: attacks, at the
// place they sound (they fire `ahead` later, as they do outside a loop, or
// where the loop closes), and landings, at the place they fire. A piece
// shorter than TRIG_OUT_HEARD before the loop closes is a click: no hit.
//
// State 92 bytes, no buffers. Runs from RAM (it is on the audio path).

#ifndef TRIG_OUT_H
#define TRIG_OUT_H 1
#ifdef INCLUDE_ECTOCORE

#define TRIG_OUT_PRE 88          // 2 ms at 44.1 kHz
#define TRIG_OUT_HEARD 441       // 10 ms: less of a hit than this is a click
#define TRIG_OUT_CLICK 661       // 15 ms: a jump comes up to a block late
#define TRIG_OUT_GAP 1323        // 30 ms: faster hits are a buzz, not drums
#define TRIG_OUT_PULSE_MS 50     // pulse length
#define TRIG_OUT_VOL_MIN 0.3f    // quieter (-10 dB) does not fire
#define TRIG_OUT_PITCH_MIN 0.5f  // slower (a tape stop) does not fire
#define TRIG_OUT_KEEP 8          // hits kept per loop
#define TRIG_OUT_ONCE __attribute__((noinline))  // one copy in RAM

// hits in a recorded loop, by position; -1 is free
typedef struct TrigOutLoop {
  int16_t at[TRIG_OUT_KEEP];
  uint8_t landed;  // bit per hit: a landing, not an attack (see above)
  uint8_t next;
} TrigOutLoop;

typedef struct TrigOut {
  volatile uint32_t hits;  // hits heard (written by the audio core only)
  const SampleInfo *si;    // sample of the last block
  int32_t next;            // where the last block ended (-1: nowhere)
  int32_t from;            // first frame not looked at yet
  int32_t stop;            // end of the slice's own markers
  int32_t skipped;         // attacks before this frame were jumped over
  int32_t ahead;           // read-ahead of the last block, in file frames
  int32_t at;              // this block's hit, in output frames, or -1
  int32_t attack;          // an attack that sounds in this block, or -1
  int32_t wait;            // the read-ahead, in output frames
  int32_t owed;            // output frames to an attack's trigger, or 0
  int32_t sound;           // and how long the attack has sounded
  uint32_t last;           // when the last hit was, in output frames
  bool landed;
  bool paid;       // `at` is an attack's trigger, at the level that had
  bool away;       // this block jumped to another part of the file
  bool looping;    // the beat repeat was looping in the last block
  uint8_t masked;  // blocks since a hit was covered by the repeat
  TrigOutLoop beat, triplet;
} TrigOut;

static TrigOut trig_out = {.next = -1,
                           .at = -1,
                           .attack = -1,
                           .last = (uint32_t)-TRIG_OUT_GAP,
                           .beat = {.at = {-1, -1, -1, -1, -1, -1, -1, -1}},
                           .triplet = {.at = {-1, -1, -1, -1, -1, -1, -1, -1}}};

static inline void TrigOut_begin(TrigOut *t) {
  t->at = t->attack = -1;
  t->away = t->paid = false;
}

// A jump landed on frame `p`, or playback went on into another slice: which
// markers are next. `slice`: the slice the jump asked for.
static TRIG_OUT_ONCE void __not_in_flash_func(trig_out_land)(
    TrigOut *t, const SampleInfo *si, int32_t p, int32_t frame_bytes,
    int32_t pre, bool jumped, uint8_t slice) {
  int32_t best = -1, stop = INT32_MAX;
  bool exact = false;
  for (uint16_t i = 0; i < si->slice_num; i++) {
    int32_t s = si->slice_start[i] / frame_bytes;
    if (s - pre <= p && s > best) {
      best = s;
      stop = si->slice_stop[i] / frame_bytes - pre;
    }
    if (s == p) exact = true;
  }
  if (jumped && !exact && slice < si->slice_num) {
    // a pre-roll: a little before the slice that was asked for
    int32_t s = si->slice_start[slice] / frame_bytes;
    int32_t e = si->slice_stop[slice] / frame_bytes;
    if (p < s && s - p <= (e - s) / 2) {
      t->from = s - pre;
      t->stop = e - pre;
      return;
    }
  }
  t->stop = stop > p ? stop : INT32_MAX;  // between or after the slices
}

// One rendered block: `frames` file frames from byte `phase`. `jumped`: a
// slice jump was applied in this block, to slice `slice` or just before it.
// `ahead`: how far ahead of `phase` the audio is read, in file frames.
// `lane`: 0 kick, 1 snare, 2 other; any other value (random mode) only keeps
// the position. Audio core.
static TRIG_OUT_ONCE void __not_in_flash_func(TrigOut_block)(
    TrigOut *t, const SampleInfo *si, int32_t phase, int32_t frames,
    bool jumped, uint8_t slice, bool forward, int32_t ahead, uint8_t lane) {
  if (!forward || si == NULL || si->transients == NULL || frames <= 0) {
    t->next = -1;
    t->owed = 0;
    return;
  }
  const int32_t scale = si->oversampling + 1;
  const int32_t frame_bytes = 2 * (si->num_channels + 1);
  const int32_t pre = TRIG_OUT_PRE * scale;
  const int32_t p = phase / frame_bytes;
  const int32_t size = (int32_t)(si->size / frame_bytes);
  bool wrapped = false;
  if (si != t->si || t->next < 0) {
    t->away = true;
  } else if (jumped) {
    // (a jump to where playback was anyway skips nothing)
    int32_t off = p - t->next;
    wrapped = off == -size;
    if (off < -size / 2) {
      off += size;
      t->skipped -= size;
    }
    t->away = off > 2 * frames || off < -2 * frames;
  }
  // (also where playback was anyway: a step sets it right by a few frames. And
  // the read-ahead is made up just after Start, with no jump)
  if (t->away || (jumped && !wrapped) || ahead > t->ahead + frames)
    t->skipped = p + ahead;
  if (t->away && t->sound <= TRIG_OUT_CLICK) t->owed = 0;
  t->ahead = ahead;
  if (wrapped) {
    // the audio core wrapped at the end of the file, a little before the
    // step that starts the next slice
    t->from = -pre;
    trig_out_land(t, si, p, frame_bytes, pre, false, 0);
  } else if (jumped || si != t->si || p != t->next) {
    t->from = jumped ? p - pre : p;
    trig_out_land(t, si, p, frame_bytes, pre, jumped, slice);
  } else if (p >= t->stop && p - t->stop >= frames + frames / 2) {
    // played on into the next slice: its first markers are still to do
    trig_out_land(t, si, p, frame_bytes, pre, false, 0);
  }
  t->si = si;
  t->next = p + frames;
  const int32_t end = t->next < t->stop ? t->next : t->stop;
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
      int32_t o = at - p - ahead;  // in the audio of this block
      // (marked a touch before the place a jump begins at: heard from there)
      if (jumped && o < 0 && o >= -pre) o = 0;
      if (o < 0) o += size;
      if (t->attack < 0 && o >= 0 && o < frames) {
        t->attack = o * SAMPLES_PER_BUFFER / frames;
      }
      // one pulse a block is all the output can show
      if (t->at < 0 && at >= t->from && at < end && at < t->skipped) {
        t->at = (at > p ? at - p : 0) * SAMPLES_PER_BUFFER / frames;
        t->landed = true;
      }
    }
  }
  if (end > t->from) t->from = end;
  t->wait = ahead * SAMPLES_PER_BUFFER / frames;
  // (one at a time: a second within the 28 ms would come under TRIG_OUT_GAP)
  if (t->owed > 0) {
    t->sound += SAMPLES_PER_BUFFER;
  } else if (t->attack >= 0) {
    t->owed = t->attack + t->wait + 1;
    t->sound = SAMPLES_PER_BUFFER - t->attack;
  }
  if (t->owed > SAMPLES_PER_BUFFER) {
    t->owed -= SAMPLES_PER_BUFFER;
  } else if (t->owed > 0) {
    if (t->at < 0 || t->owed <= t->at) {
      t->at = t->owed - 1;
      t->landed = false;
      t->paid = true;
    }
    t->owed = 0;
  }
}

static TRIG_OUT_ONCE void __not_in_flash_func(trig_out_keep)(TrigOutLoop *l,
                                                             int32_t at,
                                                             bool landed) {
  l->at[l->next] = (int16_t)at;
  l->landed = (uint8_t)((l->landed & ~(1u << l->next)) |
                        ((landed ? 1u : 0u) << l->next));
  l->next = (uint8_t)((l->next + 1) % TRIG_OUT_KEEP);
}

// Plays `left` values of a loop from `pos` to `end`, then from `start` (to
// `end2` from then on, if >= 0), in a ring of `size`: how far in the first
// hit comes, or -1. Attacks fire `ahead` late; all need `heard` values to
// sound before the loop closes.
static TRIG_OUT_ONCE int32_t __not_in_flash_func(trig_out_play)(
    TrigOut *t, const TrigOutLoop *l, int32_t pos, int32_t start, int32_t end,
    int32_t end2, int32_t size, int32_t left, int32_t ahead, int32_t heard) {
  int32_t done = 0;
  while (left > 0) {
    int32_t c = pos - start;
    if (c < 0) c += size;
    int32_t len = end - start;
    if (len <= 0) len += size;
    const int32_t least = heard < len / 2 ? heard : len / 2;
    int32_t best = -1;
    for (uint8_t i = 0; i < TRIG_OUT_KEEP; i++) {
      if (l->at[i] < 0) continue;
      const bool landed = (l->landed >> i) & 1;
      const int32_t late = landed ? 0 : ahead;
      int32_t a = l->at[i] - start;
      if (a < 0) a += size;
      // a hit that began just before the loop is still heard at its start
      if (a >= len) a -= size;
      if (a < -(late + least) || len - a < least) continue;
      a += late;
      if (a < 0) a = 0;
      if (a >= len) a = len - 1;
      if (a >= c && a < c + left && (best < 0 || a - c < best)) {
        best = a - c;
        t->landed = landed;
      }
    }
    if (best >= 0) return done + best;
    int32_t k = len - c;
    if (k <= 0) k = 1;
    done += k;
    left -= k;
    pos = start;
    if (end2 >= 0) {
      end = end2;
      end2 = -1;
    }
  }
  return -1;
}

// An attack recorded `least` to `most` values ago? `drop`: forget those.
static TRIG_OUT_ONCE bool __not_in_flash_func(trig_out_recent)(
    TrigOut *t, int32_t now, int32_t least, int32_t most, bool drop) {
  bool found = false;
  for (uint8_t i = 0; i < TRIG_OUT_KEEP; i++) {
    if (t->beat.at[i] < 0 || ((t->beat.landed >> i) & 1)) continue;
    int32_t age = now - t->beat.at[i];
    if (age <= 0) age += BEATREPEAT_RINGBUFFER_SIZE;
    if (age < least || age > most) continue;
    found = true;
    if (drop) t->beat.at[i] = -1;
  }
  return found;
}

// Just before BeatRepeat_process() on `n` values.
static TRIG_OUT_ONCE void __not_in_flash_func(TrigOut_repeat)(
    TrigOut *t, const BeatRepeat *b, int32_t n, int32_t scale) {
  const int32_t start = b->repeat_start, end = b->repeat_end;
  if (start >= 0 && end >= 0 && b->crossfade_out >= BEATREPEAT_FADE) {
    // looping: what is under it is not heard
    if (t->at >= 0) {
      t->masked = 3;
    } else if (t->masked > 0) {
      t->masked--;
    }
    const int32_t ahead = t->ahead * b->channels;
    const int32_t heard = TRIG_OUT_HEARD * scale * b->channels;
    int32_t at = -1;
    if (!t->looping &&
        trig_out_recent(t, b->ringbuffer_index, heard, ahead + n, false)) {
      // an attack that sounded just before the loop took over (a step can
      // come a block late; if it did fire, TRIG_OUT_GAP drops this one)
      at = 0;
      t->landed = false;
    }
    t->looping = true;
    t->attack = -1;
    if (at < 0) {
      at = trig_out_play(t, &t->beat, b->repeat_index, start, end,
                         b->pending_end, BEATREPEAT_RINGBUFFER_SIZE, n, ahead,
                         heard);
    }
    t->at = at < 0 ? -1 : at * SAMPLES_PER_BUFFER / n;
    return;
  }
  // a jump, or the loop before this, cut off the attacks still sounding
  if (t->looping || t->away) {
    trig_out_recent(t, b->ringbuffer_index, 0, t->ahead * b->channels + n,
                    true);
  }
  if (t->looping) {
    // what the file is read ahead into began under the loop
    t->skipped = t->next + t->ahead;
    t->landed = true;
  }
  t->looping = false;
  if (t->masked > 0 && t->at < 0) {
    // the repeat lets go just after a slice's hit started: it is heard now
    t->at = 0;
    t->landed = true;
  }
  t->masked = 0;
  // recording: older hits are overwritten
  for (uint8_t i = 0; i < TRIG_OUT_KEEP; i++) {
    int32_t o = t->beat.at[i] - b->ringbuffer_index;
    if (o < 0) o += BEATREPEAT_RINGBUFFER_SIZE;
    if (o < n) t->beat.at[i] = -1;
  }
  if (t->attack >= 0) {
    trig_out_keep(&t->beat,
                  (b->ringbuffer_index + t->attack * n / SAMPLES_PER_BUFFER) %
                      BEATREPEAT_RINGBUFFER_SIZE,
                  false);
  }
  if (t->at >= 0 && t->landed) {
    trig_out_keep(&t->beat,
                  (b->ringbuffer_index + t->at * n / SAMPLES_PER_BUFFER) %
                      BEATREPEAT_RINGBUFFER_SIZE,
                  true);
  }
}

// After the source: a block that fades out, is very quiet or nearly stopped
// has no hit to hear.
static inline void TrigOut_level(TrigOut *t, bool fade_out, float vol,
                                 float pitch) {
  const bool low = vol < TRIG_OUT_VOL_MIN || pitch < TRIG_OUT_PITCH_MIN;
  if (fade_out || (low && !t->paid)) t->at = -1;
  if (fade_out || (low && t->attack >= 0)) t->owed = 0;
  if (fade_out || low) t->attack = -1;
}

// Just after TripletRepeat_process() on `n` frames; `state`, `write` and
// `read` are the ones it had before. Counts the block's hit.
static TRIG_OUT_ONCE void __not_in_flash_func(TrigOut_finish)(
    TrigOut *t, const TripletRepeat *r, int32_t n, uint8_t state,
    uint32_t write, uint32_t read) {
  if ((r->state == TRIPLETREPEAT_CAPTURE || r->state == TRIPLETREPEAT_LOOP) &&
      !r->releasing) {
    const int32_t len = (int32_t)r->length;
    int32_t live = 0;  // frames of this block that are heard as they are
    if (state != TRIPLETREPEAT_LOOP) {
      if (state != TRIPLETREPEAT_CAPTURE) {
        write = 0;  // the burst starts with this block
        for (uint8_t i = 0; i < TRIG_OUT_KEEP; i++) t->triplet.at[i] = -1;
      }
      live = len - (int32_t)write;
      if (live > n) live = n;
      read = 0;
      // (0.34.1: an attack by its own place, as a short window has closed
      // before its trigger comes)
      if (t->attack >= 0 && t->attack < live) {
        trig_out_keep(&t->triplet, (int32_t)write + t->attack, false);
      }
      if (t->at >= 0 && t->at < live && (t->landed || t->looping)) {
        trig_out_keep(&t->triplet, (int32_t)write + t->at, true);
      }
    }
    if (t->at >= live) t->at = -1;
    if (t->at < 0 && live < n) {
      int32_t at =
          trig_out_play(t, &t->triplet, (int32_t)read, 0, len, -1,
                        TRIPLETREPEAT_MAX_FRAMES, n - live, t->wait, TRIG_OUT_HEARD);
      if (at >= 0) t->at = live + at;
    }
  }
  if (t->at < 0) return;
  // the triplet repeat's frame count runs on through muted blocks too
  uint32_t now = r->frame_clock - (uint32_t)n + (uint32_t)t->at;
  if (now - t->last < TRIG_OUT_GAP) return;
  t->last = now;
  t->hits++;
}

#endif  // INCLUDE_ECTOCORE
#endif
