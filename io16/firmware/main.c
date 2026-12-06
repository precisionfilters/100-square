// IO16 firmware for the Raspberry Pi Pico (RP2040), Pico SDK, C.
// 7 inputs, 16 sinking outputs, RS485 Modbus RTU and a USB serial port.
//
// ---- USB serial (CDC) ------------------------------------------------------
// Commands are text lines, ending in CR and/or LF, case-insensitive. Values
// are hex, bit 0 = channel 1.
//
//   O hhhh    set all 16 outputs        -> OK
//   O?        read back the outputs     -> O hhhh
//   S n v     set output n (1-16) to v  -> OK
//   I?        read the 7 inputs         -> I hh
//   W ms      comms watchdog: all outputs off if no command (USB or Modbus)
//             for ms (0 = off, the default)              -> OK     W? -> W ms
//   D ms      input debounce time       -> OK          D? -> D ms
//   E v       input change events on/off (default on)  -> OK
//   M a [b]   Modbus address 1-247 [and baud], saved in flash -> OK
//   M?        -> M address baud good-frames bad-crc-frames
//   P         ping (also feeds the watchdog)           -> OK
//   V?        firmware version
//
// Unsolicited lines from the board:
//   I hh        debounced inputs changed (when events are on)
//   ! WATCHDOG  the comms watchdog switched all outputs off
//
// ---- RS485 Modbus RTU (default address 1, 19200 8N1) ---------------------
//   coils 0-15             OUT1-16 (read 01, write 05 / 15)
//   discrete inputs 0-6    IN1-7 (debounced)
//   input register 0       IN1-7 as bits
//   holding register 0     OUT1-16 as bits
//   holding register 1     comms watchdog in 0.1 s steps (0 = off)
//   holding register 2     input debounce, ms
//   holding 100 / 101      Modbus address / baud rate / 100 (saved in flash)
//   input 100 / 101 / 102  firmware version / good frames / bad-CRC frames
//   input 103              board type (io16 = MB_BOARD_IO16)
//
// Pin map (matches the io16 PCB):
//   OUT1-8  = GP15 down to GP8 -> ULN2803A (U2)
//   OUT9-16 = GP0-GP7          -> ULN2803A (U3)
//   IN1-7   = GP26, GP22, GP21, GP20, GP19, GP18, GP17
//   RS485   = GP27 TX (transceiver DI), GP28 RX (RO), GP16 DE (DE + RE#)

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/watchdog.h"
#include "modbus_rtu.h"
#include "pico/stdlib.h"

#define FW_VERSION "io16 2.1"
#define FW_VERSION_REG 0x0201
#define N_OUT 16
#define N_IN 7

static const uint OUT_PINS[N_OUT] = {15, 14, 13, 12, 11, 10, 9, 8,   // OUT1-8
                                     0, 1, 2, 3, 4, 5, 6, 7};        // OUT9-16
static const uint IN_PINS[N_IN] = {26, 22, 21, 20, 19, 18, 17};
#define RS485_TX 27
#define RS485_RX 28
#define RS485_DE 16

static uint16_t outputs;
static uint8_t in_stable, in_last_raw;
static uint32_t in_raw_since_ms;
static uint32_t debounce_ms = 20;
static bool events_on = true;
static uint32_t comm_timeout_ms = 0;   // 0 = comms watchdog off
static uint32_t last_cmd_ms;

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static void set_outputs(uint16_t v) {
    outputs = v;
    for (int i = 0; i < N_OUT; i++) gpio_put(OUT_PINS[i], (v >> i) & 1u);
}

static uint8_t read_inputs_raw(void) {
    uint8_t v = 0;
    for (int i = 0; i < N_IN; i++)
        if (gpio_get(IN_PINS[i])) v |= (uint8_t)(1u << i);
    return v;
}

static void io_init(void) {
    for (int i = 0; i < N_OUT; i++) {
        gpio_init(OUT_PINS[i]);            // input, output latch = 0
        gpio_put(OUT_PINS[i], 0);
        gpio_set_dir(OUT_PINS[i], GPIO_OUT);
    }
    for (int i = 0; i < N_IN; i++) {
        gpio_init(IN_PINS[i]);
        gpio_set_dir(IN_PINS[i], GPIO_IN);
        gpio_pull_down(IN_PINS[i]);        // an open input reads 0
    }
    set_outputs(0);
    in_stable = in_last_raw = read_inputs_raw();
    in_raw_since_ms = now_ms();
#ifdef PICO_DEFAULT_LED_PIN
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
#endif
}

// ---- Modbus data model (see modbus_rtu.h) ----------------------------------
uint16_t mb_count(uint8_t table) {
    switch (table) {
    case MB_COILS: return N_OUT;
    case MB_DISCRETE: return N_IN;
    case MB_HOLDING: return 3;
    default: return 1;                       // MB_INPUT
    }
}

bool mb_get_bit(uint8_t table, uint16_t a) {
    return table == MB_COILS ? (outputs >> a) & 1u : (in_stable >> a) & 1u;
}

void mb_set_coil(uint16_t a, bool on) {
    uint16_t bit = (uint16_t)(1u << a);
    set_outputs(on ? (outputs | bit) : (outputs & (uint16_t)~bit));
}

uint16_t mb_get_reg(uint8_t table, uint16_t a) {
    if (table == MB_INPUT) return in_stable;
    switch (a) {
    case 0: return outputs;
    case 1: return (uint16_t)(comm_timeout_ms / 100u);
    default: return (uint16_t)debounce_ms;
    }
}

uint8_t mb_set_reg(uint16_t a, uint16_t v) {
    switch (a) {
    case 0: set_outputs(v); return 0;
    case 1: comm_timeout_ms = (uint32_t)v * 100u; return 0;
    default:
        if (v > 10000) return MB_EX_VALUE;
        debounce_ms = v;
        return 0;
    }
}

void mb_on_request(void) { last_cmd_ms = now_ms(); }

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

static void handle_line(char *line) {
    for (char *p = line; *p; p++) *p = (char)toupper((unsigned char)*p);
    while (*line == ' ') line++;
    char cmd = line[0];
    char *arg = line + 1;
    bool query = (*arg == '?');
    unsigned long v, n;

    last_cmd_ms = now_ms();

    switch (cmd) {
    case 'O':
        if (query || !*arg) { printf("O %04X\n", outputs); return; }
        if (!parse_num(arg, 16, 0xFFFF, &v)) break;
        set_outputs((uint16_t)v);
        printf("OK\n");
        return;
    case 'S': {
        char *sp;
        n = strtoul(arg, &sp, 10);
        if (n < 1 || n > N_OUT || !parse_num(sp, 10, 1, &v)) break;
        mb_set_coil((uint16_t)(n - 1), v != 0);
        printf("OK\n");
        return;
    }
    case 'I':
        if (query || !*arg) { printf("I %02X\n", in_stable); return; }
        break;
    case 'W':
        if (query) { printf("W %lu\n", (unsigned long)comm_timeout_ms); return; }
        if (!parse_num(arg, 10, 3600000, &v)) break;
        comm_timeout_ms = (uint32_t)v;
        printf("OK\n");
        return;
    case 'D':
        if (query) { printf("D %lu\n", (unsigned long)debounce_ms); return; }
        if (!parse_num(arg, 10, 10000, &v)) break;
        debounce_ms = (uint32_t)v;
        printf("OK\n");
        return;
    case 'E':
        if (!parse_num(arg, 10, 1, &v)) break;
        events_on = v != 0;
        printf("OK\n");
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
        printf("O hhhh | O? | S n v | I? | W ms | W? | D ms | D? | E 0/1 | M a [baud] | M? | P | V?\n");
        return;
    default:
        break;
    }
    printf("ERR %s\n", line);
}

int main(void) {
    io_init();                 // outputs off before anything else
    stdio_init_all();          // USB CDC serial
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_IO16);
    watchdog_enable(500, true);  // hardware watchdog: a firmware hang resets the Pico (outputs off)

    char buf[64];
    size_t len = 0;
    uint32_t last_sample = now_ms();
    last_cmd_ms = now_ms();

    while (true) {
        watchdog_update();

        // --- USB serial input ----------------------------------------------
        int c = getchar_timeout_us(0);
        while (c != PICO_ERROR_TIMEOUT) {
            if (c == '\r' || c == '\n') {
                if (len) {
                    buf[len] = 0;
                    handle_line(buf);
                    len = 0;
                }
            } else if (len < sizeof buf - 1) {
                buf[len++] = (char)c;
            }
            c = getchar_timeout_us(0);
        }

        // --- RS485 Modbus ---------------------------------------------------
        mb_poll();

        uint32_t t = now_ms();

        // --- inputs: sample every 1 ms, debounce, report changes -----------
        if (t != last_sample) {
            last_sample = t;
            uint8_t raw = read_inputs_raw();
            if (raw != in_last_raw) {
                in_last_raw = raw;
                in_raw_since_ms = t;
            } else if (raw != in_stable && t - in_raw_since_ms >= debounce_ms) {
                in_stable = raw;
                if (events_on && stdio_usb_connected()) printf("I %02X\n", in_stable);
            }
        }

        // --- comms watchdog ---------------------------------------------
        if (comm_timeout_ms && outputs && t - last_cmd_ms > comm_timeout_ms) {
            set_outputs(0);
            if (stdio_usb_connected()) printf("! WATCHDOG\n");
        }

#ifdef PICO_DEFAULT_LED_PIN
        // onboard LED: slow blink when idle, solid while any output is on
        gpio_put(PICO_DEFAULT_LED_PIN, outputs ? 1 : ((t / 500) & 1));
#endif
    }
}
