// BS-28 since 0.33.0: a plan may cut inside a slice, as Long Break does, but only
// on a hit. So this follows the sound and not the slices: a loop with every attack
// at its own place, a little early or late, some with a grace note before them, is
// followed through every jump of every bar, which the module makes 10 ms early.
// What the owner heard in 0.31.0 and 0.31.2 may not come back: an attack cut off
// as soon as it has begun (clipped), or two attacks of different pieces too close
// together (doubled). Rolls are left out: their strikes are meant to be close.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define INCLUDE_ECTOCORE 1
static int random_integer_in_range(int lo, int hi) { return lo + rand() % (hi - lo + 1); }
#include "break_bar.h"
#include "sampleinfo.h"
#include "groove_plan.h"

static const char *LOOP = "K.o.S.oKo.K.S.o.K.o.S.oK..K.S..oK.o.S.oKo.K.S.o.K.KoS..K..o.S.oS"
                          "K.o.S..Ko.KoS.o.K.o.S.oK..K.S..oK.o.S.oKo.KoS...K.K.S..KK.o.S.SS";
#define BARS 32
static int attack[400], attacks;  // ticks in the loop, in order
typedef struct { int t, piece; bool note; } Heard;
static Heard heard[40000];
static struct { int t, at; int speed; bool note, back; } jump[BARS * 64 + 1];

int main(void) {
  static const int per[] = {2, 4, 8, 16}, sigs[][2] = {{4, 4}, {7, 8}, {5, 4}, {3, 4}, {6, 8}, {11, 8}, {5, 8}, {7, 16}, {12, 8}};
  static const int knob[][2] = {{4, -1}, {8, -1}, {16, -1}, {24, -1}, {32, -1}, {0, 128}, {16, 73}, {16, 140}, {32, 256}};
  static SampleInfo si;
  static int32_t a[128], z[128];
  static int8_t types[128];
  static uint16_t lanes[3][31], *lp[3] = {lanes[0], lanes[1], lanes[2]}, own[64];
  static GroovePlan pl;
  int n = (int)strlen(LOOP), loop = n * 48, cuts = 0, all = 0;
  for (int bpm = 140; bpm <= 200; bpm += 60)
    for (unsigned x = 0; x < sizeof per / sizeof *per; x++)
      for (unsigned m = 0; m < sizeof sigs / sizeof *sigs; m++) {
        memset(&si, 0, sizeof si);
        uint8_t c[3] = {0};
        int slices = n / per[x], tied = x < 2 ? 5 : 999;  // (every fifth line is tied)
        double f = 44100.0 * 15 / bpm;  // a 1/16 in frames
        attacks = 0;
        for (int i = 0; i < n; i++) {
          int l = LOOP[i] == 'K' ? 0 : LOOP[i] == 'S' ? 1 : LOOP[i] == 'o' ? 2 : 3;
          if (l == 3) continue;
          // late or early by up to 14 ms, as in the owner's loops; every ninth snare
          // has a grace note 15 to 20 ticks before it, marked with the "other" hits
          int off = i == 0 ? 0 : i * 7 % 12 - 5;
          if (l == 1 && i % 9 == 4 && c[2] < 31) {
            attack[attacks++] = i * 48 + off - 17;
            lanes[2][c[2]++] = (uint16_t)((i * 48 + off - 17) * f / 48 / 16 + .5);
          }
          if (c[l] == 31) { printf("FAIL: too many marks\n"); return 1; }
          attack[attacks++] = i * 48 + off;
          lanes[l][c[l]++] = (uint16_t)((i * 48 + off) * f / 48 / 16 + .5);
        }
        for (int i = 0; i < slices; i++) {
          a[i] = (int32_t)(i * per[x] * f) * 2, z[i] = (int32_t)((i + 1) * per[x] * f) * 2;
          types[i] = LOOP[i * per[x]] == 'K' ? 1 : LOOP[i * per[x]] == 'S' ? 2 : 0;
          if (i % tied == 4) types[i] += 4;
        }
        si.size = (uint32_t)z[slices - 1], si.slice_num = (uint8_t)slices, si.splice_trigger = (uint16_t)(per[x] * 48);
        si.slice_start = a, si.slice_stop = z, si.slice_type = types, si.transients = lp;
        si.transient_num_1 = c[0] & 31, si.transient_num_2 = c[1] & 31, si.transient_num_3 = c[2] & 31;
        break_bar_set((uint8_t)sigs[m][0], (uint8_t)sigs[m][1], -1);
        GroovePlan_tempo((uint16_t)bpm);
        if (!GroovePlan_map(&si) || !GroovePlan_meter(own)) {
          printf("FAIL: slices of %d/16 in %d/%d are not read\n", per[x], sigs[m][0], sigs[m][1]);
          return 1;
        }
        const int ms10 = bpm * 192 / 6000, near = bpm * 192 * 45 / 60000, clip = bpm * 192 * 18 / 60000, bar = groove_map.bar * 48;
        for (unsigned seed = 1; seed <= 4; seed++)
          for (unsigned w = 0; w < sizeof knob / sizeof *knob; w++) {
            GrooveKnobs k = {(uint8_t)knob[w][0], (int16_t)knob[w][1], 0xFEFF};
            GrooveForm_start(seed, 0, 16);
            int j = 0;
            for (int b = 0; b < BARS; b++) {
              uint16_t at = (uint16_t)(b % groove_map.bars);
              int from = k.amen ? -1 : (b * groove_map.bar) % n;
              for (int i = 0; i < 2; i++)
                while (!GrooveForm_step((b >> 2) + i, b >> 2, &k)) {
                }
              GrooveForm_bar(b + 1, &k, (uint16_t)((b + 1) % groove_map.bars), k.amen ? -1 : ((b + 1) * groove_map.bar) % n);
              groove_finish();
              uint16_t next = groove_out.src[0];
              GrooveForm_bar(b, &k, at, from);
              GroovePlan_bar(&pl, GrooveForm_phrase(b >> 2), b & 3, next, &k, false);
              for (int p = 1; p < groove_map.bar; p++)
                if (groove_out.src[p] != (groove_out.src[p - 1] + 1) % n && groove_tied(groove_out.src[p]) && (groove_out.lvl[p] & GROOVE_NEW)) {
                  printf("FAIL: slices of %d/16 in %d/%d, AMEN %d, BREAK %d, bar %d: a cut at 1/16 %d of the loop, where it is tied\n", per[x],
                         sigs[m][0], sigs[m][1], k.amen, k.depth, b + 1, groove_out.src[p]);
                  return 1;
                }
              for (int i = 0; i < pl.n; i++) {
                int t = b * bar + pl.at[i], ph = pl.to[i], sp = (int)(1024 * powf(2, (pl.pitch[i] - 48) / 24.0f));
                bool note = pl.level[i] & GROOVE_NOTE;
                if (j) {  // it only goes on
                  int want = jump[j - 1].at + (t - jump[j - 1].t) * jump[j - 1].speed / 1024, d = ((ph - want) % loop + loop + loop / 2) % loop - loop / 2;
                  if (jump[j - 1].speed == sp && !jump[j - 1].back && !(pl.level[i] & GROOVE_REV) && d >= -2 && d <= 2) continue;
                }
                jump[j].t = t, jump[j].at = ph, jump[j].speed = sp, jump[j].note = note, jump[j++].back = pl.level[i] & GROOVE_REV;
              }
            }
            cuts += j;
            int h = 0;
            for (int i = 0; i + 1 < j; i++) {
              if (jump[i].back) continue;
              int t0 = jump[i].t - ms10, end = jump[i + 1].t - ms10;
              int from = jump[i].at - ms10 * jump[i].speed / 1024;
              for (int q = 0; q < attacks; q++) {
                int d = ((attack[q] - from) % loop + loop) % loop * 1024 / jump[i].speed;
                if (d >= end - t0 - 2) continue;  // (not begun: 2 ticks are about 4 ms)
                heard[h++] = (Heard){t0 + d, i, jump[i].note};
                if (jump[i].note || jump[i + 1].note || end - t0 - d >= clip) continue;
                printf("FAIL: %d BPM, slices of %d/16 in %d/%d, AMEN %d, BREAK %d, bar %d 1/16 %.1f: a hit is clipped after %d ticks\n", bpm, per[x],
                       sigs[m][0], sigs[m][1], k.amen, k.depth, (t0 + d) / bar + 1, (t0 + d) % bar / 48.0, end - t0 - d);
                return 1;
              }
            }
            for (int i = 1; i < h; i++)  // in order of time
              for (int q = i; q > 0 && heard[q].t < heard[q - 1].t; q--) { Heard y = heard[q]; heard[q] = heard[q - 1], heard[q - 1] = y; }
            all += h;
            for (int i = 1; i < h; i++)
              if (heard[i].piece != heard[i - 1].piece && !heard[i].note && !heard[i - 1].note && heard[i].t - heard[i - 1].t < near) {
                printf("FAIL: %d BPM, slices of %d/16 in %d/%d, AMEN %d, BREAK %d, bar %d 1/16 %.1f: a hit is doubled after %d ticks\n", bpm, per[x],
                       sigs[m][0], sigs[m][1], k.amen, k.depth, heard[i].t / bar + 1, heard[i].t % bar / 48.0, heard[i].t - heard[i - 1].t);
                return 1;
              }
          }
      }
  printf("%d hits, %d cuts: none doubled, none clipped\n", all, cuts);
  return 0;
}
