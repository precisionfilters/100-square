// Host test: level8 firmware 1.0 - probe drive and synchronous detection,
// threshold/hysteresis, slosh delay, probe-order faults, level, probes fitted,
// LEDs, settings in flash, Modbus RTU tables and USB commands.
//
// The analog front end is simulated in adc_read(): the probe selected by
// GP13-15 (through the 74HC4051 table from level8/README.md) reads
// 2048 + DC offset +/- swing/2 depending on the drive pin GP27, plus optional
// noise and 50 Hz hum. For the first 4 samples after the analog switch moves
// it returns rubbish (full-scale swing), which the firmware must throw away.
// The drive timer callback is called directly, one tick per half drive cycle.
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// capture what the firmware prints (USB replies) while still showing it
static char cap[8192];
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

// ---- simulated analog front end ---------------------------------------------
static const int Y_OF_PROBE[8] = {4, 6, 7, 5, 3, 0, 1, 2};   // README: P1 = Y4 ... P8 = Y2
static int swing[8];             // what the liquid makes probe n's node do, counts p-p
static int dc_offset, noise, hum, garbage = 4;
static int adc_on, adc_gpio_pin = -1, adc_ch = -1;
static long samples[8];
static int last_y = -1, since_switch;
static uint32_t lcg = 12345;

void adc_init(void) { adc_on = 1; }
void adc_gpio_init(unsigned g) { adc_gpio_pin = (int)g; }
void adc_select_input(unsigned i) { adc_ch = (int)i; }

uint16_t adc_read(void) {
    if (!adc_on || adc_gpio_pin != 26 || adc_ch != 0) return 0;
    int y = pins[13] | pins[14] << 1 | pins[15] << 2;
    if (y != last_y) {
        last_y = y;
        since_switch = 0;
    }
    since_switch++;
    int p = 0;
    while (Y_OF_PROBE[p] != y) p++;
    samples[p]++;
    bool hi = pins[27];
    int v;
    if (since_switch <= garbage) {
        v = hi ? 4095 : 0;                   // analog switch / node still settling
    } else {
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

// ---- simulated repeating timer ----------------------------------------------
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

// One timer tick (half a drive cycle) followed by a main-loop pass.
static void step(void) {
    if (tmr_cb) {
        T_us += (uint32_t)(tmr_delay < 0 ? -tmr_delay : tmr_delay);
        if (!tmr_cb(tmr)) check(false, "drive callback asked to stop");
    } else {
        T_us += 1000;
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

// Wait until every fitted probe has k new readings.
static void fresh(uint32_t k) {
    uint32_t start[8];
    for (int p = 0; p < 8; p++) start[p] = raw_count[p];
    uint32_t t0 = T_us;
    for (;;) {
        bool done = true;
        for (int p = 0; p < fitted(); p++)
            if (raw_count[p] - start[p] < k) done = false;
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

static uint8_t led_bits(void) {
    uint8_t v = 0;
    for (int p = 0; p < 8; p++) v |= (uint8_t)(pins[2 + p] << p);
    return v;
}

static void set_swings(int a, int b, int c, int d, int e, int f, int g, int h) {
    int v[8] = {a, b, c, d, e, f, g, h};
    memcpy(swing, v, sizeof v);
}

// ---- Modbus helpers -----------------------------------------------------------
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

static uint16_t mb_reg(uint8_t fc, uint16_t a) {
    uint16_t v = 0xDEAD;
    mb_read(fc, a, 1, &v);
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
    uint8_t r[7 + 2 * 16];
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

static bool starts(const char *s, const char *with) { return strncmp(s, with, strlen(with)) == 0; }

int main(void) {
    char msg[160];
    uint16_t v[16];
    memset(stub_flash, 0xFF, sizeof stub_flash);

    // =====================================================================
    printf("\n-- power-up (tank filled to probe 3)\n");
    set_swings(3000, 3000, 3000, 0, 0, 0, 0, 0);
    board_init();
    check(drive_low_at_add, "GP27 (drive) low before the drive timer starts");
    check(tmr_cb != NULL && tmr_delay == -500, "drive timer every 500 us = 1 kHz drive");
    check(adc_on && adc_gpio_pin == 26 && adc_ch == 0, "ADC0 on GP26");
    check(led_bits() == 0, "LEDs off at start-up");
    check(memcmp(hold, HOLD_DEFAULT, sizeof hold) == 0 && hold[0] == 300 && hold[8] == 70 &&
              hold[9] == 20 && hold[10] == 1000 && hold[11] == 8,
          "blank flash: defaults (300, 70 %, 2 s, 1000 Hz, 8 probes)");
    fresh(1);
    check(wet_bits() == 0x07 && changing_bits() == 0 && level() == 3,
          "first readings reported at once: probes 1-3 wet, level 3");
    check(T_us < 400000, "within one sweep (< 400 ms)");
    run_ms(10);
    check(led_bits() == 0x07, "LED1-3 on");

    // =====================================================================
    printf("\n-- channel mapping (one probe wet at a time)\n");
    check(set_hold(H_SLOSH, 0), "slosh delay 0 for now");
    for (int k = 0; k < 8; k++) {
        memset(swing, 0, sizeof swing);
        swing[k] = 3000 + 100 * k;
        fresh(2);
        bool others = true;
        for (int p = 0; p < 8; p++)
            if (p != k && raw_swing[p] != 0) others = false;
        snprintf(msg, sizeof msg, "probe %d (74HC4051 Y%d) reads %u, all others 0", k + 1, Y_OF_PROBE[k],
                 raw_swing[k]);
        check(raw_swing[k] == 3000 + 100 * k && others, msg);
        check(wet_bits() == (1u << k), "only that probe wet");
    }
    printf("  (the first 2 cycles after each switch are rubbish in the model: a dry probe still reads 0)\n");
    garbage = 6;                              // 3 rubbish cycles: one gets through
    memset(swing, 0, sizeof swing);
    fresh(2);
    snprintf(msg, sizeof msg, "model check: a 3rd rubbish cycle shows (probe 1 reads %u = 4095/32)",
             raw_swing[0]);
    check(raw_swing[0] == 4095 / 32, msg);
    garbage = 4;

    // =====================================================================
    printf("\n-- swing measurement with DC offset, noise and 50 Hz hum\n");
    set_swings(0, 150, 700, 1500, 2700, 3000, 3200, 400);
    dc_offset = 200;
    noise = 20;
    hum = 150;
    fresh(2);
    for (int p = 0; p < 8; p++) {
        int err = (int)raw_swing[p] - swing[p];
        snprintf(msg, sizeof msg, "probe %d: swing %d reads %u (error %+d, allowed 15)", p + 1, swing[p],
                 raw_swing[p], err);
        check(abs(err) <= 15, msg);
    }
    memset(swing, 0, sizeof swing);
    dc_offset = -300;
    noise = 30;
    hum = 600;
    fresh(2);
    {   unsigned worst = 0;
        for (int p = 0; p < 8; p++) worst = raw_swing[p] > worst ? raw_swing[p] : worst;
        snprintf(msg, sizeof msg, "dry probes with 600-count hum and -300 offset: worst %u (< 60)", worst);
        check(worst < 60 && wet_bits() == 0, msg); }
    dc_offset = noise = hum = 0;
    set_swings(4000, 4095, 1, 0, 0, 0, 0, 0);
    fresh(2);
    snprintf(msg, sizeof msg, "full scale: 4000 -> %u, 4095 (clipped by the ADC) -> %u, 1 -> %u",
             raw_swing[0], raw_swing[1], raw_swing[2]);
    check(raw_swing[0] == 4000 && raw_swing[1] == 4094 && raw_swing[2] == 1, msg);

    // =====================================================================
    printf("\n-- timer glitches (late / bunched ticks restart the settling)\n");
    set_swings(3000, 3000, 3000, 0, 0, 0, 0, 0);
    fresh(2);
    RUN_UNTIL(drv.n == 10 && !drv.level, 200);
    T_us += 1700;                             // 3.4 half periods late (interrupts were off)
    tmr_cb(tmr);
    check(drv.settle <= 1 && drv.n == 10, "late tick: settling restarts, nothing averaged");
    RUN_UNTIL(drv.n == 15 && drv.level, 200);
    T_us += 3;                                // catch-up tick right after the last
    tmr_cb(tmr);
    check(drv.settle == 0 && drv.n == 15, "bunched tick: settling restarts");
    fresh(2);
    check(raw_swing[0] == 3000 && raw_swing[3] == 0, "readings still right afterwards");

    // =====================================================================
    printf("\n-- threshold and hysteresis (probe 4, slosh delay 0)\n");
    {   struct { int s; bool wet; const char *what; } seq[] = {
            {300, false, "300: not above 300, dry"},
            {301, true, "301: wet"},
            {250, true, "250: still wet (hysteresis)"},
            {210, true, "210: still wet (dry below 70 % = 210)"},
            {209, false, "209: dry"},
            {300, false, "300: still dry"},
            {2000, true, "2000: wet"},
        };
        for (size_t i = 0; i < sizeof seq / sizeof seq[0]; i++) {
            swing[3] = seq[i].s;
            fresh(2);
            check(pr[3].wet == seq[i].wet && pr[3].raw_wet == seq[i].wet, seq[i].what);
        } }
    check(mb_write1(3, 1000) == 0, "probe 4 threshold 1000 (HR3)");
    swing[3] = 900;
    fresh(2);
    check(pr[3].wet, "900 with threshold 1000 (dry below 700): still wet");
    swing[3] = 699; fresh(2);
    check(!pr[3].wet, "699: dry");
    swing[3] = 1000; fresh(2);
    check(!pr[3].wet, "1000: not above 1000, still dry");
    check(hold[2] == 300 && pr[2].wet, "probe 3 keeps its own threshold of 300");
    swing[3] = 1001; fresh(2);
    check(pr[3].wet, "1001: wet");
    swing[3] = 700; fresh(2);
    check(pr[3].wet, "700: still wet");
    swing[3] = 699; fresh(2);
    check(!pr[3].wet, "699: dry");
    check(mb_write1(3, 300) == 0 && mb_write1(8, 100) == 0, "threshold 300, hysteresis 100 %");
    swing[3] = 301; fresh(2);
    check(pr[3].wet, "301: wet");
    swing[3] = 299; fresh(2);
    check(!pr[3].wet, "299: dry (no hysteresis)");
    check(mb_write1(8, 50) == 0, "hysteresis 50 %");
    swing[3] = 400; fresh(2);
    swing[3] = 151; fresh(2);
    check(pr[3].wet, "151 at 50 %: still wet");
    swing[3] = 149; fresh(2);
    check(!pr[3].wet, "149: dry");
    check(mb_write1(8, 70) == 0, "hysteresis back to 70 %");

    // =====================================================================
    printf("\n-- slosh delay 2 s\n");
    set_swings(3000, 3000, 3000, 0, 0, 0, 0, 0);
    fresh(2);
    check(mb_write1(9, 20) == 0 && hold[H_SLOSH] == 20, "HR9 slosh delay = 20 (2 s)");
    {   uint32_t t0 = T_us;
        swing[3] = 3000;
        RUN_UNTIL(pr[3].changing, 1000);
        uint32_t tc = pr[3].change_ms;
        snprintf(msg, sizeof msg, "changing bit set at the next reading (after %u ms)", (unsigned)((T_us - t0) / 1000));
        check(pr[3].changing && T_us - t0 < 400000, msg);
        check(changing_bits() == 0x08 && !pr[3].wet && level() == 3, "changing = 08, still dry, level 3");
        RUN_UNTIL(now_ms() - tc >= 1990, 3000);
        check(!pr[3].wet && pr[3].changing, "1.99 s later: still dry, still changing");
        RUN_UNTIL(pr[3].wet, 200);
        snprintf(msg, sizeof msg, "reported wet %u ms after the change was seen", (unsigned)(now_ms() - tc));
        check(pr[3].wet && now_ms() - tc >= 2000 && now_ms() - tc <= 2001, msg);
        check(!pr[3].changing && changing_bits() == 0 && level() == 4, "changing cleared, level 4"); }
    {   printf("  slosh: probe 5 wet for 1 s only\n");
        swing[4] = 3000;
        RUN_UNTIL(pr[4].changing, 1000);
        run_ms(1000);
        swing[4] = 0;
        bool ever = false;
        uint32_t end = T_us + 3000000u;
        while ((int32_t)(T_us - end) < 0) {
            step();
            if (pr[4].wet) ever = true;
        }
        check(!ever && !pr[4].changing && level() == 4, "never reported wet, changing cleared"); }
    {   printf("  going dry also waits: probe 4 dry\n");
        swing[3] = 0;
        RUN_UNTIL(pr[3].changing, 1000);
        uint32_t tc = pr[3].change_ms;
        check(pr[3].wet && pr[3].changing, "still wet while changing");
        RUN_UNTIL(!pr[3].wet, 3000);
        check(now_ms() - tc >= 2000 && now_ms() - tc <= 2001 && level() == 3, "dry after 2 s, level 3"); }
    {   printf("  slosh delay 5 s: LED blinks at 1 Hz while changing\n");
        check(mb_write1(9, 50) == 0, "HR9 = 50 (5 s)");
        swing[3] = swing[4] = 3000;
        RUN_UNTIL(pr[3].changing && pr[4].changing, 1000);
        uint16_t c = mb_reg(4, 2);
        check(c == 0x18, "IR2 changing bits = 0018");
        int tg = count_toggles(6, 3000);    // LED5 = GP6
        snprintf(msg, sizeof msg, "LED5 toggles %d times in 3 s (1 Hz = 6)", tg);
        check(tg >= 5 && tg <= 7, msg);
        RUN_UNTIL(pr[3].wet && pr[4].wet, 3000);
        tg = count_toggles(6, 1000);
        check(tg == 0 && pins[6], "LED5 on solid once wet");
        check(led_bits() == 0x1F, "LED1-5 on, LED6-8 off"); }

    // =====================================================================
    printf("\n-- probe-order faults (slosh delay 1 s)\n");
    check(mb_write1(9, 10) == 0, "HR9 = 10 (1 s)");
    {   swing[2] = swing[3] = 0;               // probes 3, 4 dry; 5 still wet
        RUN_UNTIL(!pr[2].wet || !pr[3].wet, 3000);
        uint32_t tg = now_ms();
        check(fault_bits() == 0, "gap appears: no fault yet");
        RUN_UNTIL(fault_bits() & 0x10, 3000);
        snprintf(msg, sizeof msg, "fault on probe 5 %u ms after the gap appeared", (unsigned)(now_ms() - tg));
        check(now_ms() - tg >= 1000 && now_ms() - tg <= 1001, msg);
        RUN_UNTIL(!pr[2].wet && !pr[3].wet, 1000);
        run_ms(100);
        check(fault_bits() == 0x10 && wet_bits() == 0x13 && level() == 2, "fault 10, wet 13, level 2");
        int n = mb_read(4, 0, 4, v);
        check(n == 4 && v[0] == 0x13 && v[1] == 0x10 && v[2] == 0 && v[3] == 2, "IR0-3 = 0013 0010 0000 0002");
        n = mb_read(2, 0, 8, v);
        check(n == 8 && v[0] && v[1] && !v[2] && !v[3] && v[4] && !v[5] && !v[6] && !v[7],
              "discrete inputs 0-7 = wet probes 1, 2, 5");
        int tgl = count_toggles(6, 2000);
        snprintf(msg, sizeof msg, "LED5 toggles %d times in 2 s (5 Hz = 20)", tgl);
        check(tgl >= 19 && tgl <= 21, msg);
        check((led_bits() & 0xEF) == 0x03, "LED1, 2 on; LED3, 4, 6-8 off");
        swing[2] = 3000;
        RUN_UNTIL(pr[2].wet, 3000);
        run_ms(50);
        check(fault_bits() == 0x10, "probe 3 wet again, probe 4 still dry: fault stays");
        swing[3] = 3000;
        RUN_UNTIL(pr[3].wet, 3000);
        check(fault_bits() == 0 && level() == 5, "probe 4 wet: gap closed, fault clears at once, level 5");
        run_ms(20);
        check(pins[6], "LED5 back on solid"); }
    {   printf("  fault clears when the probe above the gap goes dry\n");
        swing[6] = 3000;                         // probe 7 wet, probe 6 dry
        RUN_UNTIL(fault_bits(), 5000);
        check(fault_bits() == 0x40 && level() == 5, "fault on probe 7, level 5");
        swing[6] = 0;
        RUN_UNTIL(!pr[6].wet, 3000);
        check(fault_bits() == 0, "probe 7 dry: fault cleared"); }
    {   printf("  two probes above the gap\n");
        swing[6] = swing[7] = 3000;
        RUN_UNTIL(fault_bits() == 0xC0, 5000);
        check(fault_bits() == 0xC0 && level() == 5, "faults on probes 7 and 8 (gap at 6)");
        check(mb_reg(4, 1) == 0xC0, "IR1 = 00C0");
        swing[5] = 3000;
        RUN_UNTIL(level() == 8, 3000);
        check(fault_bits() == 0 && wet_bits() == 0xFF, "probe 6 wet: level 8, no faults"); }
    {   printf("  wet above a gap for less than the slosh delay\n");
        swing[5] = swing[6] = swing[7] = 0;
        RUN_UNTIL(wet_bits() == 0x1F && !changing_bits(), 5000);
        swing[6] = 3000;                        // probe 7 first ...
        run_ms(300);
        swing[5] = 3000;                        // ... probe 6 300 ms later (filling)
        bool f = false;
        uint32_t end = T_us + 3000000u;
        while ((int32_t)(T_us - end) < 0) {
            step();
            if (fault_bits()) f = true;
        }
        check(!f && level() == 7, "no fault, level 7"); }

    // =====================================================================
    printf("\n-- probes fitted\n");
    {   set_swings(0, 0, 0, 0, 3000, 3000, 3000, 3000);
        int adds = tmr_adds;
        check(mb_write1(11, 4) == 0 && hold[H_FITTED] == 4, "HR11 = 4");
        check(tmr_adds == adds + 1 && tmr_cb, "drive restarted");
        check((wet_bits() & 0xF0) == 0 && (fault_bits() | changing_bits()) == 0, "probes 5-8 cleared at once");
        memset(samples, 0, sizeof samples);
        fresh(2);
        check(samples[4] == 0 && samples[5] == 0 && samples[6] == 0 && samples[7] == 0 && samples[0] > 0 &&
                  samples[3] > 0,
              "only probes 1-4 sampled");
        RUN_UNTIL(wet_bits() == 0, 3000);
        run_ms(3000);
        check(wet_bits() == 0 && fault_bits() == 0 && changing_bits() == 0 && level() == 0,
              "probes 5-8 wet in the model: ignored (no wet, no fault), level 0");
        int n = mb_read(4, 4, 8, v);
        check(n == 8 && v[4] == 0 && v[5] == 0 && v[6] == 0 && v[7] == 0, "IR8-11 (raw 5-8) = 0");
        n = mb_read(2, 0, 8, v);
        check(n == 8 && !v[4] && !v[5] && !v[6] && !v[7], "discrete inputs 4-7 = 0");
        int tg = 0;
        uint8_t last = led_bits();
        for (int i = 0; i < 2000; i++) {
            step();
            if ((led_bits() ^ last) & 0xF0) tg++;
            last = led_bits();
        }
        check(tg == 0 && (led_bits() & 0xF0) == 0, "LED5-8 stay off");
        check(strcmp(usbq("R?"), "R 0 0 0 0 0 0 0 0\n") == 0, "USB R? shows 0 for probes 5-8");
        set_swings(3000, 3000, 3000, 3000, 3000, 3000, 3000, 3000);
        RUN_UNTIL(level() == 4, 3000);
        check(level() == 4 && fault_bits() == 0, "probes 1-4 wet: level 4 (of 4)");
        check(mb_write1(11, 8) == 0, "HR11 = 8");
        RUN_UNTIL(pr[4].primed && pr[5].primed && pr[6].primed && pr[7].primed, 1000);
        check(wet_bits() == 0xFF && changing_bits() == 0 && level() == 8 && fault_bits() == 0,
              "newly fitted probes report their first reading at once: level 8");
        check(mb_write1(11, 1) == 0, "HR11 = 1");
        memset(samples, 0, sizeof samples);
        fresh(3);
        bool only1 = samples[0] > 0;
        for (int p = 1; p < 8; p++) if (samples[p]) only1 = false;
        check(only1 && wet_bits() == 0x01 && level() == 1, "1 probe fitted: only probe 1 sampled, level 1");
        check(mb_write1(11, 8) == 0, "HR11 = 8 again"); }

    // =====================================================================
    printf("\n-- drive frequency\n");
    set_swings(3000, 2000, 1000, 500, 0, 3500, 100, 2500);
    {   const int fs[] = {500, 100, 2000, 1000};
        for (int i = 0; i < 4; i++) {
            int f = fs[i];
            snprintf(msg, sizeof msg, "HR10 = %d Hz", f);
            check(mb_write1(10, (uint16_t)f) == 0, msg);
            snprintf(msg, sizeof msg, "timer every %d us", 500000 / f);
            check(tmr_cb && tmr_delay == -(int64_t)(500000 / f), msg);
            fresh(2);
            bool ok = true;
            for (int p = 0; p < 8; p++) if (raw_swing[p] != swing[p]) ok = false;
            check(ok, "readings right at this frequency");
            int tg = count_toggles(27, 100);
            snprintf(msg, sizeof msg, "GP27 toggles %d times in 100 ms (expect %d)", tg, f / 5);
            check(tg == f / 5, msg);
        } }
    check(mb_write1(10, 99) == 3 && mb_write1(10, 2001) == 3 && hold[H_FREQ] == 1000 && tmr_delay == -500,
          "99 and 2001 Hz refused (exception 03), still 1000 Hz");

    // =====================================================================
    printf("\n-- Modbus tables\n");
    set_swings(3000, 3000, 3000, 0, 0, 0, 0, 0);
    RUN_UNTIL(level() == 3 && !changing_bits(), 5000);
    {   int n = mb_read(1, 0, 1, v);
        check(n == -2, "FC1 read coil 0: exception 02 (no coils)");
        uint8_t r5[] = {1, 5, 0, 0, 0xFF, 0};
        bus("FC5 coil 0 on", r5, 6);
        uint8_t w5[] = {1, 0x85, 2};
        check(reply_is(w5, 3), "FC5: exception 02");
        uint8_t r15[] = {1, 15, 0, 0, 0, 1, 1, 1};
        bus("FC15 coil 0", r15, 8);
        uint8_t w15[] = {1, 0x8F, 2};
        check(reply_is(w15, 3), "FC15: exception 02");
        n = mb_read(2, 0, 8, v);
        check(n == 8 && v[0] && v[1] && v[2] && !v[3] && !v[7], "FC2 DI 0-7 = 1 1 1 0 0 0 0 0");
        check(mb_read(2, 2, 1, v) == 1 && v[0] == 1, "FC2 DI 2 alone = 1");
        check(mb_read(2, 0, 9, v) == -2, "FC2 DI 0-8: exception 02");
        check(mb_read(2, 8, 1, v) == -2, "FC2 DI 8: exception 02");
        n = mb_read(4, 0, 12, v);
        check(n == 12 && v[0] == 7 && v[1] == 0 && v[2] == 0 && v[3] == 3 && v[4] == 3000 && v[5] == 3000 &&
                  v[6] == 3000 && v[7] == 0 && v[11] == 0,
              "FC4 IR0-11: wet 7, fault 0, changing 0, level 3, raw 3000 3000 3000 0 ...");
        swing[7] = 1234;
        fresh(2);
        check(mb_reg(4, 11) == 1234, "IR11 = raw swing of probe 8 (1234)");
        swing[7] = 0;
        check(mb_read(4, 0, 13, v) == -2, "FC4 IR0-12: exception 02");
        check(mb_read(4, 12, 1, v) == -2, "FC4 IR12: exception 02");
        n = mb_read(4, 100, 4, v);
        check(n == 4 && v[0] == 0x0100 && v[3] == MB_BOARD_LEVEL8, "IR100 = 0100 (1.0), IR103 = 4 (level8)");
        n = mb_read(3, 0, 12, v);
        check(n == 12 && v[0] == 300 && v[3] == 300 && v[8] == 70 && v[9] == 10 && v[10] == 1000 && v[11] == 8,
              "FC3 HR0-11 = 300 x8, 70, 10, 1000, 8");
        check(mb_read(3, 0, 13, v) == -2, "FC3 HR0-12: exception 02");
        check(mb_read(3, 12, 1, v) == -2, "FC3 HR12: exception 02");
        n = mb_read(3, 100, 2, v);
        check(n == 2 && v[0] == 1 && v[1] == 192, "HR100-101 = address 1, 19200");

        struct { uint16_t a, v; int ex; } w[] = {
            {0, 0, 3}, {0, 1, 0}, {0, 4095, 0}, {0, 4096, 3}, {7, 500, 0}, {7, 65535, 3},
            {8, 0, 3}, {8, 1, 0}, {8, 100, 0}, {8, 101, 3}, {8, 70, 0},
            {9, 0, 0}, {9, 65535, 0}, {9, 10, 0},
            {10, 99, 3}, {10, 100, 0}, {10, 2000, 0}, {10, 2001, 3}, {10, 1000, 0},
            {11, 0, 3}, {11, 1, 0}, {11, 8, 0}, {11, 9, 3},
            {0, 300, 0}, {7, 300, 0}, {12, 1, 2}, {99, 1, 2},
        };
        bool all = true;
        for (size_t i = 0; i < sizeof w / sizeof w[0]; i++) {
            int ex = mb_write1(w[i].a, w[i].v);
            if (ex != w[i].ex) {
                snprintf(msg, sizeof msg, "FC6 HR%u = %u: got %d, want %d", w[i].a, w[i].v, ex, w[i].ex);
                check(false, msg);
                all = false;
            }
        }
        check(all, "FC6 ranges: thresholds 1-4095, hysteresis 1-100, slosh 0-65535, 100-2000 Hz, 1-8 probes");

        uint16_t all12[12] = {310, 320, 330, 340, 350, 360, 370, 380, 75, 15, 800, 7};
        check(mb_write_n(0, 12, all12) == 0, "FC16 HR0-11 in one go");
        check(memcmp(hold, all12, sizeof all12) == 0 && tmr_delay == -625, "all 12 set (800 Hz = 625 us ticks)");
        n = mb_read(3, 0, 12, v);
        check(n == 12 && memcmp(v, all12, sizeof all12) == 0, "FC3 reads them back");
        uint16_t bad[3] = {200, 50, 0};
        check(mb_write_n(8, 3, bad) == 3, "FC16 HR8-10 with 0 Hz: exception 03");
        uint16_t defs[12] = {300, 300, 300, 300, 300, 300, 300, 300, 70, 10, 1000, 8};
        check(mb_write_n(0, 12, defs) == 0 && memcmp(hold, defs, sizeof defs) == 0, "FC16 back to defaults (1 s slosh)");
        check(mb_write_n(11, 2, defs) == 2, "FC16 HR11-12: exception 02");

        uint8_t bc[] = {0, 6, 0, 9, 0, 5};
        bus("broadcast FC6 HR9 = 5", bc, 6);
        check(tx_n == 0 && hold[H_SLOSH] == 5, "no reply, slosh delay 0.5 s");
        check(mb_write1(9, 10) == 0, "slosh back to 1 s"); }

    // =====================================================================
    printf("\n-- settings in flash\n");
    {   const uint32_t off = SET_OFFSET;
        const settings_t *fs = (const settings_t *)(stub_flash + off);
        check(off == 65536 - 2 * 4096, "settings sector just below the Modbus one");
        run_ms(2100);                           // let the pending save happen
        check(fs->magic == SET_MAGIC && fs->hold[H_SLOSH] == 10, "earlier changes are in flash");
        uint8_t mbsec[4096];
        memcpy(mbsec, stub_flash + 65536 - 4096, sizeof mbsec);
        stub_flash[off + 200] = 0x5A;           // marker: an erase wipes it
        int cancels = tmr_cancels, adds = tmr_adds;
        check(mb_write1(0, 555) == 0, "HR0 = 555");
        run_ms(1900);
        check(stub_flash[off + 200] == 0x5A && fs->hold[0] == 300, "not saved 1.9 s after the change");
        check(mb_write1(1, 444) == 0, "HR1 = 444");
        run_ms(1900);
        check(stub_flash[off + 200] == 0x5A, "another change restarts the 2 s");
        run_ms(200);
        check(stub_flash[off + 200] == 0xFF && fs->magic == SET_MAGIC && fs->version == SET_VERSION &&
                  fs->hold[0] == 555 && fs->hold[1] == 444 && fs->check == settings_check(fs),
              "saved 2 s after the last change (magic, version, checksum)");
        check(tmr_cancels == cancels + 1 && tmr_adds == adds + 1 && tmr_cb && tmr_delay == -500,
              "drive stopped for the flash write and restarted at 1 kHz");
        check(memcmp(mbsec, stub_flash + 65536 - 4096, sizeof mbsec) == 0, "Modbus settings sector untouched");
        fresh(2);
        check(raw_swing[0] == 3000 && raw_swing[3] == 0, "readings carry on after the write");
        stub_flash[off + 200] = 0x5A;
        check(mb_write1(0, 555) == 0, "HR0 = 555 again (no change)");
        run_ms(2500);
        check(stub_flash[off + 200] == 0x5A, "an unchanged value doesn't rewrite the flash");

        uint16_t saved[N_HOLD];
        memcpy(saved, hold, sizeof saved);
        settings_t good;
        memcpy(&good, fs, sizeof good);
        memset(hold, 0, sizeof hold);
        load_settings();
        check(memcmp(hold, saved, sizeof saved) == 0, "after a reset the settings come back from flash");
        stub_flash[off + 10] ^= 0x01;           // flip a bit of hold[1]
        load_settings();
        check(memcmp(hold, HOLD_DEFAULT, sizeof hold) == 0, "bad checksum: defaults");
        settings_t s = good;
        s.version = 2;
        s.check = settings_check(&s);
        memcpy(stub_flash + off, &s, sizeof s);
        load_settings();
        check(memcmp(hold, HOLD_DEFAULT, sizeof hold) == 0, "other version: defaults");
        s = good;
        s.hold[H_FREQ] = 50;
        s.check = settings_check(&s);
        memcpy(stub_flash + off, &s, sizeof s);
        load_settings();
        check(memcmp(hold, HOLD_DEFAULT, sizeof hold) == 0, "value out of range: defaults");
        memset(stub_flash + off, 0xFF, 4096);
        load_settings();
        check(memcmp(hold, HOLD_DEFAULT, sizeof hold) == 0, "erased sector: defaults");
        memcpy(stub_flash + off, &good, sizeof good);
        load_settings();
        check(memcmp(hold, saved, sizeof saved) == 0, "good copy back: settings again");
        drive_start();

        uint8_t mine[64];
        memcpy(mine, stub_flash + off, sizeof mine);
        usbq("M 1 9600");
        usbq("M 1 19200");
        check(memcmp(mine, stub_flash + off, sizeof mine) == 0 && mb_address() == 1 && mb_baud() == 19200,
              "a Modbus address/baud save leaves our sector alone"); }

    // =====================================================================
    printf("\n-- USB commands\n");
    {   check(mb_write1(9, 0) == 0 && mb_write1(0, 300) == 0 && mb_write1(1, 300) == 0, "slosh 0, thresholds 300");
        set_swings(3000, 2500, 1000, 0, 0, 0, 0, 77);
        fresh(2);
        unsigned r[8];
        const char *o = usbq("R?");
        int n = sscanf(o, "R %u %u %u %u %u %u %u %u", &r[0], &r[1], &r[2], &r[3], &r[4], &r[5], &r[6], &r[7]);
        check(n == 8 && r[0] == 3000 && r[1] == 2500 && r[2] == 1000 && r[3] == 0 && r[7] == 77, "R? raw swings");
        check(strcmp(usbq("r"), o) == 0 || starts(cap, "R 3000"), "r (lower case, no ?) too");
        check(strcmp(usbq("S?"), "S 07 00 00 3\n") == 0, "S? -> S 07 00 00 3");
        check(strcmp(usbq("T 3 500"), "OK\n") == 0 && hold[2] == 500, "T 3 500");
        check(strcmp(usbq("T?"), "T 300 300 500 300 300 300 300 300\n") == 0, "T? lists all 8");
        check(strcmp(usbq("t 0 400"), "OK\n") == 0 && hold[0] == 400 && hold[7] == 400, "T 0 400 sets all");
        check(starts(usbq("T 9 100"), "ERR"), "T 9 100: ERR");
        check(starts(usbq("T 1 0"), "ERR"), "T 1 0: ERR");
        check(starts(usbq("T 1 4096"), "ERR"), "T 1 4096: ERR");
        check(starts(usbq("T 1"), "ERR"), "T 1: ERR");
        check(starts(usbq("T X 5"), "ERR") && hold[0] == 400, "T X 5: ERR");
        check(strcmp(usbq("T 0 300"), "OK\n") == 0, "T 0 300");
        check(strcmp(usbq("H 80"), "OK\n") == 0 && hold[H_HYST] == 80, "H 80");
        check(strcmp(usbq("H?"), "H 80\n") == 0, "H? -> H 80");
        check(starts(usbq("H 0"), "ERR") && starts(usbq("H 101"), "ERR") && hold[H_HYST] == 80, "H 0, H 101: ERR");
        check(strcmp(usbq("H 70"), "OK\n") == 0, "H 70");
        check(strcmp(usbq("D 5"), "OK\n") == 0 && hold[H_SLOSH] == 5, "D 5");
        check(strcmp(usbq("D?"), "D 5\n") == 0, "D? -> D 5");
        check(starts(usbq("D 70000"), "ERR") && starts(usbq("D -1"), "ERR"), "D 70000, D -1: ERR");
        check(strcmp(usbq("F 500"), "OK\n") == 0 && tmr_delay == -1000, "F 500: 1000 us ticks");
        check(strcmp(usbq("F?"), "F 500\n") == 0, "F? -> F 500");
        check(starts(usbq("F 99"), "ERR") && starts(usbq("F 2001"), "ERR") && hold[H_FREQ] == 500, "F 99, F 2001: ERR");
        check(strcmp(usbq("F 1000"), "OK\n") == 0 && tmr_delay == -500, "F 1000");
        check(strcmp(usbq("N 6"), "OK\n") == 0 && hold[H_FITTED] == 6, "N 6");
        check(strcmp(usbq("N?"), "N 6\n") == 0, "N? -> N 6");
        check(starts(usbq("N 0"), "ERR") && starts(usbq("N 9"), "ERR"), "N 0, N 9: ERR");
        fresh(2);
        check(strcmp(usbq("R?"), "R 3000 2500 1000 0 0 0 0 0\n") == 0, "R? with 6 fitted: probe 7, 8 read 0");
        check(strcmp(usbq("N 8"), "OK\n") == 0, "N 8");
        check(strcmp(usbq("D 0"), "OK\n") == 0, "D 0");
        fresh(2);

        check(strcmp(usbq("E 0"), "OK\n") == 0 && !events_on, "E 0: events off");
        cap_n = 0; cap[0] = 0;
        swing[3] = 3000;
        fresh(2);
        check(level() == 4 && cap_n == 0, "no event line with events off");
        check(strcmp(usbq("E 1"), "OK\n") == 0 && events_on, "E 1: events on");
        cap_n = 0; cap[0] = 0;
        swing[3] = 0;
        fresh(2);
        check(strcmp(cap, "S 07 00 00 3\n") == 0, "event line S 07 00 00 3 when probe 4 went dry");
        check(starts(usbq("E 2"), "ERR"), "E 2: ERR");

        unsigned a, b, g, bad;
        n = sscanf(usbq("M?"), "M %u %u %u %u", &a, &b, &g, &bad);
        check(n == 4 && a == 1 && b == 19200 && g > 50, "M? -> address 1, 19200, frame counts");
        check(strcmp(usbq("M 12 38400"), "OK\n") == 0 && mb_address() == 12 && mb_baud() == 38400, "M 12 38400");
        check(starts(usbq("M 248"), "ERR") && starts(usbq("M 5 1234"), "ERR") && starts(usbq("M"), "ERR"),
              "M 248, M 5 1234, M: ERR");
        check(strcmp(usbq("M 1 19200"), "OK\n") == 0 && mb_address() == 1, "M 1 19200");
        check(strcmp(usbq("P"), "OK\n") == 0, "P -> OK");
        check(strcmp(usbq("V?"), "level8 1.0\n") == 0, "V? -> level8 1.0");
        check(starts(usbq("?"), "R? | S? | T n v"), "? -> help");
        check(starts(usbq("help"), "R? | S?"), "HELP -> help");
        check(starts(usbq("h"), "R? | S?"), "H alone -> help");
        check(strcmp(usbq("X 1"), "ERR X 1\n") == 0, "X 1 -> ERR X 1");
        check(starts(usbq("S 1"), "ERR") && starts(usbq("R 1"), "ERR"), "S 1, R 1: ERR"); }

    // =====================================================================
    printf("\n-- onboard LED\n");
    {   int tg = count_toggles(25, 2000);
        snprintf(msg, sizeof msg, "GP25 toggles %d times in 2 s (slow blink = 4)", tg);
        check(tg >= 3 && tg <= 5, msg); }

    printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails != 0;
}
