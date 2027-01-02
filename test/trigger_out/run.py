"""Host tests of the trigger output (lib/trig_out.h).

test_trigger_out.c (0.28.0, BS-23): the detector and the pulses from main.c,
against a small model of the audio blocks, the step timer and the main loop.
test_effects.c (0.28.1, BS-24): the triggers against the finished audio with
the firmware's own beat repeat and triplet repeat, and models of the
rhythmic edits, retriggers, tape stop and cuts.

--root tests another checkout. One from before 0.28.0 runs its own detector
(main.c and lib/ectocore_loopstart_trig.h) in the first test only, which
shows BS-23; 0.28.0 shows BS-24 in the second."""
from pathlib import Path
import argparse
import os
import subprocess
import sys
import tempfile

here = Path(__file__).resolve().parent
ap = argparse.ArgumentParser()
ap.add_argument("--root", default=str(here.parents[1]))
ap.add_argument("--only", choices=["pulses", "effects"])
args = ap.parse_args()
root = Path(args.root).resolve()
main = (root / "main.c").read_text()
trig = root / "lib/trig_out.h"
old = not trig.exists()  # before 0.28.0
flags = ["-DOLD_DETECTOR"] if old else []
if not old and "TrigOut_finish" not in trig.read_text():
    flags = ["-DOLD_TRIG_OUT"]  # 0.28.0
if "PHASE_WHOLE" in (root / "lib/globals.h").read_text():
    # jumps begin right at their hit, or are published the read-ahead early;
    # before 0.34.0 they began 28 ms into it
    flags.append("-DWHOLE")


def cut(first, last):
    i = main.index(first)
    return main[i:main.index(last, i)]


with tempfile.TemporaryDirectory() as directory:
    d = Path(directory)
    if old:
        (d / "pulse.h").write_text(cut("static void ecto_emit_trigger", "#endif"))
        (d / "detector.h").write_text(
            cut("  // check to see if a phase crossed a boundary",
                "#ifdef INCLUDE_ECTOCORE\n    // random transients") + "  }\n")
    else:
        (d / "pulse.h").write_text(cut("static void ecto_emit_trigger", "#endif"))
        (d / "detector.h").write_text("")
    # a generated table of the beat repeat, if there was no build yet
    table = "crossfade4_441.h"
    if not any((r / "lib" / table).exists() for r in (root, here.parents[1])):
        (d / table).write_text(subprocess.run(
            [sys.executable, str(root / "lib/crossfade4.py"), "441"],
            check=True, capture_output=True, text=True).stdout)

    def test(source):
        exe = str(d / Path(source).stem)
        # (upstream's fixed point shifts negative values left)
        subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra",
                        "-Werror", "-Wno-sign-compare", "-Wno-unused-function",
                        "-Wno-unused-variable", "-fsanitize=address,undefined",
                        "-fno-sanitize=shift", *flags, f"-I{d}", f"-I{root / 'lib'}",
                        f"-I{here.parents[1] / 'lib'}",
                        str(here / source), "-lm", "-o", exe], check=True)
        r = subprocess.run([exe], timeout=120, capture_output=True, text=True)
        sys.stdout.write(r.stdout)
        sys.stderr.write(r.stderr)
        return r.returncode

    failed = 0
    if args.only != "effects":
        failed |= test("test_trigger_out.c")
    if args.only != "pulses" and not old:
        failed |= test("test_effects.c")
    raise SystemExit(failed != 0)
