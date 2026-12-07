// Host test: level16 firmware 1.0 - probe drive on two 74HC4051s, channel
// mapping of both banks, threshold / hysteresis, slosh delay, grouping into 4
// tanks with per-tank levels, probe counts and probe-order faults, drive
// frequency, settings in flash, the Modbus register map, USB commands and the
// Pico's LED. Derived from tank5's probe tests (archive/tank5/hosttest/) and
// level8's (test_level8.c).
//
// Simulated here: the switch channel on GP13-15 picks a probe on each bank
// (U2 on ADC0, U3 on ADC2, tables from build_level16.py); it reads
// 2048 + DC offset +- swing/2 with the drive pin GP27, plus optional noise and
// 50 Hz hum, and rubbish (full scale) for the first samples after a switch.
// The drive timer callback is called directly, one tick per half drive cycle.
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// capture what the firmware prints (USB replies) while still showing it
static char cap[16384];
static size_t cap_n;
static int cap_printf(const char *fmt, ...);
#define printf cap_printf
#define main fw_main
#include "main.c"
#undef main
#undef printf
#include "modbus_rtu.c"
#include "sim_bus.c"

static int cap_printf(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    int n = vsnprintf(cap + cap_n, sizeof cap - cap_n, fmt, a);
    va_end(a);
    if (n > 0) cap_n = cap_n + (size_t)n < sizeof cap ? cap_n + (size_t)n : sizeof cap - 1;
    va_start(a, fmt);
    vprintf(fmt, a);
    va_end(a);
    return n;
}

void gpio_put(uint p, bool v) { pins[p] = v; }

// ---- probes: two 74HC4051s ---------------------------------------------------------
static const int U2_Y[8] = {5, 3, 7, 0, 1, 6, 2, 4};   // probes 1-8 on U2 (MUX_PIN_U2)
static const int U3_Y[8] = {4, 6, 7, 5, 3, 0, 1, 2};   // probes 9-16 on U3 (MUX_PIN, level8's)
static int swing[16];
static int dc_offset, noise, hum, garbage = 4;
static int adc_on, adc_pin_on[30], adc_ch = -1;
static int last_y = -1, since_switch;
static int y_dwell[8];           // ADC0 reads with the switches on Y0-Y7
static long samples[16];         // reads of each probe's node after settling
static uint32_t lcg = 12345;

void adc_init(void) { adc_on = 1; }
void adc_gpio_init(unsigned g) { adc_pin_on[g] = 1; }
void adc_select_input(unsigned i) { adc_ch = (int)i; }

static int probe_on(int bank, int y) {
    const int *t = bank ? U3_Y : U2_Y;
    for (int k = 0; k < 8; k++)
        if (t[k] == y) return bank * 8 + k;
    return -1;
}

// The RP2040's sample capacitor remembers the previous channel: the first
// read after adc_select_input changes the channel is a quarter the old
// channel's last value, and isn't counted in the statistics below (the
// firmware must throw it away).
static int adc_last_ch = -1;
static uint16_t adc_last_v;
static uint16_t adc_value(bool count);
uint16_t adc_read(void) {
    if (adc_ch != adc_last_ch) {
        adc_last_ch = adc_ch;
        return (uint16_t)((3 * adc_value(false) + adc_last_v) / 4);
    }
    adc_last_v = adc_value(true);
    return adc_last_v;
}

static uint16_t adc_value(bool count) {
    int pin = adc_ch == 0 ? 26 : adc_ch == 2 ? 28 : -1;
    if (!adc_on || pin < 0 || !adc_pin_on[pin]) return 0;
    int y = pins[13] | pins[14] << 1 | pins[15] << 2;
    if (count && adc_ch == 0) {
        if (y != last_y) {
            last_y = y;
            since_switch = 0;
        }
        since_switch++;
        y_dwell[y]++;
    }
    int p = probe_on(adc_ch == 2, y);
    bool hi = pins[27];
    int v;
    if (since_switch <= garbage) {
        v = hi ? 4095 : 0;                   // analog switch / node still settling
    } else {
        if (count) samples[p]++;
        int s = swing[p];
        v = 2048 + dc_offset + (hi ? (s + 1) / 2 : -(s / 2));
        if (noise) {
            lcg = lcg * 1103515245u + 12345u;
            v += (int)((lcg >> 16) % (uint32_t)(2 * noise + 1)) - noise;
        }
        if (hum) v += (int)lround(hum * sin(2.0 * 3.14159265358979 * 50.0 * T_us / 1e6));
    }
    return (uint16_t)(v < 0 ? 0 : v > 4095 ? 4095 : v);
}

// ---- drive timer ----------------------------------------------------------------------
static repeating_timer_t *tmr;
static repeating_timer_callback_t tmr_cb;
static int64_t tmr_delay;
static int tmr_adds, tmr_cancels;
static bool drive_low_at_add = true;

bool add_repeating_timer_us(int64_t d, repeating_timer_callback_t cb, void *ud, repeating_timer_t *out) {
    if (tmr_cb) check(false, "timer added twice without a cancel");
    if (pins[27]) drive_low_at_add = false;
    out->delay_us = d;
    out->alarm_id = 1;
    out->callback = cb;
    out->user_data = ud;
    tmr = out;
    tmr_cb = cb;
    tmr_delay = d;
    tmr_adds++;
    return true;
}

bool cancel_repeating_timer(repeating_timer_t *t) {
    if (t != tmr || !tmr_cb) return false;
    t->alarm_id = 0;
    tmr_cb = NULL;
    tmr_cancels++;
    return true;
}

// ---- running the firmware ----------------------------------------------------------------
// One timer tick (half a drive cycle) followed by a main-loop pass.
static void step(void) {
    if (tmr_cb) {
        T_us += (uint32_t)(tmr_delay < 0 ? -tmr_delay : tmr_delay);
        if (!tmr_cb(tmr)) check(false, "drive callback asked to stop");
    } else {
        T_us += 500;
    }
    board_poll();
}

static void run_ms(uint32_t ms) {
    uint32_t end = T_us + ms * 1000u;
    while ((int32_t)(T_us - end) < 0) step();
}

#define RUN_UNTIL(cond, max_ms)                                              \
    do {                                                                     \
        uint32_t end_ = T_us + (uint32_t)(max_ms) * 1000u;                   \
        while (!(cond) && (int32_t)(T_us - end_) < 0) step();                \
    } while (0)

// Wait until every probe in a tank has k new readings.
static void fresh(uint32_t k) {
    uint32_t start[16];
    for (int p = 0; p < 16; p++) start[p] = raw_count[p];
    uint32_t t0 = T_us;
    for (;;) {
        bool done = true;
        for (int p = 0; p < 16; p++)
            if (used(p) && raw_count[p] - start[p] < k) done = false;
        if (done) return;
        if (T_us - t0 > 60000000u) {
            check(false, "readings stopped");
            return;
        }
        step();
    }
}

static int count_toggles(int pin, uint32_t ms) {
    int n = 0;
    bool last = pins[pin];
    uint32_t end = T_us + ms * 1000u;
    while ((int32_t)(T_us - end) < 0) {
        step();
        if (pins[pin] != last) {
            n++;
            last = pins[pin];
        }
    }
    return n;
}

static int checks;
static void ok(bool c, const char *what) {
    checks++;
    check(c, what);              // sim_bus.c: prints pass / FAIL, counts fails
}
#define OKF(c, ...)                                         \
    do {                                                    \
        char m_[240];                                       \
        snprintf(m_, sizeof m_, __VA_ARGS__);               \
        ok((c), m_);                                        \
    } while (0)

// wet pattern as a bit mask (bit 0 = probe 1): those probes 3000, the rest 0
static void set_wet(uint16_t bits) {
    for (int p = 0; p < 16; p++) swing[p] = (bits >> p) & 1u ? 3000 : 0;
}

// ---- Modbus helpers ---------------------------------------------------------------------
// Read cnt items; returns cnt, or -exception code.
static int mb_read(uint8_t fc, uint16_t start, uint16_t cnt, uint16_t *out) {
    char label[48];
    snprintf(label, sizeof label, "FC%u read %u x%u", fc, start, cnt);
    uint8_t r[] = {1, fc, (uint8_t)(start >> 8), (uint8_t)start, (uint8_t)(cnt >> 8), (uint8_t)cnt};
    bus(label, r, 6);
    if (tx_n == 5 && txcap[1] == (fc | 0x80)) return -txcap[2];
    if (tx_n < 6 || txcap[1] != fc) return -100;
    for (int i = 0; i < cnt && out; i++)
        out[i] = fc <= 2 ? (uint16_t)((txcap[3 + i / 8] >> (i % 8)) & 1u)
                         : (uint16_t)(txcap[3 + 2 * i] << 8 | txcap[4 + 2 * i]);
    return cnt;
}

static uint16_t ir(uint16_t a) {
    uint16_t v = 0xDEAD;
    mb_read(4, a, 1, &v);
    return v;
}
static uint16_t hr(uint16_t a) {
    uint16_t v = 0xDEAD;
    mb_read(3, a, 1, &v);
    return v;
}

// FC6; returns 0 on an echo, else the exception code.
static int mb_write1(uint16_t a, uint16_t v) {
    char label[48];
    snprintf(label, sizeof label, "FC6 HR%u = %u", a, v);
    uint8_t r[] = {1, 6, (uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(v >> 8), (uint8_t)v};
    bus(label, r, 6);
    if (reply_is(r, 6)) return 0;
    if (tx_n == 5 && txcap[1] == 0x86) return txcap[2];
    return -1;
}

// FC16; returns 0 on a good reply, else the exception code.
static int mb_write_n(uint16_t a, uint16_t n, const uint16_t *v) {
    uint8_t r[7 + 2 * 40];
    r[0] = 1; r[1] = 16; r[2] = (uint8_t)(a >> 8); r[3] = (uint8_t)a;
    r[4] = 0; r[5] = (uint8_t)n; r[6] = (uint8_t)(2 * n);
    for (int i = 0; i < n; i++) {
        r[7 + 2 * i] = (uint8_t)(v[i] >> 8);
        r[8 + 2 * i] = (uint8_t)v[i];
    }
    char label[48];
    snprintf(label, sizeof label, "FC16 HR%u x%u", a, n);
    bus(label, r, 7 + 2 * n);
    if (reply_is(r, 6)) return 0;
    if (tx_n == 5 && txcap[1] == 0x90) return txcap[2];
    return -1;
}

// ---- USB helper: run a command, return what the firmware printed -------------
static const char *usbq(const char *cmd) {
    cap_n = 0;
    cap[0] = 0;
    usb(cmd);
    return cap;
}
static bool starts(const char *s, const char *w) { return strncmp(s, w, strlen(w)) == 0; }

static bool levels_are(int a, int b, int c, int d) {
    return tank_level(0) == a && tank_level(1) == b && tank_level(2) == c && tank_level(3) == d;
}

int main(void) {
    uint16_t v[64];
    memset(stub_flash, 0xFF, sizeof stub_flash);

    // =====================================================================
    printf("\n-- power-up\n");
    // tank 1 (1-4): 1, 2 wet; tank 2 (5-8): 5; tank 3 (9-12): 9-11; tank 4 (13-16): all
    set_wet(0xF713);
    board_init();
    ok(drive_low_at_add, "GP27 (drive) low before the drive timer starts");
    ok(tmr_cb != NULL && tmr_delay == -500, "drive timer every 500 us = 1 kHz drive");
    ok(adc_on && adc_pin_on[26] && adc_pin_on[28], "ADC on GP26 (ADC0, U2) and GP28 (ADC2, U3)");
    ok(hold[H_THR] == 300 && hold[H_THR + 15] == 300 && hold[H_HYST] == 70 && hold[H_SLOSH] == 20 &&
           hold[H_FREQ] == 1000 && hold[H_CMD] == 0 && memcmp(hold, hold_default, sizeof hold) == 0,
       "blank flash: defaults (300 x16, 70 %, 2 s, 1000 Hz)");
    {
        bool g = true;
        for (int p = 0; p < 16; p++) g &= hold[H_TANK + p] == p / 4 + 1;
        ok(g, "default grouping: probes 1-4 tank 1, 5-8 tank 2, 9-12 tank 3, 13-16 tank 4");
    }
    fresh(1);
    OKF(T_us < 400000, "all 16 probes read within one sweep (%.0f ms)", T_us / 1000.0);
    OKF(wet_bits() == 0xF713 && changing_bits() == 0 && levels_are(2, 1, 3, 4),
        "first readings reported at once: wet %04X, levels %u %u %u %u", wet_bits(), tank_level(0),
        tank_level(1), tank_level(2), tank_level(3));

    // =====================================================================
    printf("\n-- channel mapping, both banks (one probe wet at a time)\n");
    ok(set_hold(H_SLOSH, 0), "slosh delay 0 for now");
    for (int k = 0; k < 16; k++) {
        memset(swing, 0, sizeof swing);
        swing[k] = 2000 + 100 * k;
        fresh(2);
        bool others = true;
        for (int p = 0; p < 16; p++)
            if (p != k && raw_swing[p] != 0) others = false;
        OKF(raw_swing[k] == 2000 + 100 * k && others && wet_bits() == (1u << k),
            "probe %d (%s Y%d) reads %u, all others 0, only it wet", k + 1, k < 8 ? "U2" : "U3",
            k < 8 ? U2_Y[k] : U3_Y[k - 8], raw_swing[k]);
    }
    garbage = 6;                // 3 rubbish cycles: one gets through
    memset(swing, 0, sizeof swing);
    fresh(2);
    OKF(raw_swing[0] == 4095 / 32 && raw_swing[8] == 4095 / 32,
        "model check: a 3rd rubbish cycle shows (probes 1 / 9 read %u / %u = 4095/32)", raw_swing[0], raw_swing[8]);
    garbage = 4;
    {
        int sw[16];
        for (int p = 0; p < 16; p++) sw[p] = 3000 - 37 * p;
        memcpy(swing, sw, sizeof sw);
        noise = 25;
        dc_offset = 150;
        hum = 150;
        fresh(2);
        int worst = 0;
        for (int p = 0; p < 16; p++) worst = abs(raw_swing[p] - sw[p]) > worst ? abs(raw_swing[p] - sw[p]) : worst;
        OKF(worst <= 15, "all 16 at once with noise, hum and DC offset: worst error %d (allowed 15)", worst);
        memset(swing, 0, sizeof swing);
        dc_offset = -300;
        noise = 30;
        hum = 600;
        fresh(2);
        unsigned w2 = 0;
        for (int p = 0; p < 16; p++) w2 = raw_swing[p] > w2 ? raw_swing[p] : w2;
        OKF(w2 < 60 && wet_bits() == 0, "dry probes with 600-count hum and -300 offset: worst %u (< 60)", w2);
        noise = dc_offset = hum = 0;
        swing[0] = 4000; swing[1] = 4095; swing[2] = 1; swing[8] = 4000; swing[9] = 4095;
        fresh(2);
        OKF(raw_swing[0] == 4000 && raw_swing[1] == 4094 && raw_swing[2] == 1 && raw_swing[8] == 4000 &&
                raw_swing[9] == 4094,
            "full scale: 4000 -> %u, 4095 (clipped by the ADC) -> %u, 1 -> %u (bank 2: %u, %u)", raw_swing[0],
            raw_swing[1], raw_swing[2], raw_swing[8], raw_swing[9]);
    }

    // =====================================================================
    printf("\n-- timer glitches (late / bunched ticks restart the settling)\n");
    set_wet(0x0107);
    fresh(2);
    RUN_UNTIL(drv.n == 10 && !drv.level, 200);
    T_us += 1700;               // 3.4 half periods late (interrupts were off)
    tmr_cb(tmr);
    ok(drv.settle <= 1 && drv.n == 10, "late tick: settling restarts, nothing averaged");
    RUN_UNTIL(drv.n == 15 && drv.level, 200);
    T_us += 3;                  // catch-up tick right after the last
    tmr_cb(tmr);
    ok(drv.settle == 0 && drv.n == 15, "bunched tick: settling restarts");
    fresh(2);
    ok(raw_swing[0] == 3000 && raw_swing[8] == 3000 && raw_swing[3] == 0 && raw_swing[9] == 0,
       "readings still right afterwards");

    // =====================================================================
    printf("\n-- threshold and hysteresis (probe 4 on U2, probe 12 on U3; slosh delay 0)\n");
    {
        struct { int s; bool wet; const char *what; } seq[] = {
            {300, false, "300: not above 300, dry"},
            {301, true, "301: wet"},
            {250, true, "250: still wet (hysteresis)"},
            {210, true, "210: still wet (dry below 70 % = 210)"},
            {209, false, "209: dry"},
            {300, false, "300: still dry"},
            {2000, true, "2000: wet"},
        };
        for (size_t i = 0; i < sizeof seq / sizeof seq[0]; i++) {
            swing[3] = swing[11] = seq[i].s;
            fresh(2);
            OKF(pr[3].wet == seq[i].wet && pr[3].raw_wet == seq[i].wet && pr[11].wet == seq[i].wet,
                "probes 4 and 12 at %s", seq[i].what);
        }
    }
    ok(mb_write1(3, 1000) == 0, "probe 4 threshold 1000 (holding 3)");
    swing[3] = swing[11] = 900;
    fresh(2);
    ok(pr[3].wet, "900 with threshold 1000 (dry below 700): still wet");
    swing[3] = swing[11] = 699;
    fresh(2);
    ok(!pr[3].wet && pr[11].wet, "699: dry (probe 12, with its own threshold of 300, stays wet)");
    swing[3] = swing[11] = 1000;
    fresh(2);
    ok(!pr[3].wet && pr[11].wet, "1000: probe 4 not above 1000, still dry; probe 12 (threshold 300) wet");
    swing[3] = 1001;
    fresh(2);
    ok(pr[3].wet, "1001: wet");
    swing[3] = 700;
    fresh(2);
    ok(pr[3].wet, "700: still wet");
    swing[3] = 699;
    fresh(2);
    ok(!pr[3].wet, "699: dry");
    ok(mb_write1(15, 2500) == 0 && hr(15) == 2500, "probe 16 threshold 2500 (holding 15)");
    swing[15] = 2400;
    fresh(2);
    ok(!pr[15].wet && pr[11].wet, "probe 16 at 2400 dry with its 2500");
    ok(mb_write1(15, 300) == 0, "probe 16 threshold back to 300");
    ok(mb_write1(3, 300) == 0 && mb_write1(H_HYST, 100) == 0, "threshold 300, hysteresis 100 % (holding 32)");
    swing[3] = 301;
    fresh(2);
    ok(pr[3].wet, "301: wet");
    swing[3] = 299;
    fresh(2);
    ok(!pr[3].wet, "299: dry (no hysteresis)");
    ok(mb_write1(H_HYST, 50) == 0, "hysteresis 50 %");
    swing[3] = 400;
    fresh(2);
    swing[3] = 151;
    fresh(2);
    ok(pr[3].wet, "151 at 50 %: still wet");
    swing[3] = 149;
    fresh(2);
    ok(!pr[3].wet, "149: dry");
    ok(mb_write1(H_HYST, 70) == 0, "hysteresis back to 70 %");

    // =====================================================================
    printf("\n-- slosh delay 2 s\n");
    set_wet(0x0007);
    fresh(2);
    ok(mb_write1(33, 20) == 0 && hold[H_SLOSH] == 20, "holding 33 slosh delay = 20 (2 s)");
    {
        uint32_t t0 = T_us;
        swing[3] = 3000;
        RUN_UNTIL(pr[3].changing, 1000);
        uint32_t tc = pr[3].change_ms;
        OKF(pr[3].changing && T_us - t0 < 400000, "changing bit set at the next reading (after %u ms)",
            (unsigned)((T_us - t0) / 1000));
        ok(changing_bits() == 0x0008 && !pr[3].wet && tank_level(0) == 3 && ir(2) == 0x0008,
           "changing = 0008 (input 2), still dry, tank 1 level 3");
        RUN_UNTIL(now_ms() - tc >= 1990, 3000);
        ok(!pr[3].wet && pr[3].changing, "1.99 s later: still dry, still changing");
        RUN_UNTIL(pr[3].wet, 200);
        OKF(pr[3].wet && now_ms() - tc >= 2000 && now_ms() - tc <= 2001, "reported wet %u ms after the change was seen",
            (unsigned)(now_ms() - tc));
        ok(!pr[3].changing && changing_bits() == 0 && tank_level(0) == 4, "changing cleared, tank 1 level 4");
    }
    {
        printf("  slosh: probe 13 (tank 4) wet for 1 s only\n");
        swing[12] = 3000;
        RUN_UNTIL(pr[12].changing, 1000);
        run_ms(1000);
        swing[12] = 0;
        bool ever = false;
        uint32_t end = T_us + 3000000u;
        while ((int32_t)(T_us - end) < 0) {
            step();
            if (pr[12].wet) ever = true;
        }
        ok(!ever && !pr[12].changing && tank_level(3) == 0, "never reported wet, changing cleared, tank 4 level 0");
    }
    {
        printf("  going dry also waits: probe 4 dry\n");
        swing[3] = 0;
        RUN_UNTIL(pr[3].changing, 1000);
        uint32_t tc = pr[3].change_ms;
        ok(pr[3].wet && pr[3].changing, "still wet while changing");
        RUN_UNTIL(!pr[3].wet, 3000);
        ok(now_ms() - tc >= 2000 && now_ms() - tc <= 2001 && tank_level(0) == 3, "dry after 2 s, tank 1 level 3");
    }

    // =====================================================================
    printf("\n-- 4 tanks: levels, probe counts, faults\n");
    {
        ok(set_hold(H_SLOSH, 0), "slosh delay 0");
        set_wet(0xF137);        // tank 1: 1-3, tank 2: 5-6, tank 3: 9, tank 4: 13-16
        fresh(2);
        ok(mb_read(4, 3, 9, v) == 9 && v[0] == 3 && v[1] == 2 && v[2] == 1 && v[3] == 4 && v[4] == 4 &&
               v[5] == 4 && v[6] == 4 && v[7] == 4 && v[8] == 0,
           "input 3-6 levels 3 2 1 4, 7-10 probes per tank 4 4 4 4, 11 tank faults 0");
        set_wet(0x00F0);        // tank 1 empty, tank 2 full
        fresh(2);
        run_ms(100);
        OKF(levels_are(0, 4, 0, 0) && fault_bits() == 0,
            "tank 2 full over an empty tank 1: no fault (tanks are separate; level8 would call it one)");
        set_wet(0x0F0F);
        fresh(2);
        run_ms(100);
        ok(levels_are(4, 0, 4, 0) && fault_bits() == 0, "tanks 1 and 3 full, 2 and 4 empty: no fault");

        // order faults in tank 2 and tank 4 at once (slosh 1 s)
        set_wet(0xF137);
        fresh(2);
        ok(mb_write1(33, 10) == 0, "slosh delay 1 s (holding 33 = 10)");
        set_wet(0xB157);        // probe 6 dry, 7 wet (tank 2); probe 15 dry, 16 wet (tank 4)
        run_ms(1500);
        ok(fault_bits() == 0, "no fault 1.5 s in (the probes turn after 1 s, the fault needs 1 s more)");
        run_ms(1000);
        OKF(fault_bits() == ((1u << 6) | (1u << 15)) && levels_are(3, 1, 1, 2),
            "faults on probes 7 and 16 (faults %04X, levels %u %u %u %u)", fault_bits(), tank_level(0),
            tank_level(1), tank_level(2), tank_level(3));
        ok(ir(1) == 0x8040 && ir(11) == 0x000A, "input 1 = 8040 (probe bits), input 11 = 000A (tanks 2 and 4)");
        // regroup: probe 4 (dry) out of tank 1
        uint32_t c3 = raw_count[3];
        ok(mb_write1(16 + 3, 0) == 0, "probe 4 -> no tank (holding 19 = 0)");
        fresh(3);
        ok(raw_count[3] == 0 && c3 != 0 && raw_swing[3] == 0 && ir(12 + 3) == 0, "probe 4 no longer sampled, raw 0");
        ok(ir(7) == 3, "tank 1 has 3 probes");
        // tank 4 moved on top of tank 1: probes 13-16 -> tank 1 (above probes 1-3)
        uint16_t t4[4] = {1, 1, 1, 1};
        ok(mb_write_n(16 + 12, 4, t4) == 0, "FC16: probes 13-16 -> tank 1");
        fresh(2);
        run_ms(50);
        OKF(tank_level(0) == 5 && ir(7) == 7 && ir(10) == 0 && ir(6) == 0,
            "tank 1 = probes 1-3 + 13-16: level 5 (got %u, %u probes); tank 4 empty, 0 probes", tank_level(0), ir(7));
        OKF(fault_bits() == ((1u << 6) | (1u << 15)) && ir(11) == 0x0003,
            "probe 16 wet over a dry 15, now in tank 1: tank faults 0003 (got %04X)", ir(11));
        ok(mb_write1(16 + 0, 5) == 3 && mb_write1(16, 0xFFFF) == 3 && hold[H_TANK] == 1, "tank 5 or 65535: exception 03");
        ok(mb_write1(16 + 1, 4) == 0 && hold[H_TANK + 1] == 4, "tank 4 accepted");
        // a probe that joins a tank reports its first reading at once, slosh or not
        swing[3] = 3000;
        ok(mb_write1(16 + 3, 1) == 0, "probe 4 back in tank 1 (slosh delay 1 s)");
        RUN_UNTIL(pr[3].primed, 1000);
        ok(pr[3].wet && !pr[3].changing, "its first reading is reported at once: wet");
        // a probe joining a tank isn't "dry" before its first reading: the
        // level holds and nothing faults, even with no slosh delay
        for (int p = 0; p < 16; p++) set_hold((uint16_t)(H_TANK + p), hold_default[H_TANK + p]);
        set_hold(H_TANK + 1, 0);
        set_hold(H_SLOSH, 0);
        set_wet(0x000F);
        fresh(2);
        ok(tank_level(0) == 3 && fault_bits() == 0, "tank 1 = probes 1, 3, 4, all wet: level 3");
        ok(mb_write1(16 + 1, 1) == 0, "probe 2 (wet, not read yet) joins tank 1, slosh delay 0");
        {
            bool held = true;
            int steps = 0;
            while (!pr[1].primed && steps++ < 4000) {
                step();
                if (pr[1].primed) break;
                if (tank_level(0) != 3 || fault_bits() != 0 || tank_fault_bits() != 0) held = false;
            }
            OKF(pr[1].primed && held, "until probe 2's first reading (%d ticks) tank 1 stays at 3, no fault", steps);
        }
        ok(tank_level(0) == 4 && fault_bits() == 0, "then level 4");

        // only probes 3 and 10 in use: every channel of the sweep visits only them
        for (int p = 0; p < 16; p++) set_hold((uint16_t)(H_TANK + p), p == 2 || p == 9 ? 2 : 0);
        memset(y_dwell, 0, sizeof y_dwell);
        memset(samples, 0, sizeof samples);
        set_wet(0x0004);
        fresh(2);
        int other = 0;
        for (int y = 0; y < 8; y++)
            if (y != U2_Y[2] && y != U3_Y[1]) other += y_dwell[y];
        OKF(other == 0 && y_dwell[U2_Y[2]] > 0 && y_dwell[U3_Y[1]] > 0,
            "only probes 3 and 10 in use: the switches visit Y%d and Y%d only", U2_Y[2], U3_Y[1]);
        {
            // both ADCs are read on every tick, so the other bank's probe on
            // the same channel is sampled too, but no reading is kept for it
            bool only = samples[2] > 0 && samples[9] > 0 && raw_count[2] > 0 && raw_count[9] > 0;
            for (int p = 0; p < 16; p++) {
                bool same_y = (p < 8 ? U2_Y[p] : U3_Y[p - 8]) == U2_Y[2] || (p < 8 ? U2_Y[p] : U3_Y[p - 8]) == U3_Y[1];
                if (p != 2 && p != 9 && (raw_count[p] || raw_swing[p] || (samples[p] && !same_y))) only = false;
            }
            ok(only, "no other probe is sampled or keeps a reading (the other bank's probe on Y7 / Y6 is read, unused)");
        }
        ok(levels_are(0, 1, 0, 0) && ir(8) == 2 && ir(7) == 0 && wet_bits() == (1u << 2),
           "tank 2 = probes 3 (bottom) and 10: level 1; the other tanks empty, 0 probes");
        // a tank's bottom is its lowest-numbered probe, wherever it is
        for (int p = 0; p < 16; p++) set_hold((uint16_t)(H_TANK + p), p == 1 || p == 8 || p == 15 ? 3 : 0);
        set_wet(0x8100);        // probes 9 and 16 wet, 2 (the bottom) dry
        fresh(2);
        run_ms(1100);
        OKF(tank_level(2) == 0 && fault_bits() == 0x8100 && ir(11) == 0x0004,
            "tank 3 = probes 2, 9, 16: 9 and 16 wet over a dry 2 -> level 0, faults %04X", fault_bits());
        set_wet(0x8102);
        RUN_UNTIL(pr[1].wet, 2000);
        ok(tank_level(2) == 3 && fault_bits() == 0, "probe 2 wet too (after the slosh delay): level 3, faults clear at once");
        // all 16 in one tank
        for (int p = 0; p < 16; p++) set_hold((uint16_t)(H_TANK + p), 1);
        set_wet(0xFFFF);
        fresh(2);
        ok(tank_level(0) == 16 && ir(7) == 16 && ir(3) == 16 && fault_bits() == 0, "all 16 in tank 1, all wet: level 16");
        set_wet(0x7FFF);
        fresh(2);
        run_ms(1100);
        ok(tank_level(0) == 15, "probe 16 dry: level 15");
        for (int p = 0; p < 16; p++) set_hold((uint16_t)(H_TANK + p), hold_default[H_TANK + p]);
        set_hold(H_SLOSH, 0);
    }

    // =====================================================================
    printf("\n-- drive frequency\n");
    {
        int sw[16] = {3000, 2000, 1000, 500, 0, 3500, 100, 2500, 2900, 1900, 900, 400, 50, 3400, 200, 2400};
        memcpy(swing, sw, sizeof sw);
        const int fs[] = {500, 100, 2000, 1000};
        for (int i = 0; i < 4; i++) {
            int f = fs[i];
            OKF(mb_write1(34, (uint16_t)f) == 0 && tmr_cb && tmr_delay == -(int64_t)(500000 / f),
                "holding 34 = %d Hz: timer every %d us", f, 500000 / f);
            fresh(2);
            bool good = true;
            for (int p = 0; p < 16; p++)
                if (raw_swing[p] != swing[p]) good = false;
            ok(good, "all 16 readings right at this frequency");
            int tg = count_toggles(27, 100);
            OKF(tg == f / 5, "GP27 toggles %d times in 100 ms (expect %d)", tg, f / 5);
        }
        ok(mb_write1(34, 99) == 3 && mb_write1(34, 2001) == 3 && hold[H_FREQ] == 1000 && tmr_delay == -500,
           "99 and 2001 Hz refused (exception 03), still 1000 Hz");
    }

    // =====================================================================
    printf("\n-- register map\n");
    {
        set_wet(0x8001);
        fresh(2);
        run_ms(10);
        ok(mb_read(4, 0, 28, v) == 28 && mb_read(4, 0, 29, v) == -2 && mb_read(4, 28, 1, v) == -2,
           "input 0-27; 28 -> exception 02");
        ok(mb_read(3, 0, 36, NULL) == 36 && mb_read(3, 36, 1, v) == -2 && mb_read(3, 0, 37, v) == -2,
           "holding 0-35; 36 -> exception 02");
        ok(mb_read(2, 0, 16, v) == 16 && mb_read(2, 16, 1, v) == -2 && mb_read(2, 0, 17, v) == -2,
           "discrete 0-15; 16 -> exception 02");
        ok(mb_read(1, 0, 1, v) == -2, "FC1 coil 0: exception 02 (no coils)");
        {
            uint8_t r5[] = {1, 5, 0, 0, 0xFF, 0};
            bus("FC5 coil 0 on", r5, 6);
            uint8_t w5[] = {1, 0x85, 2};
            ok(reply_is(w5, 3), "FC5: exception 02");
        }
        ok(mb_read(4, 100, 4, v) == 4 && v[0] == 0x0100 && v[3] == 12 && v[3] == MB_BOARD_LEVEL16,
           "input 100 version 0100 (1.0), input 103 board type 12 (level16)");
        ok(mb_read(3, 100, 2, v) == 2 && v[0] == 1 && v[1] == 192, "holding 100-101 = address 1, 19200");
        mb_read(2, 0, 16, v);
        ok(v[0] == 1 && v[15] == 1 && v[1] == 0 && v[14] == 0, "discrete 0 / 15 = probes 1 / 16 wet");
        mb_read(4, 0, 28, v);
        OKF(v[0] == 0x8001 && v[1] == 0x8000 && v[2] == 0 && v[3] == 1 && v[4] == 0 && v[5] == 0 && v[6] == 0 &&
                v[7] == 4 && v[10] == 4 && v[11] == 0x0008 && v[12] == 3000 && v[13] == 0 && v[27] == 3000,
            "input 0-27: wet %04X, fault %04X (16 over a dry 13), levels 1 0 0 0, counts 4, tank faults %04X, "
            "raw 3000 ... 3000",
            v[0], v[1], v[11]);
        swing[10] = 1234;
        fresh(2);
        ok(ir(12 + 10) == 1234, "input 22 = raw swing of probe 11 (1234)");
        swing[10] = 0;
        // ranges
        struct { uint16_t a, v; int ex; } w[] = {
            {0, 0, 3}, {0, 1, 0}, {0, 4095, 0}, {0, 4096, 3}, {15, 500, 0}, {15, 65535, 3},
            {16, 0, 0}, {16, 4, 0}, {16, 5, 3}, {31, 3, 0}, {31, 65535, 3},
            {32, 0, 3}, {32, 1, 0}, {32, 100, 0}, {32, 101, 3}, {32, 70, 0},
            {33, 0, 0}, {33, 65535, 0}, {33, 0, 0},
            {34, 99, 3}, {34, 100, 0}, {34, 2000, 0}, {34, 2001, 3}, {34, 1000, 0},
            {35, 7, 3}, {35, 1, 3}, {35, 0, 0},
            {0, 300, 0}, {15, 300, 0}, {16, 1, 0}, {31, 4, 0}, {36, 1, 2}, {99, 1, 2},
        };
        bool all = true;
        for (size_t i = 0; i < sizeof w / sizeof w[0]; i++) {
            int ex = mb_write1(w[i].a, w[i].v);
            if (ex != w[i].ex) {
                OKF(false, "FC6 HR%u = %u: got %d, want %d", w[i].a, w[i].v, ex, w[i].ex);
                all = false;
            }
        }
        ok(all, "FC6 ranges: thresholds 1-4095, tanks 0-4, hysteresis 1-100, slosh 0-65535, 100-2000 Hz, "
                "command 0 / 99");
        ok(hr(35) == 0, "command (holding 35) reads 0");
        // a block write, as a master writing all settings back (command 0)
        uint16_t blk[36];
        for (int i = 0; i < 36; i++) blk[i] = hold_default[i];
        for (int p = 0; p < 16; p++) blk[p] = (uint16_t)(310 + p);
        blk[H_TANK + 0] = 4;
        blk[H_HYST] = 75;
        blk[H_SLOSH] = 15;
        blk[H_FREQ] = 800;
        ok(mb_write_n(0, 36, blk) == 0 && memcmp(hold, blk, sizeof blk) == 0 && tmr_delay == -625,
           "FC16 holding 0-35 in one go (800 Hz = 625 us ticks)");
        ok(mb_read(3, 0, 36, v) == 36 && memcmp(v, blk, sizeof blk) == 0, "FC3 reads them back");
        uint16_t bad[3] = {70, 50, 0};
        ok(mb_write_n(32, 3, bad) == 3 && hold[H_HYST] == 75 && hold[H_SLOSH] == 15 && hold[H_FREQ] == 800 &&
               tmr_delay == -625,
           "FC16 holding 32-34 = 70 %, 5 s, 0 Hz: exception 03, and 32 / 33 not changed either (all or nothing)");
        uint16_t bad2[3] = {200, 50, 1000};
        ok(mb_write_n(32, 3, bad2) == 3 && hold[H_HYST] == 75 && hold[H_SLOSH] == 15,
           "FC16 holding 32-34 with hysteresis 200: exception 03, nothing changed");
        ok(mb_write_n(35, 2, blk) == 2, "FC16 holding 35-36: exception 02");
        ok(mb_write1(35, CMD_DEFAULTS) == 0 && memcmp(hold, hold_default, sizeof hold) == 0 && tmr_delay == -500,
           "command 99: defaults (1000 Hz again)");
        uint8_t bc[] = {0, 6, 0, 33, 0, 5};
        bus("broadcast FC6 HR33 = 5", bc, 6);
        ok(tx_n == 0 && hold[H_SLOSH] == 5, "broadcast: no reply, slosh delay 0.5 s");
        ok(mb_write1(33, 0) == 0, "slosh back to 0");
    }

    // =====================================================================
    printf("\n-- USB commands\n");
    {
        int sw[16] = {3000, 2500, 1000, 0, 777, 0, 0, 0, 3001, 3002, 3003, 3004, 0, 0, 0, 0};
        memcpy(swing, sw, sizeof sw);
        fresh(2);
        run_ms(10);
        ok(strcmp(usbq("R?"), "R 3000 2500 1000 0 777 0 0 0 3001 3002 3003 3004 0 0 0 0\n") == 0, "R? raw swings");
        ok(starts(usbq("r"), "R 3000 2500"), "r (lower case, no ?) too");
        ok(strcmp(usbq("S?"), "S 0F17 0000 0000 3 1 4 0\n") == 0, "S? -> S 0F17 0000 0000 3 1 4 0 (tanks 1-4)");
        ok(strcmp(usbq("G?"), "G 1 1 1 1 2 2 2 2 3 3 3 3 4 4 4 4\n") == 0, "G?");
        ok(strcmp(usbq("G 9 0"), "OK\n") == 0 && hold[H_TANK + 8] == 0, "G 9 0");
        ok(strcmp(usbq("g 9 4"), "OK\n") == 0 && hold[H_TANK + 8] == 4, "g 9 4 (lower case)");
        ok(starts(usbq("G 17 1"), "ERR") && starts(usbq("G 1 5"), "ERR") && starts(usbq("G 0 1"), "ERR") &&
               starts(usbq("G 1"), "ERR") && starts(usbq("G 1 -1"), "ERR"),
           "G 17 1, G 1 5, G 0 1, G 1, G 1 -1: ERR");
        ok(strcmp(usbq("G 9 3"), "OK\n") == 0, "G 9 3");
        ok(strcmp(usbq("T 0 400"), "OK\n") == 0 && hold[0] == 400 && hold[15] == 400, "T 0 400 (all)");
        ok(strcmp(usbq("T 3 350"), "OK\n") == 0 &&
               strcmp(usbq("T?"), "T 400 400 350 400 400 400 400 400 400 400 400 400 400 400 400 400\n") == 0,
           "T 3 350, T? lists all 16");
        ok(strcmp(usbq("t 16 450"), "OK\n") == 0 && hold[15] == 450, "t 16 450 (lower case)");
        ok(starts(usbq("T 17 100"), "ERR") && starts(usbq("T 1 0"), "ERR") && starts(usbq("T 1 4096"), "ERR") &&
               starts(usbq("T 1"), "ERR") && starts(usbq("T X 5"), "ERR") && hold[0] == 400,
           "T 17 100, T 1 0, T 1 4096, T 1, T X 5: ERR");
        ok(strcmp(usbq("T 0 300"), "OK\n") == 0 && strcmp(usbq("T 3 350"), "OK\n") == 0 && hold[0] == 300 &&
               hold[2] == 350 && hold[15] == 300,
           "T 0 300, T 3 350");
        ok(strcmp(usbq("SET 15 450"), "OK\n") == 0 && hold[15] == 450, "SET 15 450 (probe 16's threshold)");
        ok(strcmp(usbq("SET 33 30"), "OK\n") == 0 && strcmp(usbq("GET 33"), "GET 33 30\n") == 0, "SET / GET");
        ok(strcmp(usbq("SET 33 0"), "OK\n") == 0, "SET 33 0");
        ok(strcmp(usbq("GET 35"), "GET 35 0\n") == 0, "GET 35 (command) -> 0");
        ok(starts(usbq("SET 36 1"), "ERR") && starts(usbq("SET 33"), "ERR") && starts(usbq("SET 32 0"), "ERR") &&
               starts(usbq("GET 36"), "ERR") && starts(usbq("SET 32 101"), "ERR") &&
               starts(usbq("SET 35 5"), "ERR"),
           "SET 36 / SET without a value / SET 32 0 / GET 36 / SET 32 101 / SET 35 5: ERR");
        ok(strcmp(usbq("SET 33 -1"), "OK\n") == 0 && hold[H_SLOSH] == 65535 && strcmp(usbq("SET 33 0"), "OK\n") == 0,
           "SET 33 -1 = 65535 (a negative number is its 16-bit pattern)");
        ok(strcmp(usbq("V?"), "level16 1.0\n") == 0, "V? -> level16 1.0");
        ok(strcmp(usbq("P"), "OK\n") == 0, "P -> OK");
        {
            unsigned a, b, g, bc;
            int n = sscanf(usbq("M?"), "M %u %u %u %u", &a, &b, &g, &bc);
            ok(n == 4 && a == 1 && b == 19200 && g > 50, "M? -> address 1, 19200, frame counts");
        }
        ok(strcmp(usbq("M 12 38400"), "OK\n") == 0 && mb_address() == 12 && mb_baud() == 38400, "M 12 38400");
        ok(starts(usbq("M 248"), "ERR") && starts(usbq("M 5 1234"), "ERR") && starts(usbq("M"), "ERR"),
           "M 248, M 5 1234, M: ERR");
        ok(strcmp(usbq("M 1 19200"), "OK\n") == 0 && mb_address() == 1, "M 1 19200");
        ok(starts(usbq("?"), "R? | S? | G? |") && starts(usbq("help"), "R? | S?") && starts(usbq("h"), "R? | S?"),
           "?, HELP, H -> help");
        ok(starts(usbq("W?"), "ERR") && starts(usbq("A?"), "ERR") && starts(usbq("X?"), "ERR") &&
               starts(usbq("ZERO 1"), "ERR") && starts(usbq("ZERO T"), "ERR") && starts(usbq("CAL 1 1 0"), "ERR"),
           "tank5's W?, A?, X?, ZERO, CAL are gone: ERR");
        ok(starts(usbq("H 80"), "ERR") && starts(usbq("N?"), "ERR") && starts(usbq("D?"), "ERR") &&
               starts(usbq("F?"), "ERR"),
           "level8's H v, N?, D?, F? are not here (SET / GET instead): ERR");
        ok(starts(usbq("BOGUS"), "ERR BOGUS") && starts(usbq("RX"), "ERR") && starts(usbq("S 1"), "ERR") &&
               starts(usbq("PP"), "ERR"),
           "unknown -> ERR");
        // events
        ok(strcmp(usbq("E 0"), "OK\n") == 0 && !events_on, "E 0: events off");
        cap_n = 0;
        cap[0] = 0;
        swing[12] = 3000;
        fresh(2);
        run_ms(10);
        ok(tank_level(3) == 1 && cap_n == 0, "no event line with events off (probe 13 wet)");
        ok(strcmp(usbq("E 1"), "OK\n") == 0 && events_on, "E 1: events on");
        cap_n = 0;
        cap[0] = 0;
        swing[12] = 0;
        fresh(2);
        run_ms(10);
        ok(strcmp(cap, "S 0F17 0000 0000 3 1 4 0\n") == 0, "event line S 0F17 0000 0000 3 1 4 0 when probe 13 went dry");
        ok(starts(usbq("E 2"), "ERR"), "E 2: ERR");
    }

    // =====================================================================
    printf("\n-- settings in flash\n");
    {
        const uint32_t off = SET_OFFSET;
        const settings_t *fs = (const settings_t *)(stub_flash + off);
        ok(off == 65536 - 2 * 4096, "settings sector just below the Modbus one");
        run_ms(2100);           // let the pending save happen
        ok(fs->magic == SET_MAGIC && fs->count == N_HOLD && fs->hold[H_TANK + 8] == 3 && fs->hold[2] == 350 &&
               fs->hold[15] == 450 && fs->hold[H_CMD] == 0,
           "earlier changes are in flash");
        uint8_t mbsec[4096];
        memcpy(mbsec, stub_flash + 65536 - 4096, sizeof mbsec);
        stub_flash[off + 200] = 0x5A;   // marker: an erase wipes it
        int cancels = tmr_cancels, adds = tmr_adds;
        ok(mb_write1(0, 555) == 0, "holding 0 = 555");
        run_ms(1900);
        ok(stub_flash[off + 200] == 0x5A && fs->hold[0] == 300, "not saved 1.9 s after the change");
        ok(mb_write1(16 + 5, 4) == 0, "holding 21 = 4 (probe 6 -> tank 4)");
        run_ms(1900);
        ok(stub_flash[off + 200] == 0x5A, "another change restarts the 2 s");
        run_ms(200);
        ok(stub_flash[off + 200] == 0xFF && fs->magic == SET_MAGIC && fs->version == SET_VERSION &&
               fs->hold[0] == 555 && fs->hold[16 + 5] == 4 && fs->check == settings_check(fs),
           "saved 2 s after the last change (magic, version, checksum)");
        // one restart for the grouping change, one around the flash write
        OKF(tmr_cancels == cancels + 2 && tmr_adds == adds + 2 && tmr_cb && tmr_delay == -500,
            "drive stopped for the flash write and restarted at 1 kHz (%d cancels, %d adds)", tmr_cancels - cancels,
            tmr_adds - adds);
        ok(memcmp(mbsec, stub_flash + 65536 - 4096, sizeof mbsec) == 0, "Modbus settings sector untouched");
        fresh(2);
        ok(raw_swing[0] == 3000 && raw_swing[8] == 3001 && raw_swing[3] == 0, "readings carry on after the write");
        stub_flash[off + 200] = 0x5A;
        ok(mb_write1(0, 555) == 0, "holding 0 = 555 again (no change)");
        run_ms(2500);
        ok(stub_flash[off + 200] == 0x5A, "an unchanged value doesn't rewrite the flash");
        ok(mb_write1(1, 444) == 0 && strcmp(usbq("SAVE"), "OK\n") == 0 && fs->hold[1] == 444 && !dirty,
           "SAVE writes at once");

        uint16_t saved[N_HOLD];
        memcpy(saved, hold, sizeof saved);
        settings_t good;
        memcpy(&good, fs, sizeof good);
        memset(hold, 0, sizeof hold);
        load_settings();
        ok(memcmp(hold, saved, sizeof saved) == 0, "after a reset the settings come back from flash");
        stub_flash[off + 10] ^= 0x01;   // flip a bit of hold[1]
        load_settings();
        ok(memcmp(hold, hold_default, sizeof hold) == 0, "bad checksum: defaults");
        settings_t s = good;
        s.version = 2;
        s.check = settings_check(&s);
        memcpy(stub_flash + off, &s, sizeof s);
        load_settings();
        ok(memcmp(hold, hold_default, sizeof hold) == 0, "other version: defaults");
        s = good;
        s.hold[H_TANK + 3] = 5;
        s.check = settings_check(&s);
        memcpy(stub_flash + off, &s, sizeof s);
        load_settings();
        ok(memcmp(hold, hold_default, sizeof hold) == 0, "tank 5 (out of range): defaults");
        s = good;
        s.hold[H_FREQ] = 50;
        s.check = settings_check(&s);
        memcpy(stub_flash + off, &s, sizeof s);
        load_settings();
        ok(memcmp(hold, hold_default, sizeof hold) == 0, "50 Hz (out of range): defaults");
        memset(stub_flash + off, 0xFF, 4096);
        load_settings();
        ok(memcmp(hold, hold_default, sizeof hold) == 0, "erased sector: defaults");
        memcpy(stub_flash + off, &good, sizeof good);
        load_settings();
        ok(memcmp(hold, saved, sizeof saved) == 0, "good copy back: settings again");
        drive_restart_for_tanks();

        uint8_t mine[128];
        memcpy(mine, stub_flash + off, sizeof mine);
        usbq("M 1 9600");
        usbq("M 1 19200");
        ok(memcmp(mine, stub_flash + off, sizeof mine) == 0 && mb_address() == 1 && mb_baud() == 19200,
           "a Modbus address/baud save leaves our sector alone");
        ok(mb_write1(35, CMD_DEFAULTS) == 0 && memcmp(hold, hold_default, sizeof hold) == 0, "command 99: defaults");
        run_ms(2100);
        ok(fs->hold[16 + 5] == 2 && fs->hold[0] == 300 && fs->hold[1] == 300, "defaults saved");
    }

    // =====================================================================
    printf("\n-- the Pico's LED (GP25)\n");
    {
        set_wet(0x0000);
        fresh(2);
        int tg = count_toggles(25, 2000);
        OKF(tg >= 3 && tg <= 5, "no fault: GP25 toggles %d times in 2 s (1 Hz blink = 4)", tg);
        set_wet(0x0008);        // probe 4 wet over dry 1-3: fault (slosh 2 s)
        RUN_UNTIL(fault_bits(), 6000);
        tg = count_toggles(25, 2000);
        OKF(fault_bits() == 0x0008 && tg >= 19 && tg <= 21, "probe-order fault: %d toggles in 2 s (5 Hz = 20)", tg);
    }

    printf("\n%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
