// lib/groove_plan.h as a shared library, for the model (dev/fork-sim/groove.py)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define INCLUDE_ECTOCORE 1
static int random_integer_in_range(int lo, int hi) { return lo + rand() % (hi - lo + 1); }
#include "break_bar.h"
#include "sampleinfo.h"
#include "groove_plan.h"
static SampleInfo si; static int32_t a[256], z[256]; static int8_t ty[256];
static uint16_t lanes[3][31], *lp[3]; static uint16_t own[64], cur[64]; static GroovePlan pl;
int g_load(int size, int st, int n, int ch, const int *starts, const int *stops, const int *types, const int *counts, const int *m) {
  memset(&si, 0, sizeof si); si.size = size; si.slice_num = n; si.splice_trigger = st; si.num_channels = ch - 1;
  for (int i = 0; i < n; i++) a[i] = starts[i], z[i] = stops[i], ty[i] = types[i];
  si.slice_start = a; si.slice_stop = z; si.slice_type = ty; si.transients = lp;
  for (int l = 0; l < 3; l++) { lp[l] = lanes[l]; for (int i = 0; i < counts[l]; i++, m++) if (i < 31) lanes[l][i] = *m; }
  si.transient_num_1 = counts[0] > 31 ? 31 : counts[0]; si.transient_num_2 = counts[1] > 31 ? 31 : counts[1]; si.transient_num_3 = counts[2] > 31 ? 31 : counts[2];
  return GroovePlan_map(&si) ? groove_map.len : 0;
}
int g_meter(int beats, int unit, int bits) { break_bar_set(beats, unit, bits); return GroovePlan_meter(own) ? groove_map.bar : 0; }
int g_tempo(int bpm) { return GroovePlan_tempo((uint16_t)bpm); }
// The form as the module plays it with the attenuverter at `turn`: g_reroll
// starts it, g_amen gives bar 0, 1, 2, ... (any bar of the chapters so far).
#include "groove_form.h"
void g_reroll(unsigned s) { form_start(s); }
int g_kind(int s) { return groove_kind(s); }
int g_info(int what) { return what == 0 ? groove_map.bars : what == 1 ? groove_map.native : what == 2 ? groove_map.half : what == 3 ? groove_map.last : what == 4 ? (int)groove_map.back : what == 5 ? groove_map.backbeat : what == 6 ? groove_map.unit : what == 7 ? groove_map.fine : what == 8 ? groove_map.least : groove_map.whole; }
void g_amen(int level, int bar, int *out) {
  groove_own(bar % groove_map.bars, own);
  for (int p = 0; p < groove_map.bar; p++) cur[p] = own[p];
  if (level > 0) { GrooveBar f = form_bar(bar, (uint8_t)level); GroovePlan_amen(&f, own, cur); }
  for (int p = 0; p < groove_map.bar; p++) out[p] = cur[p];
}
// events: at, phase, pitch, level, slice; fx: slot, from, to
int g_bar(const int *src, int next, int bar, int level, int depth, int slots, int tunnel, unsigned seed, int *ev, int *fx) {
  for (int p = 0; p < groove_map.bar; p++) cur[p] = src[p];
  GrooveBar f = form_bar(bar, (uint8_t)level);
  GroovePlan_bar(&pl, cur, next, &f, depth, slots, tunnel, seed);
  for (int i = 0; i < pl.n; i++) ev[5*i] = pl.at[i], ev[5*i+1] = pl.phase[i], ev[5*i+2] = pl.pitch[i], ev[5*i+3] = pl.level[i], ev[5*i+4] = pl.slice[i];
  for (int i = 0; i < GROOVE_FX; i++) fx[3*i] = pl.fx[i].slot == 255 ? -1 : pl.fx[i].slot, fx[3*i+1] = pl.fx[i].from, fx[3*i+2] = pl.fx[i].to;
  return pl.n;
}
int g_runs(int *out) { for (int i = 0; i < groove_run_n; i++) out[4*i] = groove_runs[i].slot | (groove_runs[i].m.bend + 32) << 8 | groove_runs[i].m.act << 16 | groove_runs[i].move << 20, out[4*i+1] = groove_runs[i].from, out[4*i+2] = groove_runs[i].to, out[4*i+3] = groove_runs[i].kept; return groove_run_n; }
