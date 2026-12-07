// Host test: bat1 firmware 1.1 - MCP3421 shunt, ADC voltage + NTCs, coulomb
// counting, full sync, empty backstop, time to go, alarms, outputs, flash
// (settings + state-of-charge log), Modbus map and USB commands.
// The MCP3421 and the ADC are emulated below; time is the simulated T_us of
// sim_bus.c, extended to 64 bits.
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
// sim_bus.c's receive queue (1024 bytes) never rewinds; this test sends far
// more than that, so start each request at the front of the (empty) queue.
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

// ---- MCP3421 emulation --------------------------------------------------------
i2c_inst_t *stub_i2c0;
#define MCP_CONV_US 266667u          // 3.75 SPS
static bool mcp_present = true;
static int32_t mcp_code;             // 18-bit result the chip will report
static uint8_t mcp_cfg = 0x90;       // power-on default: continuous, 12 bit, x1
static bool mcp_new;
static uint64_t mcp_next;
static int mcp_cfg_writes, mcp_reads;
static unsigned i2c_baud;

uint i2c_init(i2c_inst_t *i, uint baud) { (void)i; i2c_baud = baud; return baud; }
int i2c_write_timeout_us(i2c_inst_t *i, uint8_t addr, const uint8_t *src, size_t len, bool nostop, uint t) {
    (void)i; (void)nostop; (void)t;
    if (!mcp_present || addr != 0x68 || len != 1) return PICO_ERROR_GENERIC;
    mcp_cfg = src[0] & 0x7F;         // RDY written as 0/1: no effect in continuous mode
    mcp_cfg_writes++;
    mcp_new = false;
    mcp_next = time_us_64() + MCP_CONV_US;
    return 1;
}
int i2c_read_timeout_us(i2c_inst_t *i, uint8_t addr, uint8_t *dst, size_t len, bool nostop, uint t) {
    (void)i; (void)nostop; (void)t;
    if (!mcp_present || addr != 0x68) return PICO_ERROR_GENERIC;
    uint64_t now = time_us_64();
    if (mcp_cfg & 0x10)
        while (now >= mcp_next) { mcp_new = true; mcp_next += MCP_CONV_US; }
    uint32_t u = (uint32_t)mcp_code & 0x3FFFFu;
    uint8_t b[4] = {(uint8_t)((u >> 16) | (mcp_code < 0 ? 0xFC : 0)), (uint8_t)(u >> 8), (uint8_t)u,
                    (uint8_t)(mcp_cfg | (mcp_new ? 0 : 0x80))};
    mcp_new = false;
    mcp_reads++;
    for (size_t k = 0; k < len; k++) dst[k] = b[k < 4 ? k : 3];
    return (int)len;
}
int i2c_write_blocking(i2c_inst_t *i, uint8_t a, const uint8_t *s, size_t n, bool ns) {
    return i2c_write_timeout_us(i, a, s, n, ns, 0);
}
int i2c_read_blocking(i2c_inst_t *i, uint8_t a, uint8_t *d, size_t n, bool ns) {
    return i2c_read_timeout_us(i, a, d, n, ns, 0);
}

// ---- ADC emulation (error diffusion, so the mean of the samples is exact) ----
static double adc_val[3] = {2400, 2048, 2048}, adc_err[3];
static unsigned adc_sel, adc_gpios;
void adc_init(void) {}
void adc_gpio_init(unsigned g) { adc_gpios |= 1u << (g - 26); }
void adc_select_input(unsigned c) { adc_sel = c; }
uint16_t adc_read(void) {
    adc_err[adc_sel] += adc_val[adc_sel];
    double r = floor(adc_err[adc_sel]);
    adc_err[adc_sel] -= r;
    return (uint16_t)r;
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

#define STEP_US 25000u
static void run_ms(double ms) {
    uint64_t n = (uint64_t)(ms * 1000.0 / STEP_US + 0.5);
    for (uint64_t k = 0; k < n; k++) {
        T_us += STEP_US;
        bat_poll();
    }
}
static void run_s(double s) { run_ms(s * 1000.0); }

// the chip sees the shunt voltage through R11 / R12, MCP_FRONT_GAIN lower
static void set_amps(double a) { mcp_code = (int32_t)lround(a * 192.0 * MCP_FRONT_GAIN); }   // 0.375 mV/A / 1.953125 uV
static void set_shunt_uv(double uv) { mcp_code = (int32_t)lround(uv * MCP_FRONT_GAIN / 1.953125); }
static void set_volts(double v) { adc_val[0] = v / (3.3 * 5.7) * 4095.0; }
static double ntc_counts(double t) {
    double r = 10000.0 * exp(3950.0 * (1.0 / (t + 273.15) - 1.0 / 298.15));
    return 4095.0 * r / (r + 10000.0);
}
static void set_temp(int ch, double t) { adc_val[ch] = ntc_counts(t); }

static int ir(int a) { return mb_get_reg(MB_INPUT, (uint16_t)a); }
static int irs(int a) { return (int16_t)mb_get_reg(MB_INPUT, (uint16_t)a); }
static int hr(int a) { return mb_get_reg(MB_HOLDING, (uint16_t)a); }
static bool alarm(int n) { return (ir(9) >> n) & 1; }
static uint8_t out_pins(void) {
    uint8_t v = 0;
    for (int i = 0; i < N_OUT; i++) v |= (uint8_t)(pins[OUT_PINS[i]] << i);
    return v;
}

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
static bool usb_err(const char *cmd) { return strncmp(usb_cmd(cmd), "ERR", 3) == 0; }

static void reboot(void) {
    T_us += 1000;
    outputs_init();
    bat_init();
}

static bool log_valid(int slot) { soc_rec_t r; return log_read(slot, &r); }
static uint32_t log_seq_at(int slot) { soc_rec_t r; return log_read(slot, &r) ? r.seq : 0; }

static void section(const char *s) { printf("\n---- %s\n", s); }

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(stub_flash, 0xFF, sizeof stub_flash);
    set_volts(13.2);
    set_amps(0);

    section("power-up");
    outputs_init();
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_BAT1);
    bat_init();
    check(SET_OFFSET == 65536 - 8192 && LOG_OFFSET == SET_OFFSET - 4 * 4096, "flash: settings sector below the Modbus sector, 4 log sectors below that");
    check(LOG_SLOTS == 64, "64 log slots (one 256-byte page each)");
    check(mcp_cfg == 0x1F && mcp_cfg_writes == 1, "MCP3421 configured 0x1F (continuous, 18 bit, x8)");
    check(i2c_baud == 100000 && adc_gpios == 7, "I2C 100 kHz, ADC on GP26-28");
    check(hr(1) == 1000 && hr(2) == 14200 && hr(3) == 20 && hr(4) == 180 && hr(5) == 12000 &&
          hr(6) == 50 && hr(7) == 990 && hr(8) == 200 && hr(9) == 750 && hr(10) == 10000 &&
          hr(11) == 0 && hr(12) == 10000 && hr(13) == 200 && hr(14) == 12200 && hr(15) == 14600 &&
          hr(16) == 0 && hr(17) == 550, "defaults (blank flash)");
    check(ir(3) == 1000 && ir(13) == 65535, "no saved SoC: 100 %, never synced to full");
    check(out_pins() == 0 && ir(10) == 0, "outputs off");
    run_ms(200);
    check(!mcp_ok && !(ir(11) & 1) && ir(9) == 0, "0.2 s: no MCP3421 result yet, no alarms yet");
    run_ms(1800);
    check(mcp_ok && (ir(11) & 1), "MCP3421 answering (status bit 0)");
    checkf(ir(9) == 0, "2 s: no alarms (IR9 = %02X)", ir(9));
    check(alarms_armed, "alarms armed");
    checkf(mcp_reads >= 70 && mcp_reads <= 110, "MCP3421 polled every 20 ms (one per 25 ms test step: %d reads in 2 s)", mcp_reads);

    section("battery voltage (ADC0 x 5.7)");
    adc_val[0] = 2400;
    run_ms(600);
    checkf(ir(0) == (int)lround(2400.0 / 4095 * 3.3 * 5.7 * 1000), "2400 counts -> %d mV (expect 11024)", ir(0));
    set_volts(13.3);
    run_ms(600);
    checkf(abs(ir(0) - 13300) <= 1, "13.300 V -> %d mV", ir(0));
    adc_val[0] = 4095;
    run_ms(600);
    checkf(ir(0) == 18810, "full scale 4095 -> %d mV (18810)", ir(0));
    set_volts(13.3);
    run_ms(600);
    check(wr(12, 10100) == 0, "voltage calibration 1.0100");
    checkf(abs(ir(0) - 13433) <= 1, "13.3 V x 1.01 -> %d mV", ir(0));
    check(usb_ok("SET 12 10000"), "USB SET 12 10000 (calibration back)");
    checkf(abs(ir(0) - 13300) <= 1, "back to %d mV", ir(0));

    section("current: MCP3421, sign, offset, calibration");
    set_amps(10);
    run_ms(600);
    checkf(irs(1) == 1000, "+10 A (charging) -> IR1 %d (0.01 A)", irs(1));
    checkf(irs(12) == 375, "shunt 3.75 mV -> IR12 %d (0.01 mV)", irs(12));
    checkf(irs(2) == 133, "power 13.3 V x 10 A -> %d W", irs(2));
    check((ir(11) & 0x0C) == 0x04, "status: charging");
    set_amps(-25.5);
    run_ms(600);
    checkf(irs(1) == -2550 && irs(2) == -339, "-25.5 A (discharging) -> %d, %d W", irs(1), irs(2));
    check((ir(11) & 0x0C) == 0x08, "status: discharging");
    set_amps(0.05);
    run_ms(600);
    checkf(irs(1) == 5 && (ir(11) & 0x0C) == 0, "0.05 A -> %d, neither charging nor discharging", irs(1));
    mcp_code = -1;
    run_ms(600);
    check(mcp_raw == -1 && irs(1) == -1, "code -1 (sign-extended) -> -0.0052 A -> -1");
    mcp_code = -131072;
    run_ms(600);
    checkf(mcp_raw == -131072 && irs(12) == -27421 && irs(1) == -32767,
           "most negative code: -256 mV at the chip = -274.2 mV at the shunt, current clamps (%ld, %d, %d)", (long)mcp_raw, irs(12), irs(1));
    mcp_code = 131071;
    run_ms(600);
    checkf(mcp_raw == 131071 && irs(12) == 27421, "most positive code: +274.2 mV at the shunt (%d)", irs(12));
    set_shunt_uv(50);                 // offset with no current: 24 LSB = 50.21 uV at the shunt
    run_s(3);
    checkf(irs(1) == 13, "50 uV offset reads %d (0.134 A)", irs(1));
    check(wr(26, 1) == 0, "command 1: zero the current");
    checkf(hr(11) == 50 && irs(1) == 0 && irs(12) == 0, "offset HR11 = %d uV, current %d", hr(11), irs(1));
    mcp_code = 1793 + 24;             // 10 A (3.75 mV x 0.9336 = 1793 LSB) on top of the offset
    run_ms(600);
    checkf(irs(1) == 1000, "10 A with the offset -> %d", irs(1));
    check(wr(10, 10100) == 0, "current calibration 1.0100");
    checkf(irs(1) == 1010, "-> %d", irs(1));
    run_s(3);
    const char *o = usb_cmd("CAL I 10");
    checkf(strncmp(o, "CAL I ", 6) == 0 && hr(10) >= 9990 && hr(10) <= 10010 && irs(1) == 1000, "USB CAL I 10 -> %d (cal %d)", irs(1), hr(10));
    check(usb_err("CAL I 0.2"), "CAL I 0.2: too small -> ERR");
    check(usb_err("CAL I -10"), "CAL I -10 while +10 A flows -> ERR");
    check(usb_err("CAL I 30"), "CAL I 30 (factor 3.0, out of range) -> ERR");
    check(usb_err("CAL X 3"), "CAL X 3 -> ERR");
    check(wr(8, 100) == 0, "shunt rating 100 A / 75 mV");
    checkf(irs(1) == 500, "-> half the current: %d", irs(1));
    check(wr(9, 500) == 0, "100 A / 50 mV");
    checkf(irs(1) == 750, "-> %d", irs(1));
    check(wr(8, 200) == 0 && wr(9, 750) == 0 && wr(11, 0) == 0 && wr(10, 10000) == 0, "back to 200 A / 75 mV, offset 0, cal 1");
    set_amps(0);
    run_s(3);
    check(usb_ok("Z"), "USB Z with nothing flowing");
    check(hr(11) == 0 && irs(1) == 0, "offset 0, current 0");
    {   o = usb_cmd("CAL?");
        checkf(strcmp(o, "CAL I 10000 V 10000 OFFSET 0\n") == 0, "CAL? -> %s", o); }
    check(usb_err("CAL V 0.5"), "CAL V 0.5 -> ERR");
    set_volts(13.0);
    run_ms(600);
    o = usb_cmd("CAL V 13.13");
    checkf(strncmp(o, "CAL V 10100", 11) == 0 && abs(ir(0) - 13130) <= 1, "USB CAL V 13.13 -> %d mV, cal %d", ir(0), hr(12));
    check(usb_ok("SET 12 10000"), "voltage calibration back to 1");
    set_volts(13.2);
    run_ms(600);

    section("NTC temperatures");
    adc_val[1] = 2048;
    adc_val[2] = 2048;
    run_ms(600);
    checkf(irs(7) == 250 && irs(8) == 250, "2048 counts -> %d, %d (25.0 C)", irs(7), irs(8));
    set_temp(1, 0);
    set_temp(2, 40);
    run_ms(600);
    checkf(abs(irs(7)) <= 1 && abs(irs(8) - 400) <= 1, "0 C -> %d, 40 C -> %d", irs(7), irs(8));
    adc_val[1] = 3156;
    run_ms(600);
    checkf(abs(irs(7)) <= 1, "3156 counts -> %d (0.0 C)", irs(7));
    set_temp(1, -20);
    set_temp(2, 100);
    run_ms(600);
    checkf(abs(irs(7) + 200) <= 1 && abs(irs(8) - 1000) <= 1, "-20 C -> %d, 100 C -> %d", irs(7), irs(8));
    adc_val[1] = 4095;
    run_ms(600);
    check(irs(7) == -32768 && alarm(5) && alarm(6), "NTC1 open -> -32768, sensor fault + any alarm");
    adc_val[1] = 0;
    run_ms(600);
    check(irs(7) == -32768 && alarm(5), "NTC1 shorted -> -32768, sensor fault");
    set_temp(1, 25);
    adc_val[2] = 4095;
    run_ms(600);
    check(irs(8) == -32768 && !alarm(5) && ir(9) == 0, "NTC2 open -> -32768, no alarm (NTC2 is optional)");
    adc_val[2] = 2;
    run_ms(600);
    check(irs(8) == -32768, "NTC2 shorted -> -32768");
    set_temp(2, 25);
    run_ms(600);

    section("alarms and hysteresis");
    check(ir(9) == 0, "no alarms");
    check(wr(27, 250) == 0 && ir(3) == 250, "set SoC 25.0 % (HR27)");
    run_ms(100);
    check(!alarm(0), "SoC 25 %: no low-SoC alarm (20 %)");
    wr(27, 199);
    run_ms(100);
    check(alarm(0) && alarm(6), "SoC 19.9 %: alarm 0 + any");
    wr(27, 215);
    run_ms(100);
    check(alarm(0), "SoC 21.5 %: still on (clears at 22 %)");
    wr(27, 220);
    run_ms(100);
    check(!alarm(0) && !alarm(6), "SoC 22.0 %: off");
    wr(27, 800);

    set_volts(12.15);
    run_ms(600);
    check(alarm(1) && alarm(6), "12.15 V: low voltage (12.2 V)");
    set_volts(12.38);
    run_ms(600);
    check(alarm(1), "12.38 V: still on (clears at 12.4 V)");
    set_volts(12.41);
    run_ms(600);
    check(!alarm(1) && ir(9) == 0, "12.41 V: off");
    set_volts(14.65);
    run_ms(600);
    check(alarm(2) && alarm(6), "14.65 V: high voltage (14.6 V)");
    set_volts(14.45);
    run_ms(600);
    check(alarm(2), "14.45 V: still on (clears at 14.4 V)");
    set_volts(14.39);
    run_ms(600);
    check(!alarm(2), "14.39 V: off");
    set_volts(13.2);

    set_temp(1, -2);
    run_ms(600);
    check(!alarm(3), "-2 C, not charging: no cold alarm");
    set_amps(5);
    run_ms(600);
    check(alarm(3) && alarm(6), "-2 C while charging: too cold to charge");
    set_amps(0);
    run_ms(600);
    check(alarm(3), "charging stopped: stays on (else a charger cut-off would oscillate)");
    set_temp(1, 1.5);
    run_ms(600);
    check(alarm(3), "1.5 C: still on (clears at 2 C)");
    set_temp(1, 2.1);
    run_ms(600);
    check(!alarm(3), "2.1 C: off");
    set_temp(1, -2);
    set_amps(-5);
    run_ms(600);
    check(!alarm(3), "-2 C while discharging: no cold alarm");
    adc_val[1] = 4095;
    set_amps(5);
    run_ms(600);
    check(!alarm(3) && alarm(5), "NTC1 open while charging: no cold alarm, sensor fault instead");
    set_amps(0);
    check(wr(16, (uint16_t)-50) == 0 && irs(7) == -32768, "no-charge temperature -5.0 C (s16)");
    set_temp(1, -3);
    set_amps(5);
    run_ms(600);
    check(!alarm(3), "-3 C charging with a -5 C limit: no alarm");
    set_temp(1, -6);
    run_ms(600);
    check(alarm(3), "-6 C charging: alarm");
    wr(16, 0);
    set_amps(0);
    set_temp(1, 25);
    run_ms(600);
    check(!alarm(3), "25 C: off");

    set_temp(1, 56);
    run_ms(600);
    check(alarm(4) && alarm(6), "56 C: high temperature (55 C)");
    set_temp(1, 53.5);
    run_ms(600);
    check(alarm(4), "53.5 C: still on (clears at 53 C)");
    set_temp(1, 52.9);
    run_ms(600);
    check(!alarm(4), "52.9 C: off");
    set_temp(1, 25);
    run_ms(600);

    mcp_present = false;
    run_ms(650);
    check(mcp_ok && !alarm(5), "MCP3421 silent for 0.65 s: not yet a fault");
    run_ms(400);
    check(!mcp_ok && !(ir(11) & 1) && alarm(5) && alarm(6), "silent > 1 s: status bit 0 clear, sensor fault");
    check(irs(1) == 0 && ir(5) == 65535 && ir(6) == 65535, "current 0, no time to go while silent");
    check(wr(26, 1) == 3, "command 1 (zero) while silent -> exception 03");
    check(usb_err("Z"), "USB Z while silent -> ERR");
    double soc_before = soc;
    set_amps(-50);
    run_s(10);
    check(soc == soc_before, "nothing counted while silent");
    mcp_present = true;
    mcp_cfg = 0x90;                   // chip came back from a power cycle: defaults
    run_s(2);
    check(mcp_cfg == 0x1F && mcp_ok && (ir(11) & 1) && !alarm(5), "back: reconfigured to 0x1F, answering, no fault");
    check(irs(1) == -5000, "reads -50 A again");
    set_amps(0);
    run_s(1);

    check(usb_ok("ALARM 4 1"), "USB ALARM 4 1");
    run_ms(50);
    check(alarm(4) && alarm(6), "forces high temperature");
    check(strcmp(usb_cmd("ALARM?"), "ALARM 50\n") == 0, "ALARM? -> 50");
    check(usb_ok("ALARM 4 0"), "USB ALARM 4 0");
    run_ms(100);
    check(ir(9) == 0, "back to normal");
    check(usb_err("ALARM 6 1") && usb_err("ALARM 2 2"), "ALARM 6 1 / ALARM 2 2 -> ERR");

    section("outputs: manual, follow alarm, inverted");
    {   uint8_t r[] = {1, 15, 0, 0, 0, 8, 1, 0x81};
        bus("FC15 coils 0-7 = 81", r, 8);
        uint8_t w[] = {1, 15, 0, 0, 0, 8};
        check(reply_is(w, 6), "echo"); }
    run_ms(50);
    check(out_pins() == 0x81 && ir(10) == 0x81 && pins[15] && pins[8], "OUT1 (GP15) + OUT8 (GP8) on");
    check(wr(0, 0x0100) == 3, "HR0 = 0100 -> exception 03");
    check(wr(0, 0x03) == 0 && hr(0) == 3, "HR0 = 03");
    run_ms(50);
    check(out_pins() == 0x03, "OUT1 + OUT2 on");
    check(wr(19, 2) == 0 && wr(20, 10) == 0 && wr(21, 7) == 0 && wr(22, 8) == 0,
          "modes: OUT2 = low V, OUT3 = NOT low V, OUT4 = any alarm, OUT5 = manual inverted");
    check(wr(23, 16) == 3, "mode 16 -> exception 03");
    run_ms(50);
    checkf(out_pins() == 0x15, "no alarm: OUT1 (manual), OUT3 (inverted), OUT5 (inverted manual off) -> %02X", out_pins());
    set_volts(12.0);
    run_ms(600);
    checkf(out_pins() == 0x1B && ir(10) == 0x1B, "low voltage: OUT1, OUT2, OUT4, OUT5 -> %02X", out_pins());
    {   uint8_t r[] = {1, 1, 0, 0, 0, 8};
        bus("FC1 read coils 0-7 (manual bits)", r, 6);
        uint8_t w[] = {1, 1, 1, 0x03};
        check(reply_is(w, 4), "coils read the manual bits 03"); }
    set_volts(13.2);
    run_ms(600);
    check(out_pins() == 0x15, "voltage back: OUT2/OUT4 off, OUT3 on");
    check(usb_ok("ALARM 1 1"), "USB ALARM 1 1");
    run_ms(50);
    check(out_pins() == 0x1B, "forced low-voltage alarm drives OUT2/OUT4, OUT3 off");
    usb_ok("ALARM 1 0");
    check(usb_ok("O 10"), "USB O 10 (manual OUT5 bit)");
    run_ms(50);
    checkf(out_pins() == 0x04 && hr(0) == 0x10, "OUT5 inverted manual on -> off; OUT1 manual off -> %02X", out_pins());
    check(strcmp(usb_cmd("O?"), "O 04\n") == 0, "O? -> 04 (as driven)");
    check(usb_err("O 100"), "O 100 -> ERR");
    for (int i = 18; i <= 25; i++) wr((uint16_t)i, 0);
    wr(0, 0);
    run_ms(50);
    check(out_pins() == 0, "all manual, all off");

    section("LED: slow blink running, fast blink on alarm");
    {   int edges = 0;
        bool last = pins[25];
        for (int k = 0; k < 80; k++) { run_ms(25); if (pins[25] != last) { edges++; last = pins[25]; } }
        checkf(edges >= 3 && edges <= 5, "2 s, no alarm: %d edges (1 Hz)", edges);
        usb_ok("ALARM 0 1");
        edges = 0;
        for (int k = 0; k < 80; k++) { run_ms(25); if (pins[25] != last) { edges++; last = pins[25]; } }
        checkf(edges >= 18 && edges <= 22, "2 s with an alarm: %d edges (5 Hz)", edges);
        usb_ok("ALARM 0 0"); }

    section("coulomb counting");
    set_volts(13.2);
    set_amps(0);
    wr(27, 500);
    run_s(1);
    check(ir(3) == 500 && ir(4) == 5000, "SoC 50.0 %, 50.00 Ah");
    check(ir(5) == 65535 && ir(6) == 65535, "idle: no time to empty / full");
    set_amps(-10);
    run_s(20 * 60);
    checkf(abs(ir(3) - 467) <= 1, "-10 A for 20 min -> SoC %d (46.7 %%)", ir(3));
    {   int want = (int)lround(soc * 100.0 / -i_avg * 60.0);
        checkf(fabs(i_avg + 10) < 0.1, "average current %.3f A", i_avg);
        checkf(ir(5) == want && ir(5) > 270 && ir(5) < 290, "time to empty %d min (%d), at 10 A", ir(5), want);
        check(ir(6) == 65535, "no time to full while discharging"); }
    set_amps(-20);
    run_s(180);
    checkf(i_avg < -16.0 && i_avg > -16.6, "3 min after a step to -20 A the average is %.2f A (3-min average)", i_avg);
    {   int want = (int)lround(soc * 100.0 / -i_avg * 60.0);
        checkf(abs(ir(5) - want) <= 1, "time to empty %d min follows the average (%d)", ir(5), want); }
    set_amps(-10);
    run_s(34 * 60);                   // 20 + 3 (x2) + 34 min = 60 min of 10 A
    checkf(fabs(soc - 0.40) < 0.0005, "1 h at 10 A (with a 3-min 20 A bump, -10 Ah total) -> %.4f %% (40 %%)", soc * 100);
    checkf(ir(3) == 400 && ir(4) == 4000, "IR3 %d, IR4 %d", ir(3), ir(4));
    set_amps(10);
    run_ms(600);
    check(ir(5) == 65535, "charging: no time to empty");
    {   int want = (int)lround((1 - soc) * 100.0 / (i_avg * 0.99) * 60.0);
        checkf(ir(6) == want && want > 360 && want < 365, "time to full %d min (%d: 60 Ah at 9.9 A)", ir(6), want); }
    run_s(3600 - 0.6);
    checkf(fabs(soc - 0.499) < 0.0005, "+10 A for 1 h at 99 %% efficiency -> %.4f %% (49.9 %%)", soc * 100);
    check(wr(7, 900) == 0, "charge efficiency 90 %");
    run_s(3600);
    checkf(fabs(soc - 0.589) < 0.0005, "+10 A for 1 h at 90 %% -> %.4f %% (58.9 %%)", soc * 100);
    wr(7, 990);
    check(wr(1, 2000) == 0, "capacity 200 Ah");
    checkf(abs(ir(3) - 589) <= 1 && abs(ir(4) - 11780) <= 10, "same SoC, 117.80 Ah remaining (%d)", ir(4));
    set_amps(-50);
    run_s(3600);
    checkf(fabs(soc - 0.339) < 0.0005, "-50 A for 1 h on 200 Ah -> %.4f %% (33.9 %%)", soc * 100);
    wr(1, 1000);
    set_amps(-100);
    run_s(3600);
    checkf(soc == 0 && ir(3) == 0 && ir(4) == 0, "counting stops at 0 %% (%.4f)", soc * 100);
    wr(27, 990);
    set_amps(50);
    set_volts(13.6);
    run_s(1800);
    checkf(soc == 1.0 && ir(3) == 1000, "counting stops at 100 %%");
    check(!(ir(11) & 2) && ir(13) == 65535, "100 % by counting is not a full sync");
    set_amps(0);
    set_volts(13.2);
    run_s(600);
    check(ir(5) == 65535 && ir(6) == 65535, "idle again: no times");

    section("full sync");
    wr(27, 900);
    set_volts(14.3);
    set_amps(5);
    run_s(300);
    check(!(ir(11) & 2) && ir(3) < 1000, "14.3 V but 5 A (tail 2 A): no sync");
    set_amps(1.5);
    run_s(100);
    set_volts(14.1);                  // dips below 14.2 V: the hold timer starts again
    run_s(1);
    set_volts(14.3);
    run_s(170);
    check(!(ir(11) & 2) && ir(3) < 1000, "170 s since the dip: not yet");
    run_s(15);
    checkf((ir(11) & 2) && ir(3) == 1000 && soc == 1.0, "after 180 s: synced, 100 %% (status %02X)", ir(11));
    check(ir(13) == 0, "hours since full: 0");
    set_volts(13.3);
    set_amps(0);
    run_s(2 * 3600 + 60);
    checkf(ir(13) == 2, "2 h later: %d h since full", ir(13));
    check(wr(26, 3) == 0, "command 3: save SoC");
    run_ms(50);
    reboot();
    run_s(2);
    checkf(ir(13) == 2 && !(ir(11) & 2), "after a reboot: still %d h since full, but status bit 1 (since power-up) clear", ir(13));
    wr(27, 900);
    wr(4, 10);
    set_volts(14.25);
    set_amps(-0.05);                  // the board's own draw, charger holding 14.25 V
    run_s(12);
    check((ir(11) & 2) && ir(3) == 1000, "-0.05 A (not discharging) at 14.25 V for 10 s hold: synced");
    wr(27, 900);
    set_amps(-0.5);
    run_s(30);
    check(ir(3) < 1000, "-0.5 A (discharging): no sync");
    wr(4, 180);
    set_volts(13.2);
    set_amps(0);

    section("empty backstop");
    wr(27, 300);
    set_volts(11.9);
    set_amps(-20);                    // 0.2 C: the voltage sags under load, no backstop
    run_s(30);
    checkf(ir(3) >= 290 && ir(3) < 300, "11.9 V at 20 A (0.2 C): no backstop (%d)", ir(3));
    wr(27, 300);
    set_amps(-5);
    run_s(9);
    checkf(ir(3) >= 299, "11.9 V at 5 A for 9 s: not yet (%d)", ir(3));
    run_s(2);
    checkf(ir(3) == 50, "after 10 s: pulled down to 5.0 %% (%d)", ir(3));
    run_s(60);
    checkf(ir(3) <= 50, "stays at or below 5 %% (%d)", ir(3));
    wr(27, 30);
    run_s(20);
    checkf(ir(3) <= 30 && ir(3) >= 29, "3 %% is not raised to 5 %% (%d)", ir(3));
    wr(6, 100);
    wr(27, 500);
    set_amps(0);
    run_s(11);
    checkf(ir(3) == 100, "backstop SoC 10 %%, no current: 50 %% -> %d", ir(3));
    wr(6, 50);
    wr(27, 500);
    set_amps(10);
    run_s(11);
    checkf(ir(3) == 50, "charging at 11.9 V also counts as nearly empty (%d)", ir(3));
    set_volts(13.2);
    set_amps(0);
    run_ms(600);
    wr(27, 500);
    run_s(11);
    check(ir(3) == 500, "13.2 V: no backstop");

    section("commands (holding 26) and set SoC (holding 27)");
    check(rd(3, 26) == 0, "HR26 reads 0");
    check(wr(26, 0) == 0, "command 0: nothing");
    check(wr(26, 5) == 3 && wr(26, 0xFFFF) == 3, "command 5 / 65535 -> exception 03");
    check(wr(26, 2) == 0 && ir(3) == 1000 && (ir(11) & 2) && ir(13) == 0, "command 2: full, synced");
    {   uint32_t s = log_seq;
        check(wr(26, 3) == 0, "command 3: save SoC");
        check(log_seq == s, "not in the Modbus callback (no flash from there)...");
        run_ms(50);
        check(log_seq == s + 1, "...but on the next pass of the loop"); }
    check(wr(1, 1234) == 0 && wr(17, 600) == 0 && wr(10, 9000) == 0, "change capacity, high temp, current cal");
    check(wr(26, 4) == 0, "command 4: defaults");
    check(hr(1) == 1000 && hr(17) == 550 && hr(10) == 10000, "defaults back");
    check(wr(27, 1001) == 3, "SoC 100.1 % -> exception 03");
    check(wr(27, 0) == 0 && ir(3) == 0 && rd(3, 27) == 0, "SoC 0");
    check(wr(27, 1000) == 0 && rd(3, 27) == 1000, "SoC 100.0 %");
    check(wr(27, 333) == 0 && rd(4, 3) == 333 && rd(4, 4) == 3330, "SoC 33.3 % -> 33.30 Ah");
    run_s(3);

    section("settings in flash");
    {   set_rec_t r0;
        memcpy(&r0, stub_flash + SET_OFFSET, sizeof r0);
        uint8_t r[] = {1, 16, 0, 16, 0, 3, 6, 0xFF, 0xCE, 0x02, 0x58, 0, 9};
        bus("FC16 HR16-18 = -50, 600, 9", r, 13);
        uint8_t w[] = {1, 16, 0, 16, 0, 3};
        check(reply_is(w, 6), "echo");
        check((int16_t)hr(16) == -50 && hr(17) == 600 && hr(18) == 9, "HR16 -5.0 C, HR17 60.0 C, OUT1 mode 9");
        check(wr(1, 2000) == 0, "capacity 200 Ah");
        run_ms(1500);
        check(memcmp(&r0, stub_flash + SET_OFFSET, sizeof r0) == 0, "1.5 s after the last change: flash untouched");
        run_ms(600);
        set_rec_t r1;
        memcpy(&r1, stub_flash + SET_OFFSET, sizeof r1);
        check(r1.magic == SET_MAGIC && r1.version == SET_VERSION && r1.reg[0] == 2000 && r1.reg[15] == (uint16_t)-50,
              "2 s after: saved (magic, version, values)"); }
    {   uint16_t h2 = hr(2), h3 = hr(3), h4 = hr(4);
        uint8_t r[] = {1, 16, 0, 2, 0, 3, 6, 0x37, 0x78, 0x00, 0x0A, 0x27, 0x10};
        bus("FC16 HR2-4 = 14200, 10, 10000 (bad)", r, 13);
        check(is_ex(16, 3), "exception 03 (hold time 10000 s > 3600)");
        check(h3 != 10 && hr(2) == h2 && hr(3) == h3 && hr(4) == h4,
              "nothing written: the registers before the bad one are put back (modbus_rtu: all or nothing)");
        wr(3, 20); }
    wr(27, 640);
    run_s(3);
    set_volts(13.2);
    // OUT1 mode 9: on while there is NO low-SoC alarm. Must stay off until armed.
    reboot();
    run_ms(1000);
    check(out_pins() == 0 && ir(9) == 0, "reboot: 1.0 s after power-up, OUT1 (inverted mode) still off");
    run_ms(1000);
    check(out_pins() == 0x01, "after 1.5 s: armed, OUT1 on (no low-SoC alarm)");
    check(hr(1) == 2000 && (int16_t)hr(16) == -50 && hr(17) == 600 && hr(18) == 9, "settings came back from flash");
    check(hr(0) == 0, "manual outputs are not saved");
    stub_flash[SET_OFFSET + 12] ^= 0x01;   // corrupt one bit of a setting
    reboot();
    run_s(2);
    check(hr(1) == 1000 && hr(16) == 0 && hr(18) == 0, "corrupt settings record -> defaults");
    {   set_rec_t r;                       // valid checksum but an out-of-range value
        make_set_rec(&r);
        r.reg[H_EFF - 1] = 2000;
        r.crc = crc32(&r, offsetof(set_rec_t, crc));
        memset(stub_flash + SET_OFFSET, 0xFF, 4096);
        memcpy(stub_flash + SET_OFFSET, &r, sizeof r);
        wr(1, 1500);
        reboot();
        check(hr(1) == 1000 && hr(7) == 990, "record with an out-of-range value -> defaults"); }
    check(usb_ok("SET 1 1100") && usb_ok("SAVE"), "USB SET 1 1100, SAVE");
    {   set_rec_t r;
        memcpy(&r, stub_flash + SET_OFFSET, sizeof r);
        check(r.reg[0] == 1100 && !set_dirty, "SAVE wrote the settings at once"); }
    wr(1, 1000);
    run_s(3);

    section("state-of-charge log");
    memset(stub_flash + LOG_OFFSET, 0xFF, LOG_SLOTS * FLASH_PAGE_SIZE);
    wr(27, 720);
    reboot();
    run_s(1);
    check(ir(3) == 1000 && log_seq == 0 && log_next == 0, "empty log: 100 %, start at slot 0");
    wr(27, 720);
    run_s(598);
    check(log_seq == 0 && !log_valid(0), "599 s: not saved yet");
    run_s(2);
    check(log_seq == 1 && log_valid(0) && log_seq_at(0) == 1, "10 min: record 1 in slot 0");
    run_s(600);
    check(log_seq == 2 && log_seq_at(1) == 2, "20 min: record 2 in slot 1");
    wr(27, 456);
    soc_save_req = true;              // as command 3
    run_ms(50);
    wr(27, 999);
    reboot();
    run_s(1);
    checkf(ir(3) == 456 && log_seq == 3 && log_next == 3, "reboot: newest record (45.6 %%) restored (%d), next slot 3", ir(3));
    for (int k = 0; k < 61; k++) {    // fill slots 3-63
        wr(27, (uint16_t)(100 + k));
        wr(26, 3);
        run_ms(50);
    }
    check(log_seq == 64 && log_next == 0, "64 records: every slot used");
    {   bool all = true;
        for (int s = 0; s < LOG_SLOTS; s++) all = all && log_seq_at(s) == (uint32_t)s + 1;
        check(all, "slot n holds record n+1"); }
    reboot();
    run_s(1);
    checkf(ir(3) == 160 && log_next == 0, "reboot with a full log: newest (16.0 %%) restored (%d)", ir(3));
    wr(27, 777);
    wr(26, 3);
    run_ms(50);
    check(log_seq_at(0) == 65, "wrap: record 65 in slot 0 (sector 0 erased)");
    {   bool blank = true;
        for (int s = 1; s < 16; s++) blank = blank && page_blank(s);
        check(blank, "rest of sector 0 blank");
        bool kept = true;
        for (int s = 16; s < 64; s++) kept = kept && log_seq_at(s) == (uint32_t)s + 1;
        check(kept, "sectors 1-3 untouched (records 17-64 still there)"); }
    reboot();
    run_s(1);
    check(ir(3) == 777 && log_next == 1 && log_seq == 65, "reboot after the wrap: 77.7 % from slot 0, next slot 1");
    for (int k = 0; k < 16; k++) { wr(27, (uint16_t)(200 + k)); wr(26, 3); run_ms(50); }
    check(log_seq_at(16) == 81 && log_seq_at(17) == 0 && page_blank(17), "slot 16: record 81; sector 1 erased on wrapping into it");
    check(log_seq_at(32) == 33, "sector 2 still untouched");
    stub_flash[LOG_OFFSET + 16 * FLASH_PAGE_SIZE + 8] ^= 0x10;   // corrupt the newest record
    reboot();
    run_s(1);
    checkf(ir(3) == 214 && log_seq == 80 && log_next == 16, "corrupt newest record (slot 16): the one before (21.4 %%) is used (%d)", ir(3));
    wr(26, 3);
    run_ms(50);
    check(log_seq_at(16) == 81 && log_seq == 81, "next save: slot 16 (sector start, erased again)");
    wr(27, 300);
    wr(26, 3);
    run_ms(50);
    check(log_seq_at(17) == 82, "record 82 (30.0 %) in slot 17");
    stub_flash[LOG_OFFSET + 17 * FLASH_PAGE_SIZE + 9] ^= 0x01;   // as if the power failed while writing it
    reboot();
    run_s(1);
    checkf(ir(3) == 214 && log_seq == 81 && log_next == 17, "half-written record ignored: 21.4 %% from record 81 (%d)", ir(3));
    wr(26, 3);
    run_ms(50);
    check(!log_valid(17) && log_seq_at(18) == 82, "next save skips the spoilt page (slot 17), uses slot 18");
    {   soc_rec_t r;
        log_read(18, &r);
        check(r.soc_e8 == 21400000 && r.full_s == LOG_NEVER, "record holds SoC x 1e8, and 'never synced' (log wiped above)"); }
    wr(27, 500);
    run_s(1);

    section("Modbus tables and ranges");
    {   uint8_t r[] = {1, 4, 0, 0, 0, 14};
        bus("FC4 read IR0-13", r, 6);
        check(tx_n == 5 + 28 && txcap[2] == 28, "14 input registers"); }
    {   uint8_t r[] = {1, 4, 0, 0, 0, 15};
        bus("FC4 read IR0-14 (one too far)", r, 6);
        check(is_ex(4, 2), "exception 02"); }
    {   uint8_t r[] = {1, 4, 0, 14, 0, 1};
        bus("FC4 read IR14", r, 6);
        check(is_ex(4, 2), "exception 02"); }
    {   uint8_t r[] = {1, 3, 0, 0, 0, 28};
        bus("FC3 read HR0-27", r, 6);
        check(tx_n == 5 + 56, "28 holding registers"); }
    {   uint8_t r[] = {1, 3, 0, 27, 0, 2};
        bus("FC3 read HR27-28 (28 missing)", r, 6);
        check(is_ex(3, 2), "exception 02"); }
    check(wr(28, 0) == 2, "FC6 HR28 -> exception 02");
    {   uint8_t r[] = {1, 1, 0, 0, 0, 9};
        bus("FC1 read coils 0-8 (one too far)", r, 6);
        check(is_ex(1, 2), "exception 02"); }
    {   uint8_t r[] = {1, 5, 0, 8, 0xFF, 0};
        bus("FC5 coil 8 (no OUT9)", r, 6);
        check(is_ex(5, 2), "exception 02"); }
    {   uint8_t r[] = {1, 5, 0, 7, 0xFF, 0};
        bus("FC5 coil 7 (OUT8) on", r, 6);
        check(reply_is(r, 6) && hr(0) == 0x80, "echo, HR0 = 80"); }
    {   uint8_t r[] = {1, 2, 0, 0, 0, 7};
        usb_ok("ALARM 2 1");
        run_ms(50);
        bus("FC2 read alarms 0-6", r, 6);
        uint8_t w[] = {1, 2, 1, 0x44};
        check(reply_is(w, 4), "high voltage + any = 44");
        usb_ok("ALARM 2 0"); }
    {   uint8_t r[] = {1, 2, 0, 0, 0, 8};
        bus("FC2 read 8 discrete inputs (only 7)", r, 6);
        check(is_ex(2, 2), "exception 02"); }
    {   uint8_t r[] = {1, 4, 0, 100, 0, 4};
        bus("FC4 read IR100-103", r, 6);
        check(tx_n == 13 && txcap[3] == 0x01 && txcap[4] == 0x01, "firmware version 0101");
        check(txcap[9] == 0 && txcap[10] == MB_BOARD_BAT1, "board type 5 (bat1)"); }
    {   uint8_t r[] = {1, 3, 0, 100, 0, 2};
        bus("FC3 read HR100-101", r, 6);
        uint8_t w[] = {1, 3, 4, 0, 1, 0, 192};
        check(reply_is(w, 7), "address 1, 19200 baud"); }
    // every setting: just inside its range is accepted, just outside is refused
    {   bool ok = true;
        for (int i = 1; i <= N_SET; i++) {
            const set_info_t *s = &SET_INFO[i];
            uint16_t keep = set[i];
            if (mb_set_reg((uint16_t)i, (uint16_t)s->min) || mb_set_reg((uint16_t)i, (uint16_t)s->max)) {
                printf("  setting %d: limit refused\n", i);
                ok = false;
            }
            if ((s->min > (set_signed(i) ? -32768 : 0) && mb_set_reg((uint16_t)i, (uint16_t)(s->min - 1)) != MB_EX_VALUE) ||
                (s->max < (set_signed(i) ? 32767 : 65535) && mb_set_reg((uint16_t)i, (uint16_t)(s->max + 1)) != MB_EX_VALUE)) {
                printf("  setting %d: out of range accepted\n", i);
                ok = false;
            }
            mb_set_reg((uint16_t)i, keep);
        }
        check(ok, "holding 1-25: limits accepted, one past each limit -> exception 03"); }
    check(wr(1, 0) == 3 && wr(7, 499) == 3 && wr(7, 1001) == 3 && wr(15, 20001) == 3, "examples: capacity 0, efficiency 49.9 / 100.1 %, 20.001 V");
    check(wr(17, (uint16_t)-401) == 3 && wr(17, (uint16_t)-400) == 0 && wr(17, 550) == 0, "high temp -40.1 C refused, -40.0 C accepted");
    {   uint8_t r[] = {0, 6, 0, 27, 0x01, 0xF4};
        bus("broadcast HR27 = 500", r, 6);
        check(tx_n == 0 && ir(3) == 500, "no reply, SoC 50 %"); }
    run_s(3);

    section("USB commands");
    {   const char *s = usb_cmd("R?");
        check(strstr(s, "V 13.2") && strstr(s, "MCP3421 OK") && strstr(s, "SOC 50.00 %") && strstr(s, "T1 25.0 C") &&
              strstr(s, "raw 0.0000 mV (0 LSB)") && strstr(s, "ADC0 2873.") && strstr(s, "T1 25.0 C (ADC 2047.5)"), "R? shows readings, raw shunt and ADC counts"); }
    check(usb_ok("F") && ir(3) == 1000 && (ir(11) & 2), "F -> 100 %, synced");
    check(usb_ok("SOC 42.5") && ir(3) == 425, "SOC 42.5");
    check(strcmp(usb_cmd("SOC?"), "SOC 42.5\n") == 0, "SOC? -> 42.5");
    check(usb_err("SOC 101") && usb_err("SOC -1") && usb_err("SOC x"), "SOC 101 / -1 / x -> ERR");
    check(usb_ok("soc 12"), "lower case: soc 12");
    check(ir(3) == 120, "SoC 12.0 %");
    set_shunt_uv(20);                 // 10 LSB = 20.92 uV at the shunt
    run_s(3);
    check(usb_ok("Z") && hr(11) == 21, "Z -> offset 21 uV");
    set_amps(0);
    usb_ok("SET 11 0");
    check(usb_ok("SET 16 -30") && (int16_t)hr(16) == -30, "SET 16 -30");
    check(strcmp(usb_cmd("GET 16"), "GET 16 -30\n") == 0, "GET 16 -> -30");
    check(strcmp(usb_cmd("GET 1"), "GET 1 1000\n") == 0, "GET 1 -> 1000");
    check(usb_err("SET 7 2000") && usb_err("SET 28 1") && usb_err("SET 1") && usb_err("GET 28"), "bad SET / GET -> ERR");
    usb_ok("SET 16 0");
    check(usb_ok("SET 26 3"), "SET 26 3 (command via USB)");
    check(usb_ok("SAVE") && !set_dirty, "SAVE");
    check(strncmp(usb_cmd("M?"), "M 1 19200", 9) == 0, "M? -> M 1 19200 ...");
    check(usb_ok("M 9 9600") && mb_address() == 9 && mb_baud() == 9600, "M 9 9600");
    check(usb_err("M 248") && usb_err("M 5 1234"), "M 248 / M 5 1234 -> ERR");
    check(usb_ok("M 1 19200"), "M 1 19200");
    check(usb_ok("P"), "P -> OK");
    check(strcmp(usb_cmd("V?"), "bat1 1.1\n") == 0, "V? -> bat1 1.1");
    check(strncmp(usb_cmd("?"), "R? | Z", 6) == 0 && strncmp(usb_cmd("H"), "R? | Z", 6) == 0 &&
          strncmp(usb_cmd("help"), "R? | Z", 6) == 0, "? / H / HELP -> command list");
    check(usb_err("XYZZY") && usb_err("R") && usb_err("Z 1") && usb_err("TOOLONGWORD 1") && usb_err("SAVE 1"),
          "unknown / malformed -> ERR");

    printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails != 0;
}
