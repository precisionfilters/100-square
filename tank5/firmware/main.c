// TANK5 firmware for the Raspberry Pi Pico (RP2040), Pico SDK, C.
// Every RV tank on one board: 16 conductive probes grouped into 3 holding
// tanks (level8's probe circuit twice), 2 fresh tanks on 0.5-4.5 V
// ratiometric pressure sensors (MCP3424, 18 bit), an SCL3300 inclinometer
// that corrects the fresh tanks for the RV not being level, a pump-running
// input, RS485 Modbus RTU and USB serial. Circuits: ../DESIGN.md. Register
// map: ../../lib/firmware/REGISTERS.md (tank5).
//
// ---- Probes (holding tanks) -------------------------------------------------
// As level8, for two 74HC4051s that share the select lines: a repeating timer
// ticks at twice the drive frequency (1 kHz drive = 500 us ticks). Each tick
// reads ADC0 (U2, probes 1-8) and ADC2 (U3, probes 9-16), just before the
// drive edge, then toggles the common drive GP27. Swing = sample at the end
// of the high half - sample at the end of the low half. After the switches
// move, 2 drive cycles are thrown away and 32 averaged, so both banks' probes
// on that channel (Y0-Y7) are read together: 34 ms a channel, 272 ms a sweep
// of all 16. Channels with no probe in use are skipped. A late or bunched
// tick restarts the settling. 4095 counts = 3.3 V peak to peak.
// Each probe belongs to tank 1-3 or to none (holding 16-31, kept in flash);
// within a tank its probes count up from the lowest-numbered one (the
// bottom). Probes in no tank are not sampled, read 0, never wet.
// Per probe: wet above its threshold, dry below threshold x hysteresis %; a
// new state must last the slosh delay. Per tank: level = wet probes from the
// bottom without a gap; a wet probe above a dry one in the same tank, for
// longer than the slosh delay, is a probe-order fault.
//
// ---- Fresh tanks (pressure) -------------------------------------------------
// The MCP3424 converts one channel at a time, one-shot, 18 bit (267 ms):
// CH1 S5V (the sensors' supply), CH3 sensor 1, CH4 sensor 2, CH2 AUX, then
// round again (about 1.07 s a round). Every input is divided by 3 (20k / 10k).
// ratio = SIG / S5V (both through equal dividers, so the supply cancels),
// averaged over the last N readings (holding 45). A 0.5-4.5 V sensor on 5 V
// gives 0.1-0.9 of its supply over its range:
//   pressure Pa = (ratio - zero) / 0.8 x full scale Pa
//   head at the sensor, mm = pressure / 9.80665 (fresh water)
// Tilt: with pitch p (the tank's length axis, + = the end the sensor offset
// "along" points to is up) and roll r (+ = the "across" side up), the
// sensor sits h = along x sin p + across x sin r above the tank's centre, so
//   depth at the centre = (head + h) x sqrt(1 - sin^2 p - sin^2 r)
// (the second factor turns vertical head into depth square to the tank
// floor). For a tank with vertical sides that is the mean depth, whatever the
// tilt, while the water covers the whole floor. The fill table (up to 10
// points of depth at the centre -> volume, any unit) turns it into volume.
// Depth, volume and percent hold their last value while the RV moves (and
// "still time" after), and while the pump runs if holding 44 = 1; the head
// at the sensor and the ratio always follow the sensor.
//
// ---- Tilt (SCL3300-D01 on SPI0, 2 MHz, mode 0) -------------------------------
// Start-up per Murata's datasheet (Rev. 4, Table 11): SW reset, wait 3 ms,
// set the mode (holding 43, default 4: inclination, 10 Hz, low noise), enable
// the angle outputs (ANG_CTRL = 1Fh), wait 25 / 15 / 100 / 100 ms (mode 1 / 2 /
// 3 / 4), read STATUS three times (the third response must have RS = 01),
// then WHOAMI must read C1h. Then every 20 ms: ACC_X/Y/Z, ANG_X/Y/Z,
// temperature, STATUS (and WHOAMI again, checked on the next round). Every
// response's CRC, return status and address are checked. 25 samples (0.5 s)
// make a window: its mean angles are the tilt; if any acceleration axis moved
// more than the motion threshold (holding 41, mg) peak to peak in it, or the
// sensor saturated, the RV is moving. A device that reset itself, reports a
// digital / clock / memory / power error, or answers wrongly for 0.5 s is
// started again (1 s later if the start failed). Modes 3 and 4 work only
// within 10 degrees of the board lying flat (datasheet 2.11.1): a board
// mounted on edge needs mode 1.
// The RV's pitch and roll come from two of the sensor's axes (holding 35, 36:
// 0 +X, 1 +Y, 2 +Z, 3 -X, 4 -Y, 5 -Z; board flat: +X along the RV, +Y
// across), each minus its zero (holding 37-39), learned with the RV parked
// level (ZERO T, or command 1).
//
// ---- USB serial (CDC) ------------------------------------------------------
// Commands are text lines, ending in CR and/or LF, case-insensitive.
//
//   R?          raw swing of probes 1-16, ADC counts -> R s1 ... s16
//   S?          probes -> S wet changing fault level1 level2 level3 (hex bits)
//   W?          fresh tanks, one line each -> W n vol .. pct .. depth .. sensor ..
//               ratio .. status ..
//   A?          MCP3424: volts at the connectors and raw codes
//   X?          tilt: pitch, roll, the three angles, temperature, status, motion
//   G?          tank of each probe -> G t1 ... t16 (0 = not used)
//   G p t       probe p (1-16) belongs to tank t (0-3)            -> OK
//   T?          thresholds -> T t1 ... t16
//   T n v       threshold of probe n (1-16, 0 = all) = v (1-4095)  -> OK
//   ZERO T      the RV is parked level: learn the tilt zero       -> OK
//   ZERO n      fresh tank n (1, 2) is empty: zero its sensor     -> OK
//   CAL n i v   fresh tank n: fill-table point i (1-10) is volume v (in 0.1
//               units) at the depth now                           -> OK
//   SET a v     write holding register a (0-98, same checks as Modbus) -> OK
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
//   discrete 0-15    probe 1-16 wet;  16 pump running;  17 moving
//   input 0-2        wet / fault / changing bits (bit 0 = probe 1)
//   input 3-5        tank 1-3 level;  6-8  probes in tank 1-3
//   input 9          status bits;     10-25  raw swing of probe 1-16
//   input 26-33      fresh tank 1: volume 0.1 unit | percent 0.1 % | depth at
//                    the centre 0.1 mm s16 | head at the sensor 0.1 mm s16 |
//                    ratio 0.0001 | signal mV | status | readings (wraps)
//   input 34-41      fresh tank 2, the same
//   input 42-44      AUX mV, AUX ratio 0.0001, S5V mV
//   input 45-52      pitch, roll 0.01 deg s16 | angle X, Y, Z 0.01 deg s16 |
//                    SCL3300 temperature 0.1 C s16 | SCL3300 STATUS | motion mg
//   holding 0-15     threshold of probe 1-16;  16-31  tank of probe 1-16
//   holding 32-34    hysteresis %, slosh delay 0.1 s, drive Hz
//   holding 35-45    tilt and fresh-tank settings;  46  command
//   holding 47-72    fresh tank 1;  73-98  fresh tank 2
//   holding 100 / 101, input 100-103: the series' (board type 10)
// Holding 0-45 and 47-98 are saved in flash 2 s after the last change.
//
// Pin map (matches tank5/build_tank5.py):
//   SPI0   = GP2 SCK, GP3 MOSI, GP4 MISO, GP5 CS -> SCL3300 U7
//   74HC4051 S0, S1, S2 = GP13, GP14, GP15 (U2 and U3)
//   RS485  = GP18 TX (module DI), GP17 RX (RO), GP16 DE (DE + RE#)
//   I2C0   = GP20 SDA, GP21 SCL (4k7 pull-ups) -> MCP3424 U6 (0x68)
//   PUMP   = GP22 (12 V -> 47k -> 3.3 V Zener; high = pump running)
//   U2 out = GP26 (ADC0), probes 1-8; U3 out = GP28 (ADC2), probes 9-16
//   common-probe drive = GP27 (1k + 1u to both banks' commons)
//   LED    = GP25 (the Pico's): 1 Hz blink = running, 5 Hz = MCP3424 or
//            SCL3300 not answering

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/adc.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "hardware/spi.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "modbus_rtu.h"
#include "pico/stdlib.h"

#define FW_VERSION "tank5 1.0"
#define FW_VERSION_REG 0x0100
#define N_PROBES 16
#define N_TANKS 3
#define N_FRESH 2
#define N_PTS 10                 // fill-table points per fresh tank

// ---- pins (tank5/build_tank5.py, PICO_LEFT / PICO_RIGHT) --------------------
#define TILT_SCK 2               // SCK
#define TILT_MOSI 3              // MOSI
#define TILT_MISO 4              // MISO
#define TILT_CS 5                // CSB
#define MUX_S0 13                // MS0
#define MUX_S1 14                // MS1
#define MUX_S2 15                // MS2
#define RS485_DE 16              // DE485
#define RS485_RX 17              // RX485
#define RS485_TX 18              // TX485
#define I2C_SDA 20               // SDA
#define I2C_SCL 21               // SCL
#define PUMP_PIN 22              // PUMP
#define AIN1_PIN 26              // AIN1: U2, probes 1-8
#define DRIVE_PIN 27             // COMD
#define AIN2_PIN 28              // AIN2: U3, probes 9-16
#define AIN1_INPUT 0             // ADC0 = GP26
#define AIN2_INPUT 2             // ADC2 = GP28

// 74HC4051 input (Y0-Y7) of each probe, as routed (README "Pico pins"):
// U2 (probes 1-8) has its own order, U3 (9-16) is level8's.
static const uint8_t PROBE_MUX[N_PROBES] = {5, 3, 7, 0, 1, 6, 2, 4,
                                            4, 6, 7, 5, 3, 0, 1, 2};

#define SETTLE_CYCLES 2          // drive cycles thrown away after switching
#define MEAS_CYCLES 32           // drive cycles averaged per reading
#define SAVE_DELAY_MS 2000u      // settings go to flash this long after the last change

// ---- settings = holding registers 0-98 ---------------------------------------
enum {
    H_THR = 0,                   // 0-15 threshold of probe 1-16
    H_TANK = 16,                 // 16-31 tank of probe 1-16 (0 = not used)
    H_HYST = 32, H_SLOSH = 33, H_FREQ = 34,
    H_AX_LEN = 35, H_AX_WID = 36,     // sensor axis along / across the RV
    H_ZERO_X = 37,               // 37-39 zero of angle X, Y, Z, 0.01 deg s16
    H_TILT_MAX = 40,             // tilt limit, 0.1 deg
    H_MOTION = 41,               // motion threshold, mg peak to peak
    H_STILL = 42,                // still time after motion, s
    H_MODE = 43,                 // SCL3300 mode 1-4
    H_PUMP_HOLD = 44,            // hold the fresh readings while the pump runs
    H_AVG = 45,                  // fresh-tank readings averaged
    H_CMD = 46,                  // command (reads 0, not saved)
    H_FRESH = 47,                // fresh tank blocks
};
enum {                           // offsets in a fresh tank's block
    FB_USE = 0,                  // in use 0 / 1
    FB_FS = 1,                   // sensor full scale, Pa
    FB_ZERO = 2,                 // ratio when empty, 0.0001
    FB_POS_L = 3,                // sensor position from the tank's centre, along, mm s16
    FB_POS_W = 4,                // across, mm s16
    FB_NPTS = 5,                 // fill-table points 2-10
    FB_DEPTH = 6,                // 6-15 depth of point 1-10, 0.1 mm
    FB_VOL = 6 + N_PTS,          // 16-25 volume of point 1-10, 0.1 unit
    FB_SIZE = 6 + 2 * N_PTS
};
#define N_HOLD (H_FRESH + N_FRESH * FB_SIZE)
_Static_assert(N_HOLD <= 100, "holding registers run into the series' 100+");

enum { CMD_TILT_ZERO = 1, CMD_ZERO_1 = 2, CMD_ZERO_2 = 3, CMD_DEFAULTS = 99 };

static uint16_t hold[N_HOLD];
static uint16_t hold_default[N_HOLD];
static bool dirty;               // changed since the last save
static uint32_t dirty_ms;

static void make_defaults(void) {
    uint16_t *d = hold_default;
    memset(d, 0, sizeof hold_default);
    for (int p = 0; p < N_PROBES; p++) {
        d[H_THR + p] = 300;
        d[H_TANK + p] = p < 4 ? 1 : p < 8 ? 2 : 3;   // J1: tanks 1-2, J2: tank 3
    }
    d[H_HYST] = 70;
    d[H_SLOSH] = 20;
    d[H_FREQ] = 1000;
    d[H_AX_LEN] = 0;             // +X along the RV
    d[H_AX_WID] = 1;             // +Y across
    d[H_TILT_MAX] = 30;          // 3.0 deg
    d[H_MOTION] = 20;            // 20 mg
    d[H_STILL] = 10;             // 10 s
    d[H_MODE] = 4;
    d[H_PUMP_HOLD] = 0;
    d[H_AVG] = 4;
    for (int f = 0; f < N_FRESH; f++) {
        uint16_t *b = d + H_FRESH + f * FB_SIZE;
        b[FB_USE] = 1;
        b[FB_FS] = 5000;         // 0-5 kPa sensor
        b[FB_ZERO] = 1000;       // 0.1 = 0.5 V of 5 V
        b[FB_NPTS] = 2;
        b[FB_DEPTH + 1] = 1270;  // 127.0 mm (5 in) ...
        b[FB_VOL + 1] = 340;     // ... = 34.0 gal
    }
}

static bool hold_ok(uint16_t a, uint16_t v) {
    int16_t s = (int16_t)v;
    if (a < H_TANK) return v >= 1 && v <= 4095;
    if (a < H_HYST) return v <= N_TANKS;
    if (a >= H_FRESH && a < N_HOLD) {
        switch ((a - H_FRESH) % FB_SIZE) {
        case FB_USE: return v <= 1;
        case FB_FS: return v >= 100;
        case FB_ZERO: return v <= 5000;
        case FB_POS_L:
        case FB_POS_W: return s >= -5000 && s <= 5000;
        case FB_NPTS: return v >= 2 && v <= N_PTS;
        default: return true;    // table entries: checked when used
        }
    }
    switch (a) {
    case H_HYST: return v >= 1 && v <= 100;
    case H_SLOSH: return true;
    case H_FREQ: return v >= 100 && v <= 2000;
    case H_AX_LEN:
    case H_AX_WID: return v <= 5;
    case H_ZERO_X:
    case H_ZERO_X + 1:
    case H_ZERO_X + 2: return s >= -9000 && s <= 9000;
    case H_TILT_MAX: return v >= 1 && v <= 100;
    case H_MOTION: return v >= 1 && v <= 1000;
    case H_STILL: return v <= 3600;
    case H_MODE: return v >= 1 && v <= 4;
    case H_PUMP_HOLD: return v <= 1;
    case H_AVG: return v >= 1 && v <= 16;
    case H_CMD: return v == 0;   // stored value; commands go through run_command
    default: return false;
    }
}

// Saved in the 4 kB sector just below the one modbus_rtu.c uses.
#define SET_OFFSET (MB_BOARD_FLASH_TOP - FLASH_SECTOR_SIZE)
#define SET_MAGIC 0x354B4E54u    // "TNK5"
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
    adc_select_input(AIN1_INPUT);            // both banks, just before the edge
    uint16_t s0 = adc_read();
    adc_select_input(AIN2_INPUT);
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

// (Re)start the drive with the current frequency and probes in use.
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

// The probes of tank t (0-2), bottom first; returns how many.
static int tank_probes(int t, uint8_t *list) {
    int n = 0;
    for (int p = 0; p < N_PROBES; p++)
        if (hold[H_TANK + p] == t + 1) list[n++] = (uint8_t)p;
    return n;
}

static uint16_t tank_level(int t) {
    uint8_t list[N_PROBES];
    int n = tank_probes(t, list);
    int i = 0;
    while (i < n && pr[list[i]].wet) i++;
    return (uint16_t)i;
}

static uint16_t tank_count(int t) {
    uint8_t list[N_PROBES];
    return (uint16_t)tank_probes(t, list);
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

// ---- MCP3424 (I2C0, 0x68) ----------------------------------------------------
#define I2C_BAUD 100000u
#define I2C_TIMEOUT_US 2000u
#define MCP_ADDR 0x68
// RDY = 1 (start), channel, one-shot, 18 bit / 3.75 SPS, gain 1
#define MCP_CFG(ch) ((uint8_t)(0x80u | (unsigned)(ch) << 5 | 0x0Cu))
#define MCP_CONV_US 260000u      // 266.7 ms nominal, -2 %: start polling
#define MCP_POLL_US 10000u
#define MCP_TIMEOUT_US 600000u   // no result: start the conversion again
#define MCP_RETRY_US 250000u     // chip not answering: try again this often
#define MCP_SILENT_US 2000000u   // no result for this long: "not answering"
#define MCP_LSB_V (2.048 / 131072.0)
#define DIV_GAIN 3.0             // 20k over 10k in front of every input

enum { CH_S5V = 0, CH_AUX = 1, CH_SIG1 = 2, CH_SIG2 = 3 };   // = MCP3424 channel - 1
static const uint8_t MCP_ORDER[4] = {CH_S5V, CH_SIG1, CH_SIG2, CH_AUX};

static struct {
    bool ok;                     // results coming
    bool busy;                   // a conversion was started
    uint8_t step;                // index into MCP_ORDER
    uint8_t cfg;                 // config byte of the conversion running
    uint32_t start_us, poll_us, retry_us, last_us;
    int32_t code[4];             // latest result per channel
    bool have[4];
    uint32_t results;
} mcp;

static double mcp_volts(int ch) { return mcp.have[ch] ? mcp.code[ch] * MCP_LSB_V * DIV_GAIN : 0.0; }

static bool s5v_ok(void) {
    double v = mcp_volts(CH_S5V);
    return mcp.have[CH_S5V] && v >= 4.5 && v <= 5.5;
}

static void mcp_start(uint32_t now) {
    uint8_t c = MCP_CFG(MCP_ORDER[mcp.step]);
    mcp.retry_us = now;
    if (i2c_write_timeout_us(i2c0, MCP_ADDR, &c, 1, false, I2C_TIMEOUT_US) == 1) {
        mcp.cfg = c;
        mcp.busy = true;
        mcp.start_us = now;
        mcp.poll_us = now;
    }
}

static void fresh_sample(int f, uint32_t now);

static void mcp_task(uint32_t now) {
    if (mcp.busy && now - mcp.start_us >= MCP_CONV_US && now - mcp.poll_us >= MCP_POLL_US) {
        mcp.poll_us = now;
        uint8_t b[4];
        if (i2c_read_timeout_us(i2c0, MCP_ADDR, b, 4, false, I2C_TIMEOUT_US) == 4) {
            if ((b[3] & 0x7Fu) != (mcp.cfg & 0x7Fu)) {
                mcp.busy = false;            // power-on default or a glitch: start again
            } else if (!(b[3] & 0x80u)) {    // RDY = 0: the result
                int32_t raw = (int32_t)(((uint32_t)b[0] << 16 | (uint32_t)b[1] << 8 | b[2]) & 0x3FFFFu);
                if (raw & 0x20000) raw -= 0x40000;
                uint8_t ch = MCP_ORDER[mcp.step];
                mcp.code[ch] = raw;
                mcp.have[ch] = true;
                mcp.ok = true;
                mcp.last_us = now;
                mcp.results++;
                mcp.step = (uint8_t)((mcp.step + 1u) & 3u);
                mcp.busy = false;
                if (ch == CH_SIG1) fresh_sample(0, now);
                if (ch == CH_SIG2) fresh_sample(1, now);
                mcp_start(now);
            }
        }
    }
    if (mcp.busy && now - mcp.start_us > MCP_TIMEOUT_US) mcp.busy = false;
    if (!mcp.busy && now - mcp.retry_us >= (mcp.ok ? 0u : MCP_RETRY_US)) mcp_start(now);
    if (mcp.ok && now - mcp.last_us > MCP_SILENT_US) {
        mcp.ok = false;
        memset(mcp.have, 0, sizeof mcp.have);
        for (int f = 0; f < N_FRESH; f++) fresh_sample(f, now);   // -> no reading
    }
}

// ---- SCL3300 inclinometer (SPI0) ----------------------------------------------
#define TILT_SPI spi0
#define TILT_BAUD 2000000u       // the datasheet recommends 2-4 MHz
#define TILT_GAP_US 10u          // CSB high between frames, at least 10 us
#define TILT_PERIOD_US 20000u    // one round of readings
#define TILT_WINDOW 25           // rounds per window (0.5 s)
#define TILT_BAD_MAX 25          // bad rounds in a row before a restart
#define TILT_RESET_US 3000u      // after power-up / SW reset
#define TILT_RETRY_US 1000000u   // a failed start-up is tried again after this

// SPI frames, Table 15 of the datasheet (Rev. 4); CRC in the low byte
#define SCL_ACC_X 0x040000F7u
#define SCL_ACC_Y 0x080000FDu
#define SCL_ACC_Z 0x0C0000FBu
#define SCL_TEMP 0x140000EFu
#define SCL_STATUS 0x180000E5u
#define SCL_ANG_X 0x240000C7u
#define SCL_ANG_Y 0x280000CDu
#define SCL_ANG_Z 0x2C0000CBu
#define SCL_ANG_ON 0xB0001F6Fu   // ANG_CTRL = 1Fh: angle outputs on
#define SCL_SW_RESET 0xB4002098u
#define SCL_WHOAMI 0x40000091u
#define SCL_WHOAMI_ID 0xC1u
static const uint32_t SCL_MODE_CMD[4] = {0xB400001Fu, 0xB4000102u, 0xB4000225u, 0xB4000338u};
static const uint16_t SCL_SETTLE_MS[4] = {25, 15, 100, 100};   // signal path settling
static const uint16_t SCL_LSB_PER_G[4] = {6000, 3000, 12000, 12000};
// STATUS bits: 9 DIGI1, 8 DIGI2, 7 CLK, 6 SAT, 5 TEMP, 4 PWR, 3 MEM, 2 PD,
// 1 MODE_CHANGE, 0 PIN_CONTINUITY
#define SCL_ST_SAT 0x0040u
#define SCL_ST_RESTART 0x039Du   // DIGI1, DIGI2, CLK, PWR, MEM, PD, PIN_CONTINUITY

enum { TS_POWER, TS_RESET, TS_SETTLE, TS_RUN, TS_FAIL };

static struct {
    uint8_t state;
    uint8_t mode;                // the mode it was started in
    bool ok;                     // started, WHOAMI right, rounds good
    bool have;                   // at least one window done
    uint32_t t0, last_round_us;
    uint32_t prev_cmd;           // the frame the next response answers
    uint16_t status;             // last STATUS
    uint8_t bad;                 // bad rounds in a row
    uint32_t starts, frame_errors;
    // the window being filled
    int32_t sum[3];
    int32_t amin[3], amax[3];    // acceleration, LSB
    uint8_t wn;
    bool sat;
    // the last window
    double ang[3];               // degrees, before the zero
    double temp;                 // C
    uint16_t pp_mg;              // largest peak to peak acceleration
    bool sat_seen;
    bool motion_seen;            // there was motion since power-up
    uint32_t motion_ms;          // last window with motion
} tl;

static uint8_t scl_crc(uint32_t frame) {
    uint8_t crc = 0xFF;
    for (int bit = 31; bit > 7; bit--) {
        bool b = (frame >> bit) & 1u;
        bool top = (crc & 0x80u) != 0;
        crc = (uint8_t)(crc << 1);
        if (top != b) crc ^= 0x1Du;
    }
    return (uint8_t)~crc;
}

typedef struct {
    bool good;                   // CRC right and, for a read, the address it answers
    uint8_t rs;                  // return status: 0 start-up, 1 normal, 3 error
    uint16_t data;
} scl_resp_t;

static scl_resp_t scl_xfer(uint32_t cmd) {
    uint8_t tx[4] = {(uint8_t)(cmd >> 24), (uint8_t)(cmd >> 16), (uint8_t)(cmd >> 8), (uint8_t)cmd};
    uint8_t rx[4] = {0, 0, 0, 0};
    gpio_put(TILT_CS, 0);
    spi_write_read_blocking(TILT_SPI, tx, rx, 4);
    gpio_put(TILT_CS, 1);
    sleep_us(TILT_GAP_US);
    uint32_t r = (uint32_t)rx[0] << 24 | (uint32_t)rx[1] << 16 | (uint32_t)rx[2] << 8 | rx[3];
    scl_resp_t o;
    o.rs = (uint8_t)((r >> 24) & 3u);
    o.data = (uint16_t)(r >> 8);
    o.good = scl_crc(r) == (uint8_t)r;
    if (!(tl.prev_cmd & 0x80000000u) && (r >> 26) != (tl.prev_cmd >> 26)) o.good = false;
    tl.prev_cmd = cmd;
    return o;
}

static void tilt_restart(uint32_t now, bool failed) {
    tl.state = failed ? TS_FAIL : TS_POWER;
    tl.ok = false;
    tl.have = false;
    tl.t0 = now;
}

static void tilt_window_clear(void) {
    for (int i = 0; i < 3; i++) {
        tl.sum[i] = 0;
        tl.amin[i] = INT32_MAX;
        tl.amax[i] = INT32_MIN;
    }
    tl.wn = 0;
    tl.sat = false;
}

static void tilt_round(uint32_t now) {
    static const uint32_t ROUND[9] = {SCL_ACC_X, SCL_ACC_Y, SCL_ACC_Z, SCL_ANG_X, SCL_ANG_Y,
                                      SCL_ANG_Z, SCL_TEMP, SCL_STATUS, SCL_WHOAMI};
    bool whoami_due = tl.prev_cmd == SCL_WHOAMI;
    scl_resp_t r[9];
    for (int k = 0; k < 9; k++) r[k] = scl_xfer(ROUND[k]);
    // r[0] answers the frame before this round (WHOAMI); r[k + 1] answers ROUND[k]
    bool good = !whoami_due || (r[0].good && (r[0].data & 0xFFu) == SCL_WHOAMI_ID);
    bool flagged = false, restart = false;
    for (int k = 1; k < 9; k++) {
        if (!r[k].good) good = false;
        else if (r[k].rs == 0) restart = true;          // it has reset itself
        else if (r[k].rs != 1 && k < 8) flagged = true; // a flag was up: see STATUS
    }
    if (!good) {                                        // CRC, address or WHOAMI wrong
        tl.frame_errors++;
        if (++tl.bad >= TILT_BAD_MAX) tilt_restart(now, false);
        return;
    }
    tl.status = r[8].data;
    if (restart || (tl.status & SCL_ST_RESTART)) {
        tilt_restart(now, false);
        return;
    }
    tl.bad = 0;
    if (tl.status & SCL_ST_SAT) {                       // shaken too hard: moving
        tl.sat = true;
        tl.motion_seen = true;
        tl.motion_ms = now_ms();
    }
    if (flagged) return;                                // this round's readings aren't usable
    for (int i = 0; i < 3; i++) {
        int32_t a = (int16_t)r[1 + i].data;
        if (a < tl.amin[i]) tl.amin[i] = a;
        if (a > tl.amax[i]) tl.amax[i] = a;
        tl.sum[i] += (int16_t)r[4 + i].data;
    }
    tl.temp = -273.0 + (int16_t)r[7].data / 18.9;
    if (++tl.wn < TILT_WINDOW) return;

    int32_t pp = 0;
    for (int i = 0; i < 3; i++) {
        tl.ang[i] = tl.sum[i] * (90.0 / 16384.0) / tl.wn;
        if (tl.amax[i] - tl.amin[i] > pp) pp = tl.amax[i] - tl.amin[i];
    }
    double mg = pp * 1000.0 / SCL_LSB_PER_G[tl.mode - 1];
    tl.pp_mg = (uint16_t)(mg > 65535.0 ? 65535 : mg + 0.5);
    tl.sat_seen = tl.sat;
    if (tl.pp_mg > hold[H_MOTION] || tl.sat) {
        tl.motion_seen = true;
        tl.motion_ms = now_ms();
    }
    tl.have = true;
    tilt_window_clear();
}

static void tilt_task(uint32_t now) {
    switch (tl.state) {
    case TS_FAIL:
        if (now - tl.t0 < TILT_RETRY_US) return;
        // fall through: try again
    case TS_POWER:
        if (tl.state == TS_POWER && now - tl.t0 < TILT_RESET_US) return;
        tl.starts++;
        tl.prev_cmd = 0x80000000u;               // the first response is undefined
        scl_xfer(SCL_SW_RESET);
        tl.state = TS_RESET;
        tl.t0 = now;
        return;
    case TS_RESET:
        if (now - tl.t0 < TILT_RESET_US) return;
        tl.mode = (uint8_t)hold[H_MODE];
        tl.prev_cmd = 0x80000000u;               // still the response to the reset
        scl_xfer(SCL_MODE_CMD[tl.mode - 1]);
        scl_xfer(SCL_ANG_ON);
        tl.state = TS_SETTLE;
        tl.t0 = now;
        return;
    case TS_SETTLE: {
        if (now - tl.t0 < SCL_SETTLE_MS[tl.mode - 1] * 1000u) return;
        scl_xfer(SCL_STATUS);                    // clears the status summary
        scl_xfer(SCL_STATUS);                    // its answer: the flags of start-up
        scl_resp_t s = scl_xfer(SCL_WHOAMI);     // first answer after the clear: RS 01
        scl_resp_t w = scl_xfer(SCL_STATUS);     // WHOAMI's answer
        if (!s.good || s.rs != 1 || !w.good || (w.data & 0xFFu) != SCL_WHOAMI_ID) {
            tilt_restart(now, true);
            return;
        }
        tl.status = s.data;
        tl.state = TS_RUN;
        tl.ok = true;
        tl.bad = 0;
        tl.last_round_us = now - TILT_PERIOD_US;
        tilt_window_clear();
        return;
    }
    case TS_RUN:
        if (now - tl.last_round_us < TILT_PERIOD_US) return;
        tl.last_round_us = now;
        tilt_round(now);
        return;
    default:
        tilt_restart(now, false);
    }
}

static bool tilt_valid(void) { return tl.ok && tl.have; }

static bool moving(void) {
    return tilt_valid() && tl.motion_seen && now_ms() - tl.motion_ms < (uint32_t)hold[H_STILL] * 1000u;
}

// Angle of the RV along a sensor axis (0 +X ... 5 -Z), degrees, after the zero.
static double axis_angle(uint16_t code) {
    int a = code % 3;
    double s = code >= 3 ? -1.0 : 1.0;
    return s * (tl.ang[a] - (int16_t)hold[H_ZERO_X + a] / 100.0);
}
static double pitch(void) { return tilt_valid() ? axis_angle(hold[H_AX_LEN]) : 0.0; }
static double roll(void) { return tilt_valid() ? axis_angle(hold[H_AX_WID]) : 0.0; }

static bool tilt_over(void) {
    double lim = hold[H_TILT_MAX] / 10.0;
    return tilt_valid() && (fabs(pitch()) > lim || fabs(roll()) > lim);
}

// ---- pump input ------------------------------------------------------------------
#define PUMP_DEBOUNCE_MS 50u
static bool pump_on, pump_raw;
static uint32_t pump_ms;

static void pump_task(uint32_t t) {
    bool v = gpio_get(PUMP_PIN);
    if (v != pump_raw) {
        pump_raw = v;
        pump_ms = t;
    } else if (v != pump_on && t - pump_ms >= PUMP_DEBOUNCE_MS) {
        pump_on = v;
    }
}

// ---- fresh tanks ----------------------------------------------------------------
enum {                           // fresh tank status bits (input 32 / 40)
    FS_OK = 1u << 0,             // reading valid (sensor in range, S5V right, ADC answering)
    FS_HELD = 1u << 1,           // moving or pumping: depth / volume / percent held
    FS_TILT = 1u << 2,           // tilted beyond the limit (holding 40)
    FS_DRY_END = 1u << 3,        // tilted with no water over the sensor: may read low
    FS_OVER = 1u << 4,           // above the fill table's last point
    FS_NO_TILT = 1u << 5,        // not tilt-corrected (SCL3300 not answering)
    FS_TABLE = 1u << 6,          // fill table not increasing: volume 0
    FS_UNUSED = 1u << 7,         // not in use
};
#define DEG_TO_RAD (3.14159265358979323846 / 180.0)
#define WATER_PA_PER_MM 9.80665  // fresh water, 1000 kg/m3
#define SENSOR_SPAN 0.8          // 0.5-4.5 V of 5 V
#define RATIO_MIN 0.05           // below / above this the sensor is missing or shorted
#define RATIO_MAX 0.95

typedef struct {
    double ring[16];
    uint8_t n, i;
    double ratio;                // averaged
    double sig_v;                // last signal, volts at the connector
    double head;                 // head at the sensor, mm (live)
    double depth;                // depth at the centre, mm (held)
    double vol;                  // 0.1 unit (held)
    double pct;                  // 0.1 % (held)
    uint16_t status;
    bool reported;               // depth / volume have a value
    uint32_t readings;
} fresh_t;
static fresh_t fr[N_FRESH];

static const uint16_t *fblock(int f) { return hold + H_FRESH + f * FB_SIZE; }

// Depth (mm) -> volume (0.1 unit) through the fill table. False if the table
// isn't increasing.
static bool table_volume(const uint16_t *b, double depth_mm, double *vol, double *pct, bool *over) {
    int n = b[FB_NPTS];
    const uint16_t *d = b + FB_DEPTH, *v = b + FB_VOL;
    for (int i = 1; i < n; i++)
        if (d[i] <= d[i - 1] || v[i] < v[i - 1]) return false;
    if (v[n - 1] == v[0]) return false;
    double x = depth_mm * 10.0;
    *over = x > d[n - 1];
    if (x <= d[0]) *vol = v[0];
    else if (x >= d[n - 1]) *vol = v[n - 1];
    else {
        int i = 1;
        while (x > d[i]) i++;
        *vol = v[i - 1] + (double)(v[i] - v[i - 1]) * (x - d[i - 1]) / (d[i] - d[i - 1]);
    }
    *pct = (*vol - v[0]) * 1000.0 / (v[n - 1] - v[0]);
    return true;
}

// Depth at the tank's centre (mm) from the head at the sensor (mm), corrected
// for tilt; *h = how far the sensor sits above the centre (mm).
static double tilt_correct(const uint16_t *b, double head, double p_deg, double r_deg, double *h) {
    double sp = sin(p_deg * DEG_TO_RAD), sr = sin(r_deg * DEG_TO_RAD);
    *h = (int16_t)b[FB_POS_L] * sp + (int16_t)b[FB_POS_W] * sr;
    double nz2 = 1.0 - sp * sp - sr * sr;
    return (head + *h) * sqrt(nz2 > 0.0 ? nz2 : 0.0);
}

// A new reading of fresh tank f's sensor (or the ADC stopped answering).
static void fresh_sample(int f, uint32_t now) {
    (void)now;
    fresh_t *q = &fr[f];
    const uint16_t *b = fblock(f);
    uint8_t ch = f == 0 ? CH_SIG1 : CH_SIG2;
    if (!b[FB_USE]) {
        memset(q, 0, sizeof *q);
        q->status = FS_UNUSED;
        return;
    }
    q->sig_v = mcp_volts(ch);
    double ratio = s5v_ok() && mcp.have[ch] ? mcp.code[ch] / (double)mcp.code[CH_S5V] : 0.0;
    if (!mcp.have[ch] || !s5v_ok() || ratio < RATIO_MIN || ratio > RATIO_MAX) {
        uint32_t r = q->readings + (mcp.have[ch] ? 1u : 0u);
        memset(q, 0, sizeof *q);
        q->readings = r;
        q->sig_v = mcp_volts(ch);
        return;                              // status 0: no reading
    }
    q->readings++;
    q->ring[q->i] = ratio;
    q->i = (uint8_t)((q->i + 1u) % 16u);
    if (q->n < 16) q->n++;
    int navg = hold[H_AVG] < q->n ? hold[H_AVG] : q->n;
    double sum = 0.0;
    for (int k = 1; k <= navg; k++) sum += q->ring[(q->i + 16 - k) % 16];
    q->ratio = sum / navg;

    double pa = (q->ratio - b[FB_ZERO] / 10000.0) / SENSOR_SPAN * b[FB_FS];
    q->head = pa / WATER_PA_PER_MM;
    uint16_t st = FS_OK;
    double h = 0.0, depth = q->head;
    if (tilt_valid()) {
        depth = tilt_correct(b, q->head, pitch(), roll(), &h);
        if (tilt_over()) st |= FS_TILT;
        if (q->head < 1.0 && h > 1.0) st |= FS_DRY_END;
    } else {
        st |= FS_NO_TILT;
    }
    bool held = moving() || (hold[H_PUMP_HOLD] && pump_on);
    if (held && q->reported) {
        st |= FS_HELD | (q->status & (FS_OVER | FS_TABLE));
    } else {
        bool over = false;
        double vol = 0.0, pct = 0.0;
        if (!table_volume(b, depth, &vol, &pct, &over)) st |= FS_TABLE;
        if (over) st |= FS_OVER;
        q->depth = depth;
        q->vol = vol;
        q->pct = pct;
        q->reported = true;
        if (held) st |= FS_HELD;
    }
    q->status = st;
}

// ---- commands (holding 46, ZERO / CAL on USB) ------------------------------------
static bool set_hold(uint16_t a, uint16_t v);

static bool fresh_zero(int f) {
    fresh_t *q = &fr[f];
    if (!(q->status & FS_OK)) return false;
    long z = lround(q->ratio * 10000.0);
    if (z < 0 || z > 5000) return false;
    return set_hold((uint16_t)(H_FRESH + f * FB_SIZE + FB_ZERO), (uint16_t)z);
}

static bool tilt_zero(void) {
    if (!tilt_valid() || moving()) return false;
    for (int a = 0; a < 3; a++) {
        long z = lround(tl.ang[a] * 100.0);
        if (z < -9000 || z > 9000) return false;
    }
    for (int a = 0; a < 3; a++) set_hold((uint16_t)(H_ZERO_X + a), (uint16_t)(int16_t)lround(tl.ang[a] * 100.0));
    return true;
}

// Fill-table point i (0-9) of tank f = volume v (0.1 unit) at the depth now.
static bool fresh_cal(int f, int i, uint16_t v) {
    fresh_t *q = &fr[f];
    if (!(q->status & FS_OK) || (q->status & FS_HELD) || i < 0 || i >= N_PTS) return false;
    long d = lround(q->depth * 10.0);
    if (d < 0) d = 0;
    if (d > 65535) return false;
    uint16_t base = (uint16_t)(H_FRESH + f * FB_SIZE);
    set_hold((uint16_t)(base + FB_DEPTH + i), (uint16_t)d);
    set_hold((uint16_t)(base + FB_VOL + i), v);
    if (hold[base + FB_NPTS] < i + 1) set_hold((uint16_t)(base + FB_NPTS), (uint16_t)(i + 1 < 2 ? 2 : i + 1));
    return true;
}

static void drive_restart_for_tanks(void) {
    drive_stop();
    clear_unused();
    drive_start();
}

static bool run_command(uint16_t v) {
    switch (v) {
    case CMD_TILT_ZERO: return tilt_zero();
    case CMD_ZERO_1: return fresh_zero(0);
    case CMD_ZERO_2: return fresh_zero(1);
    case 0: return true;         // nothing (a master writing a block back)
    case CMD_DEFAULTS: {
        uint16_t old_mode = hold[H_MODE];
        memcpy(hold, hold_default, sizeof hold);
        dirty = true;
        dirty_ms = now_ms();
        drive_restart_for_tanks();
        if (hold[H_MODE] != old_mode) tilt_restart(time_us_32(), false);
        return true;
    }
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
    if (a == H_MODE) tilt_restart(time_us_32(), false);
    if (a >= H_FRESH && (a - H_FRESH) % FB_SIZE == FB_USE && !v) {
        int f = (a - H_FRESH) / FB_SIZE;
        memset(&fr[f], 0, sizeof fr[f]);
        fr[f].status = FS_UNUSED;
    }
    return true;
}

// ---- Modbus data model (see modbus_rtu.h) ----------------------------------
enum {
    I_WET = 0, I_FAULT = 1, I_CHANGING = 2, I_LEVEL = 3, I_COUNT = 6, I_STATUS = 9, I_RAW = 10,
    I_FRESH = 26,                // 8 per fresh tank
    I_AUX_MV = 42, I_AUX_RATIO = 43, I_S5V_MV = 44,
    I_PITCH = 45, I_ROLL = 46, I_ANG = 47, I_TEMP = 50, I_SCL_STATUS = 51, I_MOTION = 52,
    N_INPUT = 53
};
enum { IF_VOL = 0, IF_PCT, IF_DEPTH, IF_HEAD, IF_RATIO, IF_MV, IF_STATUS, IF_READINGS, IF_SIZE };
_Static_assert(I_FRESH + N_FRESH * IF_SIZE == I_AUX_MV, "input map");
enum {                           // board status bits (input 9)
    ST_MCP = 1u << 0, ST_SCL = 1u << 1, ST_MOVING = 1u << 2, ST_PUMP = 1u << 3,
    ST_TILT = 1u << 4, ST_S5V = 1u << 5, ST_SAT = 1u << 6,
};
#define N_DISCRETE 18

static uint16_t u16_of(double v) {
    long r = lround(v);
    return (uint16_t)(r < 0 ? 0 : r > 65535 ? 65535 : r);
}
static uint16_t s16_of(double v) {
    long r = lround(v);
    return (uint16_t)(int16_t)(r < -32767 ? -32767 : r > 32767 ? 32767 : r);
}

static uint16_t board_status(void) {
    uint16_t s = 0;
    if (mcp.ok) s |= ST_MCP;
    if (tl.ok) s |= ST_SCL;
    if (moving()) s |= ST_MOVING;
    if (pump_on) s |= ST_PUMP;
    if (tilt_over()) s |= ST_TILT;
    if (mcp.ok && !s5v_ok()) s |= ST_S5V;
    if (tl.ok && (tl.sat || tl.sat_seen)) s |= ST_SAT;
    return s;
}

static uint16_t fresh_reg(int f, int k) {
    const fresh_t *q = &fr[f];
    bool ok = (q->status & FS_OK) != 0;
    switch (k) {
    case IF_VOL: return ok ? u16_of(q->vol) : 0;
    case IF_PCT: return ok ? u16_of(q->pct < 0 ? 0 : q->pct > 1000 ? 1000 : q->pct) : 0;
    case IF_DEPTH: return ok ? s16_of(q->depth * 10.0) : 0;
    case IF_HEAD: return ok ? s16_of(q->head * 10.0) : 0;
    case IF_RATIO: return ok ? u16_of(q->ratio * 10000.0) : 0;
    case IF_MV: return u16_of(q->sig_v * 1000.0);
    case IF_STATUS: return q->status;
    default: return (uint16_t)q->readings;
    }
}

static uint16_t input_reg(uint16_t a) {
    if (a >= I_RAW && a < I_RAW + N_PROBES) return raw_of(a - I_RAW);
    if (a >= I_FRESH && a < I_AUX_MV) return fresh_reg((a - I_FRESH) / IF_SIZE, (a - I_FRESH) % IF_SIZE);
    if (a >= I_LEVEL && a < I_LEVEL + N_TANKS) return tank_level(a - I_LEVEL);
    if (a >= I_COUNT && a < I_COUNT + N_TANKS) return tank_count(a - I_COUNT);
    if (a >= I_ANG && a < I_ANG + 3) return tilt_valid() ? s16_of(tl.ang[a - I_ANG] * 100.0) : 0;
    switch (a) {
    case I_WET: return wet_bits();
    case I_FAULT: return fault_bits();
    case I_CHANGING: return changing_bits();
    case I_STATUS: return board_status();
    case I_AUX_MV: return u16_of(mcp_volts(CH_AUX) * 1000.0);
    case I_AUX_RATIO:
        return s5v_ok() && mcp.have[CH_AUX] ? u16_of(mcp.code[CH_AUX] * 10000.0 / mcp.code[CH_S5V]) : 0;
    case I_S5V_MV: return u16_of(mcp_volts(CH_S5V) * 1000.0);
    case I_PITCH: return s16_of(pitch() * 100.0);
    case I_ROLL: return s16_of(roll() * 100.0);
    case I_TEMP: return tilt_valid() ? s16_of(tl.temp * 10.0) : 0;
    case I_SCL_STATUS: return tl.status;
    case I_MOTION: return tilt_valid() ? tl.pp_mg : 0;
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
    if (table != MB_DISCRETE) return false;
    if (a < N_PROBES) return pr[a].wet;
    if (a == 16) return pump_on;
    if (a == 17) return moving();
    return false;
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
    printf("R? | S? | W? | A? | X? | G? | G p t | T? | T n v | ZERO T | ZERO n | CAL n i v | "
           "SET a v | GET a | SAVE | E 0/1 | M a [baud] | M? | P | V?\n");
}

static void print_state(void) {
    printf("S %04X %04X %04X %u %u %u\n", wet_bits(), changing_bits(), fault_bits(), tank_level(0),
           tank_level(1), tank_level(2));
}

static void print_fresh(void) {
    for (int f = 0; f < N_FRESH; f++) {
        const fresh_t *q = &fr[f];
        printf("W %d vol %.1f pct %.1f depth %.1f sensor %.1f ratio %.4f sig %.3f status %04X\n", f + 1,
               fresh_reg(f, IF_VOL) / 10.0, fresh_reg(f, IF_PCT) / 10.0, (int16_t)fresh_reg(f, IF_DEPTH) / 10.0,
               (int16_t)fresh_reg(f, IF_HEAD) / 10.0, q->status & FS_OK ? q->ratio : 0.0, q->sig_v, q->status);
    }
}

static void print_adc(void) {
    printf("A S5V %.4f SIG1 %.4f SIG2 %.4f AUX %.4f codes %ld %ld %ld %ld MCP3424 %s\n", mcp_volts(CH_S5V),
           mcp_volts(CH_SIG1), mcp_volts(CH_SIG2), mcp_volts(CH_AUX), (long)mcp.code[0], (long)mcp.code[1],
           (long)mcp.code[2], (long)mcp.code[3], mcp.ok ? "ok" : "none");
}

static void print_tilt(void) {
    if (!tilt_valid()) {
        printf("X SCL3300 %s status %04X starts %lu\n", tl.ok ? "starting" : "none", tl.status,
               (unsigned long)tl.starts);
        return;
    }
    printf("X pitch %.2f roll %.2f x %.2f y %.2f z %.2f temp %.1f status %04X motion %u moving %d SCL3300 ok\n",
           pitch(), roll(), tl.ang[0], tl.ang[1], tl.ang[2], tl.temp, tl.status, tl.pp_mg, moving() ? 1 : 0);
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
    } else if ((arg = word(line, "ZERO")) != NULL) {
        bool ok = false;
        if (strcmp(arg, "T") == 0) ok = tilt_zero();
        else if (parse_num(arg, 10, N_FRESH, &n) && n >= 1) ok = fresh_zero((int)n - 1);
        if (ok) {
            printf("OK\n");
            return;
        }
    } else if ((arg = word(line, "CAL")) != NULL) {
        char *e1, *e2;
        unsigned long f = strtoul(arg, &e1, 10);
        unsigned long i = strtoul(e1, &e2, 10);
        if (e1 != arg && e2 != e1 && f >= 1 && f <= N_FRESH && i >= 1 && i <= N_PTS &&
            parse_num(e2, 10, 0xFFFF, &v) && fresh_cal((int)f - 1, (int)i - 1, (uint16_t)v)) {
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
        case 'W':
            if (!is_query(line)) break;
            print_fresh();
            return;
        case 'A':
            if (!is_query(line)) break;
            print_adc();
            return;
        case 'X':
            if (!is_query(line)) break;
            print_tilt();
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
    gpio_init(TILT_CS);                      // SCL3300 deselected
    gpio_put(TILT_CS, 1);
    gpio_set_dir(TILT_CS, GPIO_OUT);
    gpio_init(PUMP_PIN);                     // pump input: 47k + Zener on the board
    gpio_set_dir(PUMP_PIN, GPIO_IN);
    gpio_pull_down(PUMP_PIN);                // reads off with nothing on J9
#ifdef PICO_DEFAULT_LED_PIN
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
#endif
}

static void bus_init(void) {
    i2c_init(i2c0, I2C_BAUD);
    gpio_set_function(I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_SDA);                   // 4k7 on the board as well
    gpio_pull_up(I2C_SCL);
    spi_init(TILT_SPI, TILT_BAUD);
    spi_set_format(TILT_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(TILT_SCK, GPIO_FUNC_SPI);
    gpio_set_function(TILT_MOSI, GPIO_FUNC_SPI);
    gpio_set_function(TILT_MISO, GPIO_FUNC_SPI);
}

static void board_init(void) {
    io_init();                 // drive low, SCL3300 CS high before anything else
    stdio_init_all();          // USB CDC serial
    load_settings();
    for (int p = 0; p < N_PROBES; p++) PROBE_AT[p / 8][PROBE_MUX[p]] = (uint8_t)p;
    for (int f = 0; f < N_FRESH; f++)
        if (!fblock(f)[FB_USE]) fr[f].status = FS_UNUSED;
    adc_init();
    adc_gpio_init(AIN1_PIN);
    adc_gpio_init(AIN2_PIN);
    bus_init();
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_TANK5);
    uint32_t now = time_us_32();
    mcp.retry_us = now - MCP_RETRY_US;
    tilt_restart(now, false);
    drive_start();
}

static void update_led(uint32_t t) {
#ifdef PICO_DEFAULT_LED_PIN
    bool fault = !mcp.ok || !tl.ok;
    gpio_put(PICO_DEFAULT_LED_PIN, fault ? (t / 100u) & 1u : (t / 500u) & 1u);
#else
    (void)t;
#endif
}

static void board_poll(void) {
    static uint64_t last_state = UINT64_MAX;
    usb_poll();
    mb_poll();

    uint32_t t = now_ms(), us = time_us_32();
    update_probes(t);
    pump_task(t);
    mcp_task(us);
    tilt_task(us);
    update_led(t);

    uint64_t state = wet_bits() | (uint64_t)changing_bits() << 16 | (uint64_t)fault_bits() << 32 |
                     (uint64_t)tank_level(0) << 48 | (uint64_t)tank_level(1) << 53 | (uint64_t)tank_level(2) << 58;
    if (state != last_state) {
        last_state = state;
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
