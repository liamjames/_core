// Host test of the trigger output under the effects (0.28.1, BS-24): the
// firmware's own beat repeat, triplet repeat and trigger code over a model of
// one playback head, on a loop whose kicks are loud and whose other slices
// are quiet. The triggers are compared with the finished audio:
//   - a trigger with no kick to hear around it is false;
//   - a kick that starts in the output without a trigger is missed.
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INCLUDE_ECTOCORE 1
#define SAMPLES_PER_BUFFER 441
#define SAMPLEINFO_TRANSIENTS_MAX 31
#define __not_in_flash_func(f) f
typedef struct {
  uint32_t size;
  uint16_t slice_num;
  int32_t *slice_start, *slice_stop;
  uint8_t num_channels, oversampling;
  uint16_t transient_num_1, transient_num_2, transient_num_3;
  uint16_t **transients;
} SampleInfo;
#include "beatrepeat.h"
#include "tripletrepeat.h"
#include "trig_out.h"

#define N SAMPLES_PER_BUFFER
#ifdef WHOLE  // (0.34.0: a jump begins at its hit, not the read-ahead into it)
#define AHEAD(frames) ((int32_t)lround((frames) * 2.8))
#else
#define AHEAD(frames) 0
#endif
#define SLICES 16
#define BLOCKS 20000
#define FRAMES (BLOCKS * N)
#define LOUD 4500    // a kick, 10 dB down or less
#define QUIET 2500   // none
static const int kick_slice[] = {0, 1, 5, 8, 9, 13};
#define KICKS ((int)(sizeof kick_slice / sizeof kick_slice[0]))
static int32_t starts[SLICES], stops[SLICES];
static uint16_t kicks[KICKS];
static uint16_t *lanes[3] = {kicks, NULL, NULL};
static bool is_kick[SLICES];
static SampleInfo info;
static int16_t *file;
static int32_t file_frames;
static int16_t out[FRAMES];
static int hit[FRAMES / N];
static int hits;

enum {PLAIN, BEAT, TRIPLET, PREROLL, QUIET_RETRIG, TAPE, CUT, BURST, MODES};
static const char *names[] = {"no effect",       "beat repeat", "triplet repeat",
                              "rhythmic edits",  "quiet retriggers",
                              "tape stop",       "cuts",        "extreme retriggers"};
static int failures;

static void make_file(int len, int marker, int ch) {
  file_frames = SLICES * len;
  file = realloc(file, (size_t)file_frames * sizeof *file);
  memset(is_kick, 0, sizeof is_kick);
  for (int32_t i = 0; i < file_frames; i++) {
    file[i] = (int16_t)(400 * sin(i * 0.031) + rand() % 200 - 100);
  }
  for (int k = 0; k < KICKS; k++) {
    int32_t at = kick_slice[k] * len + marker;
    kicks[k] = (uint16_t)(at / 16);
    is_kick[kick_slice[k]] = true;
    for (int i = 0; i < 6615 && at + i < file_frames; i++) {
      file[at + i] = (int16_t)(26000 * exp(-i / 2600.0) * sin(6.2832 * 90 * i / 44100.0 + 0.6));
    }
  }
  for (int i = 0; i < SLICES; i++) {
    starts[i] = i * len * 2 * ch;
    stops[i] = (i + 1) * len * 2 * ch;
  }
  info = (SampleInfo){.size = (uint32_t)(file_frames * 2 * ch), .slice_num = SLICES,
                      .slice_start = starts, .slice_stop = stops,
                      .num_channels = (uint8_t)(ch - 1),
                      .transient_num_1 = KICKS, .transients = lanes};
}

static int peak(int32_t a, int32_t b) {
  int m = 0;
  if (a < 0) a = 0;
  for (int32_t i = a; i < b && i < FRAMES; i++) {
    if (abs(out[i]) > m) m = abs(out[i]);
  }
  return m;
}

static void run(int mode, double bpm, int marker, int ch, double chance) {
  const int len = (int)(44100 * 30 / bpm);
  const double tick = 44100 * 60 / bpm / 192;  // frames
  static BeatRepeat *beat;
  static TripletRepeat *tri;
  srand(11);
  make_file(len, marker, ch);
  free(beat);
  free(tri);
  beat = BeatRepeat_malloc();
  beat->channels = (uint8_t)ch;
  tri = TripletRepeat_malloc();
  trig_out = (TrigOut){.next = -1};
#ifndef OLD_TRIG_OUT
  trig_out.at = trig_out.attack = -1;
  trig_out.last = (uint32_t)-TRIG_OUT_GAP;
  memset(trig_out.beat.at, -1, sizeof trig_out.beat.at);
  memset(trig_out.triplet.at, -1, sizeof trig_out.triplet.at);
#endif
  hits = 0;
  int32_t p = 0, jump = 0;
  bool change = true;
  int target = 0, step = 0, on = 0, sub = 0;
  long n = 0;
  float vol = 1, pitch = 1;
  bool muted = false;
  const int lead = N * 5 / 4 + AHEAD(N);
  int next = 0;  // the slice the pre-roll lands before
  for (int b = 0; b < BLOCKS; b++) {
    const double now = (double)b * N;
    // the timer up to this block
    for (; n * tick <= now; n++) {
      TripletRepeat_clock(tri, (int32_t)(n % (192 * 4)), (float)bpm);
      const int in = (int)(n % 96);
      if (mode == PREROLL && in == 96 - (int)ceil(lead / tick)) {
        // published early, a little before the slice's start
        next = rand() % SLICES;
        jump = starts[next] - lead * 2 * ch;
        if (jump < 0 && !AHEAD(N)) jump = 0;
        target = next;
        change = true;
        continue;
      }
      const bool fx = on > 0;
      if (in == 0 && mode != PREROLL) {
        if (on > 0) on--;
        const bool start = on == 0 && !fx && rand() < chance * RAND_MAX;
        target = mode == PLAIN || mode == TAPE || mode == CUT || (step & 7) < 5
                     ? step % SLICES
                     : rand() % SLICES;
        step++;
        muted = false;
        vol = pitch = 1;
        if (mode == BEAT && fx && on == 0) BeatRepeat_repeat(beat, 0);
        if (start) on = 1 + rand() % 3;
        if (mode == BEAT && start) {
          int want = len * ch >> (rand() % 3);
          while (want > 20000) want /= 2;
          want -= want % ch;
          BeatRepeat_repeat(beat, (int16_t)want);
        }
        if (mode == TRIPLET && start) TripletRepeat_trigger(tri, 1 + rand() % 2, 96, rand() % 3);
        if ((mode == QUIET_RETRIG || mode == BURST) && on > 0) target = 8;
        jump = starts[target];
        change = true;
        sub = 0;
        TripletRepeat_published(tri);
      } else if (on > 0 && mode == BEAT && in == 48 && rand() % 4 == 0) {
        BeatRepeat_halve(beat, 1500 * ch);
      } else if (on > 0 && ((mode == QUIET_RETRIG && in % 24 == 0) ||
                            (mode == BURST && in % 8 == 0))) {
        jump = starts[target];
        change = true;
        sub++;
      } else if (mode == CUT && on > 0 && in == 40) {
        muted = true;
      }
      if (mode == QUIET_RETRIG && on > 0) vol = 0.02f + 0.24f * (float)sub;
    }
    if (mode == TAPE && on > 0) {
      pitch = pitch > 0.03f ? pitch - 0.02f : 0.01f;
    }
    // the audio core: one block
    const bool fade_out = muted && vol > 0;
    int16_t *o = out + b * N;
    if (muted && vol == 0) {
      memset(o, 0, N * sizeof *o);
      int32_t none[N * 2] = {0};
      TripletRepeat_process_tail(tri, none, N);
      if (change) p = jump - (mode == PREROLL ? 0 : AHEAD(N) * 2 * ch), change = false;
      continue;
    }
    bool jumped = false;
    if (!change && p > (int32_t)info.size) {
      p -= (int32_t)info.size;
      jumped = true;
    }
    if (change) {
      p = jump - (mode == PREROLL ? 0 : AHEAD(N * pitch) * 2 * ch);
      change = false;
      jumped = true;
      TripletRepeat_phase_applied(tri);
    }
    int frames = (int)lround(N * pitch);
    if (frames < 11) frames = 11;
    const uint32_t before = trig_out.hits;
#ifdef OLD_TRIG_OUT
    TrigOut_block(&trig_out, &info, p, frames, jumped, true, 0);
#else
    TrigOut_begin(&trig_out);
    TrigOut_block(&trig_out, &info, p, frames, jumped, (uint8_t)target, true,
                  (int32_t)(frames * 2.8), 0);
#endif
    // the file is read 2.8 blocks ahead (latency_factor)
    int16_t v[N * 2];
    const int32_t ahead = (int32_t)lround(frames * 2.8);
    for (int i = 0; i < frames * ch; i++) {
      v[i] = file[(p / (2 * ch) + ahead + i / ch + file_frames) % file_frames];
    }
#ifndef OLD_TRIG_OUT
    TrigOut_repeat(&trig_out, beat, frames * ch, 1);
#endif
    BeatRepeat_process(beat, v, (int16_t)(frames * ch));
    int32_t s[N * 2];
    for (int i = 0; i < N; i++) {
      double x = v[i * frames / N * ch] * vol;
      if (fade_out) x *= 1 - (double)i / N;
      s[i * 2] = s[i * 2 + 1] = (int32_t)(x * 65536);
    }
#ifndef OLD_TRIG_OUT
    const uint8_t state = tri->state;
    const uint32_t write = tri->write, read = tri->read;
#endif
    TripletRepeat_process(tri, s, N);
#ifndef OLD_TRIG_OUT
    TrigOut_level(&trig_out, fade_out, vol, pitch);
    TrigOut_finish(&trig_out, tri, N, state, write, read);
#endif
    if (trig_out.hits != before) hit[hits++] = b * N;
    for (int i = 0; i < N; i++) o[i] = (int16_t)(s[i * 2] >> 16);
    if (fade_out) vol = 0;
    p += frames * 2 * ch;
  }

  // false: nothing as loud as a kick around the trigger
  int false_hits = 0, missed = 0, heard = 0, fast = 0;
  for (int i = 0; i < hits; i++) {
    if (peak(hit[i] - 1323, hit[i] + 1323) < LOUD) false_hits++;
    if (i && hit[i] - hit[i - 1] < 1323) fast++;
  }
  // missed: a kick comes in after 20 ms without one, stays for 50 ms, and
  // no trigger is near its start
  int h = 0;
  for (int32_t t = 2000; t + 4000 < FRAMES; t += 100) {
    if (peak(t, t + 100) < LOUD * 3 / 2 || peak(t - 882, t) > QUIET) continue;
    bool stays = true;
    for (int i = 200; i < 2200; i += 400) stays &= peak(t + i, t + i + 400) >= LOUD * 3 / 2;
    if (!stays) continue;
    heard++;
    while (h < hits && hit[h] < t - 882) h++;
    if (h == hits || hit[h] > t + 2205) missed++;
    t += 882;
  }
  const bool bad = false_hits || missed || fast;
  failures += bad;
  printf("%s %-18s %3.0f BPM, marker +%3d, %d ch: %4d triggers, %3d false; %4d kicks heard, %3d missed; "
         "%d too fast\n", bad ? "FAIL" : "ok  ", names[mode], bpm, marker, ch, hits, false_hits, heard,
         missed, fast);
}

int main(void) {
  static const struct {
    double bpm;
    int marker, ch;
  } cases[] = {{120, 0, 1}, {170, 208, 2}, {85, 48, 2}, {143, 640, 1}, {170, 0, 1}};
  const int n = (int)(sizeof cases / sizeof cases[0]);
  for (int mode = 0; mode < MODES; mode++) {
    for (int i = 0; i < n; i++) run(mode, cases[i].bpm, cases[i].marker, cases[i].ch, 0.3);
  }
  printf("trigger_out effects: %d of %d runs failed\n", failures, MODES * n);
  return failures != 0;
}
