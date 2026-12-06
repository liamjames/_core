# Rhythmic BREAK edits (lib/break_rhythm.h, 0.10.0) inside the playback
# engine: the timer publishes phases, the audio callback takes the latest one
# at the start of each 441-frame block (short fades, lib/slice_fade.h).
#
# Checks, for every edit on a synthetic 170 BPM break (brk.py), with 1/8
# slices and 1/16 slices, sequential and shuffled patterns:
#   - flams: a hit that plays for less than 20 ms before a jump replaces it
#     with another hit (a smeared or chopped hit), against plain playback;
#   - cut attacks: a jump landing inside a hit's first 5 ms;
#   - rejoin: after the edit, the output is the plain pattern again.
# "lead" publishes each jump a little over a block early, starting that much
# before the target (pre-roll), so the target hit lands on time and the jump
# itself falls in the quiet before a hit, not on the hit after it.
import math, random, brk

FS = 44100
BPM = 170
B = 441
TICK = FS * 60 / (BPM * 192)          # frames per timer tick
FADE_IN, FADE_OUT = 32, 64

SWING, DOUBLE, SKIP, GHOST, HALF, FAST, REGROUP = range(7)
NAMES = ["swing", "double", "skip", "ghost", "half", "fast", "regroup"]


# ---- the program: segments in 16ths, as lib/break_rhythm.h builds them ----
# (t16, pos16, rate, vol, slice) - from time t16 (16ths from the window
# start) play the pattern from pos16 (16ths) at rate, or slice `slice` from
# its start if slice >= 0.
def program(kind, n16, v):
    seg = []
    if kind == SWING:
        for j in range(1, n16, 2):
            d = v["swing"][j // 2]
            if d > 0: seg.append((j, j - d, 1, 100, -1))
    elif kind == DOUBLE:
        for j in range(0, n16 - 1, 2):
            if not v["on"][j // 2]: continue
            seg.append((j + 1, j, 1, 100, -1))
            if v["dense"]: seg.append((j + 1.5, j, 1, 100, -1))
    elif kind == SKIP:
        seg.append((1, 1 + v["dir"], 1, 100, -1))
    elif kind == GHOST:
        seg.append((v["at"], 0, 1, v["vol"], v["snare"]))
        if v["dense"]: seg.append((v["at"] + 0.5, 0, 1, v["vol"], v["snare"]))
    elif kind == HALF:
        for t in range(2, n16, 2):
            seg.append((t, t // 2, 1, 100, -1))
    elif kind == FAST:
        h = v["h"]; times = 4 if v.get("four") else 2
        for k in range(int(n16 // h)):
            for q in range(times):
                seg.append((k * h + q * h / times, k * h, 2, 100, -1))
    elif kind == REGROUP:
        for t in range(3, min(n16, 13), 3):
            seg.append((t, 0, 1, 100, -1))
    return seg


# expand into publications: each segment's start, and each time its pattern
# position crosses into the next pattern slice (the pattern need not be in
# file order). Times and positions here in slices.
def events(seg, n16, h):
    seg = sorted(seg)
    ev = []
    for i, (t, p, r, vol, sl) in enumerate(seg):
        t1 = seg[i + 1][0] if i + 1 < len(seg) else n16
        ev.append((t / h, p / h, r, vol, sl))
        if sl >= 0: continue
        # pattern slice crossings inside the segment
        k = math.floor(p / h) + 1
        while True:
            tc = t / h + (k - p / h) / r
            if tc >= t1 / h - 1e-9: break
            ev.append((tc, k, r, vol, -1))
            k += 1
    # the stretch after the last segment until the window end, and before
    # the first one, plays the pattern as normal: crossings from position 0
    first = seg[0][0] / h if seg else n16 / h
    for k in range(1, int(math.ceil(first - 1e-9))):
        ev.append((k, k, 1, 100, -1))
    ev.sort()
    return ev


def variation(kind, n16, h, rng, inten=128, snare=3):
    lerp = lambda a, b: a + (b - a) * inten / 256
    v = {"h": h}
    if kind == SWING:
        d = rng.uniform(lerp(0.15, 0.30), lerp(0.25, 0.45))
        v["swing"] = [d] * (n16 // 2 + 1)
    elif kind == DOUBLE:
        v["on"] = [True] * (n16 // 2 + 1); v["dense"] = inten > 160
    elif kind == FAST:
        v["four"] = inten > 128
    elif kind == SKIP:
        v["dir"] = 1 if rng.random() < 0.6 else -1
    elif kind == GHOST:
        v["at"] = 1 if rng.random() < 0.6 else 1.5
        v["vol"] = int(lerp(35, 60)); v["snare"] = snare; v["dense"] = False
    return v


# ---- the engine against the audio callback ----
def render(src, slice_frames, nsl, pattern, edit=None, lead=True, seed=0,
           steps=None):
    """edit: (kind, start_step, n16, var). Returns output, list of jumps."""
    rng = random.Random(seed)
    st = slice_frames / TICK            # slice in ticks
    h = slice_frames / brk.SIX          # 16ths per slice
    block_ticks = B / TICK
    lead_t = math.ceil(block_ticks * 1.25) + 1 if lead else 0
    if steps is None:
        steps = (edit[1] + int(edit[2] / h) + 4) if edit else 20
    total = int(steps * slice_frames)
    pubs = []                           # (frame time, phase, rate, vol)
    win = None
    if edit:
        kind, s0, n16, var = edit
        ev = events(program(kind, n16, var), n16, h)
        W = n16 / h
        win = (s0 * slice_frames, (s0 + W) * slice_frames)
    for s in range(steps):
        t = s * slice_frames
        if win and win[0] < t < win[1] - 1:   # held: the edit publishes
            continue
        pubs.append((t, pattern[s % len(pattern)] * slice_frames, 1, 100))
    if edit:
        for (te, pe, r, vol, sl) in ev:
            at = win[0] + te * slice_frames
            if sl >= 0:
                ph = sl * slice_frames
            else:
                k = int(math.floor(pe + 1e-9)); fr = pe - k
                ph = pattern[(s0 + k) % len(pattern)] * slice_frames + fr * slice_frames
            if te > 0 and lead:
                at -= lead_t * TICK; ph -= lead_t * TICK * r
            pubs.append((at, max(0, ph), r, vol))
        if not any(e[0] == 0 for e in ev):
            pass
    pubs.sort(key=lambda p: p[0])
    # timer ticks are on the tick grid; a publication at tick time applies at
    # the next block start
    off = rng.uniform(0, B)
    out = [0.0] * total
    pos = 0.0; rate = 1.0; vol = 1.0; pi = 0
    jumps = []
    for b0 in range(0, total - B, B):
        bt = b0 + off
        new = None
        while pi < len(pubs) and pubs[pi][0] <= bt:
            new = pubs[pi]; pi += 1
        oldpos = pos
        if new is not None:
            pos = new[1]; rate = new[2]; vol = new[3] / 100
            jumps.append((b0, oldpos, pos))
        for i in range(B):
            a = src_at(src, pos + i * rate)
            if new is not None:
                a = a * fin(i) + src_at(src, oldpos + i * rate) * fout(i)
            out[b0 + i] = a * vol
        if new is not None: pass
        pos += B * rate
    return out, jumps


def src_at(src, p):
    i = int(p)
    return src[i] if 0 <= i < len(src) else 0.0


def fin(i): return math.sin(math.pi / 2 * min(1, i / (FADE_IN - 1)))
def fout(i): return math.cos(math.pi / 2 * min(1, i / (FADE_OUT - 1))) if i < FADE_OUT else 0.0


def hits(src):
    # onset frames of the source (1 ms windows, +12 dB jump)
    W = 44; o = []; prev = 1.0
    for k in range(0, len(src) - W, W):
        e = sum(v * v for v in src[k:k + W]) / W + 1.0
        if e > 2500 ** 2 and 10 * math.log10(e / prev) > 12:
            if not o or k - o[-1] > 4 * W: o.append(k)
        prev = e
    return o


def judge(src, onsets, jumps, a=0, b=1 << 40):
    """flams: a jump that leaves a hit within 20 ms of its onset for another
    hit; cut: a jump that lands inside a hit's first 5 ms. Jumps in output
    frames a..b only."""
    flam = cut = 0
    for (b0, old, new) in jumps:
        if not a <= b0 < b: continue
        # what the old head was playing at the jump: a hit begun < 20 ms ago?
        for h in onsets:
            if 0 <= old - h < 0.020 * FS and abs(new - h) > 0.005 * FS:
                flam += 1; break
        for h in onsets:
            if 0 < new - h < 0.005 * FS:
                cut += 1; break
    return flam, cut


def rejoin_err(a, b, frm):
    e = sum((x - y) ** 2 for x, y in zip(a[frm:], b[frm:]))
    r = sum(y * y for y in b[frm:]) + 1
    return 10 * math.log10(e / r + 1e-12)


if __name__ == "__main__":
    raw = [v[0] >> 16 for v in brk.make(seed=3, bars=4)]
    SIX = brk.SIX
    rng = random.Random(7)
    for sixteenths in (2, 1):
        slice_frames = SIX * sixteenths
        nsl = len(raw) // slice_frames
        for patname in ("in order", "shuffled"):
            pattern = list(range(nsl))
            if patname == "shuffled":
                random.Random(5).shuffle(pattern)
            src = raw
            onsets = hits(src)
            print("\n1/%d slices, pattern %s (in the edits' windows, 6 runs each)"
                  % (16 // sixteenths, patname))
            print("  edit      plain: flams cut | lead: flams cut rejoin |"
                  " no lead: flams cut")
            for kind in range(7):
                res = {}
                PF = PC = 0
                for lead in (True, False):
                    F = C = 0; R = -200
                    for trial in range(6):
                        h = sixteenths
                        n16 = {SWING: 4, DOUBLE: 4, SKIP: 4, GHOST: 2,
                               HALF: 8, FAST: 2 * h,
                               REGROUP: rng.choice([4, 8, 16])}[kind]
                        v = variation(kind, n16, h, rng, inten=rng.choice([0, 128, 256]),
                                      snare=pattern[2 // h * 1 + 1] if h == 2 else pattern[4])
                        s0 = 4 + trial % 3 * 2
                        out, jumps = render(src, slice_frames, nsl, pattern,
                                            (kind, s0, n16, v), lead, seed=trial)
                        plain, _ = render(src, slice_frames, nsl, pattern, seed=trial,
                                          steps=s0 + int(n16 / h) + 4)
                        a = int(s0 * slice_frames) - 600
                        b = int((s0 + n16 / h) * slice_frames) + 600
                        f, c = judge(src, onsets, jumps, a, b)
                        F += f; C += c
                        if lead:
                            _, pj = render(src, slice_frames, nsl, pattern, seed=trial,
                                           steps=s0 + int(n16 / h) + 4)
                            f, c = judge(src, onsets, pj, a, b)
                            PF += f; PC += c
                        end = int((s0 + n16 / h + 1) * slice_frames)
                        R = max(R, rejoin_err(out, plain, end))
                    res[lead] = (F, C, R)
                print("  %-8s %12d %3d | %11d %3d %6.0f dB | %14d %3d" % (
                    NAMES[kind], PF, PC, res[True][0], res[True][1], res[True][2],
                    res[False][0], res[False][1]))
