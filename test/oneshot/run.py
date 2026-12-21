"""Ectocore fork: dev/fork-oneshot/oneshot.py writes one-shots the firmware
accepts. Writes a card from synthetic sources, checks the tool's own rules
(free slot, full bank, replace with backup, mark, sets, index.bin), then
scans and loads the card with the firmware's parser (lib/bank_metadata.c)."""
from pathlib import Path
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / 'dev' / 'fork-oneshot'))
import oneshot  # noqa: E402

RATE = 44100


def wav(path, rate, channels, bits, frames, fmt=1, extensible=False, lead=0):
    vals = [0.0] * (lead * channels)
    for n in range(frames):
        env = math.exp(-n / (rate * 0.05))
        for c in range(channels):
            vals.append(0.9 * env * math.sin(2 * math.pi * (110 + 55 * c) * n / rate))
    if fmt == 3:
        pcm = struct.pack(f'<{len(vals)}{"f" if bits == 32 else "d"}', *vals)
    elif bits == 8:
        pcm = bytes(int(128 + v * 127) for v in vals)
    elif bits == 16:
        pcm = struct.pack(f'<{len(vals)}h', *(int(v * 32767) for v in vals))
    elif bits == 24:
        pcm = b''.join(struct.pack('<i', int(v * 8388607))[:3] for v in vals)
    else:
        pcm = struct.pack(f'<{len(vals)}i', *(int(v * 2147483647) for v in vals))
    block = channels * bits // 8
    if extensible:
        fmt_body = struct.pack('<HHIIHHHHI16s', 0xFFFE, channels, rate, rate * block, block, bits,
                               22, bits, 0, struct.pack('<H', fmt) + bytes(14))
    else:
        fmt_body = struct.pack('<HHIIHH', fmt, channels, rate, rate * block, block, bits)
    extra = b'LIST' + struct.pack('<I', 5) + b'abcde\x00'   # an odd chunk before the data
    body = b'WAVE' + b'fmt ' + struct.pack('<I', len(fmt_body)) + fmt_body + extra
    body += b'data' + struct.pack('<I', len(pcm)) + pcm
    Path(path).write_bytes(b'RIFF' + struct.pack('<I', len(body)) + body)


def tool(*args, ok=True):
    r = subprocess.run([sys.executable, '-I', str(root / 'dev/fork-oneshot/oneshot.py'), *map(str, args)],
                       capture_output=True, text=True)
    if (r.returncode == 0) != ok:
        sys.exit(f'oneshot.py {" ".join(map(str, args))}: exit {r.returncode}\n{r.stdout}{r.stderr}')
    return r.stdout + r.stderr


def loop_info(size, channels):
    # a 16-slice loop like the sample manager's (tempo match on, play mode 0)
    sl = [(size * k // 16 // 4 * 4, size * (k + 1) // 16 // 4 * 4, 0) for k in range(16)]
    return oneshot.encode_info(size, channels, one_shot=False, bpm=170, play_mode=0,
                               tempo_match=True, splice=96, slices=sl,
                               transients=([10, 20], [30], list(range(40, 71))))


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    src = tmp / 'src'
    src.mkdir()
    wav(src / 'm48_24.wav', 48000, 1, 24, 7001)           # odd frames, resampled
    wav(src / 's44_f32.wav', 44100, 2, 32, 4410, fmt=3)
    wav(src / 'm22_8.wav', 22050, 1, 8, 2205)
    wav(src / 's96_ext16.wav', 96000, 2, 16, 9600, extensible=True)
    wav(src / 'q44_32.wav', 44100, 4, 32, 2000)            # four channels

    card = tmp / 'card'
    (card / 'bank2').mkdir(parents=True)
    # bank 2 already has loops in slots 1 and 2, as from the sample manager
    for s in (0, 1):
        frames = 44100
        size = frames * 2 * 2
        oneshot.write_wav(card / f'bank2/{s}.0.wav', [[0.1] * frames, [0.2] * frames], frames)
        (card / f'bank2/{s}.0.wav.info').write_bytes(loop_info(size, 2))
    (card / 'index.bin').write_bytes(b'x' * 16)

    out = tool('add', card, src / 'm48_24.wav', '--bank', 2)
    assert 'bank 2 slot 3' in out and 'mono' in out, out
    assert not (card / 'index.bin').exists(), 'index.bin not deleted'
    tool('add', card, src / 's44_f32.wav', '--bank', 2)
    tool('add', card, src / 'm22_8.wav', '--bank', 5, '--slot', 16)
    tool('add', card, src / 's96_ext16.wav', '--bank', 5, '--mono')
    tool('add', card, src / 'q44_32.wav', '--bank', 5)
    tool('add', card, src / 'm22_8.wav', '--bank', 6, '--stereo')
    out = tool('add', card, src / 'm22_8.wav', '--bank', 5, '--slot', 16, ok=False)
    assert '--replace' in out, out
    out = tool('add', card, src / 's44_f32.wav', '--bank', 5, '--slot', 16, '--replace')
    assert 'backed up' in out, out
    assert len(list((card / 'oneshot-backup').glob('*/bank5_15.0.wav*'))) == 2

    # header exactly 44 bytes (the firmware reads audio from byte 44), padding
    # half a second each side, peak -6 dBFS
    for f in (card / 'bank2/2.0.wav', card / 'bank5/15.0.wav'):
        b = f.read_bytes()
        assert b[36:40] == b'data', f
        data, ch, rate = oneshot.wav_data_bytes(f)
        i = oneshot.decode_info((f.parent / (f.name + '.info')).read_bytes())
        assert data == i['size'] + RATE * ch * 2 and rate == RATE, f
        peak = max(abs(v) for v in struct.unpack_from(f'<{data // 2}h', b, 44))
        assert abs(20 * math.log10(peak / 32767) + 6) < 0.1, peak
    m = oneshot.decode_info((card / 'bank2/2.0.wav.info').read_bytes())
    assert m['size'] == round(7001 * 44100 / 48000) * 2 and m['channels'] == 1, m

    # silence at the start is cut to 1 ms before the hit, unless kept
    wav(src / 'late.wav', 44100, 1, 16, 4410, lead=22050)
    tool('add', card, src / 'late.wav', '--bank', 7)
    tool('add', card, src / 'late.wav', '--bank', 7, '--keep-silence')
    a = oneshot.decode_info((card / 'bank7/0.0.wav.info').read_bytes())['size'] // 2
    b = oneshot.decode_info((card / 'bank7/1.0.wav.info').read_bytes())['size'] // 2
    assert b == 22050 + 4410 and 4410 <= a <= 4410 + 45, (a, b)
    want_extra = ''
    if shutil.which('ffmpeg'):    # other formats through FFmpeg
        subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-y', '-i', src / 's44_f32.wav',
                        src / 'aiff.aiff'], check=True)
        tool('add', card, src / 'aiff.aiff', '--bank', 7)
        want_extra = '7 3 2 1\n'
    else:
        print('no FFmpeg here: other formats not tested')

    # a full bank says so
    full = tmp / 'full'
    for s in range(16):
        (full / 'bank1').mkdir(parents=True, exist_ok=True)
        oneshot.write_wav(full / f'bank1/{s}.0.wav', [[0.1] * 100], 100)
        (full / f'bank1/{s}.0.wav.info').write_bytes(oneshot.encode_info(200, 1))
    out = tool('add', full, src / 'm22_8.wav', '--bank', 1, ok=False)
    assert 'full' in out, out

    # mark a loop one-shot and back; tempo match goes off and stays off
    tool('mark', card, '--bank', 2, '--slot', 1)
    i = oneshot.decode_info((card / 'bank2/0.0.wav.info').read_bytes())
    assert i['one_shot'] and not i['tempo_match'] and len(i['slices']) == 16
    assert len(i['transients'][2]) == 31
    tool('mark', card, '--bank', 2, '--slot', 1, '--off')
    i = oneshot.decode_info((card / 'bank2/0.0.wav.info').read_bytes())
    assert not i['one_shot']

    # sets: refuses without --set, writes into the set and drops its index
    sets = tmp / 'sets_card'
    (sets / 'sets/001').mkdir(parents=True)
    (sets / 'sets/002').mkdir()
    (sets / 'sets/002/index.bin').write_bytes(b'x')
    out = tool('add', sets, src / 'm22_8.wav', '--bank', 1, ok=False)
    assert '--set' in out, out
    tool('add', sets, src / 'm22_8.wav', '--bank', 1, '--set', 2)
    assert (sets / 'sets/002/bank1/0.0.wav.info').exists()
    assert not (sets / 'sets/002/index.bin').exists()

    out = tool('check', card)
    assert 'all samples look right' in out, out
    out = tool('list', card)
    assert 'bank  2: 1 2 3* 4*' in out, out

    # the firmware's parser reads them all
    exe = str(tmp / 'test_card')
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-D_DEFAULT_SOURCE', '-Itest/oneshot', '-Ilib',
                    'test/oneshot/test_card.c', '-lm', '-o', exe], cwd=root, check=True)
    want = ('2 1 2 0\n2 2 2 0\n2 3 1 1\n2 4 2 1\n5 16 2 1\n5 1 1 1\n5 2 2 1\n6 1 2 1\n'
            '7 1 1 1\n7 2 1 1\n' + want_extra)
    subprocess.run([exe, str(card)], input=want, text=True, check=True)
    subprocess.run([exe, str(sets / 'sets/002')], input='1 1 1 1\n', text=True, check=True)
print('oneshot tool: card written, tool rules and firmware parser checks passed')
