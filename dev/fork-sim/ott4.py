# model of lib/ott.h: current (opt old) and candidate fixes
import math, random
from ottlib import log2q, exp2q, DB, softclip, outclip, pick, tri
def roll4(k, new=True):
    s=k*(0.4+0.6*random.random()); rs=math.sqrt(s)
    vm,vd,vr,vl,vu,vt,vs,vv,vp,vrg=(pick(rs,s),pick(s,s),pick(s*rs,s),pick(s,s),pick(rs,s),pick(s*rs,s),pick(s*s,s),pick(s*s*s,s),pick(rs,s),pick(s*s,s))
    p={}
    p['mix']=int(256*(0.35+0.65*vm)); dth=-4-22*vd; dk=0.3+0.67*vr
    p['down_th']=DB(dth); p['down_k']=int(256*dk)
    p['up_th']=DB(dth-4-16*(1-vu)); p['up_k']=int(256*(0.3+0.62*vl)); p['lift_max']=DB(4+32*vl); p['floor']=DB(-60)
    p['range']=DB(18+12*vrg)
    att=(0.3+1.2*vp) if not new else (0.25+0.75*vp)
    p['ts_att']=[int(256*att*m*(1+0.4*s*tri())) for m in (0.6,0.85,1.0)]
    p['trim']=[DB(9*vt*tri()) for b in range(3)]
    if random.random()<0.35*s**3:
        u=random.randint(0,2); d=(u+random.randint(1,2))%3; p['trim'][u]+=DB(6*s); p['trim'][d]-=DB(15*s)
    p['makeup']=DB(min(12,-dth*dk*0.5))
    p['drive']=DB((vv-0.3)/0.7*20) if vv>0.3 else 0
    if new:
        p['atk']=6-int(2*vs+0.5); p['rel']=int(1-vs+0.5)   # rel: extra shift on top of band base
    else:
        p['atk']=7-int(5*vs+0.5); p['rel']=12-int(6*vs+0.5)
    return p
OLD=dict(new=False, atkmin=[4,2,2], relmin=[12,10,7], sak=[5,4,3], tsmax=6, dead=1.5, hold=40, agc=False)
NEW=dict(new=True, look=128, atkmin=[5,4,4], relbase=[12,11,10], sak=[5,4,3], tsmax=3, dead=1.5, hold=40, knee=8, deep=-1, deepk=4, softdeep=True, agc=True)
def softmax(L,fl,W):
    h=W>>1
    if L>=fl+h: return L
    if L<=fl-h: return fl
    u=L-fl+h; return fl+(u*u)//(2*W)
def log2_64(x):
    if x>>32: return log2q(x>>32)+32*256
    return log2q(x)
def process(p,x,o=NEW,trace=None):
    a1=[0,0];a2=[0,0];b1=[0,0];b2=[0,0]
    A1=[0,0];A2=[0,0];B1=[0,0];B2=[0,0]; LA=o.get('look',0); ring=[(0,0)]*max(LA,1); ri=0
    e0=exp2q(p['down_th'])<<12; env=[e0]*3; g=[0]*3; dg=[0]*3; dgv=0; drg=0; valid=False
    if o['new']:
        atk=[max(p['atk'],o['atkmin'][b]) for b in range(3)]; rel=[o['relbase'][b]+p['rel'] for b in range(3)]
    else:
        atk=[max(p['atk'],o['atkmin'][b]) for b in range(3)]; rel=[max(p['rel'],o['relmin'][b]) for b in range(3)]
    L0=(log2q(e0)-28*256)<<8; slow=[L0]*3; hold=[L0]*3
    mix=p['mix']<<8; out=[]
    accd=accw=0; Pd=Pw=0; gw=[0,0,0]; tg=0; tgd=0; nl=0; comp=0; cg=65536; cdg=0
    DEAD=DB(o['dead']); TSM=DB(o['tsmax'])
    for i,(l,r) in enumerate(x):
        if i%16==0:
            Lmax=-32*256; wmax=0
            for b in range(3):
                Lv=log2q(env[b])-28*256; L16=Lv<<8; Lmax=max(Lmax,Lv)
                hold[b]=L16 if L16>hold[b] else hold[b]-o['hold']
                s=slow[b]; slow[b]= s+((L16-s)>>o['sak'][b]) if L16>s else L16
                gd=0
                Ld=(slow[b]>>8) if o.get('slowdown') else Lv
                if Ld>p['down_th']: gd-=((Ld-p['down_th'])*p['down_k'])>>8
                fl=max(p['floor'],(hold[b]>>8)-p['range'])
                if o['new']:
                    Lc=softmax(Lv,fl,DB(o['knee']))
                    if Lc<p['up_th']:
                        gd+=min(((p['up_th']-Lc)*p['up_k'])>>8,p['lift_max'])
                    gd+=p['trim'][b]+p['makeup']
                    if o.get('softdeep'):
                        if Lc>Lv and gd>0: gd=max(0,gd-(((Lc-Lv)*o['deepk'])>>2))
                    else:
                        deep=fl-DB(o['deep'])
                        if Lv<deep and gd>0: gd=max(0,gd-(((deep-Lv)*o['deepk'])>>2))
                else:
                    if Lv<p['up_th']:
                        lift=min(((p['up_th']-Lv)*p['up_k'])>>8,p['lift_max'])
                        if lift>0: gd+=lift
                    gd+=p['trim'][b]+p['makeup']
                    if Lv<fl and gd>0: gd=max(0,gd-(((fl-Lv)*3)>>1))
                D=Lv-(slow[b]>>8)
                ts=min(TSM,((D-DEAD)*p['ts_att'][b])>>8) if D>DEAD else 0
                gd+=ts
                w=min(256,((D-DEAD)<<8)//DB(o.get('gramp',4))) if D>DEAD else 0
                if o.get('gdecay'):
                    gw[b]=max(w,gw[b]-o['gdecay']); w=gw[b]
                if o.get('guard') and w>0:
                    if o.get('clamp'):
                        lo=-comp+ts; hi=-comp+TSM
                        gtr=min(max(gd,lo),hi)
                    else: gtr=-comp+ts
                    gd+=((gtr-gd)*w)>>8
                    wmax=max(wmax,w)
                if trace is not None: trace.append((i,b,Lv,slow[b]>>8,gd,comp))
                gt=exp2q(gd)
                if not valid: g[b]=gt
                dg[b]=(gt-g[b])>>4
            dq=p['drive']
            if Lmax<p['floor']: dq=max(0,dq-(p['floor']-Lmax)*2)
            if o.get('guard'): dq=(dq*(256-wmax))>>8; tgt=wmax<<8; tgd=(tgt-tg)>>4
            drt=exp2q(dq)
            if not valid: drg=drt
            dgv=(drt-drg)>>4; valid=True
            if o['agc']:
                sh=8 if nl<256 else (10 if nl<1024 else 11); nl=min(nl+1,4096)
                Pd+=(accd-Pd)>>sh; Pw+=(accw-Pw)>>sh; accd=accw=0
                if Pd>(1<<14) and Pw>0:
                    ct=(log2_64(Pd)-log2_64(Pw))>>1
                    ct=max(-DB(18),min(DB(3),ct))
                    comp+=(ct-comp)>>5 if abs(ct-comp)>=32 else (1 if ct>comp else -1 if ct<comp else 0)
                cgt=exp2q(comp); cdg=(cgt-cg)>>4
        band=[[0,0],[0,0],[0,0]]; dry=[0,0]; det=[[0,0],[0,0],[0,0]]
        if LA: dl=ring[ri]; ring[ri]=(l,r); ri=(ri+1)%LA
        else: dl=(l,r)
        for c in range(2):
            xx=(l,r)[c]>>2
            a1[c]+=(xx-a1[c])>>5; a2[c]+=(a1[c]-a2[c])>>5
            b1[c]+=(xx-b1[c])>>1; b2[c]+=(b1[c]-b2[c])>>1
            det[0][c]=a2[c]; det[1][c]=b2[c]-a2[c]; det[2][c]=xx-b2[c]
            if LA:
                yy=dl[c]>>2
                A1[c]+=(yy-A1[c])>>5; A2[c]+=(A1[c]-A2[c])>>5
                B1[c]+=(yy-B1[c])>>1; B2[c]+=(B1[c]-B2[c])>>1
                band[0][c]=A2[c]; band[1][c]=B2[c]-A2[c]; band[2][c]=yy-B2[c]; dry[c]=yy
            else:
                band[0][c]=det[0][c]; band[1][c]=det[1][c]; band[2][c]=det[2][c]; dry[c]=xx
        wet=[0,0]
        for b in range(3):
            a=max(abs(det[b][0]),abs(det[b][1]))
            e=env[b]; e = e+((a-e)>>atk[b]) if a>e else e-((e-a)>>rel[b]); env[b]=e
            g[b]+=dg[b]
            wet[0]+=(band[b][0]*g[b])>>16; wet[1]+=(band[b][1]*g[b])>>16
        drg+=dgv; cg+=cdg; tg+=tgd; oo=[]
        for c in range(2):
            w=wet[c]
            if p['drive']>0 or drg>65536:
                wd=(w*drg)>>16; sc=softclip(wd)
                w=sc+(((wd-sc)*tg)>>16) if o.get('guard') else sc
            if o['agc']:
                d16=dry[c]>>16; w16=max(-32767,min(32767,w>>16))
                accd+=d16*d16; accw+=w16*w16
                w=(w*cg)>>16
            v=dry[c]+(((w-dry[c])*mix)>>16)
            oo.append(outclip(v)<<2)
        out.append(oo)
    return out
