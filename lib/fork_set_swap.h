// Gap-free sample set changes (Ectocore fork, 0.23.0; SETS.md step 2 with
// the first sample preloaded). lib/fork_sets.h has the set folders and the
// slower path this one falls back on.
//
// CC 90 picks a set while the current one plays. Then, in order:
//
// 1. Reading (audio core, in the time each 10 ms block leaves over: at most
//    one file operation per step, and only while the block has used less
//    than half its time). The new set's folder is found once with f_chdir
//    and the old folder put back at once; after that each step makes the
//    new folder current around itself by swapping FatFs's current-directory
//    fields (memory only), so the playing set's relative paths never
//    change. The steps check the set's bank listing, read its index.bin
//    into a second catalogue and read the details of its first sample
//    (bank 1 sample 1) into a small buffer (lib/bank_metadata.c,
//    metadata_next_*). Memory is allocated by the control core.
// 2. Beat 1 (timer): if the reading is done the swap is armed; if not, it
//    waits for the next beat 1, and after two beat 1s, or when the set has
//    no valid index, the change takes the slower path (fade, load, index
//    rewritten), so the next visit is gap-free.
// 3. The swap (control core, main loop): the audio core waits at the start
//    of its next block while the control core, with its interrupts off,
//    makes the new folder current, publishes the new catalogue and points
//    the selection at bank 1 sample 1 with the old sample copied into a
//    spare entry. No file operations, a few tens of microseconds. The block
//    then switches sample the way a sample change on a step does
//    (lib/audio_callback.h, 0.8.1): the old sample fades out over 1.5 ms,
//    the new one starts on its first slice. Within one block of beat 1,
//    like any step.
// 4. The rest of bank 1 loads in the background (audio core, spare time)
//    and is published by pointer stores. Until then other samples and banks
//    wait (their requests are kept, not dropped).
// 5. The new set's seek maps (.core_seek) are prepared at the next bank
//    change or the next time the transport stops; until then it seeks with
//    plain FatFs (as before the seek maps existed).
//
// RAM: the second catalogue while reading (56 bytes a sample, 7.2 KB for
// 128), freed with the old one at the swap; the first sample's details
// (9 bytes a slice plus transients, under 2.5 KB) stay with the catalogue.
// About 100 bytes of state here.
//
// 0.27.0: gap-free bank changes. A CC 89/90 change to another bank of the
// playing set (fsj_kind FSJ_KIND_BANK) uses the same machinery with one
// catalogue: the reader reads only the new sample's details (its .info),
// beat 1 arms the swap, the swap makes that one sample ready
// (metadata_next_publish_sample) and asks for it, the block switches as on
// a step (short fades, effects keep running), and the rest of the bank
// loads in the background (step 4). The block (under 2.5 KB) is freed once
// the bank is loaded. A CC that comes too late for beat 1 waits one bar;
// a read that failed takes the old path (fade, load, about 0.1 s gap).

#ifndef FORK_SET_SWAP_H
#define FORK_SET_SWAP_H
#ifdef INCLUDE_ECTOCORE

// defined in lib/audio_callback.h, included later
extern bool do_open_file_ready;

enum {
  FSJ_IDLE,     // nothing
  FSJ_CHDIR,    // audio core: find the set's folder
  FSJ_READ,     // audio core: the reader (metadata_next_step)
  FSJ_READY,    // read; waiting for beat 1
  FSJ_SWAPPED,  // swapped; waiting for the audio core's switch
  FSJ_BANK,     // audio core: the rest of the first bank
  FSJ_FAILED,   // no valid index (or no memory): beat 1 takes the slow path
};
static volatile uint8_t fsj_state = FSJ_IDLE;  // written by the control core
static volatile int16_t fsj_set = -1;          // the set being read
// 0.27.0: what the job is for (set while idle, by the control core)
enum { FSJ_KIND_SET, FSJ_KIND_BANK };
static volatile uint8_t fsj_kind = FSJ_KIND_SET;
// the one sample that can play while fork_set_partial (0 after a set change)
static volatile uint8_t fsj_s0;
static uint8_t fsj_bank_waited;     // beat 1s that found the bank read unfinished
static int16_t fsj_bank_failed = -1;  // the selection whose read failed
static uint32_t fork_bank_swaps, fork_bank_slow, fork_bank_ready_ms,
    fork_bank_swap_us, fork_bank_load_ms;
// written by the audio core: 1 done, 2 failed
static volatile uint8_t fsj_cwd_result, fsj_bank_result;
static bool fsj_bank_begun;  // audio core
static uint8_t fsj_b0;
static unsigned fsj_ghost;
static uint8_t fsj_waited;  // beat 1s that found the reading unfinished
static uint32_t fsj_started_us;
static uint32_t fsj_bank_started_us;

// the swap handshake (one writer each)
static volatile uint32_t fork_swap_req, fork_swap_parked, fork_swap_seq;
static volatile bool fork_swap_go;  // timer: beat 1 with the reading done
static volatile uint32_t fork_swap_go_us;
static volatile bool fork_swap_held;  // the park held beat 1's jump back
// the playing bank has only its first sample's details (step 4)
static volatile bool fork_set_partial;
static volatile bool fork_set_maps_stale;
// for the CPU report
static uint32_t fork_set_ready_ms, fork_set_swap_us, fork_set_bank_ms,
    fork_set_swaps, fork_set_late, fork_set_slow;

typedef struct {
  DWORD cdir;
#if FF_FS_EXFAT
  DWORD scl, size, ofs;
#endif
} fork_cwd;
static fork_cwd fsj_cwd_new, fsj_cwd_old;
static FATFS *fork_fs(void) { return &sd_get_by_num(0)->state.fatfs; }
static void fork_cwd_get(fork_cwd *c) {
  FATFS *fs = fork_fs();
  c->cdir = fs->cdir;
#if FF_FS_EXFAT
  c->scl = fs->cdc_scl;
  c->size = fs->cdc_size;
  c->ofs = fs->cdc_ofs;
#endif
}
static void fork_cwd_set(const fork_cwd *c) {
  FATFS *fs = fork_fs();
  fs->cdir = c->cdir;
#if FF_FS_EXFAT
  fs->cdc_scl = c->scl;
  fs->cdc_size = c->size;
  fs->cdc_ofs = c->ofs;
#endif
}

// Holding the bank transition: it would load into the arena the background
// load uses, and the reader shares the metadata loader's file.
static inline bool fork_set_reader_busy(void) {
  return fsj_state == FSJ_CHDIR || fsj_state == FSJ_READ;
}

// ---- audio core ----

// At the start of a block, before anything is rendered.
static inline void fork_swap_park(void) {
  uint32_t seq = fork_swap_req;
  if (seq) {
    fork_swap_parked = seq;
    __dmb();
    while (fork_swap_req == seq) tight_loop_contents();
    __dmb();
  }
  // beat 1 has armed the swap but the control core has not come yet: keep
  // the old sample's slice going rather than play its beat 1 for a block
  // and then the new one's (a flam). The swap brings the jump back.
  if (fork_swap_go && (uint32_t)(time_us_32() - fork_swap_go_us) < 30000) {
    if (phase_change) {
      fork_set_late++;
      fork_swap_held = true;
    }
    phase_change = false;
  }
}

// One file operation, or nothing to do (false).
static bool fork_set_step(void) {
  switch (fsj_state) {
    case FSJ_CHDIR: {
      if (fsj_cwd_result) return false;
      char path[16];
      snprintf(path, sizeof path, "/sets/%03u", (unsigned)fsj_set + 1);
      fork_cwd_get(&fsj_cwd_old);
      FRESULT r = f_chdir(path);
      if (r == FR_OK) fork_cwd_get(&fsj_cwd_new);
      fork_cwd_set(&fsj_cwd_old);
      fsj_cwd_result = r == FR_OK ? 1 : 2;
      return true;
    }
    case FSJ_READ: {
      unsigned st = metadata_next_state();
      if (st == NX_IDLE || st >= NX_READY) return false;
      if ((st == NX_NEED_BLOCK || st == NX_NEED_PRELOAD) && metadata_next_need())
        return false;  // waiting for the control core's allocation
      if (fsj_kind == FSJ_KIND_BANK) {
        metadata_next_step();  // the playing set's folder: no change
        return true;
      }
      fork_cwd_get(&fsj_cwd_old);
      fork_cwd_set(&fsj_cwd_new);
      metadata_next_step();
      fork_cwd_set(&fsj_cwd_old);
      return true;
    }
    case FSJ_BANK: {
      if (fsj_bank_result) return false;
      uint32_t now = time_us_32();
      if (!fsj_bank_begun) {
        fsj_bank_begun = true;
        if (!metadata_bg_begin(fsj_b0, now)) {
          metadata_load_cancel();
          fsj_bank_result = 2;
        }
        return true;
      }
      int r = metadata_load_step(now);
      if (r < 0) {
        metadata_load_cancel();
        fsj_bank_result = 2;
      } else if (r > 0) {
        if (metadata_bg_publish()) {
          __dmb();
          fork_set_partial = false;
          fsj_bank_result = 1;
        } else {
          metadata_load_cancel();
          fsj_bank_result = 2;
        }
      }
      return true;
    }
  }
  return false;
}

// At the end of a block, while it has used less than half its time
// (as upstream's experimental AUDIO_PREPARE_NEXT). `start` is the block's
// start. A step is one file operation: a directory entry, a 512-byte read,
// or an open (the slowest, a few milliseconds at most).
static void fork_set_background(uint32_t start) {
  if (fsj_state == FSJ_IDLE || fsj_state == FSJ_READY ||
      fsj_state == FSJ_FAILED || fsj_state == FSJ_SWAPPED)
    return;
  for (unsigned k = 0; k < 64; k++) {
    if ((uint32_t)(time_us_32() - start) >= (US_PER_BLOCK) / 2) return;
    if (!fork_set_step()) return;
  }
}

// ---- control core ----

// Timer, on the step that starts a bar, with a set asked for.
static void fork_set_beat1(void) {
  int16_t want = fork_set_pending;
  bool set_job = fsj_kind == FSJ_KIND_SET;
  if (set_job && fsj_state == FSJ_READY && fsj_set == want) {
    if (bank_transition_busy()) return;  // a bank change: the next beat 1
    fork_swap_go_us = time_us_32();
    fork_swap_go = true;
  } else if ((set_job && fsj_state == FSJ_FAILED) || ++fsj_waited >= 2) {
    // the slow path (lib/fork_sets.h): fade out, load, rewrite the index
    fork_set_request = want;
    fork_set_slow++;
  } else {
    return;  // still reading: the next beat 1
  }
  fork_set_pending = -1;
  ecto_select_pending = -1;
  fsj_waited = 0;
}

// 0.27.0: the CC 89/90 selection a bank job reads, as ecto_select_pending
static inline int16_t fsj_bank_sel(void) {
  return (int16_t)(((int16_t)fsj_b0 << 8) | fsj_s0);
}

// Timer, on beat 1 with a CC 89/90 selection waiting (0.27.0). True if it
// took the selection: the swap is armed, or the selection waits for the
// next beat 1 (its sample is still being read). False: the caller switches
// the plain way (within the bank, or the old path for another bank).
static bool fork_bank_beat1(void) {
  int16_t sel = ecto_select_pending;
  uint8_t bank = (uint8_t)(sel >> 8);
  if (bank == sel_bank_cur || metadata_ready(bank)) return false;
  bool ours = fsj_kind == FSJ_KIND_BANK && fsj_bank_sel() == sel;
  if (ours && fsj_state == FSJ_READY && !bank_transition_busy()) {
    fork_swap_go_us = time_us_32();
    fork_swap_held = false;
    fork_swap_go = true;
    ecto_select_pending = -1;
    fsj_bank_waited = 0;
    return true;
  }
  if (sel != fsj_bank_failed && ++fsj_bank_waited < 2) return true;
  fsj_bank_waited = 0;
  fsj_bank_failed = -1;
  fork_bank_slow++;
  return false;
}

// Main loop: hold the audio core at the start of its next block (the park
// in fork_swap_park, RAM code only). True once it waits there; then
// fork_core1_release() lets it go. False after 30 ms with no block (core 0
// holds the media, or audio is not running): try again later.
static bool fork_core1_hold(void) {
  uint32_t seq = fork_swap_seq + 1;
  if (!seq) seq = 1;
  fork_swap_seq = seq;
  fork_swap_req = seq;
  __dmb();
  uint32_t t0 = time_us_32();
  while (fork_swap_parked != seq) {
    if ((uint32_t)(time_us_32() - t0) > 30000) {
      fork_swap_req = 0;
      __dmb();
      return false;
    }
    tight_loop_contents();
  }
  return true;
}
static inline void fork_core1_release(void) {
  __dmb();
  fork_swap_req = 0;
}

// The bank/sample save on a stop (0.25.2; timer_step only asks for it).
// A flash erase stops every flash read for tens of milliseconds, and the
// audio core runs some of its code from flash (docs/fork/BUDGETS.md), so it
// waits at the park while core 0 erases and writes, with core 0's own
// interrupts off as before (lib/flashmem.h). Only while still stopped: the
// erase is longer than the output queue, so it would gap a playing loop; a
// save asked for and then overtaken by a restart waits for the next stop.
// If the audio core never comes (no audio running), it gives up after about
// 3 s rather than spin 30 ms in every 100 ms.
static uint32_t fork_state_save_retry_us;
static uint8_t fork_state_save_tries;
static void fork_state_save_service(void) {
  if (!ecto_state_save_pending || !playback_stopped) return;
  // (only after a failed try: 36 minutes after power-on a time of 0 looks like
  // one that is still to come, 0.33.0, BS-29)
  if (fork_state_save_tries > 0 &&
      (int32_t)(time_us_32() - fork_state_save_retry_us) < 0)
    return;
  if (!fork_core1_hold()) {
    fork_state_save_retry_us = time_us_32() + 100000;
    if (++fork_state_save_tries >= 24) {
      fork_state_save_tries = 0;
      ecto_state_save_pending = false;
      printf("[ectocore] bank/sample not saved: audio core did not park\n");
    }
    return;
  }
  fork_state_save_tries = 0;
  ecto_state_save_pending = false;
  __dmb();
  PersistentState_save(ecto_state_save_bank, ecto_state_save_sample);
  fork_core1_release();
}

// Main loop. True when the swap was made.
static bool fork_swap_run(void) {
  if (metadata_next_state() != NX_READY) return false;
  // no block within 30 ms (the media is held): try again later
  if (!fork_core1_hold()) return false;
  uint32_t irq = save_and_disable_interrupts();
  uint32_t t1 = time_us_32();
  static SampleInfo none;  // no slices: the block switches the plain way
  SampleInfo *playing =
      metadata_selection_valid(sel_bank_cur, sel_sample_cur)
          ? banks[sel_bank_cur]->sample[sel_sample_cur].snd[FILEZERO]
          : &none;
  // the old file plays on (for the fade-out) without its seek map; the old
  // set's maps go, the new set's are prepared later
  seek_maps_detach(&fil_current);
  seek_maps_unmount();
  fork_cwd_set(&fsj_cwd_new);
  metadata_next_publish(playing, &fsj_ghost);
  fork_sets_list();
  fork_set_cur = (uint8_t)fsj_set;
  sel_bank_cur = fsj_b0;
  sel_sample_cur = fsj_ghost;  // the old sample, from its spare entry
  sel_bank_next = fsj_b0;
  sel_sample_next = 0;
  fil_current_change = true;
  fil_current_change_force = false;
  do_open_file_ready = false;
  slice_tunnel_switch_slice = 0;  // the new sample starts on its first slice
  beat_current = 0;
  if (!phase_change) {
    phase_new = phases[0];
    phase_change = true;
  }
  fork_set_partial = true;
  fork_set_maps_stale = true;
  fork_swap_go = false;
  fsj_state = FSJ_SWAPPED;
  __dmb();
  fork_swap_req = 0;
  fork_set_swap_us = time_us_32() - t1;
  restore_interrupts(irq);
  metadata_next_free_old();
  fork_set_swaps++;
  fork_set_switches++;
  return true;
}

// Main loop, 0.27.0: the bank change's swap. True when it was made.
static bool fork_bank_swap_run(void) {
  if (metadata_next_state() != NX_READY) return false;
  if (!fork_core1_hold()) return false;
  uint32_t irq = save_and_disable_interrupts();
  uint32_t t1 = time_us_32();
  bool ok = metadata_next_publish_sample();
  if (ok) {
    sel_bank_next = fsj_b0;
    sel_sample_next = fsj_s0;
    fil_current_change = true;
    fil_current_change_force = false;
    do_open_file_ready = false;
    // the CC wins over a slice tunnel's way back
    slice_tunnel_switch_slice = -1;
    slice_tunnel_return_beat = -1;
    // beat 1's jump, if the park held it back: the block switches on it
    // (the old sample's beat-1 slice maps to the new one's)
    if (fork_swap_held) phase_change = true;
    fork_set_partial = true;
    fsj_state = FSJ_SWAPPED;
  }
  fork_swap_go = false;
  fork_swap_held = false;
  __dmb();
  fork_swap_req = 0;
  fork_bank_swap_us = time_us_32() - t1;
  restore_interrupts(irq);
  if (!ok) {
    // the catalogue entry changed under the read: the old path
    metadata_next_reset();
    fsj_state = FSJ_IDLE;
    sel_bank_next = fsj_b0;
    sel_sample_next = fsj_s0;
    fil_current_change = true;
    fork_bank_slow++;
    return false;
  }
  fork_bank_swaps++;
  return true;
}

// Main loop, 0.27.0: a CC 89/90 selection that a bank job can prepare
static bool fork_bank_wanted(int16_t sel) {
  if (sel < 0 || playback_stopped || sel == fsj_bank_failed) return false;
  uint8_t bank = (uint8_t)(sel >> 8), sample = (uint8_t)(sel & 255);
  return bank != sel_bank_cur && metadata_selection_valid(bank, sample) &&
         !metadata_ready(bank) && !bank_transition_busy() && !fork_set_partial &&
         fork_set_request < 0 && fork_set_pending < 0;
}

// Main loop, 0.27.0: the bank job's states (fork_set_service)
static void fork_bank_service(void) {
  int16_t want = ecto_select_pending;
  int16_t sel = fsj_bank_sel();
  switch (fsj_state) {
    case FSJ_READ: {
      unsigned st = metadata_next_state();
      if (want != sel) metadata_next_cancel();
      size_t need = metadata_next_need();
      if (need) {
        void *p = malloc(need);
        metadata_next_give(p);
      }
      if (st == NX_READY) {
        fork_bank_ready_ms = (time_us_32() - fsj_started_us) / 1000;
        fsj_state = FSJ_READY;
      } else if (st == NX_FAILED || st == NX_CANCELLED) {
        bool cancelled = st == NX_CANCELLED && metadata_next_error() != META_MEMORY;
        if (!cancelled) {
          printf("[bank] bank %u sample %u: preload failed (%u)\n", fsj_b0 + 1,
                 fsj_s0 + 1, metadata_next_error());
          fsj_bank_failed = sel;
        }
        metadata_next_reset();
        fsj_state = FSJ_IDLE;
      }
      break;
    }
    case FSJ_READY:
      if (fork_swap_go) {
        if (!bank_transition_busy() && fork_bank_swap_run()) {
          printf("[bank] bank %u: swapped in %lu us\n", fsj_b0 + 1,
                 (unsigned long)fork_bank_swap_us);
        } else if (fsj_state == FSJ_READY &&
                   (uint32_t)(time_us_32() - fork_swap_go_us) > 50000) {
          // missed this beat 1: ask again for the next one
          fork_swap_go = false;
          fork_swap_held = false;
          if (ecto_select_pending < 0) ecto_select_pending = sel;
        }
      } else if (want != sel) {
        metadata_next_reset();
        fsj_state = FSJ_IDLE;
      }
      break;
    case FSJ_SWAPPED:
      // the block has switched (or the transport stopped and the silent
      // switch opened it): the rest of the bank, in the background
      if (sel_bank_cur == fsj_b0 && sel_sample_cur == fsj_s0) {
        // the old bank's details go before the arena is reused, with the
        // audio core parked after the block that switched and this core's
        // interrupts off, so no reader on either core holds one
        if (!fork_core1_hold()) break;  // the next pass
        uint32_t irq = save_and_disable_interrupts();
        metadata_commit_sample(fsj_b0);
        restore_interrupts(irq);
        fsj_bank_result = 0;
        fsj_bank_begun = false;
        fsj_bank_started_us = time_us_32();
        __dmb();
        fsj_state = FSJ_BANK;
        fork_core1_release();
      }
      break;
    case FSJ_BANK:
      if (fsj_bank_result == 1) {
        metadata_free_sample_preload();
        fork_bank_load_ms = (time_us_32() - fsj_bank_started_us) / 1000;
        fsj_state = FSJ_IDLE;
        printf("[bank] bank %u loaded, %lu ms\n", fsj_b0 + 1,
               (unsigned long)fork_bank_load_ms);
      } else if (fsj_bank_result == 2) {
        // the bank transition reloads it the old way (lib/bank_transition_impl.h)
        printf("[bank] bank %u: load failed, reloading\n", fsj_b0 + 1);
        fork_set_partial = false;
        fork_bank_reload = true;
        fsj_state = FSJ_IDLE;
      }
      break;
    default:
      fsj_state = FSJ_IDLE;
      break;
  }
}

static void fork_set_job_cancel(void) {
  if (fsj_state == FSJ_READ) {
    metadata_next_cancel();
  } else if (fsj_state == FSJ_CHDIR && fsj_cwd_result) {
    fsj_state = FSJ_IDLE;
  } else if (fsj_state == FSJ_READY) {
    metadata_next_reset();
    fsj_state = FSJ_IDLE;
  } else if (fsj_state == FSJ_FAILED) {
    fsj_state = FSJ_IDLE;
  }
}

// The new set's seek maps, while stopped (as audio_media_poll's map jobs).
static void fork_set_maps_service(void) {
  if (!fork_set_maps_stale || fsj_state != FSJ_IDLE || bank_transition_busy() ||
      !playback_stopped || !audio_callback_in_mute || !audio_media_try_quiet())
    return;
  if (playback_stopped) {
    uint32_t t0 = time_us_32();
    sd_card_t *card = sd_get_by_num(0);
    seek_maps_detach(&fil_current);
    FRESULT fr = seek_maps_prepare(&card->state.fatfs, card->state.CID,
                                   card->state.sectors, fil_current_name);
    if (fr == FR_DISK_ERR) {
      seek_maps_unmount();
      f_unmount(card->pcName);
      run_mount();
    }
    if (fil_is_open) seek_maps_attach(&fil_current, fil_current_name);
    fork_set_maps_stale = false;
    fork_set_prepare_us = time_us_32() - t0;
  }
  audio_media_release();
}

// Main loop, every pass (and while it waits for beat 1).
static void fork_set_service(void) {
  // 0.27.0: a CC 89/90 change to another bank (also with no sets/)
  if (fsj_state != FSJ_IDLE && fsj_kind == FSJ_KIND_BANK) {
    fork_bank_service();
    fork_set_maps_service();
    return;
  }
  if (fsj_state == FSJ_IDLE && fork_bank_wanted(ecto_select_pending)) {
    int16_t sel = ecto_select_pending;
    if (metadata_next_start_sample((uint8_t)(sel >> 8), (uint8_t)(sel & 255))) {
      fsj_b0 = (uint8_t)(sel >> 8);
      fsj_s0 = (uint8_t)(sel & 255);
      fsj_kind = FSJ_KIND_BANK;
      fsj_started_us = time_us_32();
      __dmb();
      fsj_state = FSJ_READ;
      return;
    }
    fsj_bank_failed = sel;  // no details to read: the old path on beat 1
  }
  if (!fork_sets_on) return;
  int16_t want = fork_set_pending;
  if (want >= 0 && want == fork_set_cur && fsj_state != FSJ_SWAPPED &&
      fsj_state != FSJ_BANK) {
    // back to the playing set before the change happened: nothing to do
    fork_set_pending = -1;
    fork_set_job_cancel();
  }
  switch (fsj_state) {
    case FSJ_IDLE:
      if (want >= 0 && want != fork_set_cur && !bank_transition_busy() &&
          !fork_set_partial && fork_set_request < 0) {
        fsj_kind = FSJ_KIND_SET;
        fsj_s0 = 0;
        fsj_set = want;
        fsj_cwd_result = 0;
        fsj_waited = 0;
        fsj_started_us = time_us_32();
        __dmb();
        fsj_state = FSJ_CHDIR;
      }
      break;
    case FSJ_CHDIR:
      if (want != fsj_set) {
        if (fsj_cwd_result) fsj_state = FSJ_IDLE;
      } else if (fsj_cwd_result == 1) {
        bool started = metadata_next_start();
        __dmb();
        fsj_state = started ? FSJ_READ : FSJ_FAILED;
      } else if (fsj_cwd_result == 2) {
        printf("[sets] set %u: no folder\n", fsj_set + 1);
        fsj_state = FSJ_FAILED;
      }
      break;
    case FSJ_READ: {
      unsigned st = metadata_next_state();
      if (want != fsj_set) metadata_next_cancel();
      size_t need = metadata_next_need();
      if (need) {
        void *p = malloc(need);
        metadata_next_give(p);
      }
      if (st == NX_READY) {
        fsj_b0 = (uint8_t)metadata_next_first_bank();
        fork_set_ready_ms = (time_us_32() - fsj_started_us) / 1000;
        fsj_state = FSJ_READY;
        printf("[sets] set %u read in the background, %lu ms\n", fsj_set + 1,
               (unsigned long)fork_set_ready_ms);
      } else if (st == NX_FAILED || st == NX_CANCELLED) {
        bool cancelled = st == NX_CANCELLED && metadata_next_error() != META_MEMORY;
        printf("[sets] set %u: background read %s (%u)\n", fsj_set + 1,
               cancelled ? "cancelled" : "failed", metadata_next_error());
        metadata_next_reset();
        fsj_state = cancelled ? FSJ_IDLE : FSJ_FAILED;
      }
      break;
    }
    case FSJ_READY:
      if (want != fsj_set && !fork_swap_go) {
        metadata_next_reset();
        fsj_state = FSJ_IDLE;
      } else if (fork_swap_go) {
        if (!bank_transition_busy() && fork_swap_run()) {
          printf("[sets] set %u: swapped in %lu us\n", fork_set_cur + 1,
                 (unsigned long)fork_set_swap_us);
        } else if ((uint32_t)(time_us_32() - fork_swap_go_us) > 50000) {
          // missed this beat 1: ask again for the next one
          fork_swap_go = false;
          fork_set_pending = fsj_set;
        }
      }
      break;
    case FSJ_SWAPPED:
      // the old sample is gone once the block has switched (or the
      // transport stopped and the silent switch opened the new one)
      if (sel_sample_cur != fsj_ghost || sel_bank_cur != fsj_b0) {
        if (!metadata_arena_fit()) {
          // no memory for the bank: the slow path reloads the set
          fork_set_partial = false;
          fork_set_reload = true;
          fsj_state = FSJ_IDLE;
          break;
        }
        fsj_bank_result = 0;
        fsj_bank_begun = false;
        fsj_bank_started_us = time_us_32();
        __dmb();
        fsj_state = FSJ_BANK;
      }
      break;
    case FSJ_BANK:
      if (fsj_bank_result == 1) {
        fork_set_bank_ms = (time_us_32() - fsj_bank_started_us) / 1000;
        fsj_state = FSJ_IDLE;
        printf("[sets] set %u: bank %u loaded, %lu ms\n", fork_set_cur + 1,
               fsj_b0 + 1, (unsigned long)fork_set_bank_ms);
      } else if (fsj_bank_result == 2) {
        printf("[sets] set %u: bank load failed, reloading\n", fork_set_cur + 1);
        fork_set_partial = false;
        fork_set_reload = true;
        fsj_state = FSJ_IDLE;
      }
      break;
    case FSJ_FAILED:
      if (want != fsj_set) fsj_state = FSJ_IDLE;
      break;
  }
  fork_set_maps_service();
}

// Main loop: the step before beat 1 with the swap ready. The caller then
// polls MIDI until fork_swap_go (or the step passes), so the swap is made
// within microseconds of beat 1 instead of a main-loop pass later.
static bool fork_set_wait_beat1(void) {
  bool ready = fsj_state == FSJ_READY &&
               (fsj_kind == FSJ_KIND_BANK
                    ? ecto_select_pending == fsj_bank_sel()
                    : fork_sets_on && fork_set_pending == fsj_set);
  return ready && !fork_swap_go && !playback_stopped && break_bar_tick >= 0 &&
         break_bar_line(1);
}

#endif
#endif
