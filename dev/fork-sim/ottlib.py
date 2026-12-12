import math, random, statistics as st
L=[int(math.log2(1+i/256)*256+0.5) for i in range(257)]
E=[int(2**(i/256)*65536+0.5) for i in range(256)]
I32=2**31
def chk(v,lim=I32):
    assert -lim<=v<lim, v
    return v
def log2q(x):
    if x==0: return -32*256
    n=x.bit_length()-1
    m=(x>>(n-8))&255 if n>=8 else (x<<(8-n))&255
    return n*256+L[m]
def exp2q(q):
    q=max(-16*256,min(7*256,q)); i=q>>8; b=E[q&255]
    return b<<i if i>=0 else b>>(-i)
DB=lambda x:int(x*42.52)
def tri(): return random.random()+random.random()-1
def pick(c,s):
    v=c+(0.12+0.55*s)*tri()
    if random.random()<0.6*s*s: v=1.0 if random.random()<0.75 else 0.0
    return min(1,max(0,v))
def roll(k):
    s=k*(0.4+0.6*random.random()); rs=math.sqrt(s)
    vm,vd,vr,vl,vu,vt,vs,vv=pick(rs,s),pick(s,s),pick(s*rs,s),pick(s,s),pick(rs,s),pick(s*rs,s),pick(s*s,s),pick(s*s*s,s)
    p={}
    p['mix']=int(256*(0.35+0.65*vm)); dth=-4-22*vd; dk=0.3+0.67*vr
    p['down_th']=DB(dth); p['down_k']=int(256*dk)
    p['up_th']=DB(dth-4-16*(1-vu)); p['up_k']=int(256*(0.3+0.62*vl)); p['lift_max']=DB(4+32*vl); p['floor']=DB(-60)
    p['trim']=[DB(9*vt*tri()) for b in range(3)]
    if random.random()<0.35*s**3:
        u=random.randint(0,2); d=(u+random.randint(1,2))%3; p['trim'][u]+=DB(6*s); p['trim'][d]-=DB(15*s)
    p['makeup']=DB(min(12,-dth*dk*0.5))
    p['drive']=DB((vv-0.3)/0.7*20) if vv>0.3 else 0
    p['atk']=7-int(5*vs+0.5); p['rel']=12-int(6*vs+0.5)
    p['raw']=dict(s=s,mix=vm,dth=vd,ratio=vr,lift=vl,speed=vs,drive=vv,tilt=vt)
    return p
def softclip(v):
    T=1<<15; a=min(abs(v)>>13,1<<30); y=T-((1<<30)//(T+a)); o=y<<13
    return -o if v<0 else o
def outclip(v):
    K,C=46341,65535; a=abs(v)
    if a<=K<<13: return v
    R=C-K; d=min((a>>13)-K,0xFFFF); y=K+(R*d)//(R+d); o=y<<13
    return -o if v<0 else o
def process(p,x):  # x list of (l,r) int32 bus samples; full on, mix at target
    a1=[0,0];a2=[0,0];b1=[0,0];b2=[0,0]
    env=[exp2q(p['down_th'])<<12]*3; g=[0]*3; dg=[0]*3; dgv=0; drg=0; valid=False
    mix=p['mix']<<8; out=[]; maxw=0
    for i,(l,r) in enumerate(x):
        if i%16==0:
            Lmax=-32*256
            for b in range(3):
                Lv=log2q(env[b])-28*256; gd=0; Lmax=max(Lmax,Lv)
                if Lv>p['down_th']: gd-=((Lv-p['down_th'])*p['down_k'])>>8
                if Lv<p['up_th']:
                    lift=min(((p['up_th']-Lv)*p['up_k'])>>8,p['lift_max'])
                    if lift>0: gd+=lift
                gd+=p['trim'][b]+p['makeup']
                if Lv<p['floor'] and gd>0: gd=max(0,gd-(p['floor']-Lv)*2)
                gt=exp2q(gd)
                if not valid: g[b]=gt
                dg[b]=(gt-g[b])>>4
            dq=p['drive']
            if Lmax<p['floor']: dq=max(0,dq-(p['floor']-Lmax)*2)
            drt=exp2q(dq)
            if not valid: drg=drt
            dgv=(drt-drg)>>4; valid=True
        band=[[0,0],[0,0],[0,0]]; dry=[0,0]
        for c,s in enumerate((l,r)):
            xx=s>>2; dry[c]=xx
            a1[c]+=chk(xx-a1[c])>>5; a2[c]+=(a1[c]-a2[c])>>5
            b1[c]+=chk(xx-b1[c])>>1; b2[c]+=(b1[c]-b2[c])>>1
            band[0][c]=a2[c]; band[1][c]=chk(b2[c]-a2[c]); band[2][c]=chk(xx-b2[c])
        wet=[0,0]
        for b in range(3):
            a=max(abs(band[b][0]),abs(band[b][1])); chk(a,2**32); e=env[b]
            e = e+((a-e)>>p['atk']) if a>e else e-((e-a)>>p['rel']); env[b]=e
            g[b]+=dg[b]; chk(g[b])
            wet[0]+=(band[b][0]*g[b])>>16; wet[1]+=(band[b][1]*g[b])>>16
        drg+=dgv; o=[]
        for c in range(2):
            w=wet[c]
            if p['drive']>0 or drg>65536: w=softclip((w*drg)>>16)
            maxw=max(maxw,abs(w)); chk(w,2**62)
            v=dry[c]+(((w-dry[c])*mix)>>16); o.append(chk(outclip(v)<<2))
        out.append(o)
    return out,maxw
