#!/usr/bin/env python3
"""Ectocore fork: put a one-shot on the SD card, tagged so the firmware's
slice tunnel (BREAK 8, 0.26.0) can drop it in.

Plain Python 3.8+, no packages. Writes exactly what the _core sample manager
(v8.1.0-v8.2.1, sample-manager/Source) writes for a one-shot:

  bankN/S.0.wav       44.1 kHz 16-bit PCM, mono or stereo, peak at -6 dBFS,
                      with half a second of circular padding before and after
  bankN/S.0.wav.info  one slice over the whole sample, one-shot on, tempo
                      match off, play mode 1, 120 BPM, splice trigger 192,
                      metadata version 1 with no transient markers

Commands (run `python oneshot.py -h` for all options):

  python oneshot.py list S:\\                      every bank and slot, one-shots marked
  python oneshot.py add S:\\ hit.wav --bank 3      the first free slot of bank 3
  python oneshot.py add S:\\ hit.wav --bank 3 --slot 15 --replace
                                                   replace slot 15 (old files backed up)
  python oneshot.py mark S:\\ --bank 3 --slot 4    mark an existing sample one-shot
  python oneshot.py check S:\\                     check every .info against the wav

Banks and slots count from 1, as on the module. With a sets/ folder on the
card, give --set N; the set's index.bin is deleted so the module rebuilds it
at power-on. Source files: WAV (8, 16, 24 or 32-bit PCM, 32 or 64-bit
float, any rate, any channel count); MP3, AIFF, FLAC and others too when
FFmpeg is installed. Silence at the start and end is cut (--keep-silence
keeps it), so the hit starts at once when the slice tunnel drops it in.
"""
import argparse
import datetime
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile

RATE = 44100
PEAK = 10 ** (-6 / 20)          # the sample manager normalises to -6 dBFS
SPLICE_ONE_SHOT = 192           # updateSpliceTrigger with beats = 1, one slice
PLAY_MODE_ONE_SHOT = 1          # zeptocore.go: SplicePlayback = 1
BPM_ONE_SHOT = 120


# ---- reading the source ------------------------------------------------

def read_wav(path):
    """(rate, channels, frames as a list of per-channel float lists)."""
    with open(path, 'rb') as f:
        data = f.read()
    if data[:4] != b'RIFF' or data[8:12] != b'WAVE':
        raise SystemExit(f'{path}: not a WAV file (export it as WAV first)')
    pos, fmt, pcm = 12, None, None
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack_from('<I', data, pos + 4)[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b'fmt ':
            fmt = body
        elif cid == b'data':
            pcm = body
        pos += 8 + size + (size & 1)
    if fmt is None or pcm is None:
        raise SystemExit(f'{path}: WAV without fmt or data chunk')
    tag, channels, rate = struct.unpack_from('<HHI', fmt, 0)
    bits = struct.unpack_from('<H', fmt, 14)[0]
    if tag == 0xFFFE and len(fmt) >= 26:  # WAVE_FORMAT_EXTENSIBLE
        tag = struct.unpack_from('<H', fmt, 24)[0]
    width = bits // 8
    if channels < 1 or width < 1:
        raise SystemExit(f'{path}: unsupported WAV format')
    n = len(pcm) // (width * channels)
    total = n * channels
    if tag == 1 and bits == 8:
        vals = [(b - 128) / 128 for b in pcm[:total]]
    elif tag == 1 and bits == 16:
        vals = [v / 32768 for v in struct.unpack_from(f'<{total}h', pcm)]
    elif tag == 1 and bits == 24:
        vals = []
        for i in range(total):
            b = pcm[3 * i:3 * i + 3]
            v = b[0] | b[1] << 8 | b[2] << 16
            vals.append((v - (1 << 24) if v & 0x800000 else v) / 8388608)
    elif tag == 1 and bits == 32:
        vals = [v / 2147483648 for v in struct.unpack_from(f'<{total}i', pcm)]
    elif tag == 3 and bits == 32:
        vals = list(struct.unpack_from(f'<{total}f', pcm))
    elif tag == 3 and bits == 64:
        vals = list(struct.unpack_from(f'<{total}d', pcm))
    else:
        raise SystemExit(f'{path}: unsupported WAV encoding (format {tag}, {bits} bits)')
    chans = [vals[c::channels] for c in range(channels)]
    return rate, channels, chans


def resample(x, src, dst):
    """Windowed-sinc resampling (Blackman, 16 zero crossings each side)."""
    if src == dst:
        return list(x)
    ratio = dst / src
    cutoff = min(1.0, ratio)            # low-pass below the lower Nyquist
    half = 16
    width = half / cutoff
    out = []
    n_out = int(math.floor(len(x) * ratio))
    for j in range(n_out):
        t = j / ratio
        i0 = int(math.floor(t - width)) + 1
        i1 = int(math.floor(t + width))
        acc = 0.0
        for i in range(max(i0, 0), min(i1, len(x) - 1) + 1):
            d = t - i
            u = d * cutoff
            s = 1.0 if u == 0 else math.sin(math.pi * u) / (math.pi * u)
            w = 0.42 + 0.5 * math.cos(math.pi * d / width) + 0.08 * math.cos(2 * math.pi * d / width)
            acc += x[i] * s * w * cutoff
        out.append(acc)
    return out


def decode_other(path):
    """MP3, AIFF, FLAC and the rest through FFmpeg, when it is installed."""
    tmp = tempfile.NamedTemporaryFile(suffix='.wav', delete=False)
    tmp.close()
    try:
        r = subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', path, '-vn', '-ar', str(RATE),
                            '-c:a', 'pcm_f32le', tmp.name], capture_output=True, text=True)
    except FileNotFoundError:
        os.remove(tmp.name)
        raise SystemExit(f'{path}: not a WAV file, and FFmpeg is not installed to convert it')
    try:
        if r.returncode:
            raise SystemExit(f'{path}: FFmpeg could not read it: {r.stderr.strip()}')
        return read_wav(tmp.name)
    finally:
        os.remove(tmp.name)


def trim(chans, rate):
    """Cut silence (below -60 dBFS) at both ends, keeping 1 ms before the
    first sound, so the hit starts at once when the tunnel drops it in."""
    quiet = 0.001
    n = len(chans[0])
    loud = [i for i in range(n) if any(abs(c[i]) > quiet for c in chans)]
    if not loud:
        raise SystemExit('the source is silent')
    a = max(0, loud[0] - rate // 1000)
    b = min(n, loud[-1] + 1 + rate // 1000)
    return [c[a:b] for c in chans]


def prepare(path, mono, stereo, keep_silence=False):
    with open(path, 'rb') as f:
        is_wav = f.read(12)[8:12] == b'WAVE'
    rate, channels, chans = read_wav(path) if is_wav else decode_other(path)
    if not keep_silence:
        chans = trim(chans, rate)
    if stereo and channels == 1:
        chans = [chans[0], chans[0]]
    elif mono or channels > 2:
        n = len(chans[0])
        if channels > 2 and not mono:
            # more than two channels: left and right from the first two
            chans = chans[:2]
        else:
            chans = [[sum(c[i] for c in chans) / channels for i in range(n)]]
    chans = [resample(c, rate, RATE) for c in chans]
    frames = min(len(c) for c in chans)
    if frames < 2:
        raise SystemExit(f'{path}: too short')
    return [c[:frames] for c in chans], frames


# ---- the card format (sample-manager/Source/CardFormat.cpp) --------------

def encode_info(size, channels, one_shot=True, bpm=BPM_ONE_SHOT, play_mode=PLAY_MODE_ONE_SHOT,
                tempo_match=False, splice=SPLICE_ONE_SHOT, slices=None, transients=((), (), ())):
    if slices is None:
        slices = [(0, size // 4 * 4, 0)]
    flags = (bpm | play_mode << 9 | int(one_shot) << 12 | int(tempo_match) << 13 |
             int(channels == 2) << 15 | 1 << 16)
    out = struct.pack('<IIHB', size, flags, splice, len(slices))
    out += b''.join(struct.pack('<I', s[0]) for s in slices)
    out += b''.join(struct.pack('<I', s[1]) for s in slices)
    out += bytes(s[2] & 255 for s in slices)
    out += struct.pack('<HHH', *(len(t) for t in transients))
    for lane in transients:
        out += b''.join(struct.pack('<H', v) for v in lane)
    return out


def decode_info(b):
    """The fields the firmware reads (lib/bank_metadata.c header/feed)."""
    if len(b) < 11:
        raise ValueError('truncated')
    size, flags, splice, n = struct.unpack_from('<IIHB', b, 0)
    i = {
        'size': size, 'bpm': flags & 511, 'play_mode': (flags >> 9) & 7,
        'one_shot': bool(flags >> 12 & 1), 'tempo_match': bool(flags >> 13 & 1),
        'oversampling': flags >> 14 & 1, 'channels': 2 if flags >> 15 & 1 else 1,
        'version': (flags >> 16) & 127, 'reserved': flags >> 23,
        'splice': splice & 32767, 'splice_variable': bool(splice >> 15), 'slices': [],
        'transients': [[], [], []],
    }
    end = 11 + 9 * n
    if len(b) < end or not n:
        raise ValueError('truncated slices')
    for j in range(n):
        i['slices'].append((struct.unpack_from('<I', b, 11 + 4 * j)[0],
                            struct.unpack_from('<I', b, 11 + 4 * n + 4 * j)[0],
                            struct.unpack_from('<b', b, 11 + 8 * n + j)[0]))
    if i['version'] == 1:
        counts = struct.unpack_from('<HHH', b, end)
        end += 6
        for lane in range(3):
            for _ in range(counts[lane]):
                i['transients'][lane].append(struct.unpack_from('<H', b, end)[0])
                end += 2
    if end != len(b):
        raise ValueError('unexpected bytes at the end')
    problems = []
    if not size or size > 0x7FFFFFFF or i['version'] > 1 or i['splice'] < 2 or i['play_mode'] > 4:
        problems.append('header out of range')
    if i['reserved']:
        problems.append('reserved flag bits set')
    for s0, s1, _ in i['slices']:
        if s0 > size or s1 > size or s1 <= s0:
            problems.append(f'slice {s0}-{s1} outside the sample')
            break
    i['problems'] = problems
    return i


def write_wav(path, chans, frames):
    channels = len(chans)
    peak = max(max(abs(v) for v in c) for c in chans)
    gain = PEAK / peak if peak > 1e-12 else 1.0
    pad = RATE // 2
    total = frames + 2 * pad
    pcm = bytearray()
    for p in range(total):
        src = (p - pad) % frames           # circular padding, as the app does
        for c in chans:
            v = max(-1.0, min(1.0, c[src] * gain))
            pcm += struct.pack('<h', int(round(v * 32767)))
    hdr = struct.pack('<4sI4s4sIHHIIHH4sI', b'RIFF', len(pcm) + 36, b'WAVE', b'fmt ', 16, 1,
                      channels, RATE, RATE * channels * 2, channels * 2, 16, b'data', len(pcm))
    with open(path, 'wb') as f:
        f.write(hdr)
        f.write(pcm)


def wav_data_bytes(path):
    with open(path, 'rb') as f:
        head = f.read(12)
        if head[:4] != b'RIFF':
            return None, None, None
        while True:
            c = f.read(8)
            if len(c) < 8:
                return None, None, None
            cid, size = c[:4], struct.unpack('<I', c[4:])[0]
            if cid == b'fmt ':
                fmt = f.read(size)
                channels, rate = struct.unpack_from('<HI', fmt, 2)
                f.seek(size & 1, 1)
            elif cid == b'data':
                return size, channels, rate
            else:
                f.seek(size + (size & 1), 1)


# ---- the card ------------------------------------------------------------

def card_root(card, set_number):
    sets = os.path.join(card, 'sets')
    if set_number:
        root = os.path.join(sets, f'{set_number:03d}')
        if not os.path.isdir(root):
            raise SystemExit(f'no folder {root}')
        return root
    if os.path.isdir(os.path.join(sets, '001')):
        raise SystemExit('this card has a sets folder: say which set with --set N')
    return card


def slot_files(root, bank, slot):
    d = os.path.join(root, f'bank{bank}')
    return d, os.path.join(d, f'{slot - 1}.0.wav'), os.path.join(d, f'{slot - 1}.0.wav.info')


def used_slots(root, bank):
    d = os.path.join(root, f'bank{bank}')
    return [s for s in range(1, 17) if os.path.exists(os.path.join(d, f'{s - 1}.0.wav.info'))]


def check_pair(wav, info_path):
    with open(info_path, 'rb') as f:
        i = decode_info(f.read())
    data, channels, rate = wav_data_bytes(wav) if os.path.exists(wav) else (None, None, None)
    if data is None:
        i['problems'].append('no wav')
    elif data < i['size'] + RATE * i['channels'] * 2 or channels != i['channels'] or rate != RATE:
        i['problems'].append('wav and .info disagree (size, channels or rate)')
    return i


def drop_index(root):
    idx = os.path.join(root, 'index.bin')
    if os.path.exists(idx):
        os.remove(idx)
        print(f'deleted {idx}: the module rebuilds it at the next power-on')


def backup(card, files):
    stamp = datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
    dest = os.path.join(card, 'oneshot-backup', stamp)
    os.makedirs(dest, exist_ok=True)
    for f in files:
        if os.path.exists(f):
            rel = os.path.relpath(f, card).replace(os.sep, '_')
            shutil.copy2(f, os.path.join(dest, rel))
    return dest


def cmd_list(a):
    root = card_root(a.card, a.set)
    for bank in range(1, 17):
        slots = used_slots(root, bank)
        if not slots:
            continue
        cells = []
        for s in slots:
            _, wav, info = slot_files(root, bank, s)
            try:
                i = check_pair(wav, info)
                mark = '*' if i['one_shot'] else ''
                bad = '!' if i['problems'] else ''
                cells.append(f'{s}{mark}{bad}')
            except (ValueError, struct.error, OSError):
                cells.append(f'{s}!')
        free = 16 - len(slots)
        print(f'bank {bank:2}: ' + ' '.join(cells) + (f'   ({free} free)' if free else '   (full)'))
    print('* = one-shot, ! = problem (run check)')


def cmd_check(a):
    root = card_root(a.card, a.set)
    bad = 0
    for bank in range(1, 17):
        for s in used_slots(root, bank):
            _, wav, info = slot_files(root, bank, s)
            try:
                i = check_pair(wav, info)
                probs = i['problems']
            except (ValueError, struct.error, OSError) as e:
                probs = [str(e)]
            if probs:
                bad += 1
                print(f'bank {bank} slot {s}: ' + '; '.join(probs))
    print('all samples look right' if not bad else f'{bad} with problems')
    return 1 if bad else 0


def cmd_add(a):
    root = card_root(a.card, a.set)
    if not 1 <= a.bank <= 16:
        raise SystemExit('--bank is 1 to 16')
    used = used_slots(root, a.bank)
    slot = a.slot
    if slot is None:
        free = [s for s in range(1, 17) if s not in used]
        if not free:
            raise SystemExit(f'bank {a.bank} is full: give --slot N --replace to replace one '
                             f'(the old files are backed up), or use another bank')
        slot = free[0]
    if not 1 <= slot <= 16:
        raise SystemExit('--slot is 1 to 16')
    d, wav, info = slot_files(root, a.bank, slot)
    if slot in used and not a.replace:
        raise SystemExit(f'bank {a.bank} slot {slot} has a sample: add --replace to replace it '
                         f'(the old files are backed up)')
    chans, frames = prepare(a.source, a.mono, a.stereo, a.keep_silence)
    seconds = frames / RATE
    if seconds > 10:
        print(f'note: {seconds:.1f} s is long for a one-shot')
    if slot in used:
        print(f'old files backed up to {backup(a.card, [wav, info])}')
    os.makedirs(d, exist_ok=True)
    size = frames * len(chans) * 2
    write_wav(wav, chans, frames)
    with open(info, 'wb') as f:
        f.write(encode_info(size, len(chans)))
    i = check_pair(wav, info)
    if i['problems'] or not i['one_shot']:
        raise SystemExit('written files failed the check: ' + '; '.join(i['problems']))
    drop_index(root)
    print(f'bank {a.bank} slot {slot}: {os.path.basename(a.source)}, {seconds:.2f} s, '
          f'{"stereo" if len(chans) == 2 else "mono"}, one-shot')


def cmd_mark(a):
    root = card_root(a.card, a.set)
    _, wav, info = slot_files(root, a.bank, a.slot)
    if not os.path.exists(info):
        raise SystemExit(f'bank {a.bank} slot {a.slot}: no sample')
    with open(info, 'rb') as f:
        b = bytearray(f.read())
    decode_info(bytes(b))
    flags = struct.unpack_from('<I', b, 4)[0]
    flags = (flags & ~(1 << 12)) | (0 if a.off else 1 << 12)
    if not a.off and not a.keep_tempo:
        flags &= ~(1 << 13)  # tempo match off: the hit plays at its own speed
    print(f'old .info backed up to {backup(a.card, [info])}')
    struct.pack_into('<I', b, 4, flags)
    with open(info, 'wb') as f:
        f.write(b)
    drop_index(root)
    i = check_pair(wav, info)
    print(f'bank {a.bank} slot {a.slot}: one-shot {"on" if i["one_shot"] else "off"}, '
          f'tempo match {"on" if i["tempo_match"] else "off"}')


def main(argv=None):
    p = argparse.ArgumentParser(description='Ectocore fork: one-shots on the SD card')
    sub = p.add_subparsers(dest='cmd', required=True)
    def common(q):
        q.add_argument('card', help=r'the SD card, for example S:\ ')
        q.add_argument('--set', type=int, help='sample set number, with a sets folder')
    q = sub.add_parser('list', help='banks, slots and one-shots')
    common(q)
    q = sub.add_parser('check', help='check every sample on the card')
    common(q)
    q = sub.add_parser('add', help='add a source file as a one-shot')
    common(q)
    q.add_argument('source', help='a WAV file')
    q.add_argument('--bank', type=int, required=True, help='bank 1-16')
    q.add_argument('--slot', type=int, help='slot 1-16 (default: the first free one)')
    q.add_argument('--replace', action='store_true', help='replace the sample in --slot')
    g = q.add_mutually_exclusive_group()
    g.add_argument('--mono', action='store_true', help='mix down to mono')
    g.add_argument('--stereo', action='store_true', help='make a mono source stereo')
    q.add_argument('--keep-silence', action='store_true',
                   help='keep silence at the start and end (cut by default)')
    q = sub.add_parser('mark', help='mark an existing sample one-shot')
    common(q)
    q.add_argument('--bank', type=int, required=True)
    q.add_argument('--slot', type=int, required=True)
    q.add_argument('--off', action='store_true', help='mark it as a loop again')
    q.add_argument('--keep-tempo', action='store_true', help='leave tempo match as it is')
    a = p.parse_args(argv)
    return {'list': cmd_list, 'check': cmd_check, 'add': cmd_add, 'mark': cmd_mark}[a.cmd](a) or 0


if __name__ == '__main__':
    sys.exit(main())
