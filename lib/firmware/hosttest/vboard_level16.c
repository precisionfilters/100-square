// Virtual level16: the real firmware, its RS485 port on TCP (default 5028).
// Four simulated tanks on the default grouping (probes 1-4, 5-8, 9-12,
// 13-16), each filling from empty to full and back at its own pace: tank 1
// fresh water every 2 minutes (swing about 2800 counts), tank 2 grey water
// every 3 minutes (about 2000), tank 3 black water every 4 minutes (about
// 1500), tank 4 antifreeze every 2.5 minutes (about 900); dry probes about
// 20. Probe 8 is "dirty": it reads wet from 20 to 45 s into each 3-minute
// cycle even when dry (tank 2 is then at 1-2 probes), so the probe-order
// fault shows up too.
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
static unsigned adc_ch;
void adc_select_input(unsigned i) { adc_ch = i; }

static int swing[16];
uint16_t adc_read(void) {
    int y = pins[MUX_S0] | pins[MUX_S1] << 1 | pins[MUX_S2] << 2;
    int bank = adc_ch == AIN2_INPUT ? 1 : 0;   // ADC0: U2, probes 1-8; ADC2: U3, probes 9-16
    int probe = bank * 8;
    for (int i = 0; i < 8; i++)
        if (PROBE_MUX[bank * 8 + i] == y) probe = bank * 8 + i;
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
    static const double PERIOD_S[4] = {120.0, 180.0, 240.0, 150.0};   // a fill-and-empty cycle
    static const int WET[4] = {2800, 2000, 1500, 900};
    double now_s = T_us / 1e6;
    for (int k = 0; k < 4; k++) {
        double t = fmod(now_s, PERIOD_S[k]), half = PERIOD_S[k] / 2;
        double level = t < half ? t / half * 4.5 : (PERIOD_S[k] - t) / half * 4.5;   // probes covered
        for (int i = 0; i < 4; i++) {
            int p = 4 * k + i;
            bool wet = level > i + 0.5 || (p == 7 && t > 20 && t < 45);
            swing[p] = wet ? WET[k] : 20;
        }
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
    vb_start(argc > 1 ? atoi(argv[1]) : 5028);
    return fw_main();
}
