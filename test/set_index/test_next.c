// Host test of the Ectocore fork's background set reader (0.23.0,
// lib/bank_metadata.c metadata_next_*, metadata_bg_*): the next set's
// catalogue and first sample read one file operation at a time while the
// current set plays, the swap, and the rest of the bank loaded afterwards.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ff.h"
#define INCLUDE_ECTOCORE 1
static uint32_t fake_now;
#define METADATA_NOW_US() (fake_now += 10)
#include "../../lib/bank_metadata.c"

#include "fake_fs.h"

// the reader as the firmware drives it: steps with set 1 current, the
// control core's allocations in between. Returns the final state.
static unsigned max_ops, steps;
static void *gave[2];
static unsigned run_reader(int cancel_at_state,bool fail_alloc) {
    assert(metadata_next_start());max_ops=0;steps=0;gave[0]=gave[1]=NULL;
    for(;;) {
        unsigned st=metadata_next_state();
        if(st>=NX_READY)return st;
        if((int)st==cancel_at_state) {metadata_next_cancel();cancel_at_state=-1;}
        size_t need=metadata_next_need();
        if(need) {
            void *p=fail_alloc?NULL:malloc(need);
            if(p)gave[st==NX_NEED_PRELOAD]=p;
            metadata_next_give(p);
            if((int)metadata_next_state()==cancel_at_state) {metadata_next_cancel();cancel_at_state=-1;}
        }
        cur=&sets[1];unsigned before=ops;metadata_next_step();cur=&sets[0];
        if(ops-before>max_ops)max_ops=ops-before;
        assert(++steps<10000);
    }
}
static void expect_details(const SampleInfo *s,const struct Info *f) {
    unsigned n=s->slice_num;const uint8_t *d=f->data;
    for(unsigned i=0;i<n;++i) {
        assert(s->slice_start[i]==(int32_t)le32(d+11+4*i));
        assert(s->slice_stop[i]==(int32_t)le32(d+11+4*n+4*i));
        assert(s->slice_type[i]==(int8_t)d[11+8*n+i]);
    }
    assert(s->transients[0][0]==(uint16_t)(d[11+9*n+6]|d[11+9*n+7]<<8));
    unsigned k=d[11+9*n]|d[11+9*n+1]<<8;                 // kick markers in the file
    unsigned kept=k>SAMPLEINFO_TRANSIENTS_MAX?SAMPLEINFO_TRANSIENTS_MAX:k;
    assert(s->transient_num_1==kept);
    assert(s->transients[0][kept-1]==(uint16_t)(d[11+9*n+6+2*(kept-1)]|d[11+9*n+7+2*(kept-1)]<<8));
    assert(s->transients[1][0]==(uint16_t)(d[11+9*n+6+2*k]|d[11+9*n+7+2*k]<<8));
}
int main(void) {
    // set 1 (playing): 8 banks; set 2: 6 banks, bank 1 missing, bigger slices
    for(unsigned b=0;b<8;++b)for(unsigned s=0;s<16;++s)sample(&sets[0],b,s,8+(b*16+s)%40,120+b);
    for(unsigned b=1;b<7;++b)for(unsigned s=0;s<14;++s)sample(&sets[1],b,s,20+(b*7+s)%60,90+b);
    sets[1].info[1][0].exists=false;  // the first bank's first slot is empty
    metadata_index_enabled=true;
    // write set 2's index (as the firmware's first visit does), keep a copy
    // of its catalogue, then play set 1
    cur=&sets[1];assert(metadata_catalogue_scan());assert(sets[1].index_exists);
    static SampleInfo want[16][16];unsigned want_n[16];
    for(unsigned b=0;b<16;++b) {want_n[b]=banks[b]->num_samples;
        for(unsigned s=0;s<want_n[b];++s)want[b][s]=*banks[b]->sample[s].snd[0];}
    cur=&sets[0];assert(metadata_catalogue_scan()&&metadata_reserve());
    assert(metadata_load_begin(2,0));{int r;do r=metadata_load_step(fake_now+=100);while(!r);assert(r==1);}
    metadata_publish();assert(metadata_ready(2));
    size_t arena_before=capacity;
    SampleInfo *playing=banks[2]->sample[5].snd[0];SampleInfo playing_copy=*playing;

    // 1. the reader: one file operation per step, nothing left open
    assert(run_reader(-1,false)==NX_READY);
    assert(max_ops<=1&&open_files==0);
    assert(metadata_next_first_bank()==1);
    printf("reader: %u steps\n",steps);
    assert(metadata_ready(2));  // the playing bank was not touched
    // 2. the swap: set 2's catalogue, its first sample's details, the old
    // sample kept in the spare entry
    unsigned ghost=99;assert(metadata_next_publish(&playing_copy,&ghost));
    metadata_next_free_old();
    assert(ghost==want_n[1]&&metadata_ready(1)&&!metadata_ready(2));
    for(unsigned b=0;b<16;++b) {
        assert(banks[b]->num_samples==want_n[b]);
        for(unsigned s=0;s<want_n[b];++s) {
            SampleInfo a=*banks[b]->sample[s].snd[0],w=want[b][s];
            a.slice_start=w.slice_start=NULL;a.slice_stop=w.slice_stop=NULL;
            a.slice_type=w.slice_type=NULL;a.transients=w.transients=NULL;
            assert(!memcmp(&a,&w,sizeof a));
        }
    }
    SampleInfo *first=banks[1]->sample[0].snd[0];
    assert(first->filename_index==1);
    expect_details(first,&sets[1].info[1][1]);
    assert(banks[1]->sample[1].snd[0]->slice_start==NULL);
    SampleInfo *g=banks[1]->sample[ghost].snd[0];
    assert(!memcmp(g,&playing_copy,sizeof *g));  // details still in the arena
    expect_details(g,&sets[0].info[2][5]);
    // 3. the rest of the bank, after the old sample is gone
    assert(metadata_arena_fit());assert(capacity>arena_before);
    int32_t *preload_start=first->slice_start;
    assert(metadata_bg_begin(1,fake_now));
    {int r;cur=&sets[1];do {unsigned before=ops;r=metadata_load_step(fake_now+=100);assert(ops-before<=1);}
     while(!r);cur=&sets[0];assert(r==1);}
    assert(first->slice_start==preload_start);  // unchanged until the publish
    assert(metadata_bg_publish()&&metadata_ready(1));
    assert(first->slice_start!=preload_start);
    for(unsigned s=0;s<banks[1]->num_samples;++s)
        expect_details(banks[1]->sample[s].snd[0],&sets[1].info[1][banks[1]->sample[s].snd[0]->filename_index]);
    // an ordinary bank change in the new set
    cur=&sets[1];
    assert(metadata_load_begin(4,0));{int r;do r=metadata_load_step(fake_now+=100);while(!r);assert(r==1);}
    metadata_publish();assert(metadata_ready(4));
    expect_details(banks[4]->sample[3].snd[0],&sets[1].info[4][3]);
    // and back again through the reader (the published block is freed)
    sets[0].index_exists=false;cur=&sets[0];assert(metadata_catalogue_scan());
    struct Set swap=sets[0];sets[0]=sets[1];sets[1]=swap;  // set 2 plays
    cur=&sets[0];assert(metadata_catalogue_scan()&&metadata_reserve());
    assert(run_reader(-1,false)==NX_READY);
    playing_copy=*banks[1]->sample[0].snd[0];
    assert(metadata_next_publish(&playing_copy,&ghost));metadata_next_free_old();
    assert(metadata_ready(0)&&banks[0]->num_samples==16&&ghost==16);
    swap=sets[0];sets[0]=sets[1];sets[1]=swap;  // back to the original roles
    cur=&sets[0];assert(metadata_catalogue_scan()&&metadata_reserve());

    // 4. a changed listing (a sample copied in) fails, nothing allocated
    sets[1].info[6][15].exists=true;sets[1].info[6][15]=sets[1].info[6][0];
    assert(run_reader(-1,false)==NX_FAILED&&metadata_next_error()==META_CHANGED);
    assert(open_files==0&&!gave[0]);metadata_next_reset();
    sets[1].info[6][15].exists=false;
    // 5. no index
    sets[1].index_exists=false;
    assert(run_reader(-1,false)==NX_FAILED&&open_files==0);metadata_next_reset();
    cur=&sets[1];assert(metadata_catalogue_scan());cur=&sets[0];  // written again
    assert(metadata_catalogue_scan()&&metadata_reserve());
    // 6. a damaged record
    sets[1].index_data[16+3*32+5]^=1;
    assert(run_reader(-1,false)==NX_FAILED&&open_files==0);metadata_next_reset();
    sets[1].index_data[16+3*32+5]^=1;
    // 7. the first sample's .info changed without its listing changing
    sets[1].info[1][1].data[11+4]^=1;
    assert(run_reader(-1,false)==NX_FAILED&&metadata_next_error()==META_CHANGED);
    assert(open_files==0);metadata_next_reset();
    sets[1].info[1][1].data[11+4]^=1;
    // 8. cancelled in every state, files closed, memory freed by the reset
    for(int st=NX_LIST_OPEN;st<NX_READY;++st) {
        unsigned end=run_reader(st,false);
        assert(end==NX_CANCELLED&&open_files==0);metadata_next_reset();
    }
    // 9. an allocation that fails
    assert(run_reader(-1,true)==NX_CANCELLED&&metadata_next_error()==META_MEMORY);
    metadata_next_reset();
    // 10. still works after all that
    assert(run_reader(-1,false)==NX_READY);metadata_next_reset();
    metadata_catalogue_destroy();assert(open_files==0);
    puts("set reader: read, swap, background bank, stale, damaged, cancel and memory passed");
    return 0;
}
