// Host test of the Ectocore fork's per-set catalogue index (index.bin) in
// lib/bank_metadata.c: built after a file scan, trusted while the bank
// folders' listing is unchanged, rebuilt when it changes or is damaged.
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

// files: [bank][slot] .info (data), the .wav (size only), and index.bin
static struct Info {uint8_t data[4096];unsigned size;bool exists;uint16_t date;} info[16][16];
static uint8_t index_data[16 + 256 * 32];
static unsigned index_size;
static bool index_exists, fail_write;
static unsigned opens, info_opens, index_opens, open_files;
static void put(uint8_t *d,unsigned pos,uint32_t x,unsigned n) {for(unsigned i=0;i<n;++i)d[pos+i]=x>>(i*8);}
static void sample(unsigned b,unsigned s,unsigned slices,unsigned bpm) {
    struct Info *f=&info[b][s];memset(f,0,sizeof *f);f->exists=true;f->date=1000+b*16+s;
    uint8_t *d=f->data;
    put(d,0,slices*4096,4);put(d,4,bpm|(1u<<13)|(1u<<16),4);put(d,8,96,2);put(d,10,slices,1);
    for(unsigned i=0;i<slices;++i) {put(d,11+4*i,i*4096,4);put(d,11+4*slices+4*i,(i+1)*4096,4);d[11+8*slices+i]=i%4==0?1:i%4==2?2:0;}
    unsigned pos=11+9*slices;
    put(d,pos,3,2);put(d,pos+2,2,2);put(d,pos+4,1,2);pos+=6;
    for(unsigned i=0;i<6;++i) {put(d,pos,17+i,2);pos+=2;}
    f->size=pos;
}
FRESULT f_open(FIL *f,const char *path,unsigned flags) {
    ++opens;unsigned b,s;memset(f,0,sizeof *f);
    if(!strcmp(path,"index.bin")) {
        ++index_opens;
        if(flags&FA_WRITE) {index_exists=true;index_size=0;*f=(FIL){.id=-1,.open=1,.write=1};++open_files;return FR_OK;}
        if(!index_exists)return FR_NO_FILE;
        *f=(FIL){.id=-1,.open=1,.size=index_size};++open_files;return FR_OK;
    }
    assert(sscanf(path,"bank%u/%u.0.wav.info",&b,&s)==2);assert(b&&b<=16&&s<16);--b;
    if(!info[b][s].exists)return FR_NO_FILE;
    ++info_opens;
    *f=(FIL){.id=b*16+s,.open=1,.size=info[b][s].size};++open_files;return FR_OK;
}
FRESULT f_read(FIL *f,void *out,UINT n,UINT *got) {
    assert(f->open&&!f->write&&n<=512);
    const uint8_t *d=f->id<0?index_data:info[f->id/16][f->id%16].data;
    unsigned size=f->id<0?index_size:info[f->id/16][f->id%16].size;
    *got=f->pos+n<=size?n:size-f->pos;memcpy(out,d+f->pos,*got);f->pos+=*got;return FR_OK;
}
FRESULT f_write(FIL *f,const void *in,UINT n,UINT *put) {
    assert(f->open&&f->write&&f->id<0);
    if(fail_write&&f->pos>0) {*put=0;return FR_DISK_ERR;}
    memcpy(index_data+f->pos,in,n);f->pos+=n;index_size=f->pos;*put=n;return FR_OK;
}
FRESULT f_close(FIL *f) {assert(f->open);f->open=0;--open_files;return FR_OK;}
FRESULT f_stat(const char *name,FILINFO *fi) {
    unsigned b,s;assert(sscanf(name,"bank%u/%u.0.wav",&b,&s)==2);
    fi->fsize=info[b-1][s].size*4096u+100000;return FR_OK;
}
FRESULT f_unlink(const char *name) {assert(!strcmp(name,"index.bin"));index_exists=false;index_size=0;return FR_OK;}
FRESULT f_opendir(DIR *d,const char *name) {
    unsigned b;assert(sscanf(name,"bank%u",&b)==1);
    bool any=false;for(unsigned s=0;s<16;++s)any|=info[b-1][s].exists;
    if(!any)return FR_NO_PATH;
    *d=(DIR){.bank=b-1,.next=0,.open=1};return FR_OK;
}
FRESULT f_readdir(DIR *d,FILINFO *fi) {
    assert(d->open);memset(fi,0,sizeof *fi);
    while(d->next<32) {
        unsigned s=d->next/2,wav=d->next%2==0;++d->next;
        struct Info *f=&info[d->bank][s];if(!f->exists)continue;
        snprintf(fi->fname,sizeof fi->fname,wav?"%u.0.wav":"%u.0.wav.info",s);
        fi->fsize=wav?f->size*4096u+100000:f->size;fi->fdate=f->date;fi->ftime=7;return FR_OK;
    }
    return FR_OK;
}
FRESULT f_closedir(DIR *d) {assert(d->open);d->open=0;return FR_OK;}

static SampleInfo snapshot[16][16];static unsigned snap_count[16];
static void take_snapshot(void) {
    for(unsigned b=0;b<16;++b) {snap_count[b]=banks[b]->num_samples;
        for(unsigned s=0;s<snap_count[b];++s)snapshot[b][s]=*banks[b]->sample[s].snd[0];}
}
static void same_as_snapshot(void) {
    for(unsigned b=0;b<16;++b) {
        assert(banks[b]->num_samples==snap_count[b]);
        for(unsigned s=0;s<snap_count[b];++s)
            assert(!memcmp(banks[b]->sample[s].snd[0],&snapshot[b][s],sizeof(SampleInfo)));
    }
}
static int load(unsigned b) {
    assert(metadata_load_begin(b,0));int r;uint32_t now=0;
    do r=metadata_load_step(now+=100);while(!r);
    return r;
}
int main(void) {
    // a set of 8 banks of 16 samples, slice counts varying
    for(unsigned b=0;b<8;++b)for(unsigned s=0;s<16;++s)sample(b,s,8+(b*16+s)%40,120+b);
    info[3][5].exists=false;  // a gap

    // 1. no index: scan the files, write the index
    metadata_index_enabled=true;
    opens=info_opens=0;assert(metadata_catalogue_scan());
    assert(info_opens==127&&metadata_index_stats.written==1&&index_exists);
    assert(index_size==16+127*32);
    take_snapshot();
    // 2. the index is read: one open, no .info opens, the same catalogue
    opens=info_opens=index_opens=0;assert(metadata_catalogue_scan());
    assert(info_opens==0&&index_opens==1&&opens==1&&metadata_index_stats.loaded==1);
    same_as_snapshot();
    // a bank loads from the index catalogue (sizes and checksums agree)
    assert(metadata_reserve());
    for(unsigned b=0;b<8;++b) {assert(load(b)==1);metadata_publish();assert(metadata_ready(b));
        SampleInfo *s=banks[b]->sample[0].snd[0];assert(s->slice_type[0]==1&&s->slice_type[2]==2);}
    // 3. a sample replaced (new date and size): rescanned and rewritten
    sample(2,7,20,140);info[2][7].date=9999;
    assert(metadata_catalogue_scan());assert(metadata_index_stats.written==2);
    assert(banks[2]->sample[7].snd[0]->bpm==140&&banks[2]->sample[7].snd[0]->slice_num==20);
    take_snapshot();
    assert(metadata_catalogue_scan());assert(metadata_index_stats.loaded==2);same_as_snapshot();
    // 4. a sample added in the gap and one removed
    sample(3,5,12,150);info[0][0].exists=false;
    assert(metadata_catalogue_scan());assert(metadata_index_stats.written==3);
    assert(banks[3]->num_samples==16&&banks[0]->num_samples==15);
    assert(metadata_filename_index(0,0)==1);
    take_snapshot();
    // 5. a damaged index is never trusted
    index_data[16+5*32+4]^=0x40;
    assert(metadata_catalogue_scan());assert(metadata_index_stats.written==4);same_as_snapshot();
    index_data[1]^=1;  // magic
    assert(metadata_catalogue_scan());assert(metadata_index_stats.written==5);same_as_snapshot();
    index_size-=32;    // truncated
    assert(metadata_catalogue_scan());assert(metadata_index_stats.written==6);same_as_snapshot();
    // 6. a failed write leaves no index behind
    fail_write=true;info[1][1].date++;
    assert(metadata_catalogue_scan());assert(!index_exists&&metadata_index_stats.written==6);
    fail_write=false;
    assert(metadata_catalogue_scan());assert(index_exists&&metadata_index_stats.written==7);
    // 7. power-on pass (0.24.0): a missing or damaged index is built, a sound
    // one is left alone, and the catalogue is left empty either way
    {
        bool built=true;unsigned w=metadata_index_stats.written;
        info_opens=0;assert(metadata_index_build_missing(&built));
        assert(!built&&info_opens==0&&metadata_index_stats.written==w);
        f_unlink("index.bin");
        assert(metadata_index_build_missing(&built));
        assert(built&&index_exists&&info_opens==127&&metadata_index_stats.written==w+1);
        for(unsigned b=0;b<16;++b)assert(!banks[b]->num_samples);
        index_size-=32;info_opens=0;
        assert(metadata_index_build_missing(&built));
        assert(built&&info_opens==127&&index_size==16+127*32u);
        assert(metadata_catalogue_scan());same_as_snapshot();
        assert(metadata_index_stats.written==w+2);
    }
    // 8. index off: the catalogue comes from the files and nothing is written
    metadata_index_enabled=false;index_exists=false;opens=info_opens=0;
    assert(metadata_catalogue_scan());assert(!index_exists&&info_opens==127);
    metadata_catalogue_destroy();assert(open_files==0);
    puts("sets index: build, read, staleness, damage, failed write, power-on pass and off passed");
    return 0;
}
