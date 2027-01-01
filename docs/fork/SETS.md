# Sample sets: scope and progress

Step 1 is built in 0.22.0 (the owner found it works, apart from the short
gap on a set change, 18 December 2026). Step 2, with the first sample
preloaded so the change has no gap, is built in 0.23.0, and since 0.24.0
every set is indexed at power-on, so first visits are gap-free too (both
untested on the module). Steps 3–4 are planned.

Owner request, 15 December 2026: more than 16 banks on one card. **CC 90
picks a set of 8 banks** (up to 128 sets). **CC 89 picks a bank (1–8) and a
sample in the current set.** Changing set should not drop the audio: the new
set loads in the background and the switch lands on a downbeat.

This page records how the firmware handles banks today, what limits that,
and the changes the feature needs. Nothing here is built yet.

## How banks work today (core 8.1.0 + fork 0.19.0)

- **Card layout:** `bank1/` … `bank16/`, each with up to 16 samples:
  `bankN/<slot>.0.wav`, plus `bankN/<slot>.0.wav.info` (metadata: header,
  slice starts and stops, slice types, transients). The sample manager
  writes this layout.
- **Audio streams from the card.** No audio is held in RAM.
- **At power-on**, `metadata_catalogue_scan()` (`lib/bank_metadata.c`)
  opens and reads **every** `.info` file in full: it hashes it and works
  out how much detail memory it needs. It also runs `f_stat` on every `.wav`. That is up to 256
  opens, 256 full reads and 256 stats. It keeps a catalogue entry per
  sample (`SampleInfo`, about 60 bytes, so about 15 KB for 256 samples),
  and sizes one detail arena to the largest bank.
- **Only one bank's details** (slice tables, transients) are in RAM at a
  time. A bank change (`lib/bank_transition_impl.h`) fades the audio out,
  takes the filesystem, loads the new bank's `.info` files into the arena,
  and fades back in. That load was the short gap heard on a CC 89 change to
  another bank until 0.27.0, which reads the new sample's details ahead
  and loads the rest of the bank after the swap (see step 3).
- **Fixed limits in code:** `banks[16]`, 16 slots per bank (a 16-bit slot
  mask), paths built as `bank%u/...`.

## What limits more banks

| Limit | Today | With sets |
|---|---|---|
| Hardware (RP2040, SD card) | Not the limit. FAT32 holds thousands of folders. | Same |
| RAM (264 KB in total) | Catalogue for 256 samples (~15 KB) + one bank's details | One set's catalogue is 128 samples (~8 KB). A catalogue for all 128 sets (16,384 samples, ~1 MB) is impossible; one set at a time is fine. |
| Reading the card | Every `.info` file is read in full at boot | A set change would need the same for 128 files: the real cost, and why an index file matters |
| Code | Fixed at 16 banks of 16 | Paths and catalogue become set-aware |

## A better layout: one index file per set

Reading 128 separate files means 128 opens and directory lookups plus all
their slice data. Only the header fields are needed to build the catalogue.
The slice data is needed only when a bank actually plays. So:

- **`setNNN/index.bin`, one per set.** One fixed record per slot (8 banks × 16
  slots = 128 records, about 32 bytes each, **about 4 KB**). Each record
  holds what the catalogue needs: size, BPM and play-mode flags, slice
  count, splice settings, transient counts, detail bytes, and the `.info`
  file's length and checksum.
  - A set change becomes **one open and eight 512-byte reads**, instead of
    128 opens and full reads.
- **Built by the firmware, kept as a cache.** The firmware already writes
  cache files to the card (the seek maps in `lib/audio_seek_map.c`, the
  save file). If `index.bin` is missing, the firmware builds it once, the
  slow way, and writes it. No sample manager change is needed to start.
- **Self-checking.** When a bank's details load, the `.info` files are read
  anyway; if a checksum no longer matches its index record, that record is
  rewritten. A sample swapped on the card heals on first play, without a
  scan of the whole set.
- **Optional, later: one detail file per bank** (`bankN/slices.bin`, the
  16 samples' slice tables packed together). This turns a bank load into one
  sequential read, which helps the background preload below.

Card layout, with the old layout kept working:

```
sets/001/bank1/0.0.wav, 0.0.wav.info, ...
sets/001/bank2/...
sets/001/index.bin        (built by the firmware)
...
sets/128/...
bank1/ ... bank16/        (no sets/ folder: today's 16-bank behaviour,
                           CC 90 = banks 9-16 as in 0.19.0)
```

## Seamless switching: what has to change

1. **Background reads in the audio core's spare time.** The audio core owns
   the filesystem while it streams. There is a pattern for this already:
   `AUDIO_PREPARE_NEXT` in `lib/audio_callback.h` does at most one small SD
   step per block, and only when the block left headroom. Reading a 4 KB
   index takes 8 such steps, about 80 ms at 10 ms blocks.
2. **Two catalogues.** Build the next set's catalogue beside the current one
   (about 8 KB each), then swap the `banks[]` pointers on the downbeat.
3. **Bank preload.** Load the next bank's details into a second arena in
   the same background steps. The swap on beat 1 then needs no fade. This
   also gives **gap-free CC 89 changes to another bank**, and is the base
   for the planned **knob bank and sample changes on the downbeat**
   (ROADMAP item). Its RAM cost is a second arena sized to the largest bank:
   about 6 KB for 16 samples of 32 slices, up to about 37 KB for 16
   samples of 255 slices.
4. **Swap on the downbeat**, through the same hook in `main.c` that CC 89/90
   use since 0.19.0 (`break_bar_line()`).

## Changes by file

| File | Change |
|---|---|
| `lib/bank_metadata.c/.h` | Set-aware paths; read, build and write `index.bin`; catalogue from the index; second catalogue and arena; stepwise loading |
| `lib/bank_transition_impl.h` | A swap to a preloaded bank or set without the fade-out/load/fade-in |
| `lib/audio_callback.h` | Schedule background steps in block headroom (like `AUDIO_PREPARE_NEXT`) |
| `lib/sdcard_startup.h` | Find `sets/`; start in set 1 (or the saved set) |
| `lib/midicallback.h` | With `sets/`: CC 90 = set (0–127), CC 89 = bank 1–8 + sample. Without: as 0.19.0 |
| `lib/ectocore.h` | BANK knob range is 8 banks of the current set (no ring display for the set) |
| `main.c` | Swap set or bank on the downbeat |
| `lib/savefile.h` | Remember the set at power-off (`TAP + MULT` save) |
| `sample-manager/` | Later: export to `sets/NNN/` (until then, copy `bank1`–`bank8` folders into set folders by hand) |
| `test/` | Host tests: index build, read, staleness and repair; set-aware paths |

## Steps

0. **Measure on the module** with a serial debug build: power-on scan time,
   bank load time (`metadata_status.transition_us`), free heap. These set
   the arena budget and show what the index saves. Since 0.21.1 the `_cpu`
   build prints these as `[sd]` lines (`lib/cpu_report.h`); results go in
   "Measurements" below.
1. **Index file + sets with a stop.** `sets/` layout, `index.bin` cache,
   CC 90 set select that stops briefly to load. Usable on its own.
   **Built in 0.22.0** (`lib/fork_sets.h`, `lib/bank_metadata.c`,
   `lib/bank_transition_impl.h`). Instead of set-aware paths, the set's
   folder becomes the current directory, so every relative path is the
   set's. The index's staleness check is a fingerprint of the bank
   folders' listings rather than per-record repair.
2. **Background set load + swap on the downbeat.** **Built in 0.23.0**
   (`lib/fork_set_swap.h`, `lib/bank_metadata.c` `metadata_next_*` and
   `metadata_bg_*`), with the owner's request of 18 December 2026 that the
   first sample be preloaded so live set changes have no gap. See "Step 2
   as built" below.
3. **Bank preload:** CC 89 to another bank and knob changes land on beat 1.
   **CC 89/90 to another bank: built in 0.27.0** without a second arena:
   only the new sample's details are read ahead (under 2.5 KB), swapped in
   on beat 1 as in step 2, and the rest of the bank loads after
   (`lib/fork_set_swap.h`, `FSJ_KIND_BANK`). Knob changes still switch at
   once (owner's decision of 0.20.1).
4. **Sample manager export to sets.**

## Measurements

Owner's module and card, 16 December 2026, 0.21.1 `_cpu` build (8 banks
of 16 samples, 128 in all; 13 bank changes):

| What | Measured | What it means for sets |
|---|---|---|
| Power-on scan of every `.info` (open, full read, `f_stat` of the `.wav`) | **1,441 ms** for 128 samples, about 11 ms each | A set change done the same way would stall for about 1.4 s |
| One open + 4 KB read (an `index.bin` stand-in) | **5.7 ms** | The index makes a set's catalogue about 250 times faster to read |
| Bank change today (fade out, load, fade in) | **96–117 ms** | A set change with the index costs about the same as a bank change today |
| Detail arena (largest bank) | **10.9 KB** | A second arena for bank preload costs about 11 KB |
| Free heap (steady and lowest) | **22.8 KB** | Room for a second catalogue (~8 KB); not for a second catalogue *and* a preload arena (~19 KB, leaving ~4 KB) |
| Audio core load, no BREAK effect | mean 38 %, max 75 % | Most blocks have room for one background SD step |

Conclusions:

- **Step 1 is worth it on its own.** With `index.bin`, a set change is one
  6 ms read plus a normal bank change: about 0.12 s, the gap already heard
  on a CC 89 change to another bank today.
- **Step 2** (background set load) fits in RAM: a second catalogue of
  about 8 KB.
- **Step 3** (a full second arena for bank preload) does not fit next to
  step 2 with a safe margin. It needs a smaller design, such as preloading
  only the one sample that will play, or RAM freed elsewhere. Decide after
  step 2.

## Step 2 as built (0.23.0)

The full design notes are at the top of `lib/fork_set_swap.h`. In short:

1. **Read in the background.** After CC 90 the audio core uses the time
   each block leaves over (while the block has used under half its 10 ms;
   upstream's `AUDIO_PREPARE_NEXT` rule) for one file operation at a time:
   the set's bank listing (the index fingerprint), `index.bin` into a
   second catalogue, and the first sample's `.info` into a small buffer.
   The new set's folder is made current around each step by swapping
   FatFs's current-directory fields, which costs no disk access, so the
   playing set's paths never move. The control core allocates the memory.
2. **Swap at the start of the beat-1 block.** On beat 1 the timer arms the
   swap; the main loop, which has waited for beat 1 since the step before
   it, asks the audio core to wait at the start of its next block, swaps
   the catalogues and the folder with its interrupts off (no disk access,
   a few microseconds), and lets the block run. The block switches sample
   as a sample change on a step does since 0.8.1: the old sample fades out
   over 1.5 ms and the new one starts on its first slice. The old sample's
   details are kept in a spare catalogue entry for that one block.
3. **The rest of bank 1** loads in the background afterwards and is
   published by pointer stores. Other samples and banks asked for meanwhile
   wait and then play.
4. **Seek maps** for the new set are prepared at the next bank change or
   when the transport stops (plain FatFs seeking until then).

Limits:

- **The set needs a valid `index.bin`.** Since 0.24.0 the module builds
  any missing one at power-on (about 1.5 s per new set of 128 samples, once;
  the mode LEDs flash in turn). A set whose samples changed on a PC after
  its index was written fails the index check when it is read and takes
  the 0.22.0 path once (fade, load, index and seek maps written). Only
  missing or damaged index files are rebuilt at power-on: checking every
  set's listing would cost every boot several seconds.
- **The CC needs to come before beat 1** by the reading time (an estimate
  of 0.1–0.3 s; the debug report measures it). A CC too late for one beat 1
  waits for the next; if the reading is still not done at the second beat
  1, the change takes the slow path.
- RAM: the second catalogue (7.2 KB for 128 samples) exists only while a
  change is pending; the first sample's details (under 2.5 KB, usually a
  few hundred bytes) stay with the catalogue. With the 22.8 KB measured
  free this leaves about 15 KB while a change is pending.

Host tests in `test/set_index/` (`run.py`): `test_next.c` checks the
reader one file operation per step, the swap, the background bank load,
a stale, missing or damaged index, a changed first sample, cancelling in
every state and a failed allocation. `test_swap.c` runs the whole change
with two threads standing in for the two cores, on a fake card with two
set folders.

## Owner decisions (15 December 2026)

- A set change goes to bank 1, sample 1 of the new set.
- No ring display for the set: the ring LEDs are obscured on the module and
  hard to count.
