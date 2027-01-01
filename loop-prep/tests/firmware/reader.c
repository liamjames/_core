// Opens a card folder with the firmware's own metadata code (lib/bank_metadata.c)
// and says what it accepted. Usage: reader CARD_FOLDER
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "bank_metadata.c"
static char root[2048];
static char *at(char *out, const char *p) { snprintf(out, 4096, "%s/%s", root, p); return out; }
FRESULT f_open(FIL *f, const char *p, unsigned fl) {
  (void)fl; char b[4096]; struct stat s;
  if (stat(at(b, p), &s)) return FR_NO_FILE;
  f->h = fopen(b, "rb"); f->size = (size_t)s.st_size; return f->h ? FR_OK : FR_DISK_ERR;
}
FRESULT f_read(FIL *f, void *o, UINT n, UINT *got) { *got = (UINT)fread(o, 1, n, f->h); return FR_OK; }
FRESULT f_close(FIL *f) { return fclose(f->h) ? FR_DISK_ERR : FR_OK; }
FRESULT f_stat(const char *p, FILINFO *i) { char b[4096]; struct stat s; if (stat(at(b, p), &s)) return FR_NO_FILE; i->fsize = (size_t)s.st_size; return FR_OK; }
int main(int c, char **v) {
  if (c < 2) return 2;
  snprintf(root, sizeof root, "%s", v[1]);
  bool ok = metadata_catalogue_scan();
  printf("{\"ok\":%s,\"rejected\":%u,\"error\":%u,\"banks\":{", ok ? "true" : "false", metadata_status.rejected_files, metadata_status.last_error);
  for (int b = 0, n = 0; b < 16; b++) if (banks[b] && banks[b]->num_samples) {
    metadata_reserve(); bool loaded = metadata_load_begin((unsigned)b, 0); int r = loaded ? 0 : -1; uint32_t t = 0;
    while (!r) r = metadata_load_step(++t);
    printf("%s\"%d\":{\"loops\":%u,\"detail_bytes\":%zu,\"loads\":%s}", n++ ? "," : "", b + 1, banks[b]->num_samples, banks[b]->detail_bytes, r == 1 ? "true" : "false");
    metadata_load_cancel();
  }
  puts("}}"); return 0;
}
