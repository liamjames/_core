# One-shots onto the card (Ectocore fork)

`oneshot.py` puts a sound straight onto the SD card as a one-shot, tagged
the way the slice tunnel (BREAK 8, 0.26.0) looks for: one slice over the
whole sound, one-shot on, tempo match off, play mode 1. It sits next to the
loops already on the card (ReeseGen exports included) and needs neither the
sample manager nor any Python packages. Python 3.8 or later; FFmpeg on the
PATH for anything that is not WAV.

The tunnel only picks one-shots in the bank that is playing, so put them in
the banks with your loops.

```
python oneshot.py list S:\
python oneshot.py add S:\ C:\Sounds\hit.wav --bank 3
python oneshot.py add S:\ C:\Sounds\hit.wav --bank 3 --slot 16 --replace
python oneshot.py mark S:\ --bank 3 --slot 4
python oneshot.py check S:\
```

- Banks and slots count from 1, as on the module. Without `--slot` the
  first free slot is used; a full bank needs `--slot N --replace`.
- Replaced files are copied to `oneshot-backup\<date-time>\` on the card
  first. `mark` (and `mark --off`) also backs up the `.info` it changes.
- Silence at the start and end is cut (1 ms kept before the hit), so the
  hit lands as soon as the tunnel drops it in; `--keep-silence` keeps it.
- Mono stays mono and stereo stays stereo; `--mono` or `--stereo` changes
  that. Any rate is resampled to 44.1 kHz; the peak is set to -6 dBFS and
  half a second of circular padding goes on each end, as the sample manager
  does.
- With a `sets/` folder give `--set N`. The tool deletes the `index.bin` of
  the folder it writes to, so the module rebuilds it at the next power-on.

`test/oneshot/run.py` writes a card with the tool and reads it back with
the firmware's own parser (`lib/bank_metadata.c`); the build scenarios run
it with every build.
