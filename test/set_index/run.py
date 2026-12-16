"""Host test of the sample sets catalogue index (lib/bank_metadata.c)."""
from pathlib import Path
import os
import subprocess
import tempfile
root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as directory:
    exe = str(Path(directory) / 'set_index')
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-Itest/set_index', '-Ilib',
                    'test/set_index/test_index.c', '-lm', '-o', exe], cwd=root, check=True)
    subprocess.run([exe], cwd=root, check=True)
