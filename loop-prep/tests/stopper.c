// Loaded into an engine to stop it, or fill its disk, at the nth change to a file.
// STOP_AT=n: the process is gone before change n. FULL_AT=n: from change n on, writes say "no space".
// STOP_COUNT=path: writes how many changes there were.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
static long n; static long at, full; static int ready;
static void init(void) { if (ready) return; ready = 1; char *s = getenv("STOP_AT"), *f = getenv("FULL_AT"); at = s ? atol(s) : 0; full = f ? atol(f) : 0; }
static int step(int writes) { init(); __sync_add_and_fetch(&n, 1); if (at && n >= at) _exit(137); if (full && n >= full && writes) { errno = ENOSPC; return 1; } return 0; }
#define REAL(name) static __typeof__(&name) real; if (!real) real = (__typeof__(&name))dlsym(RTLD_NEXT, #name)
ssize_t write(int fd, const void *b, size_t c) { REAL(write); if (fd > 2 && step(1)) return -1; return real(fd, b, c); }
ssize_t pwrite64(int fd, const void *b, size_t c, off64_t o) { REAL(pwrite64); if (step(1)) return -1; return real(fd, b, c, o); }
int rename(const char *a, const char *b) { REAL(rename); step(0); return real(a, b); }
int renameat(int x, const char *a, int y, const char *b) { REAL(renameat); step(0); return real(x, a, y, b); }
int unlink(const char *a) { REAL(unlink); step(0); return real(a); }
int ftruncate64(int fd, off64_t l) { REAL(ftruncate64); if (step(1)) return -1; return real(fd, l); }
ssize_t copy_file_range(int a, off64_t *b, int c, off64_t *d, size_t e, unsigned f) { REAL(copy_file_range); if (step(1)) return -1; return real(a, b, c, d, e, f); }
ssize_t sendfile64(int a, int b, off64_t *c, size_t d) { REAL(sendfile64); if (step(1)) return -1; return real(a, b, c, d); }
ssize_t sendfile(int a, int b, off_t *c, size_t d) { return sendfile64(a, b, (off64_t *)c, d); }
static int opened(int flags) { return (flags & (O_TRUNC | O_CREAT)) && (flags & O_ACCMODE) != O_RDONLY; }
int open(const char *p, int f, ...) { REAL(open); va_list v; va_start(v, f); int m = va_arg(v, int); va_end(v); if (opened(f) && strncmp(p, "/dev", 4)) step(0); return real(p, f, m); }
int open64(const char *p, int f, ...) { REAL(open64); va_list v; va_start(v, f); int m = va_arg(v, int); va_end(v); if (opened(f) && strncmp(p, "/dev", 4)) step(0); return real(p, f, m); }
int openat64(int d, const char *p, int f, ...) { REAL(openat64); va_list v; va_start(v, f); int m = va_arg(v, int); va_end(v); if (opened(f)) step(0); return real(d, p, f, m); }
__attribute__((destructor)) static void done(void) { char *p = getenv("STOP_COUNT"); if (p) { at = full = 0; FILE *f = fopen(p, "w"); if (f) { fprintf(f, "%ld", n); fclose(f); } } }
