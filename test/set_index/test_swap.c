// Host test of the Ectocore fork's gap-free set change (0.23.0,
// lib/fork_set_swap.h) with two threads standing in for the two cores:
// the audio core renders blocks (reading the playing sample's details,
// switching samples as lib/audio_callback.h does, stepping the reader in
// the time left), the control core runs the main loop service and the
// timer's beat 1. The fake card has two set folders; FatFs's current
// directory field picks which one a relative path reaches, so the test
// also checks that the reader never moves the playing set's folder.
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
static atomic_uint blocks, switches, ghost_blocks;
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
        // lib/audio_callback.h: the snapshot of the next selection
        uint8_t nb=fork_set_partial?fsj_b0:sel_bank_next,ns=fork_set_partial?fsj_s0:sel_sample_next;
        if(fil_current_change&&metadata_ready(nb)&&ns<banks[nb]->num_samples) {
            if(nb!=sel_bank_cur||ns!=sel_sample_cur) {
                // head 1: the old sample's slice, head 0: the new one's
                if(sel_sample_cur>=banks[sel_bank_cur]->num_samples)++ghost_blocks;
                read_details(banks[sel_bank_cur]->sample[sel_sample_cur].snd[0]);
                SampleInfo *nw=banks[nb]->sample[ns].snd[0];
                if(slice_tunnel_switch_slice>=0)assert(nw->slice_start[slice_tunnel_switch_slice]>=0);
                slice_tunnel_switch_slice=-1;
                sel_bank_cur=nb;sel_sample_cur=ns;++switches;
                FIL f;
                char name[40];snprintf(name,sizeof name,"bank%u/%u.0.wav.info",nb+1,nw->filename_index);
                assert(f_open(&f,name,FA_READ)==FR_OK);f_close(&f);  // the new set's file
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
static void timer_step(bool beat1) {
    pthread_mutex_lock(&irq_lock);
    if(metadata_ready(sel_bank_cur))read_details(banks[sel_bank_cur]->sample[sel_sample_cur].snd[0]);
    phase_new=0;phase_change=true;
    if(beat1&&fork_set_pending>=0)fork_set_beat1();
    pthread_mutex_unlock(&irq_lock);
}
static void main_loop_for(unsigned ms) {
    uint32_t t0=time_us_32();
    while(time_us_32()-t0<ms*1000) {
        fork_set_service();
        if(metadata_ready(sel_bank_cur)&&!fork_set_partial)
            read_details(banks[sel_bank_cur]->sample[sel_sample_cur].snd[0]);
        struct timespec d={0,50000};nanosleep(&d,NULL);
    }
}
static void bar(void) {  // 4 steps, the last before beat 1 marked
    for(int i=0;i<4;++i) {at_bar_end=i==3;timer_step(i==0);main_loop_for(15);}
}

int main(void) {
    // set 1: 8 banks of 16; set 2: banks 2-7, other slice counts
    for(unsigned b=0;b<8;++b)for(unsigned s=0;s<16;++s)sample(&sets[0],b,s,8+(b*16+s)%40,120+b);
    for(unsigned b=1;b<7;++b)for(unsigned s=0;s<14;++s)sample(&sets[1],b,s,20+(b*7+s)%60,90+b);
    // boot: sets found, set 1 entered; the power-on pass (0.24.0) indexes
    // set 2 and comes back to set 1, whose index the scan writes
    fork_sets_on=true;metadata_index_enabled=true;card.state.fatfs.cdir=1;
    fork_sets_prepare();
    assert(fork_sets_found==2&&fork_sets_built==1&&fork_sets_failed==0);
    assert(sets[1].index_exists&&!sets[0].index_exists&&card.state.fatfs.cdir==1&&open_files==0);
    fork_sets_found=fork_sets_built=0;fork_sets_prepare();  // a second power-on: nothing to build
    assert(fork_sets_found==2&&fork_sets_built==0&&card.state.fatfs.cdir==1);
    assert(metadata_catalogue_scan()&&fork_sets_list()&&metadata_reserve());
    assert(sets[0].index_exists);
    sel_bank_cur=sel_bank_next=2;sel_sample_cur=sel_sample_next=5;
    assert(metadata_load_begin(2,time_us_32()));{int r;do r=metadata_load_step(time_us_32());while(!r);assert(r==1);}
    metadata_publish();
    pthread_t audio;pthread_create(&audio,NULL,audio_core,NULL);
    bar();
    // CC 90 = 1 (set 2) part way through a bar
    fork_set_pending=1;
    for(int i=0;i<3;++i) {at_bar_end=false;timer_step(false);main_loop_for(30);}
    assert(fsj_state==FSJ_READY);
    assert(card.state.fatfs.cdir==1&&banks[2]->num_samples==16);  // set 1 still playing
    at_bar_end=true;main_loop_for(5);
    timer_step(true);  // beat 1
    main_loop_for(200);
    assert(fork_set_swaps==1&&fork_set_cur==1&&card.state.fatfs.cdir==2);
    assert(sel_bank_cur==1&&sel_sample_cur==0);
    assert(ghost_blocks==1);  // the old sample faded out in the swap block
    assert(fsj_state==FSJ_IDLE&&!fork_set_partial);
    for(unsigned s=0;s<banks[1]->num_samples;++s)read_details(banks[1]->sample[s].snd[0]);
    assert(maps_unmounted==1&&fork_set_maps_stale);
    // a sample request while the bank was loading was kept: ask one now
    sel_sample_next=7;fil_current_change=true;main_loop_for(20);
    assert(sel_sample_cur==7);
    bar();
    // back to set 1, the CC landing just before beat 1: the next bar
    fork_set_pending=0;timer_step(true);
    assert(fork_set_pending==0);  // not read yet: waits
    main_loop_for(100);bar();
    assert(fork_set_swaps==2&&fork_set_cur==0&&card.state.fatfs.cdir==1&&sel_bank_cur==0&&sel_sample_cur==0);
    // a set without an index takes the slow path on beat 1
    sets[1].index_exists=false;
    fork_set_pending=1;main_loop_for(100);assert(fsj_state==FSJ_FAILED);
    timer_step(true);assert(fork_set_request==1&&fork_set_pending==-1&&fork_set_slow==1);
    fork_set_request=-1;main_loop_for(10);assert(fsj_state==FSJ_IDLE);
    // stopped: the maps are prepared
    playback_stopped=true;audio_callback_in_mute=true;main_loop_for(10);
    assert(maps_prepared==1&&!fork_set_maps_stale);
    // the stop save (0.25.2): written with the audio core parked, only while
    // stopped, and a save asked for while playing waits for the stop
    ecto_state_save_bank=3;ecto_state_save_sample=5;ecto_state_save_pending=true;
    playback_stopped=false;fork_state_save_service();
    assert(state_saves==0&&ecto_state_save_pending);
    playback_stopped=true;fork_state_save_service();
    assert(state_saves==1&&!ecto_state_save_pending&&fork_swap_req==0);
    assert(state_saved_bank==3&&state_saved_sample==5);
    fork_state_save_service();assert(state_saves==1);
    atomic_store(&quit,true);pthread_join(audio,NULL);
    printf("set swap: %u blocks, %u switches, late %u\n",blocks,switches,(unsigned)fork_set_late);
    metadata_catalogue_destroy();assert(open_files==0);
    puts("set swap: background read, beat-1 swap, bank load, retarget and slow path passed");
    return 0;
}
