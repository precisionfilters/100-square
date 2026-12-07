// LEVEL16 firmware for the Raspberry Pi Pico (RP2040), Pico SDK, C.
// 16 conductive tank-level probes in two PROBE banks (J1 = probes 1-8, J2 =
// 9-16), grouped into up to 4 tanks, RS485 Modbus RTU and USB serial. The
// probe half of the retired tank5 (archive/tank5/), with a fourth tank; it
// replaces level8. Register map: ../../lib/firmware/REGISTERS.md (level16).
//
// ---- Measurement ---------------------------------------------------------------
// level8's circuit twice over, two 74HC4051s sharing the select lines: a
// repeating timer ticks at twice the drive frequency (1 kHz drive = 500 us
// ticks). Each tick reads ADC0 (U2, probes 1-8) and ADC2 (U3, probes 9-16),
// just before the drive edge, then toggles the common drive GP27. Swing =
// sample at the end of the high half - sample at the end of the low half, so
// the node's DC level cancels and hum not locked to the drive averages out.
// After the switches move, 2 drive cycles are thrown away and 32 averaged, so
// both banks' probes on that channel (Y0-Y7) are read together: 34 ms a
// channel, 272 ms a sweep of all 16 at 1 kHz. Channels with no probe in use
// are skipped. A late or bunched tick (interrupts were off) restarts the
// settling. 4095 counts = 3.3 V peak to peak. Dry ~0, antifreeze ~700-2700,
// water ~2700-4000; readings drop at low drive frequencies (about -25 % at
// 100 Hz), so set thresholds at the frequency used.
//
// Each probe belongs to tank 1-4 or to none (holding 16-31, kept in flash);
// within a tank its probes count up from the lowest-numbered one (the
// bottom). Probes in no tank are not sampled, read 0, are never wet.
// Per probe: wet above its threshold, dry below threshold x hysteresis %; a
// new state must last the slosh delay before it is reported (its "changing"
// bit is set meanwhile). The first reading after power-up, or after a probe
// joins a tank, is reported at once. Per tank: level = wet probes from the
// bottom without a gap; a wet probe above a dry one in the same tank, for
// longer than the slosh delay, is a probe-order fault (on each wet probe
// above the gap). A broken common wire makes every tank read empty.
//
// ---- USB serial (CDC) ------------------------------------------------------
// Commands are text lines, ending in CR and/or LF, case-insensitive. Numbers
// are decimal; bit masks are hex, bit 0 = probe 1.
//
//   R?          raw swing of probes 1-16, ADC counts -> R s1 ... s16
//               (probes in no tank read 0)
//   S?          state -> S wet changing fault level1 level2 level3 level4
//               e.g. S 0313 0000 0000 2 1 2 0
//   G?          tank of each probe -> G t1 ... t16 (0 = not used)
//   G p t       probe p (1-16) belongs to tank t (0-4)            -> OK
//   T?          thresholds -> T t1 ... t16
//   T n v       threshold of probe n (1-16, 0 = all) = v (1-4095)  -> OK
//   SET a v     write holding register a (0-35, same checks as Modbus) -> OK
//   GET a       read holding register a                           -> GET a v
//   SAVE        settings to flash now                             -> OK
//   E v         state-change events on/off (default on)           -> OK
//   M a [b]     Modbus address 1-247 [and baud], saved in flash   -> OK
//   M?          -> M address baud good-frames bad-crc-frames
//   P           ping                                              -> OK
//   V?          firmware version
//   ?, H, HELP  list of commands
// Anything else -> ERR <line>.
// Unsolicited line (events on): S ... as S?, when a probe or a level changes.
//
// ---- RS485 Modbus RTU (default address 1, 19200 8N1) ---------------------
//   discrete 0-15    probe 1-16 wet (after hysteresis and slosh delay)
//   input 0-2        wet / fault / changing bits (bit 0 = probe 1)
//   input 3-6        tank 1-4 level;  7-10  probes in tank 1-4
//   input 11         tank fault bits (bit 0 = tank 1 has a probe-order fault)
//   input 12-27      raw swing of probe 1-16, ADC counts (0 for a probe in no tank)
//   holding 0-15     threshold of probe 1-16 (1-4095, default 300)
//   holding 16-31    tank of probe 1-16 (0-4; default 1-4 tank 1, 5-8 tank 2,
//                    9-12 tank 3, 13-16 tank 4)
//   holding 32-34    hysteresis % (1-100, 70), slosh delay 0.1 s (20), drive Hz
//                    (100-2000, 1000)
//   holding 35       command (reads 0): 99 load defaults
//   holding 100 / 101, input 100-103: the series' (board type 12)
// No coils. Holding 0-34 are saved in flash 2 s after the last change.
//
// Pin map (matches level16/build_level16.py):
//   74HC4051 S0, S1, S2 = GP13, GP14, GP15 (U2 and U3)
//   RS485  = GP18 TX (module DI), GP17 RX (RO), GP16 DE (DE + RE#)
//   U2 out = GP26 (ADC0), probes 1-8; U3 out = GP28 (ADC2), probes 9-16
//   common-probe drive = GP27 (1k + 1u to both banks' commons)
//   LED    = GP25 (the Pico's): 1 Hz blink = running, 5 Hz = a probe-order fault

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

#define FW_VERSION "level16 1.0"
#define FW_VERSION_REG 0x0100
#define N_PROBES 16
#define N_TANKS 4

// ---- pins (level16/build_level16.py, PICO_LEFT / PICO_RIGHT) ----------------
#define MUX_S0 13                // MS0
#define MUX_S1 14                // MS1
#define MUX_S2 15                // MS2
#define RS485_DE 16              // DE485
#define RS485_RX 17              // RX485
#define RS485_TX 18              // TX485
#define AIN1_PIN 26              // AIN1: U2, probes 1-8
#define DRIVE_PIN 27             // COMD
#define AIN2_PIN 28              // AIN2: U3, probes 9-16
#define AIN1_INPUT 0             // ADC0 = GP26
#define AIN2_INPUT 2             // ADC2 = GP28

// 74HC4051 input (Y0-Y7) of each probe, as routed (build_level16.py MUX_PIN_U2
// for U2, MUX_PIN for U3): U2 (probes 1-8) has its own order, U3 (9-16) is
// level8's.
static const uint8_t PROBE_MUX[N_PROBES] = {5, 3, 7, 0, 1, 6, 2, 4,
                                            4, 6, 7, 5, 3, 0, 1, 2};

#define SETTLE_CYCLES 2          // drive cycles thrown away after switching
#define MEAS_CYCLES 32           // drive cycles averaged per reading
#define SAVE_DELAY_MS 2000u      // settings go to flash this long after the last change

// ---- settings = holding registers 0-35 ---------------------------------------
enum {
    H_THR = 0,                   // 0-15 threshold of probe 1-16
    H_TANK = 16,                 // 16-31 tank of probe 1-16 (0 = not used)
    H_HYST = 32, H_SLOSH = 33, H_FREQ = 34,
    H_CMD = 35,                  // command (reads 0, not acted on from flash)
    N_HOLD = 36
};
_Static_assert(N_HOLD <= 100, "holding registers run into the series' 100+");

enum { CMD_DEFAULTS = 99 };

static uint16_t hold[N_HOLD];
static uint16_t hold_default[N_HOLD];
static bool dirty;               // changed since the last save
static uint32_t dirty_ms;

static void make_defaults(void) {
    uint16_t *d = hold_default;
    memset(d, 0, sizeof hold_default);
    for (int p = 0; p < N_PROBES; p++) {
        d[H_THR + p] = 300;
        d[H_TANK + p] = (uint16_t)(p / 4 + 1);   // J1: tanks 1-2, J2: tanks 3-4
    }
    d[H_HYST] = 70;
    d[H_SLOSH] = 20;
    d[H_FREQ] = 1000;
}

static bool hold_ok(uint16_t a, uint16_t v) {
    if (a < H_TANK) return v >= 1 && v <= 4095;
    if (a < H_HYST) return v <= N_TANKS;
    switch (a) {
    case H_HYST: return v >= 1 && v <= 100;
    case H_SLOSH: return true;
    case H_FREQ: return v >= 100 && v <= 2000;
    case H_CMD: return v == 0;   // stored value; commands go through run_command
    default: return false;
    }
}

// Saved in the 4 kB sector just below the one modbus_rtu.c uses.
#define SET_OFFSET (MB_BOARD_FLASH_TOP - FLASH_SECTOR_SIZE)
#define SET_MAGIC 0x3631564Cu    // "LV16"
#define SET_VERSION 1

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t count;
    uint16_t hold[N_HOLD];
    uint32_t check;              // FNV-1a over everything above
} settings_t;
_Static_assert(sizeof(settings_t) <= FLASH_PAGE_SIZE, "settings fit one flash page");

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
    make_defaults();
    memcpy(hold, hold_default, sizeof hold);
    const settings_t *s = (const settings_t *)(XIP_BASE + SET_OFFSET);
    if (s->magic != SET_MAGIC || s->version != SET_VERSION || s->count != N_HOLD ||
        s->check != settings_check(s))
        return;
    for (uint16_t i = 0; i < N_HOLD; i++)
        if (!hold_ok(i, s->hold[i])) return;
    memcpy(hold, s->hold, sizeof hold);
}

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

// ---- probe drive + synchronous detection (timer interrupt) -----------------
static uint8_t PROBE_AT[2][8];   // probe (0-15) on Y0-Y7 of U2 [0] and U3 [1]
static struct {
    uint32_t half_us;            // tick period = half a drive cycle
    uint32_t last_us;            // time of the previous tick
    int32_t acc[2];              // sum of (high - low), U2 and U3
    uint16_t hi[2];              // samples at the end of the high half
    uint16_t use;                // probes sampled (bit 0 = probe 1)
    uint8_t y;                   // switch channel being read
    uint8_t settle;              // cycles thrown away so far
    uint8_t n;                   // cycles averaged so far
    bool level;                  // drive pin now
    bool first;                  // the first tick after drive_start is still to come
} drv;
static volatile uint16_t raw_swing[N_PROBES];   // latest reading per probe
static volatile uint32_t raw_count[N_PROBES];   // readings taken
static repeating_timer_t drive_timer;
static bool drive_running;

static bool used(int p) { return hold[H_TANK + p] != 0; }

static bool y_used(uint8_t y) {
    return ((drv.use >> PROBE_AT[0][y]) & 1u) || ((drv.use >> PROBE_AT[1][y]) & 1u);
}

static uint8_t next_y(uint8_t y) {
    for (uint8_t k = 1; k <= 8; k++) {
        uint8_t c = (uint8_t)((y + k) & 7u);
        if (y_used(c)) return c;
    }
    return y;
}

static void select_y(uint8_t y) {
    gpio_put(MUX_S0, y & 1u);
    gpio_put(MUX_S1, (y >> 1) & 1u);
    gpio_put(MUX_S2, (y >> 2) & 1u);
}

static uint16_t clip_swing(int32_t acc) {
    int32_t sw = acc / MEAS_CYCLES;
    return (uint16_t)(sw < 0 ? 0 : sw > 4095 ? 4095 : sw);
}

// Runs in the timer interrupt: short, no printf, no flash.
static bool drive_tick(repeating_timer_t *rt) {
    (void)rt;
    uint32_t now = time_us_32();
    // Both banks, just before the edge. The first conversion after the ADC
    // input changes still carries charge from the other channel's sample
    // capacitor (the nodes are ~100k), so it is thrown away (2 us each).
    adc_select_input(AIN1_INPUT);
    (void)adc_read();
    uint16_t s0 = adc_read();
    adc_select_input(AIN2_INPUT);
    (void)adc_read();
    uint16_t s1 = adc_read();
    bool was_high = drv.level;
    drv.level = !was_high;
    gpio_put(DRIVE_PIN, drv.level);

    uint32_t dt = now - drv.last_us;
    drv.last_us = now;
    if (dt < drv.half_us / 2u || dt > drv.half_us + drv.half_us / 2u)
        drv.settle = 0;                      // late or bunched tick: settle again

    if (was_high) {                          // end of the high half
        drv.hi[0] = s0;
        drv.hi[1] = s1;
        return true;
    }
    if (drv.first) {                         // the low half the drive started in
        drv.first = false;                   // isn't a cycle: the first edge is now
        return true;
    }
    if (drv.settle < SETTLE_CYCLES) {        // end of the low half: one cycle done
        drv.settle++;
        return true;
    }
    drv.acc[0] += (int32_t)drv.hi[0] - (int32_t)s0;
    drv.acc[1] += (int32_t)drv.hi[1] - (int32_t)s1;
    if (++drv.n < MEAS_CYCLES) return true;

    for (int b = 0; b < 2; b++) {
        uint8_t p = PROBE_AT[b][drv.y];
        if ((drv.use >> p) & 1u) {
            raw_swing[p] = clip_swing(drv.acc[b]);
            raw_count[p]++;
        }
    }
    drv.y = next_y(drv.y);
    select_y(drv.y);
    drv.acc[0] = drv.acc[1] = 0;
    drv.n = 0;
    drv.settle = 0;
    return true;
}

static void drive_stop(void) {
    if (drive_running) cancel_repeating_timer(&drive_timer);
    drive_running = false;
}

// (Re)start the drive with the current frequency and probes in use. The
// channel being read carries on, but its partial reading starts again.
static void drive_start(void) {
    drive_stop();
    drv.half_us = 500000u / hold[H_FREQ];
    drv.use = 0;
    for (int p = 0; p < N_PROBES; p++)
        if (used(p)) drv.use |= (uint16_t)(1u << p);
    if (!y_used(drv.y)) drv.y = next_y(drv.y);
    drv.acc[0] = drv.acc[1] = 0;
    drv.n = 0;
    drv.settle = 0;
    drv.first = true;
    drv.hi[0] = drv.hi[1] = 0;
    drv.level = false;
    gpio_put(DRIVE_PIN, 0);
    select_y(drv.y);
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
    dirty = false;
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

// ---- probe states and tanks (main loop) --------------------------------------
typedef struct {
    bool primed;                 // has had its first reading
    bool raw_wet;                // threshold + hysteresis, before the slosh delay
    bool wet;                    // reported
    bool changing;               // raw_wet != wet since change_ms
    bool order_bad;              // wet above a dry probe of its tank since order_ms
    bool fault;
    uint32_t change_ms, order_ms;
    uint32_t seen;               // raw_count already handled
} probe_t;
static probe_t pr[N_PROBES];
static bool events_on = true;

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

// The probes of tank t (0-3), bottom first; returns how many.
static int tank_probes(int t, uint8_t *list) {
    int n = 0;
    for (int p = 0; p < N_PROBES; p++)
        if (hold[H_TANK + p] == t + 1) list[n++] = (uint8_t)p;
    return n;
}

// True when every probe of tank t has had its first reading.
static bool tank_ready(int t) {
    uint8_t list[N_PROBES];
    int n = tank_probes(t, list);
    for (int i = 0; i < n; i++)
        if (!pr[list[i]].primed) return false;
    return true;
}

// Wet probes from the bottom without a gap. Until every probe of the tank has
// a reading (power-up, a probe just joined it), the last level stands: a probe
// not yet read is neither wet nor dry.
static uint16_t tank_last[N_TANKS];
static uint16_t tank_level(int t) {
    if (!tank_ready(t)) return tank_last[t];
    uint8_t list[N_PROBES];
    int n = tank_probes(t, list);
    int i = 0;
    while (i < n && pr[list[i]].wet) i++;
    tank_last[t] = (uint16_t)i;
    return (uint16_t)i;
}

static uint16_t tank_count(int t) {
    uint8_t list[N_PROBES];
    return (uint16_t)tank_probes(t, list);
}

// Bit t set: a probe of tank t + 1 has a probe-order fault.
static uint16_t tank_fault_bits(void) {
    uint16_t v = 0;
    for (int p = 0; p < N_PROBES; p++)
        if (pr[p].fault && used(p)) v |= (uint16_t)(1u << (hold[H_TANK + p] - 1));
    return v;
}

static uint16_t raw_of(int p) { return used(p) ? raw_swing[p] : 0; }

// Forget probes that are no longer in a tank. Only while the drive is stopped.
static void clear_unused(void) {
    for (int p = 0; p < N_PROBES; p++) {
        if (used(p)) continue;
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
    uint32_t slosh_ms = (uint32_t)hold[H_SLOSH] * 100u;
    for (int p = 0; p < N_PROBES; p++) {
        if (!used(p)) continue;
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
    // probe-order check, per tank: every wet probe above the lowest dry one
    for (int k = 0; k < N_TANKS; k++) {
        if (!tank_ready(k)) continue;        // not every probe read yet: no verdict
        uint8_t list[N_PROBES];
        int n = tank_probes(k, list);
        int gap = tank_level(k);
        for (int i = 0; i < n; i++) {
            probe_t *q = &pr[list[i]];
            if (q->wet && i > gap) {
                if (!q->order_bad) {
                    q->order_bad = true;
                    q->order_ms = t;
                }
                if (t - q->order_ms >= slosh_ms) q->fault = true;
            } else {
                q->order_bad = false;
                q->fault = false;
            }
        }
    }
}

// ---- settings changes ------------------------------------------------------------
static void drive_restart_for_tanks(void) {
    drive_stop();
    clear_unused();
    drive_start();
}

static bool run_command(uint16_t v) {
    switch (v) {
    case 0: return true;         // nothing (a master writing a block back)
    case CMD_DEFAULTS:
        memcpy(hold, hold_default, sizeof hold);
        dirty = true;
        dirty_ms = now_ms();
        drive_restart_for_tanks();
        return true;
    default: return false;
    }
}

// Change a setting (holding register a). False if the value isn't allowed.
static bool set_hold(uint16_t a, uint16_t v) {
    if (a == H_CMD) return run_command(v);
    if (a >= N_HOLD || !hold_ok(a, v)) return false;
    if (hold[a] == v) return true;
    hold[a] = v;
    dirty = true;
    dirty_ms = now_ms();
    if (a == H_FREQ || (a >= H_TANK && a < H_TANK + N_PROBES)) drive_restart_for_tanks();
    return true;
}

// ---- Modbus data model (see modbus_rtu.h) ----------------------------------
enum {
    I_WET = 0, I_FAULT = 1, I_CHANGING = 2,
    I_LEVEL = 3,                 // 3-6 tank 1-4 level
    I_COUNT = 7,                 // 7-10 probes in tank 1-4
    I_TANK_FAULT = 11,           // tank fault bits
    I_RAW = 12,                  // 12-27 raw swing of probe 1-16
    N_INPUT = I_RAW + N_PROBES
};
_Static_assert(I_COUNT == I_LEVEL + N_TANKS && I_TANK_FAULT == I_COUNT + N_TANKS, "input map");
#define N_DISCRETE N_PROBES

static uint16_t input_reg(uint16_t a) {
    if (a >= I_RAW && a < I_RAW + N_PROBES) return raw_of(a - I_RAW);
    if (a >= I_LEVEL && a < I_LEVEL + N_TANKS) return tank_level(a - I_LEVEL);
    if (a >= I_COUNT && a < I_COUNT + N_TANKS) return tank_count(a - I_COUNT);
    switch (a) {
    case I_WET: return wet_bits();
    case I_FAULT: return fault_bits();
    case I_CHANGING: return changing_bits();
    case I_TANK_FAULT: return tank_fault_bits();
    default: return 0;
    }
}

uint16_t mb_count(uint8_t table) {
    switch (table) {
    case MB_COILS: return 0;
    case MB_DISCRETE: return N_DISCRETE;
    case MB_HOLDING: return N_HOLD;
    default: return N_INPUT;     // MB_INPUT
    }
}

bool mb_get_bit(uint8_t table, uint16_t a) {
    return table == MB_DISCRETE && a < N_PROBES && pr[a].wet;
}

void mb_set_coil(uint16_t a, bool on) { (void)a; (void)on; }   // no coils

uint16_t mb_get_reg(uint8_t table, uint16_t a) {
    if (table == MB_HOLDING) return a == H_CMD ? 0 : hold[a];
    return input_reg(a);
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

// Parse "a b" (two decimal numbers); a signed second number is allowed.
static bool parse_two(const char *s, unsigned long amax, unsigned long *a, long *b) {
    char *end;
    while (*s == ' ') s++;
    if (!isdigit((unsigned char)*s)) return false;
    *a = strtoul(s, &end, 10);
    if (end == s || *end != ' ' || *a > amax) return false;
    s = end;
    while (*s == ' ') s++;
    if (!*s) return false;
    *b = strtol(s, &end, 10);
    while (*end == ' ') end++;
    return end != s && !*end;
}

// The rest of the line if it starts with the word w (followed by a space or
// the end), else NULL.
static const char *word(const char *line, const char *w) {
    size_t n = strlen(w);
    if (strncmp(line, w, n) != 0 || (line[n] != ' ' && line[n] != 0)) return NULL;
    line += n;
    while (*line == ' ') line++;
    return line;
}

static bool is_query(const char *line) { return (line[1] == '?' && !line[2]) || !line[1]; }

static void print_help(void) {
    printf("R? | S? | G? | G p t | T? | T n v | SET a v | GET a | SAVE | E 0/1 | M a [baud] | M? | P | V?\n");
}

static void print_state(void) {
    printf("S %04X %04X %04X %u %u %u %u\n", wet_bits(), changing_bits(), fault_bits(), tank_level(0),
           tank_level(1), tank_level(2), tank_level(3));
}

static void handle_line(char *line) {
    for (char *p = line; *p; p++) *p = (char)toupper((unsigned char)*p);
    while (*line == ' ') line++;
    const char *arg;
    unsigned long v, n;
    long sv;

    if (strcmp(line, "HELP") == 0 || strcmp(line, "?") == 0 || strcmp(line, "H") == 0) {
        print_help();
        return;
    }
    if ((arg = word(line, "SET")) != NULL) {
        if (parse_two(arg, 0xFFFF, &n, &sv) && n < N_HOLD && sv >= -32768 && sv <= 65535 &&
            set_hold((uint16_t)n, (uint16_t)sv)) {
            printf("OK\n");
            return;
        }
    } else if ((arg = word(line, "GET")) != NULL) {
        if (parse_num(arg, 10, N_HOLD - 1, &n)) {
            printf("GET %lu %u\n", n, mb_get_reg(MB_HOLDING, (uint16_t)n));
            return;
        }
    } else if ((arg = word(line, "SAVE")) != NULL) {
        if (!*arg) {
            save_settings();
            printf("OK\n");
            return;
        }
    } else {
        char cmd = line[0];
        char *a1 = line + 1;
        switch (cmd) {
        case 'R':
            if (!is_query(line)) break;
            printf("R");
            for (int p = 0; p < N_PROBES; p++) printf(" %u", raw_of(p));
            printf("\n");
            return;
        case 'S':
            if (!is_query(line)) break;
            print_state();
            return;
        case 'G':
            if (is_query(line)) {
                printf("G");
                for (int p = 0; p < N_PROBES; p++) printf(" %u", hold[H_TANK + p]);
                printf("\n");
                return;
            }
            if (parse_two(a1, N_PROBES, &n, &sv) && n >= 1 && sv >= 0 && sv <= N_TANKS &&
                set_hold((uint16_t)(H_TANK + n - 1), (uint16_t)sv)) {
                printf("OK\n");
                return;
            }
            break;
        case 'T':
            if (is_query(line)) {
                printf("T");
                for (int p = 0; p < N_PROBES; p++) printf(" %u", hold[H_THR + p]);
                printf("\n");
                return;
            }
            if (!parse_two(a1, N_PROBES, &n, &sv) || sv < 1 || sv > 4095) break;
            for (int p = 0; p < N_PROBES; p++)
                if (n == 0 || (unsigned long)p == n - 1) set_hold((uint16_t)(H_THR + p), (uint16_t)sv);
            printf("OK\n");
            return;
        case 'E':
            if (!parse_num(a1, 10, 1, &v)) break;
            events_on = v != 0;
            printf("OK\n");
            return;
        case 'M': {
            if (*a1 == '?' && !a1[1]) {
                printf("M %u %lu %lu %lu\n", mb_address(), (unsigned long)mb_baud(),
                       (unsigned long)mb_frames_ok(), (unsigned long)mb_frames_bad_crc());
                return;
            }
            char *sp;
            n = strtoul(a1, &sp, 10);
            unsigned long b = mb_baud();
            while (*sp == ' ') sp++;
            if (*sp && !parse_num(sp, 10, 115200, &b)) break;
            if (sp == a1 || !mb_configure((uint8_t)(n > 255 ? 0 : n), (uint32_t)b)) break;
            printf("OK\n");
            return;
        }
        case 'P':
            if (line[1]) break;
            printf("OK\n");
            return;
        case 'V':
            if (!is_query(line)) break;
            printf("%s\n", FW_VERSION);
            return;
        default:
            break;
        }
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
static void io_init(void) {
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

static void board_init(void) {
    io_init();                 // drive low before anything else
    stdio_init_all();          // USB CDC serial
    load_settings();
    for (int p = 0; p < N_PROBES; p++) PROBE_AT[p / 8][PROBE_MUX[p]] = (uint8_t)p;
    adc_init();
    adc_gpio_init(AIN1_PIN);
    adc_gpio_init(AIN2_PIN);
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_LEVEL16);
    drive_start();
}

static void update_led(uint32_t t) {
#ifdef PICO_DEFAULT_LED_PIN
    gpio_put(PICO_DEFAULT_LED_PIN, fault_bits() ? (t / 100u) & 1u : (t / 500u) & 1u);
#else
    (void)t;
#endif
}

static void board_poll(void) {
    static uint16_t last_state[3 + N_TANKS];
    static bool have_state;
    usb_poll();
    mb_poll();

    uint32_t t = now_ms();
    update_probes(t);
    update_led(t);

    uint16_t state[3 + N_TANKS] = {wet_bits(), changing_bits(), fault_bits()};
    for (int k = 0; k < N_TANKS; k++) state[3 + k] = tank_level(k);
    if (!have_state || memcmp(state, last_state, sizeof state) != 0) {
        memcpy(last_state, state, sizeof state);
        have_state = true;
        if (events_on && stdio_usb_connected()) print_state();
    }

    if (dirty && t - dirty_ms >= SAVE_DELAY_MS) save_settings();
}

int main(void) {
    board_init();
    watchdog_enable(500, true);  // hardware watchdog: a firmware hang resets the Pico
    while (true) {
        watchdog_update();
        board_poll();
    }
}
