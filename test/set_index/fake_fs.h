// Fake FatFs for the sets tests: two sets of bank folders, the current
// one FAKE_CUR (test_next.c: `cur`; test_swap.c: from FatFs's cdir).
#ifndef FAKE_FS_H
#define FAKE_FS_H
// two sets of files; `cur` is the folder FatFs would have current
struct Info {uint8_t data[4096];unsigned size;bool exists;uint16_t date;};
static struct Set {
    struct Info info[16][16];
    uint8_t index_data[16 + 256 * 32];
    unsigned index_size;
    bool index_exists;
} sets[2], *cur __attribute__((unused)) = &sets[0];
#ifndef FAKE_CUR
#define FAKE_CUR cur
#endif
static unsigned ops, open_files;
static void put(uint8_t *d,unsigned pos,uint32_t x,unsigned n) {for(unsigned i=0;i<n;++i)d[pos+i]=x>>(i*8);}
static void sample(struct Set *t,unsigned b,unsigned s,unsigned slices,unsigned bpm) {
    struct Info *f=&t->info[b][s];memset(f,0,sizeof *f);f->exists=true;f->date=1000+b*16+s;
    uint8_t *d=f->data;
    put(d,0,slices*4096,4);put(d,4,bpm|(1u<<13)|(1u<<16),4);put(d,8,96,2);put(d,10,slices,1);
    for(unsigned i=0;i<slices;++i) {put(d,11+4*i,i*4096+bpm,4);put(d,11+4*slices+4*i,(i+1)*4096,4);d[11+8*slices+i]=i%4==0?1:i%4==2?2:0;}
    unsigned pos=11+9*slices;
    // kick markers: 3, or (0.25.0) 31, or 40 (more than the fork keeps: 31 are read)
    unsigned k=(b*16+s)%5==1?31:(b*16+s)%5==3?40:3;
    put(d,pos,k,2);put(d,pos+2,2,2);put(d,pos+4,1,2);pos+=6;
    for(unsigned i=0;i<k+3;++i) {put(d,pos,17+i+bpm,2);pos+=2;}
    f->size=pos;
}
FRESULT f_open(FIL *f,const char *path,unsigned flags) {
    ++ops;unsigned b,s;memset(f,0,sizeof *f);
    if(!strcmp(path,"index.bin")) {
        if(flags&FA_WRITE) {FAKE_CUR->index_exists=true;FAKE_CUR->index_size=0;*f=(FIL){.id=-1,.open=1,.write=1};++open_files;return FR_OK;}
        if(!FAKE_CUR->index_exists)return FR_NO_FILE;
        *f=(FIL){.id=-1,.open=1,.size=FAKE_CUR->index_size};++open_files;return FR_OK;
    }
    assert(sscanf(path,"bank%u/%u.0.wav.info",&b,&s)==2);assert(b&&b<=16&&s<16);--b;
    if(!FAKE_CUR->info[b][s].exists)return FR_NO_FILE;
    *f=(FIL){.id=b*16+s,.open=1,.size=FAKE_CUR->info[b][s].size};++open_files;return FR_OK;
}
FRESULT f_read(FIL *f,void *out,UINT n,UINT *got) {
    ++ops;assert(f->open&&!f->write&&n<=512);
    const uint8_t *d=f->id<0?FAKE_CUR->index_data:FAKE_CUR->info[f->id/16][f->id%16].data;
    unsigned size=f->id<0?FAKE_CUR->index_size:FAKE_CUR->info[f->id/16][f->id%16].size;
    *got=f->pos+n<=size?n:size-f->pos;memcpy(out,d+f->pos,*got);f->pos+=*got;return FR_OK;
}
FRESULT f_write(FIL *f,const void *in,UINT n,UINT *put) {
    assert(f->open&&f->write&&f->id<0);
    memcpy(FAKE_CUR->index_data+f->pos,in,n);f->pos+=n;FAKE_CUR->index_size=f->pos;*put=n;return FR_OK;
}
FRESULT f_close(FIL *f) {assert(f->open);f->open=0;--open_files;return FR_OK;}
FRESULT f_stat(const char *name,FILINFO *fi) {
    unsigned b,s;assert(sscanf(name,"bank%u/%u.0.wav",&b,&s)==2);
    fi->fsize=FAKE_CUR->info[b-1][s].size*4096u+100000;return FR_OK;
}
FRESULT f_unlink(const char *name) {assert(!strcmp(name,"index.bin"));FAKE_CUR->index_exists=false;FAKE_CUR->index_size=0;return FR_OK;}
FRESULT f_opendir(DIR *d,const char *name) {
    // "/sets": the two set folders among a file and a folder that is no set
    if(!strcmp(name,"/sets")) {*d=(DIR){.bank=-1,.next=0,.open=1};++open_files;return FR_OK;}
    ++ops;unsigned b;assert(sscanf(name,"bank%u",&b)==1);
    bool any=false;for(unsigned s=0;s<16;++s)any|=FAKE_CUR->info[b-1][s].exists;
    if(!any)return FR_NO_PATH;
    *d=(DIR){.bank=b-1,.next=0,.open=1};++open_files;return FR_OK;
}
FRESULT f_readdir(DIR *d,FILINFO *fi) {
    ++ops;assert(d->open);memset(fi,0,sizeof *fi);
    if(d->bank<0) {
        static const char *names[]={"001","notes.txt","002","old",""};
        static const uint8_t attr[]={AM_DIR,0,AM_DIR,AM_DIR,0};
        if(d->next<5) {snprintf(fi->fname,sizeof fi->fname,"%s",names[d->next]);fi->fattrib=attr[d->next];++d->next;}
        return FR_OK;
    }
    while(d->next<32) {
        unsigned s=d->next/2,wav=d->next%2==0;++d->next;
        struct Info *f=&FAKE_CUR->info[d->bank][s];if(!f->exists)continue;
        snprintf(fi->fname,sizeof fi->fname,wav?"%u.0.wav":"%u.0.wav.info",s);
        fi->fsize=wav?f->size*4096u+100000:f->size;fi->fdate=f->date;fi->ftime=7;return FR_OK;
    }
    return FR_OK;
}
FRESULT f_closedir(DIR *d) {assert(d->open);d->open=0;--open_files;return FR_OK;}

#endif
