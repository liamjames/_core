# How the firmware works (Ectocore fork)

A map of the running firmware for agents: what runs where, in what order,
who owns what, and which rules keep it from breaking. Read it before
changing anything that touches the audio core, the SD card, memory or
timing. Numbers (RAM, CPU, SD) are in [BUDGETS.md](BUDGETS.md); ideas for
making room are in [OPTIMISATIONS.md](OPTIMISATIONS.md).

Written from fork 0.25.1 (`f486dd0`, 19 December 2026) and updated for
0.25.2, build target `ectocore_beta_hardware`. File and function names are the ones to grep for.

## The chip and the build

- RP2040: two Cortex-M0+ cores, no FPU, no hardware divide beyond the SIO
  divider, 264 KB SRAM, code runs from external QSPI flash through a 16 KB
  XIP cache shared by both cores. Clock 200 MHz (`DO_OVERCLOCK`,
  `set_sys_clock_khz(200000)` in `main.c`).
- Everything the fork adds is behind `#ifdef INCLUDE_ECTOCORE`. The v0.3
  board's options are in `lib/cmake/ectocore_compile_definitions_v0.3.cmake`
  (`SAMPLES_PER_BUFFER=441`, `CORE1_PROCESS_I2S_CALLBACK`, `FILE_VARIATIONS=2`,
  `PICO_CORE1_STACK_SIZE=0x1000`, MIDI on unless `FORK_DEBUG_SERIAL`).
- `main.c` includes every library header into one translation unit (through
  `lib/includes.h`), so most "libraries" are header-only and share globals
  from `lib/globals.h`. The separate `.c` files are `lib/bank_metadata.c`,
  `lib/audio_seek_map.c`, `lib/audio_media_owner.c`, `lib/audio_profile.c`,
  `lib/audio_restart.c`, `lib/clock_latency.c`, `lib/hw_config.c`, the
  SD/FatFs driver in `lib/sdio/` and the I2S driver in
  `lib/my_pico_audio_i2s/`.

## Hardware on the v0.3 module

| What | How | Code |
|---|---|---|
| Audio out | I2S on PIO 0 (data GPIO 23, clock pins from GPIO 21, `AUDIO_CLK_GPIO`), DMA channel 0 | `lib/my_pico_audio_i2s/audio_i2s.c`, `lib/audio_pool.h` |
| SD card | SDIO 4-bit on PIO 1 (CMD 25, D0-D3 26-29), 25 MHz, no card detect, CRC checks off (`SKIP_SDIO_CHECKSUMS`) | `lib/hw_config.c`, `lib/sdio/` |
| Knobs and CV | MCP3208 SPI ADC on SPI 1 (pins 8-11), channels `MCP_*` in the cmake file. (`ADS7830_ADDR` is defined but the ADS7830 driver is not used on this board.) | `lib/mcp3208.h`, `lib/ectocore.h` |
| CV plug detect | GPIO 16 drives a pattern, the ADC reads it back | `lib/ectocore.h` (`magic_signal`) |
| Buttons | MODE 0, MULT 1, BANK 20, TAP 2 (pull-ups) | `lib/ectocore.h` |
| LEDs | WS2812 ring on GPIO 7 (PIO 0); TAP LED 3; two mode LEDs 12/13 | `lib/WS2812.h`, `lib/ectocore.h` |
| Clock | in GPIO 14 (edge IRQ), out 19, trigger out 18 | `lib/clock_input.h`, `lib/clockhandling.h` |
| MIDI | jack on GPIO 15 decoded by PIO 0 (`Onewiremidi`), USB MIDI (TinyUSB) | `lib/onewiremidi2.h`, `lib/midicallback.h` |
| Persistent state | last 4 KB flash sector: calibration and last bank/sample | `lib/flashmem.h`, `lib/persistent_state.h` |

## What runs where

```
core 0                                            core 1
------                                            ------
main() boot (below), then input_handling():      i2s_callback_loop (audio_i2s.c)
  while (1) { ~1 ms sleep per pass                 waits on the inter-core FIFO
    MIDI poll (USB tud_task, jack queue)           per DMA event: i2s_callback_func()
    sample-set service and beat-1 wait               own the SD card (audio_media_begin)
    stop save to flash (audio core parked)
    knobs, CV, plug detect, buttons                  set-swap park point
    bank/sample changes, savefile presets            render one 441-frame block
    ring LEDs, mode LEDs, CPU report (debug)         spare time: background SD steps
  }                                                  release the SD card (audio_media_end)
IRQs on core 0:
  repeating timer -> timer_step()  (~192 ticks per beat: the sequencer)
  GPIO 14 edge    -> gpio_callback() -> clock input
  DMA 0 (I2S)     -> audio_i2s_dma_irq_handler() -> FIFO push to core 1
  USB             -> TinyUSB device IRQ
```

- **Core 1 does only audio** and the SD work that has to be in step with
  it. Everything it runs per block starts in `i2s_callback_func`
  (`lib/audio_callback.h`), which is in RAM; several functions it calls are
  still in flash (list in [BUDGETS.md](BUDGETS.md#core-1-audio)).
- **`timer_step`** (`main.c`, RAM) is the sequencer. It runs in the timer
  IRQ every `314441 / bpm` µs (about 192 ticks per beat; 545 Hz at 170 BPM)
  and, with an external or MIDI clock, is pulled into phase by the clock
  handlers. It advances slices, runs the AMEN pattern (`lib/amen_turing.h`),
  the BREAK step logic (`lib/break_knob.h`, `lib/break_rhythm.h`,
  `lib/retrig_extreme.h`), the bar counter (`lib/break_bar.h`), clock and
  trigger outputs (the hits are counted by the audio core per block,
  `lib/trig_out.h`, since 0.28.0, after the repeats and fades of that block
  since 0.28.1) and beat-1 events (CC 89/90 changes, set swaps). When
  playback stops it asks for the bank/sample save, which the main loop
  writes (since 0.25.2).
- **`input_handling`** (`lib/ectocore.h`, RAM) never returns. It reads the
  controls and turns them into `sf->fx_active[]`, `sf->fx_param[][]`,
  `sel_bank_next`/`sel_sample_next` and the BREAK/AMEN knob state the timer
  reads.

## Boot sequence

`main()` in `main.c`, then `sdcard_startup()` in `lib/sdcard_startup.h`:

1. Clocks (USB PLL 96 MHz, then 200 MHz system), DCDC to PWM mode.
2. Buttons set up, **1 s wait**, BANK + TAP held = calibration mode.
3. `init_audio()`: I2S, the producer pool (3 buffers of 441 frames), one
   silent block queued, core 1 launched.
4. `sd_init_driver()`, random seed, the effect objects: `BeatRepeat_malloc`
   (46 KB), `TripletRepeat_malloc` (41 KB), `Ott_malloc`, `Comb_malloc`
   (16 KB), saturation, debouncers, tap tempo. These are the biggest heap
   blocks and sit at the bottom of the heap.
5. `sdcard_startup()`: mount (10 tries), envelopes, settings files from the
   card root (`check_setup_files`, `load_settings`), `SaveFile_malloc`, `fork_sets_detect` / `fork_sets_prepare` (enter
   `sets/001`, build any missing `index.bin`), `metadata_catalogue_scan`
   (every `.info` header, or the set's `index.bin`), restore bank/sample
   from flash, the save file, then the **startup hold**: 8 KB is malloc'd,
   the metadata arena is reserved, the hold is freed (so the rest of startup
   has room), and the first bank's slice details are loaded
   (`metadata_load_step` loop). Then the seek maps (`seek_maps_prepare`), the
   first sample is opened, playback state is set silent and the boot media
   guard is released (`audio_media_release`).
6. Back in `main()`: the timer starts at the saved tempo, the resonant
   filters are created and upstream's `INCLUDE_RGBLED` block makes the global `ws2812` (a
   driver on GPIO 23 and pio0 state machine 2; `input_handling` re-points
   that state machine to the ring on GPIO 7, so the BREAK and start/stop
   wheels drawn through the global reach the ring. Never leave it NULL:
   0.25.2 did and crashed at boot), then `input_handling()` sets up the controls
   (ADC, buttons, MIDI, clock IRQ, LEDs, `tusb_init`), shows the fork
   version on the ring and enters its loop.

## One audio block (core 1)

`i2s_callback_func` → `zeptocore_render_audio` (`lib/audio_callback.h`).
The order matters for the effects rules in [DESIGN.md](DESIGN.md):

1. `audio_media_begin()`: take the SD card if core 0 is not holding it;
   otherwise render silence.
2. `fork_swap_park()`: wait here if core 0 is swapping the sample set.
3. Read the source: `f_lseek` (fast seek with the cluster map) and `f_read`
   of `samples_to_read` frames from the current `.wav` (1,768 bytes per
   block for stereo at 1x, more when pitched up), or the realtime stretch
   path (`lib/realtime_stretch.h`).
4. `BeatRepeat_process` once per block (BREAK 7; it keeps state, so never
   per stream), then `process_source_fx` once per playback stream:
   saturation, shaper, fuzz, bitcrush and the fork's BREAK tone effects
   (`lib/break_tone.h`).
5. Resample to 441 frames with the slice fades (`lib/slice_fade.h`); a slice
   jump renders the old and new streams in the same block.
6. Filter (`ResonantFilter_update`, BREAK sweeps), pan, the triplet repeat
   (`TripletRepeat_process`, BREAK 5), comb (BREAK 6), the digital effects,
   the **OTT** (`Ott_process`; profiled under the `reverb` stage name), the
   output limiter (`lib/output_limiter.h`), then 32-bit to 16-bit and
   `give_audio_buffer`.
7. `fork_set_background()`: one more SD step for the next sample set or the
   background bank load, only if this block used less than half its time.
8. `audio_media_end()`: hand the SD card back if core 0 asked for it.

Output latency: one queued block plus the block being rendered, 10-20 ms.

## Sample data in memory

```
banks[16] -> SampleList { num_samples, valid_slots, sample[] }
               sample[i].snd[0] -> SampleInfo (48 B, always resident)
                                   size, bpm, flags, slice_num, marker counts,
                                   checksum of the .info, detail_bytes
                                   slice_start/stop/type, transients -> arena
```

- **Catalogue**: one `SampleInfo` (48 B) and one `Sample` (8 B) per sample
  on the card (or in the set), one allocation per bank (`metadata_scan_files`
  in `lib/bank_metadata.c`). 256 samples = 14.3 KB.
- **Detail arena**: one allocation sized for the bank with the most detail
  bytes (slice starts, stops, types, transient markers). Only the playing
  bank's details are in it. A bank change invalidates, reloads
  (`metadata_load_begin` / `metadata_load_step`, one file operation per
  step) and publishes with a generation counter (`metadata_publish`,
  `metadata_ready`, `metadata_generation`). Per sample: `8 x slices`
  + `slices` + 12 + `2 x markers` per lane, each rounded up to 4 bytes.
- **Sample sets** (`lib/fork_sets.h`, `lib/fork_set_swap.h`): `sets/NNN` is
  made the FatFs current directory, so every relative path is that set's.
  Each set has `index.bin` (magic `ESI2`, 16-byte header, 32-byte record
  per sample) so its catalogue reads in one file. A gap-free change reads
  the next set's catalogue into a second allocation in the audio core's
  spare time, then swaps pointers at a beat-1 block while core 1 is parked.
- **Gap-free bank changes** (0.27.0, same file, `FSJ_KIND_BANK`): a CC
  89/90 to another bank reads that one sample's details into a small block
  (`metadata_next_start_sample`); at the beat-1 swap the sample's catalogue
  entry points at it and its bank counts as ready beside the playing one
  (`resident2` in `lib/bank_metadata.c`), so the block switches as on a
  step. After the switch the control core, with core 1 parked, makes the
  new bank the resident one (`metadata_commit_sample`); the rest of it
  loads in the background (`metadata_bg_*`) and the block is freed. Until
  then `fork_set_partial` holds every other selection back.
- **Seek maps** (`lib/audio_seek_map.c`): cluster maps for fast `f_lseek`,
  kept in `.core_seek` on the card, 3.8 KB of state.
- **Save files** (`lib/savefile.h`): `SaveFile` plus 3 x 16 `Sequencer`
  records, read and written on the card. The Ectocore cannot record or
  play sequences (no `Sequencer_add` is linked, nothing sets
  `sequencerhandler[].playing`), so since 0.25.2 all 48 slots point at one
  static empty record; files keep their layout.

## Ownership and concurrency rules

Break one of these and the module crashes or glitches, often only on the
hardware.

- **One FatFs user at a time.** FatFs is built non-reentrant
  (`FF_FS_REENTRANT 0`). Core 1 owns the card while it plays
  (`audio_media_begin` / `audio_media_end` in `lib/audio_media_owner.c`).
  Core 0 must `audio_media_acquire()` (waits for a block boundary) or
  `audio_media_try_quiet()` before any file call, and release after. At
  boot core 0 holds a guard of depth one until `audio_media_release()`.
- **Timer to audio by sequence counters and published phases**, never
  locks: `phase_publish_at`, `TripletRepeat` `*_seq` fields, the set swap's
  park handshake (`fork_swap_park`, `fork_swap_go`).
- **Per-stream versus per-block effects** (AGENTS.md): `process_source_fx`
  runs once per stream, so stateful effects run once per block.
- **malloc is shared**: newlib malloc behind a mutex (`PICO_USE_MALLOC_MUTEX`),
  in flash. FatFs does not use it (`ff_memalloc` hands out one fixed
  workspace, `lib/sdio/ff15/source/ffsystem.c`). Allocate on core 0 (the
  set swap does: `metadata_next_give`).
- **Flash writes** (`write_struct_to_flash`) disable core 0's interrupts
  only. Core 1 must not fetch from flash during the erase, so it has to be
  parked first: `fork_core1_hold()` / `fork_core1_release()` in
  `lib/fork_set_swap.h` (main loop only; the park point is RAM code at the
  start of `i2s_callback_func`). The stop save does this since 0.25.2
  (`fork_state_save_service`). Since 0.15.1 a MIDI stop does not save; a
  stop from the module does. The calibration save runs only in calibration
  mode, where audio is not started.
- **Code placement**: anything hot on core 1 belongs in RAM
  (`__not_in_flash_func`, or `FORK_RAM` from `lib/fork_ram.h` in upstream
  files shared with the Zeptocore). RAM code costs heap (see
  [BUDGETS.md](BUDGETS.md)).
- **No new heap at play time** on core 1. Allocate at boot or on core 0,
  and check the free heap first: the 0.25.0 silent boot was a heap
  failure.

## Where to look for things

| To change | Start at |
|---|---|
| What a knob, CV or button does | `input_handling` in `lib/ectocore.h` |
| What happens on a clock step, beat 1, bar line | `timer_step` in `main.c`, `lib/break_bar.h` |
| BREAK effects: when and which | `lib/break_knob.h`, `lib/break_intensity.h` |
| AMEN pattern | `lib/amen_turing.h` |
| The audio chain | `zeptocore_render_audio` in `lib/audio_callback.h` |
| MIDI CCs, clock, start/stop | `lib/midicallback.h`, `ectocore_midi_poll` in `lib/ectocore.h` |
| Bank/sample loading, `.info` parsing, `index.bin` | `lib/bank_metadata.c` |
| Bank changes (fade, load, fade in) | `lib/bank_transition.h`, `lib/bank_transition_impl.h` |
| Sample sets | `lib/fork_sets.h`, `lib/fork_set_swap.h`, [SETS.md](SETS.md) |
| Boot, settings files, startup memory | `lib/sdcard_startup.h` |
| CPU and SD measurements | `lib/cpu_report.h` (`_cpu` build), `lib/audio_profile.h` stage names |
| Memory, flash and stack figures | `dev/fork-budget/budget.py`, [BUDGETS.md](BUDGETS.md) |
