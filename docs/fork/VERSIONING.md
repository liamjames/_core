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
| Manual run with the `ott` input (OTT on, for listening) | `ectocore_beta_hardware_fx-v0.11.0-dev.<sha7>_core-8.1.0_ott` |

- **A `-dev.<sha>` build** is a build of that commit. It has not been tested
  on hardware.
- **A tag `fx-vX.Y.Z`** means the owner has tested that version on the
  module. Only the owner creates tags; agents do not. The tag must match
  `FORK_VERSION`, or the CI build fails.

Start a build:

```
gh workflow run build-ectocore-beta.yml --repo liamjames/_core --ref <branch>
gh workflow run build-ectocore-beta.yml --repo liamjames/_core --ref <branch> -f ott=true
```
