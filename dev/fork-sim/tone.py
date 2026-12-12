# BREAK tone effects (0.9.0): loudness of the fuzz, shaper ("loss") and
# bitcrush against their settings, and the skewed effect durations.
# Mono, source domain int16, the test break from brk.py at full scale.
import math, random, brk

def src():
    x = [v[0] >> 15 for v in brk.make(seed=3, bars=2)]   # full scale int16
    return x

def rms(x): return 10 * math.log10(sum(v * v for v in x) / len(x) + 1) - 20 * math.log10(32767)
def clamp(v): return max(-32767, min(32767, int(v)))

# lib/fuzz.py
A = 5.4; FMAX = (65535) * 10 ** (-6 / 20)
def fuzz_curve(v):
    x = abs(v) / 32768; y = A * x / (1 + A * x) * FMAX
    return int(y) if v >= 0 else -int(y)
def fuzz(x, pre, post):
    g = 16 + pre * 240 // 255; p = 2 + post * 254 // 255
    return [clamp(fuzz_curve(clamp(v * g // 16)) * p // 256) for v in x]

# lib/shapers.py
MU = 510
def comp(a): return int(math.log(1 + MU * a / 32768) / math.log(1 + MU) * 32767)
def expd(a): return int((math.pow(1 + MU, a / 32768) - 1) / MU * 32767)
def shaper(x, p0, p1):
    out = []
    post = 64 + p1 * 192 // 255
    for v in x:
        a = abs(v)
        if p0 > 128:
            t = (p0 - 128) << 6; y = comp(a) if a > t else expd(a)
        else:
            t = p0 << 6; y = expd(a) if a > t else comp(a)
        out.append(clamp((y if v >= 0 else -y) * post // 256))
    return out

def crush(x, hold, bits):
    out = []
    for i, v in enumerate(x):
        out.append(((v >> bits) << bits) if i % hold == 0 else out[-1])
    return out

def mix(d, w, m): return [a + (b - a) * m // 256 for a, b in zip(d, w)]

def skew(lo, hi, u): return lo + ((hi - lo + 1) * u * u >> 16)

if __name__ == "__main__":
    x = src(); dry = rms(x)
    print("test break %.1f dBFS RMS" % dry)
    print("\nfuzz: drive (pre) -> RMS change at post 255, post for unity")
    for pre in (0, 32, 64, 96, 128, 192, 255):
        w = fuzz(x, pre, 255); d = rms(w) - dry
        post = max(0, min(255, int((256 * 10 ** (-d / 20) - 2) * 255 / 254)))
        print("  pre %3d  %+5.1f dB   post %3d -> %+5.1f dB" % (pre, d, post, rms(fuzz(x, pre, post)) - dry))
    print("\nshaper: p0 (mode/threshold) -> RMS change at post 255")
    for p0 in (0, 32, 64, 100, 128, 140, 170, 200, 255):
        w = shaper(x, p0, 255); d = rms(w) - dry
        print("  p0 %3d  %+5.1f dB" % (p0, d))
    print("\nbitcrush: error (wet - dry) relative to the signal")
    for hold, bits in ((1, 4), (1, 6), (2, 6), (1, 8), (3, 8), (4, 10), (6, 11), (8, 12)):
        w = crush(x, hold, bits)
        e = 10 * math.log10(sum((a - b) ** 2 for a, b in zip(w, x)) / sum(a * a for a in x) + 1e-12)
        print("  hold %d  bits %2d (%2d-bit)  error %+6.1f dB   RMS %+5.1f dB" % (hold, bits, 16 - bits, e, rms(w) - dry))
    print("\nduration skew (min + range * u^2): share of each length, 2..8 slices")
    r = random.Random(1); n = 100000; c = {}
    for _ in range(n):
        d = skew(2, 8, r.randrange(256)); c[d] = c.get(d, 0) + 1
    print("  " + "  ".join("%d:%4.1f%%" % (k, 100 * c[k] / n) for k in sorted(c)))
    print("  mean %.2f (uniform %.2f)" % (sum(k * v for k, v in c.items()) / n, 5.0))


# Unity-loudness gains (q8) for the wet signal, as lib/break_tone.h uses them:
# the fuzz by drive and the shaper by its p0 setting, every 32 / 16 steps.
def gains():
    x = src(); dry = rms(x)
    g = lambda d: max(16, min(255, int(round(256 * 10 ** (-d / 20)))))
    fz = [g(rms(fuzz(x, min(255, p), 255)) - dry) for p in range(0, 257, 32)]
    sh = [g(rms(shaper(x, min(255, p), 255)) - dry) for p in range(0, 257, 16)]
    return fz, sh


if __name__ == "__main__":
    fz, sh = gains()
    print("\nC tables (lib/break_tone.h)")
    print("  fuzz  ", fz)
    print("  shaper", sh)


# Variation odds (break_mod_pick in lib/break_knob.h) by knob intensity.
def lerp(a, b, i): return a + (b - a) * i // 256


if __name__ == "__main__":
    print("\nvariation odds, all five allowed: hold / up / down / alt / steps")
    for name, i in (("10 o'clock", 0), ("2 o'clock ", 146), ("fully right", 256)):
        w = [lerp(96, 32, i), 48, 48, lerp(24, 72, i), lerp(16, 64, i)]
        t = sum(w)
        print("  %s  " % name + "  ".join("%3.0f%%" % (100 * v / t) for v in w))
