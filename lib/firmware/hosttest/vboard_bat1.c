// Virtual bat1: the real firmware, its RS485 port on TCP (default 5025).
// Emulated MCP3421 and ADC, and a simulated battery that repeats a 3-minute
// cycle: 60 s discharging at 15 A, 60 s charging at 20 A, 60 s resting.
// NTC1 reads 25 C, NTC2 18 C.
#define main fw_main
#include "main.c"
#undef main
#define send mb_rtu_send
#include "modbus_rtu.c"
#undef send
#include "vboard_bus.c"
#include <math.h>

i2c_inst_t *stub_i2c0;
static unsigned vb_adc_ch;
static uint64_t vb_last_conv;          // time of the newest MCP3421 result
static uint64_t vb_read_conv;          // the result the firmware already read
static double vb_amps(void) {
    double t = fmod(T_us / 1e6, 180.0);
    return t < 60 ? -15.0 : t < 120 ? 20.0 : 0.0;
}
void gpio_put(uint p, bool v) { pins[p] = v; }
void gpio_set_function(uint p, int f) { (void)p; (void)f; }
uint64_t time_us_64(void) { return T_us; }
uint i2c_init(i2c_inst_t *i, uint b) { (void)i; return b; }
int i2c_write_timeout_us(i2c_inst_t *i, uint8_t a, const uint8_t *s, size_t n, bool ns, uint t) {
    (void)i; (void)s; (void)ns; (void)t;
    return a == 0x68 ? (int)n : -1;
}
int i2c_read_timeout_us(i2c_inst_t *i, uint8_t a, uint8_t *d, size_t n, bool ns, uint t) {
    (void)i; (void)ns; (void)t;
    if (a != 0x68) return -1;
    uint64_t conv = T_us / 266667 * 266667;              // 3.75 results a second
    bool fresh = conv != vb_read_conv;
    vb_last_conv = conv;
    double uv = vb_amps() * 375.0;                      // 0.375 milliohm shunt, + = charging
    int32_t code = (int32_t)lround(uv * MCP_FRONT_GAIN / 1.953125);   // through R11 / R12
    uint32_t c = (uint32_t)code & 0x3FFFFu;
    if (code < 0) c |= 0xFC0000u;                       // sign-extended into the top byte
    uint8_t out[4] = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, (uint8_t)(fresh ? 0x1F : 0x9F)};
    for (size_t k = 0; k < n && k < 4; k++) d[k] = out[k];
    if (fresh && n >= 4) vb_read_conv = conv;
    return (int)n;
}
int i2c_write_blocking(i2c_inst_t *i, uint8_t a, const uint8_t *s, size_t n, bool ns) { return i2c_write_timeout_us(i, a, s, n, ns, 0); }
int i2c_read_blocking(i2c_inst_t *i, uint8_t a, uint8_t *d, size_t n, bool ns) { return i2c_read_timeout_us(i, a, d, n, ns, 0); }
void adc_init(void) {}
void adc_gpio_init(unsigned g) { (void)g; }
void adc_select_input(unsigned c) { vb_adc_ch = c; }
static uint16_t ntc_counts(double celsius) {
    double r = 10000.0 * exp(3950.0 * (1.0 / (celsius + 273.15) - 1.0 / 298.15));
    return (uint16_t)lround(4095.0 * r / (r + 10000.0));
}
uint16_t adc_read(void) {
    switch (vb_adc_ch) {
    case 0: {                                           // 13.2 V resting, sags/rises with current
        double v = 13.2 + vb_amps() * 0.01;
        return (uint16_t)lround(v / 5.7 / 3.3 * 4095.0);
    }
    case 1: return ntc_counts(25.0);
    default: return ntc_counts(18.0);
    }
}
static void vb_board_tick(void) {}
int main(int argc, char **argv) {
    vb_start(argc > 1 ? atoi(argv[1]) : 5025);
    return fw_main();
}
