// ui2 host test: ../stubs/hardware/clocks.h with an include guard (ui2's
// main.c and modbus_rtu.c both include it in one translation unit)
#ifndef UI2_STUB_CLOCKS_H
#define UI2_STUB_CLOCKS_H
#include <stdint.h>
enum { clk_sys = 5 };
uint32_t clock_get_hz(int);
#endif
