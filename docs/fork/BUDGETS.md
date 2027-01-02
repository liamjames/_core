# Hardware budgets (Ectocore fork)

How much RAM, flash, CPU and SD time the firmware uses, how much is left,
and how to measure it again. Check here before adding a buffer, a table,
RAM code or SD work. How the parts fit together is in
[ARCHITECTURE.md](ARCHITECTURE.md); ways to free room are in
[OPTIMISATIONS.md](OPTIMISATIONS.md).

The summary is for **0.34.1** (local build, 2 January 2027). The sections under it are
from fork **0.25.2** (release build with MIDI, 19 December
2026; it frees 10.75 KB of sequencers, moves hot audio code into RAM and
gives core 0 a 4 KB stack) unless a row says otherwise. 0.25.1 figures
are given where they explain the history. Static figures come from a
local build with the CI toolchain (Ubuntu 24.04 `gcc-arm-none-eabi`
13.2.1, pico-sdk 2.3.1, pico-extras sdk-2.3.1); measured figures come from
the owner's module and card (`_cpu` builds, USB serial).

Local build of **0.27.0** (21 December 2026): image 491,752 B, `.data`
65,404 B, `.bss` 28,908 B, heap 167,508 B (163.6 KB). Against 0.26.0 the
gap-free bank change adds 304 B of RAM code (`timer_step` +156,
`input_handling` +120, `i2s_callback_func` +28) and 28 B of `.bss`, so
332 B less heap. (This build's `.data` is 2.2 KB smaller than the 0.25.2
figure below with the same RAM-code functions; the 0.25.2 local build was
not kept, so the difference is not explained yet. Use the 0.27.0 figures
for new work.)

**0.28.0** (22 December 2026), the slice mute: 648 B less heap (166,860 B),
640 B more `.data` (RAM code in `i2s_callback_func`, `timer_step` and
`input_handling`), 8 B more `.bss`. With the trigger output fix
(`lib/trig_out.h`, 20 B of state) in the same version the heap is 166,956 B:
the old detector's RAM code went with it.

**0.28.1** (24 December 2026), triggers that follow the effects: 1,600 B
less heap (165,356 B), nearly all RAM code (`lib/trig_out.h`), 80 B of
state in all.

**0.29.0** (30 December 2026), the time signature from WITCHLETS: 592 B
less heap (164,764 B), nearly all RAM code (`timer_step`,
`input_handling`), under 200 B of state.

**0.30.0** (30 December 2026, test branch), fills by phrase and regroups in
the bar's own groups: no change (heap 164,796 B), 2 B of state.

**0.31.0** (31 December 2026, test branch), AMEN and BREAK by the phrase:
2,580 B less heap (162,216 B): 1.8 KB of static data (three planned bars
1,392 B, the hit map and AMEN's idea the rest) and some RAM code. The startup
estimate (BS-02) still leaves about 10 KB with the full card.
Core 0's worst path is `input_handling` at 3,332 B (+32), core 1's 1,940 B.
Processor time on core 0, counted by running the Cortex-M0+ code in an
emulator (1.6 cycles an instruction, 200 MHz, software division where the
module has a hardware divider, so on the high side; not measured on the
module): `Groove_tick` 7 us a tick, 19 us at most, 448 ticks a second at
140 BPM; a bar's plan 0.15 ms, 0.5 ms at most, about once a bar; reading a
sample's hits 0.3 ms; a new AMEN idea (new sample, new meter, reroll) 3 to
12 ms, once, in the main loop. Nothing was added to core 1.

**0.31.1** (31 December 2026): 84 B less heap (162,132 B). **0.31.2**: 52 B
more than that (162,184 B). **0.31.3**: 162,180 B. A bank of 8 loops in 1/8 slices
(64 each) needs about 6.4 KB of the detail arena, inside the 6.8 KB counted for the
owner's card; 16 such loops in one bank would need about 12.5 KB and leave under 5 KB.

**0.32.0** (1 January 2027, test branch), AMEN's themes: 1,336 B less heap
(160,844 B), 1.2 KB of it themes and bars kept. The startup estimate (BS-02) leaves about
8.7 KB, or 3 KB with a bank of 16 loops in 1/8 slices, over the 2 KB floor, so
no effect had to go. Counted as for 0.31.0, in 4/4: a theme is written in
7 steps of 1 to 8 ms, one each time the main loop comes round (up to
12 ms in 12/8 and 16/4); a new sample, meter or reroll writes the first one at once,
about 20 ms (28 in 16/4); a bar of AMEN 0.03 ms, 1 to 1.5 ms the first time its phrase returns (3.5 in 16/4). Nothing added to the timer or to core 1.

**0.33.0** (1 January 2027, test branch), one composer for both knobs: 872 B less
heap (159,972 B): two themes more, three phrases and the bar being written (2.5 KB
of static data in all, 1.2 KB of it planned bars). The startup estimate (BS-02)
leaves about 7.9 KB, or 2.1 KB with a bank of 16 loops in 1/8 slices: just over the
floor, so the next thing that needs memory needs room made first. Core 0's worst
path is `input_handling` at 3,348 B (+16), core 1's 1,940 B. Counted as for 0.31.0,
in 4/4: a step towards a theme 6 to 7 ms (15 in 16/4), a version of a phrase 1 to
3 ms, one of these each time the main loop comes round; a new sample, meter or
reroll writes its first phrase at once from 4 versions, about 12 ms (20 in 16/4);
planning a bar 0.3 to 2.5 ms, about once a bar. Nothing added to the timer or to
core 1.

**0.34.0** (1 January 2027, test branch), whole hits at every jump (BS-32): heap
159,924 B, 44 B less than 0.33.2. The jump code runs at jumps only and is in flash
(`seek_ahead_set`, `slice_switch_phase`); the audio callback in RAM still grew by 372 B.
To pay for it the slice tunnel's step, the stretch and trigger steps and the effect clock
moved out of `timer_step` into flash (-408 B), where the rest of the timer's work already
is. Timer interrupt on core 0's stack: about 90 B deeper (`groove_visit`,
`groove_switch`), some 0.5 KB in all. The startup estimate (BS-02) is as for 0.33.0.

**0.34.1** (2 January 2027, test branch), what changes with a hit (BS-35 to BS-39): 88 B
less heap (159,836 B): `TrigOut_block` in RAM +272 B, `timer_step` -324 B (the slice mute
moved to flash), 20 B of state. The timer interrupt is 8 B deeper on core 0's stack. The
startup estimate (BS-02) leaves 7.7 KB with the full card, and about 2 KB with a bank of
16 loops in 1/8 slices.

## Summary

| Budget | Total | Used | Left | Limit to watch |
|---|---|---|---|---|
| Flash | 2 MB | 537 KB image + 4 KB state sector | ~1.5 MB | not a constraint |
| SRAM, static | 264 KB | 68.4 KB `.data` (mostly RAM code) + 31.2 KB `.bss` + 8 KB stacks | | RAM code comes out of the heap |
| Heap | 156.1 KB | ~148 KB at startup with the 256-sample card, 8 KB of it held back until the details are read | **7.7 KB** at startup (estimate, BS-02; the floor is 2 KB), about 2 KB with a bank of 16 loops in 1/8 slices | the detail arena and any new block must fit in one piece |
| Core 0 stack | 4 KB (2 KB before 0.25.2) | worst static path 3,348 B + ~0.5 KB of IRQs | ~0.2 KB | past 4 KB it corrupts core 1's stack |
| Core 1 stack | 4 KB | worst static path ~1.9 KB | ~2 KB | |
| Core 1 CPU | 10 ms per block (2.0 M cycles) | mean 38 %, max 75 % with no BREAK effect (0.21.1, not measured since) | 25 % in the worst block | over 100 % mutes the output |
| SD | SDIO 4-bit, 25 MHz | 1.8-3.5 KB read per 10 ms block | most of each block | card latency spikes, slice-jump seeks |

## Flash

- Image ends at `__flash_binary_end` = 0x10077CE8: **490,728 B (479 KB)**,
  `.text` 175 KB, `.rodata` 250 KB.
- The last sector (0x1FF000) is the persistent state (`lib/flashmem.h`):
  calibration and last bank/sample. Every save erases it (4 KB).
- The biggest tables are in flash: `fuzz_samples`, `expand_curve_data` and
  `compress_curve_data` (64 KB each), `transfer_doublesine_raw` (16 KB,
  the saturation curve), `resonantfilter_data` (11 KB). Flash space is
  plentiful; what costs is reading these from core 1 through the shared
  XIP cache (below).

## SRAM

```
0x20000000 .data  67.6 KB  RAM code (__not_in_flash_func) + initialised data
          .bss   28.9 KB  static buffers
0x20017a2c heap  161.5 KB  up to __StackLimit 0x20040000 (getTotalHeap())
0x20040000 scratch X 4 KB  core 1 stack (PICO_CORE1_STACK_SIZE 0x1000)
0x20041000 scratch Y 4 KB  core 0 stack (PICO_STACK_SIZE 0x1000 since 0.25.2; was 2 KB)
```

**RAM code, 67 KB in all.** Every byte here is a byte less heap. The
biggest: `i2s_callback_func` 18.1 KB (the audio callback with the renderer
inlined), `input_handling` 15.4 KB (the core 0 main loop), `timer_step`
7.1 KB, `TripletRepeat_run` 1.5 KB, `ResonantFilter_update` 1.3 KB,
`Ott_process` 1.2 KB, `BeatRepeat_process` / `_peek` 0.7 KB (both since
0.25.2). Also in
`.data`: the SDIO driver state `sdio_if` 6.9 KB.

**Static buffers (`.bss`).** `realtime_stretch_readbuf` 7.1 KB,
`audio_render_samples` 3.5 KB (the 32-bit mix bus), `amen_turing` 2.1 KB,
the metadata parser and loader 1.9 KB, OTT tables 1.5 KB, TinyUSB endpoints
1 KB, the FatFs long-name workspace 1.1 KB (`lib/sdio/ff15/source/ffsystem.c`:
`ff_memalloc` hands out this one buffer, never the heap), three FatFs `FIL`
objects 0.6 KB each, the shared empty sequencer record 224 B (0.25.2).

### Heap

`getFreeHeap()` (`lib/memusage.h`) is total minus bytes in use. It does
not show fragmentation: a 9 KB free figure can still fail a 7 KB malloc.

| Block | Bytes | Allocated by | When |
|---|---|---|---|
| `BeatRepeat` (22,050-value ring buffer) | 46,120 | `main.c` | boot, first |
| `TripletRepeat` (10,240 stereo frames) | 41,056 | `main.c` | boot |
| `Comb` (2 x 2,000 int32) | 16,032 | `main.c` | boot |
| `Ott` | 1,112 | `main.c` | boot |
| Audio buffers: 3 x 441-frame producer, 2 x 256-frame consumer, 576-frame silence | ~9,700 | `init_audio`, `audio_i2s_connect_extra` | boot |
| `SaveFile` (its 48 sequencer slots share one static empty record since 0.25.2; before, 48 x 224 B = 10,752 more) | 288 | `SaveFile_malloc` | `sdcard_startup` |
| Catalogue: 56 B per sample | 14,336 for 256 samples | `metadata_scan_files` / `index_commit` | `sdcard_startup` |
| Startup hold (freed again) | 8,192 | `sdcard_startup` | around the arena reserve |
| Detail arena: largest bank's details | ~6,800 on the ReeseGen v2.14 card; 7,872 for 16 x 32 slices with full lanes | `metadata_reserve` | `sdcard_startup` |
| Seek-map state | 3,784 | `seek_maps_prepare` | `sdcard_startup` |
| Controls, filters, envelopes, MIDI, LEDs | ~1,500 | `main.c`, `input_handling` | boot |
| malloc headers, ~8 B per block | ~1,000 | | |
| **Transient:** next set's catalogue + first sample's details | 56 B per sample + one sample's details | `fork_set_service` | a gap-free CC 90 set change |
| **Transient:** the new sample's details (0.27.0) | one sample's details, under 2.5 KB (~0.5 KB for 32 slices, 31 markers a lane) | `fork_bank_service` | from a CC 89/90 to another bank until that bank has loaded (0.1–0.2 s after beat 1) |

Reading the owner's boot log against this: on 0.25.1 the boot print
"memory usage 84.7 %" (256 samples) was 142.2 KB used, 25.7 KB free,
before the arena, the seek maps and the controls. That matched the first
rows to within 1 KB, and left about 14 KB in steady state. 0.25.2 frees
the 10.75 KB of sequencers (plus their malloc headers) and spends 2.3 KB of
heap on RAM code: expect a boot print near **79 %** and about **22 KB**
free in steady state (estimate; read `[sd] ... free heap` in a `_cpu`
build to confirm).

**What 0.25.0 taught.** The arena (6.8 KB) plus upstream's 16 KB hold
needed 22.8 KB of free heap in the right shape and the card left 25.7 KB
with holes, so no bank loaded and the module was silent. 0.25.1 holds
8 KB. The arena grows with slices and markers per sample:

| Largest bank | Arena |
|---|---|
| 16 x 16 slices, no markers | 2.5 KB |
| 16 x 32 slices, 31 markers in each lane | 7.9 KB |
| 16 x 64 slices, 31 markers in each lane | 12.5 KB, about the whole steady-state free heap |

**Rules for new memory:**

1. Note the cost in the header (AGENTS.md) and add it to the table above.
2. Allocate at boot or on core 0, never in the audio path.
3. Anything over about 2 KB needs room made elsewhere first
   ([OPTIMISATIONS.md](OPTIMISATIONS.md) has candidates with their
   savings), or a fallback that keeps sound when the malloc fails.
4. Putting a function in RAM costs its code size in heap.

## Stacks

From a `-fstack-usage` build and the call graph (`dev/fork-budget/budget.py
--su`). Static analysis: calls through function pointers are not followed,
and some listed paths never happen together, so these are guides, not
proofs.

| Entry | Worst static path | Biggest frames on it |
|---|---|---|
| `input_handling` (core 0) | 3,300 B | `input_handling` 1,120, `SaveFile_load` 968 (a `SaveFile` and a `FIL` on the stack), `f_open` 160 |
| `sdcard_startup` (core 0) | 3,188 B | `load_settings` 1,008, `check_setup_files` 512, `sdcard_startup` 472 |
| `i2s_callback_func` (core 1) | 1,876 B | `i2s_callback_func` 408, FatFs |
| `timer_step` (core 0 IRQ) | 488 B | `timer_step` 136 |
| `gpio_callback` (core 0 IRQ) | 504 B | |
| USB IRQ (core 0) | 352 B | |

Core 0's interrupts run on its own stack, so a save-file load in the main
loop plus a timer IRQ can reach about 3.8 KB. Until 0.25.2 the nominal
core 0 stack was 2 KB and these paths ran into the unused 2 KB below it;
0.25.2 sets `PICO_STACK_SIZE=0x1000`, the whole of scratch Y
(0x20041000-0x20042000). Below 0x20041000 is the top of core 1's stack,
which is always in use, so the margin is small: keep big locals off core
0's stack (make them static) and re-run `budget.py --su` after changes to
the save-file, settings or main-loop code. Upstream's SWD stack tool
(`scripts/zeptocore_stack_report.py`) reads the same 4 KB.

## CPU

### Core 1 (audio)

- Budget: one 441-frame block every 10.0 ms = 2,000,000 cycles at 200 MHz.
  Three producer buffers; a block later than the queue allows is a dropout,
  and sustained overruns mute the output and switch effects off
  (`lib/cpu_report.h` header).
- **Measured** (16 December 2026, 0.21.1 `_cpu`, owner's card, no BREAK
  effect): mean **38 %**, max **75 %**.
- **Not yet measured**: per BREAK effect, BREAK fully right, every effect at
  once at 180 BPM (ROADMAP.md open item 1, and the 1.0.0 "no dropouts"
  test). Read the `[cpu]` lines of a `_cpu` build; the stage named
  `reverb` is the OTT on this fork.
- Background SD work (set reads, background bank loads) runs only in blocks
  that used under half their time, one file operation per block.
- **Flash code on the audio core** (`budget.py` lists all of it). Since
  0.25.2 `Ott_process`, `BeatRepeat_process` / `_peek` and
  `transfer_doublesine` are in RAM. Still in flash: the 16 KB saturation
  table, the 64 KB fuzz table, `realtime_stretch_render`, `update_fx`
  (double-precision soft float), `Fuzz_process` and FatFs. Each XIP cache
  miss stalls core 1 for the flash fetch, and the cache is shared with
  core 0. Likely part of the gap between the 38 % mean and the 75 % max
  (0.21.1), together with SD latency; the stage figures will tell.

### Core 0 (controls)

Not measured. The main loop sleeps 1 ms per pass and reads 5 knobs and 3
CV inputs over SPI each pass; `timer_step` interrupts it about 192 times
per beat. Nothing on core 0 has a hard deadline except the IRQs. A flash
save keeps its interrupts off for the sector erase (tens of milliseconds),
which delays the I2S DMA IRQ, the clock input and MIDI.

## SD card

| What | Measured | Where |
|---|---|---|
| Boot scan of every `.info` (open, read, `f_stat` the `.wav`) | 1,441 ms per 128 samples (11 ms each); ~2.9 s for a 256-sample card | 0.21.1 `_cpu`, 16 Dec |
| One open + 4 KB read | 5.7 ms | same |
| Bank change (fade out, load details, fade in) | 96-117 ms | same |
| Building a set's `index.bin` at power-on | ~1.5 s per 128 samples, once | 0.24.0 |
| Background set read | printed as `[sets] set N read in the background, X ms` | `_cpu` / UART |
| Per block | 1,768 B for stereo at 1x (one `f_lseek` with the cluster map + one `f_read`), up to about twice that pitched up | `zeptocore_render_audio` |

The bus moves 12.5 MB/s, so the data itself is about 0.15 ms per block;
command latency and the card's own busy time dominate. With no `sets/`
folder the card root has no `index.bin`, so every boot scans every `.info`.

## Measuring again

### Local build (sandbox or Linux)

The CI build can be reproduced locally for size and stack figures; the
module still gets its firmware from CI.

```
sudo apt-get install -y gcc-arm-none-eabi libnewlib-arm-none-eabi sox libsox-fmt-mp3 gdb-multiarch
git clone --branch 2.3.1 --depth 1 --recurse-submodules --shallow-submodules https://github.com/raspberrypi/pico-sdk ~/pico-sdk
git clone --branch sdk-2.3.1 --depth 1 --recurse-submodules --shallow-submodules https://github.com/raspberrypi/pico-extras ~/pico-extras
cd _core
ln -s ~/pico-sdk pico-sdk && ln -s ~/pico-extras pico-extras     # both are .gitignored
uv venv --python 3.11 .venv && uv pip install --python .venv/bin/python -r requirements.txt
cmake -DPICO_SDK_PATH=$PWD/pico-sdk -P lib/cmake/patch_tinyusb.cmake
PICO_SDK_PATH=$PWD/pico-sdk make ectocore_beta_hardware           # about 4 minutes
python3 -I dev/fork-budget/budget.py build/_core.elf
```

For stack figures, a second build directory with `-fstack-usage`
(`CFLAGS` from the environment, so the toolchain flags stay):

```
CFLAGS=-fstack-usage cmake -S . -B /tmp/build-su -DZEPTOCORE_VISUALIZER=OFF \
  -DCORE_COMPILE_DEFINITIONS=$PWD/lib/cmake/ectocore_compile_definitions_v0.3.cmake -DCORE_NO_OVERCLOCK=OFF
make -C /tmp/build-su -j8
python3 -I dev/fork-budget/budget.py /tmp/build-su/_core.elf --su /tmp/build-su
```

`build/_core.elf.map` has every section and symbol. CI prints
`arm-none-eabi-size` too ("Report flash usage" step).

### On the module

- `_cpu` build (`gh workflow run build-ectocore-beta.yml ... -f cpu_report=true`):
  `[cpu]` load per block, per BREAK effect and per stage every 2 s; `[sd]`
  scan, read, bank-load times, arena and free heap. USB serial, no MIDI.
- The UART prints `memory usage: X% (used/total)` at boot in every build,
  and 0.25.1 prints `[sdcard_startup] no room for the metadata arena (N B
  free)` when the arena does not fit.
