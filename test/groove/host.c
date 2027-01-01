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
static uint16_t lanes[3][31], *lp[3]; static uint16_t own[64]; static GroovePlan pl;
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
// The form as the module plays it: g_reroll starts it, g_knobs sets AMEN (0-32), BREAK
// (0-256, -1 off) and the effects there are, g_bar plans any bar of it.
#include "groove_form.h"
static GrooveKnobs knobs = {0, -1, 0xFFFF};
void g_knobs(int amen, int depth, int slots) { knobs = (GrooveKnobs){(uint8_t)amen, (int16_t)depth, (uint16_t)slots}; form_new(&knobs); }
void g_reroll(unsigned s, int pace) { form_start(s, (uint8_t)pace); }
int g_kind(int s) { return groove_kind(s); }
int g_offset(int s) { return groove_offset(s); }
int g_info(int what) { return what == 0 ? groove_map.bars : what == 1 ? groove_map.native : what == 2 ? groove_map.half : what == 3 ? groove_map.last : what == 4 ? (int)groove_map.back : what == 5 ? groove_map.backbeat : what == 6 ? groove_map.unit : what == 7 ? groove_map.fine : what == 8 ? groove_map.least : groove_map.whole; }
// what the bar is: its phrase and what it does there
int g_phrase(int bar, int *o) {
  const GroovePhrase *ph = form_phrase(bar / 4);
  o[0] = ph->theme, o[1] = ph->course, o[2] = ph->draft, o[3] = ph->fill, o[4] = ph->e0, o[5] = ph->e1, o[6] = ph->mask, o[7] = ph->reply, o[8] = ph->breaks, o[9] = ph->home, o[10] = ph->q.len, o[11] = ph->q.turn, o[12] = ph->q.n;
  for (int i = 0; i < ph->q.n; i++) o[13 + 3 * i] = ph->q.note[i].at, o[14 + 3 * i] = ph->q.note[i].v, o[15 + 3 * i] = ph->q.note[i].s;
  return 13 + 3 * ph->q.n;
}
// `own`: the loop's bars under AMEN at 0 begin at 1/16 `from` (-1: AMEN is on)
int g_bar(int bar, int from, int tunnel, int *src, int *hit, int *lvl, int *bend, int *ev, int *fx, int *work) {
  int n = groove_map.len;
  form_bar(bar + 1, from < 0 ? -1 : (from + groove_map.bar) % n); groove_finish(); int next = groove_out.src[0];
  form_bar(bar, from);
  const GroovePhrase *ph = form_phrase(bar / 4);
  GroovePlan_bar(&pl, ph, bar & 3, (uint16_t)next, &knobs, tunnel);
  work[0] = groove_work.gest, work[1] = groove_work.fill, work[2] = groove_work.kind, work[3] = groove_work.e, work[4] = groove_work.answers, work[5] = next;
  for (int p = 0; p < groove_map.bar; p++) src[p] = groove_out.src[p], hit[p] = groove_out.hit[p], lvl[p] = groove_out.lvl[p], bend[p] = groove_out.bend[p];
  for (int p = 0; p < groove_map.bar; p++) work[6 + p] = groove_work.own[p];
  uint8_t slice;
  for (int i = 0; i < pl.n; i++) ev[5*i] = pl.at[i], ev[5*i+1] = groove_phase(pl.to[i], &slice), ev[5*i+2] = pl.pitch[i], ev[5*i+3] = pl.level[i], ev[5*i+4] = slice;
  for (int i = 0; i < GROOVE_FX; i++) fx[3*i] = pl.fx[i].slot == 255 ? -1 : pl.fx[i].slot, fx[3*i+1] = pl.fx[i].from, fx[3*i+2] = pl.fx[i].to;
  return pl.n;
}
int g_runs(int *out) { for (int i = 0; i < groove_run_n; i++) out[4*i] = groove_runs[i].slot | (groove_runs[i].m.bend + 32) << 8 | groove_runs[i].m.act << 16 | groove_runs[i].move << 20, out[4*i+1] = groove_runs[i].from, out[4*i+2] = groove_runs[i].to, out[4*i+3] = groove_runs[i].kept; return groove_run_n; }
