// ac2 host test: ../../stubs/hardware/sync.h with an include guard, plus
// __dmb() (a no-op here: the host runs both "cores" in one thread).
#ifndef AC2_STUB_SYNC_H
#define AC2_STUB_SYNC_H
#include <stdint.h>
uint32_t save_and_disable_interrupts(void); void restore_interrupts(uint32_t);
static inline void __dmb(void) {}
#endif
