// Virtual io16: the real firmware, its RS485 port on TCP (default 5021).
// Loopback for testing: IN n follows OUT n (n = 1-7), as if each output
// were wired to the input with the same number.
#define main fw_main
#include "main.c"
#undef main
#define send mb_rtu_send        // modbus_rtu.c has a static send(); winsock has one too
#include "modbus_rtu.c"
#undef send
#include "vboard_bus.c"

void gpio_put(uint p, bool v) { pins[p] = v; }
static void vb_board_tick(void) {
    for (int i = 0; i < N_IN; i++) pins[IN_PINS[i]] = pins[OUT_PINS[i]];
}
int main(int argc, char **argv) {
    vb_start(argc > 1 ? atoi(argv[1]) : 5021);
    return fw_main();
}
