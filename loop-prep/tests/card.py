"""Ectocore card files, written from the format's description and not from any
engine's code, so a mistake in an engine cannot hide in the tests."""
import hashlib, json, struct
from dataclasses import dataclass, field
from pathlib import Path
import numpy as np

RATE, PAD = 44100, 22050


@dataclass
class Info:
    size: int; bpm: int; ch: int; splice: int; start: list; stop: list; types: list
    lanes: list = field(default_factory=lambda: [[], [], []])   # units of 16 frames
    play_mode: int = 0; one_shot: int = 0; tempo_match: int = 1; variable: int = 0

    def pack(s):
        n = len(s.start); c = [len(l) for l in s.lanes]
        flags = s.bpm | s.play_mode << 9 | s.one_shot << 12 | s.tempo_match << 13 | (s.ch == 2) << 15 | 1 << 16
        return (struct.pack('<IIHB', s.size, flags, s.splice | s.variable << 15, n) + struct.pack(f'<{n}i', *s.start)
                + struct.pack(f'<{n}i', *s.stop) + bytes(s.types) + struct.pack('<HHH', *c) + struct.pack(f'<{sum(c)}H', *sum(s.lanes, [])))

    @staticmethod
    def read(path):
        d = Path(path).read_bytes(); size, fl, sp = struct.unpack_from('<IIH', d); n = d[10]; p = 11
        a = list(struct.unpack_from(f'<{n}i', d, p)); z = list(struct.unpack_from(f'<{n}i', d, p + 4 * n)); t = list(d[p + 8 * n:p + 9 * n]); p += 9 * n
        c = struct.unpack_from('<HHH', d, p); m = list(struct.unpack_from(f'<{sum(c)}H', d, p + 6))
        assert p + 6 + 2 * sum(c) == len(d), 'bytes left over in the .info'
        return Info(size, fl & 511, (fl >> 15 & 1) + 1, sp & 32767, a, z, t, [m[:c[0]], m[c[0]:c[0] + c[1]], m[c[0] + c[1]:]], fl >> 9 & 7, fl >> 12 & 1, fl >> 13 & 1, sp >> 15)


def wav_bytes(loop):
    """The loop (frames x channels, int16) as the card holds it: half a second of itself on each side."""
    k = np.arange(-PAD, len(loop) + PAD) % len(loop); d = loop[k].astype('<i2').tobytes(); ch = loop.shape[1]
    return b'RIFF' + struct.pack('<I', len(d) + 36) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, ch, RATE, RATE * ch * 2, ch * 2, 16) + b'data' + struct.pack('<I', len(d)) + d


def read_wav(path):
    """All frames after byte 44, as the firmware reads them, and the header."""
    b = Path(path).read_bytes(); ch = struct.unpack_from('<H', b, 22)[0]
    return np.frombuffer(b[44:], '<i2').reshape(-1, ch), b[:44]


def write_loop(bank, slot, loop, info, name):
    bank = Path(bank); bank.mkdir(parents=True, exist_ok=True); w = wav_bytes(loop)
    (bank / f'{slot}.0.wav').write_bytes(w); (bank / f'{slot}.0.wav.info').write_bytes(info.pack())
    (bank / f'{slot}.name.json').write_text(json.dumps(dict(schema=1, name=name, originalFilename=name, audioSha256=hashlib.sha256(w).hexdigest()), indent=2))


def snapshot(root):
    """Every file under a folder and its hash."""
    return {str(p.relative_to(root)): hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(Path(root).rglob('*')) if p.is_file()}
