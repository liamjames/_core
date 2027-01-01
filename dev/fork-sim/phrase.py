# Fills by phrase (0.30.0): BREAK's dice over the 4-bar phrase, with the real
# tables of lib/break_knob.h (chance, length, rest period), the clean
# downbeats and the group rule of lib/break_bar.h. 1/8 slices.
#   fill     the last group of bar 4: chances x 3 at 10 o'clock to x 2 fully
#            right
#   opening  bar 1: an effect that would start is dropped half the time
# Prints the share of slices under an edit that hides or moves hits, per bar
# of the phrase, and the starts of all effects per bar.
# Plain Python 3: python phrase.py
import random, sys
REFR = [(4,16)]*4+[(16,32),(8,16),(4,16),(4,8),(8,32),(2,6),(8,32),(8,32),(1,8),(4,8),(8,16),(32,64)]
DUR = [(2,4),(2,4),(2,4),(4,8),(3,4),(1,2),(2,6),(1,4),(1,2),(4,8),(8,32),(8,32),(1,8),(4,8),(4,12),(8,16)]
SCALE = [50,50,50,50,50,40,50,40,40,50,40,30,90,50,30,10]
HIDES = {4,5,7,8,9,12,13,14,15}

def sim(knob, groups, rule, phrases=2000, seed=1):
    marks = set()
    rng = random.Random(seed); ri = rng.randint
    inten = max(0, min(256, (knob-307)*256//717))
    lerp = lambda a, b: a+(b-a)*inten//256
    skew = lambda a, b: a+((b-a+1)*(u:=ri(0,255))*u >> 16)
    rep = lambda: 2 if ri(0,255) < 51 else 1
    bar = sum(groups); starts = [sum(groups[:g]) for g in range(1, len(groups))]
    last = starts[-1] if starts else 0
    grouped = 3 in groups and len(groups) > 1
    pt = knob*knob//1024*knob//1024
    act, ref = [0]*16, [0]*16
    n = bar*4; under = [0]*n; begun = [0]*n
    def clip(ln, first, s, hides):
        for d in range(1, ln):
            q = (s+first+d) % bar
            if q == 0: return ln if ri(0,7) == 0 else d
            if hides and grouped and q in starts and ri(0,1) == 0: return d
        return ln
    for s in range(phrases*n):
        for e in range(16):
            first = 1 if e in (5,8,9) else 0
            p = (s+first) % n
            infill = p >= 3*bar+last
            if act[e]:
                act[e] -= 1
                if not act[e]: ref[e] = ri(*REFR[e])
                continue
            if ref[e]:
                ref[e] -= 1
                continue
            c = pt*SCALE[e]//1024
            q = p % bar
            h = e in HIDES
            if q == 0: c //= 8
            elif h and grouped and q in starts: c //= 3
            if e == 11: c = c*lerp(64,384)//256
            if rule and infill: c = c*lerp(768,512)//256
            if ri(0,200) >= c: continue
            if rule and p < bar and ri(0,1): continue
            if e in (4,5,8): ln = clip(rep(), first, s, True)
            elif e == 9: ln = clip(16, 1, s, True); ln = min(ln, skew(1, lerp(2,4)))
            elif e == 7: ln = clip(rep(), 0, s, h)
            elif e in (13,14): ln = clip(rep()+(ri(0,255) < lerp(256,-192)), 0, s, h)
            else: ln = clip(skew(*DUR[e]), 0, s, h)
            act[e] = ln+first; ref[e] = 0
            begun[p] += 1
            if h: marks.update(range(s+first, s+first+ln))
        if s in marks: under[s % n] += 1; marks.discard(s)
    return [100*u/phrases for u in under], [b/phrases for b in begun]
if __name__ == "__main__":
    print("slices under an edit that hides or moves hits (effects started)")
    for name, groups in (("4/4", [2,2,2,2]), ("7/8 as 2+2+3", [2,2,3])):
        bar, lg = sum(groups), groups[-1]
        for kn, knob in (("10 o'clock", 307), ("12 o'clock", 512), ("2 o'clock", 717), ("fully right", 1024)):
            for rule in (False, True):
                u, b = sim(knob, groups, rule)
                print(f"  {name:13}{kn:12}{'0.30.0' if rule else '0.29.1'}  bars 1-4",
                      *(f"{sum(u[i*bar:(i+1)*bar])/bar:3.0f}% ({sum(b[i*bar:(i+1)*bar]):.1f})" for i in range(4)),
                      f"  last group of bar 4 {sum(u[-lg:])/lg:3.0f}% ({sum(b[-lg:]):.1f})")
