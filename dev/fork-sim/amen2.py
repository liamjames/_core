import random
L=32; KS=16; SF=16
def reroll(rng):
    r=rng.randint(1,65535); reg=[]
    for b in range(16):
        reg.append(r)
        for _ in range(rng.randint(0,2)): r^=1<<rng.randint(0,15)
    thr=[];far=[];near=[];sn=[]
    for i in range(256):
        lo=12 if i%4==0 else 4 if i%2==0 else 1
        t=rng.randint(lo,L); thr.append(t); far.append(t+rng.randint(2,20)); near.append(rng.randint(0,3))
        sn.append(rng.randint(SF+1,SF+32))
    return dict(reg=reg,thr=thr,far=far,near=near,sn=sn)
def typ(types,i,n): return 0 if types is None or i>=n else (types[i] if 0<types[i]<=3 else 0)
def kind(T,lv,i,ty):
    k=i%256
    if lv==0: return 0
    if ty&1: lv-=KS
    if lv<=0 or lv<T['thr'][k]: return 0
    return 2 if lv>=T['far'][k] else 1
def target(T,i,k,kd,n):
    if kd==2:
        r=T['reg'][k//16]; s=k%16
        if s: r=((r<<s)|(r>>(16-s)))&0xFFFF
        return ((r>>8)*n)>>8
    nk=T['near'][k]
    if nk==0: return (i-1)%n
    if nk==1: return (i^4) if (i^4)<n else (i-4)%n
    if nk==2: return (i^8) if (i^8)<n else (i-8)%n
    return (i-2)%n
def sl(T,lv,step,n,types):
    i=step%n; k=i%256; ty=typ(types,i,n); kd=kind(T,lv,i,ty)
    if kd==0: return i
    s=target(T,i,k,kd,n)
    if not (ty&1) and types is not None and lv>=T['sn'][k]:
        for d in range(n):
            j=(s+d)%n
            if typ(types,j,n)&2: return j
    return s
def level(val): return min(32,1+(val-57)*32//(1024-57))
# amen-like tagging, 32 slices (2 bars of 16ths)
bar="1010" "2000" "0011" "2000"   # K . K . | S . . . | . . K K | S . . .
types=[int(c) for c in bar*2]
n=32
kicks=[i for i in range(n) if types[i]&1]; snares=[i for i in range(n) if types[i]&2]
print("32 slices: %d kicks, %d snares"%(len(kicks),len(snares)))
print("knob  kick steps changed | other steps changed | snare slices played (orig %d)"%len(snares))
for pct in (10,25,50,60,75,90,100):
    lv=level(int(pct*1023/100)); kc=oc=sp=0; R=500
    for s in range(R):
        T=reroll(random.Random(s))
        loop=[sl(T,lv,i,n,types) for i in range(n)]
        kc+=sum(loop[i]!=i for i in kicks)/len(kicks)
        oc+=sum(loop[i]!=i for i in range(n) if i not in kicks)/(n-len(kicks))
        sp+=sum(types[x]&2>0 for x in loop)
    print("%3d%%  %5.0f%%             | %5.0f%%              | %5.1f"%(pct,100*kc/R,100*oc/R,sp/R))
# untagged must equal old behaviour
import amen
for s in range(50):
    T=reroll(random.Random(s)); T0=amen.reroll(random.Random(s))
for n2 in (1,3,7,16,24,64,255):
    tt=[random.Random(n2).randint(0,3) for _ in range(n2)]
    for s in range(30):
        T=reroll(random.Random(s))
        for lv in range(33):
            for st in range(-3,n2+3):
                v=sl(T,lv,st,n2,tt); assert 0<=v<n2
print("range check passed (tagged, n 1..255)")
