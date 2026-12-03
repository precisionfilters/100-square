// Host test: ac2 firmware 1.1 - MCP3208 sampler (core 1, run inline here),
// zero-crossing windows, RMS / power / PF / neutral / frequency / phase,
// flags, LEDs, energy log, settings in flash, trims, Modbus map, USB commands.
// The MCP3208 is emulated below: sine waves with known amplitude and phase on
// the AMC3330 outputs and CT nodes, DC offsets, dithered 12-bit quantisation,
// 30-34 us per conversion (so the channels of a scan are skewed in time).
// Time is the simulated T_us of sim_bus.c (each conversion advances it),
// extended to 64 bits.
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// capture what the firmware prints (USB replies) while still showing it
static char usb_out[8192];
static size_t usb_len;
static int cap_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char b[512];
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    fputs(b, stdout);
    size_t k = strlen(b);
    if (usb_len + k < sizeof usb_out) {
        memcpy(usb_out + usb_len, b, k + 1);
        usb_len += k;
    }
    return n;
}
#define printf cap_printf
#define main fw_main
#include "main.c"
#undef main
#undef printf
#include "modbus_rtu.c"
#include "sim_bus.c"
// sim_bus.c's receive queue never rewinds; start each request at the front.
#define bus(label, req, n) (rq_h = rq_t = 0, bus(label, req, n))

#define PI 3.14159265358979323846

void gpio_put(uint p, bool v) { pins[p] = v; }
static int pin_func[30];
void gpio_set_function(uint p, int f) { pin_func[p] = f; }

static uint64_t t64;
static uint32_t t_last;
uint64_t time_us_64(void) {          // T_us (32 bit, wraps after 71 min) made monotonic
    t64 += (uint32_t)(T_us - t_last);
    t_last = T_us;
    return t64;
}

static void (*core1_entry)(void);
void multicore_launch_core1(void (*entry)(void)) { core1_entry = entry; }

// ---- the line, the loads and the board's analogue front end ---------------------------
static struct {
    double f;                        // Hz
    double vrms[2], vph[2];          // line volts, phase in degrees (L1 = 0, L2 = 180 normally)
    double irms[2], iang[2];         // amps, phase of the current against its own voltage (- = lagging)
    double ct_lead[2];               // CT output leads the real current by this, degrees
    double ct_rating[2];             // A per volt of the fitted CT
    double amc_off[2];               // DC offset on OUTP, volts
    double vmid;                     // CT sleeve / divider mid point, volts
    double vsup;                     // 12 V supply
    bool amc_dead[2];                // AMC high side not running: fail-safe output
    int adc_mode;                    // 0 OK, 1 MISO stuck high (no chip), 2 stuck low
    double conv_us;                  // time per conversion
    int jitter_us;                   // + 0..jitter per conversion
} sim;

static void sim_defaults(void) {
    memset(&sim, 0, sizeof sim);
    sim.f = 60.0;
    sim.vrms[0] = sim.vrms[1] = 120.0;
    sim.vph[1] = 180.0;
    sim.ct_rating[0] = sim.ct_rating[1] = 50.0;
    sim.amc_off[0] = 0.003;
    sim.amc_off[1] = -0.002;
    sim.vmid = 1.26;
    sim.vsup = 12.6;
    sim.conv_us = 30.0;
    sim.jitter_us = 4;
}

static uint32_t lcg = 12345;
static double rnd(void) {            // 0 .. 1
    lcg = lcg * 1664525u + 1013904223u;
    return (lcg >> 8) / 16777216.0;
}

static double volts_on(unsigned ch, double t) {
    double w = 2 * PI * sim.f * t;
    if (ch <= 3) {
        int k = ch / 2;
        double vin = sim.vrms[k] * sqrt(2.0) * sin(w + sim.vph[k] * PI / 180) / 221.0;
        if (sim.amc_dead[k]) vin = -1.25;
        return ch % 2 == 0 ? 1.44 + sim.amc_off[k] + vin : 1.44 - vin;
    }
    if (ch <= 5) {
        int k = ch - 4;
        double wt = 2 * PI * sim.f * 60e-6;                   // 10k || 15k x 10 nF low-pass at the node
        double i = sim.irms[k] * sqrt(2.0) * sin(w + (sim.vph[k] + sim.iang[k] + sim.ct_lead[k]) * PI / 180 - atan(wt)) / sqrt(1 + wt * wt);
        return sim.vmid + i / sim.ct_rating[k] * 1.5 / 2.5;   // 10k / 15k to VMID
    }
    if (ch == 6) return sim.vsup / 5.7;
    return 0.002;
}

// ---- MCP3208 emulation (SPI1) ------------------------------------------------------------
spi_inst_t *stub_spi1;
static unsigned spi_baud, spi_bits, spi_cpol = 9, spi_cpha = 9, spi_order;
static unsigned long spi_xfers, spi_bad_frames, spi_cs_high_errors, conv_count[8];

uint spi_init(spi_inst_t *s, uint baud) { (void)s; spi_baud = baud; return baud; }
void spi_set_format(spi_inst_t *s, uint bits, spi_cpol_t cpol, spi_cpha_t cpha, spi_order_t order) {
    (void)s; spi_bits = bits; spi_cpol = cpol; spi_cpha = cpha; spi_order = order;
}
int spi_write_read_blocking(spi_inst_t *s, const uint8_t *src, uint8_t *dst, size_t len) {
    (void)s;
    spi_xfers++;
    if (pins[SPI_CS]) spi_cs_high_errors++;
    double t = (time_us_64() + 5) * 1e-6;          // the chip samples ~5 us into the frame
    T_us += (uint32_t)(sim.conv_us + (sim.jitter_us ? (lcg >> 16) % (unsigned)(sim.jitter_us + 1) : 0));
    rnd();
    if (len != 3 || (src[0] & 0xF8) != 0 || !(src[0] & 0x04) || (src[1] & 0x3F) || src[2]) {
        spi_bad_frames++;
        memset(dst, 0xFF, len);
        return (int)len;
    }
    unsigned ch = ((src[0] & 1u) << 2) | (src[1] >> 6);
    bool single = src[0] & 0x02;
    conv_count[ch]++;
    if (sim.adc_mode == 1) { memset(dst, 0xFF, len); return (int)len; }
    if (sim.adc_mode == 2) { memset(dst, 0x00, len); return (int)len; }
    double c = floor(volts_on(ch, t) / 2.5 * 4096.0 + rnd());   // VREF 2.500 V
    if (!single) c = 0;
    unsigned code = c < 0 ? 0 : c > 4095 ? 4095 : (unsigned)c;
    dst[0] = 0xFF;                                    // DOUT still high-Z (pulled up)
    dst[1] = (uint8_t)(0xE0 | (code >> 8));           // high-Z, null bit, B11-B8
    dst[2] = (uint8_t)code;
    return (int)len;
}

// ---- helpers ------------------------------------------------------------------------
static void checkf(bool ok, const char *fmt, ...) {
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    check(ok, b);
}

static uint64_t next_poll;
static unsigned long scans_run;
// Run both "cores": the sampler back to back, core 0's loop every ~1 ms.
static void run_ms(double ms) {
    uint64_t end = time_us_64() + (uint64_t)(ms * 1000.0);
    while (time_us_64() < end) {
        ac_scan();
        scans_run++;
        if (time_us_64() >= next_poll) {
            ac_poll();
            next_poll = time_us_64() + 1000;
        }
    }
}
static void run_s(double s) { run_ms(s * 1000.0); }
static void settle(void) { run_ms(1300); }   // two whole 0.5 s windows after a change

static void apply_diag(void) {               // DIAG follows the AMC state (pulled up when OK)
    pins[DIAG_PINS[0]] = !sim.amc_dead[0];
    pins[DIAG_PINS[1]] = !sim.amc_dead[1];
}

static int ir(int a) { return mb_get_reg(MB_INPUT, (uint16_t)a); }
static int irs(int a) { return (int16_t)mb_get_reg(MB_INPUT, (uint16_t)a); }
static int hr(int a) { return mb_get_reg(MB_HOLDING, (uint16_t)a); }
static uint32_t ir32(int a) { return (uint32_t)ir(a) << 16 | (uint32_t)ir(a + 1); }
static bool st(int bit) { return (ir(0) >> bit) & 1; }
static double pct(double got, double want) { return fabs(got - want) / want * 100.0; }

// Modbus: one register read / write over the simulated bus
static int rd(uint8_t fc, uint16_t a) {
    uint8_t r[] = {1, fc, (uint8_t)(a >> 8), (uint8_t)a, 0, 1};
    char l[40];
    snprintf(l, sizeof l, "FC%u read %u", fc, a);
    bus(l, r, 6);
    if (tx_n == 7 && txcap[1] == fc) return (txcap[3] << 8) | txcap[4];
    return -1;
}
static int wr(uint16_t a, uint16_t v) {    // 0 = OK, else the exception code
    uint8_t r[] = {1, 6, (uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(v >> 8), (uint8_t)v};
    char l[40];
    snprintf(l, sizeof l, "FC6 HR%u = %d", a, (int)v);
    bus(l, r, 6);
    if (reply_is(r, 6)) return 0;
    if (tx_n == 5 && txcap[1] == 0x86) return txcap[2];
    return -1;
}
static bool is_ex(uint8_t fc, uint8_t code) { return tx_n == 5 && txcap[1] == (fc | 0x80) && txcap[2] == code; }

static const char *usb_cmd(const char *cmd) {
    usb_len = 0;
    usb_out[0] = 0;
    usb(cmd);
    return usb_out;
}
static bool usb_ok(const char *cmd) { return strcmp(usb_cmd(cmd), "OK\n") == 0; }

static void reboot(void) {
    T_us += 1000;
    ac_init();
    apply_diag();
    next_poll = time_us_64();
}

static bool log_valid(int slot) { e_rec_t r; return log_read(slot, &r); }
static int log_count(void) { int n = 0; for (int i = 0; i < LOG_SLOTS; i++) n += log_valid(i); return n; }
static double log_newest_e1_wh(void) {
    e_rec_t r, b = {0};
    bool any = false;
    for (int i = 0; i < LOG_SLOTS; i++)
        if (log_read(i, &r) && (!any || (int32_t)(r.seq - b.seq) > 0)) { b = r; any = true; }
    return any ? ((uint64_t)b.e_mwh[0][1] << 32 | b.e_mwh[0][0]) / 1000.0 : -1;
}

// LED seen on and seen off over a second (blinking), sampled every ~10 ms
static void led_watch(uint pin, bool *on, bool *off) {
    *on = *off = false;
    for (int k = 0; k < 100; k++) {
        run_ms(10);
        if (pins[pin]) *on = true; else *off = true;
    }
}
static const char *led_state(uint pin) {
    bool on, off;
    led_watch(pin, &on, &off);
    return on && off ? "blink" : on ? "on" : "off";
}

static void section(const char *s) { printf("\n---- %s\n", s); }

static void show(void) {
    printf("  V %.1f %.1f  I %.2f %.2f  N %.2f  P %d %d  S %u %u  PF %d %d  f %.2f  ph %.1f  st %04X\n",
           ir(1) / 10.0, ir(2) / 10.0, ir(3) / 100.0, ir(4) / 100.0, ir(5) / 100.0, irs(6), irs(7), ir(8), ir(9),
           irs(10), irs(11), ir(12) / 100.0, irs(13) / 10.0, ir(0));
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(stub_flash, 0xFF, sizeof stub_flash);
    sim_defaults();
    sim.vrms[0] = sim.vrms[1] = 0;            // no shore power yet

    section("power-up");
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_AC2);
    ac_init();
    apply_diag();
    multicore_launch_core1(core1_main);
    check(core1_entry == core1_main, "sampler launched on core 1");
    check(SET_OFFSET == 65536 - 8192 && LOG_OFFSET == SET_OFFSET - 2 * 4096, "flash: settings sector below the Modbus sector, 2 energy-log sectors below that");
    check(LOG_SLOTS == 32, "32 energy-log slots (one 256-byte page each)");
    check(spi_baud == 1000000 && spi_bits == 8 && spi_cpol == 0 && spi_cpha == 0 && spi_order == SPI_MSB_FIRST, "SPI1 1 MHz, 8 bit, mode 0, MSB first");
    check(pin_func[26] == GPIO_FUNC_SPI && pin_func[27] == GPIO_FUNC_SPI && pin_func[28] == GPIO_FUNC_SPI && pins[22] == 1, "GP26-28 = SPI1, CS GP22 idles high");
    check(hr(0) == 1040 && hr(1) == 1320 && hr(2) == 150 && hr(3) == 5000 && hr(4) == 50 && hr(5) == 50 &&
          hr(6) == 0 && hr(9) == 0 && hr(10) == 0 && hr(11) == 0 && hr(12) == 30 && hr(13) == 0, "defaults (blank flash)");
    check(ir(0) == 0 && ir(1) == 0 && ir(21) == 0 && !pins[LED_L1] && !pins[LED_L2] && !pins[LED_FAULT], "nothing measured yet, LEDs off");
    run_s(2);
    checkf(ir(21) >= 2, "no line voltage: timed windows still complete (%d)", ir(21));
    checkf(ir(0) == 0, "no flags with no shore power (status %04X)", ir(0));
    checkf(abs(ir(20) - 1260) <= 2, "12.6 V supply -> %d (0.01 V)", ir(20));
    checkf(ir(1) == 0 && ir(2) == 0 && ir(12) == 0 && irs(13) == 0, "V1 %d V2 %d f %d phase %d all 0", ir(1), ir(2), ir(12), irs(13));
    checkf(spi_bad_frames == 0 && spi_cs_high_errors == 0, "MCP3208 frames well formed, CS low during each (%lu transfers)", spi_xfers);
    double rate = conv_count[0] / 2.0;
    checkf(rate > 4000 && rate < 5000, "about %.0f samples per second per channel", rate);
    checkf(conv_count[7] > 0 && conv_count[7] * 20 < conv_count[0], "CH7 (GND) read now and then (%lu)", conv_count[7]);
    check(!strcmp(led_state(LED_L1), "off") && !strcmp(led_state(LED_FAULT), "off"), "L1 / FAULT LEDs off");

    section("shore power: 120/240 V split phase, 60 Hz, no load");
    sim.vrms[0] = sim.vrms[1] = 120.0;
    settle();
    show();
    checkf(abs(ir(1) - 1200) <= 6 && abs(ir(2) - 1200) <= 6, "V1 %.1f V2 %.1f within 0.5 %%", ir(1) / 10.0, ir(2) / 10.0);
    checkf(abs(ir(12) - 6000) <= 1, "f %.2f Hz", ir(12) / 100.0);
    checkf(abs(irs(13)) >= 1795, "phase of V2 %.1f deg (180)", irs(13) / 10.0);
    checkf(ir(0) == 0x0003, "status: L1 and L2 present, nothing else (%04X)", ir(0));
    checkf(ir(3) < 5 && ir(4) < 5 && ir(5) < 5, "no load: I1 %d I2 %d In %d (0.01 A)", ir(3), ir(4), ir(5));
    checkf(irs(6) == 0 && irs(7) == 0 && irs(10) == 0, "no load: P %d %d PF %d", irs(6), irs(7), irs(10));
    check(!strcmp(led_state(LED_L1), "on") && !strcmp(led_state(LED_L2), "on") && !strcmp(led_state(LED_FAULT), "off"), "L1, L2 LEDs on, FAULT off");
    checkf(ir(22) >= 1190 && ir(23) <= 1210 && ir(24) >= 1190, "min/max V1 %d-%d, V2 %d-%d", ir(22), ir(23), ir(24), ir(25));
    int w0 = ir(21);
    run_s(5);
    checkf(abs(ir(21) - w0 - 10) <= 1, "30-cycle windows: %d in 5 s", ir(21) - w0);
    checkf(win_dropped == 0, "no window dropped");

    section("frequency 59.5 / 60.5 Hz");
    double fs[] = {59.5, 60.5, 60.0};
    for (int k = 0; k < 3; k++) {
        sim.f = fs[k];
        settle();
        show();
        checkf(abs(ir(12) - (int)lround(fs[k] * 100)) <= 1 && pct(ir(1), 1200) < 0.5 && pct(ir(2), 1200) < 0.5,
               "%.1f Hz -> f %.2f, V1 %.1f, V2 %.1f", fs[k], ir(12) / 100.0, ir(1) / 10.0, ir(2) / 10.0);
    }

    section("resistive loads, 20 A each leg (balanced)");
    sim.irms[0] = sim.irms[1] = 20.0;
    settle();
    show();
    checkf(pct(ir(3), 2000) < 0.5 && pct(ir(4), 2000) < 0.5, "I1 %.2f I2 %.2f within 0.5 %%", ir(3) / 100.0, ir(4) / 100.0);
    checkf(pct(irs(6), 2400) < 0.5 && pct(irs(7), 2400) < 0.5, "P1 %d P2 %d W (2400)", irs(6), irs(7));
    checkf(pct(ir(8), 2400) < 0.5 && pct(ir(9), 2400) < 0.5, "S1 %d S2 %d VA", ir(8), ir(9));
    checkf(irs(10) >= 997 && irs(11) >= 997, "PF %d %d (1.000; skew compensated)", irs(10), irs(11));
    checkf(ir(5) <= 8, "balanced: neutral %.2f A (~0; the 30 us I1/I2 skew alone would give 0.23 A)", ir(5) / 100.0);
    checkf(ir(0) == 0x0003, "status %04X", ir(0));

    section("unbalanced: 30 A on L1, 10 A on L2");
    sim.irms[0] = 30.0;
    sim.irms[1] = 10.0;
    settle();
    show();
    checkf(pct(ir(5), 2000) < 0.5, "neutral %.2f A (20)", ir(5) / 100.0);
    checkf(pct(irs(6), 3600) < 0.5 && pct(irs(7), 1200) < 0.5, "P1 %d (3600) P2 %d (1200)", irs(6), irs(7));

    section("lagging load on L1: 20 A at PF 0.8");
    sim.irms[0] = sim.irms[1] = 20.0;
    sim.iang[0] = -acos(0.8) * 180 / PI;
    settle();
    show();
    checkf(pct(irs(6), 1920) < 0.5 && abs(irs(10) - 800) <= 3, "P1 %d W (1920), PF1 %d (800)", irs(6), irs(10));
    checkf(pct(ir(8), 2400) < 0.5, "S1 %d VA (2400)", ir(8));
    sim.iang[0] = acos(0.8) * 180 / PI;
    settle();
    checkf(pct(irs(6), 1920) < 0.5 && abs(irs(10) - 800) <= 3, "leading: P1 %d, PF1 %d (PF has no lead/lag sign)", irs(6), irs(10));
    sim.iang[0] = 0;
    for (int k = 0; k < 2; k++) {
        sim.f = k ? 60.5 : 59.5;
        sim.iang[1] = -60;
        settle();
        checkf(pct(irs(7), 1200) < 0.5 && abs(irs(11) - 500) <= 3 && pct(ir(3), 2000) < 0.5,
               "%.1f Hz, L2 at PF 0.5 lagging: P2 %d (1200), PF2 %d, I1 %.2f", sim.f, irs(7), irs(11), ir(3) / 100.0);
    }
    sim.f = 60;
    sim.iang[1] = 0;

    section("legs in phase (30 A -> 50 A adapter, or a 120 V-only generator)");
    sim.vph[1] = 0;
    settle();
    show();
    checkf(abs(irs(13)) <= 5, "phase %.1f deg (0)", irs(13) / 10.0);
    checkf(pct(ir(5), 4000) < 0.5, "neutral carries both: %.2f A (40)", ir(5) / 100.0);
    checkf(ir(0) == 0x0043, "status: in phase (bit 6), not open neutral (%04X)", ir(0));
    check(!strcmp(led_state(LED_FAULT), "blink"), "FAULT LED blinks for legs in phase");
    sim.vph[1] = 120;                          // e.g. two legs of a 3-phase wye
    settle();
    checkf(abs(irs(13) - 1200) <= 5 && !st(ST_IN_PHASE), "V2 120 deg ahead: phase %+.1f deg, not in phase", irs(13) / 10.0);
    sim.vph[1] = -100;
    settle();
    checkf(abs(irs(13) + 1000) <= 5, "V2 100 deg behind: phase %+.1f deg", irs(13) / 10.0);
    sim.vph[1] = 180;

    section("open neutral: 150 V / 90 V");
    sim.vrms[0] = 150;
    sim.vrms[1] = 90;
    settle();
    show();
    checkf(pct(ir(1), 1500) < 0.5 && pct(ir(2), 900) < 0.5, "V1 %.1f V2 %.1f", ir(1) / 10.0, ir(2) / 10.0);
    checkf(ir(0) == (0x0003 | BIT(ST_OPEN_N) | BIT(ST_L1_OV) | BIT(ST_L2_UV)), "status: open neutral, L1 over-, L2 under-voltage (%04X)", ir(0));
    check(!strcmp(led_state(LED_FAULT), "on") && !strcmp(led_state(LED_L1), "blink") && !strcmp(led_state(LED_L2), "blink"), "FAULT on, L1 and L2 LEDs blink");
    sim.vrms[0] = 124;
    sim.vrms[1] = 116;                         // 8 V apart: under the 15 V limit
    settle();
    checkf(ir(0) == 0x0003, "8 V imbalance: no flag (%04X)", ir(0));
    check(wr(H_IMBAL, 50) == 0, "imbalance limit 5.0 V");
    settle();
    check(st(ST_OPEN_N), "8 V imbalance now flags open neutral");
    check(wr(H_IMBAL, 150) == 0, "back to 15.0 V");

    section("under / over-voltage and over-current, with hysteresis");
    sim.vrms[0] = 103.5;
    sim.vrms[1] = 110;                         // (16.5 V apart would be an open neutral)
    settle();
    check(st(ST_L1_UV) && !st(ST_L1_OV) && st(ST_L1), "103.5 V: L1 under-voltage (limit 104.0)");
    check(!strcmp(led_state(LED_L1), "blink") && !strcmp(led_state(LED_L2), "on") && !strcmp(led_state(LED_FAULT), "off"), "L1 LED blinks, L2 on, FAULT off");
    sim.vrms[0] = 104.5;
    settle();
    check(st(ST_L1_UV), "104.5 V: still under-voltage (clears at 105.0)");
    sim.vrms[0] = 105.5;
    settle();
    check(!st(ST_L1_UV), "105.5 V: cleared");
    sim.vrms[0] = 120;
    sim.vrms[1] = 133;
    settle();
    check(st(ST_L2_OV) && !st(ST_L2_UV), "133 V on L2: over-voltage (limit 132.0)");
    sim.vrms[1] = 131.5;
    settle();
    check(st(ST_L2_OV), "131.5 V: still over (clears at 131.0)");
    sim.vrms[1] = 130.5;
    settle();
    check(!st(ST_L2_OV), "130.5 V: cleared");
    sim.vrms[0] = 160;
    sim.vrms[1] = 160;
    settle();
    checkf(pct(ir(1), 1600) < 0.5 && st(ST_L1_OV), "160 V (just under the 2.5 V ADC ceiling): V1 %.1f, over-voltage", ir(1) / 10.0);
    sim.vrms[0] = sim.vrms[1] = 185;
    settle();
    show();
    checkf(!st(ST_ADC) && st(ST_L1) && st(ST_L1_OV) && st(ST_L2_OV) && ir(1) > 1600 && ir(1) < 1850,
           "185 V: OUTP clips at 4095, read as clipping (V1 %.1f, low), not ADC fault (%04X)", ir(1) / 10.0, ir(0));
    sim.vrms[0] = sim.vrms[1] = 120;
    sim.irms[0] = 52;
    settle();
    checkf(st(ST_L1_OC) && !st(ST_L2_OC) && pct(ir(3), 5200) < 0.5, "52 A on L1: over-current (I1 %.2f)", ir(3) / 100.0);
    check(!strcmp(led_state(LED_L1), "blink"), "L1 LED blinks");
    sim.irms[0] = 49.7;
    settle();
    check(st(ST_L1_OC), "49.7 A: still over (clears at 49.5)");
    sim.irms[0] = 20;
    settle();
    check(!st(ST_L1_OC), "20 A: cleared");
    sim.vrms[0] = 0;
    settle();
    check(!st(ST_L1) && st(ST_L2) && !st(ST_L1_UV), "L1 absent: not present, no under-voltage flag");
    checkf(abs(ir(12) - 6000) <= 1 && pct(ir(2), 1200) < 0.5, "frequency from L2 instead: %.2f Hz, V2 %.1f", ir(12) / 100.0, ir(2) / 10.0);
    checkf(irs(6) == 0 && ir(8) == 0 && irs(10) == 0 && pct(ir(3), 2000) < 0.5, "L1 absent: P1, S1, PF1 0, I1 still %.2f A", ir(3) / 100.0);
    check(!strcmp(led_state(LED_L1), "off") && !strcmp(led_state(LED_L2), "on"), "L1 LED off, L2 on");
    sim.vrms[0] = 120;
    sim.f = 55;
    settle();
    checkf(st(ST_FREQ) && abs(ir(12) - 5500) <= 1, "55 Hz: frequency out of range (%.2f)", ir(12) / 100.0);
    check(!strcmp(led_state(LED_FAULT), "on"), "FAULT LED on");
    sim.f = 63.5;
    settle();
    check(st(ST_FREQ), "63.5 Hz: out of range");
    sim.f = 62.5;
    settle();
    check(!st(ST_FREQ), "62.5 Hz: in range");
    sim.f = 60;

    section("CT reversed on L1");
    sim.iang[0] = 180;
    settle();
    show();
    checkf(pct(-irs(6), 2400) < 0.5 && irs(10) <= -997 && st(ST_CT1_REV) && !st(ST_CT2_REV), "P1 %d W, PF1 %d, CT1 reversed", irs(6), irs(10));
    checkf(ir(5) > 3900, "neutral %.2f A (the reversed CT makes the legs add)", ir(5) / 100.0);
    sim.irms[0] = 0.3;                         // 36 W backwards: below the 50 W limit
    settle();
    checkf(!st(ST_CT1_REV), "-%d W: not flagged", -irs(6));
    sim.irms[0] = 20;
    sim.iang[0] = 0;
    settle();
    check(!st(ST_CT1_REV), "CT turned round: cleared");

    section("AMC3330 #1 DIAG low (high side not running)");
    sim.amc_dead[0] = true;
    apply_diag();
    settle();
    show();
    checkf(st(ST_DIAG1) && !st(ST_DIAG2) && !st(ST_L1) && ir(1) == 0 && irs(6) == 0, "DIAG1 flagged, V1 0, L1 not present (%04X)", ir(0));
    checkf(st(ST_L2) && abs(ir(12) - 6000) <= 1, "L2 still measured, f %.2f from L2", ir(12) / 100.0);
    check(!strcmp(led_state(LED_FAULT), "on") && !strcmp(led_state(LED_L1), "off"), "FAULT on, L1 LED off");
    {
        uint8_t r[] = {1, 2, 0, 0, 0, 16};
        bus("FC2 read 0-15", r, 6);
        check(tx_n == 7 && txcap[2] == 2 && (txcap[3] | txcap[4] << 8) == ir(0), "discrete inputs 0-15 = status bits");
    }
    sim.amc_dead[0] = false;
    apply_diag();
    settle();
    check(!st(ST_DIAG1) && st(ST_L1) && pct(ir(1), 1200) < 0.5, "DIAG high again: L1 back");

    section("ADC not answering");
    sim.adc_mode = 1;
    w0 = ir(21);
    settle();
    show();
    checkf(st(ST_ADC) && ir(1) == 0 && ir(3) == 0 && ir(5) == 0 && ir(20) == 0 && !st(ST_L1) && ir(21) > w0,
           "MISO stuck high (no chip): flagged, readings 0, windows go on (%04X)", ir(0));
    check(!strcmp(led_state(LED_FAULT), "on") && !strcmp(led_state(LED_L1), "off"), "FAULT on, L1 LED off");
    sim.adc_mode = 2;
    settle();
    checkf(st(ST_ADC) && ir(1) == 0, "MISO stuck low: flagged (%04X)", ir(0));
    sim.adc_mode = 0;
    settle();
    check(!st(ST_ADC) && st(ST_L1) && st(ST_L2), "ADC back: cleared");
    for (int k = 0; k < 3500; k++) {           // sampler stalls: core 0 runs alone for 3.5 s
        T_us += 1000;
        ac_poll();
    }
    checkf(st(ST_ADC) && ir(1) == 0, "no window for 3.5 s: flagged as not answering (%04X)", ir(0));
    next_poll = time_us_64();
    settle();
    check(!st(ST_ADC) && st(ST_L1), "sampler running again: cleared");

    section("DC offsets and conversion timing");
    sim.vmid = 1.20;
    sim.amc_off[0] = -0.008;
    sim.jitter_us = 8;
    sim.conv_us = 26;
    settle();
    show();
    checkf(pct(ir(1), 1200) < 0.5 && pct(ir(3), 2000) < 0.5 && pct(irs(6), 2400) < 0.5 && ir(5) <= 8,
           "VMID 1.20 V, AMC offset -8 mV, 26-34 us conversions: V1 %.1f I1 %.2f P1 %d In %.2f", ir(1) / 10.0, ir(3) / 100.0, irs(6), ir(5) / 100.0);
    sim.vmid = 1.26;
    sim.amc_off[0] = 0.003;
    sim.jitter_us = 4;
    sim.conv_us = 30;

    section("gain and phase trims, CT rating");
    settle();
    int v1 = ir(1), i1 = ir(3);
    check(wr(H_GV1, 100) == 0 && wr(H_GI1, (uint16_t)-50) == 0, "V1 gain +1.00 %, I1 gain -0.50 %");
    settle();
    checkf(abs(ir(1) - (int)lround(v1 * 1.01)) <= 2 && abs(ir(3) - (int)lround(i1 * 0.995)) <= 3,
           "V1 %d -> %d, I1 %d -> %d", v1, ir(1), i1, ir(3));
    check(wr(H_GV1, 0) == 0 && wr(H_GI1, 0) == 0, "gains back to 0");
    sim.iang[0] = -60;
    sim.ct_lead[0] = 2.0;
    settle();
    checkf(abs(irs(10) - 530) <= 3, "PF 0.5 load, CT leads 2 deg: PF1 reads %d (cos 58 = 530)", irs(10));
    check(wr(H_PT1, 200) == 0, "phase trim I1 +2.00 deg");
    settle();
    checkf(abs(irs(10) - 500) <= 3 && pct(irs(6), 1200) < 0.6, "corrected: PF1 %d, P1 %d W (1200)", irs(10), irs(6));
    sim.ct_lead[0] = -10.0;
    check(wr(H_PT1, (uint16_t)-1000) == 0, "CT lagging 10 deg, trim -10.00 deg (the limit)");
    settle();
    checkf(abs(irs(10) - 500) <= 4, "corrected: PF1 %d", irs(10));
    sim.iang[0] = 0;
    sim.ct_lead[0] = 0;
    check(wr(H_PT1, 0) == 0, "trim back to 0");
    sim.ct_lead[1] = 3.0;
    check(wr(H_PT2, 300) == 0, "CT2 leads 3 deg, trim +3.00");
    settle();
    checkf(irs(11) >= 997 && ir(5) <= 8, "PF2 %d, neutral %.2f A (I1 aligned with the trimmed I2)", irs(11), ir(5) / 100.0);
    sim.ct_lead[1] = 0;
    check(wr(H_PT2, 0) == 0, "trim back to 0");
    sim.ct_rating[0] = 100;
    sim.irms[0] = 80;
    check(wr(H_CT1, 100) == 0, "CT1 rating 100 A/V (a 100 A CT)");
    settle();
    checkf(pct(ir(3), 8000) < 0.5 && st(ST_L1_OC), "80 A -> I1 %.2f A, over-current", ir(3) / 100.0);
    sim.ct_rating[0] = 50;
    sim.irms[0] = 20;
    check(wr(H_CT1, 50) == 0, "CT1 rating back to 50");

    section("window length");
    check(wr(H_WINDOW, 60) == 0, "60 cycles");
    settle();
    w0 = ir(21);
    run_s(5);
    checkf(abs(ir(21) - w0 - 5) <= 1, "%d windows in 5 s", ir(21) - w0);
    check(wr(H_WINDOW, 1) == 0, "1 cycle");
    settle();
    w0 = ir(21);
    run_s(1);
    checkf(abs(ir(21) - w0 - 60) <= 2 && pct(ir(1), 1200) < 1.0 && pct(irs(6), 2400) < 1.0 && abs(ir(12) - 6000) <= 3,
           "%d windows in 1 s, V1 %.1f P1 %d f %.2f", ir(21) - w0, ir(1) / 10.0, irs(6), ir(12) / 100.0);
    check(wr(H_WINDOW, 30) == 0, "back to 30");

    section("min / max voltages");
    sim.vrms[0] = 98;
    settle();
    sim.vrms[0] = 127;
    settle();
    checkf(ir(22) <= 980 && ir(22) >= 970 && ir(23) >= 1500, "V1 min %.1f, max %.1f (150 V earlier)", ir(22) / 10.0, ir(23) / 10.0);
    check(wr(H_COMMAND, CMD_RESET_MINMAX) == 0, "command 0x5A5A: reset min/max");
    check(ir(22) == 0 && ir(23) == 0 && ir(25) == 0, "min/max read 0");
    settle();
    checkf(abs(ir(22) - 1270) <= 6 && abs(ir(23) - 1270) <= 6 && abs(ir(24) - 1200) <= 6, "min/max V1 %d/%d, V2 %d", ir(22), ir(23), ir(24));
    sim.vrms[0] = 120;

    section("energy");
    sim.irms[0] = 20;
    sim.irms[1] = 10;
    settle();
    int logs = log_count();
    check(wr(H_COMMAND, CMD_RESET_ENERGY) == 0, "command 0xA5A5: reset energy");
    run_ms(10);
    checkf(ir32(14) == 0 && ir32(16) == 0 && ir32(18) == 0 && log_count() == logs + 1 && log_newest_e1_wh() == 0,
           "energy 0, saved at once (%d log records)", log_count());
    run_s(90);
    show();
    checkf(abs((int)ir32(14) - 60) <= 1 && abs((int)ir32(16) - 30) <= 1 && abs((int)ir32(18) - 90) <= 1,
           "90 s at 2400 W + 1200 W: E1 %lu (60) E2 %lu (30) total %lu Wh", (unsigned long)ir32(14), (unsigned long)ir32(16), (unsigned long)ir32(18));
    check(log_count() == logs + 1 && log_newest_e1_wh() == 0, "not saved yet (once an hour)");
    sim.iang[0] = 180;
    settle();
    uint32_t e1 = ir32(14);
    run_s(10);
    checkf(ir32(14) == e1, "exported power (CT reversed) does not count: %lu Wh", (unsigned long)ir32(14));
    sim.iang[0] = 0;
    T_us += 3600u * 1000000u;                  // an hour later
    run_s(1);
    double saved = log_newest_e1_wh();
    checkf(log_count() == logs + 2 && fabs(saved - e_mwh[0] / 1000.0) < 1.0, "an hour on: saved (E1 %.2f Wh in the log, now %.2f, %d records)", saved, e_mwh[0] / 1000.0, log_count());
    reboot();
    run_ms(10);
    checkf(ir32(14) == (uint32_t)saved && ir32(18) >= 89, "after a reboot: E1 %lu Wh, total %lu Wh from flash", (unsigned long)ir32(14), (unsigned long)ir32(18));
    for (int k = 0; k < 40; k++) {             // the log wraps round its 32 slots
        e_save_req = true;
        run_ms(2);
    }
    reboot();
    checkf(ir32(14) == (uint32_t)saved, "40 more saves (log wrapped): E1 %lu Wh", (unsigned long)ir32(14));
    check(usb_ok("RESET E"), "USB RESET E");
    run_ms(10);
    reboot();
    check(ir32(14) == 0 && ir32(18) == 0, "reset survives a reboot");

    section("settings in flash, Modbus checks");
    check(wr(H_UV, 1000) == 0 && wr(H_GV2, (uint16_t)-150) == 0 && wr(H_PT2, 25) == 0, "UV 100.0 V, V2 gain -1.50 %, I2 phase trim 0.25 deg");
    run_ms(1000);
    reboot();
    check(hr(H_UV) == 1040 && hr(H_GV2) == 0, "rebooted within 2 s: not saved yet");
    check(wr(H_UV, 1000) == 0 && wr(H_GV2, (uint16_t)-150) == 0 && wr(H_PT2, 25) == 0, "written again");
    run_ms(2500);
    reboot();
    check(hr(H_UV) == 1000 && (int16_t)hr(H_GV2) == -150 && hr(H_PT2) == 25, "2.5 s later: saved, back after a reboot");
    check(wr(H_CT1, 0) == 3 && wr(H_CT2, 201) == 3 && wr(H_WINDOW, 0) == 3 && wr(H_WINDOW, 601) == 3, "CT 0 / 201, window 0 / 601 refused (03)");
    check(wr(H_GV1, (uint16_t)-2001) == 3 && wr(H_GI2, 2001) == 3 && wr(H_PT1, 1001) == 3 && wr(H_PT2, (uint16_t)-1001) == 3, "gain +/-2001, phase trim +/-1001 refused");
    check(wr(H_GV1, (uint16_t)-2000) == 0 && wr(H_GV1, 0) == 0, "gain -2000 accepted");
    check(wr(H_COMMAND, 0x1234) == 3 && wr(H_COMMAND, 0) == 0 && hr(H_COMMAND) == 0, "unknown command refused, command reads 0");
    check(wr(H_UV, 1040) == 0 && wr(H_GV2, 0) == 0 && wr(H_PT2, 0) == 0, "defaults back");
    check(rd(4, 103) == MB_BOARD_AC2 && rd(4, 100) == 0x0101, "board type 6, firmware 1.1");
    rd(4, 26);
    check(is_ex(4, 2), "input 26 -> exception 02");
    rd(3, 14);
    check(is_ex(3, 2), "holding 14 -> exception 02");
    rd(1, 0);
    check(is_ex(1, 2), "no coils -> exception 02");
    {
        settle();
        uint8_t r[] = {1, 4, 0, 0, 0, 26};
        bus("FC4 read 0-25", r, 6);
        bool same = tx_n == 26 * 2 + 5;
        for (int k = 0; k < 26 && same; k++)
            if (k != 21 && ((txcap[3 + 2 * k] << 8) | txcap[4 + 2 * k]) != ir(k)) same = false;
        check(same, "FC04 0-25 in one read");
    }

    section("USB");
    check(!strcmp(usb_cmd("V?"), "ac2 1.1\n"), "V?");
    check(usb_ok("SET 6 -25") && !strcmp(usb_cmd("GET 6"), "GET 6 -25\n"), "SET / GET signed gain");
    check(usb_ok("SET 6 0"), "SET 6 0");
    check(!strncmp(usb_cmd("SET 4 0"), "ERR", 3), "SET 4 0 -> ERR");
    check(usb_ok("SET 13 0x5A5A"), "SET 13 0x5A5A (reset min/max)");
    check(!strncmp(usb_cmd("R?"), "L1 ", 3) && strstr(usb_out, "RAW "), "R?");
    check(usb_ok("RESET M") && usb_ok("P") && !strncmp(usb_cmd("XYZ"), "ERR", 3), "RESET M, P, unknown -> ERR");

    printf("\n%lu scans simulated\n", scans_run);
    printf("%s: %d failed\n", fails ? "FAILED" : "all passed", fails);
    return fails ? 1 : 0;
}
