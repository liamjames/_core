# Model of lib/amen_turing.h as of fork 0.8.0: kick insertion, shuffle
# moves, and the attenuverter's mutation rate. Run: python amen3.py
import random
import os
L=32; KS=int(os.environ.get('KS',20)); SF=16; SR=int(os.environ.get('SR',40))
KICK_FROM=14
# local edits: 0,1 swap within the beat (i^2), 2 one back, 3 one forward,
# 4 one beat away, 5 half a bar away, 6 two back
NEAR_KINDS=7
def reroll(rng):
    r=rng.randint(1,65535); reg=[]
    for b in range(16):
        reg.append(r)
        for _ in range(rng.randint(0,2)): r^=1<<rng.randint(0,15)
    T=dict(reg=reg,thr=[],far=[],near=[],sn=[],salt=[0]*256,kd=[],kr=[],ki=[])
    for i in range(256):
        lo=12 if i%4==0 else 4 if i%2==0 else 1
        t=rng.randint(lo,L); T['thr'].append(t); T['far'].append(t+rng.randint(2,20))
        T['near'].append(rng.randint(0,NEAR_KINDS-1)); T['sn'].append(rng.randint(SF+1,SF+SR))
        T['kd'].append(rng.randint(KICK_FROM,26)); T['kr'].append(rng.randint(KICK_FROM+4,26)); T['ki'].append(rng.randint(2,4))
    return T
def typ(types,i,n): return 0 if types is None or not 0<=i<n else (types[i] if 0<types[i]<=3 else 0)
def kind(T,lv,i,ty):
    k=i%256
    if lv==0: return 0
    if ty&1: lv-=KS
    if lv<=0 or lv<T['thr'][k]: return 0
    return 2 if lv>=T['far'][k] else 1
def kick(T,lv,i,n,types):
    if types is None or n<4 or lv<KICK_FROM or typ(types,i,n)!=0: return -1
    add = (typ(types,(i-1)%n,n)&1) and lv>=T['kd'][i%256]
    if not add:
        for d in (1,2,3):
            s=(i+d)%n; ts=typ(types,s,n)
            if ts&2:
                add = lv>=T['kr'][s%256]+(d-1)*T['ki'][s%256]; break
            if ts: break
    if not add: return -1
    for d in range(1,n):
        j=(i-d)%n
        if typ(types,j,n)==1: return j
    return -1
def target(T,i,k,kd,n):
    if kd==2:
        r=T['reg'][k//16]; s=k%16
        if s: r=((r<<s)|(r>>(16-s)))&0xFFFF
        return ((((r>>8)^T['salt'][k])&255)*n)>>8
    nk=T['near'][k]
    if nk<=1: return (i^2) if (i^2)<n else (i-2)%n
    if nk==2: return (i-1)%n
    if nk==3: return (i+1)%n
    if nk==4: return (i^4) if (i^4)<n else (i-4)%n
    if nk==5: return (i^8) if (i^8)<n else (i-8)%n
    return (i-2)%n
def sl(T,lv,step,n,types):
    i=step%n; k=i%256
    kk=kick(T,lv,i,n,types)
    if kk>=0: return kk
    ty=typ(types,i,n); kd=kind(T,lv,i,ty)
    if kd==0: return i
    s=target(T,i,k,kd,n)
    if not (ty&1) and types is not None and lv>=T['sn'][k]:
        # nearest other snare at or after the target
        for d in range(n):
            j=(s+d)%n
            if j!=i and typ(types,j,n)&2: return j
    # a changed step never plays its own slice (nesting)
    if s==i and n>1: s=(i-1)%n
    return s
def mutate(T,lv,n,types,rng):
    for _ in range(8):
        k=rng.randint(0,min(n,256)-1); ty=typ(types,k,n); kd=kind(T,lv,k,ty)
        if kd==0 or kick(T,lv,k,n,types)>=0: continue
        if kd==2: T['salt'][k]=rng.randint(1,255)
        else: T['near'][k]=(T['near'][k]+rng.randint(1,NEAR_KINDS-1))%NEAR_KINDS
        return True
    return False
def level(val): return 0 if val<57 else min(32,1+(val-57)*32//(1024-57))

if __name__=="__main__":
    bar="1010" "2000" "0011" "2000"   # K . K . | S . . . | . . K K | S . . .
    types=[int(c) for c in bar*2]; n=32
    kicks=[i for i in range(n) if types[i]&1]; snares=[i for i in range(n) if types[i]&2]
    print("32 slices: %d kicks, %d snares"%(len(kicks),len(snares)))
    print("knob  clock  | kicks played | kick steps kept | shuffled (near) | jumps (far) | snares played")
    for pct,clk in ((10,"7:30"),(25,"9:30"),(40,"11:00"),(50,"12:00"),(60,"1:00"),(70,"2:00"),(85,"3:30"),(100,"5:00")):
        lv=level(int(pct*1023/100)); kp=kk=ne=fa=sp=0; R=400
        for s in range(R):
            T=reroll(random.Random(s)); loop=[sl(T,lv,i,n,types) for i in range(n)]
            kp+=sum(typ(types,x,n)&1>0 for x in loop); kk+=sum(loop[i]==i for i in kicks)/len(kicks)
            ne+=sum(kind(T,lv,i,typ(types,i,n))==1 and kick(T,lv,i,n,types)<0 for i in range(n))
            fa+=sum(kind(T,lv,i,typ(types,i,n))==2 and kick(T,lv,i,n,types)<0 for i in range(n))
            sp+=sum(typ(types,x,n)&2>0 for x in loop)
        print("%3d%%  %5s  | %5.1f (orig %d) | %5.0f%%          | %5.1f           | %5.1f       | %5.1f (orig %d)"%(
            pct,clk,kp/R,len(kicks),100*kk/R,ne/R,fa/R,sp/R,len(snares)))
    # nested: a step changed at one level stays changed further right
    bad=0
    for s in range(200):
        T=reroll(random.Random(s))
        prev=[False]*n
        for lv in range(1,33):
            cur=[sl(T,lv,i,n,types)!=i for i in range(n)]
            bad+=sum(p and not c for p,c in zip(prev,cur)); prev=cur
    print("nesting violations:",bad)
    # backbeat: snare steps never become kicks
    viol=0
    for s in range(200):
        T=reroll(random.Random(s))
        for lv in range(33):
            for i in snares:
                if kick(T,lv,i,n,types)>=0: viol+=1
    print("snare steps turned into kicks:",viol)
    # exact repeats without mutation; drift with mutation
    T=reroll(random.Random(7)); lv=level(700)
    a=[sl(T,lv,i,n,types) for i in range(n)]; b=[sl(T,lv,i,n,types) for i in range(n)]
    print("repeats exactly at rate 0:",a==b)
    for rate in (25,100,200):
        rng=random.Random(1); T=reroll(random.Random(7)); diffs=[]; last=[sl(T,lv,i,n,types) for i in range(n)]
        for p in range(64):
            m=rate
            while m>0:
                c=min(100,m); m-=c
                if rng.randint(0,99)<c: mutate(T,lv,n,types,rng)
            cur=[sl(T,lv,i,n,types) for i in range(n)]
            diffs.append(sum(x!=y for x,y in zip(cur,last))); last=cur
        print("mutation %3d%%/pass: steps changed per pass %.2f, passes unchanged %d/64"%(rate,sum(diffs)/64,diffs.count(0)))
    # untagged samples: no kicks inserted, range
    for n2 in (1,3,7,16,24,64,255,300):
        tt=[random.Random(n2).randint(0,3) for _ in range(n2)]
        for s in range(10):
            T=reroll(random.Random(s))
            for lv in range(33):
                for st in range(-3,n2+3):
                    v=sl(T,lv,st,n2,tt); assert 0<=v<n2
                    v=sl(T,lv,st,n2,None); assert 0<=v<n2
                    assert kick(T,lv,st%n2,n2,None)<0
    print("range check passed (tagged and untagged, n 1..300)")
