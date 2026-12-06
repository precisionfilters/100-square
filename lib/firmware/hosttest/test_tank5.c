// Host test: tank5 firmware 1.0 - probe drive on two 74HC4051s, tank
// grouping and per-tank levels / order faults, MCP3424 conversion and the
// ratiometric fresh-tank reading, SCL3300 start-up / frames / tilt, tilt
// correction against a model tank, holds (motion, pump), fill table, settings
// in flash, the Modbus register map and USB commands.
//
// Simulated here:
//   - probes: the switch channel on GP13-15 picks a probe on each bank (U2 on
//     ADC0, U3 on ADC2, tables from tank5/README.md); it reads 2048 +- swing/2
//     with the drive pin GP27, rubbish for the first samples after a switch.
//   - MCP3424 at 0x68: one-shot conversions of 266.7 ms, 18-bit codes of the
//     voltage at each input (sensor volts / 3), RDY bit, power-on config 0x90.
//   - SCL3300 on SPI0: 32-bit off-frame protocol with CRC and return status,
//     SW reset, modes, ANG_CTRL, STATUS flags (cleared on read), WHOAMI,
//     accelerations and angles from a gravity vector plus vibration.
// The drive timer callback is called directly, one tick per half drive cycle.
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

#define D2R (3.14159265358979323846 / 180.0)
static int gpio_func[30];
void gpio_put(uint p, bool v) { pins[p] = v; }
void gpio_set_function(uint p, int f) { gpio_func[p] = f; }

// ---- probes: two 74HC4051s ---------------------------------------------------------
static const int U2_Y[8] = {5, 3, 7, 0, 1, 6, 2, 4};   // README: probes 1-8 on U2
static const int U3_Y[8] = {4, 6, 7, 5, 3, 0, 1, 2};   // probes 9-16 on U3 (level8's)
static int swing[16];
static int dc_offset, noise, garbage = 4;
static int adc_on, adc_pin_on[30], adc_ch = -1;
static int last_y = -1, since_switch;
static int y_dwell[8];           // ADC0 reads with the switches on Y0-Y7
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

uint16_t adc_read(void) {
    int pin = adc_ch == 0 ? 26 : adc_ch == 2 ? 28 : -1;
    if (!adc_on || pin < 0 || !adc_pin_on[pin]) return 0;
    int y = pins[13] | pins[14] << 1 | pins[15] << 2;
    if (adc_ch == 0) {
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
        v = hi ? 4095 : 0;
    } else {
        int s = swing[p];
        v = 2048 + dc_offset + (hi ? (s + 1) / 2 : -(s / 2));
        if (noise) {
            lcg = lcg * 1103515245u + 12345u;
            v += (int)((lcg >> 16) % (uint32_t)(2 * noise + 1)) - noise;
        }
    }
    return (uint16_t)(v < 0 ? 0 : v > 4095 ? 4095 : v);
}

// ---- drive timer ----------------------------------------------------------------------
static repeating_timer_t *tmr;
static repeating_timer_callback_t tmr_cb;
static int64_t tmr_delay;
static int tmr_adds;
static bool drive_low_at_add = true;

bool add_repeating_timer_us(int64_t d, repeating_timer_callback_t cb, void *ud, repeating_timer_t *out) {
    if (tmr_cb) printf("  FAIL  timer added twice without a cancel\n");
    if (pins[27]) drive_low_at_add = false;
    out->delay_us = d;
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
    tmr_cb = NULL;
    return true;
}

// ---- MCP3424 ---------------------------------------------------------------------------
i2c_inst_t *stub_i2c0 = (i2c_inst_t *)&lcg;
static unsigned i2c_baud;
static double vin[4];            // volts at CH1-CH4's inputs (after the dividers)
static bool mcp_present = true;
static uint8_t mcp_reg = 0x10;   // config (RDY kept apart): power-on = continuous, CH1, 12 bit
static bool mcp_conv, mcp_done;
static uint32_t mcp_t0;
static int32_t mcp_data;
static uint8_t mcp_log[64];
static int mcp_nlog;

uint i2c_init(i2c_inst_t *i, uint b) { (void)i; i2c_baud = b; return b; }

static int32_t mcp_code(double v) {
    double c = floor(v / (2.048 / 131072.0) + 0.5);
    return (int32_t)(c > 131071 ? 131071 : c < -131072 ? -131072 : c);
}

int i2c_write_timeout_us(i2c_inst_t *i, uint8_t addr, const uint8_t *src, size_t len, bool ns, uint to) {
    (void)i; (void)ns; (void)to;
    if (!mcp_present || addr != 0x68 || len != 1) return PICO_ERROR_GENERIC;
    mcp_reg = src[0] & 0x7F;
    if (mcp_nlog < 64) mcp_log[mcp_nlog++] = src[0];
    if ((src[0] & 0x80) && !(src[0] & 0x10)) {       // one-shot start
        mcp_conv = true;
        mcp_done = false;
        mcp_t0 = T_us;
    }
    return 1;
}

int i2c_read_timeout_us(i2c_inst_t *i, uint8_t addr, uint8_t *dst, size_t len, bool ns, uint to) {
    (void)i; (void)ns; (void)to;
    if (!mcp_present || addr != 0x68) return PICO_ERROR_GENERIC;
    if (mcp_conv && T_us - mcp_t0 >= 266667u) {
        mcp_conv = false;
        mcp_done = true;
        mcp_data = mcp_code(vin[(mcp_reg >> 5) & 3]);
    }
    uint32_t d = (uint32_t)mcp_data & 0x3FFFFu;
    if (mcp_data < 0) d |= 0xFC0000u;                // sign bits repeated (18-bit mode)
    uint8_t b[4] = {(uint8_t)(d >> 16), (uint8_t)(d >> 8), (uint8_t)d,
                    (uint8_t)(mcp_reg | (mcp_done ? 0 : 0x80))};
    memcpy(dst, b, len < 4 ? len : 4);
    return (int)len;
}

// sensor (connector) volts -> the input after the 20k / 10k divider
static double s5v = 5.0;
static void set_conn(int ch, double v) { vin[ch - 1] = v / 3.0; }
// a 0-5 kPa, 0.5-4.5 V ratiometric sensor with head_mm of water over it
static void set_head(int f, double head_mm) {
    double ratio = 0.1 + 0.8 * head_mm * 9.80665 / 5000.0;
    set_conn(f == 0 ? 3 : 4, ratio * s5v);
}

// ---- SCL3300 ---------------------------------------------------------------------------
spi_inst_t *stub_spi0 = (spi_inst_t *)&lcg;
static unsigned spi_baud, spi_bits = 99, spi_cpol = 9, spi_cpha = 9, spi_order = 9;
static struct {
    bool present;
    int mode;                    // 1-4
    bool ang_on;
    uint16_t status;
    uint32_t reset_us, mode_us;
    uint32_t pending;            // response for the next frame
    double gx, gy, gz;           // gravity in the sensor's axes, g
    double vib;                  // vibration, g (random, each axis)
    double temp_c;
    bool whoami_bad;
    int corrupt;                 // responses to corrupt (CRC)
    int crc_err;                 // request frames with a bad CRC
    int cs_errors;               // frames with CS not low
    int frames;
    uint32_t log[128], log_t[128];
    int nlog;
} scl = {.present = true, .mode = 1, .gz = 1.0, .temp_c = 25.0};

static uint8_t crc_ref(uint32_t d) {   // the datasheet's Figure 15 code
    uint8_t crc = 0xFF;
    for (int i = 31; i > 7; i--) {
        uint8_t bit = (uint8_t)((d >> i) & 1u), t = (uint8_t)(crc & 0x80);
        if (bit) t ^= 0x80;
        crc = (uint8_t)(crc << 1);
        if (t) crc ^= 0x1D;
    }
    return (uint8_t)~crc;
}

static void scl_power_on(void) {
    scl.mode = 1;
    scl.ang_on = false;
    scl.status = 0x0012;         // PWR + MODE_CHANGE after start-up / reset
    scl.reset_us = T_us;
    scl.mode_us = T_us;
    scl.pending = 0xDEADBEEFu;   // the first response after reset is undefined
}

static int16_t acc_lsb(double g) {
    static const double sens[4] = {6000, 3000, 12000, 12000};
    double v = g * sens[scl.mode - 1];
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

static double noisy(double g) {
    if (scl.vib == 0) return g;
    lcg = lcg * 1103515245u + 12345u;
    return g + scl.vib * (((lcg >> 16) % 2001) / 1000.0 - 1.0);
}

static uint32_t scl_answer(uint32_t cmd) {
    static const int settle_ms[4] = {25, 15, 100, 100};
    unsigned op = cmd >> 26, addr = op & 0x1F, rw = op >> 5;
    uint16_t data = (uint16_t)(cmd >> 8), out = 0;
    bool bad_crc = crc_ref(cmd) != (uint8_t)cmd;
    if (bad_crc) scl.crc_err++;
    bool settled = T_us - scl.mode_us >= (uint32_t)settle_ms[scl.mode - 1] * 1000u;
    double ax = noisy(scl.gx), ay = noisy(scl.gy), az = noisy(scl.gz);
    if (scl.mode >= 3 && acos(fmin(1.0, fabs(scl.gz))) > 10.0 * D2R) scl.status |= 0x0040;   // SAT
    if (scl.vib > 0.5) scl.status |= 0x0040;
    unsigned rs = T_us - scl.reset_us < 1000u ? 0 : scl.status ? 3 : 1;
    if (bad_crc) rs = 3;
    if (!bad_crc && rw) {
        if (addr == 0x0D) {
            if (data == 0x0020) {
                scl_power_on();
                return 0x5A5A5A5Au;          // undefined
            }
            if (data <= 3) {
                scl.mode = data + 1;
                scl.mode_us = T_us;
                scl.status |= 0x0002;        // MODE_CHANGE
            }
        } else if (addr == 0x0C) {
            scl.ang_on = data == 0x1F;
        }
        out = data;
    } else if (!bad_crc) {
        double deg = 0;
        switch (addr) {
        case 1: out = settled ? (uint16_t)acc_lsb(ax) : 0x7FFF; break;
        case 2: out = settled ? (uint16_t)acc_lsb(ay) : 0x7FFF; break;
        case 3: out = settled ? (uint16_t)acc_lsb(az) : 0x7FFF; break;
        case 5: out = (uint16_t)(int16_t)lround((scl.temp_c + 273.0) * 18.9); break;
        case 6: out = scl.status; scl.status = 0; break;
        case 9: deg = atan2(ax, sqrt(ay * ay + az * az)) / D2R; goto ang;
        case 10: deg = atan2(ay, sqrt(ax * ax + az * az)) / D2R; goto ang;
        case 11: deg = atan2(az, sqrt(ax * ax + ay * ay)) / D2R;
        ang:
            out = !scl.ang_on ? 0 : settled ? (uint16_t)(int16_t)lround(deg / 90.0 * 16384.0) : 0x7FFF;
            break;
        case 0x10: out = scl.whoami_bad ? 0x00C3 : 0x00C1; break;
        default: out = 0; break;
        }
    }
    uint32_t r = (uint32_t)op << 26 | (uint32_t)rs << 24 | (uint32_t)out << 8;
    return r | crc_ref(r);
}

uint spi_init(spi_inst_t *s, uint b) { (void)s; spi_baud = b; return b; }
void spi_set_format(spi_inst_t *s, uint bits, spi_cpol_t cpol, spi_cpha_t cpha, spi_order_t order) {
    (void)s;
    spi_bits = bits; spi_cpol = cpol; spi_cpha = cpha; spi_order = order;
}

int spi_write_read_blocking(spi_inst_t *s, const uint8_t *src, uint8_t *dst, size_t len) {
    (void)s;
    if (pins[5] || len != 4) scl.cs_errors++;
    if (!scl.present) {
        memset(dst, 0xFF, len);
        return (int)len;
    }
    uint32_t cmd = (uint32_t)src[0] << 24 | (uint32_t)src[1] << 16 | (uint32_t)src[2] << 8 | src[3];
    if (scl.nlog < 128) {
        scl.log[scl.nlog] = cmd;
        scl.log_t[scl.nlog++] = T_us;
    }
    scl.frames++;
    uint32_t out = scl.pending;
    if (scl.corrupt > 0) {
        out ^= 0x00000100u;
        scl.corrupt--;
    }
    dst[0] = (uint8_t)(out >> 24); dst[1] = (uint8_t)(out >> 16); dst[2] = (uint8_t)(out >> 8); dst[3] = (uint8_t)out;
    scl.pending = scl_answer(cmd);
    return (int)len;
}

// the board's tilt: the sensor's X axis a degrees above horizontal, Y b degrees
static void set_tilt(double a, double b) {
    scl.gx = sin(a * D2R);
    scl.gy = sin(b * D2R);
    scl.gz = sqrt(1.0 - scl.gx * scl.gx - scl.gy * scl.gy);
}

// ---- running the firmware ----------------------------------------------------------------
static void step(void) {
    if (tmr_cb) {
        T_us += (uint32_t)(tmr_delay < 0 ? -tmr_delay : tmr_delay);
        tmr_cb(tmr);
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

static void fresh_probes(uint32_t k) {   // every probe in use: k new readings
    uint32_t start[16];
    for (int p = 0; p < 16; p++) start[p] = raw_count[p];
    uint32_t t0 = T_us;
    for (;;) {
        bool done = true;
        for (int p = 0; p < 16; p++)
            if (used(p) && raw_count[p] - start[p] < k) done = false;
        if (done || T_us - t0 > 30000000u) return;
        step();
    }
}

static void fresh_tanks(uint32_t k) {    // both fresh tanks: k new sensor readings
    uint32_t a = fr[0].readings, b = fr[1].readings, r0 = mcp.results;
    RUN_UNTIL(fr[0].readings - a >= k && fr[1].readings - b >= k, 2000 * k + 2000);
    if (mcp.results == r0) printf("  (no MCP3424 results)\n");
}

static void tilt_windows(int k) {        // k new tilt windows
    for (int i = 0; i < k; i++) {
        uint8_t w = tl.wn;
        RUN_UNTIL(tl.wn != w && tl.wn == 0, 2000);
        if (tl.wn != 0) return;
        RUN_UNTIL(tl.wn != 0, 100);
    }
}

static int checks;
static void ok(bool c, const char *what) {
    checks++;
    printf("  %s  %s\n", c ? "pass" : "FAIL", what);
    if (!c) fails++;            // sim_bus.c's counter
}
#define OKF(c, ...)                                         \
    do {                                                    \
        char m_[200];                                       \
        snprintf(m_, sizeof m_, __VA_ARGS__);               \
        ok((c), m_);                                        \
    } while (0)

// ---- Modbus helpers ---------------------------------------------------------------------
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
static int16_t irs(uint16_t a) { return (int16_t)ir(a); }
static uint16_t hr(uint16_t a) {
    uint16_t v = 0xDEAD;
    mb_read(3, a, 1, &v);
    return v;
}

static int mb_write1(uint16_t a, uint16_t v) {
    char label[48];
    snprintf(label, sizeof label, "FC6 HR%u = %u", a, v);
    uint8_t r[] = {1, 6, (uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(v >> 8), (uint8_t)v};
    bus(label, r, 6);
    if (tx_n == 8 && memcmp(txcap, r, 6) == 0) return 0;
    if (tx_n == 5 && txcap[1] == 0x86) return txcap[2];
    return -1;
}

static int mb_write_n(uint16_t a, uint16_t n, const uint16_t *v) {
    uint8_t r[7 + 2 * 32];
    r[0] = 1; r[1] = 16; r[2] = (uint8_t)(a >> 8); r[3] = (uint8_t)a;
    r[4] = 0; r[5] = (uint8_t)n; r[6] = (uint8_t)(2 * n);
    for (int i = 0; i < n; i++) {
        r[7 + 2 * i] = (uint8_t)(v[i] >> 8);
        r[8 + 2 * i] = (uint8_t)v[i];
    }
    char label[48];
    snprintf(label, sizeof label, "FC16 HR%u x%u", a, n);
    bus(label, r, 7 + 2 * n);
    if (tx_n == 8 && memcmp(txcap, r, 6) == 0) return 0;
    if (tx_n == 5 && txcap[1] == 0x90) return txcap[2];
    return -1;
}

static const char *usbq(const char *cmd) {
    char b[64];
    strcpy(b, cmd);
    printf("USB %-14s <- ", cmd);
    cap_n = 0;
    cap[0] = 0;
    handle_line(b);
    return cap;
}
static bool starts(const char *s, const char *w) { return strncmp(s, w, strlen(w)) == 0; }

static void set_swings16(const int *v) { memcpy(swing, v, sizeof swing); }

// ---- the model tank for the tilt test -------------------------------------------------------
// A box 1219 x 914 mm (4 x 3 ft), floor through the centre. With pitch p
// (length axis up) and roll r, a floor point (x, y) sits x sin p + y sin r
// above the centre; water of volume V has its surface at Hw above the centre,
// V = A Hw nz (nz = sqrt(1 - sin^2 p - sin^2 r)). The sensor at (xs, ys)
// sees Hw - (xs sin p + ys sin r) of head. The mean depth square to the floor
// is V / A, which is what the firmware must report.
#define TANK_L 1219.0
#define TANK_W 914.0
static double model_head(double mean_depth, double p, double r, double xs, double ys) {
    double sp = sin(p * D2R), sr = sin(r * D2R);
    double hw = mean_depth / sqrt(1.0 - sp * sp - sr * sr);
    return hw - (xs * sp + ys * sr);
}

int main(void) {
    uint16_t v[64];
    memset(stub_flash, 0xFF, sizeof stub_flash);
    scl_power_on();

    // =====================================================================
    printf("\n-- power-up\n");
    int sw0[16] = {3000, 3000, 0, 0, 3000, 0, 0, 0, 3000, 3000, 3000, 0, 0, 0, 0, 0};
    set_swings16(sw0);
    set_conn(1, s5v);
    set_head(0, 60.0);
    set_head(1, 20.0);
    set_conn(2, 1.0);
    board_init();
    ok(drive_low_at_add, "GP27 (drive) low before the drive timer starts");
    ok(tmr_cb != NULL && tmr_delay == -500, "drive timer every 500 us = 1 kHz drive");
    ok(adc_on && adc_pin_on[26] && adc_pin_on[28], "ADC on GP26 (ADC0, U2) and GP28 (ADC2, U3)");
    ok(pins[5] == 1, "SCL3300 CS (GP5) high (deselected) at start-up");
    ok(gpio_func[2] == GPIO_FUNC_SPI && gpio_func[3] == GPIO_FUNC_SPI && gpio_func[4] == GPIO_FUNC_SPI &&
           gpio_func[5] != GPIO_FUNC_SPI,
       "SPI0 on GP2 SCK, GP3 MOSI, GP4 MISO; CS on GP5 as a GPIO");
    ok(gpio_func[20] == GPIO_FUNC_I2C && gpio_func[21] == GPIO_FUNC_I2C && i2c_baud == 100000,
       "I2C0 on GP20 SDA / GP21 SCL, 100 kHz");
    ok(spi_bits == 8 && spi_cpol == 0 && spi_cpha == 0 && spi_order == SPI_MSB_FIRST &&
           spi_baud >= 2000000 && spi_baud <= 4000000,
       "SPI mode 0, MSB first, 2-4 MHz (SCL3300 datasheet)");
    ok(hold[H_THR] == 300 && hold[H_HYST] == 70 && hold[H_SLOSH] == 20 && hold[H_FREQ] == 1000 &&
           hold[H_MODE] == 4 && hold[H_AVG] == 4 && hold[H_STILL] == 10 && hold[H_TILT_MAX] == 30,
       "blank flash: defaults");
    {
        bool g = true;
        for (int p = 0; p < 16; p++) g &= hold[H_TANK + p] == (p < 4 ? 1 : p < 8 ? 2 : 3);
        ok(g, "default grouping: probes 1-4 tank 1, 5-8 tank 2, 9-16 tank 3");
    }
    fresh_probes(1);
    OKF(T_us < 400000, "all 16 probes read within one sweep (%.0f ms)", T_us / 1000.0);
    OKF(wet_bits() == 0x0713 && tank_level(0) == 2 && tank_level(1) == 1 && tank_level(2) == 3,
        "first readings at once: wet %04X, levels %u %u %u", wet_bits(), tank_level(0), tank_level(1),
        tank_level(2));

    // =====================================================================
    printf("\n-- channel mapping, both banks (one probe wet at a time)\n");
    ok(set_hold(H_SLOSH, 0), "slosh delay 0 for now");
    for (int k = 0; k < 16; k++) {
        memset(swing, 0, sizeof swing);
        swing[k] = 2000 + 100 * k;
        fresh_probes(2);
        bool others = true;
        for (int p = 0; p < 16; p++)
            if (p != k && raw_swing[p] != 0) others = false;
        OKF(raw_swing[k] == 2000 + 100 * k && others && wet_bits() == (1u << k),
            "probe %d (%s Y%d) reads %u, all others 0", k + 1, k < 8 ? "U2" : "U3",
            k < 8 ? U2_Y[k] : U3_Y[k - 8], raw_swing[k]);
    }
    {
        int sw[16];
        for (int p = 0; p < 16; p++) sw[p] = 3000 - 37 * p;
        set_swings16(sw);
        noise = 25;
        dc_offset = 150;
        fresh_probes(2);
        int worst = 0;
        for (int p = 0; p < 16; p++) worst = abs(raw_swing[p] - sw[p]) > worst ? abs(raw_swing[p] - sw[p]) : worst;
        OKF(worst <= 15, "all 16 at once with noise and DC offset: worst error %d (allowed 15)", worst);
        noise = dc_offset = 0;
    }

    // =====================================================================
    printf("\n-- tank grouping and per-tank levels / faults\n");
    {
        int sw[16] = {3000, 3000, 3000, 0, 3000, 3000, 0, 0, 3000, 0, 0, 0, 0, 0, 0, 0};
        set_swings16(sw);
        fresh_probes(2);
        OKF(tank_level(0) == 3 && tank_level(1) == 2 && tank_level(2) == 1 && fault_bits() == 0,
            "levels 3 / 2 / 1 (got %u %u %u)", tank_level(0), tank_level(1), tank_level(2));
        ok(ir(3) == 3 && ir(4) == 2 && ir(5) == 1 && ir(6) == 4 && ir(7) == 4 && ir(8) == 8,
           "input 3-5 levels, 6-8 probes per tank (4, 4, 8)");
        // a probe-order fault in tank 2 only: probe 7 wet, probe 6 dry
        set_hold(H_SLOSH, 10);
        sw[5] = 0;
        sw[6] = 3000;
        set_swings16(sw);
        run_ms(1500);
        ok(fault_bits() == 0, "no fault 1.5 s in (probe 7 turns wet after 1 s, the fault needs 1 s more)");
        run_ms(1000);
        OKF(fault_bits() == (1u << 6) && tank_level(1) == 1 && tank_level(0) == 3 && tank_level(2) == 1,
            "probe 7 faults; only tank 2 affected (faults %04X, levels %u %u %u)", fault_bits(), tank_level(0),
            tank_level(1), tank_level(2));
        // regroup: probe 4 (dry) out of tank 1, probes 9-12 into a new tank 1 order
        uint32_t c3 = raw_count[3];
        ok(mb_write1(16 + 3, 0) == 0, "Modbus: probe 4 -> no tank (holding 19 = 0)");
        fresh_probes(3);
        ok(raw_count[3] == 0 && c3 != 0 && raw_swing[3] == 0 && ir(10 + 3) == 0,
           "probe 4 no longer sampled, raw 0");
        ok(ir(6) == 3, "tank 1 has 3 probes");
        // tank 3 split: probes 13-16 -> tank 1 (above probes 1-3)
        uint16_t t4[4] = {1, 1, 1, 1};
        ok(mb_write_n(16 + 12, 4, t4) == 0, "FC16: probes 13-16 -> tank 1");
        sw[12] = 3000;          // probe 13 wet: tank 1 = probes 1,2,3,13,14,15,16 -> level 4
        set_swings16(sw);
        fresh_probes(2);
        run_ms(1100);
        OKF(tank_level(0) == 4 && ir(6) == 7 && ir(8) == 4 && fault_bits() == (1u << 6),
            "tank 1 = probes 1-3 + 13-16, level 4 (got %u, %u probes)", tank_level(0), ir(6));
        sw[13] = 0;
        sw[14] = 3000;          // probe 15 wet above dry 14 -> fault in tank 1
        set_swings16(sw);
        run_ms(2600);
        OKF(fault_bits() == ((1u << 6) | (1u << 14)) && tank_level(0) == 4,
            "probe 15 wet above a dry probe 14: fault (faults %04X)", fault_bits());
        ok(mb_write1(16 + 0, 4) == 3 && mb_write1(16, 0xFFFF) == 3, "tank 4 or 65535: exception 03");
        // a whole bank unused: every channel of the sweep still visits only used probes
        for (int p = 0; p < 16; p++) set_hold((uint16_t)(H_TANK + p), p == 2 || p == 9 ? 2 : 0);
        memset(y_dwell, 0, sizeof y_dwell);
        fresh_probes(2);
        int other = 0;
        for (int y = 0; y < 8; y++)
            if (y != U2_Y[2] && y != U3_Y[1]) other += y_dwell[y];
        OKF(other == 0 && y_dwell[U2_Y[2]] > 0 && y_dwell[U3_Y[1]] > 0,
            "only probes 3 and 10 in use: the switches visit Y%d and Y%d only", U2_Y[2], U3_Y[1]);
        ok(tank_level(0) == 0 && ir(7) == 2 && wet_bits() == (1u << 2), "tank 1 empty, tank 2 has 2 probes, only probe 3 wet");
        ok(tank_level(1) == 1, "tank 2 level 1 (probe 3 wet, probe 10 dry)");
        for (int p = 0; p < 16; p++) set_hold((uint16_t)(H_TANK + p), hold_default[H_TANK + p]);
        set_hold(H_SLOSH, 0);
    }

    // =====================================================================
    printf("\n-- SCL3300 start-up (datasheet Rev. 4, Table 11)\n");
    {
        // the start-up ran during the tests above: look at the log
        uint32_t t_init = 0;   // board_init ran at T = 0
        ok(scl.nlog >= 7 && scl.log[0] == 0xB4002098u, "first frame: SW reset (B4002098h)");
        OKF(scl.log_t[0] - t_init >= 3000, "SW reset 3 ms or more after power-up (%.1f ms)",
            (scl.log_t[0] - t_init) / 1000.0);
        ok(scl.log[1] == 0xB4000338u && scl.log_t[1] - scl.log_t[0] >= 3000,
           "then, 3 ms or more later: mode 4 (B4000338h)");
        ok(scl.log[2] == 0xB0001F6Fu, "then ANG_CTRL = 1Fh (B0001F6Fh)");
        OKF(scl.log[3] == 0x180000E5u && scl.log[4] == 0x180000E5u && scl.log_t[3] - scl.log_t[2] >= 100000,
            "then, 100 ms or more later (%.1f ms): STATUS, STATUS", (scl.log_t[3] - scl.log_t[2]) / 1000.0);
        ok(scl.log[5] == 0x40000091u && scl.log[6] == 0x180000E5u, "then WHOAMI (40000091h) and its answer");
        ok(scl.crc_err == 0 && scl.cs_errors == 0, "no frame with a bad CRC, CS low for every frame");
        ok(tl.ok && tl.starts == 1 && tl.mode == 4, "SCL3300 started once, in mode 4");
        uint32_t want[] = {0x040000F7u, 0x080000FDu, 0x0C0000FBu, 0x100000E9u, 0xB0001F6Fu, 0x240000C7u,
                           0x280000CDu, 0x2C0000CBu, 0x140000EFu, 0x180000E5u, 0x200000C1u, 0x340000DFu,
                           0xB400001Fu, 0xB4000102u, 0xB4000225u, 0xB4000338u, 0xB400046Bu, 0xB4002098u,
                           0x40000091u, 0xFC000073u};
        bool g = true;
        for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) g &= scl_crc(want[i]) == (uint8_t)want[i];
        ok(g, "firmware CRC matches all 20 frames of Table 15");
        // round timing
        int n0 = scl.frames;
        run_ms(1000);
        OKF(scl.frames - n0 >= 9 * 48 && scl.frames - n0 <= 9 * 51, "about 50 rounds of 9 frames a second (%d frames)",
            scl.frames - n0);
    }

    // =====================================================================
    printf("\n-- tilt readings, axes and zero\n");
    set_tilt(0, 0);
    tilt_windows(2);
    OKF(tilt_valid() && fabs(pitch()) < 0.01 && fabs(roll()) < 0.01 && ir(45) == 0 && ir(46) == 0,
        "flat: pitch %.3f, roll %.3f", pitch(), roll());
    OKF(fabs(tl.temp - 25.0) < 0.1 && irs(50) == 250, "temperature 25.0 C (input 50 = %d)", irs(50));
    set_tilt(2.5, -1.25);
    tilt_windows(2);
    OKF(fabs(pitch() - 2.5) < 0.01 && fabs(roll() + 1.25) < 0.01 && irs(45) == 250 && irs(46) == -125,
        "X 2.5 deg, Y -1.25 deg: pitch %d, roll %d (0.01 deg)", irs(45), irs(46));
    OKF(abs(irs(47) - 250) <= 1 && abs(irs(48) + 125) <= 1 && irs(49) > 8700, "angles X %d Y %d Z %d",
        irs(47), irs(48), irs(49));
    ok(mb_write1(35, 4) == 0 && mb_write1(36, 0) == 0, "length axis -Y, width axis +X");
    OKF(irs(45) == 125 && irs(46) == 250, "pitch = -(Y) = 1.25, roll = X = 2.5 (got %d, %d)", irs(45), irs(46));
    ok(mb_write1(35, 6) == 3, "axis 6: exception 03");
    mb_write1(35, 0);
    mb_write1(36, 1);
    // the board is mounted 1.5 deg / -0.8 deg off the RV's level: learn the zero
    set_tilt(1.5, -0.8);
    tilt_windows(2);
    ok(moving() && strcmp(usbq("ZERO T"), "OK\n") != 0, "ZERO T refused while moving (the tilt just changed)");
    run_ms(10500);
    ok(strcmp(usbq("ZERO T"), "OK\n") == 0, "ZERO T with the RV parked level");
    OKF((int16_t)hold[H_ZERO_X] == 150 && (int16_t)hold[H_ZERO_X + 1] == -80 && irs(45) == 0 && irs(46) == 0,
        "zero X 1.50, Y -0.80; pitch, roll now 0 (%d, %d)", irs(45), irs(46));
    set_tilt(1.5 + 1.0, -0.8 - 0.5);
    tilt_windows(2);
    OKF(abs(irs(45) - 100) <= 1 && abs(irs(46) + 50) <= 1, "RV pitched 1.0, rolled -0.5: %d, %d", irs(45), irs(46));
    set_tilt(1.5 + 3.5, -0.8);
    tilt_windows(2);
    ok((ir(9) & ST_TILT) != 0, "3.5 deg past the 3.0 deg limit: status bit 4");
    set_tilt(1.5, -0.8);
    tilt_windows(2);
    ok((ir(9) & ST_TILT) == 0 && (ir(9) & ST_SCL), "back within: bit 4 off, SCL3300 OK (bit 1)");

    // =====================================================================
    printf("\n-- motion\n");
    run_ms(11000);              // let any start-up motion age out
    ok(!moving() && tl.pp_mg < 5, "still: not moving, motion < 5 mg");
    scl.vib = 0.05;
    tilt_windows(1);
    OKF(moving() && ir(9) & ST_MOVING && ir(52) > 20, "50 mg vibration: moving (motion %u mg)", ir(52));
    {
        uint16_t d[18];
        mb_read(2, 0, 18, d);
        ok(d[17] == 1, "discrete input 17 = moving");
    }
    scl.vib = 0;
    run_ms(9000);
    ok(moving(), "still moving 9 s after it stopped (still time 10 s)");
    run_ms(1600);
    ok(!moving(), "not moving after 10 s");

    // =====================================================================
    printf("\n-- MCP3424\n");
    {
        mcp_nlog = 0;
        fresh_tanks(2);
        int k = 0;
        while (k < 4 && mcp_log[k] != 0x8C) k++;
        OKF(mcp_nlog >= k + 4 && k < 4 && mcp_log[k + 1] == 0xCC && mcp_log[k + 2] == 0xEC && mcp_log[k + 3] == 0xAC,
            "one-shot, 18 bit, gain 1: CH1 (S5V) -> CH3 -> CH4 -> CH2 (%02X %02X %02X %02X)", mcp_log[k],
            mcp_log[k + 1], mcp_log[k + 2], mcp_log[k + 3]);
        ok(mcp.ok && (ir(9) & ST_MCP) && !(ir(9) & ST_S5V), "status bit 0 (MCP3424 OK), S5V in range");
        OKF(ir(44) == 5000 && ir(42) == 1000, "S5V %u mV, AUX %u mV", ir(44), ir(42));
        OKF(ir(43) == 2000, "AUX ratio 1.000 V / 5.000 V = 0.2000 (input 43 = %u)", ir(43));
        set_conn(2, -0.03);
        fresh_tanks(2);
        OKF(mcp.code[CH_AUX] == -640 && ir(42) == 0, "negative input: code %ld, AUX reads 0 mV",
            (long)mcp.code[CH_AUX]);
        set_conn(2, 6.3);
        fresh_tanks(2);
        OKF(mcp.code[CH_AUX] == 131071, "over range: clipped at %ld", (long)mcp.code[CH_AUX]);
        set_conn(2, 4.5);
        fresh_tanks(2);
        OKF(mcp.code[CH_AUX] == 96000 && ir(42) == 4500, "4.500 V on AUX = 1.500 V at CH2 = code 96000 (%ld)",
            (long)mcp.code[CH_AUX]);
        const char *a = usbq("A?");
        ok(starts(a, "A S5V 5.0000 SIG1") && strstr(a, "AUX 4.5000") && strstr(a, "MCP3424 ok"), "A? prints volts");
        // a power glitch puts the chip back to its default config
        mcp_reg = 0x10;
        mcp_conv = false;
        uint32_t r0 = mcp.results;
        run_ms(2500);
        ok(mcp.results - r0 >= 2 && mcp.ok, "config lost (power glitch): set again, results continue");
        // chip missing
        mcp_present = false;
        run_ms(2200);
        ok(!mcp.ok && !(ir(9) & ST_MCP) && ir(32) == 0 && ir(26) == 0 && ir(44) == 0,
           "MCP3424 gone: status bit 0 off, fresh tanks 'no reading', S5V 0");
        mcp_present = true;
        mcp_data = 0;
        fresh_tanks(2);
        ok(mcp.ok && (ir(32) & FS_OK), "back: readings return");
        // S5V tripped (F1): no ratio
        s5v = 0.3;
        set_conn(1, s5v);
        fresh_tanks(2);
        ok((ir(9) & ST_S5V) && !(ir(32) & FS_OK) && ir(26) == 0, "S5V at 0.3 V: status bit 5, no reading");
        s5v = 5.0;
        set_conn(1, s5v);
    }

    // =====================================================================
    printf("\n-- fresh tanks: ratio, depth, volume\n");
    {
        set_head(0, 60.0);
        set_head(1, 0.0);
        fresh_tanks(6);
        OKF(abs(irs(29) - 600) <= 1 && abs(irs(28) - 600) <= 1, "tank 1: 60.0 mm head -> %d, depth %d (0.1 mm)",
            irs(29), irs(28));
        double want_vol = 60.0 / 127.0 * 340.0;
        OKF(abs(ir(26) - (int)lround(want_vol)) <= 1 && abs(ir(27) - (int)lround(60.0 / 127.0 * 1000.0)) <= 1,
            "volume %u (want %.0f), percent %u (0.1 units, default table 127 mm = 34.0 gal)", ir(26), want_vol, ir(27));
        double ratio = 0.1 + 0.8 * 60.0 * 9.80665 / 5000.0;
        OKF(abs(ir(30) - (int)lround(ratio * 10000)) <= 1 && abs(ir(31) - (int)lround(ratio * 5000)) <= 1,
            "ratio %u (want %.0f), signal %u mV", ir(30), ratio * 10000, ir(31));
        ok(ir(32) == FS_OK && ir(40) == FS_OK, "both tanks status = reading OK (tilt-corrected, level)");
        OKF(ir(34) == 0 && ir(35) == 0 && abs(irs(36)) <= 1, "tank 2 empty: volume %u, percent %u, depth %d",
            ir(34), ir(35), irs(36));
        // ratiometric: the supply moves, the reading doesn't
        s5v = 4.8;
        set_conn(1, s5v);
        set_head(0, 60.0);
        fresh_tanks(6);
        OKF(abs(irs(29) - 600) <= 1 && ir(44) == 4800, "S5V 4.8 V: head still %d (ratiometric)", irs(29));
        s5v = 5.0;
        set_conn(1, s5v);
        set_head(0, 60.0);
        // averaging: a step shows in steps of 1/4
        fresh_tanks(6);
        set_head(0, 100.0);
        fresh_tanks(1);
        OKF(abs(irs(29) - 700) <= 2, "averaging 4: one reading after a 60 -> 100 mm step reads %d (70.0 mm)",
            irs(29));
        fresh_tanks(3);
        OKF(abs(irs(29) - 1000) <= 1, "after 4 readings: %d", irs(29));
        // the fill table: 5 points of a tank that narrows at the bottom
        uint16_t tbl[21] = {5, 0, 200, 500, 1000, 1500, 0, 0, 0, 0, 0, 0, 20, 80, 190, 300, 0, 0, 0, 0, 0};
        ok(mb_write_n(47 + 5, 21, tbl) == 0, "FC16: tank 1 table 5 points (0/0, 20/2.0, 50/8.0, 100/19.0, 150/30.0)");
        fresh_tanks(1);
        OKF(abs(ir(26) - 190) <= 1 && ir(27) == 633, "100 mm -> 19.0 (%u), 63.3 %% (%u)", ir(26), ir(27));
        set_head(0, 75.0);
        fresh_tanks(5);
        OKF(abs(ir(26) - 135) <= 1, "75 mm -> 13.5 interpolated (%u)", ir(26));
        set_head(0, 160.0);
        fresh_tanks(5);
        ok(ir(26) == 300 && ir(27) == 1000 && (ir(32) & FS_OVER), "160 mm, over the top point: 30.0, 100 %, bit 4");
        ok(mb_write1(47 + 6 + 2, 100) == 0, "point 3 depth 10.0 mm (below point 2): table not increasing");
        fresh_tanks(1);
        ok((ir(32) & FS_TABLE) && ir(26) == 0, "status bit 6, volume 0");
        mb_write1(47 + 6 + 2, 500);
        ok(mb_write1(47 + 5, 11) == 3 && mb_write1(47 + 5, 1) == 3, "points 11 or 1: exception 03");
        // CAL from USB: back to 2 points, then fill a known amount at a time
        mb_write1(47 + 5, 2);
        set_head(0, 0.0);
        fresh_tanks(5);
        ok(strcmp(usbq("CAL 1 1 0"), "OK\n") == 0, "CAL 1 1 0 (empty)");
        set_head(0, 50.0);
        fresh_tanks(5);
        ok(strcmp(usbq("CAL 1 2 100"), "OK\n") == 0, "CAL 1 2 100 at 50 mm");
        set_head(0, 120.0);
        fresh_tanks(5);
        ok(strcmp(usbq("CAL 1 3 300"), "OK\n") == 0, "CAL 1 3 300 at 120 mm");
        OKF(hold[47 + 5] == 3 && abs(hold[47 + 6] - 0) <= 1 && abs(hold[47 + 7] - 500) <= 1 &&
                abs(hold[47 + 8] - 1200) <= 1 && hold[47 + 16] == 0 && hold[47 + 17] == 100 && hold[47 + 18] == 300,
            "table: 3 points, depths %u %u %u", hold[47 + 6], hold[47 + 7], hold[47 + 8]);
        set_head(0, 85.0);
        fresh_tanks(5);
        OKF(abs(ir(26) - 200) <= 1, "85 mm -> 20.0 between the points (%u)", ir(26));
        ok(strcmp(usbq("CAL 1 11 5"), "OK\n") != 0 && strcmp(usbq("CAL 3 1 5"), "OK\n") != 0, "CAL out of range: ERR");
        // zero
        set_head(0, 0.0);
        set_conn(3, 0.45);                      // a sensor that reads 0.45 V empty
        fresh_tanks(5);
        OKF(irs(29) < -50, "sensor with a 0.45 V zero reads %d (below 0)", irs(29));
        ok(strcmp(usbq("ZERO 1"), "OK\n") == 0 && hold[47 + 2] == 900, "ZERO 1: zero = 0.0900");
        fresh_tanks(2);
        OKF(abs(irs(29)) <= 1 && ir(26) == 0, "now reads %d", irs(29));
        mb_write1(47 + 2, 1000);
        ok(mb_write1(46, CMD_ZERO_2) == 0 && hold[73 + 2] == 1000, "command 3: zero tank 2 (it is empty)");
        // a missing sensor
        set_conn(3, 0.0);
        fresh_tanks(2);
        ok(ir(32) == 0 && ir(26) == 0 && ir(31) == 0, "sensor 1 unplugged (0 V): status 0, volume 0");
        ok(mb_write1(46, CMD_ZERO_1) == 3, "zeroing a missing sensor: exception 03");
        // not in use
        ok(mb_write1(47, 0) == 0, "tank 1 not in use");
        fresh_tanks(1);
        ok(ir(32) == FS_UNUSED && ir(26) == 0, "status bit 7 only");
        mb_write1(47, 1);
        // restore tank 1's table
        uint16_t t2[21] = {2, 0, 1270, 0, 0, 0, 0, 0, 0, 0, 0, 0, 340, 0, 0, 0, 0, 0, 0, 0, 0};
        mb_write_n(47 + 5, 21, t2);
    }

    // =====================================================================
    printf("\n-- tilt correction against a model tank\n");
    {
        // sensor 500 mm toward the front, 300 mm toward the right of the centre
        uint16_t pos[2] = {500, (uint16_t)(int16_t)300};
        ok(mb_write_n(47 + 3, 2, pos) == 0, "tank 1 sensor at +500 mm along, +300 mm across");
        uint16_t pos2[2] = {(uint16_t)(int16_t)-550, (uint16_t)(int16_t)-200};
        mb_write_n(73 + 3, 2, pos2);
        ok(mb_write1(42, 1) == 0, "still time 1 s for this part (a tilt change counts as motion)");
        set_tilt(1.5, -0.8);     // level (the zero learned above)
        const double cases[][3] = {{60, 0, 0}, {60, 1.0, 0}, {60, -1.5, 0}, {60, 0, 2.0},
                                   {80, 2.0, -1.5}, {40, -2.5, 1.0}, {100, 0.7, 0.7}};
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            double depth = cases[i][0], p = cases[i][1], r = cases[i][2];
            set_tilt(1.5 + p, -0.8 + r);
            set_head(0, model_head(depth, p, r, 500, 300));
            set_head(1, model_head(depth, p, r, -550, -200));
            run_ms(1600);
            fresh_tanks(5);
            double vol = depth / 127.0 * 340.0;
            OKF(abs(irs(28) - (int)lround(depth * 10)) <= 2 && abs(irs(36) - (int)lround(depth * 10)) <= 2 &&
                    abs(ir(26) - (int)lround(vol)) <= 1 && abs(ir(34) - (int)lround(vol)) <= 1,
                "mean depth %.0f mm, pitch %+.1f, roll %+.1f: heads %.1f / %.1f mm -> depth %d / %d, vol %u / %u",
                depth, p, r, irs(29) / 10.0, irs(37) / 10.0, irs(28), irs(36), ir(26), ir(34));
        }
        // the same without the correction would be off by gallons
        set_tilt(1.5 + 1.0, -0.8);
        set_head(0, model_head(60, 1.0, 0, 500, 300));
        run_ms(1600);
        fresh_tanks(5);
        OKF(abs(irs(29) - 600) > 80, "(at 1 deg the head alone is %.1f mm off)", (irs(29) - 600) / 10.0);
        // the sensor end dry: tilted so the sensor end is above the water
        set_tilt(1.5 + 2.5, -0.8);
        set_head(0, 0.0);
        run_ms(1600);
        fresh_tanks(5);
        ok((ir(32) & FS_DRY_END) && !(ir(40) & FS_DRY_END), "tank 1's sensor end up and dry: bit 3 (tank 2's isn't)");
        set_tilt(1.5 + 3.5, -0.8);
        set_head(0, model_head(60, 3.5, 0, 500, 300));
        run_ms(1600);
        fresh_tanks(2);
        ok((ir(32) & FS_TILT) && (ir(40) & FS_TILT), "3.5 deg: bit 2 on both");
        // no tilt sensor: the head is reported, flagged
        scl.present = false;
        run_ms(1000);
        set_head(0, 60.0);
        fresh_tanks(5);
        OKF(!tl.ok && (ir(32) & FS_NO_TILT) && abs(irs(28) - 600) <= 1 && ir(45) == 0 && !(ir(9) & ST_SCL),
            "SCL3300 gone: not corrected (bit 5), depth = head %d, pitch 0, status bit 1 off", irs(28));
        uint32_t s0 = tl.starts;
        run_ms(2500);
        OKF(tl.starts >= s0 + 2 && tl.starts <= s0 + 3, "start tried again about once a second (%lu more)",
            (unsigned long)(tl.starts - s0));
        scl.present = true;
        scl_power_on();
        set_tilt(1.5, -0.8);
        RUN_UNTIL(tilt_valid(), 2000);
        ok(tilt_valid(), "back: started again");
        set_head(0, 60.0);
        set_head(1, 60.0);
        run_ms(1600);
        fresh_tanks(5);
        OKF(ir(32) == FS_OK && abs(irs(28) - 600) <= 2, "corrected again (status %04X, depth %d)", ir(32), irs(28));
        mb_write1(42, 10);
    }

    // =====================================================================
    printf("\n-- holds: moving and pump\n");
    {
        run_ms(11000);
        uint16_t vol0 = ir(26);
        scl.vib = 0.05;
        tilt_windows(1);
        set_head(0, 100.0);
        fresh_tanks(5);
        OKF(ir(26) == vol0 && (ir(32) & FS_HELD) && abs(irs(29) - 1000) <= 1,
            "moving: volume held at %u, bit 1; head follows (%d)", ir(26), irs(29));
        scl.vib = 0;
        run_ms(10500);
        fresh_tanks(1);
        OKF(ir(26) != vol0 && !(ir(32) & FS_HELD) && abs(irs(28) - 1000) <= 2,
            "still 10 s: updates (depth %d)", irs(28));
        // pump
        pins[22] = 1;
        run_ms(100);
        uint16_t d[18];
        mb_read(2, 0, 18, d);
        ok(pump_on && d[16] == 1 && (ir(9) & ST_PUMP), "pump on GP22: discrete 16, status bit 3");
        set_head(0, 50.0);
        fresh_tanks(5);
        ok(!(ir(32) & FS_HELD) && abs(irs(28) - 500) <= 2, "pump hold off (default): not held");
        ok(mb_write1(44, 1) == 0, "pump hold on");
        set_head(0, 90.0);
        fresh_tanks(5);
        ok((ir(32) & FS_HELD) && abs(irs(28) - 500) <= 2, "pumping: held");
        pins[22] = 0;
        run_ms(20);
        ok(pump_on, "debounce: a 20 ms drop doesn't count");
        run_ms(100);
        fresh_tanks(1);
        ok(!pump_on && !(ir(32) & FS_HELD) && abs(irs(28) - 900) <= 2, "pump off: updates");
        mb_write1(44, 0);
    }

    // =====================================================================
    printf("\n-- SCL3300 faults\n");
    {
        // one corrupted response: that round is dropped, nothing restarts
        uint32_t s0 = tl.starts, e0 = tl.frame_errors;
        scl.corrupt = 1;
        run_ms(200);
        ok(tl.frame_errors == e0 + 1 && tl.starts == s0 && tl.ok, "one bad CRC: one round dropped, no restart");
        scl.corrupt = 1000;
        run_ms(700);
        ok(tl.starts == s0 + 1, "bad CRC for 0.5 s: started again");
        scl.corrupt = 0;
        RUN_UNTIL(tl.ok, 2500);
        ok(tl.ok, "CRC right again: started (after the 1 s retry wait)");
        // the sensor resets itself (power glitch): RS 00 then PWR flag
        s0 = tl.starts;
        scl_power_on();
        run_ms(300);
        OKF(tl.starts == s0 + 1 && tl.ok && tl.mode == 4, "sensor reset itself: noticed, started again in mode 4 "
            "(%lu starts, ok %d, mode %d)", (unsigned long)(tl.starts - s0), tl.ok, tl.mode);
        // wrong WHOAMI
        s0 = tl.starts;
        scl.whoami_bad = true;
        run_ms(300);
        ok(tl.ok && tl.bad > 5, "WHOAMI C3h instead of C1h while running: rounds dropped");
        run_ms(400);
        ok(!tl.ok && tl.starts == s0 + 1, "after 0.5 s: started again, start-up refuses C3h: not OK");
        run_ms(2500);
        ok(!tl.ok && tl.starts >= s0 + 2, "keeps trying about once a second");
        scl.whoami_bad = false;
        run_ms(1500);
        ok(tl.ok, "right WHOAMI: OK again");
        ok(scl.crc_err == 0 && scl.cs_errors == 0, "no bad CRC sent, CS always low during frames");
        // mode 1 for a board on edge
        s0 = tl.starts;
        scl.nlog = 0;
        ok(mb_write1(43, 1) == 0, "mode 1 (holding 43)");
        RUN_UNTIL(tl.ok, 500);
        int k = 0;
        while (k < scl.nlog && scl.log[k] != 0xB400001Fu) k++;
        OKF(tl.starts == s0 + 1 && tl.mode == 1 && k < scl.nlog && scl.log_t[k + 2] - scl.log_t[k] >= 25000 &&
                scl.log_t[k + 2] - scl.log_t[k] < 100000,
            "restarted with B400001Fh, 25 ms settle (%.1f ms)", (scl.log_t[k + 2] - scl.log_t[k]) / 1000.0);
        ok(mb_write1(43, 5) == 3, "mode 5: exception 03");
        // on edge in mode 4: saturates -> treated as moving, no restarts
        mb_write1(43, 4);
        RUN_UNTIL(tl.ok, 500);
        run_ms(11000);
        s0 = tl.starts;
        set_tilt(30, 0);
        run_ms(1500);
        ok(tl.starts == s0 && tl.ok && moving() && (ir(9) & ST_SAT), "mode 4 tilted 30 deg: SAT -> moving, bit 6, no restart");
        set_tilt(1.5, -0.8);
        run_ms(11000);
        ok(!moving(), "level again: still after 10 s");
    }

    // =====================================================================
    printf("\n-- register map\n");
    {
        ok(mb_read(4, 0, 53, v) == 53 && mb_read(4, 0, 54, v) == -2, "input 0-52, 53 -> exception 02");
        ok(mb_read(3, 0, 99, NULL) == 99 && mb_read(3, 99, 1, v) == -2, "holding 0-98, 99 -> exception 02");
        ok(mb_read(2, 0, 18, v) == 18 && mb_read(2, 18, 1, v) == -2, "discrete 0-17");
        ok(mb_read(1, 0, 1, v) == -2, "no coils");
        ok(mb_read(4, 100, 4, v) == 4 && v[0] == 0x0100 && v[3] == 10, "input 100 version 1.0, 103 board type 10");
        ok(hr(46) == 0 && mb_write1(46, 7) == 3 && mb_write1(46, 0) == 0, "command reads 0; 7 -> exception, 0 nothing");
        ok(mb_write1(32, 0) == 3 && mb_write1(34, 99) == 3 && mb_write1(45, 17) == 3 && mb_write1(40, 0) == 3 &&
               mb_write1(37, (uint16_t)-9001) == 3 && mb_write1(47 + 3, 5001) == 3 && mb_write1(47 + 2, 5001) == 3,
           "out-of-range settings: exception 03");
        ok(mb_write1(0, 4096) == 3 && mb_write1(15, 2500) == 0 && hr(15) == 2500, "threshold 16 = 2500; 4096 refused");
        mb_write1(34, 500);
        ok(tmr_delay == -1000, "drive 500 Hz: tick 1000 us");
        mb_write1(34, 1000);
        // wet / changing bits and raw swings line up with the discrete inputs
        int sw[16] = {3000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3000};
        set_swings16(sw);
        fresh_probes(2);
        mb_read(2, 0, 16, v);
        ok(v[0] == 1 && v[15] == 1 && v[1] == 0 && ir(0) == 0x8001 && ir(10) == 3000 && ir(25) == 3000,
           "probes 1 and 16 wet: discrete 0 / 15, input 0 = 8001h, input 10 / 25 = 3000");
    }

    // =====================================================================
    printf("\n-- USB\n");
    {
        ok(starts(usbq("R?"), "R 3000 0 0 0 0 0 0 0 0 0 0 0 0 0 0 3000"), "R?");
        ok(starts(usbq("S?"), "S 8001 0000 8000 1 0 0"), "S? (probe 16 wet over a dry 9: an order fault, slosh 0)");
        ok(starts(usbq("G?"), "G 1 1 1 1 2 2 2 2 3 3 3 3 3 3 3 3"), "G?");
        ok(strcmp(usbq("G 9 0"), "OK\n") == 0 && hold[H_TANK + 8] == 0, "G 9 0");
        ok(strcmp(usbq("g 9 3"), "OK\n") == 0 && hold[H_TANK + 8] == 3, "g 9 3 (lower case)");
        ok(starts(usbq("G 17 1"), "ERR") && starts(usbq("G 1 4"), "ERR"), "G 17 1, G 1 4: ERR");
        ok(strcmp(usbq("T 0 400"), "OK\n") == 0 && hold[0] == 400 && hold[15] == 400, "T 0 400 (all)");
        ok(strcmp(usbq("T 3 350"), "OK\n") == 0 && starts(usbq("T?"), "T 400 400 350 400"), "T 3 350, T?");
        ok(strcmp(usbq("SET 42 30"), "OK\n") == 0 && strcmp(usbq("GET 42"), "GET 42 30\n") == 0, "SET / GET");
        ok(strcmp(usbq("SET 37 -150"), "OK\n") == 0 && (int16_t)hold[37] == -150, "SET with a negative value");
        ok(starts(usbq("SET 99 1"), "ERR") && starts(usbq("SET 33"), "ERR"), "SET 99 / SET without a value: ERR");
        const char *w = usbq("W?");
        ok(starts(w, "W 1 vol ") && strstr(w, "\nW 2 vol "), "W?: a line per fresh tank");
        ok(starts(usbq("X?"), "X pitch "), "X?");
        ok(starts(usbq("V?"), "tank5 1.0"), "V?");
        ok(strcmp(usbq("P"), "OK\n") == 0, "P");
        ok(starts(usbq("M?"), "M 1 19200"), "M?");
        ok(starts(usbq("BOGUS"), "ERR BOGUS") && starts(usbq("RX"), "ERR") && starts(usbq("ZERO 3"), "ERR"),
           "unknown -> ERR");
        ok(starts(usbq("HELP"), "R? | S? |"), "HELP");
    }

    // =====================================================================
    printf("\n-- settings in flash\n");
    {
        const uint32_t off = SET_OFFSET;
        const settings_t *fs = (const settings_t *)(stub_flash + off);
        run_ms(2100);
        ok(fs->magic == SET_MAGIC && fs->hold[H_TANK + 8] == 3 && fs->hold[2] == 350 && fs->hold[H_CMD] == 0,
           "saved 2 s after the last change");
        uint8_t mbsec[4096];
        memcpy(mbsec, stub_flash + 65536 - 4096, sizeof mbsec);
        mb_write1(16 + 5, 3);
        run_ms(2100);
        ok(fs->hold[16 + 5] == 3 && memcmp(mbsec, stub_flash + 65536 - 4096, sizeof mbsec) == 0,
           "grouping change saved; Modbus sector untouched");
        ok(tmr_cb != NULL && tmr_delay == -500, "drive restarted after the flash write");
        uint16_t saved[N_HOLD];
        memcpy(saved, hold, sizeof saved);
        memset(hold, 0, sizeof hold);
        load_settings();
        ok(memcmp(hold, saved, sizeof saved) == 0, "after a reset the settings come back from flash");
        stub_flash[off + 12] ^= 1;
        load_settings();
        ok(memcmp(hold, hold_default, sizeof hold) == 0, "a flipped bit: defaults");
        stub_flash[off + 12] ^= 1;
        load_settings();
        ok(hold[16 + 5] == 3, "fixed again: saved settings");
        ok(mb_write1(46, CMD_DEFAULTS) == 0 && memcmp(hold, hold_default, sizeof hold) == 0, "command 99: defaults");
        run_ms(2100);
        ok(fs->hold[16 + 5] == 2, "defaults saved");
    }

    printf("\n%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
