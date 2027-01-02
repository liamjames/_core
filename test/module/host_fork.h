// ---- Ectocore fork: no sets, no gap-free bank read here
static bool fork_set_partial; static uint8_t fsj_b0, fsj_s0;
#define CPU_REPORT(...)
static bool fork_swap_go;
static void fork_swap_park(void) {}
static void fork_set_background(uint32_t t) {(void)t;}
static void __dmb(void) {}
static void fork_set_beat1(void) {}
static bool fork_bank_beat1(void) {return false;}
static void fork_set_service(void) {}
static void fork_state_save_service(void) {}
static bool fork_set_wait_beat1(void) {return false;}
static const uint8_t gpio_mode_leds[4]={12,13,12,13};
typedef struct {uint64_t at; int32_t offset,bytes,phase; uint8_t head,bank,sample,cross,jumped,in,out,repeat; float vol; unsigned fx,hits; uint8_t mute,late,phrase;} HostRead;
static HostRead *host_reads; static unsigned host_reads_n;
static void host_log(int head,int32_t off,int32_t bytes,bool cross,bool jumped,bool in,bool out,bool rep,int32_t phase);
