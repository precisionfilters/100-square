// fresh2's chips for the host test and the virtual board (as ina228_sim.c is
// for dc3): #include'd after main.c and sim_bus.c / vboard_bus.c (needs T_us
// and pins[]); the includer provides gpio_put().
//   - The Pico's ADC: adc_read() gives the 12-bit code of the voltage at the
//     selected input (vin[], volts at GP26-28 after the 20k / 22k dividers:
//     set them with set_conn / set_head), with a uniform dither of one count
//     so a mean of many reads resolves below one count, as the real ADC's
//     noise does. adc_init / adc_gpio_init are recorded.
//   - SCL3300 on SPI0: 32-bit off-frame protocol with CRC and return status,
//     SW reset, modes, ANG_CTRL, STATUS flags (cleared on read), WHOAMI,
//     accelerations and angles from a gravity vector (set_tilt) plus
//     vibration (scl.vib). Call scl_power_on() once at start.
//   - PWM slices: clock divider, wrap, level per pin; an output is "lit" while
//     its pin is on PWM, its slice is enabled and its level is above 0
//     (duty, lit_now).
// Timestamps are kept in T_us's type: 32 bit in the test (sim_bus.c), 64 bit
// in the virtual board (vboard_bus.c), so a long run doesn't wrap them.
#include <math.h>
#include <string.h>

typedef __typeof__(T_us) sim_time_t;

#define D2R (3.14159265358979323846 / 180.0)
static int gpio_func[30];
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

// ---- the Pico's ADC -----------------------------------------------------------------------
static double vin[3];            // volts at GP26, GP27, GP28 (after the dividers)
static bool adc_on;
static unsigned adc_gpio_mask, adc_in, adc_reads;
void adc_init(void) { adc_on = true; }
void adc_gpio_init(unsigned g) { adc_gpio_mask |= 1u << g; }
void adc_select_input(unsigned i) { adc_in = i; }
uint16_t adc_read(void) {
    adc_reads++;
    lcg = lcg * 1103515245u + 12345u;
    double c = floor(vin[adc_in % 3] / 3.3 * 4096.0 + ((lcg >> 8) & 0xFFFF) / 65536.0);
    return (uint16_t)(c > 4095 ? 4095 : c < 0 ? 0 : c);
}

// connector volts -> the ADC pin after the 20k / 22k divider: input 0 = SENSOR 1,
// 1 = SENSOR 2, 2 = S5V (the sensors' supply)
static double s5v = 5.0;
static void set_conn(int in, double v) { vin[in] = v * 22.0 / 42.0; }
// a 0-60 mbar, 10-90 % ratiometric sensor with head_mm of water over it
static void set_head(int f, double head_mm) {
    double ratio = 0.1 + 0.8 * head_mm * 9.80665 / 6000.0;
    set_conn(f, ratio * s5v);
}

// ---- SCL3300 ---------------------------------------------------------------------------
spi_inst_t *stub_spi0 = (spi_inst_t *)&lcg;
static unsigned spi_baud, spi_bits = 99, spi_cpol = 9, spi_cpha = 9, spi_order = 9;
static struct {
    bool present;
    int mode;                    // 1-4
    bool ang_on;
    uint16_t status;
    sim_time_t reset_us, mode_us;
    uint32_t pending;            // response for the next frame
    double gx, gy, gz;           // gravity in the sensor's axes, g
    double vib;                  // vibration, g (random, each axis)
    double temp_c;
    bool whoami_bad;
    int corrupt;                 // responses to corrupt (CRC)
    int crc_err;                 // request frames with a bad CRC
    int cs_errors;               // frames with CS not low
    int frames;
    uint32_t log[128];
    sim_time_t log_t[128];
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
