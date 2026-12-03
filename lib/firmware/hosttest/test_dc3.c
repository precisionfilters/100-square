// Host test: dc3 firmware 1.0 - three INA228s (emulated in ina228_sim.c):
// set-up, readings and scaling, external shunts, voltage source for power,
// energy and charge in both directions, zero / calibration, over-current
// (chip limits, ALERT), voltage alarms, missing / reset / wrong chips, flash
// (settings + counter log), Modbus map and USB commands.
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
#define bus(label, req, n) (rq_h = rq_t = 0, bus(label, req, n))

void gpio_put(uint p, bool v) { pins[p] = v; }
void gpio_set_function(uint p, int f) { (void)p; (void)f; }

static uint64_t t64;
static uint32_t t_last;
uint64_t time_us_64(void) {          // T_us (32 bit, wraps after 71 min) made monotonic
    t64 += (uint32_t)(T_us - t_last);
    t_last = T_us;
    return t64;
}

#include "ina228_sim.c"

// ---- helpers ------------------------------------------------------------------------
static void checkf(bool ok, const char *fmt, ...) {
    char b[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    check(ok, b);
}

static uint32_t step_us = 25000u;
static void run_ms(double ms) {
    uint64_t n = (uint64_t)(ms * 1000.0 / step_us + 0.5);
    for (uint64_t k = 0; k < n; k++) {
        T_us += step_us;
        ina_tick();
        dc_poll();
    }
}
static void run_s(double s) { run_ms(s * 1000.0); }

// CH k (0-2) with the board's 5 mR shunt: a amps, v volts on IN
static void set_ch(int k, double v, double a) {
    ina[k].bus_v = v;
    ina[k].shunt_uv = a * 5000.0;
}

static int ir(int a) { return mb_get_reg(MB_INPUT, (uint16_t)a); }
static int irs(int a) { return (int16_t)mb_get_reg(MB_INPUT, (uint16_t)a); }
static int32_t ir32(int a) { return (int32_t)((uint32_t)ir(a) << 16 | (uint32_t)ir(a + 1)); }
static uint32_t iru32(int a) { return (uint32_t)ir(a) << 16 | (uint32_t)ir(a + 1); }
static int hr(int a) { return mb_get_reg(MB_HOLDING, (uint16_t)a); }
static int st(int k) { return ir(16 * k); }
static int32_t ma(int k) { return ir32(16 * k + 2); }
static int32_t dw(int k) { return ir32(16 * k + 4); }      // 0.1 W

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
static bool usb_err(const char *cmd) { return strncmp(usb_cmd(cmd), "ERR", 3) == 0; }

static void reboot(void) {
    T_us += 1000;
    dc_init();
}

static int log_count(void) {
    int n = 0;
    e_rec_t r;
    for (int i = 0; i < LOG_SLOTS; i++) n += log_read(i, &r);
    return n;
}

static void section(const char *s) { printf("\n---- %s\n", s); }

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(stub_flash, 0xFF, sizeof stub_flash);
    for (int k = 0; k < 3; k++) ina_power_up(k);
    set_ch(0, 12.0, 0);
    set_ch(1, 12.0, 0);
    set_ch(2, 12.0, 0);
    pins[22] = 1;

    section("power-up");
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_DC3);
    dc_init();
    check(SET_OFFSET == 65536 - 8192 && LOG_OFFSET == SET_OFFSET - 4 * 4096 && LOG_SLOTS == 64,
          "flash: settings sector below the Modbus sector, 4 log sectors (64 slots) below that");
    check(sizeof(e_rec_t) <= FLASH_PAGE_SIZE && sizeof(set_rec_t) <= FLASH_PAGE_SIZE, "records fit a flash page");
    check(ina_i2c_baud == 400000, "I2C 400 kHz");
    {   bool ok = true;
        for (int k = 0; k < 3; k++)
            ok = ok && ina[k].setups == 1 && ina[k].adc_config == 0xBB6B && ina[k].shunt_cal == 4096 &&
                 ina[k].diag_ctl == 0x8000 && ina[k].config == 0 && ina[k].sovl == 0x7FFF && ina[k].suvl == 0x8000;
        check(ok, "each INA228: reset, ADC_CONFIG BB6B (shunt + bus, 1052 us, 64 avg), SHUNT_CAL 4096, ALATCH, limits off"); }
    check(hr(0) == 10 && hr(1) == 500 && hr(2) == 10000 && hr(3) == 0 && hr(4) == 10000 && hr(5) == 0 &&
          hr(6) == 0 && hr(7) == 0 && hr(8) == 0 && hr(9) == 1 && hr(30) == 64 && hr(31) == 0,
          "defaults: 10 A / 50 mV, cal 1.0, offset 0, own voltage, limits off, in use, 64 averages");
    check(hr(10) == 10 && hr(20) == 10 && hr(29) == 1, "CH2 / CH3 same defaults");
    check(st(0) == 1 && st(1) == 1 && st(2) == 1, "status: answering (no reading yet)");
    check(ir(1) == 0 && ma(0) == 0, "no reading yet: 0 V, 0 A");

    section("readings and scaling");
    set_ch(0, 12.0, 5.0);
    set_ch(1, 13.5, -3.0);
    set_ch(2, 0.0, 0.0);
    run_s(1);
    checkf(ir(1) == 1200 && ma(0) == 5000 && dw(0) == 600, "CH1 12.00 V, 5000 mA, 60.0 W (got %d, %d, %d)", ir(1), ma(0), dw(0));
    checkf(st(0) == (ST_OK | ST_FWD), "CH1 status 11: answering, forward (got %02X)", st(0));
    checkf(ir(17) == 1350 && ma(1) == -3000 && dw(1) == -405, "CH2 13.50 V, -3000 mA, -40.5 W (got %d, %d, %d)", ir(17), ma(1), dw(1));
    checkf(st(1) == (ST_OK | ST_REV), "CH2 status 21: reverse (got %02X)", st(1));
    checkf(irs(14) == 2500 && irs(30) == -1500, "shunt voltage 0.01 mV: 25.00 / -15.00 mV (got %d, %d)", irs(14), irs(30));
    set_ch(0, 12.0, 0.015);
    run_s(0.5);
    checkf(ma(0) == 15 && !(st(0) & (ST_FWD | ST_REV)), "15 mA: below 0.2 %% of 10 A, neither direction (got %d mA, %02X)", ma(0), st(0));
    set_ch(0, 12.0, 0.0001);
    run_s(0.5);
    checkf(ma(0) == 0, "100 uA reads 0 mA (resolution 62.5 uA) (got %d)", ma(0));
    set_ch(0, 84.0, 1.0);
    run_s(0.5);
    checkf(ir(1) == 8400, "84.00 V (got %d)", ir(1));
    {   uint16_t r0 = readings;
        run_s(10);
        int n = (uint16_t)(readings - r0);
        checkf(n >= 3 * 70 && n <= 3 * 76, "about 7.4 readings / s per channel at 64 averages (%d in 10 s, all 3)", n);
        checkf(ir(48) == readings, "input 48 = readings completed"); }

    section("external shunt");
    check(wr(20, 500) == 0 && wr(21, 500) == 0, "CH3: 500 A / 50 mV shunt");
    ina[2].shunt_uv = 40000.0;          // 40 mV = 400 A
    ina[2].bus_v = 0.0;                 // shunt in the negative wire: VBUS reads 0
    run_s(1);
    checkf(ma(2) == 400000 && ir(33) == 0 && dw(2) == 0, "400 A (s32 mA 400000), 0 V, 0 W (got %d, %d, %d)", ma(2), ir(33), dw(2));
    check(wr(25, 1) == 0, "CH3 voltage for power = CH1");
    set_ch(0, 51.2, 0.0);
    run_s(1);
    checkf(dw(2) == 204800, "CH3 power = 51.2 V x 400 A = 20480.0 W (got %d)", dw(2));
    ina[2].shunt_uv = -40000.0;
    run_s(1);
    checkf(ma(2) == -400000 && dw(2) == -204800 && (st(2) & ST_REV), "-400 A, -20480.0 W, reverse (got %d, %d)", ma(2), dw(2));
    ina[2].shunt_uv = 163500.0;
    run_s(1);
    checkf(st(2) & ST_CLIP, "163.5 mV: over range (status bit 7) (got %02X)", st(2));
    check(wr(25, 4) == 3 && wr(21, 1601) == 3 && wr(21, 9) == 3 && wr(20, 0) == 3, "voltage source 4, 160.1 mV, 0.9 mV, 0 A refused");
    wr(20, 10); wr(21, 500); wr(25, 0);
    set_ch(2, 12.0, 0);
    run_s(1);
    check(!(st(2) & ST_CLIP), "back to the onboard shunt");

    section("energy and charge");
    usb_ok("RESET");
    run_s(0.5);
    check(iru32(6) == 0 && iru32(10) == 0 && iru32(22) == 0, "RESET: counters 0");
    set_ch(0, 12.0, 5.0);               // 60 W forward
    set_ch(1, 12.0, -3.0);              // 36 W reverse
    set_ch(2, 12.0, 0.0);
    {   int saves0 = log_count();
        run_s(3600);
        checkf(fabs(iru32(6) - 60.0) <= 1 && iru32(8) == 0, "CH1 1 h at 60 W: 60 Wh forward, 0 reverse (got %u, %u)", iru32(6), iru32(8));
        checkf(fabs(ch[0].c[0] - 60.0) < 0.05, "CH1 energy 60.00 Wh within 0.05 (got %.4f)", ch[0].c[0]);
        checkf(fabs(iru32(10) - 5000.0) <= 5 && iru32(12) == 0, "CH1 charge 5000 mAh forward (got %u, %u)", iru32(10), iru32(12));
        checkf(fabs(iru32(24) - 36.0) <= 1 && iru32(22) == 0, "CH2 36 Wh reverse (got %u fwd %u)", iru32(24), iru32(22));
        checkf(fabs(iru32(28) - 3000.0) <= 5 && iru32(26) == 0, "CH2 3000 mAh reverse (got %u)", iru32(28));
        checkf(iru32(38) == 0 && iru32(40) == 0, "CH3 no current: no energy");
        checkf(log_count() > saves0, "counters saved to flash after an hour (%d records)", log_count()); }
    {   double e = ch[0].c[0], q = ch[1].c[3];
        run_s(1);
        usb_ok("SAVE");
        e = ch[0].c[0]; q = ch[1].c[3];
        reboot();
        checkf(fabs(ch[0].c[0] - e) < 1e-9 && fabs(ch[1].c[3] - q) < 1e-9, "after a reboot the saved counters come back");
        run_s(1); }
    check(wr(31, 11) == 0 && iru32(6) == 0 && iru32(10) == 0 && iru32(24) > 0, "command 11: CH1 counters 0, CH2 kept");
    run_s(0.1);
    {   e_rec_t r; int best = -1; uint32_t s = 0;
        for (int i = 0; i < LOG_SLOTS; i++) if (log_read(i, &r) && (best < 0 || r.seq > s)) { best = i; s = r.seq; }
        log_read(best, &r);
        check(r.c[0][0] < 0.01 && r.c[1][1] > 30, "reset saved at once"); }
    check(wr(31, 10) == 0 && iru32(24) == 0 && iru32(28) == 0, "command 10: all counters 0");
    // log wear: many saves rotate through all 4 sectors and the newest wins
    for (int i = 0; i < 70; i++) { ch[0].c[0] = i; counters_save(); }
    reboot();
    checkf(ch[0].c[0] == 69, "70 saves wrap the 64-slot log; newest (69) loads (got %.0f)", ch[0].c[0]);
    wr(31, 10);
    run_s(0.1);

    section("zero and calibration");
    set_ch(0, 12.0, 0.0);
    ina[0].shunt_uv = 8.0;              // 8 uV offset = 1.6 mA
    run_s(2);
    checkf(ma(0) == 2, "offset 8 uV reads 2 mA (got %d)", ma(0));
    check(usb_ok("Z 1") && (int16_t)hr(3) == 81, "Z 1 -> offset 81 (0.1 uV): 8 uV is 26 LSB = 8.125 uV");
    run_s(0.5);
    checkf(ma(0) == 0, "after zero: 0 mA (got %d)", ma(0));
    ina[0].shunt_uv = 8.0 + 25000.0;    // 5 A plus the offset
    run_s(2);
    checkf(ma(0) == 5000, "5 A reads 5000 mA after zero (got %d)", ma(0));
    {   const char *s = usb_cmd("CAL I 1 5.05");
        check(strcmp(s, "CAL I 1 10100\n") == 0, "CAL I 1 5.05 -> factor 10100"); }
    run_s(0.5);
    checkf(ma(0) == 5050, "now reads 5050 mA (got %d)", ma(0));
    check(strcmp(usb_cmd("CAL V 1 12.06"), "CAL V 1 10050\n") == 0, "CAL V 1 12.06 -> factor 10050");
    run_s(0.5);
    checkf(ir(1) == 1206, "now reads 12.06 V (got %d)", ir(1));
    check(strncmp(usb_cmd("CAL?"), "CAL 1 I 10100 V 10050 OFFSET 81 2 I 10000", 41) == 0, "CAL? lists all channels");
    check(usb_err("CAL I 1 0.05") && usb_err("CAL I 1 -5") && usb_err("CAL I 4 5") && usb_err("CAL X 1 5") &&
          usb_err("CAL I 1") && usb_err("CAL V 1 30"), "CAL: too small, wrong sign, channel 4, X, no value, 2.5x off -> ERR");
    check(wr(1, 10) == 0 && hr(1) == 10, "1 mV shunt rating accepted");
    wr(1, 500);
    usb_ok("SET 2 10000"); usb_ok("SET 4 10000"); usb_ok("SET 3 0");
    set_ch(0, 12.0, 0.0);
    check(wr(31, 2) == 3, "command 2 with 3 A through CH2: offset out of range -> exception 03");
    set_ch(1, 12.0, 0.0);
    run_s(2);
    check(wr(31, 2) == 0 && hr(13) == 0, "command 2: zero CH2 (no offset there)");

    section("over-current (chip limits and ALERT)");
    check(wr(6, 100) == 0, "CH1 over-current 10.0 A");
    run_ms(50);
    checkf((int16_t)ina[0].sovl == 10000 && (int16_t)ina[0].suvl == -10000, "SOVL / SUVL = +/-50 mV / 5 uV = +/-10000 (got %d, %d)",
           (int16_t)ina[0].sovl, (int16_t)ina[0].suvl);
    set_ch(0, 12.0, 8.0);
    run_s(1);
    check(!(st(0) & ST_OC) && ir(15) == 0, "8 A: no over-current");
    ina[0].peak_uv = 12.0 * 5000.0;     // a 12 A peak inside one reading's average
    ina_tick();
    check(pins[22] == 0, "the peak pulls ALERT low");
    {   int r0 = ina[0].reads;
        T_us += 1000;
        dc_poll();
        check(ina[0].reads > r0, "ALERT low: looked at within 1 ms"); }
    run_ms(100);
    checkf((st(0) & ST_OC) && ir(15) == 1 && pins[22] == 1, "over-current latched, 1 event, ALERT released (status %02X)", st(0));
    checkf(ma(0) == 8000, "the average still reads 8 A");
    set_ch(0, 12.0, -11.0);
    run_s(2);
    checkf(ir(15) == 2, "sustained -11 A: one more event, not one per poll (got %d)", ir(15));
    set_ch(0, 12.0, 2.0);
    run_s(1);
    check((st(0) & ST_OC), "still latched after the current drops");
    check(wr(31, 20) == 0 && !(st(0) & ST_OC) && ir(15) == 2, "command 20 clears the flag, events stay");
    usb_ok("SET 3 50");                 // offset 5 uV shifts the limits
    run_ms(50);
    checkf((int16_t)ina[0].sovl == 10001 && (int16_t)ina[0].suvl == -9999, "offset 5 uV: limits 10001 / -9999 (got %d, %d)",
           (int16_t)ina[0].sovl, (int16_t)ina[0].suvl);
    usb_ok("SET 3 0");
    wr(20, 500); wr(21, 500); wr(26, 65535);
    run_ms(50);
    checkf((int16_t)ina[2].sovl == 32767, "500 A shunt, 6553.5 A limit: SOVL clamped to 32767 (got %d)", (int16_t)ina[2].sovl);
    wr(20, 10); wr(21, 500); wr(26, 0);
    check(wr(6, 0) == 0, "CH1 limit off");
    run_ms(50);
    check(ina[0].sovl == 0x7FFF && ina[0].suvl == 0x8000, "limits off: 7FFF / 8000");
    ina[0].peak_uv = 200000.0;
    run_s(0.5);
    check(!(st(0) & ST_OC) && ir(15) == 2, "limit off: no flag");
    usb_ok("CLR");

    section("voltage alarms");
    check(wr(7, 1150) == 0 && wr(8, 1460) == 0, "CH1 under 11.50 V, over 14.60 V");
    set_ch(0, 11.4, 0);
    run_s(0.5);
    check(st(0) & ST_UV, "11.4 V: under-voltage");
    set_ch(0, 11.65, 0);
    run_s(0.5);
    check(st(0) & ST_UV, "11.65 V: still (0.2 V hysteresis)");
    set_ch(0, 11.75, 0);
    run_s(0.5);
    check(!(st(0) & ST_UV), "11.75 V: cleared");
    set_ch(0, 14.7, 0);
    run_s(0.5);
    check((st(0) & ST_OV) && !(st(0) & ST_UV), "14.7 V: over-voltage");
    set_ch(0, 14.45, 0);
    run_s(0.5);
    check(st(0) & ST_OV, "14.45 V: still");
    set_ch(0, 14.35, 0);
    run_s(0.5);
    check(!(st(0) & ST_OV), "14.35 V: cleared");
    {   uint8_t r[] = {1, 2, 0, 0, 0, 24};
        set_ch(0, 11.0, 5.0);
        run_s(0.5);
        bus("FC2 read DI 0-23", r, 6);
        check(tx_n == 8 && txcap[2] == 3 && txcap[3] == (ST_OK | ST_UV | ST_FWD) && txcap[4] == ST_OK && txcap[5] == ST_OK,
              "discrete inputs = status bits, 8 per channel"); }
    wr(7, 0); wr(8, 0);
    set_ch(0, 12.0, 0);
    run_s(0.5);
    check(st(0) == ST_OK, "alarms off");

    section("missing, reset and wrong chips");
    ina[1].present = false;
    run_s(0.1);
    checkf(st(1) == 0 && ir(17) == 0 && ma(1) == 0, "CH2 gone: status 0, readings 0 (got %02X)", st(1));
    check(strstr(usb_cmd("R?"), "CH2 INA228 at 0x41 NOT ANSWERING") != NULL, "R? says CH2 is not answering");
    check(strstr(usb_cmd("SCAN"), "41 none") != NULL, "SCAN: 41 none");
    check(wr(31, 2) == 3, "zero CH2 while missing -> exception 03");
    {   int s0 = ina[1].setups;
        ina_power_up(1);
        set_ch(1, 12.5, 1.0);
        run_s(0.5);
        check(ina[1].setups == s0, "back, but not tried again before 1 s");
        run_s(1.5);
        checkf(ina[1].setups == s0 + 1 && st(1) == (ST_OK | ST_FWD) && ir(17) == 1250, "tried again within 1 s: set up, 12.50 V (got %02X)", st(1)); }
    {   int s0 = ina[2].setups;
        ina_reset(&ina[2]);             // power glitch: settings lost
        run_s(0.5);
        checkf(ina[2].setups == s0 + 1 && ina[2].adc_config == 0xBB6B && ina[2].diag_ctl == 0x8000 && (st(2) & ST_OK),
               "CH3 lost its settings: set up again at once"); }
    {   ina[0].adc_config = 0x0B6B;     // stops converting (shutdown mode)
        run_s(0.5);
        check(st(0) & ST_OK, "no new reading for 0.5 s: still OK");
        run_s(0.6);
        check(!(st(0) & ST_OK), "none for 0.9 s (3 readings + 0.5 s): not answering");
        run_s(1.2);
        check(ina[0].adc_config == 0xBB6B && (st(0) & ST_OK), "1 s later: set up again, answering"); }
    ina[1].device = 0x2260;             // an INA226-like chip
    ina[1].present = false;
    run_s(0.1);
    ina[1].present = true;
    run_s(2);
    check(!(st(1) & ST_OK), "wrong device ID: not used");
    check(strstr(usb_cmd("SCAN"), "41 other(5449,2260)") != NULL, "SCAN: 41 other(5449,2260)");
    ina_power_up(1);
    run_s(1.5);
    check(st(1) & ST_OK, "right chip: answering");

    section("channel not in use");
    {   check(wr(19, 0) == 0, "CH2 not in use");
        run_s(0.2);
        int r0 = ina[1].reads;
        run_s(3);
        check(ina[1].reads == r0, "no I2C traffic to it");
        check(st(1) == ST_OFF && ir(17) == 0, "status 40 (not in use), 0 V");
        check(strstr(usb_cmd("R?"), "CH2 not in use") != NULL, "R? says CH2 not in use");
        ina[1].present = false;
        run_s(2);
        check(!any_fault(), "a missing chip that isn't in use isn't a fault");
        ina_power_up(1);
        check(wr(19, 1) == 0, "CH2 in use again");
        run_s(0.5);
        check(st(1) & ST_OK, "CH2 answering"); }

    section("averaging");
    check(wr(30, 16) == 0, "16 averages");
    run_ms(50);
    check(ina[0].adc_config == 0xBB6A && ina[2].adc_config == 0xBB6A, "ADC_CONFIG BB6A");
    {   uint16_t r0 = readings;
        run_s(10);
        int n = (uint16_t)(readings - r0);
        checkf(n >= 3 * 250 && n <= 3 * 300, "about 30 readings / s per channel (%d in 10 s)", n); }
    check(wr(30, 5) == 3 && wr(30, 0) == 3 && wr(30, 2048) == 3 && wr(30, 1024) == 0, "averages 5, 0, 2048 refused; 1024 OK");
    run_s(10);
    check(st(0) & ST_OK, "1024 averages (2.15 s a reading) is not 'not answering'");
    wr(30, 64);
    run_s(1);

    section("settings in flash");
    check(wr(0, 50) == 0 && wr(1, 750) == 0 && wr(15, 2) == 0, "CH1 50 A / 75 mV, CH2 voltage from CH2");
    run_s(1);
    check(set_dirty, "not saved before 2 s");
    run_s(1.5);
    check(!set_dirty, "saved 2 s after the last change");
    reboot();
    check(hr(0) == 50 && hr(1) == 750 && hr(15) == 2, "kept over a reboot");
    stub_flash[SET_OFFSET + 10] ^= 0xFF;
    reboot();
    check(hr(0) == 10 && hr(1) == 500, "corrupted record: defaults");
    wr(0, 50);
    check(wr(31, 99) == 0 && hr(0) == 10, "command 99: defaults");
    check(wr(31, 98) == 3 && wr(31, 4) == 3, "unknown commands -> exception 03");
    run_s(3);

    section("Modbus tables and ranges");
    {   uint8_t r[] = {1, 4, 0, 0, 0, 49};
        bus("FC4 read IR0-48", r, 6);
        check(tx_n == 5 + 98 && txcap[2] == 98, "49 input registers"); }
    {   uint8_t r[] = {1, 4, 0, 49, 0, 1};
        bus("FC4 read IR49", r, 6);
        check(is_ex(4, 2), "IR49: exception 02"); }
    {   uint8_t r[] = {1, 3, 0, 0, 0, 32};
        bus("FC3 read HR0-31", r, 6);
        check(tx_n == 5 + 64, "32 holding registers"); }
    check(wr(32, 0) == 2, "HR32: exception 02");
    {   uint8_t r[] = {1, 2, 0, 0, 0, 25};
        bus("FC2 read DI0-24", r, 6);
        check(is_ex(2, 2), "DI24: exception 02"); }
    {   uint8_t r[] = {1, 1, 0, 0, 0, 1};
        bus("FC1 read coil 0", r, 6);
        check(is_ex(1, 2), "no coils: exception 02"); }
    {   uint8_t r[] = {1, 5, 0, 0, 0xFF, 0};
        bus("FC5 coil 0", r, 6);
        check(is_ex(5, 2), "no coils: exception 02"); }
    {   uint8_t r[] = {1, 4, 0, 100, 0, 4};
        bus("FC4 read IR100-103", r, 6);
        check(tx_n == 13 && txcap[3] == 0x01 && txcap[4] == 0x00, "firmware version 0100");
        check(txcap[9] == 0 && txcap[10] == 7, "board type 7 (dc3)"); }
    {   bool ok = true;
        for (int i = 0; i < H_AVG; i++) {
            const set_info_t *s = &CH_INFO[i % CH_REGS];
            uint16_t keep = set[i];
            bool sg = set_signed(i);
            if (mb_set_reg((uint16_t)i, (uint16_t)s->min) || mb_set_reg((uint16_t)i, (uint16_t)s->max)) {
                printf("  setting %d: limit refused\n", i);
                ok = false;
            }
            if ((s->min > (sg ? -32768 : 0) && mb_set_reg((uint16_t)i, (uint16_t)(s->min - 1)) != MB_EX_VALUE) ||
                (s->max < (sg ? 32767 : 65535) && mb_set_reg((uint16_t)i, (uint16_t)(s->max + 1)) != MB_EX_VALUE)) {
                printf("  setting %d: out of range accepted\n", i);
                ok = false;
            }
            mb_set_reg((uint16_t)i, keep);
        }
        check(ok, "holding 0-29: limits accepted, one past each limit -> exception 03"); }
    {   uint8_t r[] = {1, 16, 0, 6, 0, 3, 6, 0, 50, 0x04, 0x4C, 0x05, 0xB4};
        bus("FC16 HR6-8 = 50, 1100, 1460", r, 13);
        check(hr(6) == 50 && hr(7) == 1100 && hr(8) == 1460, "write several settings at once"); }
    wr(31, 99);
    {   uint8_t r[] = {0, 6, 0, 31, 0, 20};
        bus("broadcast HR31 = 20", r, 6);
        check(tx_n == 0, "broadcast command: no reply"); }
    run_s(3);

    section("USB commands");
    set_ch(0, 12.0, 5.0);
    run_s(1);
    {   const char *s = usb_cmd("R?");
        check(strstr(s, "CH1 12.000 V, 5.0000 A, 60.00 W, shunt 25.0000 mV (raw 25.0000 mV, 80000 LSB), bus 61440 LSB, STATUS 11") != NULL,
              "R? CH1 line with raw codes");
        check(strstr(s, "forward") && strstr(s, "over-current events"), "R? counter lines"); }
    check(strcmp(usb_cmd("SCAN"), "SCAN 40 INA228 41 INA228 44 INA228\n") == 0, "SCAN: all three");
    check(usb_ok("RESET 2") && usb_ok("RESET") && usb_err("RESET 4") && usb_err("RESET 1 2"), "RESET n / RESET; 4 -> ERR");
    check(usb_ok("CLR") && usb_err("CLR 1"), "CLR");
    check(usb_err("Z") && usb_err("Z 0") && usb_err("Z 4") && usb_err("Z 12"), "Z without / with a bad channel -> ERR");
    check(usb_ok("SET 3 -40") && strcmp(usb_cmd("GET 3"), "GET 3 -40\n") == 0, "SET 3 -40 / GET 3 -> -40 (signed)");
    check(strcmp(usb_cmd("GET 30"), "GET 30 64\n") == 0, "GET 30 -> 64");
    check(usb_err("SET 30 3") && usb_err("SET 32 1") && usb_err("GET 32") && usb_err("SET 1"), "bad SET / GET -> ERR");
    usb_ok("SET 3 0");
    check(usb_ok("SAVE") && !set_dirty, "SAVE");
    check(strncmp(usb_cmd("M?"), "M 1 19200", 9) == 0, "M? -> M 1 19200 ...");
    check(usb_ok("M 9 9600") && mb_address() == 9 && mb_baud() == 9600, "M 9 9600");
    check(usb_err("M 248") && usb_err("M 5 1234"), "M 248 / M 5 1234 -> ERR");
    check(usb_ok("M 1 19200"), "M 1 19200");
    check(usb_ok("P"), "P -> OK");
    check(strcmp(usb_cmd("V?"), "dc3 1.0\n") == 0, "V? -> dc3 1.0");
    check(strncmp(usb_cmd("?"), "R? | Z n", 8) == 0 && strncmp(usb_cmd("help"), "R? | Z n", 8) == 0, "? / HELP -> command list");
    check(usb_ok("p") && usb_ok("clr"), "lower case accepted");
    check(usb_err("XYZZY") && usb_err("R") && usb_err("SCAN 1") && usb_err("TOOLONGWORD 1") && usb_err("SAVE 1"),
          "unknown / malformed -> ERR");

    section("LED");
    {   int on = 0;
        for (int i = 0; i < 40; i++) { run_ms(25); on += pins[25]; }
        checkf(on >= 15 && on <= 25, "slow blink while all is well (%d of 40 on)", on);
        ina[2].present = false;
        run_s(0.1);
        int edges = 0; bool last = pins[25];
        for (int i = 0; i < 40; i++) { run_ms(25); if (pins[25] != last) edges++; last = pins[25]; }
        checkf(edges >= 8, "fast blink with a channel not answering (%d edges in 1 s)", edges);
        ina_power_up(2); }

    printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails != 0;
}
