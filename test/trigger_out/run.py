"""Host test of the trigger output (0.28.0, BS-23): the detector in
lib/trig_out.h and the pulses from main.c, against a small model of the audio
blocks, the step timer and the main loop.

--root tests another checkout. One from before 0.28.0 runs its own detector
(main.c and lib/ectocore_loopstart_trig.h), which shows the bug."""
from pathlib import Path
import argparse
import os
import subprocess
import tempfile

here = Path(__file__).resolve().parent
ap = argparse.ArgumentParser()
ap.add_argument("--root", default=str(here.parents[1]))
root = Path(ap.parse_args().root).resolve()
main = (root / "main.c").read_text()
old = not (root / "lib/trig_out.h").exists()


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
    exe = str(d / "test")
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-O1", "-g", "-Wall", "-Wextra",
                    "-Werror", "-Wno-sign-compare", "-Wno-unused-function", "-Wno-unused-variable",
                    "-fsanitize=address,undefined",
                    *(["-DOLD_DETECTOR"] if old else []), f"-I{d}", f"-I{root / 'lib'}",
                    str(here / "test_trigger_out.c"), "-lm", "-o", exe], check=True)
    raise SystemExit(subprocess.run([exe], timeout=60).returncode)
