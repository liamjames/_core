# Versioning

The fork has its own version, separate from the upstream core it is built
on.

```
fx-v0.7.0 (core 8.1.0)
```

- **`FORK_VERSION`** (repo root) holds the fork version, `MAJOR.MINOR.PATCH`.
- **`VERSION`** holds the upstream core version. It changes only when the
  fork moves to a new upstream release.
- **The sysex version string** (`version=v8.1.0` in `lib/midi_comm.h`) stays
  the upstream one, because the web tool checks it for compatibility.

## Which number to bump

Every commit that changes how the firmware behaves bumps `FORK_VERSION` and
adds an entry to [CHANGELOG.md](CHANGELOG.md), in the same commit.

| Bump | When | Example |
|---|---|---|
| **MAJOR** | From 1.0.0 on: a control changes its job, or the SD card or grimoire format changes incompatibly | The Amen knob stops being a groove control |
| **MINOR** | A new effect, a new behaviour, or a retune you can hear | 0.7.0: intensity scaling for repeats and retriggers |
| **PATCH** | A fix that restores intended behaviour without a new design | 0.6.2: the OTT transient guard |

Before 1.0.0 the fork is in active design, and control changes count as
MINOR.

Moving to a new upstream core is a MINOR bump. The new core shows in the build
name.

Commits that change only docs or CI need no bump.

## Builds and tags

CI (`.github/workflows/build-ectocore-beta.yml`) names the firmware after both
versions:

| Build | Artifact name |
|---|---|
| Any commit (manual run) | `ectocore_beta_hardware_fx-v0.7.0-dev.<sha7>_core-8.1.0` |
| Tag `fx-v0.7.0` | `ectocore_beta_hardware_fx-v0.7.0_core-8.1.0` |
| Manual run with `cpu_report` (debug) | `ectocore_beta_hardware_fx-v0.12.0-dev.<sha7>_core-8.1.0_cpu` |
| Manual run with `clock_debug` (debug) | `ectocore_beta_hardware_fx-v0.13.2-dev.<sha7>_core-8.1.0_clk` |

- **A `-dev.<sha>` build** is a build of that commit. It has not been tested
  on hardware.
- **A tag `fx-vX.Y.Z`** means the owner has tested that version on the
  module. Only the owner creates tags; agents do not. The tag must match
  `FORK_VERSION`, or the CI build fails. A tag build also publishes a
  GitHub Release with the .uf2, notes taken from that version's
  [CHANGELOG.md](CHANGELOG.md) entry (it fails if there is none).
- **A `_cpu` build** prints a CPU headroom report over USB serial every
  2 s (`lib/cpu_report.h`). It is for measuring, not for playing.
- **A `_clk` build** traces clock pulses, slice steps and phase jumps over
  USB serial (`lib/clock_debug.h`). It is for diagnosing clock sync.
- Since 0.15.0 the debug builds (`_cpu`, `_clk`) leave MIDI out, because
  USB serial and USB MIDI cannot share the port in this build.

## Reading the version on the module

The module shows its fork version on the ring at boot, once startup is
done (since 0.12.0; this layout since 0.19.1, so it can be read on a ring
that is hard to see):

- **MAJOR, MINOR, PATCH in turn,** two seconds each with a dark gap, in
  **red, green and blue**, and the whole version plays twice (0.20.1; at
  0.19.1 it was a second each, too fast to read). A knob display in the
  first second only pauses it. A number that is 0 is skipped; the
  colour says which number is showing.
- **Beads on every other LED**, from the first slice's LED, so lit LEDs
  never touch: a **yellow** LED is 10, a **white** LED is 5, and each LED in
  the number's own colour is 1. Up to 39 fits.

So 0.19.0 is one green phase: yellow, white, four green (10 + 5 + 4).
0.19.1 then adds a blue phase of one blue LED. 1.0.3 is one red LED, then
three blue. It is also printed over serial (`[ectocore] fork fx-v0.19.1`).
The sysex version stays upstream's.

Start a build:

```
gh workflow run build-ectocore-beta.yml --repo liamjames/_core --ref <branch>
gh workflow run build-ectocore-beta.yml --repo liamjames/_core --ref <branch> -f cpu_report=true
```
