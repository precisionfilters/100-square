// UI2 firmware for the Raspberry Pi Pico (RP2040), Pico SDK, C.
// Two 20x4 HD44780 displays, 8 LED outputs, 8 buttons, two rotary encoders
// with push switches, RS485 Modbus RTU and a USB serial port.
//
// ---- USB serial (CDC) ------------------------------------------------------
// Commands are text lines, ending in CR and/or LF. The command letter is
// case-insensitive; display text keeps its case. Numbers are decimal unless
// marked hex. Buttons/switches: bit 0-7 = button 1-8, bit 8-9 = encoder 1-2
// switch, 1 = pressed.
//
//   L hh        set LED1-8 (hex, bit 0 = LED1)                    -> OK
//   L?          -> L hh
//   B?          -> B hhh n1 .. n10   buttons/switches pressed now (hex), then
//                  the press counters of button 1-8, switch 1, switch 2
//   E?          -> E p1 p2           encoder positions in detents (signed)
//   T d l text  display d (1-2) line l (1-4) shows text (cut / padded to 20
//               characters; everything after the single space following l)
//                                                                  -> OK
//   K d level   backlight d (1-2) level 0-100 %, saved; wakes the backlights
//                                                                  -> OK
//   K?          -> K level1 level2 now1 now2 idle   (now = level driven, idle 0/1)
//   R a [v]     read (-> R a v) or write (-> OK) board holding register a
//               (0-89, see below); e.g. R 3 60 = idle timeout 60 s
//   I?          I2C scan -> I 20 (addresses that answer, hex; "I none")
//   M a [b]     Modbus address 1-247 [and baud], saved in flash    -> OK
//   M?          -> M address baud good-frames bad-crc-frames
//   P           ping                                              -> OK
//   V?          firmware version
//   H or ?      list of commands
// Anything else -> ERR <line>.
//
// ---- RS485 Modbus RTU (default address 1, 19200 8N1) ---------------------
//   coils 0-7              LED1-8 (via the MCP23017 port A -> ULN2803A)
//   discrete inputs 0-7    button 1-8 pressed now (debounced)
//   discrete inputs 8, 9   encoder 1, 2 switch pressed now
//   input register 0       bits 0-7 buttons, bits 8-9 encoder switches
//   input register 1, 2    encoder 1, 2 position in detents, s16 (wraps)
//   input register 3-10    press counter, button 1-8 (wraps at 65535)
//   input register 11, 12  press counter, encoder 1, 2 switch
//   input register 13      status: bit 0 MCP23017 answering, bit 1 backlights idle
//   holding register 0     LED1-8 as bits (0-255)
//   holding register 1, 2  backlight 1, 2 level 0-100 % (default 40)
//   holding register 3     idle timeout, s (0 = never, default 120)
//   holding register 4     idle level 0-100 % (default 0)
//   holding register 5     encoder edges per detent 1-4 (default 4)
//   holding register 6     button debounce, ms 0-1000 (default 20)
//   holding register 7-9   reserved (read 0, writes ignored)
//   holding register 10-49 display 1 text, 10 registers per line, 2 chars
//                          per register, first char in the high byte
//   holding register 50-89 display 2 text
//   holding 100 / 101      Modbus address / baud rate / 100 (saved in flash)
//   input 100 / 101 / 102  firmware version / good frames / bad-CRC frames
//   input 103              board type (ui2 = MB_BOARD_UI2)
// Holding 1-6 are saved in flash 2 s after the last change. Text and LEDs are
// not saved: until text is written the displays show a start-up screen.
// Idle: with no button, switch or encoder activity for the idle timeout, both
// backlights go to the idle level; any activity (or writing holding 1 / 2,
// or USB K) wakes them.
//
// Pin map (matches the ui2 PCB):
//   encoder 1 A, B, switch = GP27, GP26, GP22; encoder 2 = GP21, GP20, GP19
//   backlight 1, 2 = GP10, GP11 (PWM slice 5 A/B -> BC337, high = on)
//   button 8 = GP12, MCP23017 INTB = GP13 (not used: port B is polled)
//   I2C1 SDA, SCL = GP14, GP15 -> MCP23017 at 0x20: GPA7-0 = LED1-8,
//                   GPB6-0 = button 1-7 (pressed = low), GPB7 output low
//                   (the board wires both ports in reverse: LED1 = GPA7,
//                   button 1 = GPB6; mcp_led_bits / buttons_raw swap them)
//   RS485 = GP18 TX (SP3485 DI), GP17 RX (RO), GP16 DE (DE + RE#)
//   LCD RS = GP8, D4-D7 = GP2, GP3, GP4, GP5, E1 = GP7, E2 = GP6
//   (shared bus, write-only: R/W is tied low, so fixed delays, no busy flag)
//
// Main loop: never waits on the displays. Each display has a "ready at" time;
// one command or character goes out per display per pass when it is ready
// (an E pulse costs a few us). Only changed characters are sent. Every 5 s
// each display is re-synchronised (the 4-bit init sequence without the clear)
// and redrawn, so a display that was powered up after the Pico (12 V switched
// on while USB keeps the Pico running) or glitched comes back by itself.

#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/clocks.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "hardware/pwm.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "modbus_rtu.h"
#include "pico/stdlib.h"

// Versions (input 100 / V?):
//   1.0  first version (displays on XH-16 connectors)
//   1.1  pin map for the 2x8 box-header board: LCD RS GP8, D4-D7 GP2-GP5,
//        E1 GP7, E2 GP6; encoder 1 A/B/switch GP27/26/22, encoder 2 GP21/20/19.
//        Register map unchanged. 1.0 does not work on this board.
//   1.2  LED1-8 and buttons 1-7 in the board's order (LED1 = GPA7, button 1 =
//        GPB6); 1.1 had them reversed. Register map unchanged.
#define FW_VERSION "ui2 1.2"
#define FW_VERSION_REG 0x0102

// ---- pins -----------------------------------------------------------------
static const uint ENC_A[2] = {27, 21};
static const uint ENC_B[2] = {26, 20};
static const uint ENC_SW[2] = {22, 19};
static const uint BL_PINS[2] = {10, 11};
#define BTN8_PIN 12
#define MCP_INT_PIN 13
#define I2C_SDA 14
#define I2C_SCL 15
#define RS485_DE 16
#define RS485_RX 17
#define RS485_TX 18
#define LCD_RS 8
static const uint LCD_DATA[4] = {2, 3, 4, 5};        // D4, D5, D6, D7
static const uint LCD_E[2] = {7, 6};                 // E1 (display 1), E2 (display 2)

// ---- MCP23017 (IOCON.BANK = 0, the power-on default) -----------------------
#define MCP_I2C i2c1
#define MCP_ADDR 0x20
#define MCP_I2C_HZ 400000
#define MCP_IODIRA 0x00
#define MCP_GPIOB 0x13
#define MCP_OLATA 0x14
#define I2C_TIMEOUT_US 2000
#define MCP_POLL_MS 2           // read port B this often
#define MCP_REFRESH_MS 1000     // rewrite direction + LED latch this often
#define MCP_RETRY_MS 500        // try again this often while it doesn't answer

#define N_LED 8
#define N_BTN 10                // buttons 1-8, encoder switch 1, 2

// ---- settings (holding 1-6), saved in flash ---------------------------------
enum { S_BL1, S_BL2, S_IDLE_S, S_IDLE_LEVEL, S_EPD, S_DEBOUNCE, N_SET };
static const uint16_t SET_DEFAULT[N_SET] = {40, 40, 120, 0, 4, 20};
static const uint16_t SET_MIN[N_SET] = {0, 0, 0, 0, 1, 0};
static const uint16_t SET_MAX[N_SET] = {100, 100, 65535, 100, 4, 1000};
#define SET_SAVE_DELAY_MS 2000
#define SET_OFFSET (MB_BOARD_FLASH_TOP - FLASH_SECTOR_SIZE)   // sector below modbus_rtu.c's
#define SET_MAGIC 0x55493253u                               // "UI2S"
#define SET_VERSION 1u

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint16_t value[N_SET];
    uint32_t check;             // FNV-1a over everything before it
} settings_rec_t;

static uint16_t setting[N_SET];
static bool set_dirty;
static uint32_t set_changed_ms;

// ---- state -------------------------------------------------------------------
static uint8_t leds, leds_sent;
static bool mcp_ok;
static uint8_t mcp_portb = 0xFF;        // last port B read; low = pressed
static uint32_t mcp_read_ms, mcp_cfg_ms;

static uint16_t btn_stable, btn_last_raw;   // bit i = button/switch i+1 pressed
static uint32_t btn_since[N_BTN];
static uint16_t press_count[N_BTN];
static uint32_t last_sample_ms;

// encoders: updated in the GPIO interrupt
static volatile uint8_t enc_state[2];       // A << 1 | B
static volatile int8_t enc_acc[2];          // edges toward the next detent
static volatile uint16_t enc_pos[2];        // detents, s16 on the wire
static volatile uint32_t enc_edges[2];      // valid edges ever (activity)
static volatile uint8_t enc_epd = 4;        // edges per detent
static uint32_t enc_edges_seen[2];

static uint32_t last_activity_ms;
static bool idle;
static int bl_applied[2] = {-1, -1};
#define BL_WRAP 999                         // 1000 steps
#define BL_PWM_HZ 2000

// display text as written over Modbus / USB: [display][row * 20 + col]
#define LCD_COLS 20
#define LCD_ROWS 4
#define LCD_CHARS (LCD_COLS * LCD_ROWS)
static uint8_t text[2][LCD_CHARS];
static bool text_written;                   // false: show the start-up screen
static uint8_t startup[2][LCD_CHARS];
static int startup_addr = -1;               // Modbus address shown on it

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

// ---- settings ------------------------------------------------------------------
static uint32_t fnv1a(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    while (n--) {
        h ^= *p++;
        h *= 16777619u;
    }
    return h;
}

static void settings_load(void) {
    const settings_rec_t *r = (const settings_rec_t *)(XIP_BASE + SET_OFFSET);
    bool ok = r->magic == SET_MAGIC && r->version == SET_VERSION &&
              r->check == fnv1a((const uint8_t *)r, offsetof(settings_rec_t, check));
    for (int i = 0; ok && i < N_SET; i++)
        if (r->value[i] < SET_MIN[i] || r->value[i] > SET_MAX[i]) ok = false;
    for (int i = 0; i < N_SET; i++) setting[i] = ok ? r->value[i] : SET_DEFAULT[i];
    enc_epd = (uint8_t)setting[S_EPD];
}

static void settings_save(void) {
    static uint8_t page[FLASH_PAGE_SIZE];
    settings_rec_t r;
    memset(&r, 0, sizeof r);
    r.magic = SET_MAGIC;
    r.version = SET_VERSION;
    memcpy(r.value, setting, sizeof r.value);
    r.check = fnv1a((const uint8_t *)&r, offsetof(settings_rec_t, check));
    if (memcmp((const void *)(XIP_BASE + SET_OFFSET), &r, sizeof r) == 0) return;  // spare the flash
    memset(page, 0xFF, sizeof page);
    memcpy(page, &r, sizeof r);
    watchdog_update();
    uint32_t irq = save_and_disable_interrupts();     // nothing may run from flash now
    flash_range_erase(SET_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(SET_OFFSET, page, FLASH_PAGE_SIZE);
    restore_interrupts(irq);
}

static void activity(uint32_t t) {
    last_activity_ms = t;
    idle = false;
}

// Check and set one setting; false if the value is out of range.
static bool setting_set(int i, uint16_t v) {
    if (v < SET_MIN[i] || v > SET_MAX[i]) return false;
    if (i == S_BL1 || i == S_BL2) activity(now_ms());      // writing a level wakes them
    if (setting[i] == v) return true;
    setting[i] = v;
    if (i == S_EPD) {
        uint32_t irq = save_and_disable_interrupts();
        enc_epd = (uint8_t)v;
        enc_acc[0] = enc_acc[1] = 0;
        restore_interrupts(irq);
    }
    set_dirty = true;
    set_changed_ms = now_ms();
    return true;
}

// ---- HD44780 displays ----------------------------------------------------------
static const uint8_t LCD_ROW_ADDR[LCD_ROWS] = {0x00, 0x40, 0x14, 0x54};
#define LCD_CMD_US 60           // 37 us at 270 kHz; 53 us at a slow 190 kHz oscillator

static const struct {
    uint8_t val;
    bool nibble;                // send only the high nibble (8-bit mode resets)
    uint16_t wait_us;
} LCD_INIT[] = {
    {0x3, true, 4500},          // function set 8-bit, three times (datasheet
    {0x3, true, 200},           // "initialising by instruction"): works from
    {0x3, true, 200},           // any state, also half-way through a 4-bit byte
    {0x2, true, 200},           // 4-bit interface
    {0x28, false, LCD_CMD_US},  // function set: 4-bit, 2 lines, 5x8 dots
    {0x0C, false, LCD_CMD_US},  // display on, no cursor, no blink
    {0x06, false, LCD_CMD_US},  // entry mode: increment, no shift
    {0x01, false, 2500},        // clear (1.52 ms at 270 kHz)
};
#define LCD_INIT_STEPS 8
#define LCD_RESYNC_STEPS 7      // the same without the clear
#define LCD_POWER_UP_US 50000   // > 40 ms after Vcc rises to 4.5 V
#define LCD_RESYNC_MS 5000

typedef struct {
    uint e;
    uint8_t step, last_step;    // init/resync sequence: steps step..last_step-1 to go
    uint32_t ready_us;          // the display takes the next byte at this time
    int16_t shown[LCD_CHARS];   // what it shows; -1 = not known
    int16_t addr;               // its DDRAM address counter; -1 = not known
    uint8_t scan;               // the search for changed characters starts here
} lcd_t;
static lcd_t lcd[2];
static uint32_t lcd_resync_ms;

static void lcd_nibble(uint e, bool rs, uint8_t v) {
    gpio_put(LCD_RS, rs);
    for (int i = 0; i < 4; i++) gpio_put(LCD_DATA[i], (v >> i) & 1u);
    busy_wait_us(1);            // RS / data set-up before E (60 / 195 ns)
    gpio_put(e, 1);
    busy_wait_us(1);            // E high >= 450 ns
    gpio_put(e, 0);             // the display latches on this falling edge
    busy_wait_us(1);            // hold, and E low before the next pulse
}

static void lcd_byte(uint e, bool rs, uint8_t v) {
    lcd_nibble(e, rs, (uint8_t)(v >> 4));
    lcd_nibble(e, rs, (uint8_t)(v & 0x0F));
}

static void lcd_begin(lcd_t *l, uint8_t steps, uint32_t delay_us) {
    l->step = 0;
    l->last_step = steps;
    l->ready_us = time_us_32() + delay_us;
}

static uint8_t lcd_wanted(int d, int i) {
    uint8_t c = text_written ? text[d][i] : startup[d][i];
    return c < 0x20 ? ' ' : c;
}

static int16_t lcd_next_addr(int16_t a) {     // 2-line mode: 00-27, 40-67
    if (a == 0x27) return 0x40;
    if (a == 0x67) return 0x00;
    return (int16_t)(a + 1);
}

// Do at most one thing on display d (an init step, an address set or one
// character), if it is ready for it. Never waits for the display.
static void lcd_service(int d) {
    lcd_t *l = &lcd[d];
    if ((int32_t)(time_us_32() - l->ready_us) < 0) return;
    if (l->step < l->last_step) {
        uint8_t v = LCD_INIT[l->step].val;
        if (LCD_INIT[l->step].nibble) lcd_nibble(l->e, false, v);
        else lcd_byte(l->e, false, v);
        l->ready_us = time_us_32() + LCD_INIT[l->step].wait_us;
        if (++l->step == l->last_step) {
            bool cleared = l->last_step == LCD_INIT_STEPS;
            for (int i = 0; i < LCD_CHARS; i++) l->shown[i] = cleared ? ' ' : -1;
            l->addr = cleared ? 0 : -1;
        }
        return;
    }
    for (int k = 0; k < LCD_CHARS; k++) {
        int i = (l->scan + k) % LCD_CHARS;
        uint8_t want = lcd_wanted(d, i);
        if (l->shown[i] == want) continue;
        int16_t a = (int16_t)(LCD_ROW_ADDR[i / LCD_COLS] + i % LCD_COLS);
        if (l->addr != a) {
            lcd_byte(l->e, false, (uint8_t)(0x80 | a));     // set DDRAM address
            l->addr = a;
            l->scan = (uint8_t)i;
        } else {
            lcd_byte(l->e, true, want);
            l->shown[i] = want;
            l->addr = lcd_next_addr(a);
            l->scan = (uint8_t)((i + 1) % LCD_CHARS);
        }
        l->ready_us = time_us_32() + LCD_CMD_US;
        return;
    }
}

static void lcd_line(uint8_t *dst, const char *s) {
    size_t n = strlen(s);
    for (int c = 0; c < LCD_COLS; c++) dst[c] = (uint8_t)(c < (int)n ? s[c] : ' ');
}

static void startup_build(void) {
    char s[32];
    startup_addr = mb_address();
    for (int d = 0; d < 2; d++) {
        lcd_line(&startup[d][0], "100-square UI2");
        snprintf(s, sizeof s, "Modbus addr %d", startup_addr);
        lcd_line(&startup[d][LCD_COLS], s);
        lcd_line(&startup[d][2 * LCD_COLS], "waiting for master");
        snprintf(s, sizeof s, "display %d  fw 1.0", d + 1);
        lcd_line(&startup[d][3 * LCD_COLS], s);
    }
}

static void text_set_line(int d, int row, const char *s, size_t n) {
    for (int c = 0; c < LCD_COLS; c++) text[d][row * LCD_COLS + c] = (uint8_t)((size_t)c < n ? s[c] : ' ');
    text_written = true;
}

static void lcd_init_all(void) {
    for (int d = 0; d < 2; d++) {
        lcd[d].e = LCD_E[d];
        for (int i = 0; i < LCD_CHARS; i++) lcd[d].shown[i] = -1;
        lcd[d].addr = -1;
        lcd_begin(&lcd[d], LCD_INIT_STEPS, LCD_POWER_UP_US);
    }
    memset(text, ' ', sizeof text);
    startup_build();
    lcd_resync_ms = now_ms();
}

static void lcd_task(uint32_t t) {
    if (!text_written && startup_addr != mb_address()) startup_build();
    if (t - lcd_resync_ms >= LCD_RESYNC_MS) {
        lcd_resync_ms = t;
        for (int d = 0; d < 2; d++)
            if (lcd[d].step >= lcd[d].last_step) lcd_begin(&lcd[d], LCD_RESYNC_STEPS, 0);
    }
    lcd_service(0);
    lcd_service(1);
}

// ---- MCP23017: LEDs and buttons 1-7 -------------------------------------------
static bool mcp_write(const uint8_t *b, size_t n) {
    return i2c_write_timeout_us(MCP_I2C, MCP_ADDR, b, n, false, I2C_TIMEOUT_US) == (int)n;
}

// The board wires LEDc to GPA(8-c) and button k to GPB(7-k), so bit 0 (LED1,
// button 1) is the port's top pin: reverse the bits at the chip.
static uint8_t rev8(uint8_t v) {
    v = (uint8_t)((v & 0xF0u) >> 4 | (v & 0x0Fu) << 4);
    v = (uint8_t)((v & 0xCCu) >> 2 | (v & 0x33u) << 2);
    return (uint8_t)((v & 0xAAu) >> 1 | (v & 0x55u) << 1);
}
static uint8_t mcp_led_bits(uint8_t l) { return rev8(l); }   // LED1 -> GPA7

// Set the directions and the LED latch (also after the chip reset by itself).
static void mcp_configure(void) {
    uint8_t olat[] = {MCP_OLATA, mcp_led_bits(leds), 0x00};  // LEDs; GPB7 latch low
    uint8_t iodir[] = {MCP_IODIRA, 0x00, 0x7F};     // port A out; GPB0-6 in, GPB7 out
    uint8_t l = leds;
    mcp_ok = mcp_write(olat, sizeof olat) && mcp_write(iodir, sizeof iodir);
    if (mcp_ok) leds_sent = l;
    mcp_cfg_ms = now_ms();
}

static void mcp_read_buttons(void) {
    uint8_t reg = MCP_GPIOB, v;
    if (i2c_write_timeout_us(MCP_I2C, MCP_ADDR, &reg, 1, true, I2C_TIMEOUT_US) == 1 &&
        i2c_read_timeout_us(MCP_I2C, MCP_ADDR, &v, 1, false, I2C_TIMEOUT_US) == 1) {
        mcp_portb = v;
    } else {
        mcp_ok = false;
        mcp_portb = 0xFF;                       // nothing pressed
    }
}

static void mcp_task(uint32_t t) {
    if (!mcp_ok) {
        if (t - mcp_cfg_ms >= MCP_RETRY_MS) mcp_configure();
        return;
    }
    if (t - mcp_cfg_ms >= MCP_REFRESH_MS) mcp_configure();
    if (mcp_ok && leds != leds_sent) {
        uint8_t l = leds;
        uint8_t b[] = {MCP_OLATA, mcp_led_bits(l)};
        if (mcp_write(b, sizeof b)) leds_sent = l;
        else mcp_ok = false;
    }
    if (mcp_ok && t - mcp_read_ms >= MCP_POLL_MS) {
        mcp_read_ms = t;
        mcp_read_buttons();
    }
}

// ---- buttons and encoder switches: debounce, press counters ---------------------
static uint16_t buttons_raw(void) {
    uint16_t raw = (uint16_t)(rev8((uint8_t)(~mcp_portb & 0x7Fu)) >> 1);  // GPB6..0 = buttons 1-7
    if (!gpio_get(BTN8_PIN)) raw |= 1u << 7;
    if (!gpio_get(ENC_SW[0])) raw |= 1u << 8;
    if (!gpio_get(ENC_SW[1])) raw |= 1u << 9;
    return raw;
}

static void buttons_sample(uint32_t t) {
    uint16_t raw = buttons_raw();
    for (int i = 0; i < N_BTN; i++) {
        uint16_t m = (uint16_t)(1u << i);
        if ((raw ^ btn_last_raw) & m) {
            btn_since[i] = t;                                   // moved: start again
        } else if (((raw ^ btn_stable) & m) && t - btn_since[i] >= setting[S_DEBOUNCE]) {
            btn_stable ^= m;
            if (btn_stable & m) press_count[i]++;
            activity(t);
        }
    }
    btn_last_raw = raw;
}

// ---- encoders ---------------------------------------------------------------------
// [previous << 2 | now], state = A << 1 | B. +1 = A changes first (A leads B),
// 0 = no change or an invalid jump (both lines changed: an edge was missed).
static const int8_t QDEC[16] = {
    0, -1, +1, 0,       // from 00: 01 back, 10 forward
    +1, 0, 0, -1,       // from 01: 00 forward, 11 back
    -1, 0, 0, +1,       // from 10: 00 back, 11 forward
    0, +1, -1, 0,       // from 11: 01 forward, 10 back
};

static uint8_t enc_read(int e) {
    return (uint8_t)((gpio_get(ENC_A[e]) ? 2u : 0u) | (gpio_get(ENC_B[e]) ? 1u : 0u));
}

static void enc_update(int e) {
    uint8_t s = enc_read(e);
    int8_t d = QDEC[(enc_state[e] << 2) | s];
    enc_state[e] = s;
    if (!d) return;
    enc_edges[e]++;
    int8_t a = (int8_t)(enc_acc[e] + d);
    if (a >= (int8_t)enc_epd) {
        enc_pos[e]++;
        a = 0;
    } else if (a <= -(int8_t)enc_epd) {
        enc_pos[e]--;
        a = 0;
    }
    enc_acc[e] = a;
}

static void enc_irq(uint gpio, uint32_t events) {
    (void)events;
    enc_update(gpio == ENC_A[0] || gpio == ENC_B[0] ? 0 : 1);
}

static void enc_init(void) {
    for (int e = 0; e < 2; e++) enc_state[e] = enc_read(e);
    const uint32_t both = GPIO_IRQ_EDGE_RISE | GPIO_IRQ_EDGE_FALL;
    gpio_set_irq_enabled_with_callback(ENC_A[0], both, true, &enc_irq);
    gpio_set_irq_enabled(ENC_B[0], both, true);
    gpio_set_irq_enabled(ENC_A[1], both, true);
    gpio_set_irq_enabled(ENC_B[1], both, true);
}

// ---- backlights ---------------------------------------------------------------------
static void bl_init(void) {
    uint slice = pwm_gpio_to_slice_num(BL_PINS[0]);           // GP10/GP11 = slice 5 A/B
    pwm_set_clkdiv(slice, (float)clock_get_hz(clk_sys) / (float)(BL_PWM_HZ * (BL_WRAP + 1)));
    pwm_set_wrap(slice, BL_WRAP);
    for (int d = 0; d < 2; d++) pwm_set_gpio_level(BL_PINS[d], 0);
    pwm_set_enabled(slice, true);
    for (int d = 0; d < 2; d++) gpio_set_function(BL_PINS[d], GPIO_FUNC_PWM);
}

static void bl_task(uint32_t t) {
    uint32_t to = setting[S_IDLE_S];
    if (!to) idle = false;
    else if (!idle && t - last_activity_ms >= to * 1000u) idle = true;
    for (int d = 0; d < 2; d++) {
        int lvl = idle ? setting[S_IDLE_LEVEL] : setting[S_BL1 + d];
        if (lvl != bl_applied[d]) {
            bl_applied[d] = lvl;
            // level BL_WRAP + 1 (100 %) keeps the output high all the time
            pwm_set_gpio_level(BL_PINS[d], (uint16_t)(lvl * (BL_WRAP + 1) / 100));
        }
    }
}

// ---- start-up -------------------------------------------------------------------------
static void io_init(void) {
    // displays: E low first, then RS and data; slow edges, low drive strength
    for (int d = 0; d < 2; d++) {
        gpio_init(LCD_E[d]);
        gpio_put(LCD_E[d], 0);
        gpio_set_dir(LCD_E[d], GPIO_OUT);
    }
    uint lcd_pins[] = {LCD_RS, LCD_DATA[0], LCD_DATA[1], LCD_DATA[2], LCD_DATA[3], LCD_E[0], LCD_E[1]};
    for (unsigned i = 0; i < sizeof lcd_pins / sizeof lcd_pins[0]; i++) {
        uint p = lcd_pins[i];
        if (i < 5) {
            gpio_init(p);
            gpio_put(p, 0);
            gpio_set_dir(p, GPIO_OUT);
        }
        gpio_set_slew_rate(p, GPIO_SLEW_RATE_SLOW);
        gpio_set_drive_strength(p, GPIO_DRIVE_STRENGTH_2MA);
    }
    // backlights off until the PWM takes over
    for (int d = 0; d < 2; d++) {
        gpio_init(BL_PINS[d]);
        gpio_put(BL_PINS[d], 0);
        gpio_set_dir(BL_PINS[d], GPIO_OUT);
    }
    // inputs: external pull-ups on all of them (encoders also have an RC filter)
    uint in_pins[] = {ENC_A[0], ENC_B[0], ENC_SW[0], ENC_A[1], ENC_B[1], ENC_SW[1], BTN8_PIN, MCP_INT_PIN};
    for (unsigned i = 0; i < sizeof in_pins / sizeof in_pins[0]; i++) {
        gpio_init(in_pins[i]);
        gpio_set_dir(in_pins[i], GPIO_IN);
    }
    gpio_pull_up(MCP_INT_PIN);        // INTB is unused; keep the pin defined anyway
#ifdef PICO_DEFAULT_LED_PIN
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
#endif
}

static void ui_init(void) {
    bl_init();
    i2c_init(MCP_I2C, MCP_I2C_HZ);
    gpio_set_function(I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_SDA);            // weak, in parallel with the 10k on the board
    gpio_pull_up(I2C_SCL);
    leds = 0;
    mcp_configure();                  // LEDs off
    if (mcp_ok) mcp_read_buttons();
    uint32_t t = now_ms();
    mcp_read_ms = t;
    btn_stable = btn_last_raw = buttons_raw();   // held at power-up: not a press
    for (int i = 0; i < N_BTN; i++) btn_since[i] = t;
    last_sample_ms = t;
    enc_init();
    lcd_init_all();
    activity(t);                      // backlights on at power-up
    bl_task(t);
}

// ---- Modbus data model (see modbus_rtu.h and REGISTERS.md) --------------------
#define HR_TEXT 10
#define HR_COUNT 90
#define IR_COUNT 14

uint16_t mb_count(uint8_t table) {
    switch (table) {
    case MB_COILS: return N_LED;
    case MB_DISCRETE: return N_BTN;
    case MB_HOLDING: return HR_COUNT;
    default: return IR_COUNT;                // MB_INPUT
    }
}

bool mb_get_bit(uint8_t table, uint16_t a) {
    return table == MB_COILS ? (leds >> a) & 1u : (btn_stable >> a) & 1u;
}

void mb_set_coil(uint16_t a, bool on) {
    uint8_t bit = (uint8_t)(1u << a);
    leds = on ? (uint8_t)(leds | bit) : (uint8_t)(leds & ~bit);
}

static uint16_t status_bits(void) { return (uint16_t)((mcp_ok ? 1u : 0u) | (idle ? 2u : 0u)); }

uint16_t mb_get_reg(uint8_t table, uint16_t a) {
    if (table == MB_INPUT) {
        if (a == 0) return btn_stable;
        if (a <= 2) return enc_pos[a - 1];
        if (a <= 12) return press_count[a - 3];
        return status_bits();
    }
    if (a == 0) return leds;
    if (a <= N_SET) return setting[a - 1];
    if (a < HR_TEXT) return 0;                               // reserved
    unsigned k = a - HR_TEXT, d = k / 40, i = (k % 40) * 2;
    return (uint16_t)(text[d][i] << 8 | text[d][i + 1]);
}

uint8_t mb_set_reg(uint16_t a, uint16_t v) {
    if (a == 0) {
        if (v > 0xFF) return MB_EX_VALUE;
        leds = (uint8_t)v;
        return 0;
    }
    if (a <= N_SET) return setting_set(a - 1, v) ? 0 : MB_EX_VALUE;
    if (a < HR_TEXT) return 0;                               // reserved: ignored
    unsigned k = a - HR_TEXT, d = k / 40, i = (k % 40) * 2;
    text[d][i] = (uint8_t)(v >> 8);
    text[d][i + 1] = (uint8_t)v;
    text_written = true;
    return 0;
}

void mb_on_request(void) {}

// ---- USB serial commands ------------------------------------------------------
// Parse an unsigned number in the given base; returns false on junk.
static bool parse_num(const char *s, int base, unsigned long max, unsigned long *out) {
    while (*s == ' ') s++;
    if (!*s) return false;
    char *end;
    unsigned long v = strtoul(s, &end, base);
    while (*end == ' ') end++;
    if (*end || v > max) return false;
    *out = v;
    return true;
}

static void i2c_scan(void) {
    bool any = false;
    printf("I");
    for (uint8_t a = 0x08; a < 0x78; a++) {
        uint8_t b;
        watchdog_update();
        if (i2c_read_timeout_us(MCP_I2C, a, &b, 1, false, I2C_TIMEOUT_US) == 1) {
            printf(" %02X", a);
            any = true;
        }
    }
    printf(any ? "\n" : " none\n");
}

static void handle_line(char *line) {
    while (*line == ' ') line++;
    char cmd = (char)toupper((unsigned char)line[0]);
    char *arg = cmd ? line + 1 : line;
    bool query = (*arg == '?');
    unsigned long v, n;

    switch (cmd) {
    case 'L':
        if (query) { printf("L %02X\n", leds); return; }
        if (!parse_num(arg, 16, 0xFF, &v)) break;
        leds = (uint8_t)v;
        printf("OK\n");
        return;
    case 'B':
        if (!query) break;
        printf("B %03X", btn_stable);
        for (int i = 0; i < N_BTN; i++) printf(" %u", press_count[i]);
        printf("\n");
        return;
    case 'E':
        if (!query) break;
        printf("E %d %d\n", (int16_t)enc_pos[0], (int16_t)enc_pos[1]);
        return;
    case 'T': {
        char *p = arg;
        while (*p == ' ') p++;
        if (*p < '1' || *p > '2') break;
        int d = *p++ - '1';
        if (*p != ' ') break;
        while (*p == ' ') p++;
        if (*p < '1' || *p > '4') break;
        int row = *p++ - '1';
        if (*p == ' ') p++;
        else if (*p) break;
        text_set_line(d, row, p, strlen(p));
        printf("OK\n");
        return;
    }
    case 'K': {
        if (query) {
            printf("K %u %u %d %d %d\n", setting[S_BL1], setting[S_BL2], bl_applied[0], bl_applied[1], idle ? 1 : 0);
            return;
        }
        char *sp;
        n = strtoul(arg, &sp, 10);
        if (sp == arg || n < 1 || n > 2 || !parse_num(sp, 10, 100, &v)) break;
        setting_set(S_BL1 + (int)n - 1, (uint16_t)v);
        printf("OK\n");
        return;
    }
    case 'R': {
        char *sp;
        n = strtoul(arg, &sp, 10);
        if (sp == arg || n >= HR_COUNT) break;
        while (*sp == ' ') sp++;
        if (!*sp) { printf("R %lu %u\n", n, mb_get_reg(MB_HOLDING, (uint16_t)n)); return; }
        if (!parse_num(sp, 10, 0xFFFF, &v) || mb_set_reg((uint16_t)n, (uint16_t)v)) break;
        printf("OK\n");
        return;
    }
    case 'I':
        if (!query) break;
        i2c_scan();
        return;
    case 'M': {
        if (query) {
            printf("M %u %lu %lu %lu\n", mb_address(), (unsigned long)mb_baud(),
                   (unsigned long)mb_frames_ok(), (unsigned long)mb_frames_bad_crc());
            return;
        }
        char *sp;
        n = strtoul(arg, &sp, 10);
        unsigned long b = mb_baud();
        while (*sp == ' ') sp++;
        if (*sp && !parse_num(sp, 10, 115200, &b)) break;
        if (sp == arg || !mb_configure((uint8_t)(n > 255 ? 0 : n), (uint32_t)b)) break;
        printf("OK\n");
        return;
    }
    case 'P':
        printf("OK\n");
        return;
    case 'V':
        printf("%s\n", FW_VERSION);
        return;
    case '?':
    case 'H':
        printf("L hh | L? | B? | E? | T d l text | K d level | K? | R a [v] | I? | M a [baud] | M? | P | V?\n");
        return;
    default:
        break;
    }
    printf("ERR %s\n", line);
}

// ---- main loop ------------------------------------------------------------------
static char usb_buf[64];
static size_t usb_len;

static void usb_task(void) {
    int c = getchar_timeout_us(0);
    while (c != PICO_ERROR_TIMEOUT) {
        if (c == '\r' || c == '\n') {
            if (usb_len) {
                usb_buf[usb_len] = 0;
                handle_line(usb_buf);
                usb_len = 0;
            }
        } else if (usb_len < sizeof usb_buf - 1) {
            usb_buf[usb_len++] = (char)c;
        }
        c = getchar_timeout_us(0);
    }
}

static void loop_once(void) {
    watchdog_update();
    usb_task();
    mb_poll();

    uint32_t t = now_ms();
    mcp_task(t);
    if (t != last_sample_ms) {                  // buttons/switches: sample every 1 ms
        last_sample_ms = t;
        buttons_sample(t);
    }
    for (int e = 0; e < 2; e++) {               // any encoder edge counts as activity
        uint32_t n = enc_edges[e];
        if (n != enc_edges_seen[e]) {
            enc_edges_seen[e] = n;
            activity(t);
        }
    }
    bl_task(t);
    lcd_task(t);
    if (set_dirty && t - set_changed_ms >= SET_SAVE_DELAY_MS) {
        set_dirty = false;
        settings_save();
    }
#ifdef PICO_DEFAULT_LED_PIN
    gpio_put(PICO_DEFAULT_LED_PIN, (t / 500) & 1);    // slow blink = running
#endif
}

static void fw_setup(void) {
    io_init();                 // LCD lines, backlights low before anything else
    stdio_init_all();          // USB CDC serial
    settings_load();
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_UI2);
    ui_init();                 // MCP23017 (LEDs off), encoders, backlights, displays
    watchdog_enable(500, true);  // hardware watchdog: a firmware hang resets the Pico
}

int main(void) {
    fw_setup();
    while (true) loop_once();
}
