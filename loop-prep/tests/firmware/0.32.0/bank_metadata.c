// Copyright 2026 Zack Scholl, GPLv3.0
#include "bank_metadata.h"
#include "ff.h"
#include <limits.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

SampleList *banks[16];
static SampleList catalogue[16];
static uint8_t *arena;
static size_t capacity, used;
static _Atomic unsigned resident = 16, generation;
#ifdef INCLUDE_ECTOCORE
// 0.27.0, gap-free bank changes (lib/fork_set_swap.h): a second bank that
// counts as ready while it has only one sample's details (`one_preload`),
// from the swap on beat 1 until the audio core has switched to it.
static _Atomic unsigned resident2 = 16;
static uint8_t *one_preload;
#endif
volatile MetadataStatus metadata_status = {.resident_bank=16,.loading_bank=16,
                                           .minimum_free_heap=UINT32_MAX};
// All scratch is fixed size and shared between the boot scan and foreground
// loader. No sample-sized stack arrays and no retained scan slice arrays.
static struct Parser {
    SampleInfo info;
    uint32_t pos, length, hash, word;
    uint32_t starts[255];
    uint16_t counts[3];
    uint8_t header[11];
    unsigned lane, entry;
    SampleInfo *view;
    bool bad;
} parser;
static uint8_t scratch[512];
static FIL file;
static bool opened;
static struct {
    unsigned bank, sample, stage;
    uint32_t started;
    bool failed, active;
#ifdef INCLUDE_ECTOCORE
    bool background;  // metadata_bg_begin: the bank keeps playing (0.23.0)
#endif
    SampleInfo views[16];
} loader;
#ifdef INCLUDE_ECTOCORE
// A catalogue read from a set's index in the background is one allocation
// (lib/bank_metadata.c, metadata_next_*), with the first sample's details
// in a second one; the boot scan's catalogue is one allocation per bank.
static void *catalogue_block, *catalogue_preload;
static size_t next_capacity;  // the arena the published catalogue needs
#endif
static SampleInfo scanned[16];

static size_t aligned(size_t n) { return (n+sizeof(void*)-1)&~(sizeof(void*)-1); }
static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static void error(unsigned e) { metadata_status.last_error=e; }
static void clear_details(SampleInfo *s) {
    s->slice_start=NULL;s->slice_stop=NULL;s->slice_type=NULL;s->transients=NULL;
}
static void invalidate(void) {
    atomic_store_explicit(&resident,16,memory_order_release);
#ifdef INCLUDE_ECTOCORE
    atomic_store_explicit(&resident2,16,memory_order_release);
#endif
    metadata_status.resident_bank=16;
    for(unsigned b=0;b<16;++b)for(unsigned s=0;s<catalogue[b].num_samples;++s)
        clear_details(catalogue[b].sample[s].snd[0]);
#ifdef INCLUDE_ECTOCORE
    // nothing points at a bank change's preloaded details any more (the
    // callers hold the audio core out of the details, or it is not running)
    free(one_preload);one_preload=NULL;
#endif
    used=0;metadata_status.arena_used=0;
}
bool metadata_ready(unsigned bank) {
#ifdef INCLUDE_ECTOCORE
    if(bank<16 && atomic_load_explicit(&resident2,memory_order_acquire)==bank)return true;
#endif
    return bank<16 && atomic_load_explicit(&resident,memory_order_acquire)==bank;
}
unsigned metadata_generation(void) {return atomic_load_explicit(&generation,memory_order_acquire);}
bool metadata_selection_valid(unsigned b,unsigned s) {
    return b<16 && banks[b] && s<banks[b]->num_samples;
}
uint8_t metadata_filename_index(unsigned b,unsigned s) {
    return metadata_selection_valid(b,s)?banks[b]->sample[s].snd[0]->filename_index:0;
}
int metadata_ordinal(unsigned b,unsigned slot) {
    if(b>=16||!banks[b])return -1;
    for(unsigned s=0;s<banks[b]->num_samples;++s)
        if(metadata_filename_index(b,s)==slot)return (int)s;
    return -1;
}
static void path(char *p,unsigned b,unsigned slot) {
    snprintf(p,32,"bank%u/%u.0.wav.info",b+1,slot);
}
static void parser_begin(uint32_t length,SampleInfo *view) {
    memset(&parser,0,sizeof parser);
    parser.length=length;parser.hash=2166136261u;parser.view=view;
}
static bool header(void) {
    SampleInfo *s=&parser.info;
    s->size=le32(parser.header);uint32_t f=le32(parser.header+4);
    s->bpm=f&511;s->play_mode=(f>>9)&7;s->one_shot=(f>>12)&1;
    s->tempo_match=(f>>13)&1;s->oversampling=(f>>14)&1;s->num_channels=(f>>15)&1;
    s->version=(f>>16)&127;s->reserved=f>>23;
    unsigned splice=parser.header[8]|parser.header[9]<<8;
    s->splice_trigger=splice&32767;s->splice_variable=splice>>15;
    s->slice_num=parser.header[10];
    if(!s->size||s->size>INT32_MAX||!s->slice_num||s->version>1||
       s->splice_trigger<2||s->play_mode>4) {error(META_FORMAT);return false;}
    if(s->bpm<30)s->bpm=30;
    if(s->bpm>300)s->bpm=300;
    uint32_t min=11+9u*s->slice_num+(s->version?6:0);
    if(parser.length<min) {error(META_TRUNCATED);return false;}
    if(parser.view && (s->slice_num!=parser.view->slice_num ||
                       s->version!=parser.view->version)) {error(META_CHANGED);return false;}
    return true;
}
static bool feed(const uint8_t *p,unsigned n) {
    SampleInfo *s=&parser.info,*v=parser.view;
    for(unsigned k=0;k<n;++k) {
        uint8_t byte=p[k];unsigned pos=parser.pos++;
        parser.hash=(parser.hash^byte)*16777619u;
        if(pos<11) {
            parser.header[pos]=byte;
            if(pos==10&&!header())return false;
            continue;
        }
        pos-=11;unsigned count=s->slice_num;
        if(pos<count*8) {
            parser.word|=(uint32_t)byte<<((pos%4)*8);
            if(pos%4==3) {
                unsigned i=(pos/4)%count;uint32_t x=parser.word;parser.word=0;
                if(x>s->size) {error(META_RANGE);return false;}
                if(pos<count*4) {
                    parser.starts[i]=x;
                    if(v)v->slice_start[i]=(int32_t)x;
                } else {
                    if(x<=parser.starts[i]) {error(META_RANGE);return false;}
                    if(v)v->slice_stop[i]=(int32_t)x;
                }
            }
        } else if(pos<count*9) {
            if(v)v->slice_type[pos-count*8]=(int8_t)byte;
        } else {
            pos-=count*9;
            if(!s->version) {error(META_FORMAT);return false;}
            if(pos<6) {
                parser.counts[pos/2]|=(uint16_t)byte<<((pos%2)*8);
                if(pos==5) {
                    uint32_t expected=17+9u*count;
                    for(unsigned i=0;i<3;++i)expected+=2u*parser.counts[i];
                    if(expected!=parser.length) {error(META_TRUNCATED);return false;}
                    s->transient_num_1=parser.counts[0]>SAMPLEINFO_TRANSIENTS_MAX?SAMPLEINFO_TRANSIENTS_MAX:parser.counts[0];
                    s->transient_num_2=parser.counts[1]>SAMPLEINFO_TRANSIENTS_MAX?SAMPLEINFO_TRANSIENTS_MAX:parser.counts[1];
                    s->transient_num_3=parser.counts[2]>SAMPLEINFO_TRANSIENTS_MAX?SAMPLEINFO_TRANSIENTS_MAX:parser.counts[2];
                    if(v&&(s->transient_num_1!=v->transient_num_1||
                           s->transient_num_2!=v->transient_num_2||
                           s->transient_num_3!=v->transient_num_3)) {
                        error(META_CHANGED);return false;
                    }
                }
            } else {
                while(parser.lane<3 && parser.entry>=parser.counts[parser.lane]) {
                    ++parser.lane;parser.entry=0;
                }
                if(parser.lane>=3) {error(META_FORMAT);return false;}
                parser.word|=(uint32_t)byte<<(((pos-6)%2)*8);
                if((pos-6)%2) {
                    // Consume ALL on-disk values, retain only the first 16.
                    if(v&&parser.entry<SAMPLEINFO_TRANSIENTS_MAX)v->transients[parser.lane][parser.entry]=(uint16_t)parser.word;
                    parser.word=0;++parser.entry;
                }
            }
        }
    }
    return true;
}
static bool finish(void) {
    SampleInfo *s=&parser.info;
    if(parser.pos!=parser.length||parser.pos<11||!s->slice_num) {error(META_TRUNCATED);return false;}
    if(!s->version&&parser.length!=11+9u*s->slice_num) {error(META_FORMAT);return false;}
    s->metadata_bytes=parser.length;s->metadata_checksum=parser.hash;
    size_t bytes=aligned(s->slice_num*4u)*2+aligned(s->slice_num);
    if(s->version)bytes+=aligned(3*sizeof(uint16_t*))+aligned(2u*s->transient_num_1)+
        aligned(2u*s->transient_num_2)+aligned(2u*s->transient_num_3);
    s->detail_bytes=bytes;
    return true;
}
void metadata_catalogue_destroy(void) {
    metadata_load_cancel();invalidate();free(arena);arena=NULL;capacity=0;
    for(unsigned b=0;b<16;++b) {
#ifdef INCLUDE_ECTOCORE
        if(!catalogue_block)
#endif
        free(catalogue[b].sample);
        memset(&catalogue[b],0,sizeof catalogue[b]);
        banks[b]=&catalogue[b];
    }
#ifdef INCLUDE_ECTOCORE
    free(catalogue_block);free(catalogue_preload);
    catalogue_block=catalogue_preload=NULL;next_capacity=0;
#endif
    metadata_status.arena_capacity=0;
}
#ifdef INCLUDE_ECTOCORE
static bool metadata_scan_files(void);
static bool index_try(void);
#endif
bool metadata_catalogue_scan(void) {
#ifdef INCLUDE_ECTOCORE
    if(metadata_index_enabled)return index_try();
#endif
#ifdef INCLUDE_ECTOCORE
    return metadata_scan_files();
}
static bool metadata_scan_files(void) {
#endif
    metadata_catalogue_destroy();bool ok=true;
    for(unsigned b=0;b<16;++b) {
        unsigned count=0;uint16_t slots=0;size_t bytes=0;
        for(unsigned slot=0;slot<16;++slot) {
            char name[32];path(name,b,slot);
            FRESULT r=f_open(&file,name,FA_READ);
            if(r==FR_NO_FILE||r==FR_NO_PATH)continue;
            if(r!=FR_OK) {error(META_IO);++metadata_status.rejected_files;continue;}
            bool valid=f_size(&file)<=UINT32_MAX;
            parser_begin((uint32_t)f_size(&file),NULL);
            while(valid&&parser.pos<parser.length) {
                UINT n=parser.length-parser.pos;if(n>512)n=512;
                UINT got=0;r=f_read(&file,scratch,n,&got);
                if(r!=FR_OK||got!=n) {error(r?META_IO:META_TRUNCATED);valid=false;}
                else valid=feed(scratch,n);
            }
            valid=valid&&finish();
            if(f_close(&file)!=FR_OK) {valid=false;error(META_IO);}
            // Metadata size excludes the padded audio wrapper. It must at least
            // fit in the physical file. Variant files keep the existing format.
            if(valid) {
                snprintf(name,sizeof name,"bank%u/%u.0.wav",b+1,slot);
                FILINFO info;r=f_stat(name,&info);
                valid=r==FR_OK && info.fsize>=parser.info.size+44u;
                if(!valid)error(META_RANGE);
            }
            if(!valid) {++metadata_status.rejected_files;continue;}
            scanned[count]=parser.info;scanned[count].filename_index=slot;
            bytes+=scanned[count].detail_bytes;slots|=1u<<slot;++count;
        }
        SampleList *list=&catalogue[b];
        if(!count)continue;
        // One allocation per bank; entries and mutable settings survive reloads.
        size_t offset=aligned(count*sizeof(Sample));
        list->sample=calloc(1,offset+count*sizeof(SampleInfo));
        if(!list->sample) {ok=false;error(META_MEMORY);break;}
        SampleInfo *infos=(SampleInfo*)((uint8_t*)list->sample+offset);
        for(unsigned s=0;s<count;++s) {
            infos[s]=scanned[s];list->sample[s].snd[0]=&infos[s];
        }
        list->num_samples=count;list->valid_slots=slots;list->detail_bytes=bytes;
        if(bytes>capacity)capacity=bytes;
    }
    if(!ok)metadata_catalogue_destroy();
    return ok;
}
bool metadata_reserve(void) {
    if(arena)return true;
    if(!capacity) {error(META_MEMORY);return false;}
    arena=malloc(capacity);
    if(!arena) {error(META_MEMORY);return false;}
    metadata_status.arena_capacity=capacity;return true;
}
static void *take(size_t n) {
    n=aligned(n);if(n>capacity-used)return NULL;
    void *p=arena+used;used+=n;return p;
}
bool metadata_load_begin(unsigned bank,uint32_t now) {
    if(opened||!metadata_selection_valid(bank,0)) {error(META_FORMAT);return false;}
    if(!arena) {error(META_MEMORY);return false;}
    invalidate();memset(&loader,0,sizeof loader);loader.bank=bank;loader.started=now;loader.active=true;
    metadata_status.loading_bank=bank;
    for(unsigned i=0;i<banks[bank]->num_samples;++i) {
        SampleInfo *v=&loader.views[i];*v=*banks[bank]->sample[i].snd[0];
        if(v->detail_bytes>capacity-used) {error(META_MEMORY);return false;}
        v->slice_start=take(4u*v->slice_num);v->slice_stop=take(4u*v->slice_num);
        v->slice_type=take(v->slice_num);
        if(v->version) {
            v->transients=take(3*sizeof(uint16_t*));
            v->transients[0]=take(2u*v->transient_num_1);
            v->transients[1]=take(2u*v->transient_num_2);
            v->transients[2]=take(2u*v->transient_num_3);
        }
    }
    return true;
}
int metadata_load_step(uint32_t now) {
    if(!loader.active||loader.failed)return -1;
    uint32_t limit=2000000u;
#ifdef INCLUDE_ECTOCORE
    // a background load steps only in the audio core's spare time
    if(loader.background)limit=30000000u;
#endif
    if((uint32_t)(now-loader.started)>limit) {error(META_TIMEOUT);loader.failed=true;return -1;}
    if(loader.sample>=banks[loader.bank]->num_samples)return 1;
    SampleInfo *v=&loader.views[loader.sample];
    FRESULT r;
    if(loader.stage==0) {
        char name[32];path(name,loader.bank,v->filename_index);
        r=f_open(&file,name,FA_READ);
        if(r!=FR_OK) {error(META_IO);loader.failed=true;return -1;}
        opened=true;
        if(f_size(&file)!=v->metadata_bytes) {error(META_CHANGED);loader.failed=true;return -1;}
        parser_begin(v->metadata_bytes,v);loader.stage=1;
    } else if(loader.stage==1) {
        UINT n=parser.length-parser.pos;if(n>512)n=512;UINT got=0;
        r=f_read(&file,scratch,n,&got);
        if(r!=FR_OK||got!=n) {error(r?META_IO:META_TRUNCATED);loader.failed=true;return -1;}
        if(!feed(scratch,n)) {loader.failed=true;return -1;}
        if(parser.pos==parser.length) {
            if(!finish()||parser.hash!=v->metadata_checksum||parser.info.detail_bytes!=v->detail_bytes) {
                error(META_CHANGED);loader.failed=true;return -1;
            }
            loader.stage=2;
        }
    } else {
        r=f_close(&file);opened=false;
        if(r!=FR_OK) {error(META_IO);loader.failed=true;return -1;}
        ++loader.sample;loader.stage=0;
    }
    return 0;
}
void metadata_load_cancel(void) {
    if(opened) {f_close(&file);opened=false;}
    memset(&loader,0,sizeof loader);metadata_status.loading_bank=16;
}
void metadata_publish(void) {
    if(!loader.active||loader.failed||opened||loader.sample!=banks[loader.bank]->num_samples)return;
    loader.active=false;
    for(unsigned i=0;i<loader.sample;++i) {
        SampleInfo *to=banks[loader.bank]->sample[i].snd[0],*from=&loader.views[i];
        to->slice_start=from->slice_start;to->slice_stop=from->slice_stop;
        to->slice_type=from->slice_type;to->transients=from->transients;
    }
    unsigned g=atomic_load_explicit(&generation,memory_order_relaxed)+1;
    atomic_store_explicit(&generation,g,memory_order_release);
    atomic_store_explicit(&resident,loader.bank,memory_order_release);
    metadata_status.resident_bank=loader.bank;metadata_status.generation=g;
    metadata_status.arena_used=used;metadata_status.loading_bank=16;
}

#ifdef INCLUDE_ECTOCORE
// ---- Ectocore fork: one catalogue index per sample set (SETS.md) ----
// index.bin: a 16-byte header (magic, listing fingerprint, record count,
// record checksum), then one 32-byte record per sample, sorted by bank and
// slot. 128 samples (one set of 8 full banks) is 4,112 bytes.
bool metadata_index_enabled=false;
MetadataIndexStats metadata_index_stats;
// "ESI2" since 0.25.0 (up to 31 transients a lane): an "ESI1" index from 0.24.0
// recorded counts capped at 16, so it is rebuilt at power-on like a damaged one.
#define INDEX_MAGIC 0x32495345u  /* "ESI2" */
#define INDEX_NAME "index.bin"
#define INDEX_RECORD 32u
#ifndef METADATA_NOW_US
#include "pico/time.h"
#define METADATA_NOW_US() time_us_32()
#endif
static DIR index_dir;
static FILINFO index_info;
static void put32(uint8_t *p,uint32_t x) {p[0]=x;p[1]=x>>8;p[2]=x>>16;p[3]=x>>24;}
static uint32_t fnv(uint32_t h,const uint8_t *p,unsigned n) {
    while(n--)h=(h^*p++)*16777619u;
    return h;
}
// A fingerprint of the bank folders' listings: every entry's name, size,
// date and time. A sample copied, replaced or removed changes it.
static uint32_t listing_bank(uint32_t h,unsigned b) {
    uint8_t mark[2]={0xB0,(uint8_t)b};return fnv(h,mark,2);
}
static uint32_t listing_entry(uint32_t h,const FILINFO *fi) {
    uint8_t meta[12];put32(meta,(uint32_t)fi->fsize);
    put32(meta+4,(uint32_t)((uint64_t)fi->fsize>>32));
    meta[8]=fi->fdate;meta[9]=fi->fdate>>8;
    meta[10]=fi->ftime;meta[11]=fi->ftime>>8;
    h=fnv(h,(const uint8_t*)fi->fname,strlen(fi->fname)+1);
    return fnv(h,meta,12);
}
static bool index_listing(uint32_t *out) {
    uint32_t h=2166136261u;
    for(unsigned b=1;b<=16;++b) {
        char name[8];snprintf(name,sizeof name,"bank%u",b);
        h=listing_bank(h,b);
        FRESULT r=f_opendir(&index_dir,name);
        if(r==FR_NO_PATH||r==FR_NO_FILE)continue;
        if(r!=FR_OK)return false;
        for(;;) {
            r=f_readdir(&index_dir,&index_info);
            if(r!=FR_OK) {f_closedir(&index_dir);return false;}
            if(!index_info.fname[0])break;
            h=listing_entry(h,&index_info);
        }
        if(f_closedir(&index_dir)!=FR_OK)return false;
    }
    *out=h;return true;
}
static void index_encode(uint8_t *r,unsigned b,const SampleInfo *s) {
    memset(r,0,INDEX_RECORD);
    r[0]=b;r[1]=s->filename_index;r[2]=s->slice_num;
    put32(r+4,s->size);
    put32(r+8,(uint32_t)s->bpm|(uint32_t)s->play_mode<<9|(uint32_t)s->one_shot<<12|
        (uint32_t)s->tempo_match<<13|(uint32_t)s->oversampling<<14|
        (uint32_t)s->num_channels<<15|(uint32_t)s->version<<16|(uint32_t)s->reserved<<23);
    unsigned splice=s->splice_trigger|(unsigned)s->splice_variable<<15;
    r[12]=splice;r[13]=splice>>8;
    r[14]=s->transient_num_1;r[15]=s->transient_num_2;r[16]=s->transient_num_3;
    put32(r+20,s->metadata_bytes);put32(r+24,s->metadata_checksum);put32(r+28,s->detail_bytes);
}
static bool index_decode(const uint8_t *r,SampleInfo *s) {
    memset(s,0,sizeof *s);
    s->filename_index=r[1];s->slice_num=r[2];s->size=le32(r+4);
    uint32_t f=le32(r+8);
    s->bpm=f&511;s->play_mode=(f>>9)&7;s->one_shot=(f>>12)&1;
    s->tempo_match=(f>>13)&1;s->oversampling=(f>>14)&1;s->num_channels=(f>>15)&1;
    s->version=(f>>16)&127;s->reserved=f>>23;
    unsigned splice=r[12]|r[13]<<8;
    s->splice_trigger=splice&32767;s->splice_variable=splice>>15;
    s->transient_num_1=r[14];s->transient_num_2=r[15];s->transient_num_3=r[16];
    s->metadata_bytes=le32(r+20);s->metadata_checksum=le32(r+24);s->detail_bytes=le32(r+28);
    return r[0]<16&&r[1]<16&&s->slice_num&&s->size&&s->version<=1&&
        r[14]<=SAMPLEINFO_TRANSIENTS_MAX&&r[15]<=SAMPLEINFO_TRANSIENTS_MAX&&
        r[16]<=SAMPLEINFO_TRANSIENTS_MAX&&s->detail_bytes&&s->metadata_bytes>=11;
}
// one bank's catalogue list from scanned[0..count), as the file scan does
static bool index_commit(unsigned b,unsigned count,uint16_t slots,size_t bytes) {
    SampleList *list=&catalogue[b];
    size_t offset=aligned(count*sizeof(Sample));
    list->sample=calloc(1,offset+count*sizeof(SampleInfo));
    if(!list->sample) {error(META_MEMORY);return false;}
    SampleInfo *infos=(SampleInfo*)((uint8_t*)list->sample+offset);
    for(unsigned s=0;s<count;++s) {
        infos[s]=scanned[s];list->sample[s].snd[0]=&infos[s];
    }
    list->num_samples=count;list->valid_slots=slots;list->detail_bytes=bytes;
    if(bytes>capacity)capacity=bytes;
    return true;
}
static bool index_read(uint32_t listing) {
    if(f_open(&file,INDEX_NAME,FA_READ)!=FR_OK)return false;
    bool ok=false;UINT got=0;
    if(f_read(&file,scratch,16,&got)!=FR_OK||got!=16)goto done;
    uint32_t count=le32(scratch+8),sum=le32(scratch+12);
    if(le32(scratch)!=INDEX_MAGIC||le32(scratch+4)!=listing||count>256||
       f_size(&file)!=16+count*INDEX_RECORD)goto done;
    uint32_t h=2166136261u;int bank=-1;unsigned n=0;uint16_t slots=0;size_t bytes=0;
    for(uint32_t done_records=0;done_records<count;) {
        unsigned chunk=count-done_records;if(chunk>512/INDEX_RECORD)chunk=512/INDEX_RECORD;
        if(f_read(&file,scratch,chunk*INDEX_RECORD,&got)!=FR_OK||got!=chunk*INDEX_RECORD)goto done;
        h=fnv(h,scratch,got);
        for(unsigned k=0;k<chunk;++k) {
            const uint8_t *r=scratch+k*INDEX_RECORD;SampleInfo s;
            if(!index_decode(r,&s))goto done;
            if((int)r[0]!=bank) {
                if((int)r[0]<bank)goto done;
                if(bank>=0&&!index_commit(bank,n,slots,bytes))goto done;
                bank=r[0];n=0;slots=0;bytes=0;
            } else if(slots>>r[1])goto done;  // slots ascend within a bank
            scanned[n++]=s;slots|=1u<<r[1];bytes+=s.detail_bytes;
        }
        done_records+=chunk;
    }
    if(h!=sum)goto done;
    if(bank>=0&&!index_commit(bank,n,slots,bytes))goto done;
    metadata_index_stats.records=count;ok=true;
done:
    if(f_close(&file)!=FR_OK)ok=false;
    return ok;
}
static void index_write(uint32_t listing) {
    uint32_t count=0,h=2166136261u;uint8_t r[INDEX_RECORD];
    for(unsigned b=0;b<16;++b)for(unsigned s=0;s<catalogue[b].num_samples;++s) {
        index_encode(r,b,catalogue[b].sample[s].snd[0]);h=fnv(h,r,INDEX_RECORD);++count;
    }
    if(f_open(&file,INDEX_NAME,FA_WRITE|FA_CREATE_ALWAYS)!=FR_OK)return;
    put32(scratch,INDEX_MAGIC);put32(scratch+4,listing);put32(scratch+8,count);put32(scratch+12,h);
    UINT put=0;bool ok=f_write(&file,scratch,16,&put)==FR_OK&&put==16;
    unsigned fill=0;
    for(unsigned b=0;ok&&b<16;++b)for(unsigned s=0;ok&&s<catalogue[b].num_samples;++s) {
        index_encode(scratch+fill,b,catalogue[b].sample[s].snd[0]);fill+=INDEX_RECORD;
        if(fill==512) {ok=f_write(&file,scratch,fill,&put)==FR_OK&&put==fill;fill=0;}
    }
    if(ok&&fill)ok=f_write(&file,scratch,fill,&put)==FR_OK&&put==fill;
    if(f_close(&file)!=FR_OK)ok=false;
    if(!ok) {f_unlink(INDEX_NAME);return;}  // a half-written index is never trusted
    metadata_index_stats.written++;metadata_index_stats.records=count;
}
static bool index_try(void) {
    uint32_t t0=METADATA_NOW_US(),listing=0;
    bool have=index_listing(&listing);
    uint32_t t1=METADATA_NOW_US();metadata_index_stats.listing_us=t1-t0;
    metadata_catalogue_destroy();
    if(have&&index_read(listing)) {
        metadata_index_stats.read_us=METADATA_NOW_US()-t1;metadata_index_stats.scan_us=0;
        metadata_index_stats.loaded++;return true;
    }
    metadata_catalogue_destroy();
    bool ok=metadata_scan_files();
    metadata_index_stats.scan_us=METADATA_NOW_US()-t1;
    if(ok&&have)index_write(listing);
    return ok;
}

// Power-on (0.24.0): give the current folder's set an index if it has none,
// so its first CC 90 visit can take the gap-free path. A file with a sound
// header is trusted here; whether it still matches the samples is checked
// when the set is read (its listing fingerprint), as before. Leaves the
// catalogue empty. Returns false only when the set could not be indexed.
bool metadata_index_build_missing(bool *built) {
    *built=false;
    if(f_open(&file,INDEX_NAME,FA_READ)==FR_OK) {
        UINT got=0;
        bool sound=f_read(&file,scratch,16,&got)==FR_OK&&got==16&&
            le32(scratch)==INDEX_MAGIC&&le32(scratch+8)<=256&&
            f_size(&file)==16+le32(scratch+8)*INDEX_RECORD;
        f_close(&file);
        if(sound)return true;
    }
    uint32_t listing=0;
    if(!index_listing(&listing))return false;
    metadata_catalogue_destroy();
    unsigned written=metadata_index_stats.written;
    bool ok=metadata_scan_files();
    if(ok)index_write(listing);
    metadata_catalogue_destroy();
    *built=metadata_index_stats.written!=written;
    return *built;
}

// ---- Ectocore fork: the next set's catalogue, read while the current set
// plays (0.23.0, SETS.md step 2) ----
// The reader runs on the filesystem owner (the audio core, in the time a
// block leaves over), one file operation per step, with the next set's
// folder made current around each step (lib/fork_sets.h). It checks the
// set's bank listing against index.bin as metadata_catalogue_scan does,
// reads the index into one block, and reads the first sample's details
// (bank 1 sample 1 of the set) into a second, small block. Both blocks are
// allocated by the control core (metadata_next_need/give), never by the
// audio core. A set without a valid index fails the reader; the caller then
// takes the slower path that scans the set and writes its index.
static struct {
    volatile uint8_t state;
    volatile bool cancel;
    bool dir_open, file_open;
    bool one;  // 0.27.0: one sample of the playing set (metadata_next_start_sample)
    uint8_t bank, b0, error, s0;
    uint32_t listing, count, sum, hash, done;
    int cur;
    unsigned n, shift;
    uint16_t slots;
    size_t bytes, cap, need;
    uint8_t *block, *preload;
    Sample *samples;
    SampleInfo *infos;
    SampleList lists[16];
    SampleInfo view;  // the first sample, details in preload
} next;
static size_t next_layout(uint32_t count) {
    return aligned((count+1)*sizeof(Sample))+(count+1)*sizeof(SampleInfo);
}
// the detail arrays of `v` (counts already set), laid out from *p
static void carve(SampleInfo *v,uint8_t **p) {
#define CARVE(field,n) do{v->field=(void*)*p;*p+=aligned(n);}while(0)
    CARVE(slice_start,4u*v->slice_num);CARVE(slice_stop,4u*v->slice_num);
    CARVE(slice_type,v->slice_num);
    if(v->version) {
        CARVE(transients,3*sizeof(uint16_t*));
        v->transients[0]=(uint16_t*)*p;*p+=aligned(2u*v->transient_num_1);
        v->transients[1]=(uint16_t*)*p;*p+=aligned(2u*v->transient_num_2);
        v->transients[2]=(uint16_t*)*p;*p+=aligned(2u*v->transient_num_3);
    }
#undef CARVE
}
unsigned metadata_next_state(void) {return next.state;}
unsigned metadata_next_error(void) {return next.error;}
unsigned metadata_next_first_bank(void) {return next.b0;}
bool metadata_next_start(void) {
    if(next.state!=NX_IDLE||loader.active||opened)return false;
    memset(&next,0,sizeof next);next.cur=-1;next.hash=2166136261u;next.bank=1;
    next.state=NX_LIST_OPEN;return true;
}
static void next_close(void) {
    if(next.dir_open) {f_closedir(&index_dir);next.dir_open=false;}
    if(next.file_open) {f_close(&file);next.file_open=false;}
}
static int next_fail(unsigned e) {
    next_close();next.error=e;error(e);next.state=NX_FAILED;return NX_FAILED;
}
static void next_bank_done(void) {
    if(next.cur<0)return;
    SampleList *l=&next.lists[next.cur];
    l->num_samples=next.n;l->valid_slots=next.slots;l->detail_bytes=next.bytes;
    if(next.bytes>next.cap)next.cap=next.bytes;
    if(!next.shift) {
        // the first bank: one more entry after its samples, for the sample
        // the old set is playing until the swap (metadata_next_publish)
        unsigned g=next.n;next.samples[g].snd[0]=&next.infos[g];next.shift=1;
    }
}
int metadata_next_step(void) {
    unsigned state=next.state;
    atomic_thread_fence(memory_order_acquire);
    if(next.cancel && state!=NX_IDLE && state<NX_READY) {
        next_close();next.state=NX_CANCELLED;return NX_CANCELLED;
    }
    FRESULT r;UINT got=0;
    switch(state) {
    case NX_LIST_OPEN: {
        if(next.bank>16) {next.listing=next.hash;next.state=NX_HEADER_OPEN;break;}
        char name[8];snprintf(name,sizeof name,"bank%u",next.bank);
        next.hash=listing_bank(next.hash,next.bank);
        r=f_opendir(&index_dir,name);
        if(r==FR_NO_PATH||r==FR_NO_FILE) {++next.bank;break;}
        if(r!=FR_OK)return next_fail(META_IO);
        next.dir_open=true;next.state=NX_LIST_READ;break;
    }
    case NX_LIST_READ:
        r=f_readdir(&index_dir,&index_info);
        if(r!=FR_OK)return next_fail(META_IO);
        if(index_info.fname[0]) {next.hash=listing_entry(next.hash,&index_info);break;}
        next.dir_open=false;
        if(f_closedir(&index_dir)!=FR_OK)return next_fail(META_IO);
        ++next.bank;next.state=NX_LIST_OPEN;break;
    case NX_HEADER_OPEN:
        if(f_open(&file,INDEX_NAME,FA_READ)!=FR_OK)return next_fail(META_CHANGED);
        next.file_open=true;next.state=NX_HEADER_READ;break;
    case NX_HEADER_READ:
        if(f_read(&file,scratch,16,&got)!=FR_OK||got!=16)return next_fail(META_IO);
        next.count=le32(scratch+8);next.sum=le32(scratch+12);
        if(le32(scratch)!=INDEX_MAGIC||le32(scratch+4)!=next.listing||!next.count||
           next.count>256||f_size(&file)!=16+next.count*INDEX_RECORD)return next_fail(META_CHANGED);
        next.need=next_layout(next.count);next.state=NX_NEED_BLOCK;break;
    case NX_RECORDS: {
        unsigned chunk=next.count-next.done;if(chunk>512/INDEX_RECORD)chunk=512/INDEX_RECORD;
        if(f_read(&file,scratch,chunk*INDEX_RECORD,&got)!=FR_OK||got!=chunk*INDEX_RECORD)
            return next_fail(META_IO);
        next.hash=fnv(next.hash,scratch,got);
        for(unsigned k=0;k<chunk;++k) {
            const uint8_t *rec=scratch+k*INDEX_RECORD;
            unsigned i=next.done+k+next.shift;SampleInfo s;
            if(!index_decode(rec,&s))return next_fail(META_FORMAT);
            if((int)rec[0]!=next.cur) {
                if((int)rec[0]<next.cur)return next_fail(META_FORMAT);
                next_bank_done();i=next.done+k+next.shift;
                if(next.cur<0)next.b0=rec[0];
                next.cur=rec[0];next.n=0;next.slots=0;next.bytes=0;
                next.lists[next.cur].sample=&next.samples[i];
            } else if(next.slots>>rec[1])return next_fail(META_FORMAT);
            next.infos[i]=s;next.samples[i].snd[0]=&next.infos[i];
            ++next.n;next.slots|=1u<<rec[1];next.bytes+=s.detail_bytes;
        }
        next.done+=chunk;
        if(next.done<next.count)break;
        next_bank_done();
        next.file_open=false;
        if(f_close(&file)!=FR_OK)return next_fail(META_IO);
        if(next.hash!=next.sum)return next_fail(META_CHANGED);
        next.view=next.infos[0];  // the first bank's first sample
        next.need=next.view.detail_bytes;next.state=NX_NEED_PRELOAD;break;
    }
    case NX_INFO_OPEN: {
        char name[32];path(name,next.b0,next.view.filename_index);
        if(f_open(&file,name,FA_READ)!=FR_OK)return next_fail(META_IO);
        next.file_open=true;
        if(f_size(&file)!=next.view.metadata_bytes)return next_fail(META_CHANGED);
        uint8_t *p=next.preload;carve(&next.view,&p);
        parser_begin(next.view.metadata_bytes,&next.view);next.state=NX_INFO_READ;break;
    }
    case NX_INFO_READ: {
        UINT n=parser.length-parser.pos;if(n>512)n=512;
        r=f_read(&file,scratch,n,&got);
        if(r!=FR_OK||got!=n)return next_fail(r?META_IO:META_TRUNCATED);
        if(!feed(scratch,n))return next_fail(META_CHANGED);
        if(parser.pos<parser.length)break;
        if(!finish()||parser.hash!=next.view.metadata_checksum||
           parser.info.detail_bytes!=next.view.detail_bytes)return next_fail(META_CHANGED);
        next.state=NX_INFO_CLOSE;break;
    }
    case NX_INFO_CLOSE:
        next.file_open=false;
        if(f_close(&file)!=FR_OK)return next_fail(META_IO);
        next.state=NX_READY;break;
    default: break;
    }
    return next.state;
}
size_t metadata_next_need(void) {
    if(next.cancel)return 0;
    return next.state==NX_NEED_BLOCK||next.state==NX_NEED_PRELOAD?next.need:0;
}
// Control core, in a NEED state (the owner does not step then, unless a
// cancel is asked, and a give never follows a cancel). A failed allocation
// is handed over as NULL and cancels the reader at the owner's next step.
void metadata_next_give(void *p) {
    if(next.state==NX_NEED_BLOCK) {
        if(!p) {next.error=META_MEMORY;next.cancel=true;return;}
        memset(p,0,next.need);next.block=p;
        next.samples=(Sample*)p;
        next.infos=(SampleInfo*)((uint8_t*)p+aligned((next.count+1)*sizeof(Sample)));
        next.hash=2166136261u;
        atomic_thread_fence(memory_order_release);next.state=NX_RECORDS;
    } else if(next.state==NX_NEED_PRELOAD) {
        if(!p) {next.error=META_MEMORY;next.cancel=true;return;}
        next.preload=p;
        atomic_thread_fence(memory_order_release);next.state=NX_INFO_OPEN;
    }
}
// Control core: the owner closes the reader's files at its next step
// (also while it waits for memory) and the state becomes CANCELLED.
void metadata_next_cancel(void) {
    if(next.state==NX_IDLE||next.state>=NX_READY)return;
    next.cancel=true;
}
void metadata_next_reset(void) {
    if(next.state!=NX_READY&&next.state!=NX_FAILED&&next.state!=NX_CANCELLED)return;
    free(next.block);free(next.preload);
    unsigned e=next.error;memset(&next,0,sizeof next);next.error=e;
}
// The swap, on the control core while the audio core waits at the start of
// a block. No file operations. `playing` (the old set's sample) is copied
// into the first bank's spare entry, *ghost, so the block that follows can
// fade it out while the new set's first sample starts. The old catalogue
// is freed by metadata_next_free_old() once nothing can reach it.
static void *old_block,*old_preload,*old_lists[16];
bool metadata_next_publish(const SampleInfo *playing,unsigned *ghost) {
    if(next.state!=NX_READY)return false;
    atomic_thread_fence(memory_order_acquire);
    old_block=catalogue_block;old_preload=catalogue_preload;
    for(unsigned b=0;b<16;++b)old_lists[b]=catalogue_block?NULL:catalogue[b].sample;
    unsigned b0=next.b0,n0=next.lists[b0].num_samples;
    *next.lists[b0].sample[n0].snd[0]=*playing;
    SampleInfo *first=next.lists[b0].sample[0].snd[0];
    first->slice_start=next.view.slice_start;first->slice_stop=next.view.slice_stop;
    first->slice_type=next.view.slice_type;first->transients=next.view.transients;
    for(unsigned b=0;b<16;++b) {catalogue[b]=next.lists[b];banks[b]=&catalogue[b];}
    catalogue_block=next.block;catalogue_preload=next.preload;next_capacity=next.cap;
    unsigned g=atomic_load_explicit(&generation,memory_order_relaxed)+1;
    atomic_store_explicit(&generation,g,memory_order_release);
    atomic_store_explicit(&resident,b0,memory_order_release);
    metadata_status.resident_bank=b0;metadata_status.generation=g;
    memset(&next,0,sizeof next);
    *ghost=n0;return true;
}

// ---- Ectocore fork: gap-free bank changes (0.27.0) ----
// A CC 89/90 change to another bank of the playing set: the reader above,
// started at its last stage, reads only the new sample's details (its .info
// file, with the playing set's folder current) into the small block. On
// beat 1 the swap (control core, audio core parked) points that sample's
// catalogue entry at the block and makes its bank ready as well as the
// playing one; the block then switches as on a step. Once it has, the
// control core commits the bank with the audio core parked (the old bank's
// details go), the audio core loads the rest of it into the arena in the
// background (metadata_bg_*), as after a set change, and the block is freed.
bool metadata_next_start_sample(unsigned bank,unsigned sample) {
    if(next.state!=NX_IDLE||loader.active||opened||one_preload||
       !metadata_selection_valid(bank,sample)||metadata_ready(bank))return false;
    SampleInfo v=*banks[bank]->sample[sample].snd[0];
    if(!v.detail_bytes||!v.slice_num)return false;
    memset(&next,0,sizeof next);next.cur=-1;next.one=true;
    next.b0=bank;next.s0=sample;next.view=v;clear_details(&next.view);
    next.need=v.detail_bytes;
    atomic_thread_fence(memory_order_release);
    next.state=NX_NEED_PRELOAD;return true;
}
// The swap, control core, audio core parked. False (nothing changed) if
// the read sample is no longer that catalogue entry.
bool metadata_next_publish_sample(void) {
    if(next.state!=NX_READY||!next.one)return false;
    atomic_thread_fence(memory_order_acquire);
    unsigned b=next.b0,s=next.s0;
    if(!metadata_selection_valid(b,s)||metadata_ready(b))return false;
    SampleInfo *to=banks[b]->sample[s].snd[0];
    if(to->filename_index!=next.view.filename_index||
       to->metadata_checksum!=next.view.metadata_checksum)return false;
    to->slice_start=next.view.slice_start;to->slice_stop=next.view.slice_stop;
    to->slice_type=next.view.slice_type;to->transients=next.view.transients;
    one_preload=next.preload;
    unsigned g=atomic_load_explicit(&generation,memory_order_relaxed)+1;
    atomic_store_explicit(&generation,g,memory_order_release);
    atomic_store_explicit(&resident2,b,memory_order_release);
    metadata_status.generation=g;
    memset(&next,0,sizeof next);return true;
}
// Control core, audio core parked, once it plays the new bank: the old
// bank's details go (the arena is about to be reused), the new bank is the
// resident one, with only the preloaded sample's details until the
// background load publishes the rest.
void metadata_commit_sample(unsigned bank) {
    unsigned old=atomic_load_explicit(&resident,memory_order_relaxed);
    atomic_store_explicit(&resident,bank,memory_order_release);
    atomic_store_explicit(&resident2,16,memory_order_release);
    if(old<16&&old!=bank)for(unsigned s=0;s<catalogue[old].num_samples;++s)
        clear_details(catalogue[old].sample[s].snd[0]);
    unsigned g=atomic_load_explicit(&generation,memory_order_relaxed)+1;
    atomic_store_explicit(&generation,g,memory_order_release);
    metadata_status.resident_bank=bank;metadata_status.generation=g;
}
// Control core, after metadata_bg_publish (the entry points into the arena
// again): the preloaded block can go.
void metadata_free_sample_preload(void) {free(one_preload);one_preload=NULL;}
bool metadata_sample_preloaded(void) {return one_preload!=NULL;}
void metadata_next_free_old(void) {
    free(old_block);free(old_preload);old_block=old_preload=NULL;
    for(unsigned b=0;b<16;++b) {free(old_lists[b]);old_lists[b]=NULL;}
}
// After the swap, once the old sample is gone: an arena big enough for the
// new set's largest bank (control core; the arena holds nothing then).
bool metadata_arena_fit(void) {
    used=0;metadata_status.arena_used=0;
    if(arena&&next_capacity<=capacity)return true;
    free(arena);arena=NULL;capacity=0;metadata_status.arena_capacity=0;
    if(!next_capacity) {error(META_MEMORY);return false;}
    arena=malloc(next_capacity);
    if(!arena) {error(META_MEMORY);return false;}
    capacity=next_capacity;metadata_status.arena_capacity=capacity;return true;
}
// The rest of the playing bank, loaded while it plays: the views are laid
// out in the arena as metadata_load_begin does, but nothing is invalidated,
// so the playing sample keeps its details until metadata_bg_publish().
bool metadata_bg_begin(unsigned bank,uint32_t now) {
    if(opened||loader.active||!metadata_selection_valid(bank,0)||!arena) {error(META_FORMAT);return false;}
    used=0;memset(&loader,0,sizeof loader);loader.bank=bank;loader.started=now;
    loader.active=true;loader.background=true;metadata_status.loading_bank=bank;
    for(unsigned i=0;i<banks[bank]->num_samples;++i) {
        SampleInfo *v=&loader.views[i];*v=*banks[bank]->sample[i].snd[0];
        if(v->detail_bytes>capacity-used) {error(META_MEMORY);loader.failed=true;return false;}
        uint8_t *p=arena+used;carve(v,&p);used=p-arena;
    }
    return true;
}
// Pointer stores only: each one is a word, and the playing sample's old and
// new arrays hold the same values, so a reader on either core sees either.
bool metadata_bg_publish(void) {
    if(!loader.active||!loader.background||loader.failed||opened||
       loader.sample!=banks[loader.bank]->num_samples||!metadata_ready(loader.bank))return false;
    for(unsigned i=0;i<loader.sample;++i) {
        SampleInfo *to=banks[loader.bank]->sample[i].snd[0],*from=&loader.views[i];
        to->slice_start=from->slice_start;to->slice_stop=from->slice_stop;
        to->slice_type=from->slice_type;to->transients=from->transients;
    }
    loader.active=false;loader.background=false;
    metadata_status.arena_used=used;metadata_status.loading_bank=16;
    return true;
}
#endif
