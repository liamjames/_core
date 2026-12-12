# Retrigger crossfade model: how the phase-change crossfade in
# lib/audio_callback.h treats the hit at the start of each retrigger.
# Phase changes take effect at the start of a 441-frame block; the new head
# fades in and the old head fades out over the crossfade window.
import math, random
fs=44100; B=441
def snare(n,seed=3):
    r=random.Random(seed)
    return [0.45*((r.random()*2-1)*math.exp(-i/fs*18)+0.6*math.sin(2*math.pi*190*i/fs)*math.exp(-i/fs*30)) for i in range(n)]
def kick(n):
    return [0.6*math.sin(2*math.pi*(50*i/fs+120/35*(1-math.exp(-i/fs*35))))*math.exp(-i/fs*9) for i in range(n)]
def curves(nin,nout):
    fin=[math.sin(math.pi/2*min(1,i/(nin-1))) if nin>1 else 1 for i in range(B)]
    fout=[math.cos(math.pi/2*min(1,i/(nout-1))) if nout>1 else 0 for i in range(B)]
    return fin,fout
def render(src,blocks_per_retrig,nret,nin,nout):
    fin,fout=curves(nin,nout); out=[]; old=None
    for r in range(nret):
        new=0
        for b in range(blocks_per_retrig):
            for i in range(B):
                v=src[new]
                if b==0 and old is not None: v=v*fin[i]+src[old]*fout[i]; old+=1
                out.append(v); new+=1
        old=new
    return out
def attack(out,per,nret,dry,win):
    # peak in the first `win` frames of each retrigger against the dry hit
    dp=max(abs(v) for v in dry[:win]); worst=0; s=0
    for r in range(1,nret):
        p=max(abs(v) for v in out[r*per:r*per+win]); d=20*math.log10(p/dp); s+=d; worst=min(worst,d)
    return s/(nret-1), worst
def tail(out,per,nret,dry):
    # energy 3-10 ms after each retrigger against dry (old-tail smear, +dB = more)
    a,b=int(.003*fs),int(.010*fs); de=sum(v*v for v in dry[a:b]); s=0
    for r in range(1,nret): s+=10*math.log10(sum(v*v for v in out[r*per+a:r*per+b])/de)
    return s/(nret-1)
def click(nin,nout):
    # old head mid-kick (tonal, loud), new head starts on silence:
    # the largest step in the output against the kick's own largest step
    k=kick(B*8); fin,fout=curves(nin,nout)
    seg=[k[B*2+i]*fout[i] for i in range(B)]
    full=k[B*2-50:B*2]+seg
    ds=max(abs(full[i+1]-full[i]) for i in range(len(full)-1))
    dk=max(abs(k[B*2+i+1]-k[B*2+i]) for i in range(B))
    return 20*math.log10(ds/dk)
for name,src in (("snare",snare(B*40)),("kick",kick(B*40))):
    print(f"== {name} slice retriggered")
    print(f"{'fade in/out':>12} | {'rate':>6} | attack 1ms avg/worst | attack 3ms avg/worst | tail 3-10ms")
    for nin,nout in ((441,441),(128,128),(48,128),(48,96),(32,96)):
        for bl,rate in ((5,"1/32"),(2,"1/64"),(1,"burst")):
            per=bl*B; n=6; o=render(src,bl,n,nin,nout)
            a1=attack(o,per,n,src,44); a3=attack(o,per,n,src,132); t=tail(o,per,n,src)
            print(f"{nin:>5}/{nout:<6} | {rate:>6} | {a1[0]:+6.1f} {a1[1]:+6.1f}       | {a3[0]:+6.1f} {a3[1]:+6.1f}       | {t:+5.1f} dB")
print("== click: old head cut mid-kick (largest step vs the kick's own)")
for nin,nout in ((441,441),(128,128),(48,128),(48,96),(32,96),(1,1)):
    print(f"{nin:>5}/{nout:<4}: {click(nin,nout):+5.1f} dB")
print("== repeat exit: the next slice's hit fades back in under the loop (linear)")
def exit_attack(n,src,loop,win):
    o=[src[i]*min(1,i/(n-1))+loop[i]*max(0,1-i/(n-1)) for i in range(B)]
    dp=max(abs(v) for v in src[:win]); return 20*math.log10(max(abs(v) for v in o[:win])/dp)
for name,src in (("snare",snare(B)),("kick",kick(B))):
    loop=[0.3*v for v in kick(B*3)[B*2:]]   # the repeat's tail, quieter
    for n in (441,64,32):
        print(f"{name:>6} fade {n:>3}: attack 1 ms {exit_attack(n,src,loop,44):+5.1f} dB, 3 ms {exit_attack(n,src,loop,132):+5.1f} dB")
