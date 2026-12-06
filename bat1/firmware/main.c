// BAT1 firmware for the Raspberry Pi Pico (RP2040), Pico SDK, C.
// One-shunt battery monitor for a 12 V LiFePO4 battery: MCP3421 on the shunt,
// battery voltage and two NTCs on the Pico's ADC, 8 sinking alarm outputs,
// RS485 Modbus RTU and a USB serial port. How it measures and counts:
// ../DESIGN.md. Register map: ../../lib/firmware/REGISTERS.md (bat1).
//
// ---- USB serial (CDC) ------------------------------------------------------
// Commands are text lines, ending in CR and/or LF, case-insensitive.
//
//   R?          all readings, incl. raw shunt mV, ADC counts, alarms, status
//   Z           zero the current (no current flowing!), saved   -> OK
//   F           set the state of charge to 100 % (a full sync)  -> OK
//   SOC p       set the state of charge to p % (0-100)          -> OK
//   SOC?        -> SOC p
//   CAL I a     a known current of a amps is flowing now: set the current
//               calibration so the reading matches (|a| >= 0.5) -> CAL I factor
//   CAL V v     the battery voltage is v volts (multimeter): set the voltage
//               calibration                                     -> CAL V factor
//   CAL?        -> CAL I factor V factor OFFSET uV  (factor x 1/10000)
//   SAVE        write the settings and the state of charge to flash now -> OK
//   SET n v     write holding register n (0-27, same checks as Modbus) -> OK
//   GET n       read holding register n                         -> GET n v
//   O hh        manual outputs (hex, bit 0 = OUT1) = holding 0   -> OK
//   O?          -> O hh (outputs as driven)
//   ALARM n v   force alarm n (0-5) on (v = 1) or back to normal (v = 0),
//               to check what an output does; not saved          -> OK
//   ALARM?      -> ALARM hh (alarm bits, as discrete inputs 0-6)
//   M a [b]     Modbus address 1-247 [and baud], saved in flash -> OK
//   M?          -> M address baud good-frames bad-crc-frames
//   P           ping                                            -> OK
//   V?          firmware version
//   ? or H      this list
// Anything else -> ERR <line>.
//
// ---- RS485 Modbus RTU (default address 1, 19200 8N1) ---------------------
//   coils 0-7              OUT1-8 manual state (only outputs in mode 0 follow)
//   discrete inputs 0-6    alarms: low SoC, low V, high V, too cold to charge,
//                          high temperature, sensor fault, any alarm
//   input 0-13             V mV | I 0.01 A s16 | P W s16 | SoC 0.1 % |
//                          remaining 0.01 Ah | time to empty min | time to full
//                          min | NTC1, NTC2 0.1 C s16 | alarm bits | output bits |
//                          status | shunt 0.01 mV s16 | hours since full sync
//   holding 0              OUT1-8 manual bits
//   holding 1-25           settings (saved in flash 2 s after the last change)
//   holding 26             command: 1 zero current, 2 set full, 3 save SoC,
//                          4 load defaults (exception 03 if it can't be done)
//   holding 27             state of charge, 0.1 % (write to set it)
//   holding 100 / 101      Modbus address / baud rate / 100 (saved in flash)
//   input 100-103          firmware version / good frames / bad-CRC frames /
//                          board type (bat1 = MB_BOARD_BAT1)
//
// Details that the register map leaves open:
//   - Every output stays off for the first 1.5 s after power-up, until the
//     first readings are in; alarms are evaluated from then on.
//   - Full sync: voltage >= full-sync voltage and the current is below the
//     tail current but not discharging (above -0.1 A, so the board's own
//     10 mA or noise around 0 A don't stop it), for the hold time.
//   - Empty backstop: voltage < backstop voltage while the current is above
//     -0.1 C (less than 0.1 C of discharge, or charging), for 10 s.
//   - Charging / discharging: current above +0.1 A / below -0.1 A.
//   - Time to empty / full uses a 3-minute average of the current, restarted
//     when the direction changes; 65535 unless charging (or discharging) now.
//   - Alarm 3 (too cold to charge) comes on while charging below the
//     no-charge temperature and stays on until NTC1 is 2 C warmer, even if the
//     charging stops (else an output that cuts the charger would oscillate).
//     Alarms 3 and 4 are off while NTC1 is faulty (alarm 5 is on instead).
//   - A gap of over 1 s between MCP3421 results (chip silent) isn't counted.
//   - With no saved state of charge (a new board), it starts at 100 %.
//   - Hours since full sync survive a reboot (time switched off isn't counted).
//
// Pin map (matches the bat1 PCB):
//   OUT1-8 = GP15 down to GP8 -> ULN2803A
//   RS485  = GP18 TX (transceiver DI), GP17 RX (RO), GP16 DE (DE + RE#)
//   I2C0   = GP20 SDA, GP21 SCL -> MCP3421 (0x68), Vin+ = shunt battery side
//   ADC0   = GP26 battery voltage (47k / 10k, x 5.7)
//   ADC1/2 = GP27 / GP28 NTC1 / NTC2 (10k pull-up to 3V3, 10k B3950 to GND)

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/adc.h"
#include "hardware/flash.h"
#include "hardware/i2c.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "modbus_rtu.h"
#include "pico/stdlib.h"

// Versions (input 100 / V?):
//   1.0  first version
//   1.1  shunt input series resistors R11 / R12 are 10k (protection): the
//        MCP3421 sees 6.6 % less than the shunt, corrected by MCP_FRONT_GAIN.
//        Register map unchanged; a calibration made with 1.0 is off by 7 %.
#define FW_VERSION "bat1 1.1"
#define FW_VERSION_REG 0x0101
#define N_OUT 8

static const uint OUT_PINS[N_OUT] = {15, 14, 13, 12, 11, 10, 9, 8};   // OUT1-8
#define RS485_TX 18
#define RS485_RX 17
#define RS485_DE 16
#define I2C_SDA 20
#define I2C_SCL 21
#define I2C_BAUD 100000u
#define I2C_TIMEOUT_US 2000u

// MCP3421: continuous (bit 4), 18 bit / 3.75 SPS (bits 3-2 = 11), PGA x8 (bits 1-0 = 11)
#define MCP_ADDR 0x68
#define MCP_CONFIG 0x1F
#define MCP_LSB_UV 1.953125          // 2 x 2.048 V / 2^18 / 8
#define MCP_FRONT_GAIN 0.9336       // R11 + R12 (20k) against the MCP3421's 281k differential
                                     // input (2.25M / PGA 8): the chip sees 6.6 % less than the shunt
#define MCP_POLL_US 20000u           // look for a new result every 20 ms
#define MCP_SILENT_US 1000000u       // no result for this long = not answering

// ADC: 3.3 V reference, 12 bit
#define ADC_VBAT 0                   // GP26
#define ADC_NTC1 1                   // GP27
#define ADC_NTC2 2                   // GP28
#define ADC_PERIOD_US 10000u         // 8 samples of each input every 10 ms
#define ADC_BURST 8
#define ADC_BLOCK_US 250000u         // averaged over 250 ms (about 200 samples)
#define ADC_FULL 4095.0
#define ADC_VREF 3.3
#define VBAT_DIVIDER 5.7             // (47k + 10k) / 10k
#define NTC_R25 10000.0
#define NTC_PULLUP 10000.0
#define NTC_BETA 3950.0
#define NTC_SHORT_COUNTS 40.0        // below this: shorted (over about 180 C)
#define NTC_OPEN_COUNTS 4060.0       // above this: open (below about -55 C)
#define TEMP_FAULT (-32768)

#define IDLE_A 0.1                   // |current| below this: neither charging nor discharging
#define AVG_TAU_S 180.0              // time-to-go averaging
#define EMPTY_HOLD_S 10.0
#define ARM_US 1500000u              // alarms (and outputs) start after this
#define SAVE_DELAY_US 2000000u       // settings saved 2 s after the last change
#define SOC_SAVE_US 600000000ull     // state of charge saved every 10 minutes
#define DEFAULT_SOC 1.0

// ---- holding registers -------------------------------------------------------
enum {
    H_OUTPUTS = 0, H_CAPACITY, H_FULL_MV, H_TAIL, H_HOLD_S, H_EMPTY_MV, H_EMPTY_SOC, H_EFF,
    H_SHUNT_A, H_SHUNT_MV, H_ICAL, H_IOFFSET, H_VCAL, H_LOW_SOC, H_LOW_MV, H_HIGH_MV,
    H_COLD_T, H_HOT_T, H_MODE1, H_MODE8 = H_MODE1 + 7, H_COMMAND, H_SOC, N_HOLDING
};
#define N_SET H_MODE8                // holding 1-25 are settings
#define N_INPUT 14
#define N_ALARM 7

typedef struct {
    int32_t def, min, max;
} set_info_t;

static const set_info_t SET_INFO[N_SET + 1] = {
    [H_CAPACITY] = {1000, 1, 65535},       // 0.1 Ah
    [H_FULL_MV] = {14200, 0, 20000},
    [H_TAIL] = {20, 1, 10000},             // 0.1 A
    [H_HOLD_S] = {180, 0, 3600},
    [H_EMPTY_MV] = {12000, 0, 20000},
    [H_EMPTY_SOC] = {50, 0, 1000},         // 0.1 %
    [H_EFF] = {990, 500, 1000},            // 0.1 %
    [H_SHUNT_A] = {200, 1, 10000},
    [H_SHUNT_MV] = {750, 10, 10000},       // 0.1 mV
    [H_ICAL] = {10000, 5000, 20000},
    [H_IOFFSET] = {0, -32768, 32767},      // uV, s16
    [H_VCAL] = {10000, 5000, 20000},
    [H_LOW_SOC] = {200, 0, 1000},
    [H_LOW_MV] = {12200, 0, 20000},
    [H_HIGH_MV] = {14600, 0, 20000},
    [H_COLD_T] = {0, -400, 1000},          // 0.1 C, s16
    [H_HOT_T] = {550, -400, 1250},
    [H_MODE1] = {0, 0, 15},
    [H_MODE1 + 1] = {0, 0, 15},
    [H_MODE1 + 2] = {0, 0, 15},
    [H_MODE1 + 3] = {0, 0, 15},
    [H_MODE1 + 4] = {0, 0, 15},
    [H_MODE1 + 5] = {0, 0, 15},
    [H_MODE1 + 6] = {0, 0, 15},
    [H_MODE1 + 7] = {0, 0, 15},
};

static bool set_signed(int i) { return i == H_IOFFSET || i == H_COLD_T || i == H_HOT_T; }

static bool set_ok(int i, uint16_t v) {
    int32_t x = set_signed(i) ? (int32_t)(int16_t)v : (int32_t)v;
    return i >= 1 && i <= N_SET && x >= SET_INFO[i].min && x <= SET_INFO[i].max;
}

// ---- flash layout: settings sector, then 4 sectors of state-of-charge log ---
#define SET_OFFSET (MB_BOARD_FLASH_TOP - FLASH_SECTOR_SIZE)
#define LOG_SECTORS 4
#define LOG_OFFSET (SET_OFFSET - LOG_SECTORS * FLASH_SECTOR_SIZE)
#define LOG_PER_SECTOR ((int)(FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE))
#define LOG_SLOTS ((int)(LOG_SECTORS * LOG_PER_SECTOR))
#define SET_MAGIC 0x53544142u        // "BATS"
#define SET_VERSION 1
#define LOG_MAGIC 0x4C544142u        // "BATL"
#define LOG_NEVER 0xFFFFFFFFu

typedef struct {
    uint32_t magic;
    uint16_t version, count;
    uint16_t reg[N_SET];             // holding 1-25
    uint16_t pad;
    uint32_t crc;
} set_rec_t;

typedef struct {                     // one per 256-byte flash page
    uint32_t magic;
    uint32_t seq;                    // newest = highest
    uint32_t soc_e8;                 // state of charge x 1e8
    uint32_t full_s;                 // seconds since the last full sync, LOG_NEVER = never
    uint32_t crc;
} soc_rec_t;

// ---- state -------------------------------------------------------------------
static uint16_t set[N_SET + 1];      // holding 1-25 (index 0 unused)
static uint8_t manual;               // holding 0 / coils
static uint8_t out_driven;
static uint8_t alarm_state, alarm_force, alarms;
static bool alarms_armed;
static uint64_t boot_us;

static bool mcp_ok;
static uint64_t mcp_last_poll_us, mcp_last_result_us, mcp_last_config_us;
static int32_t mcp_raw;              // last result, LSBs
static double shunt_raw_uv;          // last result, uV before the offset
static double shunt_ring[8];         // last raw results, for zero / calibration
static int ring_n, ring_i;
static double shunt_uv, current_a;   // after offset and calibration (0 while silent)
static bool charging, discharging;

static uint64_t adc_last_us, adc_block_us;
static uint32_t adc_sum[3], adc_n;
static double adc_mean[3];
static bool adc_ready;
static double vbat;
static int16_t temp_x10[2];

static double soc;                   // 0 .. 1
static double i_avg;
static bool synced;
static double full_hold_s, empty_hold_s;
static bool full_known;
static uint64_t full_base_us;
static uint32_t full_base_s;

static bool set_dirty;
static uint64_t set_changed_us;
static bool soc_save_req;
static uint64_t soc_next_save_us;
static uint32_t log_seq;
static int log_next;

static uint64_t now_us(void) { return time_us_64(); }

// Round to nearest (halves away from zero), clamped to +/-2e9. round_l() would
// pull in libm; this keeps to the float routines the SDK provides.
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

// ---- outputs -----------------------------------------------------------------
static void set_outputs(uint8_t v) {
    out_driven = v;
    for (int i = 0; i < N_OUT; i++) gpio_put(OUT_PINS[i], (v >> i) & 1u);
}

static void outputs_init(void) {
    for (int i = 0; i < N_OUT; i++) {
        gpio_init(OUT_PINS[i]);            // input, output latch = 0
        gpio_put(OUT_PINS[i], 0);
        gpio_set_dir(OUT_PINS[i], GPIO_OUT);
    }
    set_outputs(0);
#ifdef PICO_DEFAULT_LED_PIN
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
#endif
}

static uint8_t compute_outputs(void) {
    if (!alarms_armed) return 0;
    uint8_t v = 0;
    for (int i = 0; i < N_OUT; i++) {
        unsigned m = set[H_MODE1 + i];
        bool on = (m & 7u) == 0 ? ((manual >> i) & 1u) : ((alarms >> ((m & 7u) - 1u)) & 1u);
        if (m & 8u) on = !on;
        if (on) v |= (uint8_t)(1u << i);
    }
    return v;
}

// ---- measurements --------------------------------------------------------------
static double capacity_ah(void) { return set[H_CAPACITY] / 10.0; }
static double shunt_ohm(void) { return set[H_SHUNT_MV] * 1e-4 / set[H_SHUNT_A]; }

static void recalc_current(void) {
    if (!mcp_ok) {
        shunt_uv = current_a = 0;
    } else {
        shunt_uv = shunt_raw_uv - (int16_t)set[H_IOFFSET];
        current_a = shunt_uv * 1e-6 / shunt_ohm() * set[H_ICAL] / 10000.0;
    }
    charging = current_a > IDLE_A;
    discharging = current_a < -IDLE_A;
}

static int16_t ntc_x10(double c) {
    if (c < NTC_SHORT_COUNTS || c > NTC_OPEN_COUNTS) return TEMP_FAULT;
    double r = NTC_PULLUP * c / (ADC_FULL - c);
    double t = 1.0 / (1.0 / 298.15 + log(r / NTC_R25) / NTC_BETA) - 273.15;
    return (int16_t)round_l(t * 10.0);
}

static void recalc_adc(void) {
    vbat = adc_mean[ADC_VBAT] / ADC_FULL * ADC_VREF * VBAT_DIVIDER * set[H_VCAL] / 10000.0;
    temp_x10[0] = ntc_x10(adc_mean[ADC_NTC1]);
    temp_x10[1] = ntc_x10(adc_mean[ADC_NTC2]);
}

static void adc_task(uint64_t now) {
    if (now - adc_last_us < ADC_PERIOD_US) return;
    adc_last_us = now;
    for (unsigned ch = 0; ch < 3; ch++) {
        adc_select_input(ch);
        for (int k = 0; k < ADC_BURST; k++) adc_sum[ch] += adc_read() & 0x0FFFu;
    }
    adc_n += ADC_BURST;
    if (now - adc_block_us >= ADC_BLOCK_US) {
        for (int ch = 0; ch < 3; ch++) {
            adc_mean[ch] = (double)adc_sum[ch] / adc_n;
            adc_sum[ch] = 0;
        }
        adc_n = 0;
        adc_block_us = now;
        adc_ready = true;
        recalc_adc();
    }
}

static uint16_t vbat_mv(void) {
    long v = round_l(vbat * 1000.0);
    return (uint16_t)(v < 0 ? 0 : v > 65535 ? 65535 : v);
}

static int16_t clamp_s16(double x) {
    long v = round_l(x);
    return (int16_t)(v < -32767 ? -32767 : v > 32767 ? 32767 : v);
}

// ---- state of charge -------------------------------------------------------------
static uint16_t soc_x10(void) { return (uint16_t)round_l(soc * 1000.0); }

static uint32_t secs_since_full(uint64_t now) {
    if (!full_known) return LOG_NEVER;
    uint64_t s = full_base_s + (now - full_base_us) / 1000000u;
    return s >= LOG_NEVER ? LOG_NEVER - 1 : (uint32_t)s;
}

static void set_full(uint64_t now) {
    soc = 1.0;
    synced = true;
    full_known = true;
    full_base_us = now;
    full_base_s = 0;
}

// One MCP3421 result, dt seconds after the previous one.
static void soc_step(uint64_t now, double dt) {
    double cap = capacity_ah();
    double ah = current_a * dt / 3600.0;
    if (ah > 0) ah *= set[H_EFF] / 1000.0;
    soc += ah / cap;
    if (soc < 0) soc = 0;
    if (soc > 1) soc = 1;

    // average current for time to go; restarted when the direction changes
    if ((charging || discharging) && (fabs(i_avg) < IDLE_A || (i_avg > 0) != (current_a > 0)))
        i_avg = current_a;
    else
        i_avg += (current_a - i_avg) * dt / (AVG_TAU_S + dt);

    // full sync: at the full voltage with the charge current tapered off
    if (adc_ready && vbat * 1000.0 >= set[H_FULL_MV] && current_a > -IDLE_A &&
        current_a < set[H_TAIL] / 10.0) {
        full_hold_s += dt;
        if (full_hold_s >= set[H_HOLD_S]) set_full(now);
    } else {
        full_hold_s = 0;
    }

    // empty backstop: low voltage without a heavy load means nearly empty
    if (adc_ready && vbat * 1000.0 < set[H_EMPTY_MV] && current_a > -0.1 * cap) {
        empty_hold_s += dt;
        double floor_soc = set[H_EMPTY_SOC] / 1000.0;
        if (empty_hold_s >= EMPTY_HOLD_S && soc > floor_soc) soc = floor_soc;
    } else {
        empty_hold_s = 0;
    }
}

static uint16_t time_to_empty(void) {
    if (!discharging || i_avg > -IDLE_A) return 65535;
    double m = soc * capacity_ah() / -i_avg * 60.0;
    return m > 65534.0 ? 65534 : (uint16_t)round_l(m);
}

static uint16_t time_to_full(void) {
    if (!charging || i_avg < IDLE_A) return 65535;
    double m = (1.0 - soc) * capacity_ah() / (i_avg * set[H_EFF] / 1000.0) * 60.0;
    return m > 65534.0 ? 65534 : (uint16_t)round_l(m);
}

// ---- MCP3421 ----------------------------------------------------------------------
static void mcp_configure(uint64_t now) {
    uint8_t c = MCP_CONFIG;
    mcp_last_config_us = now;
    i2c_write_timeout_us(i2c0, MCP_ADDR, &c, 1, false, I2C_TIMEOUT_US);
}

static void mcp_result(uint64_t now, int32_t raw) {
    double dt = (double)(now - mcp_last_result_us) * 1e-6;
    bool count = mcp_ok && now - mcp_last_result_us <= MCP_SILENT_US;
    mcp_last_result_us = now;
    mcp_ok = true;
    mcp_raw = raw;
    shunt_raw_uv = raw * MCP_LSB_UV / MCP_FRONT_GAIN;
    shunt_ring[ring_i] = shunt_raw_uv;
    ring_i = (ring_i + 1) % 8;
    if (ring_n < 8) ring_n++;
    recalc_current();
    if (count) soc_step(now, dt);
}

static void mcp_task(uint64_t now) {
    if (now - mcp_last_poll_us >= MCP_POLL_US) {
        mcp_last_poll_us = now;
        uint8_t b[4];
        if (i2c_read_timeout_us(i2c0, MCP_ADDR, b, 4, false, I2C_TIMEOUT_US) == 4) {
            if ((b[3] & 0x1F) != MCP_CONFIG) {
                mcp_configure(now);          // power-on default (or a glitch): set it up again
            } else if (!(b[3] & 0x80)) {     // RDY = 0: a new result
                int32_t raw = (int32_t)(((uint32_t)b[0] << 16 | (uint32_t)b[1] << 8 | b[2]) & 0x3FFFFu);
                if (raw & 0x20000) raw -= 0x40000;
                mcp_result(now, raw);
            }
        }
    }
    if (mcp_ok && now - mcp_last_result_us > MCP_SILENT_US) {
        mcp_ok = false;
        ring_n = 0;
        i_avg = 0;
        full_hold_s = empty_hold_s = 0;
        recalc_current();
    }
    if (!mcp_ok && now - mcp_last_config_us >= MCP_SILENT_US) mcp_configure(now);
}

// ---- alarms --------------------------------------------------------------------------
static void hyst(uint8_t *a, int bit, bool on, bool off) {
    if (on) *a |= (uint8_t)(1u << bit);
    else if (off) *a &= (uint8_t)~(1u << bit);
}

static void update_alarms(uint64_t now) {
    if (!alarms_armed) {
        if (!adc_ready || now - boot_us < ARM_US) {
            alarms = 0;
            return;
        }
        alarms_armed = true;
    }
    uint8_t a = alarm_state;
    int s = soc_x10(), low = set[H_LOW_SOC];
    hyst(&a, 0, s < low, s >= low + 20);
    int mv = vbat_mv(), lo = set[H_LOW_MV], hi = set[H_HIGH_MV];
    hyst(&a, 1, mv < lo, mv >= lo + 200);
    hyst(&a, 2, mv > hi, mv <= hi - 200);
    int t = temp_x10[0], cold = (int16_t)set[H_COLD_T], hot = (int16_t)set[H_HOT_T];
    if (t == TEMP_FAULT) {
        a &= (uint8_t)~0x18u;
    } else {
        hyst(&a, 3, charging && t < cold, t >= cold + 20);
        hyst(&a, 4, t > hot, t <= hot - 20);
    }
    hyst(&a, 5, !mcp_ok || t == TEMP_FAULT, true);
    alarm_state = a & 0x3Fu;
    alarms = (uint8_t)((alarm_state | alarm_force) & 0x3Fu);
    if (alarms) alarms |= 0x40u;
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

static void make_set_rec(set_rec_t *r) {
    memset(r, 0, sizeof *r);
    r->magic = SET_MAGIC;
    r->version = SET_VERSION;
    r->count = N_SET;
    for (int i = 1; i <= N_SET; i++) r->reg[i - 1] = set[i];
    r->crc = crc32(r, offsetof(set_rec_t, crc));
}

static void load_defaults(void) {
    for (int i = 1; i <= N_SET; i++) set[i] = (uint16_t)SET_INFO[i].def;
}

static void load_settings(void) {
    set_rec_t r;
    memcpy(&r, (const void *)(XIP_BASE + SET_OFFSET), sizeof r);
    load_defaults();
    if (r.magic != SET_MAGIC || r.version != SET_VERSION || r.count != N_SET ||
        r.crc != crc32(&r, offsetof(set_rec_t, crc)))
        return;
    for (int i = 1; i <= N_SET; i++)
        if (!set_ok(i, r.reg[i - 1])) return;
    for (int i = 1; i <= N_SET; i++) set[i] = r.reg[i - 1];
}

static void save_settings(void) {
    set_rec_t r;
    make_set_rec(&r);
    set_dirty = false;
    if (memcmp((const void *)(XIP_BASE + SET_OFFSET), &r, sizeof r) == 0) return;   // spare the flash
    flash_write_page(SET_OFFSET, &r, sizeof r, true);
}

static void set_change(int i, uint16_t v) {
    set[i] = v;
    set_dirty = true;
    set_changed_us = now_us();
    recalc_current();
    if (adc_ready) recalc_adc();
}

// ---- flash: state-of-charge log (append-only over LOG_SECTORS sectors) ----------------
static const uint8_t *log_page(int slot) {
    return (const uint8_t *)(XIP_BASE + LOG_OFFSET + (uint32_t)slot * FLASH_PAGE_SIZE);
}

static bool log_read(int slot, soc_rec_t *r) {
    memcpy(r, log_page(slot), sizeof *r);
    return r->magic == LOG_MAGIC && r->crc == crc32(r, offsetof(soc_rec_t, crc)) &&
           r->soc_e8 <= 100000000u;
}

static bool page_blank(int slot) {
    const uint8_t *p = log_page(slot);
    for (unsigned i = 0; i < FLASH_PAGE_SIZE; i++)
        if (p[i] != 0xFF) return false;
    return true;
}

static void soc_load(uint64_t now) {
    int best = -1;
    soc_rec_t r, b = {0};
    for (int i = 0; i < LOG_SLOTS; i++)
        if (log_read(i, &r) && (best < 0 || (int32_t)(r.seq - b.seq) > 0)) {
            best = i;
            b = r;
        }
    if (best < 0) {
        soc = DEFAULT_SOC;
        full_known = false;
        log_seq = 0;
        log_next = 0;
        return;
    }
    soc = b.soc_e8 / 1e8;
    full_known = b.full_s != LOG_NEVER;
    full_base_s = full_known ? b.full_s : 0;
    full_base_us = now;
    log_seq = b.seq;
    log_next = (best + 1) % LOG_SLOTS;
}

static void soc_save(uint64_t now) {
    soc_rec_t r = {LOG_MAGIC, log_seq + 1, (uint32_t)round_l(soc * 1e8), secs_since_full(now), 0};
    r.crc = crc32(&r, offsetof(soc_rec_t, crc));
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

// ---- commands (holding 26 and USB) ---------------------------------------------------
static bool zero_current(void) {
    if (!mcp_ok || ring_n == 0) return false;
    double m = 0;
    for (int i = 0; i < ring_n; i++) m += shunt_ring[i];
    long o = round_l(m / ring_n);
    if (o < -32768 || o > 32767) return false;
    set_change(H_IOFFSET, (uint16_t)(int16_t)o);
    return true;
}

static double ring_current(int cal) {      // averaged current with calibration cal
    double m = 0;
    for (int i = 0; i < ring_n; i++) m += shunt_ring[i];
    m = m / ring_n - (int16_t)set[H_IOFFSET];
    return m * 1e-6 / shunt_ohm() * cal / 10000.0;
}

static bool cal_current(double amps) {
    if (!mcp_ok || ring_n == 0 || fabs(amps) < 0.5) return false;
    double meas = ring_current(set[H_ICAL]);
    if (fabs(meas) < 0.25 || (meas > 0) != (amps > 0)) return false;
    long c = round_l(set[H_ICAL] * amps / meas);
    if (!set_ok(H_ICAL, (uint16_t)(c < 0 || c > 65535 ? 0 : c))) return false;
    set_change(H_ICAL, (uint16_t)c);
    return true;
}

static bool cal_voltage(double volts) {
    if (!adc_ready || vbat < 1.0 || volts < 1.0) return false;
    long c = round_l(set[H_VCAL] * volts / vbat);
    if (!set_ok(H_VCAL, (uint16_t)(c < 0 || c > 65535 ? 0 : c))) return false;
    set_change(H_VCAL, (uint16_t)c);
    return true;
}

static bool command(uint16_t v) {
    switch (v) {
    case 0: return true;
    case 1: return zero_current();
    case 2: set_full(now_us()); return true;
    case 3: soc_save_req = true; return true;
    case 4:
        load_defaults();
        set_change(H_CAPACITY, set[H_CAPACITY]);
        return true;
    default: return false;
    }
}

// ---- Modbus data model (see modbus_rtu.h) ----------------------------------------
uint16_t mb_count(uint8_t table) {
    switch (table) {
    case MB_COILS: return N_OUT;
    case MB_DISCRETE: return N_ALARM;
    case MB_HOLDING: return N_HOLDING;
    default: return N_INPUT;                 // MB_INPUT
    }
}

bool mb_get_bit(uint8_t table, uint16_t a) {
    return table == MB_COILS ? (manual >> a) & 1u : (alarms >> a) & 1u;
}

void mb_set_coil(uint16_t a, bool on) {
    uint8_t bit = (uint8_t)(1u << a);
    manual = on ? (uint8_t)(manual | bit) : (uint8_t)(manual & ~bit);
}

static uint16_t status_bits(void) {
    return (uint16_t)((mcp_ok ? 1u : 0u) | (synced ? 2u : 0u) | (charging ? 4u : 0u) |
                      (discharging ? 8u : 0u));
}

static uint16_t input_reg(uint16_t a) {
    switch (a) {
    case 0: return vbat_mv();
    case 1: return (uint16_t)clamp_s16(current_a * 100.0);
    case 2: return (uint16_t)clamp_s16(vbat * current_a);
    case 3: return soc_x10();
    case 4: {
        double x = soc * capacity_ah() * 100.0;
        return x > 65535.0 ? 65535 : (uint16_t)round_l(x);
    }
    case 5: return time_to_empty();
    case 6: return time_to_full();
    case 7: return (uint16_t)temp_x10[0];
    case 8: return (uint16_t)temp_x10[1];
    case 9: return alarms;
    case 10: return out_driven;
    case 11: return status_bits();
    case 12: return (uint16_t)clamp_s16(shunt_uv / 10.0);
    default: {
        uint32_t s = secs_since_full(now_us());
        if (s == LOG_NEVER) return 65535;
        return s / 3600u > 65534u ? 65534 : (uint16_t)(s / 3600u);
    }
    }
}

uint16_t mb_get_reg(uint8_t table, uint16_t a) {
    if (table == MB_INPUT) return input_reg(a);
    if (a == H_OUTPUTS) return manual;
    if (a <= N_SET) return set[a];
    if (a == H_COMMAND) return 0;
    return soc_x10();                        // H_SOC
}

uint8_t mb_set_reg(uint16_t a, uint16_t v) {
    if (a == H_OUTPUTS) {
        if (v > 0xFF) return MB_EX_VALUE;
        manual = (uint8_t)v;
        return 0;
    }
    if (a <= N_SET) {
        if (!set_ok(a, v)) return MB_EX_VALUE;
        set_change(a, v);
        return 0;
    }
    if (a == H_COMMAND) return command(v) ? 0 : MB_EX_VALUE;
    if (v > 1000) return MB_EX_VALUE;        // H_SOC
    soc = v / 1000.0;
    return 0;
}

void mb_on_request(void) {}

// ---- init and the measurement loop --------------------------------------------------
static void bat_init(void) {
    uint64_t now = now_us();
    boot_us = now;
    manual = alarm_state = alarm_force = alarms = 0;
    alarms_armed = false;
    load_settings();
    set_dirty = false;
    soc_load(now);
    synced = false;
    i_avg = full_hold_s = empty_hold_s = 0;
    soc_save_req = false;
    soc_next_save_us = now + SOC_SAVE_US;

    i2c_init(i2c0, I2C_BAUD);
    gpio_set_function(I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_SDA);
    gpio_pull_up(I2C_SCL);
    mcp_ok = false;
    ring_n = ring_i = 0;
    mcp_raw = 0;
    shunt_raw_uv = 0;
    mcp_last_poll_us = mcp_last_result_us = now;
    mcp_configure(now);
    recalc_current();

    adc_init();
    adc_gpio_init(26);
    adc_gpio_init(27);
    adc_gpio_init(28);
    adc_ready = false;
    adc_n = adc_sum[0] = adc_sum[1] = adc_sum[2] = 0;
    adc_mean[0] = adc_mean[1] = adc_mean[2] = 0;
    adc_last_us = now - ADC_PERIOD_US;
    adc_block_us = now;
    vbat = 0;
    temp_x10[0] = temp_x10[1] = TEMP_FAULT;
}

static void bat_poll(void) {
    uint64_t now = now_us();
    adc_task(now);
    mcp_task(now);
    update_alarms(now);
    uint8_t o = compute_outputs();
    if (o != out_driven) set_outputs(o);

    // flash: at most one sector operation per pass
    if (set_dirty && now - set_changed_us >= SAVE_DELAY_US) {
        save_settings();
    } else if (soc_save_req || now >= soc_next_save_us) {
        soc_save(now);
        soc_save_req = false;
        soc_next_save_us = now + SOC_SAVE_US;
    }

#ifdef PICO_DEFAULT_LED_PIN
    // onboard LED: slow blink (1 Hz) = running, fast (5 Hz) = an alarm is on
    uint32_t ms = (uint32_t)(now / 1000u);
    gpio_put(PICO_DEFAULT_LED_PIN, alarms ? (ms / 100u) & 1u : (ms / 500u) & 1u);
#endif
}

// ---- USB serial commands -----------------------------------------------------------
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

static void print_minutes(const char *name, uint16_t m) {
    if (m == 65535) printf("%s -", name);
    else printf("%s %u min", name, m);
}

static void print_temp(const char *name, int16_t t, double counts) {
    if (t == TEMP_FAULT) printf("%s FAULT (ADC %.1f)", name, counts);
    else printf("%s %.1f C (ADC %.1f)", name, t / 10.0, counts);
}

static void print_readings(void) {
    printf("V %.3f V (ADC0 %.1f, cal %u)\n", vbat, adc_mean[ADC_VBAT], set[H_VCAL]);
    printf("I %.3f A, shunt %.4f mV, raw %.4f mV (%ld LSB), offset %.3f mV, cal %u, MCP3421 %s\n",
           current_a, shunt_uv / 1000.0, shunt_raw_uv / 1000.0, (long)mcp_raw,
           (int16_t)set[H_IOFFSET] / 1000.0, set[H_ICAL], mcp_ok ? "OK" : "NOT ANSWERING");
    printf("P %.1f W, average I %.3f A\n", vbat * current_a, i_avg);
    printf("SOC %.2f %%, %.2f Ah, ", soc * 100.0, soc * capacity_ah());
    print_minutes("to empty", time_to_empty());
    printf(", ");
    print_minutes("to full", time_to_full());
    printf("\n");
    print_temp("T1", temp_x10[0], adc_mean[ADC_NTC1]);
    printf(", ");
    print_temp("T2", temp_x10[1], adc_mean[ADC_NTC2]);
    printf("\n");
    uint16_t h = input_reg(13);
    printf("ALARMS %02X, OUT %02X, STATUS %02X, ", alarms, out_driven, status_bits());
    if (h == 65535) printf("never synced to full\n");
    else printf("%u h since full\n", h);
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
    unsigned long v, n;
    double f;

    if (!strcmp(word, "R")) {
        if (!query) goto bad;
        print_readings();
        return;
    }
    if (!strcmp(word, "Z")) {
        if (!none || !zero_current()) goto bad;
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "F")) {
        if (!none) goto bad;
        set_full(now_us());
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "SOC")) {
        if (query || none) { printf("SOC %.1f\n", soc_x10() / 10.0); return; }
        if (!parse_float(arg, &f) || f < 0 || f > 100) goto bad;
        soc = f / 100.0;
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "CAL")) {
        if (query) {
            printf("CAL I %u V %u OFFSET %d\n", set[H_ICAL], set[H_VCAL], (int16_t)set[H_IOFFSET]);
            return;
        }
        char which = *arg;
        if ((which != 'I' && which != 'V') || arg[1] != ' ' || !parse_float(arg + 1, &f)) goto bad;
        if (which == 'I' ? !cal_current(f) : !cal_voltage(f)) goto bad;
        printf("CAL %c %u\n", which, which == 'I' ? set[H_ICAL] : set[H_VCAL]);
        return;
    }
    if (!strcmp(word, "SAVE")) {
        if (!none) goto bad;
        save_settings();
        soc_save(now_us());
        soc_next_save_us = now_us() + SOC_SAVE_US;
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
        if (n <= N_SET && set_signed((int)n)) printf("GET %lu %d\n", n, (int16_t)r);
        else printf("GET %lu %u\n", n, r);
        return;
    }
    if (!strcmp(word, "O")) {
        if (query || none) { printf("O %02X\n", out_driven); return; }
        if (!parse_num(arg, 16, 0xFF, &v)) goto bad;
        manual = (uint8_t)v;
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "ALARM")) {
        if (query || none) { printf("ALARM %02X\n", alarms); return; }
        char *sp;
        n = strtoul(arg, &sp, 10);
        if (sp == arg || n > 5 || !parse_num(sp, 10, 1, &v)) goto bad;
        if (v) alarm_force |= (uint8_t)(1u << n);
        else alarm_force &= (uint8_t)~(1u << n);
        printf("OK\n");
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
        printf("R? | Z | F | SOC p | SOC? | CAL I amps | CAL V volts | CAL? | SAVE | SET n v | GET n |"
               " O hh | O? | ALARM n 0/1 | ALARM? | M a [baud] | M? | P | V?\n");
        return;
    }
bad:
    printf("ERR %s\n", line);
}

int main(void) {
    outputs_init();            // outputs off before anything else
    stdio_init_all();          // USB CDC serial
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_BAT1);
    bat_init();                // settings + state of charge from flash, MCP3421, ADC
    watchdog_enable(500, true);  // hardware watchdog: a firmware hang resets the Pico (outputs off)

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

        // --- measurements, state of charge, alarms, outputs, flash, LED ------
        bat_poll();
    }
}
