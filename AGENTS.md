# Agent instructions (Ectocore fork)

This is a fork of the upstream `_core` firmware. Fork work lives on branch
`ectocore-fx-triplet-tunnel` and targets the Ectocore BETA hardware.

## Read first

- [docs/fork/DESIGN.md](docs/fork/DESIGN.md): the design philosophy. Each
  knob has one job:
  - BREAK runs from jungle at 10 o'clock to breakcore at 2 o'clock and
    beyond;
  - AMEN evolves the groove from the original loop.

  Every change has to fit it.
- [docs/fork/REVIEW.md](docs/fork/REVIEW.md): where each effect stands
  against the philosophy.
- [ROADMAP.md](ROADMAP.md): status overview and next steps;
  [docs/fork/ROADMAP.md](docs/fork/ROADMAP.md): the per-release checklist.
- [docs/fork/VERSIONING.md](docs/fork/VERSIONING.md): version and changelog
  rules.

## Rules

- **Fork code** goes behind `#ifdef INCLUDE_ECTOCORE`. Zeptocore builds must
  stay unchanged.
- **Audio path:** integer DSP only (the RP2040 has no FPU). Work runs at
  control rate where possible. Note the RAM cost of any new buffer in its
  header.
- **Playback streams:** a slice jump renders two playback streams in one
  block. `process_source_fx` runs once per stream, so an effect that keeps
  state between calls must run once per block instead (see the beat repeat
  in `lib/audio_callback.h`).
- **Transients and loudness:** never leave a hit quieter than dry, and keep
  any setting within about 1 dB of bypass loudness.
- **Simulate DSP and pattern logic** in Python before writing C. The models
  are in `dev/fork-sim/`.
- **Building:** there is no local pico-sdk or cmake. Firmware builds run in
  GitHub CI:
  `gh workflow run build-ectocore-beta.yml --repo liamjames/_core --ref <branch>`.
  Where `arm-none-eabi-gcc` is installed it is useful for compile-checking
  single headers against stubs.
- **Versioning:** every behaviour change bumps `FORK_VERSION` and adds an
  entry to `docs/fork/CHANGELOG.md` in the same commit. `FORK_VERSION` is
  compiled in (boot LEDs, serial), so it must stay `MAJOR.MINOR.PATCH`.
  Never create `fx-v*` tags: a tag means the owner has tested that version
  on hardware, and it publishes a GitHub Release.
- **CPU:** to measure an effect's cost, build with
  `-f cpu_report=true` and read the report over USB serial
  (`lib/cpu_report.h`).
- **Sysex version:** do not change `version=v8.1.0` in `lib/midi_comm.h`. The
  web tool checks it.
- **Standing decisions:**
  - voice clips stay off in the BETA build;
  - the OTT is on (`ECTOCORE_OTT` in `lib/ott.h`, since 0.11.1, after a
    listen on the module). It never turns a hit down, nothing in it is
    rolled at random, and it ignores the grimoire runes. Any change to it
    needs a model run (`dev/fork-sim/ott5.py`) and a listen before it
    ships;
  - Comb (BREAK effect 6) stays as it is (the owner's decision after
    0.10.0).
