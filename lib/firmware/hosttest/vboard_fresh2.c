// Virtual fresh2: the real firmware, its RS485 port on TCP (default 5029),
// with the Pico's ADC and the SCL3300 emulated (fresh2_sim.c) and default
// settings:
//   GP28 S5V, the sensors' supply: 5.02 V, a few mV of ripple
//   GP26 fresh tank 1 (0-60 mbar, 0.5-4.5 V ratiometric sensor): a steady
//        fill from 10 to 120 mm of water and back down every 4 minutes
//   GP27 fresh tank 2, the same sensor: fills quickly from 25 to 105 mm in
//        the first 90 s of each 5-minute cycle, then drains slowly
//   GP22 pump running from 60 to 100 s into every 3 minutes
//   SCL3300  the RV parked on soft ground: pitch wandering about +-2.4 deg
//        (periods of 170 s and 47 s), roll about +-1.4 deg (230 s, 61 s), a
//        mg or two of noise, and a "driving" spell of 0.04 g vibration from
//        30 to 45 s into every 4 minutes, so moving and the fresh tanks' hold
//        (status bit 1, plus the 10 s still time) show up; temperature
//        drifting 19-25 C over 10 minutes.
// The sensors read about 0.3 mm of noise. With the default fill table
// (127 mm = 34.0 gal) the volumes and percentages follow the depths; the
// pitch and roll stay inside the 3.0 deg tilt limit, and the level panel's
// LEDs move between level, blinking and steady red as they wander.
#define main fw_main
#include "main.c"
#undef main
#define send mb_rtu_send
#include "modbus_rtu.c"
#undef send
#include "vboard_bus.c"
#include <math.h>

void gpio_put(uint p, bool v) { pins[p] = v; }

#include "fresh2_sim.c"

#define VB_PI 3.14159265358979323846

static double vb_noise(double amp) { return amp * (rand() / (double)RAND_MAX * 2.0 - 1.0); }

static double vb_wave(double t, double period_s, double phase) { return sin(2.0 * VB_PI * t / period_s + phase); }

// a triangle between lo and hi: up in the first part of the period, down after
static double vb_fill(double t, double period_s, double up_s, double lo, double hi) {
    double x = fmod(t, period_s);
    return x < up_s ? lo + (hi - lo) * x / up_s : hi - (hi - lo) * (x - up_s) / (period_s - up_s);
}

static void vb_board_tick(void) {
    static bool started;
    if (!started) {
        scl_power_on();
        started = true;
    }
    double t = T_us / 1e6;

    s5v = 5.02 + vb_noise(0.003);
    set_conn(2, s5v);
    set_head(0, vb_fill(t, 240.0, 120.0, 10.0, 120.0) + vb_noise(0.3));
    set_head(1, vb_fill(t, 300.0, 90.0, 25.0, 105.0) + vb_noise(0.3));

    pins[PUMP_PIN] = fmod(t, 180.0) >= 60.0 && fmod(t, 180.0) < 100.0;

    double pitch_deg = 1.9 * vb_wave(t, 170.0, 0.0) + 0.5 * vb_wave(t, 47.0, 1.3);
    double roll_deg = -1.1 * vb_wave(t, 230.0, 1.0) + 0.3 * vb_wave(t, 61.0, 0.4);
    set_tilt(pitch_deg, roll_deg);
    double d = fmod(t, 240.0);
    scl.vib = d >= 30.0 && d < 45.0 ? 0.04 : 0.002;
    scl.temp_c = 22.0 + 3.0 * vb_wave(t, 600.0, 0.0);
    // A Pico's loop comes round in microseconds; this one sleeps about 1-2 ms a
    // pass, so give the ADC a second chance each pass to keep 1000 rounds a second.
    ain_task((uint32_t)T_us);
}

int main(int argc, char **argv) {
    vb_board_tick();
    vb_start(argc > 1 ? atoi(argv[1]) : 5029);
    return fw_main();
}
