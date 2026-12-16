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
    SampleInfo views[16];
} loader;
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
    metadata_status.resident_bank=16;
    for(unsigned b=0;b<16;++b)for(unsigned s=0;s<catalogue[b].num_samples;++s)
        clear_details(catalogue[b].sample[s].snd[0]);
    used=0;metadata_status.arena_used=0;
}
bool metadata_ready(unsigned bank) {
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
                    s->transient_num_1=parser.counts[0]>16?16:parser.counts[0];
                    s->transient_num_2=parser.counts[1]>16?16:parser.counts[1];
                    s->transient_num_3=parser.counts[2]>16?16:parser.counts[2];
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
                    if(v&&parser.entry<16)v->transients[parser.lane][parser.entry]=(uint16_t)parser.word;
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
        free(catalogue[b].sample);memset(&catalogue[b],0,sizeof catalogue[b]);
        banks[b]=&catalogue[b];
    }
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
    if((uint32_t)(now-loader.started)>2000000u) {error(META_TIMEOUT);loader.failed=true;return -1;}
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
#define INDEX_MAGIC 0x31495345u  /* "ESI1" */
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
static bool index_listing(uint32_t *out) {
    uint32_t h=2166136261u;
    for(unsigned b=1;b<=16;++b) {
        char name[8];snprintf(name,sizeof name,"bank%u",b);
        uint8_t mark[2]={0xB0,(uint8_t)b};h=fnv(h,mark,2);
        FRESULT r=f_opendir(&index_dir,name);
        if(r==FR_NO_PATH||r==FR_NO_FILE)continue;
        if(r!=FR_OK)return false;
        for(;;) {
            r=f_readdir(&index_dir,&index_info);
            if(r!=FR_OK) {f_closedir(&index_dir);return false;}
            if(!index_info.fname[0])break;
            uint8_t meta[12];put32(meta,(uint32_t)index_info.fsize);
            put32(meta+4,(uint32_t)((uint64_t)index_info.fsize>>32));
            meta[8]=index_info.fdate;meta[9]=index_info.fdate>>8;
            meta[10]=index_info.ftime;meta[11]=index_info.ftime>>8;
            h=fnv(h,(const uint8_t*)index_info.fname,strlen(index_info.fname)+1);
            h=fnv(h,meta,12);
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
        r[14]<=16&&r[15]<=16&&r[16]<=16&&s->detail_bytes&&s->metadata_bytes>=11;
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
#endif
