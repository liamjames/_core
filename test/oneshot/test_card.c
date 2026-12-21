// Ectocore fork: the firmware's own .info parser (lib/bank_metadata.c) reads
// a card written by dev/fork-oneshot/oneshot.py. Usage: test_card CARD and
// lines on stdin "bank slot channels one_shot" (bank and slot from 1) for
// each sample to check.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "ff.h"
#include "../../lib/bank_metadata.c"
FRESULT f_open(FIL *f,const char *path,unsigned flags) {
    (void)flags;struct stat st;
    if(stat(path,&st)) return FR_NO_FILE;
    f->fp=fopen(path,"rb");if(!f->fp)return FR_DISK_ERR;
    f->size=(size_t)st.st_size;return FR_OK;
}
FRESULT f_read(FIL *f,void *out,UINT n,UINT *got) {
    *got=(UINT)fread(out,1,n,f->fp);return ferror(f->fp)?FR_DISK_ERR:FR_OK;
}
FRESULT f_close(FIL *f) {fclose(f->fp);f->fp=NULL;return FR_OK;}
FRESULT f_stat(const char *name,FILINFO *info) {
    struct stat st;if(stat(name,&st))return FR_NO_FILE;info->fsize=(size_t)st.st_size;return FR_OK;
}
int main(int argc,char **argv) {
    assert(argc==2);assert(!chdir(argv[1]));
    assert(metadata_catalogue_scan());assert(metadata_reserve());
    assert(metadata_status.rejected_files==0);
    unsigned b,s,ch,one,checked=0;
    while(scanf("%u %u %u %u",&b,&s,&ch,&one)==4) {
        --b;--s;int ord=metadata_ordinal(b,s);
        if(ord<0){fprintf(stderr,"bank %u slot %u not in the catalogue\n",b+1,s+1);return 1;}
        assert(metadata_load_begin(b,0));int r;uint32_t now=0;
        do r=metadata_load_step(now+=100);while(!r);
        assert(r==1);metadata_publish();assert(metadata_ready(b));
        SampleInfo *i=banks[b]->sample[ord].snd[0];
        printf("bank %u slot %u: size %u, %u slice(s) %d-%d, one_shot %u, tempo_match %u, "
               "play_mode %u, bpm %u, splice %u, channels %u, version %u\n",
               b+1,s+1,i->size,i->slice_num,i->slice_start[0],i->slice_stop[0],i->one_shot,
               i->tempo_match,i->play_mode,i->bpm,i->splice_trigger,i->num_channels+1,i->version);
        assert(i->one_shot==one);assert((unsigned)i->num_channels+1==ch);
        if(one) {
            assert(i->slice_num==1&&i->slice_start[0]==0);
            assert(i->slice_stop[0]>0&&(uint32_t)i->slice_stop[0]<=i->size);
            assert((uint32_t)i->slice_stop[0]+4>i->size);
            assert(!i->tempo_match&&i->play_mode==1&&i->bpm==120&&i->splice_trigger==192);
        }
        ++checked;
    }
    metadata_catalogue_destroy();
    printf("firmware parser read %u sample(s) from the card\n",checked);
    return checked?0:1;
}
