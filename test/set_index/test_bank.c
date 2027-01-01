// Host test of the Ectocore fork's gap-free bank change (0.27.0,
// lib/fork_set_swap.h, FSJ_KIND_BANK) on a card with no sets/ folder, with
// two threads standing in for the two cores (as test_swap.c): the audio
// core renders blocks, the control core runs the main loop service and the
// timer. Checks: the playing bank is ready in every block (no gap), the
// switch is the first block after beat 1, the rest of the bank loads in
// the background, late CCs wait one bar, failed reads take the old path,
// and nothing leaks (the sanitizer).
#define _GNU_SOURCE
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "ff.h"
#define INCLUDE_ECTOCORE 1
static uint32_t time_us_32(void) {
    struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);
    // TIME_AT: microseconds since power-on at the start, whatever the PC's own uptime
    static _Atomic uint64_t zero;
    uint64_t now=(uint64_t)t.tv_sec*1000000+(uint64_t)t.tv_nsec/1000,none=0;
    atomic_compare_exchange_strong(&zero,&none,now);
    const char *at=getenv("TIME_AT");
    return (uint32_t)(now-zero+(at?strtoull(at,NULL,0):0));
}
#define METADATA_NOW_US() time_us_32()
#include "../../lib/bank_metadata.c"

typedef struct {struct {FATFS fatfs;uint8_t CID[16];uint64_t sectors;} state;const char *pcName;} sd_card_t;
static sd_card_t card;
// cdir 0: the card root; n: sets/00n
#define FAKE_CUR (&sets[card.state.fatfs.cdir ? card.state.fatfs.cdir - 1 : 0])
#include "fake_fs.h"
FRESULT f_chdir(const char *p) {
    unsigned n;if(sscanf(p,"/sets/%03u",&n)!=1||n<1||n>2)return FR_NO_PATH;
    card.state.fatfs.cdir=n;return FR_OK;
}

// what fork_sets.h and fork_set_swap.h use from the firmware
#define FILEZERO 0
#define US_PER_BLOCK 10000
#define __dmb() atomic_thread_fence(memory_order_seq_cst)
#define tight_loop_contents() do{}while(0)
static pthread_mutex_t irq_lock=PTHREAD_MUTEX_INITIALIZER;  // the timer
static uint32_t save_and_disable_interrupts(void) {pthread_mutex_lock(&irq_lock);return 0;}
static void restore_interrupts(uint32_t x) {(void)x;pthread_mutex_unlock(&irq_lock);}
static sd_card_t *sd_get_by_num(int n) {(void)n;return &card;}
static bool run_mount(void) {return true;}
static FRESULT f_unmount(const char *n) {(void)n;return FR_OK;}
static unsigned maps_unmounted, maps_prepared;
static bool seek_maps_unmount(void) {++maps_unmounted;return true;}
static void seek_maps_detach(FIL *f) {(void)f;}
static bool seek_maps_attach(FIL *f,const char *p) {(void)f;(void)p;return false;}
static FRESULT seek_maps_prepare(FATFS *fs,const uint8_t *c,uint64_t s,const char *n) {(void)fs;(void)c;(void)s;(void)n;++maps_prepared;return FR_OK;}
static bool audio_media_try_quiet(void) {return true;}
static void audio_media_release(void) {}
static bool bank_transition_busy(void) {return false;}
static volatile int32_t break_bar_tick=-1;
static volatile bool at_bar_end;
static bool break_bar_line(int32_t d) {(void)d;return at_bar_end;}
static FIL fil_current;static char fil_current_name[32];
static volatile bool fil_is_open=true,playback_stopped=false,audio_callback_in_mute=false;
static volatile bool phase_change,fil_current_change,fil_current_change_force;bool do_open_file_ready;
static volatile int32_t phase_new,phases[2];
static int32_t beat_current;
static volatile int16_t slice_tunnel_switch_slice=-1,slice_tunnel_return_beat=-1;
static volatile uint8_t sel_bank_cur,sel_sample_cur,sel_bank_next,sel_sample_next;
static uint8_t banks_with_samples[16],banks_with_samples_num;
static uint16_t total_number_samples;
static volatile bool fork_sets_on;
static volatile uint8_t fork_set_cur;
static volatile int16_t fork_set_pending=-1,fork_set_request=-1,ecto_select_pending=-1;
static volatile bool fork_set_reload,fork_bank_reload;
static uint32_t fork_set_switch_us,fork_set_prepare_us,fork_set_switches;
static uint16_t fork_sets_found,fork_sets_built,fork_sets_failed;
static uint32_t fork_sets_prepare_ms;
// the stop save (0.25.2): it must only run with the audio core parked
static volatile bool ecto_state_save_pending;
static volatile uint8_t ecto_state_save_bank, ecto_state_save_sample;
static volatile uint32_t fork_swap_req, fork_swap_parked;  // (fork_set_swap.h)
static unsigned state_saves;
static uint8_t state_saved_bank, state_saved_sample;
static void PersistentState_save(uint8_t b, uint8_t s) {
    assert(fork_swap_req && fork_swap_parked == fork_swap_req);
    ++state_saves;state_saved_bank=b;state_saved_sample=s;
}
#include "../../lib/fork_sets.h"
#include "../../lib/fork_set_swap.h"

// ---- the audio core ----
static atomic_bool quit;
static atomic_uint blocks, switches, gaps;
static atomic_uint switch_block;  // the block that switched last
static volatile uint32_t sink;
static void read_details(const SampleInfo *s) {
    assert(s->slice_start&&s->slice_stop&&s->slice_type&&s->slice_num);
    for(unsigned i=0;i<s->slice_num;++i)sink+=s->slice_start[i]+s->slice_stop[i]+s->slice_type[i];
}
static void *audio_core(void *arg) {
    (void)arg;
    while(!atomic_load(&quit)) {
        uint32_t start=time_us_32();
        fork_swap_park();
        // lib/audio_callback.h: no render unless the playing bank is ready
        // (that would be the gap this change removes)
        if(!metadata_ready(sel_bank_cur))++gaps;
        uint8_t nb=fork_set_partial?fsj_b0:sel_bank_next,ns=fork_set_partial?fsj_s0:sel_sample_next;
        if(fil_current_change&&metadata_ready(nb)&&ns<banks[nb]->num_samples) {
            if(nb!=sel_bank_cur||ns!=sel_sample_cur) {
                // head 1: the old sample's slice, head 0: the new one's
                read_details(banks[sel_bank_cur]->sample[sel_sample_cur].snd[0]);
                read_details(banks[nb]->sample[ns].snd[0]);
                sel_bank_cur=nb;sel_sample_cur=ns;++switches;
                atomic_store(&switch_block,atomic_load(&blocks));
                read_details(banks[nb]->sample[ns].snd[0]);
            }
            fil_current_change=sel_bank_next!=nb||sel_sample_next!=ns;
        }
        phase_change=false;
        if(metadata_ready(sel_bank_cur))read_details(banks[sel_bank_cur]->sample[sel_sample_cur].snd[0]);
        fork_set_background(start);
        ++blocks;
        struct timespec d={0,200000};nanosleep(&d,NULL);  // the rest of the block
    }
    return NULL;
}

// ---- the control core ----
static unsigned plain_switches;  // main.c's plain switch on beat 1
static unsigned beat1_block;
static void timer_step(bool beat1) {
    pthread_mutex_lock(&irq_lock);
    if(metadata_ready(sel_bank_cur))read_details(banks[sel_bank_cur]->sample[sel_sample_cur].snd[0]);
    phase_new=0;phase_change=true;
    if(beat1)beat1_block=atomic_load(&blocks);
    if(beat1&&ecto_select_pending>=0&&!fork_bank_beat1()) {
        int16_t sel=ecto_select_pending;ecto_select_pending=-1;
        sel_bank_next=(uint8_t)(sel>>8);sel_sample_next=(uint8_t)(sel&255);
        fil_current_change=true;++plain_switches;
    }
    pthread_mutex_unlock(&irq_lock);
}
static void main_loop_for(unsigned ms) {
    uint32_t t0=time_us_32();
    while(time_us_32()-t0<ms*1000) {
        fork_set_service();
        pthread_mutex_lock(&irq_lock);  // what the main loop reads, between steps
        if(metadata_ready(sel_bank_cur))read_details(banks[sel_bank_cur]->sample[sel_sample_cur].snd[0]);
        pthread_mutex_unlock(&irq_lock);
        struct timespec d={0,50000};nanosleep(&d,NULL);
    }
}
static void bar(void) {  // 4 steps, the last before beat 1 marked
    for(int i=0;i<4;++i) {at_bar_end=i==3;timer_step(i==0);main_loop_for(15);}
}
static int16_t cc(unsigned bank,unsigned sample) {return (int16_t)((bank<<8)|sample);}
static void read_all(unsigned b) {for(unsigned s=0;s<banks[b]->num_samples;++s)read_details(banks[b]->sample[s].snd[0]);}

int main(void) {
    // no sets/: 8 banks of 16 on the card's root, 16 to 31 slices
    for(unsigned b=0;b<8;++b)for(unsigned s=0;s<16;++s)sample(&sets[0],b,s,16+(b*16+s)%16,120+b);
    card.state.fatfs.cdir=0;
    assert(metadata_catalogue_scan()&&metadata_reserve());
    sel_bank_cur=sel_bank_next=2;sel_sample_cur=sel_sample_next=5;
    assert(metadata_load_begin(2,time_us_32()));{int r;do r=metadata_load_step(time_us_32());while(!r);assert(r==1);}
    metadata_publish();
    pthread_t audio;pthread_create(&audio,NULL,audio_core,NULL);
    bar();

    // CC 89 to bank 5 sample 3 part way through a bar: read before beat 1,
    // swapped on it, the first block after beat 1 switches
    ecto_select_pending=cc(4,3);
    for(int i=0;i<3;++i) {at_bar_end=false;timer_step(false);main_loop_for(30);}
    assert(fsj_kind==FSJ_KIND_BANK&&fsj_state==FSJ_READY);
    assert(sel_bank_cur==2&&metadata_ready(2)&&!metadata_ready(4));
    at_bar_end=true;main_loop_for(5);
    timer_step(true);  // beat 1
    main_loop_for(200);
    assert(fork_bank_swaps==1&&sel_bank_cur==4&&sel_sample_cur==3&&plain_switches==0);
    assert(switch_block<=beat1_block+2);  // within a block of beat 1
    assert(fsj_state==FSJ_IDLE&&!fork_set_partial&&!metadata_sample_preloaded());
    assert(metadata_ready(4)&&!metadata_ready(2));
    read_all(4);
    for(unsigned s=0;s<banks[2]->num_samples;++s)assert(!banks[2]->sample[s].snd[0]->slice_start);
    // another sample of the new bank now: the plain switch
    ecto_select_pending=cc(4,9);bar();main_loop_for(20);
    assert(sel_bank_cur==4&&sel_sample_cur==9&&plain_switches==1);

    // a CC landing just before beat 1: it waits a bar, then swaps
    ecto_select_pending=cc(1,0);timer_step(true);
    assert(ecto_select_pending==cc(1,0)&&fork_bank_slow==0);
    main_loop_for(100);bar();main_loop_for(200);
    assert(fork_bank_swaps==2&&sel_bank_cur==1&&sel_sample_cur==0&&plain_switches==1);

    // a sample request while the bank loads is kept, then made
    ecto_select_pending=cc(6,2);main_loop_for(100);
    at_bar_end=true;timer_step(true);
    {uint32_t t0=time_us_32();while(fork_bank_swaps<3&&time_us_32()-t0<100000)fork_set_service();}
    assert(fork_bank_swaps==3&&fork_set_partial);  // the bank loads after the switch
    sel_sample_next=7;fil_current_change=true;
    main_loop_for(200);
    assert(fork_bank_swaps==3&&sel_bank_cur==6&&sel_sample_cur==7);

    // a CC taken back by turning a knob before beat 1: nothing changes
    ecto_select_pending=cc(0,4);main_loop_for(100);assert(fsj_state==FSJ_READY);
    ecto_select_pending=-1;main_loop_for(10);
    assert(fsj_state==FSJ_IDLE&&sel_bank_cur==6);
    // and one retargeted: the new target is read
    ecto_select_pending=cc(0,4);main_loop_for(100);ecto_select_pending=cc(3,1);main_loop_for(100);
    assert(fsj_state==FSJ_READY&&fsj_b0==3&&fsj_s0==1);
    bar();main_loop_for(200);
    assert(fork_bank_swaps==4&&sel_bank_cur==3&&sel_sample_cur==1);

    // a sample whose details cannot be read: the old path on beat 1
    sets[0].info[5][8].exists=false;
    ecto_select_pending=cc(5,8);main_loop_for(100);
    assert(fsj_state==FSJ_IDLE&&fsj_bank_failed==cc(5,8));
    timer_step(true);
    assert(plain_switches==2&&fork_bank_slow==1&&fsj_bank_failed==-1);
    sets[0].info[5][8].exists=true;
    sel_bank_next=sel_bank_cur;sel_sample_next=sel_sample_cur;fil_current_change=false;
    // the rest of the bank failing to load: back to the old path's reload
    sets[0].info[7][11].exists=false;
    ecto_select_pending=cc(7,0);main_loop_for(100);bar();main_loop_for(200);
    assert(fork_bank_swaps==5&&sel_bank_cur==7&&sel_sample_cur==0);
    assert(fork_bank_reload&&!fork_set_partial&&fsj_state==FSJ_IDLE);
    assert(gaps==0);  // the playing bank was ready in every block
    atomic_store(&quit,true);pthread_join(audio,NULL);
    printf("bank swap: %u blocks, %u switches, %lu swaps, late %u\n",blocks,switches,
           (unsigned long)fork_bank_swaps,(unsigned)fork_set_late);
    metadata_catalogue_destroy();assert(open_files==0);
    puts("bank swap: preload, beat-1 swap, background bank load, late CC, cancel, retarget, failures passed");
    return 0;
}
