# Changelog

All versions are on core 8.1.0 and none is hardware-verified yet (no
`fx-v*` tags). Versions before 0.7.0 were assigned after the fact, so their
builds carry the old name `ectocore_beta_hardware_v8.1.0`.

## 0.7.1

- The OTT is switched off. On hardware it still made the output choppy
  during some effects. It is compiled out behind `ECTOCORE_OTT` in
  `lib/ott.h`, so it uses no RAM or CPU and adds no latency. The code
  stays for a later rework (see the roadmap).

## 0.7.0

- BREAK knob intensity (`lib/break_intensity.h`): 0 at 10 o'clock (jungle),
  146 at 2 o'clock (breakcore), 256 fully right.
- **Retriggers:**
  - rates from 1/8–1/32 up to 1/32–1/128;
  - rolls of 2–4 slices up to 4–12;
  - pitched steps up to 9 half-semitones per retrigger;
  - extreme bursts on 33 % of tight slices at 10 o'clock, up to 94 % fully
    right;
  - more two-slice bursts, faster constant rolls and wider bends further
    right.
- **Beat repeat:**
  - loops from 1/4–1/16 up to 1/16–1/64;
  - 1–2 slices up to 2–8;
  - the length is clamped to the ring buffer. It could overflow before at
    slow tempos.
- **Triplet repeat:**
  - halved and quartered triplets towards the right;
  - two-slice bursts from 42 % up to 78 %;
  - the safety limit now works from the burst length.
- Docs: design philosophy, effects review, roadmap, versioning
  (`docs/fork/`), and agent instructions (`AGENTS.md`).
- CI names builds `fx-v<version>[-dev.<sha>]_core-<core>`.
- Python simulation models are in `dev/fork-sim/`.

## 0.6.2 (3267eb0)

- OTT transient guard: during an onset a band's gain holds the hit between
  its dry level (plus the shaper's boost) and 3 dB above it. Leftover
  compression can no longer squash a hit.

## 0.6.1 (05d62c2): do not use

- OTT: 2.9 ms lookahead (no burst at the start of each hit), timings tuned
  for breaks, soft-knee hiss floor, loudness compensation.
- Superseded by 0.6.2: the lookahead let compression squash transients by up
  to 13 dB.

## 0.6.0 (2daa5ec)

- Retriggers twice as likely on snare slices.
- Extreme retrigger bursts (constant, speed up, slow down) on tight slices.

## 0.5.0 (78a700f)

- The Amen loop protects kicks and snaps changed steps to snares fully
  right.
- BREAK: time stretch and tape stop avoid kicks. Beat repeat and triplet
  repeat favour snares.

## 0.4.0 (b095220)

- The Amen knob plays full-length Turing-style slice loops. Fully left is the
  original loop and rerolls.

## 0.3.1 (7c01a34)

- OTT: fixed the choppy release (attack-only transient shaper, softer hiss
  floor).

## 0.3.0 (b9a3566)

- OTT: hiss floor, per-band transient shaper, less bass grit.

## 0.2.3 (bcd0274), 0.2.2 (6499071), 0.2.1 (fded6a5)

- BREAK time stretch hard-limited to 1–2 slices.
- Triplet repeat plays one- or two-slice bursts.
- Long triplet stutters stopped, and effects locked to the external clock.

## 0.2.0 (75ea850)

- Tempo-synced OTT driven by the BREAK knob.

## 0.1.0 (dab15e5)

- The triplet beat repeat replaces the delay, and the slice tunnel replaces
  the reverb.
- Includes the earlier fork patches:
  - analog-style output limiter (6be2c14);
  - turning the BREAK knob down stops running grimoire effects (546ee9f);
  - BETA hardware CI (b7aecf1).
