"""Host test of the time signature, grouping and bar from WITCHLETS (CC 85,
86, 87 and 102, 0.29.0): lib/break_bar.h, lib/midi_bar.h, lib/amen_turing.h.
Model: dev/fork-sim/witchlets.py."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as directory:
    exe = str(Path(directory) / "test")
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                    "-Wno-unused-function", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-Ilib", "test/meter/test_meter.c", "-o", exe], cwd=root, check=True)
    subprocess.run([exe], cwd=root, check=True, timeout=120)
