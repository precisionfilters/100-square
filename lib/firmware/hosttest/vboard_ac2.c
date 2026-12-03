// Virtual ac2: the real firmware, its RS485 port on TCP (default 5026).
// Emulated MCP3208 behind the board's analogue front end, and a simulated RV
// on 50 A shore power that varies slowly:
//   - line: 60 Hz +/-0.05 Hz, L1 ~121.5 V and L2 ~119 V (180 deg apart),
//     drifting +/-2 V over minutes and sagging 0.04 V per amp of load;
//   - L1: 3.5 A base load (PF 0.95), a 6 A converter / charger (PF 0.98), and
//     a 13.5 A air conditioner (PF 0.88 lagging), 4 min on / 2 min off;
//   - L2: 2 A base load, a 12 A water heater (resistive) 90 s on / 150 s off,
//     a 13 A microwave (PF 0.95) for 45 s every 5 minutes.
// The core 1 sampler runs inside each main-loop pass (vb_board_tick) on its
// own clock, which advances 30 us per conversion and catches up with real
// time, so the firmware sees ~4.7 kHz per channel as on the Pico.
#define main fw_main
#include "main.c"
#undef main
#define send mb_rtu_send
#include "modbus_rtu.c"
#undef send
#include "vboard_bus.c"
#include <math.h>

#define VB_PI 3.14159265358979323846

spi_inst_t *stub_spi1;
static uint64_t vb_core1_us;           // the sampler's clock
static uint64_t vb_phase_us;           // time the line phase was last advanced
static double vb_phase;                // line phase, radians
static uint32_t vb_lcg = 1;

void gpio_put(uint p, bool v) { pins[p] = v; }
void gpio_set_function(uint p, int f) { (void)p; (void)f; }
uint64_t time_us_64(void) { return T_us; }
void multicore_launch_core1(void (*entry)(void)) { (void)entry; vb_core1_us = vb_phase_us = T_us; }
uint spi_init(spi_inst_t *s, uint baud) { (void)s; return baud; }
void spi_set_format(spi_inst_t *s, uint bits, spi_cpol_t cpol, spi_cpha_t cpha, spi_order_t order) {
    (void)s; (void)bits; (void)cpol; (void)cpha; (void)order;
}

static double vb_rnd(void) {
    vb_lcg = vb_lcg * 1664525u + 1013904223u;
    return (vb_lcg >> 8) / 16777216.0;
}

typedef struct { double amps, pf; } load_t;     // pf < 0 never here: all lagging or resistive

// Sum of loads as a phasor: amplitude (A rms) and angle (rad, - = lagging).
static void vb_sum(const load_t *l, int n, double *amps, double *angle) {
    double re = 0, im = 0;
    for (int k = 0; k < n; k++) {
        double a = -acos(l[k].pf);
        re += l[k].amps * cos(a);
        im += l[k].amps * sin(a);
    }
    *amps = sqrt(re * re + im * im);
    *angle = atan2(im, re);
}

static void vb_line(double s, double v[2], double i[2], double ia[2]) {
    bool ac = fmod(s, 360.0) < 240.0;
    bool heater = fmod(s + 60.0, 240.0) < 90.0;
    bool micro = fmod(s, 300.0) >= 120.0 && fmod(s, 300.0) < 165.0;
    load_t l1[3] = {{3.5, 0.95}, {6.0, 0.98}, {ac ? 13.5 : 0.0, 0.88}};
    load_t l2[3] = {{2.0, 0.97}, {heater ? 12.0 : 0.0, 1.0}, {micro ? 13.0 : 0.0, 0.95}};
    vb_sum(l1, 3, &i[0], &ia[0]);
    vb_sum(l2, 3, &i[1], &ia[1]);
    v[0] = 121.5 + 2.0 * sin(2 * VB_PI * s / 300.0) - 0.04 * i[0];
    v[1] = 119.0 + 2.0 * sin(2 * VB_PI * s / 240.0 + 1.0) - 0.04 * i[1];
}

static double vb_volts(unsigned ch, uint64_t t_us) {
    double s = t_us / 1e6;
    if (t_us > vb_phase_us) {                       // the sampler's clock only moves forward
        double f = 60.0 + 0.05 * sin(2 * VB_PI * s / 97.0);
        vb_phase = fmod(vb_phase + 2 * VB_PI * f * (t_us - vb_phase_us) / 1e6, 2 * VB_PI);
        vb_phase_us = t_us;
    }
    double v[2], i[2], ia[2];
    vb_line(s, v, i, ia);
    if (ch <= 3) {
        int k = ch / 2;
        double vin = v[k] * sqrt(2.0) * sin(vb_phase + (k ? VB_PI : 0.0)) / 221.0;
        double off = k ? -0.0015 : 0.002;
        return ch % 2 == 0 ? 1.44 + off + vin : 1.44 - vin;
    }
    if (ch <= 5) {
        int k = ch - 4;
        double amps = i[k] * sqrt(2.0) * sin(vb_phase + (k ? VB_PI : 0.0) + ia[k] - atan(2 * VB_PI * 60.0 * 60e-6));
        return 1.252 + amps / 50.0 * 1.5 / 2.5;     // 50 A / 1 V CTs, 10k / 15k to VMID, 60 us lag
    }
    if (ch == 6) return 12.8 / 5.7;
    return 0.001;
}

int spi_write_read_blocking(spi_inst_t *s, const uint8_t *src, uint8_t *dst, size_t len) {
    (void)s;
    if (len != 3) return (int)len;
    unsigned ch = ((src[0] & 1u) << 2) | (src[1] >> 6);
    double c = floor(vb_volts(ch, T_us + 5) / 2.5 * 4096.0 + vb_rnd());   // VREF 2.500 V
    unsigned code = c < 0 ? 0 : c > 4095 ? 4095 : (unsigned)c;
    dst[0] = 0xFF;
    dst[1] = (uint8_t)(0xE0 | (code >> 8));
    dst[2] = (uint8_t)code;
    T_us += 30;                                     // one conversion at 1 MHz, with overhead
    return (int)len;
}

static void vb_board_tick(void) {
    uint64_t now = T_us;
    pins[DIAG_PINS[0]] = pins[DIAG_PINS[1]] = 1;    // both AMC3330s running (pull-ups)
    if (now - vb_core1_us > 200000) vb_core1_us = now - 1000;   // PC was busy: skip (the sampler restarts)
    T_us = vb_core1_us;
    while (T_us < now) ac_scan();
    vb_core1_us = T_us;
    T_us = now;
}

int main(int argc, char **argv) {
    vb_start(argc > 1 ? atoi(argv[1]) : 5026);
    return fw_main();
}
