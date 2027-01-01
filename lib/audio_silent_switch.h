// Complete a pending selection even when the renderer is outputting silence.
// Called only by the audio worker while it owns the playback filesystem.
#ifndef AUDIO_SILENT_SWITCH_H
#define AUDIO_SILENT_SWITCH_H
static void audio_switch_while_silent(void) {
  if (sync_using_sdcard ||
      !(fil_current_change || fil_current_change_force || do_open_file_ready))
    return;
  uint8_t bank = sel_bank_next, sample = sel_sample_next;
#ifdef INCLUDE_ECTOCORE
  // a new set's first bank still loading: only its first sample (0.23.0);
  // after a gap-free bank change, only its new sample (0.27.0)
  if (fork_set_partial) {
    bank = fsj_b0;
    sample = fsj_s0;
  }
#endif
  if (bank >= 16 || !banks[bank] || !banks[bank]->num_samples) return;
  if (!metadata_ready(bank)) return;
  sample %= banks[bank]->num_samples;
  bool changed = bank != sel_bank_cur || sample != sel_sample_cur;
  bool reopen = changed || fil_current_change_force || do_open_file_ready;
  fil_current_change = false;
#ifdef INCLUDE_ECTOCORE
  if (fork_set_partial)
    fil_current_change = sel_bank_next != bank || sel_sample_next != sample;
#endif
  if (!reopen) return;

  sync_using_sdcard = true;
  sel_bank_cur = bank;
  sel_sample_cur = sample;
  format_sample_filename(fil_current_name, bank, sample,
                         audio_variant * 2);
  FRESULT result = audio_file_open(fil_current_name);
  do_open_file_ready = fil_current_change_force = false;
  if (result == FR_OK) {
    // A stopped one-shot must not carry its exhausted slice into the new
    // selection. Keep explicit transport/mute/gate/envelope settings intact.
    phases[0] = phases[1] = phase_new = 0;
#ifdef INCLUDE_ECTOCORE
    // back from a one-shot that ended early in the slice tunnel (0.26.0):
    // the loop's slice and step, not its start
    SampleInfo *nw = banks[bank]->sample[sample].snd[FILEZERO];
    int32_t s = slice_tunnel_switch_slice;
    if (nw != NULL && s >= 0 && s < nw->slice_num) {
      phases[0] = phases[1] = phase_new =
          phase_forward ? nw->slice_start[s] : nw->slice_stop[s];
      if (slice_tunnel_return_beat >= 0) beat_current = slice_tunnel_return_beat;
    }
    slice_tunnel_switch_slice = -1;
    slice_tunnel_return_beat = -1;
#endif
    phase_change = true;
    mute_because_of_playback_type = false;
    realtime_stretch_reset_from_playback_phase();
  }
  sync_using_sdcard = false;
}
#endif
