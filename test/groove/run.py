"""Host test of AMEN and BREAK by the phrase (0.31.0): lib/groove_plan.h,
lib/groove.h, lib/groove_fx.h. First the rules of the plans (the model,
dev/fork-sim/groove.py, runs the same C), then the timer and the main loop on
a clock with a block-by-block audio core."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as directory:
    exe = str(Path(directory) / "test")
    subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
                    "-Wno-unused-function", "-Wno-unused-variable", "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", "-Ilib", "test/groove/test_groove.c", "-o", exe, "-lm"], cwd=root, check=True)
    jobs = [subprocess.Popen([exe, str(loop)], cwd=root) for loop in range(4)]
    jobs.append(subprocess.Popen([sys.executable, "dev/fork-sim/groove.py"], cwd=root, stdout=subprocess.DEVNULL))
    slices = str(Path(directory) / "slices")
    subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-Ilib", "test/groove/whole_slices.c", "-o", slices], cwd=root, check=True)
    jobs.append(subprocess.Popen([slices], cwd=root))
    codes = [j.wait(timeout=300) for j in jobs]
if any(codes):
    sys.exit("groove: failed")
print("groove: ok")
