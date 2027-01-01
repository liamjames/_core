// Ectocore fork: FatFs on real files, so lib/bank_metadata.c can scan a card
// that dev/fork-oneshot/oneshot.py wrote (test/oneshot).
#ifndef TEST_ONESHOT_FF_H
#define TEST_ONESHOT_FF_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
typedef unsigned UINT;
typedef int FRESULT;
enum {FR_OK,FR_DISK_ERR,FR_NO_FILE,FR_NO_PATH};
#define FA_READ 1
typedef struct {FILE *fp;size_t size;} FIL;
typedef struct {size_t fsize;} FILINFO;
#define f_size(f) ((f)->size)
FRESULT f_open(FIL*,const char*,unsigned);
FRESULT f_read(FIL*,void*,UINT,UINT*);
FRESULT f_close(FIL*);
FRESULT f_stat(const char*,FILINFO*);
#endif
