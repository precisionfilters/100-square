// INA228 emulation for the dc3 host test and virtual board: three chips on
// I2C0 at 0x40, 0x41, 0x44, with the registers the dc3 firmware uses.
// #include'd after main.c and sim_bus.c / vboard_bus.c (needs time_us_64()
// and pins[]). The test sets ina[k].shunt_uv / bus_v; ina_tick() runs the
// conversions and drives the shared ALERT line (GP22).
#include <math.h>

typedef struct {
    bool present;
    uint16_t manuf, device;
    uint8_t ptr;
    uint16_t config, adc_config, shunt_cal, diag_ctl, sovl, suvl;
    uint16_t flags;                  // DIAG_ALRT bits 11-0 (MEMSTAT kept at 1)
    bool converting;
    uint64_t next_conv;
    double shunt_uv, bus_v;          // what the chip measures now
    double peak_uv;                  // one-off peak for the next tick (0 = none)
    int setups, reads, writes;
} ina_t;

static ina_t ina[3];
i2c_inst_t *stub_i2c0;
static unsigned ina_i2c_baud;

static int ina_index(uint8_t addr) {
    return addr == 0x40 ? 0 : addr == 0x41 ? 1 : addr == 0x44 ? 2 : -1;
}

static void ina_reset(ina_t *c) {    // power-on / RST values
    c->config = 0;
    c->adc_config = 0xFB68;          // continuous all, 1052 us, 1 average
    c->shunt_cal = 0x1000;
    c->diag_ctl = 0;
    c->flags = 0x0001;
    c->sovl = 0x7FFF;
    c->suvl = 0x8000;
    c->converting = false;
}

static void ina_power_up(int k) {
    ina_t *c = &ina[k];
    c->present = true;
    c->manuf = 0x5449;
    c->device = 0x2281;
    ina_reset(c);
}

static uint64_t ina_period(const ina_t *c) {
    static const unsigned n[8] = {1, 4, 16, 64, 128, 256, 512, 1024};
    return (uint64_t)n[c->adc_config & 7] * 2u * 1052u;
}

static int32_t ina_code(double x, double lsb) {
    double v = round(x / lsb);
    if (v > 524287) v = 524287;
    if (v < -524288) v = -524288;
    return (int32_t)v;
}

// conversions and over-current compare (on each single conversion: the peak counts)
static void ina_tick(void) {
    uint64_t now = time_us_64();
    bool alert = false;
    for (int k = 0; k < 3; k++) {
        ina_t *c = &ina[k];
        if (!c->present) continue;
        bool cont = (c->adc_config >> 12) >= 0x9;   // continuous modes
        if (cont && !c->converting) { c->converting = true; c->next_conv = now + ina_period(c); }
        if (!cont) c->converting = false;
        if (c->converting)
            while (now >= c->next_conv) { c->flags |= 0x0002; c->next_conv += ina_period(c); }
        if (c->converting) {
            double x[2] = {c->shunt_uv, c->peak_uv};
            for (int j = 0; j < 2; j++) {
                if (j == 1 && x[1] == 0) continue;
                int32_t s = (int32_t)lround(x[j] / 5.0);
                if (s > (int16_t)c->sovl) c->flags |= 0x0040;
                if (s < (int16_t)c->suvl) c->flags |= 0x0020;
            }
        }
        c->peak_uv = 0;
        if ((c->diag_ctl & 0x8000) ? (c->flags & 0x0060) : ((c->flags & 0x0060) != 0)) alert = true;
    }
    pins[22] = !alert;               // open drain, pulled up
}

uint i2c_init(i2c_inst_t *i, uint baud) { (void)i; ina_i2c_baud = baud; return baud; }

static void ina_write_reg(int k, uint8_t r, uint16_t v) {
    ina_t *c = &ina[k];
    switch (r) {
    case 0x00:
        if (v & 0x8000) { ina_reset(c); c->setups++; }
        else c->config = v;
        break;
    case 0x01: c->adc_config = v; c->converting = false; break;   // a new setting restarts
    case 0x02: c->shunt_cal = v & 0x7FFF; break;
    case 0x0B: c->diag_ctl = v & 0xF000; break;
    case 0x0C: c->sovl = v; break;
    case 0x0D: c->suvl = v; break;
    default: break;
    }
}

int i2c_write_timeout_us(i2c_inst_t *i, uint8_t addr, const uint8_t *src, size_t len, bool nostop, uint t) {
    (void)i; (void)nostop; (void)t;
    int k = ina_index(addr);
    if (k < 0 || !ina[k].present || len < 1) return PICO_ERROR_GENERIC;
    ina[k].ptr = src[0];
    if (len == 3) { ina_write_reg(k, src[0], (uint16_t)(src[1] << 8 | src[2])); ina[k].writes++; }
    return (int)len;
}

int i2c_read_timeout_us(i2c_inst_t *i, uint8_t addr, uint8_t *dst, size_t len, bool nostop, uint t) {
    (void)i; (void)nostop; (void)t;
    int k = ina_index(addr);
    if (k < 0 || !ina[k].present) return PICO_ERROR_GENERIC;
    ina_tick();
    ina_t *c = &ina[k];
    uint32_t v = 0;
    int n = 2;
    switch (c->ptr) {
    case 0x00: v = c->config; break;
    case 0x01: v = c->adc_config; break;
    case 0x02: v = c->shunt_cal; break;
    case 0x04: v = ((uint32_t)ina_code(c->shunt_uv, 0.3125) & 0xFFFFFu) << 4; n = 3; break;
    case 0x05: v = ((uint32_t)ina_code(c->bus_v, 195.3125e-6) & 0xFFFFFu) << 4; n = 3; break;
    case 0x0B:
        v = c->diag_ctl | c->flags;
        if (c->diag_ctl & 0x8000) c->flags &= 0x0001;   // latched flags clear on read
        else c->flags &= (uint16_t)~0x0002;
        break;
    case 0x0C: v = c->sovl; break;
    case 0x0D: v = c->suvl; break;
    case 0x3E: v = c->manuf; break;
    case 0x3F: v = c->device; break;
    default: v = 0; break;
    }
    for (size_t j = 0; j < len; j++) dst[j] = (uint8_t)(j < (size_t)n ? v >> (8 * (n - 1 - (int)j)) : 0);
    c->reads++;
    return (int)len;
}

int i2c_write_blocking(i2c_inst_t *i, uint8_t a, const uint8_t *s, size_t n, bool ns) {
    return i2c_write_timeout_us(i, a, s, n, ns, 0);
}
int i2c_read_blocking(i2c_inst_t *i, uint8_t a, uint8_t *d, size_t n, bool ns) {
    return i2c_read_timeout_us(i, a, d, n, ns, 0);
}
