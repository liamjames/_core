// What the module sounds like where it jumps (BS-31): a real loop through the
// firmware's own AMEN and BREAK (lib/groove*.h, or lib/amen_turing.h as 0.30.0
// played it), with the audio core's blocks, fades and read-ahead. Built and run by
// dev/fork-sim/jumps.py.
//   jumps INFO WAV BPM AMEN BREAK BARS AHEAD(0/1) OLD(0/1) OUT
// prints one line per jump: output time (ms), where in the file the new piece
// begins and where the old one ended (ms), and the hit it was made for (ms; -1).
#define FORK_JUMP_REPORT 1  // (for the switch to the old timing)
static _Bool jump_report_old;
#define main groove_test_main
#include "../../test/groove/test_groove.c"
#undef main

static int16_t *pcm; static int frames;
static float *out; static int out_n, out_at;
static double old_pos, old_rate; static int old_dir; static bool playing;
static float old_vol;
static double at_(double p) {
  p = fmod(p, frames); if (p < 0) p += frames;
  int i = (int)p; double f = p - i; return pcm[i] * (1 - f) + pcm[(i + 1) % frames] * f;
}
static double ms(double f) { f = fmod(f, frames); if (f < 0) f += frames; return f / smp[0].bpm * sf->bpm_tempo > -1 ? f / 44.1 : 0; }
static void render(double from, double rate, int dir, bool jumped) {
  double speed = (double)sf->bpm_tempo / smp[0].bpm;  // the pitch follows the clock
  (void)speed;
  double gone = playing ? fmod(from - old_pos + 1.5 * frames, frames) - frames / 2.0 : 0;
  bool cut = playing && jumped && (fabs(gone) > 4 || dir != old_dir);
  if (cut) printf("%.2f %.2f %.2f %d %.3f\n", out_at / 44.1, ms(from), ms(old_pos), groove.note, (double)retrig_vol);
  for (int i = 0; i < 441 && out_at + i < out_n; i++) {
    double v = at_(from + dir * rate * i) * retrig_vol;
    if (jumped && playing) {
      if (i < 32) v *= sin(1.5708 * i / 31);
      if (i < 64) v += at_(old_pos + old_dir * old_rate * i) * old_vol * cos(1.5708 * i / 63);
    }
    out[out_at + i] = (float)v;
  }
  out_at += 441, old_pos = from + dir * rate * 441, old_rate = rate, old_dir = dir, old_vol = retrig_vol, playing = true;
}

int main(int argc, char **argv) {
  if (argc < 10) return 2;
  static uint8_t d[4096]; FILE *f = fopen(argv[1], "rb"); int n = (int)fread(d, 1, sizeof d, f); fclose(f); (void)n;
  SampleInfo *si = &smp[0]; uint32_t flags; uint16_t sp;
  memcpy(&si->size, d, 4), memcpy(&flags, d + 4, 4), memcpy(&sp, d + 8, 2);
  si->bpm = flags & 511, si->num_channels = flags >> 15 & 1, si->splice_trigger = sp & 32767, si->slice_num = d[10];
  int k = si->slice_num; uint8_t *p = d + 11;
  memcpy(starts[0], p, 4 * k), memcpy(stops[0], p + 4 * k, 4 * k), memcpy(types[0], p + 8 * k, k), p += 9 * k;
  uint16_t c[3]; memcpy(c, p, 6), p += 6;
  for (int l = 0; l < 3; l++) memcpy(lanes[0][l], p, 2 * c[l]), p += 2 * c[l], lp[0][l] = lanes[0][l];
  si->slice_start = starts[0], si->slice_stop = stops[0], si->slice_type = types[0], si->transients = lp[0];
  si->transient_num_1 = c[0] & 31, si->transient_num_2 = c[1] & 31, si->transient_num_3 = c[2] & 63;
  frames = (int)si->size / 2; pcm = malloc(si->size);
  f = fopen(argv[2], "rb"); fseek(f, 44 + 44100, SEEK_SET); if (fread(pcm, 2, frames, f) != (size_t)frames) return 3; fclose(f);
  int bpm = atoi(argv[3]), bars = atoi(argv[6]); bool fixed = atoi(argv[7]), old = atoi(argv[8]);
  for (int i = 0; i < 73; i++) pitch_vals[i] = powf(2, (i - 48) / 24.0f) * bpm / si->bpm;  // tempo match: the file is read faster or slower
  sf->bpm_tempo = (uint16_t)bpm; tick_frames = 44100.0 * 60 / bpm / 192;
  for (int i = 0; i < 16; i++) grimoire_rune_effect[0][i] = i == 7 || i == 9 || i == 10 || i == 11 || i == 13 || i == 5;
  jump_report_old = !fixed;
  reset(true); rng = 7; amen_turing_level = (uint8_t)atoi(argv[4]), depth = atoi(argv[5]); sound = render;
  out_n = (int)(bars * 768 * tick_frames), out = calloc(out_n, 4);
  if (old) {  // 0.30.0: the sequencer publishes AMEN's slice on each clock pulse
    AmenTuring_reroll();
    for (int t = 0; out_at < out_n; t++) {
      if (t % 96 == 0) {
        int b = t / 96 % si->slice_num; AmenTuring_meter(si->splice_trigger, true); AmenTuring_step(b, si->slice_num, si->slice_type);
        int s = AmenTuring_slice(b, si->slice_num, si->slice_type);
        phase_publish_at((uint16_t)s, si->slice_start[s], PHASE_AHEAD);
      }
      now_f += tick_frames; run_audio();
    }
  } else
    while (out_at < out_n) run(1);
  f = fopen(argv[9], "wb"); fwrite(out, 4, out_n, f); fclose(f);
  return 0;
}
