"""Host tests of the sample sets: the catalogue index, the background reader
and the gap-free swap (lib/bank_metadata.c, lib/fork_set_swap.h)."""
from pathlib import Path
import os
import subprocess
import tempfile
root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as directory:
    for name in ('test_index', 'test_next', 'test_swap', 'test_bank'):
        exe = str(Path(directory) / name)
        extra = ['-pthread', '-Wno-unused-function'] if name in ('test_swap', 'test_bank') else []
        subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-Itest/set_index', '-Ilib', *extra,
                        f'test/set_index/{name}.c', '-lm', '-o', exe], cwd=root, check=True)
        # just after power-on, 40 minutes later (BS-29) and as the timer wraps round
        times = (0, 40 * 60 * 1000000, 2 ** 32 - 200000) if name in ('test_swap', 'test_bank') else (0,)
        for at in times:
            subprocess.run([exe], cwd=root, check=True, env={**os.environ, 'TIME_AT': str(at)})
