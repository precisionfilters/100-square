// Virtual dc3: the real firmware, its RS485 port on TCP (default 5027), with
// three emulated INA228s (ina228_sim.c):
//   CH1  a 12.8 V battery feed: a 4 A load with a 9 A pulse every 20 s for 2 s
//   CH2  a solar charger into the battery: 0-6 A in a 2-minute "cloud" cycle,
//        flowing OUT to IN (reads negative)
//   CH3  idle at 12.8 V, 0 A
#define main fw_main
#include "main.c"
#undef main
#define send mb_rtu_send
#include "modbus_rtu.c"
#undef send
#include "vboard_bus.c"
#include <math.h>

void gpio_put(uint p, bool v) { pins[p] = v; }
void gpio_set_function(uint p, int f) { (void)p; (void)f; }
uint64_t time_us_64(void) { return T_us; }

#include "ina228_sim.c"

static void vb_board_tick(void) {
    static bool started;
    if (!started) {
        for (int k = 0; k < 3; k++) ina_power_up(k);
        pins[22] = 1;
        started = true;
    }
    double t = T_us / 1e6;
    double i1 = fmod(t, 20.0) < 2.0 ? 9.0 : 4.0;
    double i2 = -3.0 - 3.0 * sin(2 * 3.14159265358979 * t / 120.0);
    double v = 12.8 + 0.02 * (-i2) - 0.01 * i1;
    ina[0].bus_v = v; ina[0].shunt_uv = i1 * 5000.0;
    ina[1].bus_v = v; ina[1].shunt_uv = i2 * 5000.0;
    ina[2].bus_v = v; ina[2].shunt_uv = 0.0;
    ina_tick();
}

int main(int argc, char **argv) {
    vb_board_tick();
    vb_start(argc > 1 ? atoi(argv[1]) : 5027);
    return fw_main();
}
