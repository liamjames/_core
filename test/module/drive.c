// Plays a bank through the module's own firmware (engine.py), on a clock of two
// pulses a beat, and writes OUT.pcm (stereo, 16 bit) and OUT.log: a line for each
// read of the sample file, by the block (frame, head, slot, byte of the loop, bytes,
// crossfade, jumped, fading in, fading out, beat repeat, play position, level / 1000, and since
// 0.34.1: the effects that are on (a bit each), slice mute, triggers so far, steps sound late,
// by the phrase).
//   drive BANKDIR slot bpm amen brk amen_att brk_att seconds seed jitter_ms OUT [rune] [script]
// Knobs 0 to 1; rune -1: every effect. The script's items, at a beat (@):
//   b<button>@beat+len  k<knob>=v@beat  p<odds>@beat stutters  q<sample>@beat MIDI sample
//   j<odds>@beat random jumps  s@beat+len the clock stops  m<0|1>@beat slice mute (CC 102)
//   g<top>/<bottom>@beat time signature
#include ENGINE
#define CORE_ENGINE_H
#define bool _Bool
#define true 1
#define false 0
#include "card_format.h"
static void host_log_emit(void);
#ifdef SINCE_0_34
#define LATE engine_current->s_seek_late
#else
#define LATE 0
#endif
typedef struct {uint8_t *wav;size_t n;CoreCardInfo info;} Loop; static Loop L[16]; static int nL;
static bool rd(void *u,unsigned b,unsigned s,unsigned v,uint64_t o,void *d,size_t n){ if(s>=16||!L[s].wav||o+n>L[s].n)return false; memcpy(d,L[s].wav+o,n);return true;}
static uint8_t *slurp(const char*p,size_t*n){FILE*f=fopen(p,"rb");if(!f)return 0;fseek(f,0,2);*n=ftell(f);rewind(f);uint8_t*b=malloc(*n);fread(b,1,*n,f);fclose(f);return b;}
int main(int c,char**a){
  const char*dir=a[1]; int slot=atoi(a[2]); double bpm=atof(a[3]); double amen=atof(a[4]),brk=atof(a[5]),aa=atof(a[6]),ba=atof(a[7]); double sec=atof(a[8]); uint64_t seed=atoi(a[9]); double jit=atof(a[10]); const char*out=a[11]; int rune=c>12?atoi(a[12]):-1; const char *script=c>13?a[13]:"";
  CoreBank B[16]={0};
  for(int s=0;s<8;s++){char p[600];size_t n;snprintf(p,600,"%s/%d.0.wav",dir,s);L[s].wav=slurp(p,&L[s].n);if(!L[s].wav)continue;strcat(p,".info");uint8_t*i=slurp(p,&n);char e[200];if(!core_card_decode(i,n,&L[s].info,e,200)){fprintf(stderr,"%s: %s\n",p,e);return 1;}free(i);
    L[s].info.sample.slot=s;B[0].samples[B[0].count++]=L[s].info.sample;}
  CoreEngine*E=core_engine_create(seed);core_enter(E);
  core_engine_set_catalogue(E,B,rd,0);core_engine_set_resident_bank(E,0);
  int ord=metadata_ordinal(0,slot);
  CoreControls k={.knobs={brk,ba,amen,aa,(ord+.5)/B[0].count}};core_engine_controls(E,&k);
  CoreState st;core_engine_get_state(E,&st);st.tempo=(int)lround(bpm);st.stopped=true;st.muted=false;st.clock_stop=true;st.slot=slot;
  memset(st.effects,0,16);for(int r=0;r<7;r++)for(int i=0;i<16;i++)st.runes[r][i]=rune<0||i==rune; st.brightness=50;
  if(!core_engine_set_state(E,&st)){fprintf(stderr,"state\n");return 1;}
  engine_current->s_host_reads=calloc(sizeof(HostRead),(size_t)((sec+4)*210));
  char p[700];snprintf(p,700,"%s.pcm",out);FILE*w=fopen(p,"wb");
  uint64_t warm=2*44100,total=warm+(uint64_t)(sec*44100);double next=warm,per=44100*60/bpm/2;double hi=-1;uint64_t rnd=seed*7919+1;
  int pulses=0;
  for(uint64_t f=0;f<total;f++){
    if(f==44100/*again*/){engine_current->s_do_stop_playback=true;engine_current->s_button_mute=true;}
    if(f>=next+ (hi>=0?0:0)){double ga=-1,gl=0;const char*gs=strstr(script,"s@");if(gs)sscanf(gs,"s@%lf+%lf",&ga,&gl);if(pulses<ga*2||pulses>=(ga+gl)*2)core_engine_clock(E,true);hi=f+220;pulses++;rnd=rnd*6364136223846793005ull+1442695040888963407ull;double r=((rnd>>40)&0xffff)/65536.0*2-1;next=warm+pulses*per+r*jit*44.1;}
    if(hi>=0&&f>=hi){core_engine_clock(E,false);hi=-1;}
    // script: "b@beat+len" presses a button (0 mode 1 mult 2 bank 3 tap); "k3=0.9@beat"
    for(const char*q=script;*q;){int b,unit;double v,at,len;int used;if(sscanf(q,"b%d@%lf+%lf%n",&b,&at,&len,&used)==3){double t=warm+at*per*2;if(f==(uint64_t)t||f==(uint64_t)(t+len*per*2)){k.buttons[b]=f==(uint64_t)t;core_engine_controls(E,&k);}}
      else if(sscanf(q,"k%d=%lf@%lf%n",&b,&v,&at,&used)==3){if(f==(uint64_t)(warm+at*per*2)){k.knobs[b]=v;core_engine_controls(E,&k);}}else if(sscanf(q,"p%d@%lf%n",&b,&at,&used)==2){if(f==(uint64_t)(warm+at*per*2))engine_current->s_planned_retrig_probability=b;}
      else if(sscanf(q,"q%d@%lf%n",&b,&at,&used)==2){if(f==(uint64_t)(warm+at*per*2))engine_current->s_ecto_select_pending=b;}
      else if(sscanf(q,"j%d@%lf%n",&b,&at,&used)==2){if(f==(uint64_t)(warm+at*per*2))engine_current->s_probability_of_random_jump=b;}
      else if(sscanf(q,"m%d@%lf%n",&b,&at,&used)==2){if(f==(uint64_t)(warm+at*per*2))slice_mute_request(b,engine_current->s_playback_stopped,(uint32_t)engine_current->s_host_time);}
      else if(sscanf(q,"g%d/%d@%lf%n",&b,&unit,&at,&used)==3){if(f==(uint64_t)(warm+at*per*2))break_bar_set(b,unit,-1);}
      else if(sscanf(q,"s@%lf+%lf%n",&at,&len,&used)==2){}
      else break;q+=used;while(*q==' ')q++;}
    int16_t o[2];core_engine_process(E,o);if(f>=warm)fwrite(o,2,2,w);
  }
  fclose(w);snprintf(p,700,"%s.log",out);w=fopen(p,"w");
  fprintf(w,"# %llu underruns %llu slot %d tempo %d groove_on %d\n",(unsigned long long)warm,(unsigned long long)engine_current->s_host_underruns,metadata_filename_index(engine_current->s_sel_bank_cur,engine_current->s_sel_sample_cur),engine_current->s_sf->bpm_tempo,engine_current->s_groove_on);
  for(unsigned i=0;i<engine_current->s_host_reads_n;i++){HostRead*r=&engine_current->s_host_reads[i];if(r->at>=warm)fprintf(w,"%lld %d %d %d %d %d %d %d %d %d %d %d %u %d %u %d %d\n",(long long)(r->at-warm),r->head,metadata_filename_index(0,r->sample),r->offset-44-44100*2/2*1,r->bytes,r->cross,r->jumped,r->in,r->out,r->repeat,r->phase,(int)(r->vol*1000+.5f),r->fx,r->mute,r->hits,r->late,r->phrase);}
  fclose(w);return 0;}
static void host_log(int head,int32_t off,int32_t bytes,bool cross,bool jumped,bool in,bool out,bool rep,int32_t phase){
  unsigned fx=0;for(int i=0;i<16;i++)fx|=(unsigned)engine_current->s_sf->fx_active[i]<<i;
  engine_current->s_host_reads[engine_current->s_host_reads_n++]=(HostRead){engine_current->s_host_frames,off,bytes,phase,head,engine_current->s_sel_bank_cur,engine_current->s_sel_sample_cur,cross,jumped,in,out,rep,engine_current->s_retrig_vol,fx,engine_current->s_trig_out.hits,engine_current->s_slice_mute_on,LATE,engine_current->s_groove_on};}
