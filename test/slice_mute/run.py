"""Host test of the slice mute over MIDI (CC 102, 0.28.0, lib/slice_mute.h),
and of its wiring: it may touch the finished output and trig out only, or
the loop would not come back in sync."""
from pathlib import Path
import os
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]


def code(rel):
    s = (root / rel).read_text(errors="replace")
    return re.sub(r"//[^\n]*|/\*.*?\*/", "", s, flags=re.S)


main, audio = code("main.c"), code("lib/audio_callback.h")
midi, ecto = code("lib/midicallback.h"), code("lib/ectocore.h")
assert re.search(r"case cc_fork_slice_mute:\s*(?:if \(value >= 1 && value <= MIDI_PHRASE_BARS\) \{[^}]*break;\s*\}\s*)?slice_mute_request\(value >= 64,", midi)
# state is read or written nowhere else in the firmware
users = {p.relative_to(root).as_posix(): re.findall(r"slice_mute_\w+", code(p.relative_to(root)))
         for p in [root / "main.c", *(root / "lib").glob("*.h")]}
users = {k: sorted(v) for k, v in users.items() if v and k != "lib/slice_mute.h"}
assert users == {
    "main.c": ["slice_mute_on", "slice_mute_tick"],
    "lib/audio_callback.h": ["slice_mute_process"] * 2,
    "lib/midicallback.h": ["slice_mute_request"],
    "lib/ectocore.h": ["slice_mute_clear"] * 3,
}, users
# both output paths, after the OTT and the limiter
for part in audio.split("slice_mute_process(")[:2]:
    assert part.rindex("Ott_process(") < part.rindex("output_limiter_process(")
assert "Ott_process(" not in audio.split("slice_mute_process(")[2]
# the change is taken before the tick publishes its slice
step = main[main.index("(timer_step)"):]
assert step.index("slice_mute_tick(") < step.index("do_update_phase_from_beat_current(")
# every trigger goes through the one function the mute silences
assert re.search(r"void ecto_emit_trigger\(void\) \{\s*if \(slice_mute_on\) return;", main)
assert len(re.findall(r"gpio_put\(GPIO_TRIG_OUT, 1\)", main + ecto)) == 1

with tempfile.TemporaryDirectory() as directory:
    exe = str(Path(directory) / "test")
    subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-Ilib", "test/slice_mute/test_slice_mute.c",
                    "-o", exe], cwd=root, check=True)
    subprocess.run([exe], cwd=root, check=True, timeout=60)
