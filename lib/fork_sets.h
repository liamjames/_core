// Sample sets (Ectocore fork, 0.22.0; plan and measurements in
// docs/fork/SETS.md, step 1).
//
// A card with a `sets` folder holds up to 128 sets, `sets/001` to
// `sets/128`, each laid out like the card root today: bank1 ... bank8 (up to
// bank16) with their samples. The module plays one set at a time by making
// its folder the current directory, so every relative path (samples,
// .info files, the seek maps in .core_seek, savefiles) is that set's.
// Settings files are read from the card root before the set is entered.
// A card without `sets/001` works exactly as before.
//
// Each set keeps a catalogue index, index.bin (lib/bank_metadata.c), so a
// set change reads one 4 KB file instead of every .info file.
//
// CC 90 (channel 1) picks the set: value 0-127 = set 1-128. Since 0.23.0 a
// set with a valid index is read in the background and swaps in on beat 1
// with no gap (lib/fork_set_swap.h). Otherwise (its first visit, a CC while
// stopped, a read not done by the second beat 1) the change takes the path
// here: on beat 1 the bank transition fades out, enters the set, reads its
// index (writing it if needed), loads its first bank and plays its first
// sample from the start (owner decision: bank 1 sample 1).
// A set folder that is missing or empty is ignored and the playing set
// carries on. At power-on the module starts in set 1.
//
// RAM: none beyond the catalogue the card needs already, plus about 300
// bytes of directory scratch for the index check (lib/bank_metadata.c).

#ifndef FORK_SETS_H
#define FORK_SETS_H
#ifdef INCLUDE_ECTOCORE

static bool fork_sets_enter(uint8_t set) {
  char path[16];
  snprintf(path, sizeof path, "/sets/%03u", (unsigned)set + 1);
  return f_chdir(path) == FR_OK;
}

// At power-on, after the settings files are read and before the scan.
static void fork_sets_detect(void) {
  FILINFO fi;
  fork_sets_on = f_stat("/sets/001", &fi) == FR_OK && (fi.fattrib & AM_DIR) &&
                 fork_sets_enter(0);
  fork_set_cur = 0;
  metadata_index_enabled = fork_sets_on;
  if (fork_sets_on) printf("[sets] sets/ found: playing set 1\n");
}

// The bank list the BANK controls walk, from the catalogue.
static bool fork_sets_list(void) {
  banks_with_samples_num = 0;
  total_number_samples = 0;
  for (unsigned b = 0; b < 16; ++b) {
    if (banks[b]->num_samples) {
      banks_with_samples[banks_with_samples_num++] = b;
      total_number_samples += banks[b]->num_samples;
    }
  }
  return banks_with_samples_num > 0;
}

// Enter set `set` and read its catalogue. Called by the bank transition
// with the filesystem owned and the audio file closed. On failure the
// playing set is entered and read again, and false is returned.
static bool fork_set_load(uint8_t set) {
  uint8_t old = fork_set_cur;
  uint32_t t0 = time_us_32();
  seek_maps_unmount();
  if (!fork_sets_enter(set)) {
    fork_sets_enter(old);
    return false;
  }
  if (metadata_catalogue_scan() && fork_sets_list() && metadata_reserve()) {
    // the old catalogue is gone: point the selection at an entry of the new
    // one at once (details stay unloaded, as in any bank change, until the
    // transition publishes the new bank)
    sel_bank_cur = banks_with_samples[0];
    sel_sample_cur = 0;
    fork_set_cur = set;
    fork_set_switch_us = time_us_32() - t0;
    fork_set_switches++;
    printf("[sets] set %u: %u samples in %u banks, %lu ms\n", set + 1,
           total_number_samples, banks_with_samples_num,
           (unsigned long)(fork_set_switch_us / 1000));
    return true;
  }
  printf("[sets] set %u not usable, staying in set %u\n", set + 1, old + 1);
  fork_sets_enter(old);
  metadata_catalogue_scan();
  fork_sets_list();
  metadata_reserve();
  return false;
}

#endif
#endif
