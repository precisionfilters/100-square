// LEVEL8 firmware for the Raspberry Pi Pico (RP2040), Pico SDK, C.
// 8-probe conductive tank level sensor: AC drive on the common probe,
// synchronous detection of each level probe, per-probe threshold with
// hysteresis, slosh delay, probe-order check, RS485 Modbus RTU and USB serial.
//
// ---- Measurement -------------------------------------------------------------
// A repeating timer ticks at twice the drive frequency (default 1 kHz drive =
// 500 us ticks). Each tick reads the ADC (the selected probe node, just before
// the drive edge) and then toggles the common-probe drive GP27. Per drive
// cycle: swing = sample at the end of the high half - sample at the end of the
// low half, so the node's DC level cancels, and hum that isn't locked to the
// drive averages out. After the 74HC4051 moves to a probe the first 2 cycles
// are thrown away (settling), the next 32 are averaged, then the next fitted
// probe is selected: 34 ms a probe and 272 ms a sweep of 8 at 1 kHz (2.7 s at
// 100 Hz). A tick that comes far too late or too early (interrupts were off,
// e.g. for a flash write) restarts the settling. The drive never stops except
// around our own flash write, and the probes are AC-coupled anyway.
// Swing scale: 4095 counts = 3.3 V peak to peak. Dry ~0, antifreeze ~700-2700,
// water ~2700-4000. The node's 16 Hz high-pass makes readings lower at low
// drive frequencies (about -25 % at 100 Hz), so calibrate at the frequency used.
//
// Per probe: wet when the swing is above its threshold, dry again below
// threshold x hysteresis %. A probe must hold a new state for the slosh delay
// before the reported state changes (its "changing" bit is set meanwhile). The
// first reading after power-up, or after a probe becomes fitted, is reported
// at once. A reported-wet probe above a reported-dry one, for longer than the
// slosh delay, is a probe-order fault (on each wet probe above the gap).
// Level = number of wet probes from probe 1 up without a gap.
// LEDs: on = wet, 1 Hz blink = changing, 5 Hz blink = fault (fault wins).
// Probes above "probes fitted" are not sampled, never wet, no fault, LED off.
// Settings (holding 0-11) are saved in flash 2 s after the last change.
//
// ---- USB serial (CDC) ------------------------------------------------------
// Commands are text lines, ending in CR and/or LF, case-insensitive. Numbers
// are decimal; bit masks are hex, bit 0 = probe 1.
//
//   R?        raw swing of probes 1-8, ADC counts  -> R s1 s2 ... s8
//             (for calibration; probes not fitted read 0)
//   S?        state -> S wet changing fault level   e.g. S 07 08 00 3
//   T n v     threshold of probe n (1-8, 0 = all) = v (1-4095) -> OK
//   T?        -> T t1 t2 ... t8
//   H v       hysteresis, % of the threshold (1-100) -> OK     H? -> H v
//   D v       slosh delay, 0.1 s steps (0-65535)     -> OK     D? -> D v
//   F hz      drive frequency, 100-2000 Hz           -> OK     F? -> F hz
//   N n       probes fitted, 1-8                     -> OK     N? -> N n
//   E v       state-change events on/off (default on)          -> OK
//   M a [b]   Modbus address 1-247 [and baud], saved in flash -> OK
//   M?        -> M address baud good-frames bad-crc-frames
//   P         ping                                   -> OK
//   V?        firmware version
//   ?, H, HELP  list of commands
// Anything else -> ERR <line>.
//
// Unsolicited line from the board (when events are on):
//   S ww cc ff n   wet / changing / fault bits or the level changed
//
// ---- RS485 Modbus RTU (default address 1, 19200 8N1) ---------------------
//   discrete inputs 0-7    probe 1-8 wet (after hysteresis and slosh delay)
//   input register 0       wet bits (bit 0 = probe 1)
//   input register 1       fault bits (probe-order check)
//   input register 2       changing bits (slosh delay running)
//   input register 3       level, 0-8
//   input registers 4-11   raw swing of probe 1-8, ADC counts
//   holding 0-7            threshold of probe 1-8, counts (1-4095, default 300)
//   holding 8              hysteresis, % of threshold (1-100, default 70)
//   holding 9              slosh delay, 0.1 s (0-65535, default 20 = 2 s)
//   holding 10             drive frequency, Hz (100-2000, default 1000)
//   holding 11             probes fitted (1-8, default 8)
//   holding 100 / 101      Modbus address / baud rate / 100 (saved in flash)
//   input 100 / 101 / 102  firmware version / good frames / bad-CRC frames
//   input 103              board type (level8 = MB_BOARD_LEVEL8)
// No coils. Holding 0-11 are saved in flash (2 s after the last change).
//
// Pin map (matches the level8 PCB):
//   LED1-8  = GP2-GP9 (high = on)
//   74HC4051 S0, S1, S2 = GP13, GP14, GP15; its output -> ADC0 (GP26)
//   probe -> 74HC4051 input: P1 Y4, P2 Y6, P3 Y7, P4 Y5, P5 Y3, P6 Y0, P7 Y1, P8 Y2
//   common-probe drive = GP27 (1k + 1u to the common probe)
//   RS485   = GP18 TX (transceiver DI), GP17 RX (RO), GP16 DE (DE + RE#)

#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/adc.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "modbus_rtu.h"
#include "pico/stdlib.h"

#define FW_VERSION "level8 1.0"
#define FW_VERSION_REG 0x0100
#define N_PROBES 8

static const uint LED_PINS[N_PROBES] = {2, 3, 4, 5, 6, 7, 8, 9};   // LED1-8
#define MUX_S0 13
#define MUX_S1 14
#define MUX_S2 15
#define ADC_PIN 26
#define ADC_INPUT 0
#define DRIVE_PIN 27
#define RS485_TX 18
#define RS485_RX 17
#define RS485_DE 16
// 74HC4051 input (Y0-Y7) of probe 1-8, as routed on the board
static const uint8_t PROBE_MUX[N_PROBES] = {4, 6, 7, 5, 3, 0, 1, 2};

#define SETTLE_CYCLES 2      // drive cycles thrown away after switching the mux
#define MEAS_CYCLES 32       // drive cycles averaged per reading
#define SAVE_DELAY_MS 2000u  // settings go to flash this long after the last change

// ---- settings = holding registers 0-11 --------------------------------------
enum { H_THR = 0, H_HYST = 8, H_SLOSH = 9, H_FREQ = 10, H_FITTED = 11, N_HOLD = 12 };
static const uint16_t HOLD_DEFAULT[N_HOLD] = {300, 300, 300, 300, 300, 300, 300, 300,
                                              70, 20, 1000, N_PROBES};
static uint16_t hold[N_HOLD];
static bool dirty;           // changed since the last save
static uint32_t dirty_ms;

static bool hold_ok(uint16_t a, uint16_t v) {
    if (a < H_HYST) return v >= 1 && v <= 4095;
    switch (a) {
    case H_HYST: return v >= 1 && v <= 100;
    case H_SLOSH: return true;
    case H_FREQ: return v >= 100 && v <= 2000;
    case H_FITTED: return v >= 1 && v <= N_PROBES;
    default: return false;
    }
}

// Saved in the 4 kB sector just below the one modbus_rtu.c uses.
#define SET_OFFSET (MB_BOARD_FLASH_TOP - FLASH_SECTOR_SIZE)
#define SET_MAGIC 0x384C564Cu    // "LVL8"
#define SET_VERSION 1

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t count;
    uint16_t hold[N_HOLD];
    uint32_t check;              // FNV-1a over everything above
} settings_t;
_Static_assert(sizeof(settings_t) == 36, "settings layout");

static uint32_t settings_check(const settings_t *s) {
    const uint8_t *p = (const uint8_t *)s;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < offsetof(settings_t, check); i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static void load_settings(void) {
    memcpy(hold, HOLD_DEFAULT, sizeof hold);
    const settings_t *s = (const settings_t *)(XIP_BASE + SET_OFFSET);
    if (s->magic != SET_MAGIC || s->version != SET_VERSION || s->count != N_HOLD ||
        s->check != settings_check(s))
        return;
    for (uint16_t i = 0; i < N_HOLD; i++)
        if (!hold_ok(i, s->hold[i])) return;
    memcpy(hold, s->hold, sizeof hold);
}

// ---- probe drive + synchronous detection (timer interrupt) -----------------
static struct {
    uint32_t half_us;        // tick period = half a drive cycle
    uint32_t last_us;        // time of the previous tick
    int32_t acc;             // sum of (high - low) over the cycles so far
    uint16_t hi;             // sample at the end of the high half
    uint8_t probe;           // probe being read (0-7)
    uint8_t fitted;
    uint8_t settle;          // cycles thrown away so far
    uint8_t n;               // cycles averaged so far
    bool level;              // drive pin now
} drv;
static volatile uint16_t raw_swing[N_PROBES];   // latest reading per probe
static volatile uint32_t raw_count[N_PROBES];   // readings taken (main loop spots new ones)
static repeating_timer_t drive_timer;
static bool drive_running;

static void select_probe(uint8_t p) {
    uint8_t y = PROBE_MUX[p];
    gpio_put(MUX_S0, y & 1u);
    gpio_put(MUX_S1, (y >> 1) & 1u);
    gpio_put(MUX_S2, (y >> 2) & 1u);
}

// Runs in the timer interrupt: short, no printf, no flash.
static bool drive_tick(repeating_timer_t *rt) {
    (void)rt;
    uint32_t now = time_us_32();
    uint16_t s = adc_read();                 // just before the edge
    bool was_high = drv.level;
    drv.level = !was_high;
    gpio_put(DRIVE_PIN, drv.level);

    uint32_t dt = now - drv.last_us;
    drv.last_us = now;
    if (dt < drv.half_us / 2u || dt > drv.half_us + drv.half_us / 2u)
        drv.settle = 0;                      // late or bunched tick: settle again

    if (was_high) {                          // end of the high half
        drv.hi = s;
        return true;
    }
    // end of the low half: one drive cycle complete
    if (drv.settle < SETTLE_CYCLES) {
        drv.settle++;
        return true;
    }
    drv.acc += (int32_t)drv.hi - (int32_t)s;
    if (++drv.n < MEAS_CYCLES) return true;

    int32_t sw = drv.acc / MEAS_CYCLES;
    raw_swing[drv.probe] = (uint16_t)(sw < 0 ? 0 : sw > 4095 ? 4095 : sw);
    raw_count[drv.probe]++;
    drv.probe = (uint8_t)((drv.probe + 1u) % drv.fitted);
    select_probe(drv.probe);
    drv.acc = 0;
    drv.n = 0;
    drv.settle = 0;
    return true;
}

static void drive_stop(void) {
    if (drive_running) cancel_repeating_timer(&drive_timer);
    drive_running = false;
}

// (Re)start the drive with the current frequency and probes fitted. The probe
// being read carries on, but its partial reading starts again.
static void drive_start(void) {
    drive_stop();
    drv.half_us = 500000u / hold[H_FREQ];
    drv.fitted = (uint8_t)hold[H_FITTED];
    if (drv.probe >= drv.fitted) drv.probe = 0;
    drv.acc = 0;
    drv.n = 0;
    drv.settle = 0;
    drv.hi = 0;
    drv.level = false;
    gpio_put(DRIVE_PIN, 0);
    select_probe(drv.probe);
    drv.last_us = time_us_32();
    drive_running = add_repeating_timer_us(-(int64_t)drv.half_us, drive_tick, NULL, &drive_timer);
}

static void save_settings(void) {
    static uint8_t page[FLASH_PAGE_SIZE];
    settings_t s;
    memset(&s, 0, sizeof s);
    s.magic = SET_MAGIC;
    s.version = SET_VERSION;
    s.count = N_HOLD;
    memcpy(s.hold, hold, sizeof s.hold);
    s.check = settings_check(&s);
    if (memcmp((const void *)(XIP_BASE + SET_OFFSET), &s, sizeof s) == 0) return;   // spare the flash
    memset(page, 0xFF, sizeof page);
    memcpy(page, &s, sizeof s);
    drive_stop();                            // no ticks piling up while interrupts are off
    watchdog_update();
    uint32_t irq = save_and_disable_interrupts();   // nothing may run from flash now
    flash_range_erase(SET_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(SET_OFFSET, page, FLASH_PAGE_SIZE);
    restore_interrupts(irq);
    drive_start();
}

// ---- probe states (main loop) ----------------------------------------------
typedef struct {
    bool primed;             // has had its first reading
    bool raw_wet;            // threshold + hysteresis, before the slosh delay
    bool wet;                // reported
    bool changing;           // raw_wet != wet since change_ms
    bool order_bad;          // wet above a dry probe since order_ms
    bool fault;
    uint32_t change_ms, order_ms;
    uint32_t seen;           // raw_count already handled
} probe_t;
static probe_t pr[N_PROBES];
static bool events_on = true;

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static uint8_t fitted(void) { return (uint8_t)hold[H_FITTED]; }

static uint16_t wet_bits(void) {
    uint16_t v = 0;
    for (int p = 0; p < N_PROBES; p++) v |= (uint16_t)(pr[p].wet << p);
    return v;
}
static uint16_t changing_bits(void) {
    uint16_t v = 0;
    for (int p = 0; p < N_PROBES; p++) v |= (uint16_t)(pr[p].changing << p);
    return v;
}
static uint16_t fault_bits(void) {
    uint16_t v = 0;
    for (int p = 0; p < N_PROBES; p++) v |= (uint16_t)(pr[p].fault << p);
    return v;
}

static uint16_t level(void) {
    uint16_t n = 0;
    while (n < fitted() && pr[n].wet) n++;
    return n;
}

static uint16_t raw_of(int p) { return p < fitted() ? raw_swing[p] : 0; }

// Forget probes that are no longer fitted. Only while the drive is stopped.
static void clear_unfitted(void) {
    for (int p = fitted(); p < N_PROBES; p++) {
        memset(&pr[p], 0, sizeof pr[p]);
        raw_swing[p] = 0;
        raw_count[p] = 0;
    }
}

static void probe_reading(int p, uint16_t sw, uint32_t t) {
    probe_t *q = &pr[p];
    uint16_t thr = hold[H_THR + p];
    if (sw > thr) q->raw_wet = true;
    else if ((uint32_t)sw * 100u < (uint32_t)thr * hold[H_HYST]) q->raw_wet = false;
    if (!q->primed) {                        // first reading: report it at once
        q->primed = true;
        q->wet = q->raw_wet;
        q->changing = false;
    } else if (q->raw_wet == q->wet) {
        q->changing = false;                 // back where it was: slosh, not a change
    } else if (!q->changing) {
        q->changing = true;
        q->change_ms = t;
    }
}

static void update_probes(uint32_t t) {
    uint8_t nf = fitted();
    uint32_t slosh_ms = (uint32_t)hold[H_SLOSH] * 100u;
    for (int p = 0; p < nf; p++) {
        uint32_t c = raw_count[p];
        if (c != pr[p].seen) {
            pr[p].seen = c;
            probe_reading(p, raw_swing[p], t);
        }
        if (pr[p].changing && t - pr[p].change_ms >= slosh_ms) {
            pr[p].wet = pr[p].raw_wet;
            pr[p].changing = false;
        }
    }
    // probe-order check: every wet probe above the lowest dry one
    uint16_t gap = level();
    for (int p = 0; p < nf; p++) {
        if (pr[p].wet && p > gap) {
            if (!pr[p].order_bad) {
                pr[p].order_bad = true;
                pr[p].order_ms = t;
            }
            if (t - pr[p].order_ms >= slosh_ms) pr[p].fault = true;
        } else {
            pr[p].order_bad = false;
            pr[p].fault = false;
        }
    }
}

static void update_leds(uint32_t t) {
    for (int p = 0; p < N_PROBES; p++) {
        bool on = false;
        if (p < fitted()) {
            if (pr[p].fault) on = (t / 100u) & 1u;           // 5 Hz
            else if (pr[p].changing) on = (t / 500u) & 1u;   // 1 Hz
            else on = pr[p].wet;
        }
        gpio_put(LED_PINS[p], on);
    }
#ifdef PICO_DEFAULT_LED_PIN
    gpio_put(PICO_DEFAULT_LED_PIN, (t / 500u) & 1u);         // slow blink: running
#endif
}

// Change a setting (holding register a). False if the value isn't allowed.
static bool set_hold(uint16_t a, uint16_t v) {
    if (a >= N_HOLD || !hold_ok(a, v)) return false;
    if (hold[a] == v) return true;
    hold[a] = v;
    dirty = true;
    dirty_ms = now_ms();
    if (a == H_FREQ || a == H_FITTED) {      // new tick rate or probe list
        drive_stop();
        clear_unfitted();
        drive_start();
    }
    return true;
}

static void io_init(void) {
    for (int i = 0; i < N_PROBES; i++) {     // LEDs off
        gpio_init(LED_PINS[i]);
        gpio_put(LED_PINS[i], 0);
        gpio_set_dir(LED_PINS[i], GPIO_OUT);
    }
    gpio_init(DRIVE_PIN);                    // drive low until the timer runs
    gpio_put(DRIVE_PIN, 0);
    gpio_set_dir(DRIVE_PIN, GPIO_OUT);
    const uint mux[3] = {MUX_S0, MUX_S1, MUX_S2};
    for (int i = 0; i < 3; i++) {
        gpio_init(mux[i]);
        gpio_put(mux[i], 0);
        gpio_set_dir(mux[i], GPIO_OUT);
    }
#ifdef PICO_DEFAULT_LED_PIN
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
#endif
}

// ---- Modbus data model (see modbus_rtu.h) ----------------------------------
uint16_t mb_count(uint8_t table) {
    switch (table) {
    case MB_COILS: return 0;
    case MB_DISCRETE: return N_PROBES;
    case MB_HOLDING: return N_HOLD;
    default: return 4 + N_PROBES;            // MB_INPUT
    }
}

bool mb_get_bit(uint8_t table, uint16_t a) {
    return table == MB_DISCRETE && a < N_PROBES && pr[a].wet;
}

void mb_set_coil(uint16_t a, bool on) { (void)a; (void)on; }   // no coils

uint16_t mb_get_reg(uint8_t table, uint16_t a) {
    if (table == MB_HOLDING) return hold[a];
    switch (a) {
    case 0: return wet_bits();
    case 1: return fault_bits();
    case 2: return changing_bits();
    case 3: return level();
    default: return raw_of(a - 4);
    }
}

uint8_t mb_set_reg(uint16_t a, uint16_t v) { return set_hold(a, v) ? 0 : MB_EX_VALUE; }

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

static void print_help(void) {
    printf("R? | S? | T n v | T? | H v | H? | D v | D? | F hz | F? | N n | N? | E 0/1 | "
           "M a [baud] | M? | P | V?\n");
}

static void print_state(void) {
    printf("S %02X %02X %02X %u\n", wet_bits(), changing_bits(), fault_bits(), level());
}

// "X?" prints setting a, "X v" sets it.
static bool setting_cmd(char c, uint16_t a, const char *arg) {
    unsigned long v;
    if (*arg == '?') {
        printf("%c %u\n", c, hold[a]);
        return true;
    }
    if (!parse_num(arg, 10, 0xFFFF, &v) || !set_hold(a, (uint16_t)v)) return false;
    printf("OK\n");
    return true;
}

static void handle_line(char *line) {
    for (char *p = line; *p; p++) *p = (char)toupper((unsigned char)*p);
    while (*line == ' ') line++;
    char cmd = line[0];
    char *arg = line + 1;
    bool query = (*arg == '?');
    unsigned long v, n;

    if (strcmp(line, "HELP") == 0 || strcmp(line, "?") == 0 || strcmp(line, "H") == 0) {
        print_help();
        return;
    }

    switch (cmd) {
    case 'R':
        if (!query && *arg) break;
        printf("R");
        for (int p = 0; p < N_PROBES; p++) printf(" %u", raw_of(p));
        printf("\n");
        return;
    case 'S':
        if (!query && *arg) break;
        print_state();
        return;
    case 'T': {
        if (query || !*arg) {
            printf("T");
            for (int p = 0; p < N_PROBES; p++) printf(" %u", hold[H_THR + p]);
            printf("\n");
            return;
        }
        char *sp;
        n = strtoul(arg, &sp, 10);
        if (sp == arg || n > N_PROBES || !parse_num(sp, 10, 0xFFFF, &v) || !hold_ok(H_THR, (uint16_t)v))
            break;
        for (int p = 0; p < N_PROBES; p++)
            if (n == 0 || (unsigned long)p == n - 1) set_hold((uint16_t)(H_THR + p), (uint16_t)v);
        printf("OK\n");
        return;
    }
    case 'H':
        if (setting_cmd(cmd, H_HYST, arg)) return;
        break;
    case 'D':
        if (setting_cmd(cmd, H_SLOSH, arg)) return;
        break;
    case 'F':
        if (setting_cmd(cmd, H_FREQ, arg)) return;
        break;
    case 'N':
        if (setting_cmd(cmd, H_FITTED, arg)) return;
        break;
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
    default:
        break;
    }
    printf("ERR %s\n", line);
}

static void usb_poll(void) {
    static char buf[64];
    static size_t len;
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
}

// ---- start-up and main loop ------------------------------------------------
static void board_init(void) {
    io_init();                 // LEDs off, drive low before anything else
    stdio_init_all();          // USB CDC serial
    load_settings();
    adc_init();
    adc_gpio_init(ADC_PIN);
    adc_select_input(ADC_INPUT);
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_LEVEL8);
    drive_start();
}

static void board_poll(void) {
    static uint32_t last_state = 0xFFFFFFFFu;
    usb_poll();
    mb_poll();

    uint32_t t = now_ms();
    update_probes(t);
    update_leds(t);

    uint32_t state = wet_bits() | (uint32_t)changing_bits() << 8 | (uint32_t)fault_bits() << 16 |
                     (uint32_t)level() << 24;
    if (state != last_state) {
        last_state = state;
        if (events_on && stdio_usb_connected()) print_state();
    }

    if (dirty && t - dirty_ms >= SAVE_DELAY_MS) {
        dirty = false;
        save_settings();
    }
}

int main(void) {
    board_init();
    watchdog_enable(500, true);  // hardware watchdog: a firmware hang resets the Pico

    while (true) {
        watchdog_update();
        board_poll();
    }
}
