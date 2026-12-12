import random
L=32
def reroll(rng):
    r=rng.randint(1,65535); reg=[]
    for b in range(16):
        reg.append(r)
        for _ in range(rng.randint(0,2)): r^=1<<rng.randint(0,15)
    thr=[];far=[];near=[]
    for i in range(256):
        lo=12 if i%4==0 else 4 if i%2==0 else 1
        t=rng.randint(lo,L); thr.append(t); far.append(t+rng.randint(2,20)); near.append(rng.randint(0,3))
    return dict(reg=reg,thr=thr,far=far,near=near)
def kind(T,lv,i):
    k=i%256
    if lv==0 or lv<T['thr'][k]: return 0
    return 2 if lv>=T['far'][k] else 1
def sl(T,lv,step,n):
    i=step%n; k=i%256; kd=kind(T,lv,i)
    if kd==2:
        r=T['reg'][k//16]; s=k%16
        if s: r=((r<<s)|(r>>(16-s)))&0xFFFF
        return ((r>>8)*n)>>8
    if kd==1:
        nk=T['near'][k]
        if nk==0: return (i-1)%n
        if nk==1: return (i^4) if (i^4)<n else (i-4)%n
        if nk==2: return (i^8) if (i^8)<n else (i-8)%n
        return (i-2)%n
    return i
def level(val): return min(32,1+(val-57)*32//(1024-57))
rng=random.Random(5); T=reroll(rng)
print("16-slice break, one reroll. Each row is the full loop (slice played at each step):")
for pct in (0,10,20,30,40,50,60,70,80,90,100):
    val=int(pct*1023/100); lv=0 if val<57 else level(val)
    loop=[sl(T,lv,i,16) for i in range(16)]
    marks="".join(".ox"[kind(T,lv,i)] for i in range(16))
    print("knob %3d%% lvl %2d  %s  %s"%(pct,lv,marks," ".join("%2d"%x for x in loop)))
# stats over many rerolls, 32-slice loops
print("\nshare of steps changed (avg of 500 rerolls, 32 slices): all / downbeats / jumps")
for pct in (10,25,50,75,100):
    val=int(pct*1023/100); lv=level(val); a=d=f=0
    for s in range(500):
        T=reroll(random.Random(s))
        ks=[kind(T,lv,i) for i in range(32)]
        a+=sum(k>0 for k in ks)/32; d+=sum(ks[i]>0 for i in range(0,32,4))/8; f+=sum(k==2 for k in ks)/32
    print("knob %3d%%: %3.0f%% / %3.0f%% / %3.0f%%"%(pct,a/5,d/5,f/5))
for n in (1,3,7,8,16,24,32,64,255):
    for s in range(50):
        T=reroll(random.Random(s))
        for lv in range(33):
            for st in range(-3,n+3):
                v=sl(T,lv,st,n); assert 0<=v<n,(n,lv,st,v)
print("\nrange check passed for n in 1..255")
