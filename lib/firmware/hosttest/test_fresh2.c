// Host test: fresh2 firmware 1.0 - MCP3424 conversion and the ratiometric
// fresh-tank reading, SCL3300 start-up / frames / tilt, tilt correction
// against a model tank, holds (motion, pump), fill table, the level LEDs on
// the OUT-SINK bank (bands, blinking, hysteresis, sensor fault, modes,
// brightness PWM, auto-off), settings in flash, the Modbus register map and
// USB commands.
//
// Simulated here (as test_tank5.c, without the probes):
//   - MCP3424 at 0x68: one-shot conversions of 266.7 ms, 18-bit codes of the
//     voltage at each input (sensor volts / 3), RDY bit, power-on config 0x90.
//   - SCL3300 on SPI0: 32-bit off-frame protocol with CRC and return status,
//     SW reset, modes, ANG_CTRL, STATUS flags (cleared on read), WHOAMI,
//     accelerations and angles from a gravity vector plus vibration.
//   - PWM slices: clock divider, wrap, level per pin; an output is "lit" while
//     its pin is on PWM, its slice is enabled and its level is above 0.
// Every step is 500 us of simulated time and one pass of the main loop.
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
static uint32_t lcg = 12345;

// ---- PWM ---------------------------------------------------------------------------------
static float pwm_div[8];
static uint16_t pwm_wrap[8], pwm_level[30];
static bool pwm_en[8];
static int pwm_level_writes;
uint pwm_gpio_to_slice_num(uint g) { return (g >> 1) & 7u; }
void pwm_set_clkdiv(uint s, float d) { pwm_div[s] = d; }
void pwm_set_wrap(uint s, uint16_t w) { pwm_wrap[s] = w; }
void pwm_set_gpio_level(uint g, uint16_t l) { pwm_level[g] = l; pwm_level_writes++; }
void pwm_set_enabled(uint s, bool e) { pwm_en[s] = e; }

static int out_gp(int n) { return 16 - n; }      // OUT1 = GP15 ... OUT8 = GP8
static int duty(int n) {                         // % of the time OUTn's pin is high
    int g = out_gp(n);
    unsigned s = pwm_gpio_to_slice_num((uint)g);
    if (!pwm_en[s] || gpio_func[g] != GPIO_FUNC_PWM) return -1;
    uint32_t top = pwm_wrap[s] + 1u, lv = pwm_level[g] > top ? top : pwm_level[g];
    return (int)(lv * 100u / top);
}
static uint8_t lit_now(void) {                   // bit n-1 = OUTn's pin pulsing or high
    uint8_t b = 0;
    for (int n = 1; n <= 8; n++)
        if (duty(n) > 0) b |= (uint8_t)(1u << (n - 1));
    return b;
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
    T_us += 500;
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

// Watch the outputs for ms: time each is lit and its rising edges.
static uint32_t on_us[8];
static int rises[8];
static void watch(uint32_t ms) {
    memset(on_us, 0, sizeof on_us);
    memset(rises, 0, sizeof rises);
    uint8_t prev = lit_now();
    uint32_t end = T_us + ms * 1000u;
    while ((int32_t)(T_us - end) < 0) {
        step();
        uint8_t now = lit_now();
        for (int i = 0; i < 8; i++) {
            if ((now >> i) & 1u) on_us[i] += 500;
            if (((now & ~prev) >> i) & 1u) rises[i]++;
        }
        prev = now;
    }
}

// OUT1..OUT8 over 2 s: 0 off, 1 on, B blinking 1 Hz, F blinking 4 Hz, ? other.
static const char *pattern(void) {
    static char s[9];
    watch(2000);
    for (int i = 0; i < 8; i++) {
        uint32_t pct = on_us[i] / 20000u;
        bool half = pct >= 45 && pct <= 55;
        s[i] = pct == 0 ? '0' : pct >= 99 ? '1' : half && rises[i] >= 1 && rises[i] <= 3 ? 'B'
             : half && rises[i] >= 7 && rises[i] <= 9 ? 'F' : '?';
    }
    s[8] = 0;
    return s;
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

// ---- the model tank for the tilt test -------------------------------------------------------
// A box 1219 x 914 mm (4 x 3 ft), floor through the centre. With pitch p
// (length axis up) and roll r, a floor point (x, y) sits x sin p + y sin r
// above the centre; water of volume V has its surface at Hw above the centre,
// V = A Hw nz (nz = sqrt(1 - sin^2 p - sin^2 r)). The sensor at (xs, ys)
// sees Hw - (xs sin p + ys sin r) of head. The mean depth square to the floor
// is V / A, which is what the firmware must report.
static double model_head(double mean_depth, double p, double r, double xs, double ys) {
    double sp = sin(p * D2R), sr = sin(r * D2R);
    double hw = mean_depth / sqrt(1.0 - sp * sp - sr * sr);
    return hw - (xs * sp + ys * sr);
}

// The RV at pitch p (length axis, sensor X with the default axes) and roll r
// (width axis, sensor Y), zero 0; two fresh tilt windows.
static void rv_tilt(double p, double r) {
    set_tilt(p, r);
    tilt_windows(2);
}

int main(void) {
    uint16_t v[80];
    memset(stub_flash, 0xFF, sizeof stub_flash);
    scl_power_on();

    // =====================================================================
    printf("\n-- power-up\n");
    set_conn(1, s5v);
    set_head(0, 60.0);
    set_head(1, 20.0);
    set_conn(2, 1.0);
    board_init();
    ok(pins[5] == 1, "SCL3300 CS (GP5) high (deselected) at start-up");
    ok(gpio_func[2] == GPIO_FUNC_SPI && gpio_func[3] == GPIO_FUNC_SPI && gpio_func[4] == GPIO_FUNC_SPI &&
           gpio_func[5] != GPIO_FUNC_SPI,
       "SPI0 on GP2 SCK, GP3 MOSI, GP4 MISO; CS on GP5 as a GPIO");
    ok(gpio_func[20] == GPIO_FUNC_I2C && gpio_func[21] == GPIO_FUNC_I2C && i2c_baud == 100000,
       "I2C0 on GP20 SDA / GP21 SCL, 100 kHz");
    ok(spi_bits == 8 && spi_cpol == 0 && spi_cpha == 0 && spi_order == SPI_MSB_FIRST &&
           spi_baud >= 2000000 && spi_baud <= 4000000,
       "SPI mode 0, MSB first, 2-4 MHz (SCL3300 datasheet)");
    ok(hold[H_MODE] == 4 && hold[H_AVG] == 4 && hold[H_STILL] == 10 && hold[H_TILT_MAX] == 30 &&
           hold[H_AX_LEN] == 0 && hold[H_AX_WID] == 1 && hold[H_MOTION] == 20,
       "blank flash: tilt / fresh defaults");
    ok(hold[12] == 1 && hold[13] == 0 && hold[14] == 30 && hold[15] == 100 && hold[16] == 100 && hold[17] == 0,
       "blank flash: LED defaults (level indicator, 0.30 / 1.00 deg, 100 %, always on)");
    {
        bool g = true;
        for (int n = 1; n <= 8; n++) {
            int gp = out_gp(n);
            unsigned s = pwm_gpio_to_slice_num((uint)gp);
            g &= gpio_func[gp] == GPIO_FUNC_PWM && pwm_en[s] && pwm_wrap[s] == 999 && pwm_level[gp] == 0;
        }
        ok(g, "OUT1-8 = GP15..GP8 on PWM (slices 4-7), wrap 999, level 0");
        float hz = 125e6f / pwm_div[4] / (float)(pwm_wrap[4] + 1);
        OKF(fabsf(hz - 1000.0f) < 1.0f, "PWM %.0f Hz (div %.1f)", hz, pwm_div[4]);
    }
    step();
    OKF(led.fast == 0x12 && led.on == 0 && led.slow == 0,
        "SCL3300 not started yet: OUT2 and OUT5 on the 4 Hz fault blink (fast %02X)", led.fast);

    // =====================================================================
    printf("\n-- SCL3300 start-up (datasheet Rev. 4, Table 11)\n");
    {
        run_ms(1000);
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
        int n0 = scl.frames;
        run_ms(1000);
        OKF(scl.frames - n0 >= 9 * 48 && scl.frames - n0 <= 9 * 51, "about 50 rounds of 9 frames a second (%d frames)",
            scl.frames - n0);
        ok(led.fast == 0 && led.on == 0x12, "started, level: OUT2 and OUT5 (the greens) on");
    }

    // =====================================================================
    printf("\n-- tilt readings, axes and zero\n");
    set_tilt(0, 0);
    tilt_windows(2);
    OKF(tilt_valid() && fabs(pitch()) < 0.01 && fabs(roll()) < 0.01 && ir(20) == 0 && ir(21) == 0,
        "flat: pitch %.3f, roll %.3f", pitch(), roll());
    OKF(fabs(tl.temp - 25.0) < 0.1 && irs(25) == 250, "temperature 25.0 C (input 25 = %d)", irs(25));
    set_tilt(2.5, -1.25);
    tilt_windows(2);
    OKF(fabs(pitch() - 2.5) < 0.01 && fabs(roll() + 1.25) < 0.01 && irs(20) == 250 && irs(21) == -125,
        "X 2.5 deg, Y -1.25 deg: pitch %d, roll %d (0.01 deg)", irs(20), irs(21));
    OKF(abs(irs(22) - 250) <= 1 && abs(irs(23) + 125) <= 1 && irs(24) > 8700, "angles X %d Y %d Z %d",
        irs(22), irs(23), irs(24));
    ok(mb_write1(0, 4) == 0 && mb_write1(1, 0) == 0, "length axis -Y, width axis +X");
    OKF(irs(20) == 125 && irs(21) == 250, "pitch = -(Y) = 1.25, roll = X = 2.5 (got %d, %d)", irs(20), irs(21));
    ok(mb_write1(0, 6) == 3, "axis 6: exception 03");
    mb_write1(0, 0);
    mb_write1(1, 1);
    // the board is mounted 1.5 deg / -0.8 deg off the RV's level: learn the zero
    set_tilt(1.5, -0.8);
    tilt_windows(2);
    ok(moving() && strcmp(usbq("ZERO T"), "OK\n") != 0, "ZERO T refused while moving (the tilt just changed)");
    run_ms(10500);
    ok(strcmp(usbq("ZERO T"), "OK\n") == 0, "ZERO T with the RV parked level");
    OKF((int16_t)hold[H_ZERO_X] == 150 && (int16_t)hold[H_ZERO_X + 1] == -80 && irs(20) == 0 && irs(21) == 0,
        "zero X 1.50, Y -0.80; pitch, roll now 0 (%d, %d)", irs(20), irs(21));
    set_tilt(1.5 + 1.0, -0.8 - 0.5);
    tilt_windows(2);
    OKF(abs(irs(20) - 100) <= 1 && abs(irs(21) + 50) <= 1, "RV pitched 1.0, rolled -0.5: %d, %d", irs(20), irs(21));
    set_tilt(1.5 + 3.5, -0.8);
    tilt_windows(2);
    ok((ir(0) & ST_TILT) != 0, "3.5 deg past the 3.0 deg limit: status bit 4");
    set_tilt(1.5, -0.8);
    tilt_windows(2);
    ok((ir(0) & ST_TILT) == 0 && (ir(0) & ST_SCL), "back within: bit 4 off, SCL3300 OK (bit 1)");

    // =====================================================================
    printf("\n-- motion\n");
    run_ms(11000);              // let any start-up motion age out
    ok(!moving() && tl.pp_mg < 5, "still: not moving, motion < 5 mg");
    scl.vib = 0.05;
    tilt_windows(1);
    OKF(moving() && ir(0) & ST_MOVING && ir(27) > 20, "50 mg vibration: moving (motion %u mg)", ir(27));
    {
        uint16_t d[10];
        mb_read(2, 0, 10, d);
        ok(d[1] == 1, "discrete input 1 = moving");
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
        ok(mcp.ok && (ir(0) & ST_MCP) && !(ir(0) & ST_S5V), "status bit 0 (MCP3424 OK), S5V in range");
        OKF(ir(19) == 5000 && ir(17) == 1000, "S5V %u mV, AUX %u mV", ir(19), ir(17));
        OKF(ir(18) == 2000, "AUX ratio 1.000 V / 5.000 V = 0.2000 (input 18 = %u)", ir(18));
        set_conn(2, -0.03);
        fresh_tanks(2);
        OKF(mcp.code[CH_AUX] == -640 && ir(17) == 0, "negative input: code %ld, AUX reads 0 mV",
            (long)mcp.code[CH_AUX]);
        set_conn(2, 6.3);
        fresh_tanks(2);
        OKF(mcp.code[CH_AUX] == 131071, "over range: clipped at %ld", (long)mcp.code[CH_AUX]);
        set_conn(2, 4.5);
        fresh_tanks(2);
        OKF(mcp.code[CH_AUX] == 96000 && ir(17) == 4500, "4.500 V on AUX = 1.500 V at CH2 = code 96000 (%ld)",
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
        ok(!mcp.ok && !(ir(0) & ST_MCP) && ir(7) == 0 && ir(1) == 0 && ir(19) == 0,
           "MCP3424 gone: status bit 0 off, fresh tanks 'no reading', S5V 0");
        mcp_present = true;
        mcp_data = 0;
        fresh_tanks(2);
        ok(mcp.ok && (ir(7) & FS_OK), "back: readings return");
        // S5V tripped (F1): no ratio
        s5v = 0.3;
        set_conn(1, s5v);
        fresh_tanks(2);
        ok((ir(0) & ST_S5V) && !(ir(7) & FS_OK) && ir(1) == 0, "S5V at 0.3 V: status bit 5, no reading");
        s5v = 5.0;
        set_conn(1, s5v);
    }

    // =====================================================================
    printf("\n-- fresh tanks: ratio, depth, volume\n");
    {
        set_head(0, 60.0);
        set_head(1, 0.0);
        fresh_tanks(6);
        OKF(abs(irs(4) - 600) <= 1 && abs(irs(3) - 600) <= 1, "tank 1: 60.0 mm head -> %d, depth %d (0.1 mm)",
            irs(4), irs(3));
        double want_vol = 60.0 / 127.0 * 340.0;
        OKF(abs(ir(1) - (int)lround(want_vol)) <= 1 && abs(ir(2) - (int)lround(60.0 / 127.0 * 1000.0)) <= 1,
            "volume %u (want %.0f), percent %u (0.1 units, default table 127 mm = 34.0 gal)", ir(1), want_vol, ir(2));
        double ratio = 0.1 + 0.8 * 60.0 * 9.80665 / 5000.0;
        OKF(abs(ir(5) - (int)lround(ratio * 10000)) <= 1 && abs(ir(6) - (int)lround(ratio * 5000)) <= 1,
            "ratio %u (want %.0f), signal %u mV", ir(5), ratio * 10000, ir(6));
        ok(ir(7) == FS_OK && ir(15) == FS_OK, "both tanks status = reading OK (tilt-corrected, level)");
        OKF(ir(9) == 0 && ir(10) == 0 && abs(irs(11)) <= 1, "tank 2 empty: volume %u, percent %u, depth %d",
            ir(9), ir(10), irs(11));
        // ratiometric: the supply moves, the reading doesn't
        s5v = 4.8;
        set_conn(1, s5v);
        set_head(0, 60.0);
        fresh_tanks(6);
        OKF(abs(irs(4) - 600) <= 1 && ir(19) == 4800, "S5V 4.8 V: head still %d (ratiometric)", irs(4));
        s5v = 5.0;
        set_conn(1, s5v);
        set_head(0, 60.0);
        // averaging: a step shows in steps of 1/4
        fresh_tanks(6);
        set_head(0, 100.0);
        fresh_tanks(1);
        OKF(abs(irs(4) - 700) <= 2, "averaging 4: one reading after a 60 -> 100 mm step reads %d (70.0 mm)",
            irs(4));
        fresh_tanks(3);
        OKF(abs(irs(4) - 1000) <= 1, "after 4 readings: %d", irs(4));
        // the fill table: 5 points of a tank that narrows at the bottom
        uint16_t tbl[21] = {5, 0, 200, 500, 1000, 1500, 0, 0, 0, 0, 0, 0, 20, 80, 190, 300, 0, 0, 0, 0, 0};
        ok(mb_write_n(18 + 5, 21, tbl) == 0, "FC16: tank 1 table 5 points (0/0, 20/2.0, 50/8.0, 100/19.0, 150/30.0)");
        fresh_tanks(1);
        OKF(abs(ir(1) - 190) <= 1 && ir(2) == 633, "100 mm -> 19.0 (%u), 63.3 %% (%u)", ir(1), ir(2));
        set_head(0, 75.0);
        fresh_tanks(5);
        OKF(abs(ir(1) - 135) <= 1, "75 mm -> 13.5 interpolated (%u)", ir(1));
        set_head(0, 160.0);
        fresh_tanks(5);
        ok(ir(1) == 300 && ir(2) == 1000 && (ir(7) & FS_OVER), "160 mm, over the top point: 30.0, 100 %, bit 4");
        ok(mb_write1(18 + 6 + 2, 100) == 0, "point 3 depth 10.0 mm (below point 2): table not increasing");
        fresh_tanks(1);
        ok((ir(7) & FS_TABLE) && ir(1) == 0, "status bit 6, volume 0");
        mb_write1(18 + 6 + 2, 500);
        ok(mb_write1(18 + 5, 11) == 3 && mb_write1(18 + 5, 1) == 3, "points 11 or 1: exception 03");
        // CAL from USB: back to 2 points, then fill a known amount at a time
        mb_write1(18 + 5, 2);
        set_head(0, 0.0);
        fresh_tanks(5);
        ok(strcmp(usbq("CAL 1 1 0"), "OK\n") == 0, "CAL 1 1 0 (empty)");
        set_head(0, 50.0);
        fresh_tanks(5);
        ok(strcmp(usbq("CAL 1 2 100"), "OK\n") == 0, "CAL 1 2 100 at 50 mm");
        set_head(0, 120.0);
        fresh_tanks(5);
        ok(strcmp(usbq("CAL 1 3 300"), "OK\n") == 0, "CAL 1 3 300 at 120 mm");
        OKF(hold[18 + 5] == 3 && abs(hold[18 + 6] - 0) <= 1 && abs(hold[18 + 7] - 500) <= 1 &&
                abs(hold[18 + 8] - 1200) <= 1 && hold[18 + 16] == 0 && hold[18 + 17] == 100 && hold[18 + 18] == 300,
            "table: 3 points, depths %u %u %u", hold[18 + 6], hold[18 + 7], hold[18 + 8]);
        set_head(0, 85.0);
        fresh_tanks(5);
        OKF(abs(ir(1) - 200) <= 1, "85 mm -> 20.0 between the points (%u)", ir(1));
        ok(strcmp(usbq("CAL 1 11 5"), "OK\n") != 0 && strcmp(usbq("CAL 3 1 5"), "OK\n") != 0, "CAL out of range: ERR");
        // zero
        set_head(0, 0.0);
        set_conn(3, 0.45);                      // a sensor that reads 0.45 V empty
        fresh_tanks(5);
        OKF(irs(4) < -50, "sensor with a 0.45 V zero reads %d (below 0)", irs(4));
        ok(strcmp(usbq("ZERO 1"), "OK\n") == 0 && hold[18 + 2] == 900, "ZERO 1: zero = 0.0900");
        fresh_tanks(2);
        OKF(abs(irs(4)) <= 1 && ir(1) == 0, "now reads %d", irs(4));
        mb_write1(18 + 2, 1000);
        ok(mb_write1(11, CMD_ZERO_2) == 0 && hold[44 + 2] == 1000, "command 3: zero tank 2 (it is empty)");
        // a missing sensor
        set_conn(3, 0.0);
        fresh_tanks(2);
        ok(ir(7) == 0 && ir(1) == 0 && ir(6) == 0, "sensor 1 unplugged (0 V): status 0, volume 0");
        ok(mb_write1(11, CMD_ZERO_1) == 3, "zeroing a missing sensor: exception 03");
        // not in use
        ok(mb_write1(18, 0) == 0, "tank 1 not in use");
        fresh_tanks(1);
        ok(ir(7) == FS_UNUSED && ir(1) == 0, "status bit 7 only");
        mb_write1(18, 1);
        // restore tank 1's table
        uint16_t t2[21] = {2, 0, 1270, 0, 0, 0, 0, 0, 0, 0, 0, 0, 340, 0, 0, 0, 0, 0, 0, 0, 0};
        mb_write_n(18 + 5, 21, t2);
    }

    // =====================================================================
    printf("\n-- tilt correction against a model tank\n");
    {
        // sensor 500 mm toward the front, 300 mm toward the right of the centre
        uint16_t pos[2] = {500, (uint16_t)(int16_t)300};
        ok(mb_write_n(18 + 3, 2, pos) == 0, "tank 1 sensor at +500 mm along, +300 mm across");
        uint16_t pos2[2] = {(uint16_t)(int16_t)-550, (uint16_t)(int16_t)-200};
        mb_write_n(44 + 3, 2, pos2);
        ok(mb_write1(7, 1) == 0, "still time 1 s for this part (a tilt change counts as motion)");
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
            OKF(abs(irs(3) - (int)lround(depth * 10)) <= 2 && abs(irs(11) - (int)lround(depth * 10)) <= 2 &&
                    abs(ir(1) - (int)lround(vol)) <= 1 && abs(ir(9) - (int)lround(vol)) <= 1,
                "mean depth %.0f mm, pitch %+.1f, roll %+.1f: heads %.1f / %.1f mm -> depth %d / %d, vol %u / %u",
                depth, p, r, irs(4) / 10.0, irs(12) / 10.0, irs(3), irs(11), ir(1), ir(9));
        }
        // the same without the correction would be off by gallons
        set_tilt(1.5 + 1.0, -0.8);
        set_head(0, model_head(60, 1.0, 0, 500, 300));
        run_ms(1600);
        fresh_tanks(5);
        OKF(abs(irs(4) - 600) > 80, "(at 1 deg the head alone is %.1f mm off)", (irs(4) - 600) / 10.0);
        // the sensor end dry: tilted so the sensor end is above the water
        set_tilt(1.5 + 2.5, -0.8);
        set_head(0, 0.0);
        run_ms(1600);
        fresh_tanks(5);
        ok((ir(7) & FS_DRY_END) && !(ir(15) & FS_DRY_END), "tank 1's sensor end up and dry: bit 3 (tank 2's isn't)");
        set_tilt(1.5 + 3.5, -0.8);
        set_head(0, model_head(60, 3.5, 0, 500, 300));
        run_ms(1600);
        fresh_tanks(2);
        ok((ir(7) & FS_TILT) && (ir(15) & FS_TILT), "3.5 deg: bit 2 on both");
        // no tilt sensor: the head is reported, flagged
        scl.present = false;
        run_ms(1000);
        set_head(0, 60.0);
        fresh_tanks(5);
        OKF(!tl.ok && (ir(7) & FS_NO_TILT) && abs(irs(3) - 600) <= 1 && ir(20) == 0 && !(ir(0) & ST_SCL),
            "SCL3300 gone: not corrected (bit 5), depth = head %d, pitch 0, status bit 1 off", irs(3));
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
        OKF(ir(7) == FS_OK && abs(irs(3) - 600) <= 2, "corrected again (status %04X, depth %d)", ir(7), irs(3));
        mb_write1(7, 10);
    }

    // =====================================================================
    printf("\n-- holds: moving and pump\n");
    {
        run_ms(11000);
        uint16_t vol0 = ir(1);
        scl.vib = 0.05;
        tilt_windows(1);
        set_head(0, 100.0);
        fresh_tanks(5);
        OKF(ir(1) == vol0 && (ir(7) & FS_HELD) && abs(irs(4) - 1000) <= 1,
            "moving: volume held at %u, bit 1; head follows (%d)", ir(1), irs(4));
        scl.vib = 0;
        run_ms(10500);
        fresh_tanks(1);
        OKF(ir(1) != vol0 && !(ir(7) & FS_HELD) && abs(irs(3) - 1000) <= 2,
            "still 10 s: updates (depth %d)", irs(3));
        // pump
        pins[22] = 1;
        run_ms(100);
        uint16_t d[10];
        mb_read(2, 0, 10, d);
        ok(pump_on && d[0] == 1 && (ir(0) & ST_PUMP), "pump on GP22: discrete 0, status bit 3");
        set_head(0, 50.0);
        fresh_tanks(5);
        ok(!(ir(7) & FS_HELD) && abs(irs(3) - 500) <= 2, "pump hold off (default): not held");
        ok(mb_write1(9, 1) == 0, "pump hold on");
        set_head(0, 90.0);
        fresh_tanks(5);
        ok((ir(7) & FS_HELD) && abs(irs(3) - 500) <= 2, "pumping: held");
        set_conn(3, 0.0);       // one reading with the sensor unplugged
        fresh_tanks(1);
        ok(!(ir(7) & FS_OK) && ir(1) == 0, "sensor 1 unplugged while held: no reading");
        set_head(0, 90.0);
        fresh_tanks(1);
        OKF((ir(7) & FS_HELD) && abs(irs(3) - 500) <= 2,
            "plugged back, still pumping: still held at the old depth (%d), not the new one", irs(3));
        pins[22] = 0;
        run_ms(20);
        ok(pump_on, "debounce: a 20 ms drop doesn't count");
        run_ms(100);
        fresh_tanks(1);
        ok(!pump_on && !(ir(7) & FS_HELD) && abs(irs(3) - 900) <= 2, "pump off: updates");
        mb_write1(9, 0);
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
        ok(mb_write1(8, 1) == 0, "mode 1 (holding 8)");
        RUN_UNTIL(tl.ok, 500);
        int k = 0;
        while (k < scl.nlog && scl.log[k] != 0xB400001Fu) k++;
        OKF(tl.starts == s0 + 1 && tl.mode == 1 && k < scl.nlog && scl.log_t[k + 2] - scl.log_t[k] >= 25000 &&
                scl.log_t[k + 2] - scl.log_t[k] < 100000,
            "restarted with B400001Fh, 25 ms settle (%.1f ms)", (scl.log_t[k + 2] - scl.log_t[k]) / 1000.0);
        ok(mb_write1(8, 5) == 3, "mode 5: exception 03");
        // on edge in mode 4: saturates -> treated as moving, no restarts
        mb_write1(8, 4);
        RUN_UNTIL(tl.ok, 500);
        run_ms(11000);
        s0 = tl.starts;
        set_tilt(30, 0);
        run_ms(1500);
        ok(tl.starts == s0 && tl.ok && moving() && (ir(0) & ST_SAT), "mode 4 tilted 30 deg: SAT -> moving, bit 6, no restart");
        OKF(!tilt_valid() && ir(20) == 0 && ir(21) == 0 && strcmp(pattern(), "0F00F000") == 0,
            "the flag stays up: the angles are dropped (inputs 20 / 21 read 0), greens on the fault blink (%s)",
            pattern());
        set_tilt(1.5, -0.8);
        run_ms(11000);
        ok(!moving(), "level again: still after 10 s");
        ok(tilt_valid(), "and the angles are back");
    }

    // =====================================================================
    printf("\n-- level LEDs: bands, sides, axes\n");
    {
        // the zero learned above is (1.5, -0.8): the board at that tilt is level
        set_tilt(1.5, -0.8);
        tilt_windows(2);
        OKF(strcmp(pattern(), "01001000") == 0, "at the zero (sensor 1.5 / -0.8 deg): both greens (%s)", pattern());
        uint16_t z3[3] = {0, 0, 0};
        ok(mb_write_n(2, 3, z3) == 0, "zero 0 from here on (holding 2-4)");
        struct { double p, r; const char *want, *what; } c[] = {
            {0, 0, "01001000", "flat: OUT2, OUT5 green"},
            {0.2, -0.25, "01001000", "within the level band (0.30): greens"},
            {0, 0.6, "00B01000", "roll +0.60 (width - end low): OUT3 blinks"},
            {0, -0.6, "B0001000", "roll -0.60 (width + end low): OUT1 blinks"},
            {0, 1.5, "00101000", "roll +1.50, past the near band: OUT3 on"},
            {0, -1.5, "10001000", "roll -1.50: OUT1 on"},
            {0.6, 0, "01000B00", "pitch +0.60 (length - end low): OUT6 blinks"},
            {-0.6, 0, "010B0000", "pitch -0.60 (length + end low): OUT4 blinks"},
            {1.5, 0, "01000100", "pitch +1.50: OUT6 on"},
            {-1.5, 0, "01010000", "pitch -1.50: OUT4 on"},
            {1.5, -0.6, "B0000100", "pitch +1.50, roll -0.60: OUT6 on, OUT1 blinks"},
            {-0.5, 2.5, "001B0000", "pitch -0.50, roll +2.50: OUT4 blinks, OUT3 on"},
        };
        for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
            rv_tilt(c[i].p, c[i].r);
            const char *got = pattern();
            OKF(strcmp(got, c[i].want) == 0, "%s (%s, input 20 / 21 = %d / %d)", c[i].what, got, irs(20), irs(21));
        }
        // the same with the axes swapped: length = +Y, width = +X
        ok(mb_write1(0, 1) == 0 && mb_write1(1, 0) == 0, "length axis +Y, width axis +X");
        rv_tilt(1.5, 0);         // sensor X up 1.5 = the width axis's + end up
        OKF(strcmp(pattern(), "00101000") == 0, "sensor X +1.5 is now the width axis: OUT3 on (%s)", pattern());
        rv_tilt(0, -0.6);
        OKF(strcmp(pattern(), "010B0000") == 0, "sensor Y -0.6 is now the length axis: OUT4 blinks (%s)", pattern());
        mb_write1(0, 0);
        mb_write1(1, 1);
        // live angles: shown while moving too
        rv_tilt(0, 0);
        run_ms(11000);
        set_tilt(0, 1.5);        // the step itself is motion (26 mg)
        tilt_windows(2);
        OKF(moving() && strcmp(pattern(), "00101000") == 0, "moving: the LEDs still follow the tilt (%s)", pattern());
        // input 28 and discrete 2-9
        rv_tilt(0.6, -1.5);      // OUT6 blinking, OUT1 on
        uint16_t d[10];
        mb_read(2, 0, 10, d);
        OKF(ir(28) == (0x01 | 0x20 | 0x20 << 8) && d[2] == 1 && d[7] == 1 && d[3] == 0 && d[4] == 0 && d[6] == 0,
            "input 28 = %04X (OUT1 + OUT6 driven, OUT6 blinking); discrete 2 and 7 set", ir(28));
        const char *l = usbq("L?");
        ok(starts(l, "L mode 1 out 1 0 0 0 0 B 0 0 bits 2021 bright 100 auto-off 0 dark 0"), "L? shows it");
    }

    // =====================================================================
    printf("\n-- level LEDs: blink timing\n");
    {
        rv_tilt(0, 0.6);         // OUT3 at 1 Hz
        watch(4000);
        OKF(rises[2] == 4 && on_us[2] == 2000000, "1 Hz: 4 flashes in 4 s, lit 2.000 s of 4 (%d, %.3f s)", rises[2],
            on_us[2] / 1e6);
        RUN_UNTIL(!(lit_now() & 0x04), 1000);
        RUN_UNTIL(lit_now() & 0x04, 1000);
        uint32_t t0 = T_us;
        RUN_UNTIL(!(lit_now() & 0x04), 1000);
        uint32_t t1 = T_us;
        RUN_UNTIL(lit_now() & 0x04, 1000);
        OKF(t1 - t0 == 500000 && T_us - t1 == 500000, "500 ms on, 500 ms off (%.1f / %.1f ms)", (t1 - t0) / 1000.0,
            (T_us - t1) / 1000.0);
        rv_tilt(-0.6, -0.6);     // OUT1 and OUT4 blink in step
        watch(2000);
        ok(on_us[0] == on_us[3] && rises[0] == rises[3], "two blinking LEDs blink together");
    }

    // =====================================================================
    printf("\n-- level LEDs: hysteresis at the band edges\n");
    {
        struct { double r; const char *want, *what; } c[] = {
            {0.25, "01001000", "roll 0.25: level"},
            {0.29, "01001000", "0.29: still level"},
            {0.32, "00B01000", "0.32, out past the level band (0.30): blinks at once"},
            {0.27, "00B01000", "0.27, back in by 0.03: still blinking"},
            {0.24, "01001000", "0.24, back in by 0.06: level"},
            {0.98, "00B01000", "0.98: blinking"},
            {1.02, "00101000", "1.02, out past the near band (1.00): on at once"},
            {0.97, "00101000", "0.97, back in by 0.03: still on"},
            {0.94, "00B01000", "0.94, back in by 0.06: blinking"},
            {-0.6, "B0001000", "-0.60: the other side, the + end low: OUT1 blinks"},
            {-0.27, "B0001000", "-0.27, back in by 0.03: still blinking"},
            {-0.24, "01001000", "-0.24: level"},
        };
        for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
            rv_tilt(0, c[i].r);
            const char *got = pattern();
            OKF(strcmp(got, c[i].want) == 0, "%s (%s, input 21 = %d)", c[i].what, got, irs(21));
        }
        // a narrow level band: the hysteresis shrinks to half the band
        ok(mb_write1(14, 4) == 0, "level band 0.04 deg");
        rv_tilt(0, 0.05);
        OKF(strcmp(pattern(), "00B01000") == 0, "0.05: blinking (%s)", pattern());
        rv_tilt(0, 0.03);
        OKF(strcmp(pattern(), "00B01000") == 0, "0.03, back in by 0.01: still blinking (%s)", pattern());
        rv_tilt(0, 0.01);
        OKF(strcmp(pattern(), "01001000") == 0, "0.01, back in by 0.03 (half the band 0.02): level (%s)", pattern());
        mb_write1(14, 30);
        // a band change takes effect at once
        rv_tilt(0, 0.6);
        ok(mb_write1(14, 70) == 0, "level band 0.70");
        OKF(strcmp(pattern(), "01001000") == 0, "roll 0.60 is now level (%s)", pattern());
        ok(mb_write1(15, 50) == 3, "near band 0.50, under the level band 0.70: exception 03");
        mb_write1(14, 30);
    }

    // =====================================================================
    printf("\n-- level LEDs: sensor fault\n");
    {
        rv_tilt(0, 1.5);
        scl.present = false;
        RUN_UNTIL(!tl.ok, 1000);
        const char *got = pattern();
        OKF(strcmp(got, "0F00F000") == 0, "SCL3300 not answering: OUT2 and OUT5 blink at 4 Hz, the rest off (%s)", got);
        watch(2000);
        OKF(rises[1] == 8 && on_us[1] == 1000000 && on_us[1] == on_us[4] && rises[1] == rises[4],
            "4 Hz: 8 flashes in 2 s, 125 ms each, OUT2 and OUT5 together (%d, %.3f s)", rises[1], on_us[1] / 1e6);
        ok(ir(28) == (0x12 | 0x12 << 8), "input 28: OUT2, OUT5 driven and blinking");
        mb_write1(13, 0xC0);
        OKF(strcmp(pattern(), "0F00F011") == 0, "the spares still follow holding 13 (%s)", pattern());
        mb_write1(13, 0);
        scl.present = true;
        scl_power_on();
        RUN_UNTIL(tilt_valid(), 3000);
        tilt_windows(1);
        OKF(strcmp(pattern(), "00101000") == 0, "back: roll 1.50 shows again (%s)", pattern());
    }

    // =====================================================================
    printf("\n-- level LEDs: modes and spare outputs\n");
    {
        rv_tilt(0.6, 0);         // OUT2 green, OUT6 blinking
        ok(mb_write1(13, 0x80) == 0, "holding 13 = 80h: OUT8");
        OKF(strcmp(pattern(), "01000B01") == 0, "mode 1: OUT8 on beside the level LEDs (%s)", pattern());
        mb_write1(13, 0x7F);
        OKF(strcmp(pattern(), "01000B10") == 0, "mode 1: bits 0-5 ignored, bit 6 = OUT7 (%s)", pattern());
        ok(mb_write1(12, 0) == 0, "mode 0");
        OKF(strcmp(pattern(), "00000010") == 0, "mode 0: OUT1-6 off, OUT7 still on (%s)", pattern());
        mb_write1(13, 0);
        OKF(strcmp(pattern(), "00000000") == 0 && ir(28) == 0, "mode 0, no spares: all off (%s)", pattern());
        ok(mb_write1(12, 2) == 0 && mb_write1(13, 0x25) == 0, "mode 2, holding 13 = 25h");
        OKF(strcmp(pattern(), "10100100") == 0 && ir(28) == 0x25, "manual: OUT1, OUT3, OUT6 (%s)", pattern());
        scl.present = false;
        RUN_UNTIL(!tl.ok, 1000);
        OKF(strcmp(pattern(), "10100100") == 0, "manual: no sensor fault pattern (%s)", pattern());
        scl.present = true;
        scl_power_on();
        RUN_UNTIL(tilt_valid(), 3000);
        mb_write1(13, 0xFF);
        OKF(strcmp(pattern(), "11111111") == 0, "manual FFh: all eight (%s)", pattern());
        ok(strcmp(usbq("L 1"), "OK\n") == 0 && hold[12] == 1, "USB L 1: back to the level indicator");
        ok(strcmp(usbq("O 0"), "OK\n") == 0 && hold[13] == 0, "USB O 0");
        ok(strcmp(usbq("o c0"), "OK\n") == 0 && hold[13] == 0xC0 && strcmp(usbq("O?"), "O C0\n") == 0, "o c0, O?");
        ok(starts(usbq("L 3"), "ERR") && starts(usbq("O 100"), "ERR") && starts(usbq("O XY"), "ERR"),
           "L 3, O 100, O XY: ERR");
        mb_write1(13, 0);
    }

    // =====================================================================
    printf("\n-- level LEDs: brightness\n");
    {
        rv_tilt(0, 1.5);         // OUT3, OUT5 on
        step();
        OKF(duty(3) == 100 && duty(5) == 100 && pwm_level[out_gp(3)] > pwm_wrap[6], "100 %%: the pin stays high (level %u)",
            pwm_level[out_gp(3)]);
        ok(mb_write1(16, 40) == 0, "brightness 40 %");
        step();
        OKF(duty(3) == 40 && duty(5) == 40 && pwm_level[out_gp(3)] == 400 && duty(1) == 0,
            "40 %%: level 400 of 1000 on the lit outputs, off ones 0 (%d %%)", duty(3));
        rv_tilt(0, 0.6);         // OUT3 blinking at 40 %
        watch(2000);
        OKF(on_us[2] == 1000000, "a blinking LED at 40 %% still blinks 500 / 500 ms (%.3f s lit)", on_us[2] / 1e6);
        ok(mb_write1(16, 1) == 0, "brightness 1 %");
        step();
        OKF(duty(5) == 1 && pwm_level[out_gp(5)] == 10, "1 %%: level 10 (%u)", pwm_level[out_gp(5)]);
        ok(mb_write1(16, 0) == 3 && mb_write1(16, 101) == 3, "0 % or 101 %: exception 03");
        int w0 = pwm_level_writes;
        run_ms(400);
        OKF(pwm_level_writes - w0 <= 2, "the PWM level is written only when it changes (%d writes in 0.4 s)",
            pwm_level_writes - w0);
        mb_write1(16, 100);
    }

    // =====================================================================
    printf("\n-- level LEDs: auto-off\n");
    {
        rv_tilt(0, 1.5);         // OUT3, OUT5 on
        run_ms(11000);           // the tilt change was motion: let it age out (no pattern change)
        ok(mb_write1(17, 1) == 0, "auto-off 1 minute");
        run_ms(59000);
        OKF(lit_now() == 0x14 && !(ir(0) & ST_DARK), "59 s on: still lit (%02X)", lit_now());
        run_ms(1500);
        uint16_t d[10];
        mb_read(2, 0, 10, d);
        bool none = true;
        for (int i = 2; i < 10; i++) none &= d[i] == 0;
        OKF(lit_now() == 0 && (ir(0) & ST_DARK) && ir(28) == 0 && none,
            "after 1 minute: dark, status bit 7, input 28 = 0, discrete 2-9 = 0 (lit %02X)", lit_now());
        ok(starts(usbq("L?"), "L mode 1 out 0 0 0 0 0 0 0 0 bits 0000 bright 100 auto-off 1 dark 1"), "L? dark");
        run_ms(30000);
        ok(lit_now() == 0, "stays dark");
        // a new pattern wakes them
        rv_tilt(0, 0);
        OKF(lit_now() == 0x12 && !(ir(0) & ST_DARK), "the trailer moves to level: greens on again (%02X)", lit_now());
        run_ms(61000);
        ok(lit_now() == 0, "a minute later: dark again");
        // a write to holding 12-17 wakes them, even with the same value
        ok(mb_write1(16, 100) == 0, "brightness written (same value)");
        step();
        OKF(lit_now() == 0x12 && !(ir(0) & ST_DARK), "lit again (%02X)", lit_now());
        run_ms(61000);
        ok(lit_now() == 0, "dark again");
        cap_n = 0;
        ok(strcmp(usbq("SET 13 0"), "OK\n") == 0, "USB SET 13 0 (a write to holding 13)");
        step();
        ok(lit_now() == 0x12, "lit again");
        run_ms(61000);
        mb_write1(11, 0);        // holding 11 isn't an LED setting
        step();
        ok(lit_now() == 0, "a write to holding 11 (command 0) doesn't wake them");
        // the tilt sensor failing changes the pattern: that wakes them
        scl.present = false;
        RUN_UNTIL(!tl.ok, 1000);
        watch(500);
        ok(rises[1] >= 1 && rises[4] >= 1, "sensor fault while dark: the fault blink shows");
        scl.present = true;
        scl_power_on();
        RUN_UNTIL(tilt_valid(), 3000);
        ok(mb_write1(17, 1441) == 3, "1441 minutes: exception 03");
        ok(mb_write1(17, 0) == 0, "auto-off 0 (always on)");
        run_ms(2000);
        ok(lit_now() == 0x12 && !led.dark, "lit");
    }

    // =====================================================================
    printf("\n-- level LEDs: events\n");
    {
        cap_n = 0;
        cap[0] = 0;
        rv_tilt(0, 0.6);
        ok(strstr(cap, "L mode 1 out 0 0 B 0 1 0 0 0 bits 0414") != NULL, "unsolicited L line on a pattern change");
        cap_n = 0;
        cap[0] = 0;
        watch(2000);
        ok(strstr(cap, "L mode") == NULL, "no line for the blinking itself");
        usbq("E 0");
        cap_n = 0;
        cap[0] = 0;
        rv_tilt(0, 0);
        ok(strstr(cap, "L mode") == NULL, "E 0: no events");
        usbq("E 1");
    }

    // =====================================================================
    printf("\n-- register map\n");
    {
        ok(mb_read(4, 0, 29, v) == 29 && mb_read(4, 0, 30, v) == -2, "input 0-28, 29 -> exception 02");
        ok(mb_read(3, 0, 70, NULL) == 70 && mb_read(3, 70, 1, v) == -2, "holding 0-69, 70 -> exception 02");
        ok(mb_read(2, 0, 10, v) == 10 && mb_read(2, 10, 1, v) == -2, "discrete 0-9");
        ok(mb_read(1, 0, 1, v) == -2, "no coils");
        ok(mb_read(4, 100, 4, v) == 4 && v[0] == 0x0100 && v[3] == 11, "input 100 version 1.0, 103 board type 11");
        ok(hr(11) == 0 && mb_write1(11, 7) == 3 && mb_write1(11, 0) == 0, "command reads 0; 7 -> exception, 0 nothing");
        ok(mb_write1(10, 17) == 3 && mb_write1(5, 0) == 3 && mb_write1(2, (uint16_t)-9001) == 3 &&
               mb_write1(18 + 3, 5001) == 3 && mb_write1(18 + 2, 5001) == 3 && mb_write1(6, 0) == 3 &&
               mb_write1(7, 3601) == 3 && mb_write1(9, 2) == 3,
           "out-of-range tilt / fresh settings: exception 03");
        ok(mb_write1(12, 3) == 3 && mb_write1(13, 256) == 3, "LED mode 3, manual bits 256: exception 03");
        ok(mb_write1(14, 0) == 3 && mb_write1(14, 1001) == 3 && mb_write1(14, 100) == 3,
           "level band 0, 1001, or 100 (not under the near band 100): exception 03");
        ok(mb_write1(15, 30) == 3 && mb_write1(15, 3001) == 3, "near band 30 (= level band) or 3001: exception 03");
        ok(mb_write1(15, 3000) == 0 && mb_write1(14, 1000) == 0 && mb_write1(14, 1) == 0 && mb_write1(15, 2) == 0,
           "level band 1-1000, near band up to 3000, near band just above the level band");
        uint16_t b2[2] = {30, 100};
        ok(mb_write_n(14, 2, b2) == 3 && hold[14] == 1, "FC16 14-15 = 30, 100 from 1 / 2: exception 03 (14 goes first)");
        ok(mb_write1(15, 100) == 0 && mb_write_n(14, 2, b2) == 0 && hold[14] == 30 && hold[15] == 100,
           "near band 100 first, then FC16 14-15 = 30, 100");
        uint16_t b3[2] = {200, 400};
        ok(mb_write_n(14, 2, b3) == 3 && hold[14] == 30, "FC16 14-15 = 200, 400 from 30 / 100: exception 03 (write 15 first)");
        uint16_t b4[2] = {50, 40};
        ok(mb_write_n(14, 2, b4) == 3 && hold[14] == 30 && hold[15] == 100,
           "FC16 14-15 = 50, 40 from 30 / 100: exception 03 on 15, and 14 put back to 30 (all or nothing)");
        ok(mb_write1(15, 400) == 0 && mb_write1(14, 200) == 0, "near band first, then the level band");
        mb_write1(14, 30);
        mb_write1(15, 100);
        uint16_t led_block[6] = {1, 0x40, 25, 80, 60, 5};
        ok(mb_write_n(12, 6, led_block) == 0 && mb_read(3, 12, 6, v) == 6 && v[0] == 1 && v[1] == 0x40 &&
               v[2] == 25 && v[3] == 80 && v[4] == 60 && v[5] == 5,
           "FC16 holding 12-17, read back");
    }

    // =====================================================================
    printf("\n-- USB\n");
    {
        ok(strcmp(usbq("SET 7 30"), "OK\n") == 0 && strcmp(usbq("GET 7"), "GET 7 30\n") == 0, "SET / GET");
        ok(strcmp(usbq("SET 2 -150"), "OK\n") == 0 && (int16_t)hold[2] == -150, "SET with a negative value");
        ok(starts(usbq("SET 70 1"), "ERR") && starts(usbq("SET 7"), "ERR") && starts(usbq("GET 70"), "ERR"),
           "SET 70 / SET without a value / GET 70: ERR");
        const char *w = usbq("W?");
        ok(starts(w, "W 1 vol ") && strstr(w, "\nW 2 vol "), "W?: a line per fresh tank");
        ok(starts(usbq("X?"), "X pitch "), "X?");
        ok(starts(usbq("L?"), "L mode 1 out "), "L?");
        ok(starts(usbq("V?"), "fresh2 1.0"), "V?");
        ok(strcmp(usbq("P"), "OK\n") == 0, "P");
        ok(starts(usbq("M?"), "M 1 19200"), "M?");
        ok(starts(usbq("BOGUS"), "ERR BOGUS") && starts(usbq("R?"), "ERR") && starts(usbq("S?"), "ERR") &&
               starts(usbq("G?"), "ERR") && starts(usbq("T?"), "ERR") && starts(usbq("ZERO 3"), "ERR"),
           "unknown, and tank5's probe commands R? S? G? T? -> ERR");
        ok(starts(usbq("HELP"), "W? | A? | X? | L? |"), "HELP");
    }

    // =====================================================================
    printf("\n-- settings in flash\n");
    {
        const uint32_t off = SET_OFFSET;
        const settings_t *fs = (const settings_t *)(stub_flash + off);
        run_ms(2100);
        ok(fs->magic == SET_MAGIC && fs->count == 70 && fs->hold[7] == 30 && fs->hold[12] == 1 &&
               fs->hold[13] == 0x40 && fs->hold[14] == 25 && fs->hold[15] == 80 && fs->hold[16] == 60 &&
               fs->hold[17] == 5 && fs->hold[H_CMD] == 0,
           "saved 2 s after the last change, LED settings included");
        uint8_t mbsec[4096];
        memcpy(mbsec, stub_flash + 65536 - 4096, sizeof mbsec);
        mb_write1(18 + 1, 7000);
        run_ms(2100);
        ok(fs->hold[18 + 1] == 7000 && memcmp(mbsec, stub_flash + 65536 - 4096, sizeof mbsec) == 0,
           "fresh tank change saved; Modbus sector untouched");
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
        ok(hold[18 + 1] == 7000 && hold[16] == 60, "fixed again: saved settings");
        {   // a saved near band not above the level band (CRC right): defaults
            settings_t s;
            memcpy(&s, fs, sizeof s);
            s.hold[15] = s.hold[14];
            s.check = settings_check(&s);
            uint8_t keep[sizeof s];
            memcpy(keep, fs, sizeof keep);
            memcpy(stub_flash + off, &s, sizeof s);
            load_settings();
            ok(memcmp(hold, hold_default, sizeof hold) == 0, "a saved near band = level band: defaults");
            memcpy(stub_flash + off, keep, sizeof keep);
            load_settings();
        }
        ok(mb_write1(11, CMD_DEFAULTS) == 0 && memcmp(hold, hold_default, sizeof hold) == 0, "command 99: defaults");
        run_ms(2100);
        ok(fs->hold[18 + 1] == 5000 && fs->hold[16] == 100 && fs->hold[17] == 0, "defaults saved");
    }

    printf("\n%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
