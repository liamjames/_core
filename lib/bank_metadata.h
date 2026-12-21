// Copyright 2026 Zack Scholl, GPLv3.0
#ifndef BANK_METADATA_H
#define BANK_METADATA_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sampleinfo.h"
#ifndef FILE_VARIATIONS
#define FILE_VARIATIONS 2
#endif
typedef struct Sample { SampleInfo *snd[FILE_VARIATIONS]; } Sample;
typedef struct SampleList {
    uint16_t num_samples, valid_slots;
    Sample *sample; // knob ordinals, in ascending physical filename order
    size_t detail_bytes;
} SampleList;
extern SampleList *banks[16];

enum MetadataError {
    META_OK, META_IO, META_TRUNCATED, META_FORMAT, META_RANGE,
    META_MEMORY, META_CHANGED, META_TIMEOUT, META_CANCELLED, META_AUDIO
};
// Independent SWD symbol. The existing diagnostic mailbox layout is unchanged.
typedef struct {
    uint32_t resident_bank, loading_bank, generation, arena_capacity, arena_used;
    uint32_t minimum_free_heap, transition_us, maximum_transition_us;
    uint32_t rollbacks, last_error, state, rejected_files;
} MetadataStatus;
extern volatile MetadataStatus metadata_status;

bool metadata_catalogue_scan(void);
#ifdef INCLUDE_ECTOCORE
// Ectocore fork, sample sets (docs/fork/SETS.md): with the index on, the
// scan first reads `index.bin` in the current directory (one per set) and
// trusts it while the bank folders' listing (names, sizes, dates) is
// unchanged; otherwise it scans the .info files and rewrites the index.
extern bool metadata_index_enabled;
typedef struct {
    uint32_t loaded, written, listing_us, read_us, scan_us, records;
} MetadataIndexStats;
extern MetadataIndexStats metadata_index_stats;
bool metadata_index_build_missing(bool *built);
// 0.23.0: the next set's catalogue, read in the background (see the notes
// in lib/bank_metadata.c and lib/fork_sets.h).
enum MetadataNextState {
    NX_IDLE, NX_LIST_OPEN, NX_LIST_READ, NX_HEADER_OPEN, NX_HEADER_READ,
    NX_NEED_BLOCK, NX_RECORDS, NX_NEED_PRELOAD, NX_INFO_OPEN, NX_INFO_READ,
    NX_INFO_CLOSE, NX_READY, NX_FAILED, NX_CANCELLED
};
bool metadata_next_start(void);         // control core, reader idle
int metadata_next_step(void);           // filesystem owner: one file operation
unsigned metadata_next_state(void);
unsigned metadata_next_error(void);
unsigned metadata_next_first_bank(void);
size_t metadata_next_need(void);        // bytes wanted in a NEED state
void metadata_next_give(void *block);   // control core: that allocation
void metadata_next_cancel(void);        // control core
void metadata_next_reset(void);         // control core: READY/FAILED/CANCELLED -> IDLE
bool metadata_next_publish(const SampleInfo *playing, unsigned *ghost);
void metadata_next_free_old(void);
bool metadata_arena_fit(void);
bool metadata_bg_begin(unsigned bank, uint32_t now);
bool metadata_bg_publish(void);
// 0.27.0: gap-free bank changes (lib/fork_set_swap.h)
bool metadata_next_start_sample(unsigned bank, unsigned sample);  // control core
bool metadata_next_publish_sample(void);  // control core, audio core parked
void metadata_commit_sample(unsigned bank);  // control core, audio core parked
void metadata_free_sample_preload(void);  // control core, after the bg publish
bool metadata_sample_preloaded(void);
#endif
void metadata_catalogue_destroy(void);
bool metadata_reserve(void);
bool metadata_ready(unsigned bank);
unsigned metadata_generation(void);
uint8_t metadata_filename_index(unsigned bank, unsigned ordinal);
int metadata_ordinal(unsigned bank, unsigned filename_index);
bool metadata_selection_valid(unsigned bank, unsigned sample);
// Called only with exclusive filesystem/audio ownership. No allocation in load.
bool metadata_load_begin(unsigned bank, uint32_t now);
// Exactly zero/one file operation, with reads bounded to 512 bytes.
// Returns 0 while pending, 1 complete (unpublished), -1 on error.
int metadata_load_step(uint32_t now);
void metadata_load_cancel(void); // one close at most; discards staged views
void metadata_publish(void);     // no IO; publish only a complete bank
#endif
