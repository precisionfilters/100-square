// Virtual level8: the real firmware, its RS485 port on TCP (default 5024).
// A simulated tank: the liquid rises from empty to full and back over about
// 2 minutes. Probes 1-4 see fresh water (swing about 2800 counts), probes
// 5-8 antifreeze (about 900), dry probes about 20. Probe 6 is "dirty": it
// reads wet from 40 to 60 s into each cycle even when dry, so the
// probe-order fault shows up too.
#define main fw_main
#include "main.c"
#undef main
#define send mb_rtu_send
#include "modbus_rtu.c"
#undef send
#include "vboard_bus.c"
#include <math.h>

void gpio_put(uint p, bool v) { pins[p] = v; }
void adc_init(void) {}
void adc_gpio_init(unsigned g) { (void)g; }
void adc_select_input(unsigned i) { (void)i; }

static int swing[8];
uint16_t adc_read(void) {
    int y = pins[MUX_S0] | pins[MUX_S1] << 1 | pins[MUX_S2] << 2;
    int probe = 0;
    for (int i = 0; i < 8; i++)
        if (PROBE_MUX[i] == y) probe = i;
    int s = swing[probe];
    int v = 2048 + (pins[DRIVE_PIN] ? s / 2 : -s / 2) + (rand() % 21 - 10);
    return (uint16_t)(v < 0 ? 0 : v > 4095 ? 4095 : v);
}

static repeating_timer_t *tmr;
static uint64_t tmr_next;
bool add_repeating_timer_us(int64_t d, repeating_timer_callback_t cb, void *ud, repeating_timer_t *out) {
    out->delay_us = d;
    out->callback = cb;
    out->user_data = ud;
    tmr = out;
    tmr_next = T_us + (uint64_t)(d < 0 ? -d : d);
    return true;
}
bool cancel_repeating_timer(repeating_timer_t *t) {
    if (tmr == t) tmr = NULL;
    return true;
}

static void vb_board_tick(void) {
    double t = fmod(T_us / 1e6, 120.0);                  // seconds into the fill cycle
    double level = t < 60 ? t / 60 * 8.5 : (120 - t) / 60 * 8.5;
    for (int i = 0; i < 8; i++) {
        bool wet = level > i + 0.5 || (i == 5 && t > 40 && t < 60);
        swing[i] = wet ? (i < 4 ? 2800 : 900) : 20;
    }
    // run the drive timer in simulated real time, one tick at a time
    uint64_t now = T_us;
    int guard = 0;
    while (tmr && tmr_next <= now && guard++ < 100) {
        uint64_t period = (uint64_t)(tmr->delay_us < 0 ? -tmr->delay_us : tmr->delay_us);
        T_us = tmr_next;
        tmr_next += period;
        if (!tmr->callback(tmr)) tmr = NULL;
    }
    if (tmr && tmr_next <= now) tmr_next = now;           // fell far behind: skip ahead
    T_us = now;
}
int main(int argc, char **argv) {
    vb_start(argc > 1 ? atoi(argv[1]) : 5024);
    return fw_main();
}
