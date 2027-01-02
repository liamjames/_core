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
- [docs/fork/ARCHITECTURE.md](docs/fork/ARCHITECTURE.md): how the firmware
  runs (cores, IRQs, boot, one audio block, sample data, ownership rules).
  Read it before touching the audio core, the SD card, memory or timing.
- [docs/fork/BUDGETS.md](docs/fork/BUDGETS.md): RAM, heap, stacks, flash,
  CPU and SD figures, and how to measure them;
  [docs/fork/OPTIMISATIONS.md](docs/fork/OPTIMISATIONS.md): ways to make
  room, for the owner to choose from.

## Rules

- **Fork code** goes behind `#ifdef INCLUDE_ECTOCORE`. Zeptocore builds must
  stay unchanged.
- **Audio path:** integer DSP only (the RP2040 has no FPU). Work runs at
  control rate where possible. Note the RAM cost of any new buffer in its
  header.
- **Memory:** about 8 KB of heap is left with a full card, about 2 KB with a
  bank of 16 loops in 1/8 slices (0.34.1), and a failed
  boot allocation means silence (0.25.0). Before adding a buffer, table or
  RAM code (`__not_in_flash_func` costs heap too), check
  [docs/fork/BUDGETS.md](docs/fork/BUDGETS.md), allocate at boot or on core
  0 (never in the audio path), and update its heap table. Anything over
  about 2 KB needs room made first.
- **Cores:** only one core may use FatFs at a time (`audio_media_*`), and
  nothing core 1 runs may need flash while flash is written. See the rules
  in [docs/fork/ARCHITECTURE.md](docs/fork/ARCHITECTURE.md).
- **Playback streams:** a slice jump renders two playback streams in one
  block. `process_source_fx` runs once per stream, so an effect that keeps
  state between calls must run once per block instead (see the beat repeat
  in `lib/audio_callback.h`).
- **Transients and loudness:** never leave a hit quieter than dry, and keep
  any setting within about 1 dB of bypass loudness.
- **Simulate DSP and pattern logic** in Python before writing C. The models
  are in `dev/fork-sim/`.
- **Building:** the firmware the owner flashes comes from GitHub CI:
  `gh workflow run build-ectocore-beta.yml --repo liamjames/_core --ref <branch>`.
  A local build with the same toolchain works for compile checks and for
  size and stack figures (steps in
  [docs/fork/BUDGETS.md](docs/fork/BUDGETS.md#measuring-again); then
  `python3 -I dev/fork-budget/budget.py build/_core.elf`). Run it after any
  change that adds memory or RAM code.
- **Build test scenarios (owner's rule, 21 December 2026):** every bug
  found in a build is a scenario in
  [docs/fork/BUILD_SCENARIOS.md](docs/fork/BUILD_SCENARIOS.md), and no
  build goes to the owner until it passes all of them:
  `python3 test/build_scenarios/run.py --elf build/_core.elf` (CI runs it
  after every firmware build and does not upload a build that fails). When
  a build fails, on the module, in CI or in a host test, add its cause and
  a scenario with a check in `test/build_scenarios/run.py` in the same
  commit as the fix, and show the check fails on the broken commit
  (`--root`). The message that sends a build lists the hardware smoke test
  steps (H1-H14) that apply.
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
