# transient preservation under retriggers, beat repeats and compression tails
import math, random, sys, brk, ott4
fs=44100
def voice(kind,n,rng):
    out=[]
    for i in range(n):
        t=i/fs
        if kind=='K': v=0.6*math.sin(2*math.pi*(50*t+120/35*(1-math.exp(-t*35))))*math.exp(-t*9)
        elif kind=='S': v=0.45*((rng.random()*2-1)*math.exp(-t*18)+0.6*math.sin(2*math.pi*190*t)*math.exp(-t*30))
        else: v=0.15*(rng.random()*2-1)*math.exp(-t*70)*(1 if i%2 else -1)
        out.append(v)
    return out
def build(events,n,seed=1,hiss=0.0018):
    rng=random.Random(seed); x=[0.0]*n; on=[]
    for pos,kind,amp,length in events:
        v=voice(kind,length,random.Random(pos))
        for i,s in enumerate(v):
            if pos+i<n: x[pos+i]=s*amp   # replace (a retrigger cuts the previous sound)
        on.append(pos)
    for i in range(n): x[i]+=(rng.random()*2-1)*hiss
    return [(((max(-32767,min(32767,int(round(v*32767))))<<16)>>1),)*2 for v in x], on
SIX=brk.SIX
tests={}
# normal break
pat="K.K.S..sK.KKS.s."
ev=[]
for st in range(32):
    c=pat[st%16]
    if c!='.': ev.append((st*SIX,'K' if c=='K' else 'S',1.0 if c!='s' else 0.27,SIX*3))
    ev.append((st*SIX+(0 if c=='.' else 40),'H',1.0 if st%2==0 else 0.5,SIX))
tests['break']=build(sorted(ev),SIX*32)
# extreme retrigger: snare slice restarted every 13 ms for 1 slice, then a speed-up, then normal
ev=[(0,'K',1.0,SIX*2)]; p=SIX*2
for k in range(int(SIX*2/573)): ev.append((p,'S',1.0,573)); p+=573
iv=1058
while p<SIX*6: ev.append((p,'S',1.0,iv)); p+=iv; iv=max(573,iv-80)
ev.append((p,'K',1.0,SIX*2)); p+=SIX*2
for k in range(8): ev.append((p,'H',1.0,SIX//2)); p+=SIX//2
tests['retrigger']=build(ev,p+SIX)
# beat repeat: a kick+hat 1/32 looped
ev=[]; p=0
for r in range(4):
    ev.append((p,'S',1.0,SIX*2)); p+=SIX*2
    for k in range(6): ev.append((p,'K',1.0,SIX//2)); p+=SIX//2
tests['beat repeat']=build(ev,p+SIX)
# compression tail: loud kick, then a quieter snare/hat 30..120 ms later
ev=[]; p=0
for gap in (1323,2646,3969,5292):
    ev.append((p,'K',1.0,SIX*4)); ev.append((p+gap,'S',0.3,SIX*2)); ev.append((p+gap+700,'H',0.6,SIX)); p+=SIX*4
tests['after loud hit']=build(ev,p+SIX)

def pk(o,a,b): return max(abs(v[0]) for v in o[a:b])+1
def peaks(o,on,D):
    r=[]
    for pos in on:
        a=max(abs(v[0]) for v in o[pos+D:pos+D+88])  # first 2 ms
        r.append(a)
    return r
def run(o,k,seed,sig,on):
    random.seed(4000+seed); p=ott4.roll4(k,new=o['new'])
    out=ott4.process(p,sig,o); D=o.get('look',0)
    A=[];C=[]
    for pos in on:
        if pos<11025: continue   # loudness settling
        i_on=pk(sig,pos,pos+88); i_pre=pk(sig,pos-220,pos-20)
        o_on=pk(out,pos+D,pos+D+88); o_pre=pk(out,pos+D-220,pos+D-20)
        if i_on<2**30*0.01: continue
        ci=20*math.log10(i_on/i_pre); co=20*math.log10(o_on/o_pre)
        C.append(co-ci)
        if ci>=3: A.append(20*math.log10(o_on/i_on))
    return A,C
import sys
cfgs=(("05d62c2",ott4.NEW),("guard (clamp)",dict(ott4.NEW,guard=True,clamp=True)))
if __name__=='__main__':
  for name,sigon in tests.items():
      sig,on=sigon
      print(name)
      for cn,o in cfgs:
          A=[];C=[]
          for k in (0.5,1.0):
              for seed in range(3): a,c=run(o,k,seed,sig,on); A+=a; C+=c
          A.sort(); C.sort()
          sa="hit peak vs dry: worst %+5.1f 10pct %+5.1f median %+5.1f max %+5.1f"%(A[0],A[len(A)//10],A[len(A)//2],A[-1]) if A else "(no big jumps)"
          print("   %-18s %s | contrast change: worst %+5.1f 10pct %+5.1f median %+5.1f"%(cn,sa,C[0],C[len(C)//10],C[len(C)//2]),flush=True)
