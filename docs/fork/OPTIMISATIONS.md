# Optimisation candidates (Ectocore fork)

Found in the 19 December 2026 audit of 0.25.1. **Built in 0.25.2** (the
owner's choice: stability plus heap and CPU wins): S1, S2, S3, R1, C1;
S3 was undone in 0.25.3 (boot crash).
R5 turned out to be unnecessary. The rest wait for the owner; each item
that changes the firmware gets its own version bump, changelog entry and
hardware test as usual. Figures
come from [BUDGETS.md](BUDGETS.md); how the parts fit is in
[ARCHITECTURE.md](ARCHITECTURE.md).

Each item says what it saves, whether anything can be heard, the risk,
and how to test it. "No sound change" means the audio output should be
bit-for-bit the same in normal play.

## Suggested order

1. ~~S1, S2, R1, C1~~: done in 0.25.2 (S3 undone in 0.25.3) (about 8.5 KB more free heap net).
2. **B1** (boot about 3 s faster on a card without `sets/`).
3. The rest when a feature needs the room (bank preload, more slices per
   sample) or a `_cpu` run shows the CPU is short.

## Stability

### S1. The flash save on stop runs while core 1 plays

**Done in 0.25.2.**

- **What:** when playback stops from the module (not a MIDI stop),
  `timer_step` calls `PersistentState_save` in the timer IRQ. That erases
  and rewrites the last flash sector (`write_struct_to_flash`,
  `lib/flashmem.h`) with core 0's interrupts off. Core 1 is not paused: if
  it needs any code or table from flash during the erase (the OTT, the beat
  repeat, FatFs, the saturation table, all in flash; see BUDGETS.md), the
  fetch is invalid and the module can hard-fault or lock up. It most likely
  works because those functions are usually already in the XIP cache, which
  can still answer while the flash is busy.
  Core 0's interrupts are also off for the whole erase (tens of ms,
  hundreds at worst on some chips), so the I2S DMA IRQ, the clock input and
  MIDI bytes can be missed right at a stop. 0.15.1 stopped saving on MIDI
  stops for this reason.
- **Fix, option A (recommended):** set a flag in the IRQ and do the save
  from the main loop, with core 1 parked in RAM at the start of its block
  for the few tens of ms, reusing the set swap's park handshake
  (`fork_swap_park` in `lib/fork_set_swap.h`). The SDK's
  `flash_safe_execute` / `multicore_lockout` are not a drop-in here: they
  use the inter-core FIFO, which the audio driver already uses for its
  block events.
- **Fix, option B:** keep the last bank/sample in a small file on the card
  instead (written under the normal SD ownership), and leave flash for the
  calibration only.
- **Sound:** none. Possibly one silent block at the stop, which is already
  silent.
- **Risk:** low. **Test:** 50 stop/start cycles from TAP and from the clock,
  power-cycle, check the module comes back on the last bank/sample.

### S2. Core 0 runs past its nominal 2 KB stack

**Done in 0.25.2.**

- **What:** the worst static paths on core 0 are about 3.3 KB (save-file
  load and save from the main loop, settings at boot) plus up to ~0.5 KB of
  IRQ frames, against a 2 KB stack. It survives only because the 2 KB
  below the stack in scratch Y is unused; past that is the live top of core
  1's stack.
- **Fix:** add `PICO_STACK_SIZE=0x1000` to the v0.3 cmake file. That
  claims the unused 2 KB formally and costs no RAM, and 4 KB covers the
  worst path found. For more margin, make the big locals static (this moves
  their bytes to `.bss`, so it costs heap):
  the `SaveFile` copy and `FIL` in `SaveFile_load` / `SaveFile_save`
  (`lib/savefile.h`), the `DIR` and `FILINFO` in `load_settings`
  (`lib/sdcard_startup.h`), and the tables and state in `input_handling`'s
  1.1 KB frame (it never returns, so static is equivalent). That roughly
  halves the worst path for about 2 KB of heap.
- **Optional, debug builds only:** paint both stacks at boot and print the
  high-water marks in the `_cpu` report, so real use is measured instead of
  estimated.
- **Sound:** none. **Risk:** very low. **Test:** boot, load and save a
  preset, `_cpu` build shows the marks.

### S3. A stray LED driver on the audio data pin at boot

**Done in 0.25.2, undone in 0.25.3: it crashed the module at boot.** The
global `ws2812` this block makes is not stray: `set_cv_start_stop()` and
`break_set()` draw the wheels through it, and since both drivers use
pio0 state machine 2, those frames reach the ring once `input_handling`
re-points the state machine to GPIO 7. To retry S3, point the global at
the ring driver in `input_handling` instead (a second LED buffer then goes
away too) and test the wheels on the module.

- **What:** `main()` still has upstream's `INCLUDE_RGBLED` block, which
  creates a WS2812 driver on GPIO 23 (`WS2812_new(23, pio0, 2)`) and sends
  it one frame. On this board GPIO 23 is the I2S data line to the DAC
  (`AUDIO_DIN_GPIO`), already running. `input_handling` then creates the
  real ring driver on GPIO 7 with the same state machine. The I2S state
  machine takes the pin back on its next bit, so the likely effect is a
  short burst on the DAC line at power-on (a possible click), a second copy
  of the WS2812 PIO program and 92 B of heap.
- **Fix:** skip that block on the Ectocore. **Sound:** at most removes a
  boot click. **Risk:** very low. **Test:** power-on, ring LEDs and audio.

## RAM (heap headroom)

About 22 KB of heap is free in steady state with the 256-sample card (0.25.2; 14 KB in 0.25.1). Bank
preload (SETS.md step 3), 64-slice samples or a second arena all need more.

### R1. 48 unused sequencers: 10.5 KB

**Done in 0.25.2.**

- **What:** `SaveFile_malloc` allocates 3 x 16 `Sequencer` (224 B each,
  10,752 B). The Ectocore has no way to record a sequence (`Sequencer_add`
  is not even linked); they are only filled by loading a save file.
- **Fix:** on the Ectocore, allocate none, step none, and on load read the
  sequencer records into one scratch record and drop them, so the save-file
  format on the card stays the same.
- **Sound:** none, unless a save file made on a Zeptocore with sequences
  is loaded (those sequences would no longer play; the Ectocore cannot make
  them).
- **Risk:** low. **Test:** boot with a save file on the card (the
  Ectocore has no preset controls; save files are read only at power-on).

### R2. The main loop in RAM: 15.2 KB

- **What:** `input_handling` is `__not_in_flash_func`, 15.2 KB of SRAM for
  code with no hard deadline (it sleeps 1 ms per pass).
- **Fix:** take it out of RAM (drop the attribute; keep `timer_step` and
  the audio code in RAM). Since 0.25.2 the stop save runs from this loop
  (`fork_state_save_service`): the code from the park to the end of the
  flash write must stay in RAM, so move that part out first.
- **Sound:** none. **Risk:** medium-low: the main loop then shares the
  16 KB XIP cache with core 1's flash code, which could raise core 1's
  worst block. Compare `_cpu` max load before and after.
- **Test:** `_cpu` build, BREAK fully right at 180 BPM, compare max load
  and over-budget count.

### R3. Comb buffer as 16-bit: 8 KB

- **What:** `Comb` keeps 2 x 2,000 `int32` (16 KB). As `int16` with
  saturation it would be 8 KB.
- **Sound:** possibly, at high feedback. The comb is a standing "keep as it
  is" decision, so this needs the owner's OK, a model run in
  `dev/fork-sim/` and a listen. Low priority.

### R4. A slimmer catalogue: ~5 KB on a 256-sample card

- **What:** every sample keeps a 48-byte `SampleInfo` plus an 8-byte
  `Sample` with two variant pointers, of which only the first is used.
  The fields needed while a bank is not playing fit in about 28 bytes.
- **Sound:** none. **Risk:** medium: the structures are used all over
  upstream code. Worth it only if sets with 16 banks each are planned (a
  gap-free set change holds two catalogues at once).

### R5. FatFs long-name buffer (not needed)

The audit assumed `FF_USE_LFN 3` meant a malloc per file call. It does
not here: upstream's `ff_memalloc` (`lib/sdio/ff15/source/ffsystem.c`)
hands out one fixed 1,124-byte workspace in `.bss`, never the heap. Nothing
to do. (Shrinking `FF_MAX_LFN` from 255 would save under 1 KB of `.bss`.)

### R6. Smaller wins

- I2S silence buffer is 576 frames (2.3 KB) for 441-frame blocks: ~0.5 KB.
- Bigger idea, owner's call: the beat repeat (46 KB, BREAK 7) and triplet
  repeat (41 KB, BREAK 5) could share one buffer only if they never run at
  the same time. Today they can, so this is a design change, not an
  optimisation.

## CPU

Measure first: the per-stage figures in a `_cpu` run (ROADMAP.md open
item 1) will say which of these matter.

### C1. Hot audio code in flash

**Done in 0.25.2.**

- **What:** core 1 calls `Ott_process` (1.2 KB, every block),
  `BeatRepeat_process` and `BeatRepeat_peek` (0.7 KB, every block) and
  `transfer_doublesine` (0.2 KB, once per sample while saturation is on)
  from flash. A cache miss stalls the audio core, and the same code is what
  makes S1 dangerous.
- **Fix:** mark the four `__not_in_flash_func`: ~2.1 KB of heap.
- **Sound:** none. **Risk:** low. **Test:** `_cpu` stage figures before and
  after (`reverb` = OTT, `beat`, `saturate`).

### C2. Saturation curve in flash

- **What:** saturation reads a 16 KB flash table per sample. Moving it to
  RAM costs 16 KB; a 1-2 KB table with interpolation in RAM would sound
  almost the same but needs a model run. Only if C1's figures show
  `saturate` is expensive.

### C3. Double-precision maths in `update_fx`

- **What:** `update_fx` (3.3 KB, in flash) uses `double` soft-float
  (`ddiv`, `dmul`) and is called from the audio core. If the `_cpu` run
  shows it in slow blocks, rewrite the hot part in integer or `float`.
  Same sound if done carefully.

### C4. More in the CPU report (debug builds only)

- Core 0 main-loop period (mean, max), stack high-water marks (S2), and
  the minimum free heap and largest free block (`mallinfo` walk) in the
  `[sd]` line. No change to release builds.

## Boot and SD

### B1. An index for a card without `sets/`

- **What:** `index.bin` is used only inside sample sets. A card without
  `sets/` reads every `.info` at boot: about 11 ms each, ~2.9 s for the
  owner's 256-sample card.
- **Fix:** use the same index for the card root (`metadata_index_enabled`
  on with no sets), checked against the listing fingerprint on every boot
  as sets are, so a card edited on a PC is rescanned once.
- **Sound:** none; boot about 2.8 s faster. The firmware writes one new
  file, `index.bin`, in the card root. **Risk:** low-medium (the index code
  is already tested on sets). **Test:** boot twice, edit a bank on the PC,
  boot again (rescans), check the samples.

### B2. The 1 s wait at power-on

- `main()` waits 1 s before checking for calibration mode (BANK + TAP).
  200 ms would do for a held button. Upstream behaviour; small win.
