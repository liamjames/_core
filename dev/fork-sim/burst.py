# Port of the TripletRepeat burst control path, block by block.
import random
FS=44100; BLK=441; FADE=48; MIX=256
def sim(bpm, slice_ticks, n, trig_offset_blocks, jitter_blocks=0):
    beat=FS*60/bpm; slice_f=beat*slice_ticks/192
    ticks=max(8,slice_ticks*n//3); length=int(beat*ticks/192+0.5)
    # slice onsets land on block starts (phase applied at block start)
    onsets=set(int(round(k*slice_f/BLK))+random.randint(0,jitter_blocks) for k in range(1,40))
    state='OFF'; arm=False; left=0; burst=0; mix=0; rel=False; wet_frames=0; start=None; end=None; write=0
    trig_block=min(onsets)+trig_offset_blocks
    for b in range(0,600):
        onset=b in onsets
        if b==trig_block: arm=True
        if arm and state=='OFF': state='ARMED'; left=n; rel=False; onset=False; arm=False
        if state=='OFF': continue
        if state=='ARMED':
            if onset: state='CAPTURE'; write=0; burst=0; start=b*BLK
            else: continue
        elif onset and not rel:
            left-=1
            if left==0:
                if state=='CAPTURE': state='OFF'; end=b*BLK; continue
                rel=True
        burst+=BLK
        if burst>3*length+2*BLK: rel=True
        for i in range(BLK):
            if state=='CAPTURE':
                write+=1
                if write>=length: state='LOOP'
            if state=='LOOP' and not rel: mix=min(MIX,mix+1)
            elif mix>0: mix-=1
            if state=='LOOP' and mix>0: wet_frames+=1
            if rel and mix==0: state='OFF'; end=b*BLK+i; break
        if state=='OFF' and end is not None: break
    return (end-start)/slice_f, wet_frames/length
print("BPM  slice  n | burst length in slices | repeats heard (windows)")
for bpm in (90,120,174):
    for st in (48,96,192):
        for n in (1,2):
            L,rep=sim(bpm,st,n,0)
            print("%3d  %4s  %d | %5.2f                  | %4.2f"%(bpm,{48:'1/16',96:'1/8',192:'1/4'}[st],n,L,rep))
