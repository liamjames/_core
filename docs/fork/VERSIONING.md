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

Since 0.12.0 the module shows its fork version on the LEDs for 2.5 s at
boot, once startup is done:

- **MINOR:** that many ring LEDs green, clockwise from the first slice's
  LED (up to 16);
- **PATCH:** that many ring LEDs blue, counting back from the last LED;
  where they meet with green they show cyan;
- **MAJOR:** the two mode LEDs red from 1.0.0 on.

So 0.12.0 is twelve green LEDs, and 0.12.2 adds two blue ones at the other
end. It is also printed over USB serial (`[ectocore] fork fx-v0.12.0`). The
sysex version stays upstream's.

Start a build:

```
gh workflow run build-ectocore-beta.yml --repo liamjames/_core --ref <branch>
gh workflow run build-ectocore-beta.yml --repo liamjames/_core --ref <branch> -f cpu_report=true
```
