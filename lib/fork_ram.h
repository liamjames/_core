// Ectocore fork (0.25.2): FORK_RAM(f) keeps a function in RAM on the
// Ectocore only, so upstream files shared with the Zeptocore can move their
// hot audio-core code out of flash without changing Zeptocore builds.
// Each use costs its code size in heap (docs/fork/BUDGETS.md). pico.h (or
// the host engine's lib/core_engine/host.h) defines __not_in_flash_func
// before these headers; elsewhere the function stays where it is.
#ifndef FORK_RAM_H
#define FORK_RAM_H
#if defined(INCLUDE_ECTOCORE) && defined(__not_in_flash_func)
#define FORK_RAM(f) __not_in_flash_func(f)
#else
#define FORK_RAM(f) f
#endif
#endif
