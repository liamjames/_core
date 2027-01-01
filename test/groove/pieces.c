// BS-28: how long AMEN's pieces are (0.31.0 cut any loop into 1/16s: a mess at
// 200 BPM). The owner's rule, 31 December 2026: above 150 BPM half bars with
// some quarter bars and no 1/8s, up to it quarter bars with some 1/8s. A loop
// saved in slices longer than half a bar moves by whole slices at any tempo.
// WHOLE_SLICES_ONLY: for 0.31.1 and before, where every loop did.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define INCLUDE_ECTOCORE 1
static int random_integer_in_range(int lo, int hi) { return lo + rand() % (hi - lo + 1); }
#include "break_bar.h"
#include "sampleinfo.h"
#include "groove_plan.h"
#include "groove_form.h"

static const char *LOOP = "K..oS.o.K.K.S..oKoooSoooK..KS.K.K...S.ooKoK.S.K.K..oS..SK.KoSoS."
                          "K.o.S..KK.oKSo..K..KSo.oK.K.S.o.K.ooS.oKK...S.KKKo.oS.o.K.K.SKSS";

int main(void) {
  static const int per[] = {1, 2, 4, 8, 16, 32}, sigs[][2] = {{4, 4}, {7, 8}, {5, 4}, {3, 4}, {6, 8}, {11, 8}, {5, 8}, {7, 16}, {9, 8}};
#ifdef WHOLE_SLICES_ONLY
  static const int tempos[] = {200};
#else
  static const int tempos[] = {90, 140, 150, 151, 200};
  // the edge has a little slack, so a clock that wavers does not flutter
  GroovePlan_tempo(150);
  if (groove_fast || !GroovePlan_tempo(151) || GroovePlan_tempo(150) || GroovePlan_tempo(149) || !GroovePlan_tempo(148) || groove_fast) {
    printf("FAIL: the edge at 150 BPM\n");
    return 1;
  }
#endif
  static SampleInfo si;
  static int32_t a[128], z[128];
  static int8_t types[128];
  static uint16_t lanes[3][31], *lp[3] = {lanes[0], lanes[1], lanes[2]}, own[64], cur[64];
  int n = (int)strlen(LOOP), jumps = 0, plans = 0;
  for (unsigned y = 0; y < sizeof tempos / sizeof *tempos; y++)
  for (unsigned x = 0; x < sizeof per / sizeof *per; x++)
    for (unsigned m = 0; m < sizeof sigs / sizeof *sigs; m++) {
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
      bool whole = true;
#ifndef WHOLE_SLICES_ONLY
      GroovePlan_tempo((uint16_t)tempos[y]);
      whole = per[x] > 8;
#endif
      if (!GroovePlan_map(&si) || !GroovePlan_meter(own)) {
        printf("FAIL: slices of %d/16 in %d/%d are not read\n", per[x], sigs[m][0], sigs[m][1]);
        return 1;
      }
      int bar = groove_map.bar, fast = tempos[y] > 150;
      int least = !fast ? 2 : bar % 2 ? 3 : 4;  // (7/16: 4 + 3)
      for (unsigned seed = 1; seed <= 6; seed++) {
        form_start(seed);
        for (int level = 1; level <= 32; level++) {
          int was = -1, brief = 0;
          for (int b = 0; b < 32; b++) {
            groove_own((uint16_t)(b % groove_map.bars), own);
            GrooveBar f = form_bar(b, (uint8_t)level);
            GroovePlan_amen(&f, own, cur);
            plans++;
            for (int p = 0, from = 0; p < bar; p++) {
              int s = cur[p];
              bool jump = was >= 0 && s != (was + 1) % n;
              jumps += jump;
              if (whole && jump && (s % per[x] != 0 || (p != 0 && was % per[x] != per[x] - 1))) {
                printf("FAIL: slices of %d/16 in %d/%d, AMEN %d, bar %d: jumps from 1/16 %d of the loop to %d, inside a slice\n",
                       per[x], sigs[m][0], sigs[m][1], level, b + 1, was, s);
                return 1;
              }
              if (jump && p) {
                if (!whole && p - from < least) goto brief;
                brief += p - from <= (fast ? 4 : 2) ? p - from : 0;
                from = p;
              }
              if (p == bar - 1) {
                if (!whole && from && bar - from < least) goto brief;
                brief += from && bar - from <= (fast ? 4 : 2) ? bar - from : 0;
              }
              was = s;
              continue;
            brief:
              printf("FAIL: %d BPM, slices of %d/16 in %d/%d, AMEN %d, bar %d: a piece shorter than %d/16\n", tempos[y], per[x],
                     sigs[m][0], sigs[m][1], level, b + 1, least);
              return 1;
            }
          }
          if (!whole && bar == 16 && brief * 5 > 32 * bar * 2) {
            printf("FAIL: %d BPM, slices of %d/16, AMEN %d: short pieces fill %d of 512 1/16s, more than two in five\n", tempos[y], per[x], level, brief);
            return 1;
          }
        }
      }
    }
  printf("%d bars, %d jumps: no piece too short\n", plans, jumps);
  return 0;
}
