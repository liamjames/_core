# synthetic 170 bpm break, 2 bars of 16ths, over -55 dB hiss; helpers
import math, random
fs=44100; SIX=int(fs*60/170/4)
def make(seed=1, bars=2, hiss=0.0018):
    rng=random.Random(seed)
    pat="K.K.S..sK.KKS.s."   # K kick, S snare, s ghost snare
    n=SIX*16*bars; x=[0.0]*n
    for st in range(16*bars):
        c=pat[st%16]; o=st*SIX
        for i in range(min(SIX*3, n-o)):
            t=i/fs; v=0.0
            if c=='K' and i<SIX*3: v+=0.6*math.sin(2*math.pi*(50*t+120/35*(1-math.exp(-t*35))))*math.exp(-t*9)
            if c in 'Ss':
                a=0.45 if c=='S' else 0.12
                v+=a*((rng.random()*2-1)*math.exp(-t*18)+0.6*math.sin(2*math.pi*190*t)*math.exp(-t*30))
            if i<SIX: v+=(0.12 if st%2==0 else 0.06)*((rng.random()*2-1))*math.exp(-t*70)*(1 if i%2 else -1)
            x[o+i]+=v
    for i in range(n): x[i]+=(rng.random()*2-1)*hiss
    out=[]
    for v in x:
        s16=max(-32767,min(32767,int(round(v*32767)))); out.append(((s16<<16)>>1,(s16<<16)>>1))
    return out
def env(o,W=220):
    r=[]
    for a in range(0,len(o)-W,W):
        p=sum(v[0]*v[0] for v in o[a:a+W])/W
        r.append(10*math.log10(p+1)-20*math.log10(2**30))
    return r
def rms(o,a,b): return 10*math.log10(sum(v[0]**2 for v in o[a:b])/(b-a)+1)-20*math.log10(2**30)
def gate(i,o,start):
    # 5 ms windows: where the input falls, how much faster does the output fall (worst, and mean of the worst 5 %)
    ei=env(i); eo=env(o); s=start//220; ex=[]
    for k in range(s,len(ei)-2):
        di=ei[k+2]-ei[k]; do=eo[k+2]-eo[k]
        if di<-0.5 and ei[k]>-58: ex.append(di-do)
    ex.sort(reverse=True); top=ex[:max(1,len(ex)//20)]
    return ex[0], sum(top)/len(top)
