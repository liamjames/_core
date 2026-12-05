import random, brk, ott4, tr, sys
sig=brk.make(); N=len(sig); H=N//2
G=dict(ott4.NEW,guard=True,clamp=True)
cfgs=[("guard",G),("guard decay 12/step (~8ms)",dict(G,gdecay=12)),("guard decay 6/step (~15ms)",dict(G,gdecay=6)),("decay 6, ramp 3dB",dict(G,gdecay=6,gramp=3))]
for name,o in cfgs:
    g=[]
    for k in (0.7,1.0):
        for seed in range(4):
            random.seed(3000+seed); p=ott4.roll4(k,new=True); out=ott4.process(p,sig,o); al=out[128:]+out[:128]
            g.append(brk.gate(sig,al,H)[1])
    res=[]
    for tn in ('break','beat repeat','after loud hit'):
        s2,on=tr.tests[tn]; A=[]
        for k in (0.5,1.0):
            for seed in range(3): A+=tr.run(o,k,seed,s2,on)[0]
        A.sort(); res.append("%s %+.1f/%+.1f"%(tn,A[0],A[len(A)//10]))
    print("%-28s gate %.2f | hit vs dry worst/10pct: %s"%(name,sum(g)/len(g)," | ".join(res)),flush=True)
