# Beat repeat inside the playback engine (lib/beatrepeat.h run from
# process_source_fx in lib/audio_callback.h). Every slice jump renders two
# heads in one block (old phase fading out, new phase fading in), and the
# beat repeat runs on each head's source block. Model of 0.8.1 ("old")
# against the 0.8.2 fix ("new": beat repeat on the new head only, and no
# crossfade while it is looping). Mono, source rate = output rate.
import math, random, brk

B = 441
RING = 22050
FADE = 32
SIX = brk.SIX


def source():
    return [v[0] >> 16 for v in brk.make(seed=3, bars=4)]


class BeatRepeat:
    def __init__(s):
        s.ring = [0] * RING; s.wi = 0
        s.start = s.end = -1; s.ri = 0
        s.cin = s.cout = FADE
        s.zc = [-1] * 1000; s.zi = 0; s.last = 0

    def process(s, vals):
        out = []
        for v in vals:
            if s.start > -1 and s.end > -1:
                w = s.ring[s.ri]
                if s.cin < FADE:
                    g = 1 - s.cin / (FADE - 1); v = int(g * v + (1 - g) * w); s.cin += 1
                elif s.cout < FADE:
                    g = 1 - s.cout / (FADE - 1); v = int((1 - g) * v + g * w); s.cout += 1
                    if s.cout == FADE: s.start = s.end = -1; s.cin = s.cout = FADE
                else:
                    v = w
                s.ri += 1
                if s.ri == s.end: s.ri = s.start
                elif s.ri >= RING: s.ri = 0
            else:
                if s.last < 0 and v >= 0:
                    s.zc[s.zi] = s.wi; s.zi = (s.zi + 1) % 1000
                s.ring[s.wi] = v; s.wi = (s.wi + 1) % RING; s.last = v
            out.append(v)
        return out

    def repeat(s, n):
        if n == 0:
            if s.start > -1: s.cin = FADE; s.cout = 0
            return
        s.cin = 0; s.cout = FADE
        s.end = s.zc[(s.zi - 1) % 1000]
        for j in range(1000):
            i = (s.zi - j - 1) % 1000
            if s.zc[i] > -1:
                s.start = s.zc[i]
                d = (s.end - s.start) % RING
                if d > n: break
        s.ri = s.start

    def engaged(s):
        return s.start > -1 and s.end > -1


def fin(i): return math.sin(math.pi / 2 * min(1, i / 31))
def fout(i): return math.cos(math.pi / 2 * min(1, i / 63)) if i < 64 else 0.0


def run(fixed, rep_len, rep_step, rep_slices):
    src = source(); n = len(src); br = BeatRepeat()
    out = []; pos = 0; steps_done = 0; t = 0
    on_block = off_block = None
    while t + B <= n - B - 2:
        # the step published during the last block is applied now
        step = t // SIX
        jumped = step > steps_done
        if jumped:
            steps_done = step
            if step == rep_step: on_block = t
            if step == rep_step + rep_slices: off_block = t
        if on_block == t: br.repeat(rep_len)
        if off_block == t: br.repeat(0)
        heads = []
        engaged = br.engaged() and br.cin >= FADE and br.cout >= FADE
        if jumped and not (fixed and engaged):
            heads.append(("old", pos))
        newpos = step * SIX if jumped else pos
        heads.append(("new", newpos))
        mix = [0.0] * B
        for name, p in heads:
            vals = src[p:p + B + 1]          # with the interpolation peek
            if not fixed:
                vals = br.process(vals)
            elif name == "new":
                # 0.8.2: only the frames this block advances, not the peek
                vals = br.process(vals[:B]) + vals[B:]
            for i in range(B):
                v = vals[i]
                if jumped and not (fixed and engaged):
                    v = v * (fin(i) if name == "new" else fout(i))
                mix[i] += v
        out += mix; pos = newpos + B; t += B
    return src, out, on_block, off_block


def onsets(x, a, b, thr=3000):
    # sample positions where a hit starts (1 ms windows, +12 dB jump)
    W = 44; o = []; prev = 1.0
    for k in range(a, b - W, W):
        e = sum(v * v for v in x[k:k + W]) / W + 1.0
        if e > thr * thr and 10 * math.log10(e / prev) > 12:
            if not o or k - o[-1] > 2 * W: o.append(k)
        prev = e
    return o


def loop_of(br):
    out = []; k = br.start
    while k != br.end:
        out.append(br.ring[k]); k = (k + 1) % RING
    return out


def db(err, ref): return 10 * math.log10(err / ref + 1e-12)


if __name__ == "__main__":
    print("beat repeat during slice jumps, 170 BPM, 1/16 = %d frames, 4 slices" % SIX)
    print("            captured loop vs heard audio | playback vs a continuous loop")
    for name, num, den in (("1/16", 1, 2), ("1/32", 1, 4), ("1/64", 1, 8)):
        L = int(30 * 44100 / 170 * num / den)
        for fixed in (False, True):
            # run once up to the trigger to grab the captured loop
            src, out, a, b = run(fixed, L, rep_step=9, rep_slices=4)
            _, out2, a2, _ = run(fixed, L, rep_step=9, rep_slices=10**6)
            # find the loop length from the output's periodicity
            seg = out2[a2 + FADE:a2 + FADE + 3 * L + 2000]
            best = None
            for P in range(L - 600, L + 601):
                e = sum((seg[i] - seg[i + P]) ** 2 for i in range(0, 2 * L, 7))
                if best is None or e < best[0]: best = (e, P)
            P = best[1]
            loop = out2[a2 + FADE:a2 + FADE + P]
            # heard audio before the trigger that the loop should match
            heard = out2[a2 - 2 * P - 2000:a2]
            bm = None
            for off in range(0, len(heard) - P, 3):
                e = sum((heard[off + i] - loop[i]) ** 2 for i in range(0, P, 5))
                if bm is None or e < bm: bm = e
            ref = sum(v * v for v in loop[::5])
            # playback: does the output keep repeating that loop?
            span = out[a + FADE:b - 600]
            perr = sum((span[i] - loop[i % P]) ** 2 for i in range(len(span)))
            pref = sum(v * v for v in span)
            print("%s %-4s : %6.1f dB                     | %6.1f dB" % (
                "new" if fixed else "old", name, db(bm, ref), db(perr, pref)))
