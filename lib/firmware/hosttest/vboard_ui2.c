// Virtual ui2: the real firmware, its RS485 port on TCP (default 5023).
// The MCP23017 is emulated; the LCDs and backlights are write-only, so their
// pin wiggles go nowhere. Simulated inputs so the app has something to show:
// button 1 is pressed for 0.3 s every 8 s, button 8 (on GP12) every 11 s,
// encoder 1 steps up one detent a second, encoder 2 down every 2 s.
#define main fw_main
#include "main.c"
#undef main
#define send mb_rtu_send
#include "modbus_rtu.c"
#undef send
#include "vboard_bus.c"

i2c_inst_t i2c0_inst, i2c1_inst;
static uint8_t vb_reg[0x16] = {[0x00] = 0xFF, [0x01] = 0xFF};
static uint8_t vb_ptr, vb_portb = 0x7F;     // buttons released (pulled up)
static gpio_irq_callback_t enc_cb;

void gpio_put(uint p, bool v) { pins[p] = v; }
void gpio_set_function(uint g, gpio_function_t f) { (void)g; (void)f; }
void gpio_set_slew_rate(uint g, enum gpio_slew_rate s) { (void)g; (void)s; }
void gpio_set_drive_strength(uint g, enum gpio_drive_strength d) { (void)g; (void)d; }
void gpio_set_irq_enabled_with_callback(uint g, uint32_t m, bool e, gpio_irq_callback_t cb) { (void)g; (void)m; (void)e; enc_cb = cb; }
void gpio_set_irq_enabled(uint g, uint32_t m, bool e) { (void)g; (void)m; (void)e; }
void busy_wait_us(uint64_t u) { (void)u; }
void sleep_ms(uint32_t m) { (void)m; }
uint pwm_gpio_to_slice_num(uint g) { return (g >> 1) & 7; }
uint pwm_gpio_to_channel(uint g) { return g & 1; }
void pwm_set_clkdiv(uint s, float d) { (void)s; (void)d; }
void pwm_set_wrap(uint s, uint16_t w) { (void)s; (void)w; }
void pwm_set_gpio_level(uint g, uint16_t l) { (void)g; (void)l; }
void pwm_set_enabled(uint s, bool e) { (void)s; (void)e; }
uint i2c_init(i2c_inst_t *i, uint b) { (void)i; return b; }
int i2c_write_timeout_us(i2c_inst_t *i, uint8_t a, const uint8_t *s, size_t n, bool ns, uint t) {
    (void)i; (void)ns; (void)t;
    if (a != 0x20 || !n) return PICO_ERROR_GENERIC;
    vb_ptr = s[0];
    for (size_t k = 1; k < n && vb_ptr < sizeof vb_reg; k++) vb_reg[vb_ptr++] = s[k];
    return (int)n;
}
int i2c_read_timeout_us(i2c_inst_t *i, uint8_t a, uint8_t *d, size_t n, bool ns, uint t) {
    (void)i; (void)ns; (void)t;
    if (a != 0x20) return PICO_ERROR_GENERIC;
    for (size_t k = 0; k < n; k++, vb_ptr++) d[k] = vb_ptr == 0x13 ? vb_portb : vb_reg[vb_ptr % sizeof vb_reg];
    return (int)n;
}
int i2c_write_blocking(i2c_inst_t *i, uint8_t a, const uint8_t *s, size_t n, bool ns) { return i2c_write_timeout_us(i, a, s, n, ns, 0); }
int i2c_read_blocking(i2c_inst_t *i, uint8_t a, uint8_t *d, size_t n, bool ns) { return i2c_read_timeout_us(i, a, d, n, ns, 0); }

static const uint8_t GRAY[4] = {0, 2, 3, 1};      // A,B as bits (A = 2, B = 1); A leads = +1
static int enc_phase[2];
static uint32_t enc_last_ms[2];
static void enc_step(int e, int dir) {
    enc_phase[e] = (enc_phase[e] + dir + 4) & 3;
    uint8_t s = GRAY[enc_phase[e]];
    bool a = s & 2, b = s & 1;
    uint pa = ENC_A[e], pb = ENC_B[e];
    if (pins[pa] != a) { pins[pa] = a; if (enc_cb) enc_cb(pa, 0); }
    if (pins[pb] != b) { pins[pb] = b; if (enc_cb) enc_cb(pb, 0); }
}
static bool started;
static void vb_board_tick(void) {
    uint32_t ms = (uint32_t)(T_us / 1000);
    if (!started) {                                // switches and button 8 released, encoders at rest
        started = true;
        pins[BTN8_PIN] = pins[ENC_SW[0]] = pins[ENC_SW[1]] = 1;
        pins[ENC_A[0]] = pins[ENC_B[0]] = pins[ENC_A[1]] = pins[ENC_B[1]] = 0;
    }
    vb_portb = (ms % 8000) < 300 ? 0x3F : 0x7F;    // button 1 (GPB6, as wired) low = pressed
    pins[BTN8_PIN] = !((ms % 11000) < 300);
    // one detent = 4 edges, spread over 40 ms
    if (ms - enc_last_ms[0] >= 10 && (ms % 1000) < 40) { enc_last_ms[0] = ms; enc_step(0, +1); }
    if (ms - enc_last_ms[1] >= 10 && (ms % 2000) < 40) { enc_last_ms[1] = ms; enc_step(1, -1); }
}
int main(int argc, char **argv) {
    vb_start(argc > 1 ? atoi(argv[1]) : 5023);
    return fw_main();
}
