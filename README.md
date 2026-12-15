# `_core`: Ectocore jungle and breakcore fork

[![Ectocore BETA build](https://github.com/liamjames/_core/actions/workflows/build-ectocore-beta.yml/badge.svg?branch=ectocore-fx-triplet-tunnel)](https://github.com/liamjames/_core/actions/workflows/build-ectocore-beta.yml) [![Latest fork release](https://img.shields.io/github/v/release/liamjames/_core)](https://github.com/liamjames/_core/releases/latest)

This is a personal fork of [schollz/_core](https://github.com/schollz/_core)
for **one module: an Ectocore v0.3 BETA**. It turns the module into a
break-mangling instrument for jungle and breakcore. Each knob has one job:

- **BREAK** goes from jungle edits at 10 o'clock to breakcore at 2 o'clock
  and beyond;
- **AMEN** evolves the groove away from the original loop, and repeats
  exactly until you reroll it.

Everything the fork changes sits behind `INCLUDE_ECTOCORE`, so the
zeptocore builds stay as upstream made them. The fork is built on upstream
core **8.1.0**.

**Current release: [`fx-v0.17.1`](https://github.com/liamjames/_core/releases)**,
tested on the module on 12 December 2026.

## What the fork adds

- **The BREAK knob** (`lib/break_knob.h`, `lib/break_intensity.h`): one
  intensity curve from jungle to breakcore drives every effect:
  - distortion, loss, bitcrush, comb and filter sweeps;
  - a triplet beat repeat in place of the delay, and a slice tunnel in
    place of the reverb;
  - beat repeats, retriggers and extreme retrigger bursts;
  - rhythmic edits (swing, double, skip, ghost, half time, double speed,
    regroup) in place of the autopan;
  - pitch, reverse and tape stop, and a hard-limited time stretch.

  All edits stay on the clock grid and rejoin the pattern where it would
  have been. Retriggered hits keep their attacks, thanks to 0.7–1.5 ms fades
  on slice jumps.
- **Clean downbeats**: BREAK effects rarely start on the bar's first slice
  and mostly end at the barline.
- **The AMEN knob** (`lib/amen_turing.h`): Turing-machine style slice
  loops, weighted by the sample's kick and snare tags:
  - shuffle moves, jumps, kick doubles and rolls into snares;
  - downbeats change last;
  - the attenuverter sets the mutation rate (locked at 12 o'clock).
- **Time signatures**: one bar length set over MIDI (CC 85 beats, CC 87 the
  beat's note value, so 7/8 is 7 and 8). The clean downbeats, the MIDI clock
  realign and the AMEN loops all follow it, and AMEN loops are always whole
  bars.
- **MIDI** on the v0.3 build, over the MIDI jack and USB: clock,
  start/stop, the fork's CCs, and CC 18/24 for AMEN. Start/stop is safe:
  there are no flash writes or USB writes from interrupts. Half or double
  time against the MIDI clock: an SD card setting for the default, and
  MODE + MULT to switch to half time and back on the next bar line.
- **Output stage**:
  - a two-band upward compressor (OTT) that never turns a hit down;
  - an analog-style output limiter, so sums no longer wrap;
  - the MODE layer's digital effects run before both.
- **Clock**: loops stay on an external 2 PPQN clock's grid. The fork
  version shows on the ring LEDs at boot.

## Documentation

| Read | For |
|---|---|
| [Player's manual and quick reference](docs/fork/manual.html) | Every knob, held-button layer, combo, CC, clock setting and LED, with what is tested on the module. Download the file and open it in a browser. |
| [ROADMAP.md](ROADMAP.md) | Status, release history and next steps |
| [docs/fork/CHANGELOG.md](docs/fork/CHANGELOG.md) | Every version, in detail |
| [docs/fork/DESIGN.md](docs/fork/DESIGN.md) | The design rules every change has to fit |
| [docs/fork/REVIEW.md](docs/fork/REVIEW.md) | Where each effect stands against the design |
| [docs/fork/VERSIONING.md](docs/fork/VERSIONING.md) | Version numbers, builds and tags |
| [dev/fork-sim/](dev/fork-sim/) | Python models of the fork's DSP and pattern logic |
| [AGENTS.md](AGENTS.md), [CLAUDE.md](CLAUDE.md) | Rules and a code map for coding agents |

## Install

1. Download the `.uf2` from the [latest release](https://github.com/liamjames/_core/releases/latest),
   or a test build from the
   [build workflow](https://github.com/liamjames/_core/actions/workflows/build-ectocore-beta.yml)
   (look under Artifacts).
2. Hold BOOTSEL on the module while powering it, so it shows up as the
   RPI-RP2 drive.
3. Copy the `.uf2` onto the drive.
4. At boot, the ring shows the fork version: red, green and blue phases
   for MAJOR, MINOR and PATCH, with yellow = 10, white = 5 and each
   coloured LED = 1 (see [VERSIONING.md](docs/fork/VERSIONING.md)).

These builds are for the v0.3 BETA hardware only. Production Ectocores
need upstream's firmware (below).

## Build

There's no local toolchain in use. Firmware builds run in GitHub Actions
(`make ectocore_beta_hardware`):

```
gh workflow run build-ectocore-beta.yml --repo liamjames/_core --ref ectocore-fx-triplet-tunnel
```

All fork work happens on `ectocore-fx-triplet-tunnel`. `main` carries the
fork's tested releases. An `fx-v*` tag means the owner has played that
version on the module, and the tag publishes a GitHub Release.

---

# Upstream `_core`

The rest of this page is upstream's README, kept for its devices, tools and
credits. Links point to upstream's own releases and guides.

this is the monorepo for [zeptocore](https://shop.infinitedigits.co/collections/zeptocore/), [zeptoboard](https://shop.infinitedigits.co/guides/zeptocore/#zeptocore-zeptoboard), ectocore, and [ezeptocore](https://get.ezeptocore.com) music devices, their firmware, and the tools to interact with them.

for purchasing, visit the [Zeptocore collection](https://shop.infinitedigits.co/collections/zeptocore/). complete maintained documentation is available in the [guides](https://shop.infinitedigits.co/guides/). prepare samples with the [Zeptocore tool](https://tool.zeptocore.com/). demos are available [on youtube](https://www.youtube.com/watch?v=FZ2C9VIMgeI&list=PLCNN6FnBNdpWQUyHAQO_wCQkbMl95-293).

For contributors and coding agents, start with the [repository documentation
index](docs/README.md): repository layout, build and test commands, current
firmware behavior, and the consolidated seek/audio development notes.

For releases, use **Actions → Release new version** to bump versions, commit, publish
firmware, and attach Windows packages. See the [release guide](docs/releases.md)
for manual macOS/Linux uploads and retries.

## dsp

The digital signal processing for all the *core things was written by Zack, from scratch, in C. This was done partially to have strict control over the sound/utility, but also because the RP2040 is fixed-point based and needed special care in all the DSP. The libraries are written with modularity in mind, so [they can be used in other programs](https://github.com/schollz/fpfx). Here are the DSP header files:

- [beat repeat](https://github.com/schollz/_core/blob/main/lib/beatrepeat.h) based on zero-crossings
- [bit crush](https://github.com/schollz/_core/blob/main/lib/bitcrush.h) with sample rate and bit rate modulation
- [comb filter](https://github.com/schollz/_core/blob/main/lib/comb.h) tuned for some cool chaotic sounds and stereo field
- [simple delay](https://github.com/schollz/_core/blob/main/lib/delay.h)
- [reverb stereo](https://github.com/schollz/_core/blob/main/lib/freeverb_fp.h) and [reverb mono](https://github.com/schollz/_core/blob/main/lib/freeverb_fp_mono.h) (stereo takes too much cpu)
- [distortion/fuzz](https://github.com/schollz/_core/blob/main/lib/fuzz.py), this is a meta code file that generates the header
- [reampling](https://github.com/schollz/_core/blob/main/lib/array_resample.h) with linear and quadratic forms
- [resonant filter](https://github.com/schollz/_core/blob/main/lib/resonantfilter.h) which has a fade-in/out
- [saturation](https://github.com/schollz/_core/blob/main/lib/saturation.h)
- [shapers](https://github.com/schollz/_core/blob/main/lib/shaper.h) for a loss-type effect
- [tape delay](https://github.com/schollz/_core/blob/main/lib/tapedelay.h) 
- [transfer](https://github.com/schollz/_core/blob/main/lib/transfer.h) which can also be used for wave shaping

## `_core` sample manager and visualizer


<div align="center">
<img src="docs/static/img/core_sample_manager.webp" width="70%">
</div>



The [_core sample manager](https://shop.infinitedigits.co/guides/sample-manager/) is a native app for macOS, Windows, and Linux that prepares Zeptocore, EZEPTOCORE, and Ectocore SD cards offline. It imports sounds, organizes banks, edits slices and tempo, and saves audio and settings directly to your card or project folder, with a built-in firmware installer. The [Zeptocore](https://zeptocore.com/tool), [EZEPTOCORE](https://ezeptocore.com/), and [Ectocore](https://ectocore.rocks/) web managers remain available, and their downloads also work in the desktop app.

The current source uses granular Time Stretch up to **16×**, with an **8×**
triggered effect. New sample-manager and web-tool exports contain primary audio
only. Update device firmware to the matching granular-only build before using
these exports; earlier release downloads may still require companions. Existing
cards work without regeneration, and old companion files are left unused.

It also has a built-in visualizer:

<div align="center">
<a href="https://www.youtube.com/watch?v=YlEtNIeCu6k">
<img width="70%" src="https://github.com/user-attachments/assets/e68e0806-3978-47b1-bbff-63f823d6fed1" />
</a>
</div>

Download the best version for your system:

| Platform | Download |
| --- | --- |
| macOS (Apple Silicon) | [v8.1.0 ZIP](https://github.com/schollz/_core/releases/download/v8.1.0/_core-sample-manager-8.1.0-macos-arm64.zip) |
| macOS (Intel) | [v8.1.0 ZIP](https://github.com/schollz/_core/releases/download/v8.1.0/_core-sample-manager-8.1.0-macos-x86_64.zip) |
| Windows (x64) | [v8.1.0 ZIP](https://github.com/schollz/_core/releases/download/v8.1.0/_core-sample-manager-8.1.0-windows-x64.zip) |
| Linux (x86_64) | [v8.1.0 tar.gz](https://github.com/schollz/_core/releases/download/v8.1.0/_core-sample-manager-8.1.0-linux-x86_64.tar.gz) |


The managers' **Start tempo** setting lets every hardware model start at a fixed
30–300 BPM. Default keeps the existing startup behavior; Fixed BPM overrides any
saved tempo at startup. Normal tempo controls still work afterward. VCV Rack reads
the same setting and exposes it in its Device settings menu. See the
[sample manager settings](sample-manager/README.md) and [Rack guide](rack/README.md)
for details. Hardware requires firmware with Start tempo support.

## VCV Rack modules

The Infinite Digits plugin brings the EZEPTOCORE and Ectocore modules to VCV Rack 2,
using the same DSP as the hardware. Load samples prepared with the sample manager
and play them in a Rack patch. See the [Rack guide](rack/README.md) for installation
and module controls. Requires VCV Rack 2.6.6 or a later compatible Rack 2 release.

Download the ZIP for your system. The plugin keeps its own Rack 2 version; each
package below is attached to the current firmware release. macOS and Linux
packages are uploaded manually, so their links may await an upload after a release.

<!-- rack-downloads:start -->
| Platform | Download |
| --- | --- |
| macOS (Apple Silicon) | [v2.0.2 ZIP](https://github.com/schollz/_core/releases/download/v8.1.0/InfiniteDigits-2.0.2-mac-arm64.zip) |
| macOS (Intel) | [v2.0.2 ZIP](https://github.com/schollz/_core/releases/download/v8.1.0/InfiniteDigits-2.0.2-mac-x64.zip) |
| Windows (x64) | [v2.0.2 ZIP](https://github.com/schollz/_core/releases/download/v8.1.0/InfiniteDigits-2.0.2-win-x64.zip) |
| Linux (x86_64) | [v2.0.2 ZIP](https://github.com/schollz/_core/releases/download/v8.1.0/InfiniteDigits-2.0.2-lin-x64.zip) |
<!-- rack-downloads:end -->

## zeptocore

the zeptocore device is a versatile, open-source, handmade audio player and synthesizer, featuring stereo playback of 16-bit audio files at a 44.1 kHz sampling rate. 

[Read the Zeptocore guide](https://shop.infinitedigits.co/guides/zeptocore/).

<div align="center">
<img src="docs/static/img/zeptocore_noche.png" width="70%">
</div>

the zeptocore supports SD-card storage for up to 32 gigabytes of samples and can recall up to 256 audio files organized into 16 banks of 16 tracks each. the zeptocore has 16 different audio effects - saturation, fuzz, delay, comb, beat repeater, filter, tape stop, reverb + more - and includes a single-cycle wavetable synthesizer. The device offers a real-time sequencer with optional quantization, optional clock sync out, and MIDI input and [MIDI output](https://www.youtube.com/watch?v=Rl_LBdM1FQw) over USB. the device has a built-in 8-ohm speaker and can be powered by two AAA batteries or USB-C.

The firmware for the zeptocore is written in C, and instructions for building it are in the [documentation](https://shop.infinitedigits.co/guides/zeptocore/#zeptocore-firmware).


### zeptocore firmware

| Normal | Low latency | Visualizer |
| --- | --- | --- |
| [v8.1.0 UF2](https://github.com/schollz/_core/releases/download/v8.1.0/zeptocore_v8.1.0.uf2) | [v8.1.0 UF2](https://github.com/schollz/_core/releases/download/v8.1.0/zeptocore_v8.1.0_low_latency.uf2) | [v8.1.0 UF2](https://github.com/schollz/_core/releases/download/v8.1.0/zeptocore_v8.1.0_visualizer.uf2) |

Normal suits most uses; low latency reduces available FX bandwidth. Choose visualizer firmware to use the visualizer below.


## diy

- [Guide](https://shop.infinitedigits.co/guides/zeptocore/)
- [Schematic](https://github.com/schollz/_core/blob/main/schematics/zeptocore_v28.pdf)
- [Source code](https://github.com/schollz/_core)
- [Firmware](https://shop.infinitedigits.co/firmware/zeptocore/)
- [Instructions for uploading firmware](https://shop.infinitedigits.co/guides/zeptocore/#zeptocore-upload)
- [Video demonstration](https://www.youtube.com/watch?v=WBvos0TkcSY)
- [Video DIY guide](https://www.youtube.com/watch?v=FH1R4RCh0vU)



## EZEPTOCORE

The EZEPTOCORE is a eurorack version of the zeptocore developed by Infinite Digits in collaboration with Maneco Labs (full attributions [here](https://infinitedigits.co/posts/eurorack-zeptocore/)).

[Read the EZEPTOCORE guide](https://shop.infinitedigits.co/guides/ezeptocore/).

<div align="center">
<a href="https://get.ezeptocore.com">
<img src="https://github.com/user-attachments/assets/e407fdc6-f9c1-44be-9f5e-343952043121" height="300px">
</a>
</div>


### EZEPTOCORE firmware 

The firmware is divided into two categories: *overclocking* and *non-overclocking*. 

- Choose *overclocking*  if you are using an external clock and want maximum CPU bandwidth for FX. These builds run faster but can exhibit slight clock drift if not externally synced.
- Choose *non-overclocking*  if you are using the internal clock and need extremely stable timing. These builds have slightly reduced CPU overhead but offer the highest temporal stability.

For latency, normal latency will work for most, but choose low if you encounter latency issues (note: available FX bandwidth decreases for low latency).

|                  | Normal Latency                                                                                            | Low Latency                                                                                                           |
| ---------------- | --------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------- |
| Overclocking     | [v8.1.0](https://github.com/schollz/_core/releases/download/v8.1.0/ezeptocore_v8.1.0.uf2)*                | [v8.1.0](https://github.com/schollz/_core/releases/download/v8.1.0/ezeptocore_v8.1.0_low_latency.uf2)                 |
| Non-Overclocking | [v8.1.0](https://github.com/schollz/_core/releases/download/v8.1.0/ezeptocore_v8.1.0_no_overclocking.uf2) | [v8.1.0](https://github.com/schollz/_core/releases/download/v8.1.0/ezeptocore_v8.1.0_no_overclocking_low_latency.uf2) |

*default firmware

For the [visualizer](https://shop.infinitedigits.co/guides/sample-manager/#use-the-visualizer), download the [v8.1.0 visualizer UF2](https://github.com/schollz/_core/releases/download/v8.1.0/ezeptocore_v8.1.0_visualizer.uf2) (normal latency, overclocked).

### diy

- [Guide](https://shop.infinitedigits.co/guides/ezeptocore/)
- [Schematic](https://github.com/schollz/_core/blob/main/schematics/ezeptocore-schematic.pdf)
- [Source code](https://github.com/schollz/_core)
- [Firmware](https://github.com/schollz/_core/releases)


## ectocore (discontinued)

the ectocore is the eurorack version of the zeptocore developed by Infinite Digits in collaboration with Toadstool Tech (full attributions [here](https://infinitedigits.co/posts/eurorack-zeptocore/)).

[Read the Ectocore guide](https://shop.infinitedigits.co/guides/ectocore/).

<div align="center">
<a href="https://shop.infinitedigits.co/guides/ectocore/">
<img src="docs/static/img/ectocore_2.png" height="300px">
</a>
</div>


### ectocore firmware 


The firmware is divided into two categories: *overclocking* and *non-overclocking*. 

- Choose *overclocking*  if you are using an external clock and want maximum CPU bandwidth for FX. These builds run faster but can exhibit slight clock drift if not externally synced.
- Choose *non-overclocking*  if you are using the internal clock and need extremely stable timing. These builds have slightly reduced CPU overhead but offer the highest temporal stability.

For latency, normal latency will work for most, but choose low if you encounter latency issues (note: available FX bandwidth decreases for low latency).

|                  | Normal Latency                                                                                          | Low Latency                                                                                                         |
| ---------------- | ------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------- |
| Overclocking     | [v8.1.0](https://github.com/schollz/_core/releases/download/v8.1.0/ectocore_v8.1.0.uf2)*                | [v8.1.0](https://github.com/schollz/_core/releases/download/v8.1.0/ectocore_v8.1.0_low_latency.uf2)                 |
| Non-Overclocking | [v8.1.0](https://github.com/schollz/_core/releases/download/v8.1.0/ectocore_v8.1.0_no_overclocking.uf2) | [v8.1.0](https://github.com/schollz/_core/releases/download/v8.1.0/ectocore_v8.1.0_no_overclocking_low_latency.uf2) |

For the [visualizer](https://shop.infinitedigits.co/guides/sample-manager/#use-the-visualizer), download the [v8.1.0 visualizer UF2](https://github.com/schollz/_core/releases/download/v8.1.0/ectocore_v8.1.0_visualizer.uf2) (normal latency, overclocked).


### diy


- [Schematic](https://github.com/schollz/_core/blob/main/schematics/ectocore_v1.0.1.pdf)
- [Source code](https://github.com/schollz/_core)
- [Firmware](https://github.com/schollz/_core/releases)
- [Instructions for uploading samples](https://www.youtube.com/watch?v=NfjjhU1z6Ek) 


## zeptoboard

zeptoboard is the breadboard variant of the zeptocore. It has most of the same functionality, but instead of using the buttons on the handheld device, you can utilize your keyboard. This version requires some knowledge of breadboarding, but it is ideal if you want to develop your ideas based on the firmware. more information is in the [Zeptoboard section of the Zeptocore guide](https://shop.infinitedigits.co/guides/zeptocore/#zeptocore-zeptoboard).

<div align="center">
<img src="docs/static/img/zeptoboard_img.png" height="350px">
</div>


# license & attributions

- Apache License 2.0 for no-OS-FatFS (Copyright 2021 Carl John Kugler III)
- MIT license for the SdFat library (Copyright (c) 2011-2022 Bill Greiman)
- MIT license for the USB library (Copyright (c) 2019 Ha Thach)
- GPLv3 for all _core code
- Hardware: cc-by-sa-3.0

## guidelines for derivative works

The schematics are open-source - you are welcome to utilize them to customize the device according to your preferences. If you intend to produce boards based on my schematics, I kindly ask for your financial support to help sustain the development of future devices.
Also note - Infinite Digits and Ectocore are registered trademarks. The name "Infinite Digits" and "Ectocore" should not be used on any of the derivative works you create from these files. 
