"""The owner's firmware, compiled for this computer: what it accepts, and where it
really cuts a loop. Pinned copies are in firmware/, with the commit they came from."""
import ctypes, json, os, subprocess, tempfile
from pathlib import Path

HERE = Path(__file__).parent / 'firmware'; OUT = Path(tempfile.mkdtemp(prefix='prep-fw-')); VERSIONS = sorted(p.name for p in HERE.iterdir() if p.is_dir())
arr = lambda x: (ctypes.c_int * max(1, len(x)))(*x)
_built = {}


def _cc(out, *args):
    if out not in _built: subprocess.run([os.environ.get('CC', 'cc'), '-std=gnu11', '-O1', '-w', *args, '-o', str(OUT / out)], check=True); _built[out] = 1
    return str(OUT / out)


def accepts(card, version=VERSIONS[-1]):
    exe = _cc(f'reader-{version}', f'-I{HERE}', f'-I{HERE / version}', str(HERE / 'reader.c'))
    return json.loads(subprocess.run([exe, str(card)], check=True, capture_output=True, text=True).stdout)


def cuts(info, version, meter=(4, 4, -1), bpm=140, amen=(16, 32), bars=64, seeds=(1, 2)):
    """Frames of the loop that AMEN jumps to (each jump, so a popular cut counts more), or None
    if this firmware cannot play the loop by the phrase."""
    so = _cc(f'host-{version}.so', '-fPIC', '-shared', f'-I{HERE / version}', str(HERE / version / 'host.c')); C = ctypes.CDLL(so); new = version >= '0.33'
    C.g_tempo(60); C.g_tempo(bpm); i = info
    if not C.g_load(i.size, i.splice, len(i.start), i.ch, arr(i.start), arr(i.stop), arr(i.types), arr([len(x) for x in i.lanes]), arr(sum(i.lanes, []))): return None
    bar = C.g_meter(*meter)
    if not bar: return None
    got = []; loop = C.g_info(0) * 0 + round(i.size / i.splice / len(i.start) * 48)           # bytes in a 1/16
    for a in amen:
        if new: C.g_knobs(a, -1, 0xFFFF)
        for s in seeds:
            C.g_reroll(ctypes.c_uint(s), 16) if new else C.g_reroll(ctypes.c_uint(s)); last = None
            for b in range(bars):
                ev, fx = arr([0] * 320), arr([0] * 9)
                if new: n = C.g_bar(b, -1, 0, arr([0] * 64), arr([0] * 64), arr([0] * 64), arr([0] * 64), ev, fx, arr([0] * 72))
                else:
                    src, nxt = arr([0] * 64), arr([0] * 64); C.g_amen(a, b, src); C.g_amen(a, b + 1, nxt); n = C.g_bar(src, nxt[0], b % 4, -1, 0, 0, ctypes.c_uint(1), ev, fx)
                for k in range(n):
                    at, ph, _, lvl, _ = ev[5 * k:5 * k + 5]; t = b * bar * 48 + at
                    if last is not None:
                        want = (last[1] + (t - last[0]) * loop / 48) % i.size; gap = abs(want - ph); gap = min(gap, i.size - gap)
                        if gap > loop / 8 and not lvl & 0xC0: got.append(ph // (2 * i.ch))      # not simply playing on
                    last = (t, ph)
    return got
