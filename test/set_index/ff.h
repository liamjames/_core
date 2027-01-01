// Host stub of the FatFs calls lib/bank_metadata.c uses (sets index test).
#ifndef TEST_SET_INDEX_FF_H
#define TEST_SET_INDEX_FF_H
#include <stdint.h>
#include <stddef.h>
typedef unsigned UINT;
typedef int FRESULT;
typedef uint64_t FSIZE_t;
enum {FR_OK,FR_DISK_ERR,FR_NO_FILE,FR_NO_PATH};
#define FA_READ 1
#define FA_WRITE 2
#define FA_CREATE_ALWAYS 8
typedef struct {int id,pos,open,write;size_t size;} FIL;
typedef struct {FSIZE_t fsize;uint16_t fdate,ftime;uint8_t fattrib;char fname[32];} FILINFO;
typedef struct {int bank,next,open;} DIR;
// for the swap test (test_swap.c): FatFs's current directory
typedef uint32_t DWORD;
#define FF_FS_EXFAT 0
typedef struct {DWORD cdir;} FATFS;
#define AM_DIR 0x10
#define f_size(f) ((f)->size)
FRESULT f_open(FIL*,const char*,unsigned);
FRESULT f_read(FIL*,void*,UINT,UINT*);
FRESULT f_write(FIL*,const void*,UINT,UINT*);
FRESULT f_close(FIL*);
FRESULT f_stat(const char*,FILINFO*);
FRESULT f_unlink(const char*);
FRESULT f_opendir(DIR*,const char*);
FRESULT f_readdir(DIR*,FILINFO*);
FRESULT f_closedir(DIR*);
FRESULT f_chdir(const char*);
#endif
