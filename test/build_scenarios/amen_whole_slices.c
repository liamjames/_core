// BS-28: AMEN never cuts inside a slice. For a build that plans AMEN itself
// (lib/groove_plan.h, 0.31.0 to 0.31.2, stopped on 1 January 2027): in every bar
// it plans, at a slow and a fast tempo, a jump is only to a slice's start, and
// only from a slice's end or the barline. -DTEMPO: it follows the tempo.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define INCLUDE_ECTOCORE 1
static int random_integer_in_range(int lo, int hi) { return lo + rand() % (hi - lo + 1); }
#include "break_bar.h"
#include "sampleinfo.h"
#include "groove_plan.h"
#ifdef GROOVE_THEMES  // 0.32.0: themes, in chapters of 32 bars
static void plan_reroll(unsigned seed) {
  for (int k = 0; k < 2; k++)
    for (uint8_t s = 0; !GroovePlan_theme(&groove_theme[k], k ? &groove_theme[0] : NULL, seed + (unsigned)k * 40503u, s); s++) {
    }
}
static void plan_bar(int level, int b, unsigned seed, uint16_t *own, uint16_t *cur) {
  GrooveChapter c = {0, 1, 8, (uint8_t)seed, 0};
  groove_own((uint16_t)(b % groove_map.bars), own);
  GrooveBar f = GroovePlan_form(&c, b >> 2, b & 3, (uint8_t)level);
  GroovePlan_amen(&f, own, cur);
}
#define BARS 32
#else
#define plan_reroll(seed) GroovePlan_reroll(seed, own)
static void plan_bar(int level, int b, unsigned seed, uint16_t *own, uint16_t *cur) {
  (void)seed;
  groove_own((uint16_t)b, own);
  GroovePlan_amen((uint8_t)level, b & 3, b > 3 && groove_map.bars >= 8, own, cur);
}
#define BARS 8
#endif

static const char *LOOP = "K..oS.o.K.K.S..oKoooSoooK..KS.K.K...S.ooKoK.S.K.K..oS..SK.KoSoS."
                          "K.o.S..KK.oKSo..K..KSo.oK.K.S.o.K.ooS.oKK...S.KKKo.oS.o.K.K.SKSS";

int main(void) {
  static const int per[] = {1, 2, 4, 8, 16, 32}, sigs[][2] = {{4, 4}, {7, 8}, {5, 4}, {3, 4}, {6, 8}, {11, 8}, {5, 8}, {9, 8}, {7, 16}, {12, 8}, {2, 4}};
  static SampleInfo si;
  static int32_t a[128], z[128];
  static int8_t types[128];
  static uint16_t lanes[3][31], *lp[3] = {lanes[0], lanes[1], lanes[2]}, own[64], cur[64];
  int n = (int)strlen(LOOP), jumps = 0, plans = 0;
  for (int bpm = 140; bpm <= 200; bpm += 60)
  for (unsigned x = 0; x < sizeof per / sizeof *per; x++)
    for (int m = 0; m < (int)(sizeof sigs / sizeof *sigs); m++) {
      memset(&si, 0, sizeof si);
      double f = 44100.0 * 15 / 200;  // a 1/16 at 200 BPM, in frames
      uint8_t c[3] = {0};
      int slices = n / per[x];
      for (int i = 0; i < slices; i++) {
        a[i] = (int32_t)(i * per[x] * f) * 2, z[i] = (int32_t)((i + 1) * per[x] * f) * 2;
        types[i] = LOOP[i * per[x]] == 'K' ? 1 : LOOP[i * per[x]] == 'S' ? 2 : 0;
      }
      for (int i = 0; i < n; i++) {
        int l = LOOP[i] == 'K' ? 0 : LOOP[i] == 'S' ? 1 : LOOP[i] == 'o' ? 2 : 3;
        if (l < 3 && c[l] < 31) lanes[l][c[l]++] = (uint16_t)(i * f / 16 + 0.5);
      }
      si.size = (uint32_t)z[slices - 1], si.slice_num = (uint8_t)slices, si.splice_trigger = (uint16_t)(per[x] * 48);
      si.slice_start = a, si.slice_stop = z, si.slice_type = types, si.transients = lp;
      si.transient_num_1 = c[0] & 31, si.transient_num_2 = c[1] & 31, si.transient_num_3 = c[2] & 31;
      break_bar_set((uint8_t)sigs[m][0], (uint8_t)sigs[m][1], -1);
#ifdef TEMPO
      GroovePlan_tempo((uint16_t)bpm);
#endif
      if (!GroovePlan_map(&si) || !GroovePlan_meter(own)) {
        printf("FAIL: slices of %d/16 in %d/%d are not read\n", per[x], sigs[m][0], sigs[m][1]);
        return 1;
      }
      for (unsigned seed = 1; seed <= 20; seed++) {
        plan_reroll(seed);
        for (int level = 1; level <= 32; level++) {
          int was = -1;
          for (int b = 0; b < BARS; b++) {
            plan_bar(level, b, seed, own, cur);
            plans++;
            for (int p = 0; p < groove_map.bar; p++) {
              int s = cur[p];
              if (was >= 0 && s != (was + 1) % n) {
                if (s % per[x] != 0 || (p != 0 && was % per[x] != per[x] - 1)) {
                  printf("FAIL: %d BPM, slices of %d/16 in %d/%d, AMEN %d, bar %d: jumps from 1/16 %d of the loop to %d, inside a slice\n",
                         bpm, per[x], sigs[m][0], sigs[m][1], level, b + 1, was, s);
                  return 1;
                }
                jumps++;
              }
              was = s;
            }
          }
        }
      }
    }
  printf("%d bars, %d jumps: whole slices only\n", plans, jumps);
  return 0;
}
