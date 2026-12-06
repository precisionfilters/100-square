// DC3 firmware for the Raspberry Pi Pico (RP2040), Pico SDK, C.
// Three-channel DC power monitor: one INA228 per channel on I2C0, a shared
// ALERT line, RS485 Modbus RTU and a USB serial port. How a channel measures:
// ../DESIGN.md. Register map: ../../lib/firmware/REGISTERS.md (dc3).
//
// ---- USB serial (CDC) ------------------------------------------------------
// Commands are text lines, ending in CR and/or LF, case-insensitive.
// n is a channel, 1-3.
//
//   R?          all readings, incl. raw shunt and bus codes, counters, status
//   Z n         zero channel n's current (no current flowing!), saved -> OK
//   CAL I n a   a known current of a amps flows through channel n now: set
//               its current calibration so the reading matches   -> CAL I n factor
//   CAL V n v   channel n's IN is at v volts (multimeter): set its voltage
//               calibration                                      -> CAL V n factor
//   CAL?        -> CAL 1 I factor V factor OFFSET x 2 ... 3 ...  (factor x 1/10000,
//               offset 0.1 uV)
//   RESET [n]   energy and charge counters of channel n (or all) to 0, saved -> OK
//   CLR         clear the over-current flags                     -> OK
//   SCAN        which INA228s answer -> SCAN 40 INA228 41 none 44 INA228
//   SAVE        settings and counters to flash now               -> OK
//   SET n v     write holding register n (0-31, same checks as Modbus) -> OK
//   GET n       read holding register n                          -> GET n v
//   M a [b]     Modbus address 1-247 [and baud], saved in flash  -> OK
//   M?          -> M address baud good-frames bad-crc-frames
//   P           ping                                             -> OK
//   V?          firmware version
//   ? or H      this list
// Anything else -> ERR <line>.
//
// ---- RS485 Modbus RTU (default address 1, 19200 8N1) ---------------------
//   discrete inputs 0-23   channel 1-3 status bits (8 per channel)
//   input 0-47             16 per channel: status | V 0.01 V | I mA s32 |
//                          P 0.1 W s32 | energy forward Wh u32 | energy reverse
//                          Wh u32 | charge forward mAh u32 | charge reverse mAh
//                          u32 | shunt 0.01 mV s16 | over-current events
//   input 48               readings completed, all channels (wraps)
//   holding 0-29           10 per channel: shunt A | shunt 0.1 mV | current
//                          cal | current offset 0.1 uV s16 | voltage cal |
//                          voltage for power | over-current 0.1 A | under-
//                          voltage 0.01 V | over-voltage 0.01 V | in use
//   holding 30             averages per reading: 1, 4, 16, 64, 128 ... 1024
//   holding 31             command: 1-3 zero CHn, 10 reset all counters, 11-13
//                          reset CHn counters, 20 clear over-current, 99 defaults
//   holding 100 / 101      Modbus address / baud rate / 100 (saved in flash)
//   input 100-103          firmware version / good frames / bad-CRC frames /
//                          board type (dc3 = MB_BOARD_DC3)
//
// Details that the register map leaves open:
//   - The firmware works from the INA228's shunt and bus voltage registers
//     (its own scaling, calibration and offset), not the chip's CURRENT /
//     POWER / ENERGY registers, so that energy and charge can be counted
//     separately in each direction. Each reading is the average of the
//     conversions since the one before (bus and shunt alternate, 1052 us
//     each), so nothing between readings is missed.
//   - Over-current uses the chip's own limit registers (SOVL / SUVL) on every
//     single conversion, not the average: a peak of about 1 ms is caught. The
//     ALERT line (GP22) makes the firmware look at once.
//   - A channel whose INA228 doesn't answer (or answers with another device
//     ID, or stops converting) reads 0 and is tried again once a second. A
//     chip that lost its settings (power glitch, adapter reseated) is set up
//     again on the next poll.
//   - Counters are saved every hour (if they changed), at once after a reset
//     command, and by SAVE; up to an hour of counting is lost at a power cut.
//
// Pin map (matches the dc3 PCB):
//   RS485  = GP18 TX (transceiver DI), GP17 RX (RO), GP16 DE (DE + RE#)
//   I2C0   = GP20 SDA, GP21 SCL (4k7 pull-ups): INA228 CH1 0x40, CH2 0x41, CH3 0x44
//   ALERT  = GP22, all three INA228s (open drain, 10k pull-up)

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/flash.h"
#include "hardware/i2c.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "modbus_rtu.h"
#include "pico/stdlib.h"

#define FW_VERSION "dc3 1.0"
#define FW_VERSION_REG 0x0100
#define N_CH 3

#define RS485_TX 18
#define RS485_RX 17
#define RS485_DE 16
#define I2C_SDA 20
#define I2C_SCL 21
#define ALERT_PIN 22
#define I2C_BAUD 400000u
#define I2C_TIMEOUT_US 2000u

static const uint8_t INA_ADDR[N_CH] = {0x40, 0x41, 0x44};

// ---- INA228 ------------------------------------------------------------------
#define R_CONFIG 0x00
#define R_ADC_CONFIG 0x01
#define R_SHUNT_CAL 0x02
#define R_VSHUNT 0x04
#define R_VBUS 0x05
#define R_DIAG 0x0B
#define R_SOVL 0x0C
#define R_SUVL 0x0D
#define R_MANUF 0x3E
#define R_DEVICE 0x3F
#define MANUF_TI 0x5449u
#define DEVICE_INA228 0x228u         // DEVICE_ID bits 15-4
#define CONFIG_RST 0x8000u
// ADC_CONFIG: MODE 0xB (continuous shunt and bus), VBUSCT = VSHCT = VTCT = 1052 us
// (code 5), AVG in bits 2-0
#define ADC_CONFIG_BASE 0xBB68u
#define CONV_US 1052u                // one bus or shunt conversion
#define DIAG_ALATCH 0x8000u          // flags (and ALERT) held until DIAG_ALRT is read
#define DIAG_SHNTOL 0x0040u
#define DIAG_SHNTUL 0x0020u
#define DIAG_CNVRF 0x0002u
#define SHUNT_CAL 4096u              // CURRENT_LSB = full scale / 2^19, any shunt (unused here)
#define VSHUNT_LSB_UV 0.3125         // ADCRANGE 0: +/-163.84 mV
#define VBUS_LSB_V 195.3125e-6
#define SOVL_LSB_UV 5.0
#define CLIP_UV 163000.0             // |shunt| beyond this: the reading is clipped

#define POLL_US 10000u               // DIAG_ALRT of each channel every 10 ms
#define ALERT_POLL_US 1000u          // ... every 1 ms while ALERT is low
#define RETRY_US 1000000u            // a channel that isn't answering: try again
#define SAVE_DELAY_US 2000000u       // settings saved 2 s after the last change
#define E_SAVE_US 3600000000ull      // counters saved every hour (if they changed)
#define IDLE_FRACTION 0.002          // forward / reverse: |I| over 0.2 % of the rating

// ---- holding registers -------------------------------------------------------
enum { S_SHUNT_A = 0, S_SHUNT_MV, S_ICAL, S_IOFFSET, S_VCAL, S_VSRC, S_OC, S_UV, S_OV, S_USE, CH_REGS };
#define H_AVG (N_CH * CH_REGS)        // 30
#define H_COMMAND (H_AVG + 1)         // 31
#define N_HOLDING (H_COMMAND + 1)
#define N_SET (H_AVG + 1)             // holding 0-30 are settings
#define CH_INPUTS 16
#define N_INPUT (N_CH * CH_INPUTS + 1)
#define N_DISCRETE (N_CH * 8)

// status bits (input 16n, discrete inputs 8n-8n+7)
#define ST_OK 0x01u
#define ST_OC 0x02u
#define ST_UV 0x04u
#define ST_OV 0x08u
#define ST_FWD 0x10u
#define ST_REV 0x20u
#define ST_OFF 0x40u
#define ST_CLIP 0x80u

typedef struct {
    int32_t def, min, max;
} set_info_t;

static const set_info_t CH_INFO[CH_REGS] = {
    [S_SHUNT_A] = {10, 1, 10000},          // A
    [S_SHUNT_MV] = {500, 10, 1600},        // 0.1 mV: 10 A / 50 mV = the board's 5 mR
    [S_ICAL] = {10000, 5000, 20000},
    [S_IOFFSET] = {0, -32768, 32767},      // 0.1 uV, s16
    [S_VCAL] = {10000, 5000, 20000},
    [S_VSRC] = {0, 0, 3},                  // 0 = own, 1-3 = that channel's voltage
    [S_OC] = {0, 0, 65535},                // 0.1 A, 0 = off
    [S_UV] = {0, 0, 9000},                 // 0.01 V, 0 = off
    [S_OV] = {0, 0, 9000},
    [S_USE] = {1, 0, 1},
};
static const uint16_t AVG_N[8] = {1, 4, 16, 64, 128, 256, 512, 1024};
#define AVG_DEFAULT 64

static bool set_signed(int i) { return i < H_AVG && i % CH_REGS == S_IOFFSET; }

static int avg_code(uint16_t v) {
    for (int k = 0; k < 8; k++)
        if (AVG_N[k] == v) return k;
    return -1;
}

static bool set_ok(int i, uint16_t v) {
    if (i == H_AVG) return avg_code(v) >= 0;
    if (i < 0 || i >= H_AVG) return false;
    const set_info_t *s = &CH_INFO[i % CH_REGS];
    int32_t x = set_signed(i) ? (int32_t)(int16_t)v : (int32_t)v;
    return x >= s->min && x <= s->max;
}

// ---- flash layout: settings sector, then 4 sectors of counter log ------------
#define SET_OFFSET (MB_BOARD_FLASH_TOP - FLASH_SECTOR_SIZE)
#define LOG_SECTORS 4
#define LOG_OFFSET (SET_OFFSET - LOG_SECTORS * FLASH_SECTOR_SIZE)
#define LOG_PER_SECTOR ((int)(FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE))
#define LOG_SLOTS ((int)(LOG_SECTORS * LOG_PER_SECTOR))
#define SET_MAGIC 0x53334344u        // "DC3S"
#define SET_VERSION 1
#define LOG_MAGIC 0x45334344u        // "DC3E"

typedef struct {
    uint32_t magic;
    uint16_t version, count;
    uint16_t reg[N_SET];             // holding 0-30
    uint16_t pad;
    uint32_t crc;
} set_rec_t;

typedef struct {                     // one per 256-byte flash page
    uint32_t magic;
    uint32_t seq;                    // newest = highest
    double c[N_CH][4];               // energy forward, reverse (Wh), charge forward, reverse (Ah)
    uint32_t crc;
} e_rec_t;

// ---- state -------------------------------------------------------------------
typedef struct {
    bool ok;                         // answering and set up
    bool have;                       // a reading since it was set up
    bool cfg_dirty;                  // write ADC_CONFIG and the limits again
    uint64_t last_try_us, last_poll_us, last_result_us;
    uint16_t diag;                   // last DIAG_ALRT
    int32_t vsh_code, vbus_code;     // last raw results (20 bit, signed)
    double vsh_raw_uv;               // before the offset
    double ring[8];                  // last raw shunt results, for zero / calibration
    int ring_n, ring_i;
    double shunt_uv, volts, amps, watts;   // 0 while not answering
    bool oc, oc_prev, uv, ov;
    uint16_t oc_events;
    double c[4];                     // energy forward, reverse (Wh), charge forward, reverse (Ah)
} ch_t;

static ch_t ch[N_CH];
static uint16_t set[N_SET];
static uint16_t readings;
static bool set_dirty;
static uint64_t set_changed_us;
static bool e_dirty, e_save_req;
static uint64_t e_next_save_us;
static uint32_t log_seq;
static int log_next;

static uint64_t now_us(void) { return time_us_64(); }

static long round_l(double x) {
    if (x > 2e9) return 2000000000L;
    if (x < -2e9) return -2000000000L;
    return (long)(x < 0 ? x - 0.5 : x + 0.5);
}

static uint32_t crc32(const void *data, size_t n) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static uint16_t cset(int k, int r) { return set[k * CH_REGS + r]; }
static bool in_use(int k) { return cset(k, S_USE) != 0; }
static double shunt_ohm(int k) { return cset(k, S_SHUNT_MV) * 1e-4 / cset(k, S_SHUNT_A); }
static double offset_uv(int k) { return (int16_t)cset(k, S_IOFFSET) / 10.0; }
static double ical(int k) { return cset(k, S_ICAL) / 10000.0; }
static uint64_t reading_us(void) { return (uint64_t)set[H_AVG] * 2u * CONV_US; }
static uint64_t stale_us(void) { return 3u * reading_us() + 500000u; }

// ---- I2C ---------------------------------------------------------------------------
static bool ina_read(int k, uint8_t reg, uint8_t *d, size_t n) {
    if (i2c_write_timeout_us(i2c0, INA_ADDR[k], &reg, 1, true, I2C_TIMEOUT_US) != 1) return false;
    return i2c_read_timeout_us(i2c0, INA_ADDR[k], d, n, false, I2C_TIMEOUT_US) == (int)n;
}

static bool ina_read16(int k, uint8_t reg, uint16_t *v) {
    uint8_t b[2];
    if (!ina_read(k, reg, b, 2)) return false;
    *v = (uint16_t)(b[0] << 8 | b[1]);
    return true;
}

static bool ina_read20(int k, uint8_t reg, int32_t *v) {   // 24-bit register, value in bits 23-4
    uint8_t b[3];
    if (!ina_read(k, reg, b, 3)) return false;
    int32_t x = (int32_t)(((uint32_t)b[0] << 16 | (uint32_t)b[1] << 8 | b[2]) >> 4);
    if (x & 0x80000) x -= 0x100000;
    *v = x;
    return true;
}

static bool ina_write(int k, uint8_t reg, uint16_t v) {
    uint8_t b[3] = {reg, (uint8_t)(v >> 8), (uint8_t)v};
    return i2c_write_timeout_us(i2c0, INA_ADDR[k], b, 3, false, I2C_TIMEOUT_US) == 3;
}

// What answers at the channel's address: 1 INA228, 0 nothing, -1 something else.
static int ina_identify(int k, uint16_t *manuf, uint16_t *dev) {
    *manuf = *dev = 0;
    if (!ina_read16(k, R_MANUF, manuf)) return 0;
    if (!ina_read16(k, R_DEVICE, dev)) return 0;
    return *manuf == MANUF_TI && (*dev >> 4) == DEVICE_INA228 ? 1 : -1;
}

// ---- measurements --------------------------------------------------------------------
static double src_volts(int k) {
    int s = cset(k, S_VSRC);
    return ch[s == 0 ? k : s - 1].volts;
}

static void recalc(void) {
    for (int k = 0; k < N_CH; k++) {
        ch_t *c = &ch[k];
        if (!c->ok || !c->have) {
            c->shunt_uv = c->volts = c->amps = 0;
        } else {
            c->shunt_uv = c->vsh_raw_uv - offset_uv(k);
            c->amps = c->shunt_uv * 1e-6 / shunt_ohm(k) * ical(k);
            c->volts = c->vbus_code * VBUS_LSB_V * cset(k, S_VCAL) / 10000.0;
        }
    }
    for (int k = 0; k < N_CH; k++) ch[k].watts = src_volts(k) * ch[k].amps;
}

static void volt_alarms(int k) {
    ch_t *c = &ch[k];
    double cv = c->volts * 100.0;    // 0.01 V
    int uv = cset(k, S_UV), ov = cset(k, S_OV);
    if (!c->ok || !c->have || !uv) c->uv = false;
    else if (cv < uv) c->uv = true;
    else if (cv >= uv + 20) c->uv = false;   // 0.2 V hysteresis
    if (!c->ok || !c->have || !ov) c->ov = false;
    else if (cv > ov) c->ov = true;
    else if (cv <= ov - 20) c->ov = false;
}

static uint16_t status(int k) {
    const ch_t *c = &ch[k];
    if (!in_use(k)) return ST_OFF;
    double idle = IDLE_FRACTION * cset(k, S_SHUNT_A);
    uint16_t s = 0;
    if (c->ok) s |= ST_OK;
    if (c->oc) s |= ST_OC;
    if (c->uv) s |= ST_UV;
    if (c->ov) s |= ST_OV;
    if (c->amps > idle) s |= ST_FWD;
    if (c->amps < -idle) s |= ST_REV;
    if (c->ok && c->have && fabs(c->vsh_raw_uv) >= CLIP_UV) s |= ST_CLIP;
    return s;
}

static void ch_fail(int k, uint64_t now) {
    ch_t *c = &ch[k];
    c->ok = c->have = false;
    c->ring_n = 0;
    c->last_try_us = now;
    recalc();
    volt_alarms(k);
}

// ADC_CONFIG and the over-current limits, from the settings
static bool ina_update(int k) {
    int16_t ovl = 0x7FFF, uvl = (int16_t)0x8000;
    unsigned lim = cset(k, S_OC);
    if (lim) {
        double uv = lim * 0.1 / ical(k) * shunt_ohm(k) * 1e6;   // shunt voltage at the limit
        long hi = round_l((offset_uv(k) + uv) / SOVL_LSB_UV);
        long lo = round_l((offset_uv(k) - uv) / SOVL_LSB_UV);
        ovl = (int16_t)(hi > 32767 ? 32767 : hi);
        uvl = (int16_t)(lo < -32768 ? -32768 : lo);
    }
    ch[k].cfg_dirty = false;
    return ina_write(k, R_ADC_CONFIG, (uint16_t)(ADC_CONFIG_BASE | avg_code(set[H_AVG]))) &&
           ina_write(k, R_SOVL, (uint16_t)ovl) && ina_write(k, R_SUVL, (uint16_t)uvl);
}

static bool ina_setup(int k, uint64_t now) {
    ch_t *c = &ch[k];
    uint16_t m, d, back;
    c->last_try_us = now;
    bool ok = ina_identify(k, &m, &d) == 1 &&
              ina_write(k, R_CONFIG, CONFIG_RST) &&       // all registers to defaults
              ina_write(k, R_CONFIG, 0) &&                // ADCRANGE 0: +/-163.84 mV
              ina_write(k, R_SHUNT_CAL, SHUNT_CAL) &&
              ina_write(k, R_DIAG, DIAG_ALATCH) &&
              ina_update(k) &&
              ina_read16(k, R_ADC_CONFIG, &back) &&
              back == (uint16_t)(ADC_CONFIG_BASE | avg_code(set[H_AVG]));
    if (!ok) {
        ch_fail(k, now);
        return false;
    }
    c->ok = true;
    c->have = false;
    c->ring_n = c->ring_i = 0;
    c->oc_prev = false;
    c->last_result_us = c->last_poll_us = now;
    recalc();
    return true;
}

static void ch_result(int k, uint64_t now) {
    ch_t *c = &ch[k];
    double dt = (double)(now - c->last_result_us) * 1e-6;
    bool count = c->have && now - c->last_result_us <= stale_us();
    c->have = true;
    c->last_result_us = now;
    c->vsh_raw_uv = c->vsh_code * VSHUNT_LSB_UV;
    c->ring[c->ring_i] = c->vsh_raw_uv;
    c->ring_i = (c->ring_i + 1) % 8;
    if (c->ring_n < 8) c->ring_n++;
    readings++;
    recalc();
    volt_alarms(k);
    if (count) {
        double wh = c->watts * dt / 3600.0, ah = c->amps * dt / 3600.0;
        if (wh > 0) c->c[0] += wh;
        else c->c[1] -= wh;
        if (ah > 0) c->c[2] += ah;
        else c->c[3] -= ah;
        e_dirty = true;
    }
}

static void ch_task(int k, uint64_t now, bool alert) {
    ch_t *c = &ch[k];
    if (!in_use(k)) {
        if (c->ok || c->have) ch_fail(k, now);
        c->uv = c->ov = false;
        return;
    }
    if (!c->ok) {
        if (now - c->last_try_us >= RETRY_US) ina_setup(k, now);
        return;
    }
    if (c->cfg_dirty && !ina_update(k)) {
        ch_fail(k, now);
        return;
    }
    if (now - c->last_poll_us < (alert ? ALERT_POLL_US : POLL_US)) return;
    c->last_poll_us = now;
    uint16_t d;
    if (!ina_read16(k, R_DIAG, &d)) {
        ch_fail(k, now);
        return;
    }
    c->diag = d;
    if (!(d & DIAG_ALATCH)) {            // the chip was reset: set it up again
        ina_setup(k, now);
        return;
    }
    bool oc = (d & (DIAG_SHNTOL | DIAG_SHNTUL)) && cset(k, S_OC);
    if (oc && !c->oc_prev) c->oc_events++;
    if (oc) c->oc = true;
    c->oc_prev = oc;
    if (d & DIAG_CNVRF) {
        if (!ina_read20(k, R_VSHUNT, &c->vsh_code) || !ina_read20(k, R_VBUS, &c->vbus_code)) {
            ch_fail(k, now);
            return;
        }
        ch_result(k, now);
    } else if (now - c->last_result_us > stale_us()) {
        ch_fail(k, now);                 // answers, but no new readings
    }
}

// ---- flash: settings ---------------------------------------------------------------
static void flash_write_page(uint32_t offset, const void *data, size_t n, bool erase_sector) {
    static uint8_t page[FLASH_PAGE_SIZE];    // must be in RAM, not flash
    memset(page, 0xFF, sizeof page);
    memcpy(page, data, n);
    watchdog_update();
    uint32_t irq = save_and_disable_interrupts();   // nothing may run from flash now
    if (erase_sector) flash_range_erase(offset - offset % FLASH_SECTOR_SIZE, FLASH_SECTOR_SIZE);
    flash_range_program(offset, page, FLASH_PAGE_SIZE);
    restore_interrupts(irq);
    watchdog_update();
}

static void load_defaults(void) {
    for (int i = 0; i < H_AVG; i++) set[i] = (uint16_t)CH_INFO[i % CH_REGS].def;
    set[H_AVG] = AVG_DEFAULT;
}

static void load_settings(void) {
    set_rec_t r;
    memcpy(&r, (const void *)(XIP_BASE + SET_OFFSET), sizeof r);
    load_defaults();
    if (r.magic != SET_MAGIC || r.version != SET_VERSION || r.count != N_SET ||
        r.crc != crc32(&r, offsetof(set_rec_t, crc)))
        return;
    for (int i = 0; i < N_SET; i++)
        if (!set_ok(i, r.reg[i])) return;
    for (int i = 0; i < N_SET; i++) set[i] = r.reg[i];
}

static void save_settings(void) {
    set_rec_t r;
    memset(&r, 0, sizeof r);
    r.magic = SET_MAGIC;
    r.version = SET_VERSION;
    r.count = N_SET;
    for (int i = 0; i < N_SET; i++) r.reg[i] = set[i];
    r.crc = crc32(&r, offsetof(set_rec_t, crc));
    set_dirty = false;
    if (memcmp((const void *)(XIP_BASE + SET_OFFSET), &r, sizeof r) == 0) return;   // spare the flash
    flash_write_page(SET_OFFSET, &r, sizeof r, true);
}

static void settings_changed(void) {
    set_dirty = true;
    set_changed_us = now_us();
    for (int k = 0; k < N_CH; k++) ch[k].cfg_dirty = true;
    recalc();
    for (int k = 0; k < N_CH; k++) volt_alarms(k);
}

static void set_change(int i, uint16_t v) {
    set[i] = v;
    settings_changed();
}

// ---- flash: counter log (append-only over LOG_SECTORS sectors) ------------------------
static const uint8_t *log_page(int slot) {
    return (const uint8_t *)(XIP_BASE + LOG_OFFSET + (uint32_t)slot * FLASH_PAGE_SIZE);
}

static bool log_read(int slot, e_rec_t *r) {
    memcpy(r, log_page(slot), sizeof *r);
    if (r->magic != LOG_MAGIC || r->crc != crc32(r, offsetof(e_rec_t, crc))) return false;
    for (int k = 0; k < N_CH; k++)
        for (int j = 0; j < 4; j++)
            if (!(r->c[k][j] >= 0 && r->c[k][j] < 1e12)) return false;   // also NaN
    return true;
}

static bool page_blank(int slot) {
    const uint8_t *p = log_page(slot);
    for (unsigned i = 0; i < FLASH_PAGE_SIZE; i++)
        if (p[i] != 0xFF) return false;
    return true;
}

static void counters_load(void) {
    int best = -1;
    e_rec_t r, b;
    memset(&b, 0, sizeof b);
    for (int i = 0; i < LOG_SLOTS; i++)
        if (log_read(i, &r) && (best < 0 || (int32_t)(r.seq - b.seq) > 0)) {
            best = i;
            b = r;
        }
    for (int k = 0; k < N_CH; k++)
        for (int j = 0; j < 4; j++) ch[k].c[j] = best < 0 ? 0 : b.c[k][j];
    log_seq = best < 0 ? 0 : b.seq;
    log_next = best < 0 ? 0 : (best + 1) % LOG_SLOTS;
}

static void counters_save(void) {
    e_rec_t r;
    memset(&r, 0, sizeof r);
    r.magic = LOG_MAGIC;
    r.seq = log_seq + 1;
    for (int k = 0; k < N_CH; k++)
        for (int j = 0; j < 4; j++) r.c[k][j] = ch[k].c[j];
    r.crc = crc32(&r, offsetof(e_rec_t, crc));
    e_dirty = false;
    for (int tries = 0; tries < LOG_SLOTS; tries++) {
        int s = log_next;
        log_next = (s + 1) % LOG_SLOTS;
        bool wrap = s % LOG_PER_SECTOR == 0;     // first page of a sector: erase it now
        if (wrap || page_blank(s)) {
            flash_write_page(LOG_OFFSET + (uint32_t)s * FLASH_PAGE_SIZE, &r, sizeof r, wrap);
            log_seq = r.seq;
            return;
        }
    }
}

// ---- commands (holding 31 and USB) ---------------------------------------------------
static double ring_mean(int k) {
    double m = 0;
    for (int i = 0; i < ch[k].ring_n; i++) m += ch[k].ring[i];
    return m / ch[k].ring_n;
}

static bool zero_current(int k) {
    if (!ch[k].ok || ch[k].ring_n == 0) return false;
    long o = round_l(ring_mean(k) * 10.0);
    if (o < -32768 || o > 32767) return false;
    set_change(k * CH_REGS + S_IOFFSET, (uint16_t)(int16_t)o);
    return true;
}

static bool cal_current(int k, double amps) {
    if (!ch[k].ok || ch[k].ring_n == 0 || fabs(amps) < 0.1) return false;
    double meas = (ring_mean(k) - offset_uv(k)) * 1e-6 / shunt_ohm(k) * ical(k);
    if (fabs(meas) < 0.05 || (meas > 0) != (amps > 0)) return false;
    int i = k * CH_REGS + S_ICAL;
    long c = round_l(set[i] * amps / meas);
    if (!set_ok(i, (uint16_t)(c < 0 || c > 65535 ? 0 : c))) return false;
    set_change(i, (uint16_t)c);
    return true;
}

static bool cal_voltage(int k, double volts) {
    if (!ch[k].ok || !ch[k].have || ch[k].volts < 1.0 || volts < 1.0) return false;
    int i = k * CH_REGS + S_VCAL;
    long c = round_l(set[i] * volts / ch[k].volts);
    if (!set_ok(i, (uint16_t)(c < 0 || c > 65535 ? 0 : c))) return false;
    set_change(i, (uint16_t)c);
    return true;
}

static void reset_counters(int k) {      // k = -1: all
    for (int j = 0; j < N_CH; j++)
        if (k < 0 || j == k) memset(ch[j].c, 0, sizeof ch[j].c);
    e_save_req = true;
}

static void clear_oc(void) {
    for (int k = 0; k < N_CH; k++) ch[k].oc = false;
}

static bool command(uint16_t v) {
    if (v == 0) return true;
    if (v >= 1 && v <= 3) return zero_current(v - 1);
    if (v == 10) { reset_counters(-1); return true; }
    if (v >= 11 && v <= 13) { reset_counters(v - 11); return true; }
    if (v == 20) { clear_oc(); return true; }
    if (v == 99) {
        load_defaults();
        settings_changed();
        return true;
    }
    return false;
}

// ---- Modbus data model (see modbus_rtu.h) ----------------------------------------
uint16_t mb_count(uint8_t table) {
    switch (table) {
    case MB_COILS: return 0;
    case MB_DISCRETE: return N_DISCRETE;
    case MB_HOLDING: return N_HOLDING;
    default: return N_INPUT;                 // MB_INPUT
    }
}

bool mb_get_bit(uint8_t table, uint16_t a) {
    (void)table;                             // MB_DISCRETE (there are no coils)
    return (status(a / 8) >> (a % 8)) & 1u;
}

void mb_set_coil(uint16_t a, bool on) { (void)a; (void)on; }

static uint32_t s32(double x) {
    long v = round_l(x);
    return (uint32_t)(int32_t)v;
}

static uint32_t u32(double x) {
    return x <= 0 ? 0 : x >= 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)x;
}

static uint16_t clamp_u16(double x) {
    long v = round_l(x);
    return (uint16_t)(v < 0 ? 0 : v > 65535 ? 65535 : v);
}

static int16_t clamp_s16(double x) {
    long v = round_l(x);
    return (int16_t)(v < -32767 ? -32767 : v > 32767 ? 32767 : v);
}

static uint16_t input_reg(uint16_t a) {
    if (a >= N_CH * CH_INPUTS) return readings;
    const ch_t *c = &ch[a / CH_INPUTS];
    int k = a / CH_INPUTS;
    uint32_t v;
    switch (a % CH_INPUTS) {
    case 0: return status(k);
    case 1: return clamp_u16(c->volts * 100.0);
    case 2: case 3: v = s32(c->amps * 1000.0); break;
    case 4: case 5: v = s32(c->watts * 10.0); break;
    case 6: case 7: v = u32(c->c[0]); break;
    case 8: case 9: v = u32(c->c[1]); break;
    case 10: case 11: v = u32(c->c[2] * 1000.0); break;
    case 12: case 13: v = u32(c->c[3] * 1000.0); break;
    case 14: return (uint16_t)clamp_s16(c->shunt_uv / 10.0);
    default: return c->oc_events;
    }
    return (a % 2) == 0 ? (uint16_t)(v >> 16) : (uint16_t)v;   // high word first
}

uint16_t mb_get_reg(uint8_t table, uint16_t a) {
    if (table == MB_INPUT) return input_reg(a);
    return a < N_SET ? set[a] : 0;           // H_COMMAND reads 0
}

uint8_t mb_set_reg(uint16_t a, uint16_t v) {
    if (a < N_SET) {
        if (!set_ok(a, v)) return MB_EX_VALUE;
        set_change(a, v);
        return 0;
    }
    return command(v) ? 0 : MB_EX_VALUE;     // H_COMMAND
}

void mb_on_request(void) {}

// ---- init and the measurement loop --------------------------------------------------
static void dc_init(void) {
    uint64_t now = now_us();
    memset(ch, 0, sizeof ch);
    readings = 0;
    load_settings();
    set_dirty = false;
    counters_load();
    e_dirty = e_save_req = false;
    e_next_save_us = now + E_SAVE_US;

    i2c_init(i2c0, I2C_BAUD);
    gpio_set_function(I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_SDA);                   // the board has 4k7 as well
    gpio_pull_up(I2C_SCL);
    gpio_init(ALERT_PIN);
    gpio_set_dir(ALERT_PIN, GPIO_IN);
    gpio_pull_up(ALERT_PIN);
    for (int k = 0; k < N_CH; k++)
        if (in_use(k)) ina_setup(k, now);
        else ch[k].last_try_us = now;
#ifdef PICO_DEFAULT_LED_PIN
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
#endif
}

static bool any_fault(void) {
    for (int k = 0; k < N_CH; k++)
        if (in_use(k) && (!ch[k].ok || ch[k].oc)) return true;
    return false;
}

static void dc_poll(void) {
    uint64_t now = now_us();
    bool alert = !gpio_get(ALERT_PIN);
    for (int k = 0; k < N_CH; k++) ch_task(k, now, alert);

    // flash: at most one sector operation per pass
    if (set_dirty && now - set_changed_us >= SAVE_DELAY_US) {
        save_settings();
    } else if (e_save_req || (e_dirty && now >= e_next_save_us)) {
        counters_save();
        e_save_req = false;
        e_next_save_us = now + E_SAVE_US;
    }

#ifdef PICO_DEFAULT_LED_PIN
    // onboard LED: slow blink (1 Hz) = running, fast (5 Hz) = a channel in use
    // isn't answering or saw an over-current
    uint32_t ms = (uint32_t)(now / 1000u);
    gpio_put(PICO_DEFAULT_LED_PIN, any_fault() ? (ms / 100u) & 1u : (ms / 500u) & 1u);
#endif
}

// ---- USB serial commands -----------------------------------------------------------
static bool parse_num(const char *s, int base, unsigned long max, unsigned long *out) {
    while (*s == ' ') s++;
    if (!*s) return false;
    char *end;
    unsigned long v = strtoul(s, &end, base);
    while (*end == ' ') end++;
    if (*end || end == s || v > max) return false;
    *out = v;
    return true;
}

static bool parse_float(const char *s, double *out) {
    while (*s == ' ') s++;
    if (!*s) return false;
    char *end;
    double v = strtod(s, &end);
    while (*end == ' ') end++;
    if (*end || end == s || v != v) return false;
    *out = v;
    return true;
}

// "n rest": a channel 1-3, then the rest of the line
static bool parse_ch(const char *s, int *k, const char **rest) {
    while (*s == ' ') s++;
    if (*s < '1' || *s > '0' + N_CH || (s[1] != ' ' && s[1] != 0)) return false;
    *k = *s - '1';
    *rest = s + 1;
    return true;
}

static void print_readings(void) {
    for (int k = 0; k < N_CH; k++) {
        const ch_t *c = &ch[k];
        if (!in_use(k)) {
            printf("CH%d not in use\n", k + 1);
            continue;
        }
        if (!c->ok) {
            printf("CH%d INA228 at 0x%02X NOT ANSWERING\n", k + 1, INA_ADDR[k]);
        } else {
            printf("CH%d %.3f V, %.4f A, %.2f W, shunt %.4f mV (raw %.4f mV, %ld LSB), bus %ld LSB, STATUS %02X\n",
                   k + 1, c->volts, c->amps, c->watts, c->shunt_uv / 1000.0, c->vsh_raw_uv / 1000.0,
                   (long)c->vsh_code, (long)c->vbus_code, status(k));
        }
        printf("    forward %.3f Wh %.4f Ah, reverse %.3f Wh %.4f Ah, over-current events %u\n",
               c->c[0], c->c[2], c->c[1], c->c[3], c->oc_events);
    }
}

static void handle_line(char *line) {
    for (char *p = line; *p; p++) *p = (char)toupper((unsigned char)*p);
    while (*line == ' ') line++;
    char word[8];
    size_t wn = 0;
    while (isalpha((unsigned char)line[wn])) {
        if (wn >= sizeof word - 1) goto bad;
        word[wn] = line[wn];
        wn++;
    }
    word[wn] = 0;
    char *arg = line + wn;
    while (*arg == ' ') arg++;
    bool query = *arg == '?';
    bool none = *arg == 0;
    unsigned long n;
    double f;
    int k;
    const char *rest;

    if (!strcmp(word, "R")) {
        if (!query) goto bad;
        print_readings();
        return;
    }
    if (!strcmp(word, "Z")) {
        if (!parse_ch(arg, &k, &rest) || *rest || !zero_current(k)) goto bad;
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "CAL")) {
        if (query) {
            printf("CAL");
            for (k = 0; k < N_CH; k++)
                printf(" %d I %u V %u OFFSET %d", k + 1, cset(k, S_ICAL), cset(k, S_VCAL), (int16_t)cset(k, S_IOFFSET));
            printf("\n");
            return;
        }
        char which = *arg;
        if ((which != 'I' && which != 'V') || arg[1] != ' ' || !parse_ch(arg + 1, &k, &rest) ||
            !parse_float(rest, &f))
            goto bad;
        if (which == 'I' ? !cal_current(k, f) : !cal_voltage(k, f)) goto bad;
        printf("CAL %c %d %u\n", which, k + 1, cset(k, which == 'I' ? S_ICAL : S_VCAL));
        return;
    }
    if (!strcmp(word, "RESET")) {
        if (none) reset_counters(-1);
        else if (parse_ch(arg, &k, &rest) && !*rest) reset_counters(k);
        else goto bad;
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "CLR")) {
        if (!none) goto bad;
        clear_oc();
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "SCAN")) {
        if (!none) goto bad;
        printf("SCAN");
        for (k = 0; k < N_CH; k++) {
            uint16_t m, d;
            int id = ina_identify(k, &m, &d);
            if (id == 1) printf(" %02X INA228", INA_ADDR[k]);
            else if (id == 0) printf(" %02X none", INA_ADDR[k]);
            else printf(" %02X other(%04X,%04X)", INA_ADDR[k], m, d);
        }
        printf("\n");
        return;
    }
    if (!strcmp(word, "SAVE")) {
        if (!none) goto bad;
        save_settings();
        counters_save();
        e_next_save_us = now_us() + E_SAVE_US;
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "SET")) {
        char *sp;
        n = strtoul(arg, &sp, 10);
        if (sp == arg || n >= N_HOLDING) goto bad;
        while (*sp == ' ') sp++;
        char *end;
        long x = strtol(sp, &end, 10);
        while (*end == ' ') end++;
        if (end == sp || *end || x < -32768 || x > 65535) goto bad;
        if (mb_set_reg((uint16_t)n, (uint16_t)x)) goto bad;
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "GET")) {
        if (!parse_num(arg, 10, N_HOLDING - 1, &n)) goto bad;
        uint16_t r = mb_get_reg(MB_HOLDING, (uint16_t)n);
        if (set_signed((int)n)) printf("GET %lu %d\n", n, (int16_t)r);
        else printf("GET %lu %u\n", n, r);
        return;
    }
    if (!strcmp(word, "M")) {
        if (query) {
            printf("M %u %lu %lu %lu\n", mb_address(), (unsigned long)mb_baud(),
                   (unsigned long)mb_frames_ok(), (unsigned long)mb_frames_bad_crc());
            return;
        }
        char *sp;
        n = strtoul(arg, &sp, 10);
        unsigned long b = mb_baud();
        while (*sp == ' ') sp++;
        if (*sp && !parse_num(sp, 10, 115200, &b)) goto bad;
        if (sp == arg || !mb_configure((uint8_t)(n > 255 ? 0 : n), (uint32_t)b)) goto bad;
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "P") && none) {
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "V") && (query || none)) {
        printf("%s\n", FW_VERSION);
        return;
    }
    if ((!wn && query) || !strcmp(word, "H") || !strcmp(word, "HELP")) {
        printf("R? | Z n | CAL I n amps | CAL V n volts | CAL? | RESET [n] | CLR | SCAN | SAVE |"
               " SET n v | GET n | M a [baud] | M? | P | V?\n");
        return;
    }
bad:
    printf("ERR %s\n", line);
}

int main(void) {
    stdio_init_all();          // USB CDC serial
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_DC3);
    dc_init();                 // settings + counters from flash, I2C, INA228s
    watchdog_enable(500, true);  // hardware watchdog: a firmware hang resets the Pico

    char buf[64];
    size_t len = 0;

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

        // --- INA228 readings, counters, flash, LED --------------------------
        dc_poll();
    }
}
