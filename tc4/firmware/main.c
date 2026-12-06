// TC4 (I/O + thermocouple) firmware for the Raspberry Pi Pico (RP2040), Pico SDK, C.
// 8 inputs, 8 sinking outputs, 4 type-K thermocouples, RS485 Modbus RTU and
// a USB serial port.
//
// ---- USB serial (CDC) ------------------------------------------------------
// Commands are text lines, ending in CR and/or LF, case-insensitive. Values
// are hex, bit 0 = channel 1.
//
//   O hh      set all 8 outputs         -> OK
//   O?        read back the outputs     -> O hh
//   S n v     set output n (1-8) to v   -> OK
//   I?        read the 8 inputs         -> I hh
//   T?        thermocouples TC1-TC4     -> T 23.25 24.00 OC 81.50   (deg C; or a fault:
//             OC = open, SCG = shorted to GND, SCV = shorted to VCC, ERR = no reply)
//   J?        cold-junction (board) temperature at each MAX31855 -> J 24.06 ...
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
//   coils 0-7              OUT1-8 (read 01, write 05 / 15)
//   discrete inputs 0-7    IN1-8 (debounced)
//   input register 0       IN1-8 as bits
//   input registers 1-4    TC1-TC4 in 0.1 deg C, signed (-32768 = fault, see 5-8)
//   input registers 5-8    TC1-TC4 fault: 0 OK, 1 open, 2 short to GND,
//                          4 short to VCC, 8 converter not answering
//   input registers 9-12   cold junction (converter) of TC1-TC4 in 0.01 deg C, signed
//   holding register 0     OUT1-8 as bits
//   holding register 1     comms watchdog in 0.1 s steps (0 = off)
//   holding register 2     input debounce, ms
//   holding 100 / 101      Modbus address / baud rate / 100 (saved in flash)
//   input 100 / 101 / 102  firmware version / good frames / bad-CRC frames
//   input 103              board type (tc4 = MB_BOARD_TC4)
//
// Pin map (matches the tc4 PCB):
//   OUT1-8  = GP15 down to GP8 -> ULN2803A (U2)
//   TC1-4   = MAX31855K on SPI0: SCK GP2, SO GP0; chip selects GP1, GP3, GP5, GP6
//   IN1-8   = GP26, GP22, GP21, GP20, GP19, GP18, GP17, GP16
//   RS485   = GP27 TX (transceiver DI), GP28 RX (RO), GP7 DE (DE + RE#)
//   GP4 spare

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/spi.h"
#include "hardware/watchdog.h"
#include "modbus_rtu.h"
#include "pico/stdlib.h"

#define FW_VERSION "tc4 2.2"
#define FW_VERSION_REG 0x0202
#define N_OUT 8
#define N_IN 8

static const uint OUT_PINS[N_OUT] = {15, 14, 13, 12, 11, 10, 9, 8};   // OUT1-8

#define TC_SPI spi0
#define TC_SCK 2
#define TC_SO 0
static const uint TC_CS[4] = {1, 3, 5, 6};
static const uint IN_PINS[N_IN] = {26, 22, 21, 20, 19, 18, 17, 16};
#define RS485_TX 27
#define RS485_RX 28
#define RS485_DE 7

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

// ---- thermocouples (MAX31855K) ------------------------------------------
static void tc_init(void) {
    spi_init(TC_SPI, 1000 * 1000);                 // MAX31855: SCK up to 5 MHz
    spi_set_format(TC_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(TC_SCK, GPIO_FUNC_SPI);
    gpio_set_function(TC_SO, GPIO_FUNC_SPI);        // MISO; no MOSI needed
    for (int i = 0; i < 4; i++) {
        gpio_init(TC_CS[i]);
        gpio_put(TC_CS[i], 1);                      // chip selects idle high
        gpio_set_dir(TC_CS[i], GPIO_OUT);
    }
}

// Raw 32-bit frame from converter n (0-3).
static uint32_t tc_read(int n) {
    uint8_t b[4];
    gpio_put(TC_CS[n], 0);
    sleep_us(1);
    spi_read_blocking(TC_SPI, 0, b, 4);
    gpio_put(TC_CS[n], 1);
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
}

// Fault code of a frame: 0 OK, 1 open, 2 short to GND, 4 short to VCC, 8 no reply.
static uint16_t tc_fault(uint32_t raw) {
    if (raw == 0 || raw == 0xFFFFFFFFu) return 8;                     // nothing answering
    if (raw & 0x00010000u) return (raw & 7u) ? (uint16_t)(raw & 7u) : 8;   // fault bit D16
    return 0;
}

// Cold-junction (chip) temperature (bits 15-4, signed, 0.0625 C) in hundredths.
static int32_t cj_centi(uint32_t raw) { return ((int32_t)(raw << 16) >> 20) * 625 / 100; }

// ---- type K linearisation (NIST ITS-90, Monograph 175) ----
// The MAX31855 assumes a straight 41.276 uV/C, so its reading is off by -3 to
// +6.5 C over 250-700 C and +58 C at -200 C. Undo that: recover the junction
// voltage, add the cold junction's own voltage from the NIST table, and invert
// the NIST curve. Good to 0.05 C against the table from -200 to +1372 C.
static double poly(const double *c, int n, double x) {
    double y = 0;
    while (n--) y = y * x + c[n];
    return y;
}
// E(t) in mV, t in C
static double tck_mv(double t) {
    static const double neg[] = {0, 0.394501280250E-01, 0.236223735980E-04,
        -0.328589067840E-06, -0.499048287770E-08, -0.675090591730E-10,
        -0.574103274280E-12, -0.310888728940E-14, -0.104516093650E-16,
        -0.198892668780E-19, -0.163226974860E-22};
    static const double pos[] = {-0.176004136860E-01, 0.389212049750E-01,
        0.185587700320E-04, -0.994575928740E-07, 0.318409457190E-09,
        -0.560728448890E-12, 0.560750590590E-15, -0.320207200030E-18,
        0.971511471520E-22, -0.121047212750E-25};
    if (t < 0) return poly(neg, 11, t);
    double u = t - 126.9686;
    return poly(pos, 10, t) + 0.1185976 * exp(-0.0001183432 * u * u);
}
// t(E) in C, E in mV
static double tck_degc(double mv) {
    static const double d1[] = {0, 2.5173462E+01, -1.1662878, -1.0833638,
        -8.9773540E-01, -3.7342377E-01, -8.6632643E-02, -1.0450598E-02, -5.1920577E-04};
    static const double d2[] = {0, 2.508355E+01, 7.860106E-02, -2.503131E-01,
        8.315270E-02, -1.228034E-02, 9.804036E-04, -4.413030E-05, 1.057734E-06, -1.052755E-08};
    static const double d3[] = {-1.318058E+02, 4.830222E+01, -1.646031, 5.464731E-02,
        -9.650715E-04, 8.802193E-06, -3.110810E-08};
    if (mv < 0) return poly(d1, 9, mv);
    if (mv < 20.644) return poly(d2, 10, mv);
    return poly(d3, 7, mv);
}

// Linearised thermocouple temperature in hundredths of a degree, from the
// converter's reading (bits 31-18, signed, 0.25 C) and its cold junction.
static int32_t tc_centi(uint32_t raw) {
    double t_chip = ((int32_t)raw >> 18) * 0.25;            // arithmetic shift
    double t_cj = ((int32_t)(raw << 16) >> 20) * 0.0625;
    double mv = (t_chip - t_cj) * 0.041276 + tck_mv(t_cj);
    double c = tck_degc(mv) * 100.0;
    return (int32_t)(c >= 0 ? c + 0.5 : c - 0.5);
}

// Print a temperature given in hundredths of a degree, e.g. -1.25 or 23.50.
static void print_centi(int32_t c) {
    if (c < 0) { putchar('-'); c = -c; }
    printf("%ld.%02ld", (long)(c / 100), (long)(c % 100));
}

static void print_tc(uint32_t raw) {
    switch (tc_fault(raw)) {
    case 0: print_centi(tc_centi(raw)); break;
    case 1: printf("OC"); break;
    case 2: printf("SCG"); break;
    case 4: printf("SCV"); break;
    case 8: printf("ERR"); break;
    default: printf("FAULT"); break;
    }
}

static void print_cj(uint32_t raw) {
    if (raw == 0xFFFFFFFFu) { printf("ERR"); return; }
    print_centi(cj_centi(raw));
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
    tc_init();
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
    default: return 13;                      // MB_INPUT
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
    if (table == MB_INPUT) {
        if (a == 0) return in_stable;
        uint32_t raw = tc_read((a - 1) % 4);
        if (a <= 4) {                        // temperature, 0.1 C rounded
            if (tc_fault(raw)) return 0x8000;
            int32_t c = tc_centi(raw);
            return (uint16_t)(int16_t)((c + (c >= 0 ? 5 : -5)) / 10);
        }
        if (a <= 8) return tc_fault(raw);
        return raw == 0xFFFFFFFFu ? 0x8000 : (uint16_t)(int16_t)cj_centi(raw);
    }
    switch (a) {
    case 0: return outputs;
    case 1: return (uint16_t)(comm_timeout_ms / 100u);
    default: return (uint16_t)debounce_ms;
    }
}

uint8_t mb_set_reg(uint16_t a, uint16_t v) {
    switch (a) {
    case 0:
        if (v > 0xFF) return MB_EX_VALUE;
        set_outputs(v);
        return 0;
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
        if (query || !*arg) { printf("O %02X\n", outputs); return; }
        if (!parse_num(arg, 16, 0xFF, &v)) break;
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
    case 'T':
    case 'J':
        if (query || !*arg) {
            putchar(cmd);
            for (int i = 0; i < 4; i++) {
                putchar(' ');
                uint32_t raw = tc_read(i);
                if (cmd == 'T') print_tc(raw); else print_cj(raw);
            }
            putchar('\n');
            return;
        }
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
        printf("O hh | O? | S n v | I? | T? | J? | W ms | W? | D ms | D? | E 0/1 | M a [baud] | M? | P | V?\n");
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
    mb_set_board_id(MB_BOARD_TC4);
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
