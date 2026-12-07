// FRESH2 firmware for the Raspberry Pi Pico (RP2040), Pico SDK, C.
// The fresh-water tanks and the trailer's level on one board: 2 fresh tanks
// on 0.5-4.5 V ratiometric pressure sensors (MCP3424, 18 bit), an SCL3300
// inclinometer that corrects them for the RV not being level and drives a
// 6-LED level panel through an OUT-SINK bank (ULN2803A, 8 channels), a
// pump-running input, RS485 Modbus RTU and USB serial. tank5 with the
// holding-tank probes taken off (they went to level16). Circuits: the notes
// at the top of ../build_fresh2.py. Register map:
// ../../lib/firmware/REGISTERS.md (fresh2).
//
// ---- Fresh tanks (pressure) -------------------------------------------------
// The MCP3424 converts one channel at a time, one-shot, 18 bit (267 ms):
// CH1 S5V (the sensors' supply), CH3 sensor 1, CH4 sensor 2, CH2 AUX, then
// round again (about 1.07 s a round). Every input is divided by 3 (20k / 10k).
// ratio = SIG / S5V (both through equal dividers, so the supply cancels),
// averaged over the last N readings (holding 10). A 0.5-4.5 V sensor on 5 V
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
// "still time" after), and while the pump runs if holding 9 = 1; the head
// at the sensor and the ratio always follow the sensor.
//
// ---- Tilt (SCL3300-D01 on SPI0, 3 MHz, mode 0) -------------------------------
// Start-up per Murata's datasheet (Rev. 4, Table 11): SW reset, wait 3 ms,
// set the mode (holding 8, default 4: inclination, 10 Hz, low noise), enable
// the angle outputs (ANG_CTRL = 1Fh), wait 25 / 15 / 100 / 100 ms (mode 1 / 2 /
// 3 / 4), read STATUS, STATUS, WHOAMI, STATUS (Table 11 steps 7-9: the
// response to the third frame must have RS = 01, and the last STATUS read
// clears the start-up flags), then WHOAMI must read C1h. Then every 20 ms: ACC_X/Y/Z, ANG_X/Y/Z,
// temperature, STATUS (and WHOAMI again, checked on the next round). Every
// response's CRC, return status and address are checked. 25 samples (0.5 s)
// make a window: its mean angles are the tilt; if any acceleration axis moved
// more than the motion threshold (holding 6, mg) peak to peak in it, or the
// sensor saturated, the RV is moving. A device that reset itself, reports a
// digital / clock / memory / power error, or answers wrongly for 0.5 s is
// started again (1 s later if the start failed). Modes 3 and 4 work only
// within 10 degrees of the board lying flat (datasheet 2.11.1): a board
// mounted on edge needs mode 1.
// The RV's pitch and roll come from two of the sensor's axes (holding 0, 1:
// 0 +X, 1 +Y, 2 +Z, 3 -X, 4 -Y, 5 -Z; board flat: +X along the RV, +Y
// across), each minus its zero (holding 2-4), learned with the RV parked
// level (ZERO T, or command 1).
//
// ---- Level LEDs (J1 LEVEL LEDS, OUT-SINK bank) --------------------------------
// OUT1-8 = GP15 down to GP8 -> ULN2803A inputs 1-8 (high = the output sinks =
// the LED is on). Each pin runs on its PWM channel (slices 4-7) at 1 kHz; an
// output that is on gets the brightness (holding 16, 1-100 %) as its duty,
// 100 % keeps the pin high. Mode (holding 12): 0 off, 1 level indicator
// (default), 2 manual (OUT1-6 follow holding 13 bits 0-5). OUT7 and OUT8 are
// spares: they follow holding 13 bits 6 and 7 in every mode.
// Level indicator, per axis, with a = the axis angle minus its zero in 0.01
// deg (input 20 / 21: + = that axis's + end up):
//   width axis  -> OUT1 (+ end low, red), OUT2 (level, green), OUT3 (- end low, red)
//   length axis -> OUT4 (+ end low),      OUT5 (level),        OUT6 (- end low)
//   |a| <= level band (holding 14)        the green on, the reds off
//   level band < |a| <= near band (15)    the low end's red blinks, 1 Hz
//   |a| > near band                       the low end's red on
//   a > 0: the - end is low (OUT3 / OUT6); a < 0: the + end (OUT1 / OUT4).
// Moving out past a band edge changes the LEDs at once; coming back in, the
// angle has to be 0.05 deg inside the edge (at most half the band), so an LED
// doesn't flicker on an edge. The angles are live (0.5 s means), never held.
// SCL3300 not started or not answering: OUT1-6 off but OUT2 and OUT5, which
// blink together at 4 Hz.
// Auto-off (holding 17, minutes, 0 = never): all eight outputs go dark this
// long after power-up or after the pattern (which outputs are on / blinking)
// last changed; a new pattern, or any write to holding 12-17, lights them
// again.
//
// ---- USB serial (CDC) ------------------------------------------------------
// Commands are text lines, ending in CR and/or LF, case-insensitive.
//
//   W?          fresh tanks, one line each -> W n vol .. pct .. depth .. sensor ..
//               ratio .. sig .. status ..
//   A?          MCP3424: volts at the connectors and raw codes
//   X?          tilt: pitch, roll, the three angles, temperature, status, motion
//   L?          level LEDs -> L mode m out o1 ... o8 bits hhhh bright % auto-off
//               min dark 0/1 (each output 0 off, 1 on, B blinking 1 Hz, F 4 Hz)
//   L m         LED mode m: 0 off, 1 level indicator, 2 manual    -> OK
//   O?          manual output bits -> O hh
//   O hh        manual output bits (hex, bit 0 = OUT1) = holding 13 -> OK
//   ZERO T      the RV is parked level: learn the tilt zero       -> OK
//   ZERO n      fresh tank n (1, 2) is empty: zero its sensor     -> OK
//   CAL n i v   fresh tank n: fill-table point i (1-10) is volume v (in 0.1
//               units) at the depth now                           -> OK
//   SET a v     write holding register a (0-69, same checks as Modbus) -> OK
//   GET a       read holding register a                           -> GET a v
//   SAVE        settings to flash now                             -> OK
//   E v         state-change events on/off (default on)           -> OK
//   M a [b]     Modbus address 1-247 [and baud], saved in flash   -> OK
//   M?          -> M address baud good-frames bad-crc-frames
//   P           ping                                              -> OK
//   V?          firmware version
//   ?, H, HELP  list of commands
// Anything else -> ERR <line>.
// Unsolicited line (events on): L ... as L?, when the LED pattern changes or
// the LEDs time out.
//
// ---- RS485 Modbus RTU (default address 1, 19200 8N1) ---------------------
//   discrete 0       pump running;  1  moving;  2-9  OUT1-8 driven (on or blinking)
//   input 0          status bits
//   input 1-8        fresh tank 1: volume 0.1 unit | percent 0.1 % | depth at
//                    the centre 0.1 mm s16 | head at the sensor 0.1 mm s16 |
//                    ratio 0.0001 | signal mV | status | readings (wraps)
//   input 9-16       fresh tank 2, the same
//   input 17-19      AUX mV, AUX ratio 0.0001, S5V mV
//   input 20-27      pitch, roll 0.01 deg s16 | angle X, Y, Z 0.01 deg s16 |
//                    SCL3300 temperature 0.1 C s16 | SCL3300 STATUS | motion mg
//   input 28         OUT1-8 driven (bit 0 = OUT1); bits 8-15: those blinking
//   holding 0-10     tilt and fresh-tank settings;  11  command
//   holding 12-17    level LEDs
//   holding 18-43    fresh tank 1;  44-69  fresh tank 2
//   holding 100 / 101, input 100-103: the series' (board type 11)
// Holding 0-10 and 12-69 are saved in flash 2 s after the last change.
//
// Pin map (matches fresh2/build_fresh2.py):
//   SPI0   = GP2 SCK, GP3 MOSI, GP4 MISO, GP5 CS -> SCL3300 U7
//   OUT1-8 = GP15, GP14, GP13, GP12, GP11, GP10, GP9, GP8 -> ULN2803A U2
//            inputs 1-8 -> J1 LEVEL LEDS
//   RS485  = GP18 TX (module DI), GP17 RX (RO), GP16 DE (DE + RE#)
//   I2C0   = GP20 SDA, GP21 SCL (4k7 pull-ups) -> MCP3424 U6 (0x68)
//   PUMP   = GP22 (12 V -> 47k -> 3.3 V Zener; high = pump running)
//   LED    = GP25 (the Pico's): 1 Hz blink = running, 5 Hz = MCP3424 or
//            SCL3300 not answering

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/clocks.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "hardware/pwm.h"
#include "hardware/spi.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "modbus_rtu.h"
#include "pico/stdlib.h"

#define FW_VERSION "fresh2 1.0"
#define FW_VERSION_REG 0x0100
#define N_FRESH 2
#define N_PTS 10                 // fill-table points per fresh tank
#define N_OUT 8                  // OUT-SINK channels

// ---- pins (fresh2/build_fresh2.py, PICO_LEFT / PICO_OUT / PICO_RIGHT) ---------
#define TILT_SCK 2               // SCK
#define TILT_MOSI 3              // MOSI
#define TILT_MISO 4              // MISO
#define TILT_CS 5                // CSB
#define OUT8_PIN 8               // DRV8
#define OUT7_PIN 9               // DRV7
#define OUT6_PIN 10              // DRV6
#define OUT5_PIN 11              // DRV5
#define OUT4_PIN 12              // DRV4
#define OUT3_PIN 13              // DRV3
#define OUT2_PIN 14              // DRV2
#define OUT1_PIN 15              // DRV1
#define RS485_DE 16              // DE485
#define RS485_RX 17              // RX485
#define RS485_TX 18              // TX485
#define I2C_SDA 20               // SDA
#define I2C_SCL 21               // SCL
#define PUMP_PIN 22              // PUMP

// ULN2803A input n = OUTn (U2 is turned 180: output pin 19 - n -> J1)
static const uint OUT_PINS[N_OUT] = {OUT1_PIN, OUT2_PIN, OUT3_PIN, OUT4_PIN,
                                     OUT5_PIN, OUT6_PIN, OUT7_PIN, OUT8_PIN};

#define SAVE_DELAY_MS 2000u      // settings go to flash this long after the last change

// ---- settings = holding registers 0-69 ---------------------------------------
enum {
    H_AX_LEN = 0, H_AX_WID = 1,  // sensor axis along / across the RV
    H_ZERO_X = 2,                // 2-4 zero of angle X, Y, Z, 0.01 deg s16
    H_TILT_MAX = 5,              // tilt limit, 0.1 deg
    H_MOTION = 6,                // motion threshold, mg peak to peak
    H_STILL = 7,                 // still time after motion, s
    H_MODE = 8,                  // SCL3300 mode 1-4
    H_PUMP_HOLD = 9,             // hold the fresh readings while the pump runs
    H_AVG = 10,                  // fresh-tank readings averaged
    H_CMD = 11,                  // command (reads 0, not saved)
    H_LED_MODE = 12,             // 0 off, 1 level indicator, 2 manual
    H_LED_MAN = 13,              // manual output bits (OUT7 / OUT8: every mode)
    H_LEVEL_BAND = 14,           // level band, 0.01 deg
    H_NEAR_BAND = 15,            // near band, 0.01 deg (above the level band)
    H_BRIGHT = 16,               // brightness, %
    H_AUTO_OFF = 17,             // LEDs dark after this many minutes (0 = never)
    H_FRESH = 18,                // fresh tank blocks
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
enum { LM_OFF = 0, LM_LEVEL = 1, LM_MANUAL = 2 };   // holding 12

static uint16_t hold[N_HOLD];
static uint16_t hold_default[N_HOLD];
static bool dirty;               // changed since the last save
static uint32_t dirty_ms;

static void make_defaults(void) {
    uint16_t *d = hold_default;
    memset(d, 0, sizeof hold_default);
    d[H_AX_LEN] = 0;             // +X along the RV
    d[H_AX_WID] = 1;             // +Y across
    d[H_TILT_MAX] = 30;          // 3.0 deg
    d[H_MOTION] = 20;            // 20 mg
    d[H_STILL] = 10;             // 10 s
    d[H_MODE] = 4;
    d[H_PUMP_HOLD] = 0;
    d[H_AVG] = 4;
    d[H_LED_MODE] = LM_LEVEL;
    d[H_LED_MAN] = 0;
    d[H_LEVEL_BAND] = 30;        // 0.30 deg
    d[H_NEAR_BAND] = 100;        // 1.00 deg
    d[H_BRIGHT] = 100;           // %
    d[H_AUTO_OFF] = 0;           // always on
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

// One register on its own; the near band must also stay above the level
// band (bands_ok).
static bool hold_ok(uint16_t a, uint16_t v) {
    int16_t s = (int16_t)v;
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
    case H_LED_MODE: return v <= LM_MANUAL;
    case H_LED_MAN: return v <= 0xFF;
    case H_LEVEL_BAND: return v >= 1 && v <= 1000;
    case H_NEAR_BAND: return v >= 2 && v <= 3000;
    case H_BRIGHT: return v >= 1 && v <= 100;
    case H_AUTO_OFF: return v <= 1440;
    default: return false;
    }
}

static bool bands_ok(uint16_t level, uint16_t near) { return near > level; }

// Saved in the 4 kB sector just below the one modbus_rtu.c uses.
#define SET_OFFSET (MB_BOARD_FLASH_TOP - FLASH_SECTOR_SIZE)
#define SET_MAGIC 0x32535246u    // "FRS2"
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
    if (!bands_ok(s->hold[H_LEVEL_BAND], s->hold[H_NEAR_BAND])) return;
    memcpy(hold, s->hold, sizeof hold);
}

static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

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
    watchdog_update();
    uint32_t irq = save_and_disable_interrupts();   // nothing may run from flash now
    flash_range_erase(SET_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(SET_OFFSET, page, FLASH_PAGE_SIZE);
    restore_interrupts(irq);                         // the PWM ran on in hardware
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
#define TILT_BAUD 3000000u       // the datasheet recommends 2-4 MHz; asking 3 MHz gives about 2.98 MHz at 125 MHz
#define TILT_GAP_US 15u          // CSB high between frames, at least 10 us (margin for the 1 us timer)
#define TILT_PERIOD_US 20000u    // one round of readings
#define TILT_WINDOW 25           // rounds per window (0.5 s)
#define TILT_BAD_MAX 25          // bad rounds in a row before a restart
#define TILT_STALE_MAX 25        // flagged rounds in a row (0.5 s) before the angles go stale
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
#define SCL_ST_RESTART 0x039Fu   // DIGI1, DIGI2, CLK, PWR, MEM, PD, MODE_CHANGE (not asked for after
                                 // start-up: Table 27 wants a reset), PIN_CONTINUITY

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
    uint8_t flagged;             // rounds in a row with a flag up (readings not usable)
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
    if (flagged) {                                      // this round's readings aren't usable
        // A flag that stays up (SAT more than 10 degrees off flat in mode 3 / 4,
        // a temperature flag) would leave the last window's angles standing:
        // after 0.5 s they are dropped, so the panel shows "no tilt" and the
        // registers read 0, until a clean window again.
        if (++tl.flagged >= TILT_STALE_MAX) {
            tl.flagged = TILT_STALE_MAX;
            tl.have = false;
            bool sat = tl.sat;               // keep status bit 6 while it lasts
            tilt_window_clear();
            tl.sat = sat;
        }
        return;
    }
    tl.flagged = 0;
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

// Moving: motion (or SAT) seen within the still time. Needs the sensor
// running, not a full window: a SAT flag that stays up while driving drops the
// angles (above) but still counts as moving. Old motion is forgotten once the
// still time is over, so the 32-bit ms clock can't wrap back onto it.
static bool moving(void) {
    if (!tl.ok || !tl.motion_seen) return false;
    if (now_ms() - tl.motion_ms < (uint32_t)hold[H_STILL] * 1000u) return true;
    tl.motion_seen = false;
    return false;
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
enum {                           // fresh tank status bits (input 7 / 15)
    FS_OK = 1u << 0,             // reading valid (sensor in range, S5V right, ADC answering)
    FS_HELD = 1u << 1,           // moving or pumping: depth / volume / percent held
    FS_TILT = 1u << 2,           // tilted beyond the limit (holding 5)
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
        // status 0: no reading. The last reported depth / volume are kept
        // (not shown while status is 0) so a hold while moving or pumping
        // still holds them when readings come back.
        fresh_t keep = *q;
        memset(q, 0, sizeof *q);
        q->readings = keep.readings + (mcp.have[ch] ? 1u : 0u);
        q->reported = keep.reported;
        q->depth = keep.depth;
        q->vol = keep.vol;
        q->pct = keep.pct;
        q->sig_v = mcp_volts(ch);
        return;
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

// ---- commands (holding 11, ZERO / CAL on USB) ------------------------------------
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

static uint16_t u16_of(double v) {
    long r = lround(v);
    return (uint16_t)(r < 0 ? 0 : r > 65535 ? 65535 : r);
}
static uint16_t s16_of(double v) {
    long r = lround(v);
    return (uint16_t)(int16_t)(r < -32767 ? -32767 : r > 32767 ? 32767 : r);
}

// ---- level LEDs (J1: OUT-SINK bank, ULN2803A U2) --------------------------------
#define LED_PWM_HZ 1000u
#define LED_WRAP 999u                // PWM top: 1000 steps a period
#define LED_HYST 5                   // 0.01 deg: back in past a band edge by this much
#define BLINK_MS 1000u               // level indicator: 1 Hz, 500 ms on
#define FAULT_BLINK_MS 250u          // SCL3300 not answering: 4 Hz, 125 ms on
#define OUT_SPARE 0xC0u              // OUT7, OUT8: holding 13 bits 6, 7 in every mode
enum { Z_LEVEL, Z_NEAR, Z_FAR };     // where an axis's angle is
enum { AX_WID = 0, AX_LEN = 1 };     // width axis: OUT1-3, length axis: OUT4-6

static struct {
    uint8_t zone[2];             // width, length
    uint8_t on, slow, fast;      // on, blinking 1 Hz, blinking 4 Hz (bit 0 = OUT1)
    uint32_t pattern;            // the three packed: a change wakes the LEDs
    uint32_t wake_ms;            // power-up, last pattern change or LED setting written
    bool dark;                   // timed out (auto-off)
    uint8_t lit;                 // outputs on this instant
    uint16_t level[N_OUT];       // PWM level set on each output
} led = {.pattern = UINT32_MAX};
static bool events_on = true;     // L line when the pattern changes

static void led_wake(void) {
    led.wake_ms = now_ms();
    led.dark = false;
}

// The zone of angle a (0.01 deg) for an axis that was in zone z: out past an
// edge at once, back in only LED_HYST inside it (at most half the band).
static uint8_t led_zone(uint8_t z, int a) {
    int m = abs(a), lb = hold[H_LEVEL_BAND], nb = hold[H_NEAR_BAND];
    int hl = lb / 2 < LED_HYST ? lb / 2 : LED_HYST;
    int hn = (nb - lb) / 2 < LED_HYST ? (nb - lb) / 2 : LED_HYST;
    uint8_t out = m > nb ? Z_FAR : m > lb ? Z_NEAR : Z_LEVEL;
    if (out >= z) return out;
    uint8_t in = m > nb - hn ? Z_FAR : m > lb - hl ? Z_NEAR : Z_LEVEL;
    return in < z ? in : z;
}

// Axis k's angle, 0.01 deg, as input 20 / 21.
static int axis_centi(int k) { return (int16_t)s16_of((k == AX_LEN ? pitch() : roll()) * 100.0); }

// Which outputs should be on / blinking now (before the auto-off).
static void led_pattern(uint8_t *on, uint8_t *slow, uint8_t *fast) {
    uint8_t man = (uint8_t)hold[H_LED_MAN];
    *on = man & OUT_SPARE;
    *slow = *fast = 0;
    if (hold[H_LED_MODE] == LM_MANUAL) {
        *on = man;
        return;
    }
    if (hold[H_LED_MODE] != LM_LEVEL) return;
    if (!tilt_valid()) {                     // no tilt: both greens blink fast
        *fast = 1u << 1 | 1u << 4;
        led.zone[AX_WID] = led.zone[AX_LEN] = Z_LEVEL;   // afresh when it's back
        return;
    }
    for (int k = 0; k < 2; k++) {
        int a = axis_centi(k);
        uint8_t z = led.zone[k] = led_zone(led.zone[k], a);
        int base = 3 * k;                    // OUT1 / OUT4: + end low
        uint8_t red = (uint8_t)(1u << (a > 0 ? base + 2 : base));
        if (z == Z_LEVEL) *on |= (uint8_t)(2u << base);
        else if (z == Z_NEAR) *slow |= red;
        else *on |= red;
    }
}

static void led_task(uint32_t t) {
    uint8_t on, slow, fast;
    led_pattern(&on, &slow, &fast);
    led.on = on;
    led.slow = slow;
    led.fast = fast;
    uint32_t pat = on | (uint32_t)slow << 8 | (uint32_t)fast << 16;
    if (pat != led.pattern) {
        led.pattern = pat;
        led_wake();
    }
    uint32_t off_ms = hold[H_AUTO_OFF] * 60000u;
    if (!led.dark && off_ms && t - led.wake_ms >= off_ms) led.dark = true;   // stays dark until woken
    uint8_t lit = 0;
    if (!led.dark) {
        lit = on;
        if (t % BLINK_MS < BLINK_MS / 2) lit |= slow;
        if (t % FAULT_BLINK_MS < FAULT_BLINK_MS / 2) lit |= fast;
    }
    led.lit = lit;
    uint16_t lvl = (uint16_t)(hold[H_BRIGHT] * (LED_WRAP + 1u) / 100u);   // 100 %: always high
    for (int i = 0; i < N_OUT; i++) {
        uint16_t want = (lit >> i) & 1u ? lvl : 0;
        if (want != led.level[i]) {
            led.level[i] = want;
            pwm_set_gpio_level(OUT_PINS[i], want);
        }
    }
}

// OUT1-8 driven (on or blinking; 0 while dark), and in bits 8-15 those blinking.
static uint16_t led_bits(void) {
    if (led.dark) return 0;
    uint8_t blink = led.slow | led.fast;
    return (uint16_t)((led.on | blink) | blink << 8);
}

// ---- setting changes and commands (holding 11) -----------------------------------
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
        led_wake();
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
    if (a == H_LEVEL_BAND && !bands_ok(v, hold[H_NEAR_BAND])) return false;
    if (a == H_NEAR_BAND && !bands_ok(hold[H_LEVEL_BAND], v)) return false;
    if (a >= H_LED_MODE && a <= H_AUTO_OFF) led_wake();   // any LED setting written
    if (hold[a] == v) return true;
    hold[a] = v;
    dirty = true;
    dirty_ms = now_ms();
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
    I_STATUS = 0,
    I_FRESH = 1,                 // 8 per fresh tank
    I_AUX_MV = 17, I_AUX_RATIO = 18, I_S5V_MV = 19,
    I_PITCH = 20, I_ROLL = 21, I_ANG = 22, I_TEMP = 25, I_SCL_STATUS = 26, I_MOTION = 27,
    I_LEDS = 28,
    N_INPUT = 29
};
enum { IF_VOL = 0, IF_PCT, IF_DEPTH, IF_HEAD, IF_RATIO, IF_MV, IF_STATUS, IF_READINGS, IF_SIZE };
_Static_assert(I_FRESH + N_FRESH * IF_SIZE == I_AUX_MV, "input map");
enum {                           // board status bits (input 0)
    ST_MCP = 1u << 0, ST_SCL = 1u << 1, ST_MOVING = 1u << 2, ST_PUMP = 1u << 3,
    ST_TILT = 1u << 4, ST_S5V = 1u << 5, ST_SAT = 1u << 6, ST_DARK = 1u << 7,
};
enum { D_PUMP = 0, D_MOVING = 1, D_OUT = 2, N_DISCRETE = D_OUT + N_OUT };

static uint16_t board_status(void) {
    uint16_t s = 0;
    if (mcp.ok) s |= ST_MCP;
    if (tl.ok) s |= ST_SCL;
    if (moving()) s |= ST_MOVING;
    if (pump_on) s |= ST_PUMP;
    if (tilt_over()) s |= ST_TILT;
    if (mcp.ok && !s5v_ok()) s |= ST_S5V;
    if (tl.ok && (tl.sat || tl.sat_seen)) s |= ST_SAT;
    if (led.dark) s |= ST_DARK;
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
    if (a >= I_FRESH && a < I_AUX_MV) return fresh_reg((a - I_FRESH) / IF_SIZE, (a - I_FRESH) % IF_SIZE);
    if (a >= I_ANG && a < I_ANG + 3) return tilt_valid() ? s16_of(tl.ang[a - I_ANG] * 100.0) : 0;
    switch (a) {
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
    case I_LEDS: return led_bits();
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
    if (a == D_PUMP) return pump_on;
    if (a == D_MOVING) return moving();
    if (a >= D_OUT && a < D_OUT + N_OUT) return (led_bits() >> (a - D_OUT)) & 1u;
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
    printf("W? | A? | X? | L? | L m | O? | O hh | ZERO T | ZERO n | CAL n i v | "
           "SET a v | GET a | SAVE | E 0/1 | M a [baud] | M? | P | V?\n");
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

// L mode m out o1 .. o8 (0 off, 1 on, B 1 Hz, F 4 Hz) bits (input 28) ...
static void print_leds(void) {
    printf("L mode %u out", hold[H_LED_MODE]);
    for (int i = 0; i < N_OUT; i++) {
        char c = led.dark ? '0' : (led.fast >> i) & 1u ? 'F' : (led.slow >> i) & 1u ? 'B'
                                : (led.on >> i) & 1u ? '1' : '0';
        printf(" %c", c);
    }
    printf(" bits %04X bright %u auto-off %u dark %d\n", led_bits(), hold[H_BRIGHT], hold[H_AUTO_OFF],
           led.dark ? 1 : 0);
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
        case 'L':
            if (is_query(line)) {
                print_leds();
                return;
            }
            if (!parse_num(a1, 10, LM_MANUAL, &v) || !set_hold(H_LED_MODE, (uint16_t)v)) break;
            printf("OK\n");
            return;
        case 'O':
            if (is_query(line)) {
                printf("O %02X\n", hold[H_LED_MAN]);
                return;
            }
            if (!parse_num(a1, 16, 0xFF, &v) || !set_hold(H_LED_MAN, (uint16_t)v)) break;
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
    for (int i = 0; i < N_OUT; i++) {        // ULN2803A inputs low: every LED off
        gpio_init(OUT_PINS[i]);
        gpio_put(OUT_PINS[i], 0);
        gpio_set_dir(OUT_PINS[i], GPIO_OUT);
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

// Every OUT pin to its PWM channel (GP8-15 = slices 4-7, A and B), 1 kHz,
// level 0 until led_task sets it.
static void led_init(void) {
    float div = (float)clock_get_hz(clk_sys) / (float)(LED_PWM_HZ * (LED_WRAP + 1u));
    for (int i = 0; i < N_OUT; i++) {
        uint slice = pwm_gpio_to_slice_num(OUT_PINS[i]);
        pwm_set_clkdiv(slice, div);
        pwm_set_wrap(slice, LED_WRAP);
        pwm_set_gpio_level(OUT_PINS[i], 0);
        pwm_set_enabled(slice, true);
        gpio_set_function(OUT_PINS[i], GPIO_FUNC_PWM);
        led.level[i] = 0;
    }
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
    io_init();                 // LEDs off, SCL3300 CS high before anything else
    stdio_init_all();          // USB CDC serial
    load_settings();
    for (int f = 0; f < N_FRESH; f++)
        if (!fblock(f)[FB_USE]) fr[f].status = FS_UNUSED;
    led_init();
    led_wake();                // auto-off counts from power-up
    bus_init();
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_FRESH2);
    uint32_t now = time_us_32();
    mcp.retry_us = now - MCP_RETRY_US;
    tilt_restart(now, false);
}

static void status_led(uint32_t t) {
#ifdef PICO_DEFAULT_LED_PIN
    bool fault = !mcp.ok || !tl.ok;
    gpio_put(PICO_DEFAULT_LED_PIN, fault ? (t / 100u) & 1u : (t / 500u) & 1u);
#else
    (void)t;
#endif
}

static void board_poll(void) {
    static uint32_t last_state = UINT32_MAX;
    usb_poll();
    mb_poll();

    uint32_t t = now_ms(), us = time_us_32();
    pump_task(t);
    mcp_task(us);
    tilt_task(us);
    led_task(t);
    status_led(t);

    uint32_t state = led.pattern | (uint32_t)led.dark << 24;
    if (state != last_state) {
        last_state = state;
        if (events_on && stdio_usb_connected()) print_leds();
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
