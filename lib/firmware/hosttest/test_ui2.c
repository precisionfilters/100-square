// Host test: ui2 firmware 2.0. The real main.c runs against emulated parts:
//   - one HD44780 decoded from the GPIO writes (nibbles latched on E falling
//     edges, 8-/4-bit modes, DDRAM, busy times checked); the 74AHCT541 in
//     between only shifts levels, so the pins are the display's inputs,
//   - an MCP23017 on I2C1 (registers, port B button levels),
//   - the PWM slice of the backlight, the encoder GPIO interrupts, the flash.
// Time only moves when the test (or a busy wait / I2C transfer) moves it.
#include <ctype.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// capture what the firmware prints on USB (and still show it)
static char usb_out[8192];
static int usb_out_n;
static int test_printf(const char *fmt, ...) {
    va_list ap;
    int room = (int)sizeof usb_out - usb_out_n;
    va_start(ap, fmt);
    int n = vsnprintf(usb_out + usb_out_n, (size_t)room, fmt, ap);
    va_end(ap);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    if (n > 0) usb_out_n += n < room ? n : room - 1;
    return n;
}

#define printf test_printf
#define main fw_main
#include "main.c"
#undef main
#undef printf
#include "modbus_rtu.c"
#include "sim_bus.c"

// ---- GPIO extras, timer ---------------------------------------------------------
static int pin_func[30], pin_slew[30], pin_drive[30];
static gpio_irq_callback_t gpio_cb;
static uint32_t irq_mask[30];
void gpio_set_function(uint g, gpio_function_t f) { pin_func[g] = f; }
void gpio_set_slew_rate(uint g, enum gpio_slew_rate s) { pin_slew[g] = s; }
void gpio_set_drive_strength(uint g, enum gpio_drive_strength d) { pin_drive[g] = d; }
void gpio_set_irq_enabled(uint g, uint32_t m, bool e) {
    if (e) irq_mask[g] |= m;
    else irq_mask[g] &= ~m;
}
void gpio_set_irq_enabled_with_callback(uint g, uint32_t m, bool e, gpio_irq_callback_t cb) {
    gpio_cb = cb;
    gpio_set_irq_enabled(g, m, e);
}
void busy_wait_us(uint64_t u) { T_us += (uint32_t)u; }
void sleep_ms(uint32_t ms) { T_us += ms * 1000u; }

// An outside level change on an input pin (fires the GPIO interrupt if enabled).
static void pin_set(uint p, bool v) {
    if (pins[p] == v) return;
    pins[p] = v;
    uint32_t ev = v ? GPIO_IRQ_EDGE_RISE : GPIO_IRQ_EDGE_FALL;
    if (gpio_cb && (irq_mask[p] & ev)) gpio_cb(p, ev);
}

// ---- HD44780 emulation -----------------------------------------------------------------
typedef struct {
    bool four_bit, have_high, high_rs, display_on, two_line;
    uint8_t high, addr, entry;
    uint8_t ddram[128];
    uint32_t busy_until, e_rise, first_us;
    int n_nibbles, n_cmd, n_data, n_addr, n_clear, func8;
    int timing_errors, short_e, rs_split;
} emu_lcd_t;
static emu_lcd_t elcd;
static int bus_moved_under_e;

static void emu_lcd_power(emu_lcd_t *l) {         // power-on: 8-bit mode, junk on screen
    memset(l, 0, sizeof *l);
    memset(l->ddram, '#', sizeof l->ddram);
    l->busy_until = T_us + 40000;                  // not before 40 ms after power
}

static void emu_exec(emu_lcd_t *l, bool rs, uint8_t b, bool eight_bit) {
    uint32_t busy = 37;
    if (rs) {
        l->ddram[l->addr] = b;
        l->n_data++;
        l->addr = l->addr == 0x27 ? 0x40 : l->addr == 0x67 ? 0x00 : (uint8_t)(l->addr + 1);
    } else {
        l->n_cmd++;
        if (b & 0x80) { l->addr = b & 0x7F; l->n_addr++; }
        else if (b & 0x40) {}
        else if (b & 0x20) {
            if (eight_bit) busy = l->func8++ == 0 ? 4100 : 100;
            l->four_bit = !(b & 0x10);
            l->two_line = (b & 0x08) != 0;
        }
        else if (b & 0x10) {}
        else if (b & 0x08) l->display_on = (b & 0x04) != 0;
        else if (b & 0x04) l->entry = b;
        else if (b & 0x02) { l->addr = 0; busy = 1520; }
        else if (b & 0x01) { memset(l->ddram, ' ', sizeof l->ddram); l->addr = 0; l->n_clear++; busy = 1520; }
    }
    l->busy_until = T_us + busy;
}

static void emu_strobe(void) {                     // falling edge of E
    emu_lcd_t *l = &elcd;
    uint8_t nib = (uint8_t)(pins[LCD_DATA[0]] | pins[LCD_DATA[1]] << 1 | pins[LCD_DATA[2]] << 2 | pins[LCD_DATA[3]] << 3);
    bool rs = pins[LCD_RS];
    if (!l->n_nibbles) l->first_us = T_us;
    l->n_nibbles++;
    if (T_us - l->e_rise < 1) l->short_e++;
    bool start = !l->four_bit || !l->have_high;
    if (start && (int32_t)(T_us - l->busy_until) < 0) l->timing_errors++;
    if (!l->four_bit) {
        emu_exec(l, rs, (uint8_t)(nib << 4 | 0x0F), true);   // DB0-3 float high
    } else if (!l->have_high) {
        l->high = nib;
        l->high_rs = rs;
        l->have_high = true;
    } else {
        l->have_high = false;
        if (rs != l->high_rs) l->rs_split++;
        emu_exec(l, rs, (uint8_t)(l->high << 4 | nib), false);
    }
}

void gpio_put(uint p, bool v) {
    bool old = pins[p];
    pins[p] = v;
    if (p == LCD_E) {
        if (v && !old) elcd.e_rise = T_us;
        if (!v && old) emu_strobe();
    }
    if ((p == LCD_RS || p == LCD_DATA[0] || p == LCD_DATA[1] || p == LCD_DATA[2] || p == LCD_DATA[3]) && v != old && pins[LCD_E])
        bus_moved_under_e++;
}

// The glass the test has plugged in: row start addresses and width.
static uint8_t ROWA[4] = {0x00, 0x40, 0x14, 0x54};
static int GLASS_COLS = 20, GLASS_ROWS = 4;
static void glass(int cols, int rows) {
    GLASS_COLS = cols;
    GLASS_ROWS = rows;
    ROWA[2] = (uint8_t)cols;
    ROWA[3] = (uint8_t)(0x40 + cols);
}
static void lcd_row(int r, char *out) {
    for (int c = 0; c < GLASS_COLS; c++) out[c] = (char)elcd.ddram[ROWA[r] + c];
    out[GLASS_COLS] = 0;
}
static bool row_is(int r, const char *s) {
    char got[21], want[21];
    lcd_row(r, got);
    snprintf(want, sizeof want, "%-*.*s", GLASS_COLS, GLASS_COLS, s);
    if (strcmp(got, want)) printf("    row %d: [%s], want [%s]\n", r + 1, got, want);
    return strcmp(got, want) == 0;
}
static void show_lcd(void) {
    for (int r = 0; r < GLASS_ROWS; r++) {
        char b[21];
        lcd_row(r, b);
        printf("    LCD |%s|\n", b);
    }
}
static void lcd_stats(void) {
    printf("    LCD: %d nibbles, %d commands, %d chars, timing errors %d, short E %d, split RS %d\n",
           elcd.n_nibbles, elcd.n_cmd, elcd.n_data, elcd.timing_errors, elcd.short_e, elcd.rs_split);
    check(elcd.timing_errors == 0 && elcd.short_e == 0 && elcd.rs_split == 0,
          "no command before the display was ready, E >= 1 us, RS steady per byte");
}

// ---- MCP23017 emulation on I2C1 ---------------------------------------------------
i2c_inst_t i2c0_inst, i2c1_inst;
// The board's wiring (build_ui2.py): LEDc on GPA(8-c), button k on GPB(7-k).
// mcp_in_b is by button (bit 0 = button 1, 1 = released); leds_out() is by LED
// (bit 0 = LED1). The emulation maps them onto the chip's pins.
static uint8_t mcp[0x16], mcp_ptr, mcp_in_b = 0xFF;
static uint8_t t_rev8(uint8_t v) {
    uint8_t r = 0;
    for (int i = 0; i < 8; i++) if (v & (1u << i)) r |= (uint8_t)(0x80u >> i);
    return r;
}
static uint8_t gpb_pins(void) { return (uint8_t)(0x80u | (t_rev8(mcp_in_b) >> 1)); }
static bool mcp_present = true;
static uint i2c_hz;
static int i2c_wrong_bus;

static void mcp_por(void) {
    memset(mcp, 0, sizeof mcp);
    mcp[0x00] = mcp[0x01] = 0xFF;                      // IODIRA/B: inputs
    mcp_ptr = 0;
}
static uint8_t mcp_rd(uint8_t r) {
    if (r == 0x12) return (uint8_t)(mcp[0x14] & ~mcp[0x00]);
    if (r == 0x13) return (uint8_t)((gpb_pins() & mcp[0x01]) | (mcp[0x15] & ~mcp[0x01]));
    return r < sizeof mcp ? mcp[r] : 0;
}
static void mcp_wr(uint8_t r, uint8_t v) {
    if (r == 0x12 || r == 0x13) r = (uint8_t)(r + 2);  // GPIO writes go to OLAT
    if (r < sizeof mcp) mcp[r] = v;
}
static uint8_t gpa_out(void) { return (uint8_t)(mcp[0x14] & ~mcp[0x00]); }
static uint8_t leds_out(void) { return t_rev8(gpa_out()); }

uint i2c_init(i2c_inst_t *i, uint hz) {
    if (i == i2c1) i2c_hz = hz;
    return hz;
}
static bool i2c_target(i2c_inst_t *i, uint8_t a, size_t n) {
    T_us += (uint32_t)((n + 1) * 9u * 1000000u / 400000u);   // bytes on the wire at 400 kHz
    if (i != i2c1) i2c_wrong_bus++;
    return i == i2c1 && a == 0x20 && mcp_present;
}
int i2c_write_timeout_us(i2c_inst_t *i, uint8_t a, const uint8_t *s, size_t n, bool nostop, uint to) {
    (void)nostop; (void)to;
    if (!i2c_target(i, a, n)) return PICO_ERROR_GENERIC;
    if (n) mcp_ptr = s[0];
    for (size_t k = 1; k < n; k++) mcp_wr(mcp_ptr++, s[k]);
    return (int)n;
}
int i2c_read_timeout_us(i2c_inst_t *i, uint8_t a, uint8_t *d, size_t n, bool nostop, uint to) {
    (void)nostop; (void)to;
    if (!i2c_target(i, a, n)) return PICO_ERROR_GENERIC;
    for (size_t k = 0; k < n; k++) d[k] = mcp_rd(mcp_ptr++);
    return (int)n;
}
int i2c_write_blocking(i2c_inst_t *i, uint8_t a, const uint8_t *s, size_t n, bool ns) { return i2c_write_timeout_us(i, a, s, n, ns, 0); }
int i2c_read_blocking(i2c_inst_t *i, uint8_t a, uint8_t *d, size_t n, bool ns) { return i2c_read_timeout_us(i, a, d, n, ns, 0); }

// ---- PWM emulation ---------------------------------------------------------------------
static float pwm_div[8];
static uint16_t pwm_wrap[8], pwm_level[30];
static bool pwm_en[8];
uint pwm_gpio_to_slice_num(uint g) { return (g >> 1) & 7u; }
uint pwm_gpio_to_channel(uint g) { return g & 1u; }
void pwm_set_clkdiv(uint s, float d) { pwm_div[s] = d; }
void pwm_set_wrap(uint s, uint16_t w) { pwm_wrap[s] = w; }
void pwm_set_gpio_level(uint g, uint16_t l) { pwm_level[g] = l; }
void pwm_set_enabled(uint s, bool e) { pwm_en[s] = e; }
static int duty(uint g) {                           // % of the time the pin is high
    uint s = pwm_gpio_to_slice_num(g);
    if (!pwm_en[s] || pin_func[g] != GPIO_FUNC_PWM) return -1;
    uint32_t top = pwm_wrap[s] + 1u, lv = pwm_level[g] > top ? top : pwm_level[g];
    return (int)(lv * 100u / top);
}

// ---- helpers -------------------------------------------------------------------------
static uint32_t max_loop_us;
static void run_us(uint32_t us) {
    uint32_t end = T_us + us;
    while ((int32_t)(T_us - end) < 0) {
        uint32_t t0 = T_us;
        loop_once();
        if (T_us - t0 > max_loop_us) max_loop_us = T_us - t0;
        T_us += 20;
    }
}
#define RUN_MS(ms) run_us((uint32_t)(ms) * 1000u)

static void xbus(const char *label, const uint8_t *r, int n) {
    rq_h = rq_t = 0;                                // sim_bus's queue never rewinds by itself
    bus(label, r, n);
}
static int exc(void) { return (tx_n == 5 && (txcap[1] & 0x80)) ? txcap[2] : 0; }
static uint16_t rreg(int i) { return (uint16_t)(txcap[3 + 2 * i] << 8 | txcap[4 + 2 * i]); }

static void mb_read(uint8_t fc, uint16_t start, uint16_t n) {
    char l[64];
    snprintf(l, sizeof l, "FC%u read %u+%u", fc, start, n);
    uint8_t r[] = {1, fc, (uint8_t)(start >> 8), (uint8_t)start, (uint8_t)(n >> 8), (uint8_t)n};
    xbus(l, r, 6);
}
static uint16_t hr(uint16_t a) { mb_read(3, a, 1); return rreg(0); }
static uint16_t ir(uint16_t a) { mb_read(4, a, 1); return rreg(0); }
static int wr(uint16_t a, uint16_t v) {              // FC6; 0 = echoed, else exception
    char l[64];
    snprintf(l, sizeof l, "FC6 HR%u = %u", a, v);
    uint8_t r[] = {1, 6, (uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(v >> 8), (uint8_t)v};
    xbus(l, r, 6);
    if (tx_n == 8 && memcmp(txcap, r, 6) == 0) return 0;
    return exc() ? exc() : -1;
}
static int wr_regs(uint16_t start, const uint16_t *v, int n) {   // FC16
    uint8_t r[300];
    int k = 0;
    r[k++] = 1; r[k++] = 16; r[k++] = (uint8_t)(start >> 8); r[k++] = (uint8_t)start;
    r[k++] = 0; r[k++] = (uint8_t)n; r[k++] = (uint8_t)(2 * n);
    for (int i = 0; i < n; i++) { r[k++] = (uint8_t)(v[i] >> 8); r[k++] = (uint8_t)v[i]; }
    char l[64];
    snprintf(l, sizeof l, "FC16 HR%u..%u", start, start + n - 1);
    xbus(l, r, k);
    if (tx_n == 8 && memcmp(txcap, r, 6) == 0) return 0;
    return exc() ? exc() : -1;
}
static int wr_text(uint16_t start, const char *s, int lines) {   // lines x 20 chars, padded
    uint16_t v[80];
    char buf[81];
    snprintf(buf, sizeof buf, "%-*s", lines * 20, s);
    for (int i = 0; i < lines * 10; i++) v[i] = (uint16_t)((uint8_t)buf[2 * i] << 8 | (uint8_t)buf[2 * i + 1]);
    return wr_regs(start, v, lines * 10);
}

static void enc_step(int e, int dir) {              // one quadrature edge
    uint a = ENC_A[e], b = ENC_B[e];
    bool A = pins[a], B = pins[b];
    if ((dir > 0) == (A == B)) pin_set(a, !A);
    else pin_set(b, !B);
    T_us += 150;
}
static void enc_steps(int e, int n) { for (int i = 0; i < abs(n); i++) enc_step(e, n > 0 ? 1 : -1); }

static void usb_says(const char *cmd, const char *want) {
    usb_out_n = 0;
    usb_out[0] = 0;
    usb(cmd);
    char l[128];
    snprintf(l, sizeof l, "USB \"%s\" -> \"%s\"", cmd, want);
    check(strncmp(usb_out, want, strlen(want)) == 0, l);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(stub_flash, 0xFF, sizeof stub_flash);
    for (int i = 0; i < 30; i++) { pin_slew[i] = GPIO_SLEW_RATE_FAST; pin_drive[i] = GPIO_DRIVE_STRENGTH_4MA; }
    mcp_por();
    emu_lcd_power(&elcd);

    // ================= start-up =================
    printf("-- start-up\n");
    fw_setup();
    // the sim's gpio_init leaves pins low; the board's pull-ups hold them high
    for (int e = 0; e < 2; e++) {             // both lines at once: an invalid jump, no count
        pins[ENC_A[e]] = pins[ENC_B[e]] = 1;
        gpio_cb(ENC_A[e], GPIO_IRQ_EDGE_RISE);
    }
    check(enc_state[0] == 3 && enc_state[1] == 3 && enc_pos[0] == 0 && enc_acc[0] == 0 && enc_acc[1] == 0,
          "encoders at rest (11), position 0");
    pins[ENC_SW[0]] = pins[ENC_SW[1]] = pins[BTN8_PIN] = pins[MCP_INT_PIN] = 1;
    check(mb_count(MB_COILS) == 8 && mb_count(MB_DISCRETE) == 10 && mb_count(MB_HOLDING) == 50 &&
          mb_count(MB_INPUT) == 14, "counts: 8 coils, 10 inputs, 50 holding, 14 input regs");
    check(i2c_hz == 400000 && pin_func[14] == GPIO_FUNC_I2C && pin_func[15] == GPIO_FUNC_I2C, "I2C1 on GP14/15 at 400 kHz");
    check(mcp[0x00] == 0x00 && mcp[0x01] == 0x7F, "MCP IODIRA = 00 (LEDs out), IODIRB = 7F (GPB7 output)");
    check(mcp[0x14] == 0 && (mcp[0x15] & 0x80) == 0, "LEDs off, GPB7 driven low");
    check(mcp_ok, "MCP23017 answering");
    {   bool ok = true;
        uint lp[] = {2, 3, 4, 5, 6, 7};
        for (int i = 0; i < 6; i++)
            ok = ok && pin_slew[lp[i]] == GPIO_SLEW_RATE_SLOW && pin_drive[lp[i]] == GPIO_DRIVE_STRENGTH_2MA;
        check(ok, "LCD pins GP2-GP7: slow slew, 2 mA");
        check(LCD_RS == 7 && LCD_E == 6 && LCD_DATA[0] == 5 && LCD_DATA[1] == 4 && LCD_DATA[2] == 3 && LCD_DATA[3] == 2,
              "LCD RS GP7, E GP6, D4-D7 GP5-GP2 (the v2 board's U6 inputs)"); }
    {   uint s = pwm_gpio_to_slice_num(10);
        float hz = 125e6f / pwm_div[s] / (float)(pwm_wrap[s] + 1);
        printf("    backlight PWM: slice %u, div %.2f, wrap %u -> %.0f Hz\n", s, pwm_div[s], pwm_wrap[s], hz);
        check(s == 5 && pwm_en[s], "GP10 on PWM slice 5, enabled");
        check(hz >= 1000 && hz <= 2000, "backlight PWM 1-2 kHz");
        check(duty(10) == 40, "backlight at the default 40 %");
        check(pin_func[11] != GPIO_FUNC_PWM, "GP11 (spare on v2) left alone"); }
    check(gpio_cb && (irq_mask[27] & 0xC) == 0xC && (irq_mask[26] & 0xC) == 0xC && (irq_mask[21] & 0xC) == 0xC &&
          (irq_mask[20] & 0xC) == 0xC && !irq_mask[22] && !irq_mask[19], "edge IRQs on encoder A/B (GP27, 26, 21, 20), not the switches");

    run_us(39000 - T_us);
    check(elcd.n_nibbles == 0, "nothing sent to the LCD in the first 39 ms");
    RUN_MS(61);
    {   emu_lcd_t *l = &elcd;
        printf("    LCD: first E at %.1f ms, %d nibbles, %d data\n", l->first_us / 1000.0, l->n_nibbles, l->n_data);
        check(l->first_us >= 40000, "first command >= 40 ms after power-up");
        check(l->four_bit && l->two_line && l->display_on && l->entry == 0x06 && l->n_clear == 1,
              "init: 4-bit, 2 lines, display on, entry 06, cleared"); }
    show_lcd();
    check(row_is(0, "100-square UI2") && row_is(1, "Modbus addr 1") &&
          row_is(2, "fw 2.0  LCD 20x4") && row_is(3, "no master yet"), "start-up screen (fits 16 columns)");
    usb_says("M 7", "OK");
    RUN_MS(20);
    check(row_is(1, "Modbus addr 7"), "start-up screen follows an address change");
    usb_says("M 1", "OK");
    RUN_MS(20);
    check(row_is(1, "Modbus addr 1"), "back to address 1");
    max_loop_us = 0;

    // ================= Modbus: tables, ranges, exceptions =================
    printf("-- Modbus map\n");
    mb_read(4, 100, 4);
    check(tx_n == 13 && rreg(0) == 0x0200 && rreg(3) == MB_BOARD_UI2, "IR100 version 0x0200, IR103 board type 3");
    mb_read(4, 0, 14);
    check(tx_n == 5 + 28, "FC4 IR0-13");
    mb_read(4, 0, 15);
    check(exc() == 2, "FC4 IR0-14: exception 02");
    mb_read(3, 0, 50);
    check(tx_n == 5 + 100, "FC3 HR0-49 in one read");
    check(rreg(1) == 40 && rreg(2) == 0 && rreg(3) == 120 && rreg(4) == 0 && rreg(5) == 4 && rreg(6) == 20 && rreg(7) == 0,
          "defaults: 40 (0) 120 0 4 20 0");
    check(rreg(10) == 0x2020 && rreg(49) == 0x2020, "text registers read spaces before any write");
    mb_read(3, 49, 2);
    check(exc() == 2, "FC3 HR49-50: exception 02");
    mb_read(3, 100, 2);
    check(tx_n == 9 && rreg(0) == 1 && rreg(1) == 192, "HR100-101: address 1, 19200");
    mb_read(1, 0, 8);
    check(tx_n == 6 && txcap[3] == 0, "FC1 coils 0-7");
    mb_read(1, 0, 9);
    check(exc() == 2, "FC1 coils 0-8: exception 02");
    mb_read(2, 0, 10);
    check(tx_n == 7 && txcap[3] == 0 && txcap[4] == 0, "FC2 inputs 0-9, nothing pressed");
    mb_read(2, 0, 11);
    check(exc() == 2, "FC2 inputs 0-10: exception 02");
    check(wr(2, 500) == 0 && hr(2) == 0, "HR2 reserved (was backlight 2): write accepted, reads 0");
    check(wr(8, 5) == 0 && wr(9, 5) == 0, "HR8-9 reserved: writes accepted");
    mb_read(3, 8, 2);
    check(rreg(0) == 0 && rreg(1) == 0, "HR8-9 read 0");
    check(wr(50, 1) == 2, "FC6 HR50: exception 02");
    check(wr(1, 101) == 3 && wr(4, 101) == 3, "levels above 100: exception 03");
    check(wr(7, 4) == 3, "display size 4: exception 03");
    check(wr(5, 0) == 3 && wr(5, 5) == 3, "edges per detent 0 / 5: exception 03");
    check(wr(6, 1001) == 3, "debounce 1001: exception 03");
    check(wr(0, 0x100) == 3, "HR0 = 0x100: exception 03");
    {   uint16_t v[] = {0x2020, 0x2020};
        check(wr_regs(48, v, 2) == 0, "FC16 HR48-49 (last two) accepted"); }
    {   uint16_t v[] = {0, 0, 0};
        check(wr_regs(48, v, 3) == 2, "FC16 HR48-50: exception 02"); }
    {   uint8_t r[] = {1, 5, 0, 8, 0xFF, 0};
        xbus("FC5 coil 8", r, 6);
        check(exc() == 2, "FC5 coil 8: exception 02"); }

    // ================= LEDs via the MCP23017 =================
    printf("-- LEDs\n");
    {   uint8_t r[] = {1, 5, 0, 0, 0xFF, 0};
        xbus("FC5 coil 0 (LED1) on", r, 6);
        RUN_MS(3);
        check(leds_out() == 0x01 && gpa_out() == 0x80, "LED1 on: GPA7 (OLATA 80), the pin the board wires to LED1"); }
    {   uint8_t r[] = {1, 15, 0, 0, 0, 8, 1, 0xA5};
        xbus("FC15 coils 0-7 = A5", r, 8);
        RUN_MS(3);
        check(leds_out() == 0xA5, "OLATA A5"); }
    mb_read(1, 0, 8);
    check(tx_n == 6 && txcap[3] == 0xA5, "FC1 reads A5");
    check(wr(0, 0x3C) == 0 && hr(0) == 0x3C, "HR0 = 3C");
    RUN_MS(3);
    check(leds_out() == 0x3C, "OLATA 3C");
    {   uint8_t r[] = {1, 5, 0, 2, 0, 0};
        xbus("FC5 coil 2 off", r, 6);
        RUN_MS(3);
        check(leds_out() == 0x38 && hr(0) == 0x38, "LED3 off -> 38"); }
    mcp_por();                                        // the chip resets on its own
    check(leds_out() == 0, "(MCP23017 reset: LEDs dark)");
    RUN_MS(1100);
    check(leds_out() == 0x38 && mcp[0x01] == 0x7F, "reconfigured within 1 s, LEDs back");
    check((ir(13) & 1) == 1, "IR13 bit 0: MCP answering");

    // ================= buttons =================
    printf("-- buttons\n");
    mcp_in_b = (uint8_t)~0x01;                       // button 1 down
    check(gpb_pins() == 0xBF, "(button 1 pulls GPB6 low, as wired)");
    RUN_MS(12);
    check(!(btn_stable & 1), "button 1: not yet after 12 ms (debounce 20)");
    RUN_MS(12);
    check((btn_stable & 1) && press_count[0] == 1, "button 1 pressed after 24 ms, counted once");
    mb_read(2, 0, 10);
    check(txcap[3] == 0x01 && txcap[4] == 0, "FC2: button 1");
    mcp_in_b = 0xFF;
    RUN_MS(25);
    check(!(btn_stable & 1) && press_count[0] == 1, "released, count still 1");
    for (int i = 0; i < 8; i++) { mcp_in_b ^= 0x02; RUN_MS(4); }   // bounce, ends released
    mcp_in_b = (uint8_t)~0x02;
    RUN_MS(30);
    for (int i = 0; i < 8; i++) { mcp_in_b ^= 0x02; RUN_MS(4); }   // bounce, ends pressed
    RUN_MS(30);
    mcp_in_b = 0xFF;
    RUN_MS(30);
    check(press_count[1] == 1, "bouncing button 2: one press");
    mcp_in_b = (uint8_t)~0x40;                       // button 7, 10 ms only
    RUN_MS(10);
    mcp_in_b = 0xFF;
    RUN_MS(30);
    check(press_count[6] == 0, "10 ms blip on button 7 ignored");
    mcp_in_b = (uint8_t)~0x40;
    pin_set(BTN8_PIN, 0);
    pin_set(ENC_SW[0], 0);
    pin_set(ENC_SW[1], 0);
    RUN_MS(25);
    mb_read(2, 0, 10);
    check(tx_n == 7 && txcap[3] == 0xC0 && txcap[4] == 0x03, "FC2: buttons 7, 8, both switches");
    check(ir(0) == 0x3C0, "IR0 = 3C0");
    pin_set(BTN8_PIN, 1);
    pin_set(ENC_SW[0], 1);
    pin_set(ENC_SW[1], 1);
    mcp_in_b = 0xFF;
    RUN_MS(25);
    check(ir(0) == 0, "all released");
    press_count[2] = 65535;
    mcp_in_b = (uint8_t)~0x04;
    RUN_MS(25);
    mcp_in_b = 0xFF;
    RUN_MS(25);
    mb_read(4, 3, 10);
    printf("    counters:");
    for (int i = 0; i < 10; i++) printf(" %u", rreg(i));
    printf("\n");
    check(rreg(0) == 1 && rreg(1) == 1 && rreg(2) == 0 && rreg(6) == 1 && rreg(7) == 1 && rreg(8) == 1 && rreg(9) == 1,
          "IR3-12 press counters (button 3 wrapped 65535 -> 0)");
    check(wr(6, 0) == 0, "debounce 0");
    mcp_in_b = (uint8_t)~0x08;
    RUN_MS(4);
    check((btn_stable & 8) && press_count[3] == 1, "debounce 0: button 4 within 4 ms");
    mcp_in_b = 0xFF;
    RUN_MS(4);
    check(wr(6, 20) == 0, "debounce back to 20");
    mcp_present = false;                             // chip unplugged / dead
    mcp_in_b = (uint8_t)~0x10;
    RUN_MS(30);
    check((ir(13) & 1) == 0 && !(btn_stable & 0x10), "MCP silent: IR13 bit 0 clear, buttons 1-7 read released");
    check(wr(0, 0x0F) == 0, "LEDs 0F while it is silent");
    mcp_present = true;
    RUN_MS(600);
    check((ir(13) & 1) == 1 && leds_out() == 0x0F, "MCP back within 0.5 s: answering, LEDs 0F");
    check((btn_stable & 0x10) && press_count[4] == 1, "button 5 (held) seen once it answers");
    mcp_in_b = 0xFF;
    RUN_MS(30);

    // ================= encoders =================
    printf("-- encoders\n");
    enc_steps(0, 4);
    check(ir(1) == 1, "encoder 1: 4 edges forward = +1 detent");
    enc_steps(0, 3);
    check(ir(1) == 1, "3 more edges: still 1");
    enc_steps(0, -3);
    check(ir(1) == 1, "and 3 back: still 1 (no jitter count)");
    enc_steps(0, -8);
    check(ir(1) == 0xFFFF, "8 edges back: -1");
    {   uint32_t edges = enc_edges[0];
        uint16_t pos = enc_pos[0];
        bool A = pins[ENC_A[0]], B = pins[ENC_B[0]];
        pins[ENC_A[0]] = !A; pins[ENC_B[0]] = !B;    // both lines jump together
        gpio_cb(ENC_A[0], GPIO_IRQ_EDGE_FALL);
        gpio_cb(ENC_B[0], GPIO_IRQ_EDGE_FALL);       // second IRQ, no further change
        pins[ENC_A[0]] = A; pins[ENC_B[0]] = B;      // and back
        gpio_cb(ENC_B[0], GPIO_IRQ_EDGE_RISE);
        check(enc_edges[0] == edges && enc_pos[0] == pos, "invalid transitions (both lines) ignored");
        enc_steps(0, 4);
        check((int16_t)enc_pos[0] == (int16_t)(pos + 1), "still counts correctly afterwards"); }
    enc_steps(1, -8);
    check(ir(2) == 0xFFFE && ir(1) == 0, "encoder 2: 8 edges back = -2, encoder 1 unchanged");
    check(wr(5, 2) == 0, "edges per detent = 2");
    enc_steps(0, 2);
    check(ir(1) == 1, "2 edges = 1 detent");
    check(wr(5, 1) == 0, "edges per detent = 1");
    enc_steps(0, 3);
    check(ir(1) == 4, "3 edges = 3 detents");
    check(wr(5, 4) == 0, "edges per detent = 4");
    enc_pos[0] = 0x7FFF;
    enc_steps(0, 4);
    check(ir(1) == 0x8000, "position wraps 32767 -> -32768");
    enc_pos[0] = 0;
    for (int i = 0; i < 400; i++) { enc_step(0, 1); T_us -= 140; }   // fast spin: 10 us per edge
    check(ir(1) == 100, "fast spin, 400 edges: +100");
    enc_steps(0, -400);
    check(ir(1) == 0, "and back to 0");
    mb_read(4, 1, 2);
    check(rreg(0) == 0 && rreg(1) == 0xFFFE, "FC4 IR1-2");

    // ================= backlights and idle =================
    printf("-- backlight\n");
    check(wr(1, 100) == 0, "HR1 = 100");
    RUN_MS(2);
    check(duty(10) == 100 && pwm_level[10] > pwm_wrap[5], "backlight full on (level > wrap)");
    check(wr(1, 0) == 0, "HR1 = 0");
    RUN_MS(2);
    check(duty(10) == 0, "backlight off");
    check(wr(1, 60) == 0 && wr(3, 3) == 0 && wr(4, 10) == 0, "60 %, idle after 3 s at 10 %");
    RUN_MS(2900);
    check(duty(10) == 60 && (ir(13) & 2) == 0, "2.9 s: still 60, not idle");
    RUN_MS(200);
    check(duty(10) == 10 && (ir(13) & 2) == 2, "3.1 s: at the idle level, IR13 bit 1");
    mcp_in_b = (uint8_t)~0x01;
    RUN_MS(25);
    mcp_in_b = 0xFF;
    check(duty(10) == 60 && (ir(13) & 2) == 0, "a button press wakes it");
    RUN_MS(3100);
    check(duty(10) == 10, "idle again");
    enc_step(1, 1);
    RUN_MS(1);
    check(duty(10) == 60, "one encoder edge wakes it");
    RUN_MS(3100);
    pin_set(ENC_SW[1], 0);
    RUN_MS(25);
    pin_set(ENC_SW[1], 1);
    check(duty(10) == 60, "an encoder switch wakes it");
    RUN_MS(3100);
    check(duty(10) == 10 && wr(2, 30) == 0, "idle; HR2 (reserved) written");
    RUN_MS(1);
    check(duty(10) == 10, "the reserved register does not wake it");
    check(wr(1, 60) == 0, "HR1 written (same value)");
    RUN_MS(1);
    check(duty(10) == 60, "writing the level wakes it");
    RUN_MS(3100);
    usb_says("K 35", "OK");
    RUN_MS(1);
    check(duty(10) == 35, "USB K wakes it too");
    check(wr(1, 60) == 0 && wr(3, 0) == 0, "60 %, idle timeout 0 = never");
    RUN_MS(5000);
    check(duty(10) == 60 && (ir(13) & 2) == 0, "5 s later: still on");
    check(wr(4, 0) == 0 && wr(3, 120) == 0, "back to idle off after 120 s");

    // ================= settings in flash =================
    printf("-- settings\n");
    check(SET_OFFSET == MB_BOARD_FLASH_TOP - FLASH_SECTOR_SIZE && SET_OFFSET == 65536u - 8192u,
          "settings sector just below MB_BOARD_FLASH_TOP");
    RUN_MS(2100);
    const settings_rec_t *rec = (const settings_rec_t *)(stub_flash + SET_OFFSET);
    check(rec->magic == SET_MAGIC && rec->version == 2 && rec->value[0] == 60 && rec->value[1] == 120 &&
          rec->value[2] == 0 && rec->value[3] == 4 && rec->value[4] == 20 && rec->value[5] == 0,
          "saved (record version 2): 60 120 0 4 20 0");
    {   uint8_t last[4096];
        memcpy(last, stub_flash + MB_BOARD_FLASH_TOP, sizeof last);
        check(wr(6, 25) == 0, "HR6 = 25");
        RUN_MS(1900);
        check(rec->value[4] == 20, "1.9 s later: not saved yet");
        RUN_MS(200);
        check(rec->value[4] == 25, "2.1 s later: saved");
        check(memcmp(last, stub_flash + MB_BOARD_FLASH_TOP, sizeof last) == 0, "Modbus config sector untouched"); }
    check(wr(6, 24) == 0, "HR6 = 24 ...");
    RUN_MS(1000);
    check(wr(6, 23) == 0, "... then 23 a second later");
    RUN_MS(1500);
    check(rec->value[4] == 25, "2 s counts from the last change");
    RUN_MS(600);
    check(rec->value[4] == 23, "saved 23");
    stub_flash[SET_OFFSET + 200] = 0x5A;              // marker: survives only if no erase
    check(wr(6, 23) == 0, "HR6 = 23 again (no change)");
    RUN_MS(2500);
    check(stub_flash[SET_OFFSET + 200] == 0x5A, "no change, no erase");
    check(wr(6, 20) == 0, "HR6 = 20");
    RUN_MS(2500);
    check(stub_flash[SET_OFFSET + 200] == 0xFF && rec->value[4] == 20, "changed: sector erased and rewritten");
    for (int i = 0; i < N_SET; i++) setting[i] = 77;  // "reboot"
    enc_epd = 3;
    settings_load();
    check(setting[S_BL] == 60 && setting[S_IDLE_S] == 120 && setting[S_IDLE_LEVEL] == 0 && setting[S_EPD] == 4 &&
          setting[S_DEBOUNCE] == 20 && setting[S_SIZE] == 0 && enc_epd == 4, "reloaded from flash");
    stub_flash[SET_OFFSET + offsetof(settings_rec_t, value)] ^= 0x01;   // flip a bit
    settings_load();
    check(setting[S_BL] == 40 && setting[S_IDLE_S] == 120 && setting[S_EPD] == 4, "bad checksum: defaults");
    stub_flash[SET_OFFSET + offsetof(settings_rec_t, value)] ^= 0x01;
    settings_load();
    check(setting[S_BL] == 60, "good again");
    {   settings_rec_t old;                           // a record firmware 1.x left behind
        memcpy(&old, stub_flash + SET_OFFSET, sizeof old);
        settings_rec_t *r1 = (settings_rec_t *)(stub_flash + SET_OFFSET);
        r1->version = 1;
        r1->check = fnv1a((const uint8_t *)r1, offsetof(settings_rec_t, check));
        settings_load();
        check(setting[S_BL] == 40 && setting[S_DEBOUNCE] == 20, "1.x record (version 1): defaults, not misread");
        memcpy(stub_flash + SET_OFFSET, &old, sizeof old); }
    memset(stub_flash + SET_OFFSET, 0xFF, FLASH_SECTOR_SIZE);
    settings_load();
    check(setting[S_BL] == 40 && setting[S_DEBOUNCE] == 20, "erased flash: defaults");
    check(wr(1, 60) == 0, "level 60 again");
    RUN_MS(2100);

    // ================= display text =================
    printf("-- display text\n");
    check(wr_text(10, "Hello, world!", 1) == 0, "FC16 HR10-19 line 1");
    RUN_MS(20);
    show_lcd();
    check(row_is(0, "Hello, world!") && row_is(1, "") && row_is(2, "") && row_is(3, ""),
          "line 1 text, start-up screen gone");
    mb_read(3, 10, 10);
    check(rreg(0) == ('H' << 8 | 'e') && rreg(6) == ('!' << 8 | ' ') && rreg(9) == 0x2020, "FC3 HR10-19 read back");
    check(wr_text(40, "Line 4 at the end", 1) == 0, "FC16 HR40-49 line 4");
    RUN_MS(20);
    check(memcmp(elcd.ddram + 0x54, "Line 4 at the end   ", 20) == 0, "at DDRAM 0x54");
    check(wr_text(10, "Line one            Line two            Line three          Line four", 4) == 0,
          "FC16 HR10-49 all four lines");
    RUN_MS(30);
    check(memcmp(elcd.ddram + 0x00, "Line one", 8) == 0 && memcmp(elcd.ddram + 0x40, "Line two", 8) == 0 &&
          memcmp(elcd.ddram + 0x14, "Line three", 10) == 0 && memcmp(elcd.ddram + 0x54, "Line four", 9) == 0,
          "lines at DDRAM 00, 40, 14, 54");
    check(wr(30, 0x0141) == 0 && wr(31, 0x7F1F) == 0, "HR30 = 01 'A', HR31 = 7F 1F");
    RUN_MS(10);
    check(elcd.ddram[0x14] == ' ' && elcd.ddram[0x15] == 'A' && elcd.ddram[0x16] == 0x7F &&
          elcd.ddram[0x17] == ' ', "characters below 0x20 shown as spaces");
    check(hr(30) == 0x0141 && hr(31) == 0x7F1F, "registers keep the raw values");

    // only changed characters
    lcd_resync_ms = now_ms();                          // keep the 5 s resync out of this window
    {   int d0 = elcd.n_data, a0 = elcd.n_addr;
        check(wr(10, 'L' << 8 | 'X') == 0, "HR10 = 'LX' (second char changed)");
        RUN_MS(5);
        check(elcd.n_data - d0 == 1 && elcd.n_addr - a0 == 1, "1 address set + 1 character sent");
        check(memcmp(elcd.ddram, "LXne one", 8) == 0, "display shows LXne one");
        d0 = elcd.n_data; a0 = elcd.n_addr;
        uint16_t v[] = {'a' << 8 | 'b', 'c' << 8 | 'd'};
        check(wr_regs(11, v, 2) == 0, "HR11-12 = 'abcd' (next 4 chars)");
        RUN_MS(5);
        check(elcd.n_data - d0 == 4 && elcd.n_addr - a0 == 0, "4 characters, no address set (counter already there)");
        d0 = elcd.n_data;
        check(wr_regs(11, v, 2) == 0, "same again");
        RUN_MS(5);
        check(elcd.n_data == d0, "nothing sent"); }
    {   uint16_t v[40];
        for (int i = 0; i < 40; i++) v[i] = (uint16_t)(('a' + i % 26) << 8 | ('A' + i % 26));
        check(wr_regs(10, v, 40) == 0, "FC16 HR10-49: every character");
        RUN_MS(8);
        bool ok = true;
        for (int i = 0; i < 80; i++) {
            int k = i / 2;
            uint8_t want = (uint8_t)(i & 1 ? 'A' + k % 26 : 'a' + k % 26);
            if (elcd.ddram[ROWA[i / 20] + i % 20] != want) ok = false;
        }
        check(ok, "80 characters on the display within 8 ms"); }
    usb_says("T 3 Mixed Case text", "OK");
    usb_says("t 1 lower-case t", "OK");
    usb_says("T 2 this text is longer than twenty", "OK");
    usb_says("T 4", "OK");
    usb_says("T 5 x", "ERR");
    usb_says("T 0 x", "ERR");
    usb_says("T 1x x", "ERR");
    RUN_MS(20);
    show_lcd();
    check(row_is(2, "Mixed Case text") && row_is(0, "lower-case t") &&
          row_is(1, "this text is longer ") && row_is(3, ""), "USB T: case kept, cut at 20, blank line");
    check(hr(10 + 20) == ('M' << 8 | 'i'), "USB T lands in the text registers (HR30)");

    // resync: a display that lost power or a nibble comes back by itself
    {   int clears = elcd.n_clear, n0 = elcd.n_nibbles;
        lcd_resync_ms = now_ms();
        RUN_MS(5100);
        check(elcd.n_nibbles > n0 && elcd.n_clear == clears && row_is(0, "lower-case t"),
              "5 s resync: init without clear, text unchanged"); }
    emu_lcd_power(&elcd);                            // LCD power-cycled (12 V off/on, Pico on USB)
    lcd_resync_ms = now_ms();
    RUN_MS(5100);
    check(elcd.four_bit && elcd.display_on && row_is(0, "lower-case t") && row_is(1, "this text is longer ") &&
          row_is(3, ""), "power-cycled LCD re-initialised and redrawn");
    lcd_stats();
    gpio_put(LCD_E, 1);                              // a stray E pulse: the display out of nibble step
    gpio_put(LCD_E, 0);
    usb_says("T 1 after the glitch", "OK");
    RUN_MS(20);
    {   char b[21];
        lcd_row(0, b);
        printf("    LCD row 1 while out of step: |%s|\n", b); }
    RUN_MS(5100);
    show_lcd();
    check(!elcd.have_high && row_is(0, "after the glitch") && row_is(2, "Mixed Case text"),
          "back in step and redrawn after the resync");
    elcd.timing_errors = elcd.short_e = elcd.rs_split = 0;   // (the glitch itself broke the rules)
    usb_says("T 2 in step again", "OK");
    usb_says("T 3 and line 3 too", "OK");
    RUN_MS(20);
    check(row_is(1, "in step again") && row_is(2, "and line 3 too"), "more text after the recovery");
    lcd_stats();

    // ================= display size (holding 7) =================
    printf("-- display size\n");
    {   int clears = elcd.n_clear;
        check(wr(7, 1) == 0 && hr(7) == 1, "HR7 = 1 (16x2)");
        glass(16, 2);
        RUN_MS(20);
        show_lcd();
        check(elcd.n_clear == clears + 1, "size change: display cleared");
        check(row_is(0, "after the glitch") && row_is(1, "in step again"), "16x2: lines 1-2, first 16 columns");
        bool clean = true;
        for (int a = 0x10; a < 0x28; a++) clean = clean && elcd.ddram[a] == ' ' && elcd.ddram[0x40 + a] == ' ';
        check(clean, "nothing written past column 16 (lines 3-4 not drawn)"); }
    check(wr_text(10, "0123456789ABCDEFGHIJ", 1) == 0, "line 1: 20 characters");
    RUN_MS(10);
    check(row_is(0, "0123456789ABCDEF") && elcd.ddram[0x10] == ' ', "16x2 shows the first 16; GHIJ not sent");
    check(hr(19) == ('I' << 8 | 'J'), "the registers still hold all 20");
    check(wr(7, 3) == 0, "HR7 = 3 (16x4)");
    glass(16, 4);
    RUN_MS(20);
    show_lcd();
    check(row_is(0, "0123456789ABCDEF") && row_is(1, "in step again") && row_is(2, "and line 3 too") && row_is(3, "") &&
          memcmp(elcd.ddram + 0x10, "and line 3 too", 14) == 0, "16x4: line 3 at DDRAM 0x10, line 4 at 0x50");
    text_written = false;                            // what a fresh start-up shows on this glass
    RUN_MS(20);
    show_lcd();
    check(row_is(0, "100-square UI2") && row_is(1, "Modbus addr 1") && row_is(2, "fw 2.0  LCD 16x4") &&
          row_is(3, "no master yet"), "start-up screen fits 16x4 and names the size");
    text_written = true;
    check(wr(7, 2) == 0, "HR7 = 2 (20x2)");
    glass(20, 2);
    RUN_MS(20);
    show_lcd();
    check(row_is(0, "0123456789ABCDEFGHIJ") && row_is(1, "in step again") && elcd.ddram[0x14] == ' ' &&
          elcd.ddram[0x54] == ' ', "20x2: lines 1-2, 20 columns, lines 3-4 not drawn");
    RUN_MS(2100);
    check(rec->value[5] == 2, "size saved in flash");
    check(wr(7, 0) == 0, "HR7 = 0 (20x4) again");
    glass(20, 4);
    RUN_MS(20);
    show_lcd();
    check(row_is(0, "0123456789ABCDEFGHIJ") && row_is(2, "and line 3 too") &&
          memcmp(elcd.ddram + 0x14, "and line 3 too", 14) == 0, "20x4: line 3 back at DDRAM 0x14");
    lcd_stats();
    check(bus_moved_under_e == 0, "RS / data steady while E is high");

    // ================= USB =================
    printf("-- USB\n");
    usb_says("V?", "ui2 2.0");
    usb_says("L 5a", "OK");
    RUN_MS(3);
    check(leds_out() == 0x5A && hr(0) == 0x5A, "L 5a -> LEDs 5A");
    usb_says("L?", "L 5A");
    usb_says("L 1FF", "ERR");
    usb_says("L", "ERR");
    {   char want[96];
        int k = snprintf(want, sizeof want, "B 000");
        for (int i = 0; i < N_BTN; i++) k += snprintf(want + k, sizeof want - (size_t)k, " %u", press_count[i]);
        usb_says("B?", want); }
    mcp_in_b = (uint8_t)~0x01;
    RUN_MS(25);
    usb_says("b?", "B 001");
    mcp_in_b = 0xFF;
    RUN_MS(25);
    enc_steps(0, 8);
    usb_says("E?", "E 2 -2");
    usb_says("K 55", "OK");
    RUN_MS(1);
    usb_says("K?", "K 55 55 0");
    usb_says("K 1 55", "ERR");
    usb_says("K 101", "ERR");
    usb_says("K", "ERR");
    usb_says("R 3", "R 3 120");
    usb_says("R 3 60", "OK");
    usb_says("R 3", "R 3 60");
    usb_says("R 5 9", "ERR");
    usb_says("R 50", "ERR");
    usb_says("R 7", "R 7 0");
    usb_says("R 0", "R 0 90");
    usb_says("I?", "I 20\n");
    mcp_present = false;
    usb_says("I?", "I none");
    mcp_present = true;
    usb_says("M?", "M 1 19200");
    usb_says("P", "OK");
    usb_says("H", "L hh");
    usb_says("?", "L hh");
    usb_says("X 1", "ERR X 1");
    RUN_MS(2500);
    check(rec->value[0] == 55 && rec->value[1] == 60, "USB K / R changes saved too");

    printf("    longest main-loop pass after start-up: %u us\n", (unsigned)max_loop_us);
    check(max_loop_us < 1000, "main loop never blocked for 1 ms");
    check(i2c_wrong_bus == 0, "I2C only on i2c1");

    printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails != 0;
}
