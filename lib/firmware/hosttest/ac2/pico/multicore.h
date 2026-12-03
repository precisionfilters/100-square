// ac2 host-test stand-in for pico/multicore.h. The host never starts a second
// thread: tests and the virtual board call the core 1 sampler (ac_scan)
// themselves, interleaved with the core 0 loop.
#ifndef AC2_STUB_MULTICORE_H
#define AC2_STUB_MULTICORE_H
void multicore_launch_core1(void (*entry)(void));
#endif
