"""Host test of the slice tunnel's one-shot path (0.26.0): the tunnel step
and its landing, taken from main.c, against the timer's two step orders
(internal clock, external clock). Model: dev/fork-sim/tunnel.py."""
from pathlib import Path
import os
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
main = (root / "main.c").read_text()
start = main.index("static uint8_t slice_tunnel_window")
end = main.index("#endif", main.index("static void slice_tunnel_land(void)"))
with tempfile.TemporaryDirectory() as directory:
    (Path(directory) / "slice_tunnel_step.h").write_text(main[start:end])
    exe = str(Path(directory) / "test")
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", f"-I{directory}", "test/slice_tunnel/test_slice_tunnel.c",
                    "-o", exe], cwd=root, check=True)
    subprocess.run([exe], cwd=root, check=True, timeout=30)
