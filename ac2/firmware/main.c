// AC2 firmware for the Raspberry Pi Pico (RP2040), Pico SDK, C.
// AC power monitor for a 120/240 V split-phase service (RV 50 A: two 120 V
// legs L1, L2 and neutral), up to 50 A per leg: RMS volts and amps, real and
// apparent power, power factor, frequency, phase between the legs, neutral
// current, energy, and wiring / fault flags. RS485 Modbus RTU and a USB serial
// port. Register map: ../../lib/firmware/REGISTERS.md (ac2).
//
// ---- hardware ----------------------------------------------------------------
//   MCP3208 (12 bit, 8 channels, single-ended), VDD 3.3 V, VREF 2.500 V
//   (LM4040AIZ-2.5, TO-92), on SPI1, mode 0, 1 MHz. 1 LSB = 2.5/4096 V.
//     CH0/CH1 = AMC3330 #1 OUTP/OUTN (L1 voltage), CH2/CH3 = AMC3330 #2 (L2)
//     CH4/CH5 = CT1/CT2 (L1/L2 current)
//     CH6 = 12 V supply (47k/10k, x 5.7: reads up to 14.25 V)
//     CH7 = GND (reads ~0: proves the ADC answers)
//   Voltage, per leg: line -> 2 x 1.1 M -> 10 k sense resistor -> neutral; the
//     AMC3330 (gain 2, output common mode 1.44 V) sits across the 10 k and
//     drives the MCP3208 directly. Each output swings +/-Vin around 1.44 V, so
//       line volts = (codeP - codeN) x 2.5/4096 / 2 x 221.0
//     (221.0 = (2.2 M + 10 k) / 10 k). OUTP reaches the 2.5 V ADC ceiling
//     (code 4095) at about 166 V rms, a little before the AMC's own clip:
//     above that the reading is low (clipped), not an ADC fault. AMC
//     fail-safe (high side not running): differential output about -2.5 V
//     and DIAG low.
//   Current, per leg: SCT-013-050 style CT, 1 V rms at its rating (holding 4/5,
//     A per volt, default 50), sleeve to VMID (1.25 V = VREF/2), tip -> 10k ->
//     ADC node -> 15k -> VMID, 10 nF node to GND (6k x 10n = 60 us of lag,
//     1.3 deg at 60 Hz, taken out as a fixed time, CT_LAG_US). Vct = (Vnode - mean) x 2.5/1.5, I = Vct x rating
//     (50 A on a 50 A CT swings the node 1.25 +/-0.85 V). The DC level is the
//     mean over the measurement window (not assumed 1.25 V).
//
// ---- how it measures -----------------------------------------------------------
// Core 1 runs only the sampler (ac_scan): CH0..CH6 one after the other, about
// 30 us per conversion (a scan of 7 takes ~210 us, ~4.7 kHz per channel), CH7
// once every 32 scans. Every conversion is time-stamped. The conversions are
// sequential, so the channels of one scan are up to 180 us apart; the sampler
// works LOOKAHEAD scans behind the newest one and interpolates linearly in
// time wherever two quantities are multiplied:
//   - a leg's voltage is OUTP - OUTN, taken at the middle of the two
//     conversions (they move in opposite directions, so the error is ~1e-5);
//   - real power: the voltage is interpolated to the instant of the current
//     sample (+ the phase trim, below);
//   - neutral current: i_n = i1 + i2 with i1 interpolated to the I2 instant;
//   - phase of V2 against V1: C = mean(v1 v2), S = mean(dv1/dt v2) / w, and
//     phase = atan2(S, C) (for v1 = A cos wt, v2 = B cos(wt + p):
//     C = AB/2 cos p, S = AB/2 sin p; positive = V2 leads).
// Phase trim (holding 10/11, 0.01 deg, + = the CT output leads the line
// current): a CT sample taken at t is the line current at t + trim/w, so the
// voltage (and, for i_n, the other current) is interpolated at that instant.
// Gain trims (holding 6-9) scale the results.
//
// A measurement window is a whole number of line cycles (holding 12, default
// 30 = 0.5 s at 60 Hz) between positive-going zero crossings of V1 (with 5 V
// of hysteresis); if L1 is absent, of V2; with neither, a fixed time of
// cycles / 60 Hz. The frequency is cycles / time between the first and last
// crossing (crossing instants interpolated between samples). Every sum is
// taken over the window, means removed (DC of the CT nodes and AMC offsets),
// so RMS = sqrt(mean(x^2) - mean(x)^2) and P = mean(v i) - mean(v) mean(i).
// A gap of over 2 ms between scans (or no crossing for 100 ms) throws the
// window away and starts again. Finished windows go to core 0 through two
// buffers (a window is dropped, never torn, if core 0 is behind); core 0 does
// the scaling, flags, energy, LEDs, Modbus, USB and flash.
//
// The firmware is built copy_to_ram (CMakeLists.txt): all code runs from RAM,
// so core 1 keeps sampling while core 0 erases or writes flash.
//
// ---- USB serial (CDC) ------------------------------------------------------
// Commands are text lines, ending in CR and/or LF, case-insensitive.
//   R?          all readings, status, raw ADC codes of the last scan
//   SET n v     write holding register n (0-13, same checks as Modbus) -> OK
//   GET n       read holding register n                         -> GET n v
//   RESET E     energy counters to 0 (saved now)                -> OK
//   RESET M     min / max voltages forgotten                    -> OK
//   SAVE        settings and energy to flash now                -> OK
//   M a [b]     Modbus address 1-247 [and baud], saved in flash -> OK
//   M?          -> M address baud good-frames bad-crc-frames
//   P           ping                                            -> OK
//   V?          firmware version
//   ? or H      this list
// Anything else -> ERR <line>.
//
// ---- RS485 Modbus RTU (default address 1, 19200 8N1) ---------------------
//   discrete inputs 0-15   status bits (as input 0)
//   input 0-25             status | V1 V2 | I1 I2 | In | P1 P2 | S1 S2 | PF1 PF2 |
//                          f | phase | E1 E2 total (u32) | supply | windows |
//                          V1 min max | V2 min max
//   holding 0-12           settings (saved in flash 2 s after the last change)
//   holding 13             command: 0xA5A5 reset energy, 0x5A5A reset min/max
//   holding 100 / 101      Modbus address / baud rate / 100 (saved in flash)
//   input 100-103          firmware version / good frames / bad-CRC frames /
//                          board type (ac2 = MB_BOARD_AC2)
//
// Details that the register map leaves open:
//   - Under / over-voltage clear again 1 V inside the limit, over-current
//     0.5 A below it. All of them are off while the leg is absent.
//   - A leg whose AMC3330 DIAG is low reads 0 V (and no power), not present.
//   - P, S and PF read 0 while the leg is absent; PF reads 0 below 5 VA.
//   - Energy counts imported energy only (P > 0), per leg; total = E1 + E2.
//     Saved every hour (if it changed) and on the reset command; up to an
//     hour of counting is lost at a power cut.
//   - Min / max voltages count a window only if the leg was present in it and
//     in the windows before and after it (so plugging in or unplugging is not
//     a sag), are kept in RAM (start again at power-up) and read 0 until then.
//   - No window for longer than the window time + 2 s (sampler stalled) counts
//     as "ADC not answering" (status bit 10), readings 0.
//
// Pin map (matches the ac2 PCB):
//   SPI1   = GP26 SCK, GP27 MOSI (MCP3208 DIN), GP28 MISO (DOUT), GP22 CS
//   DIAG1/2 = GP6 / GP7 (AMC3330 open drain, 10k pull-up, low = not running)
//   LEDs   = GP10 "L1", GP11 "L2", GP12 "FAULT" (active high)
//   RS485  = GP18 TX (transceiver DI), GP17 RX (RO), GP16 DE (DE + RE#)

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hardware/flash.h"
#include "hardware/spi.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "modbus_rtu.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

// Versions (input 100 / V?):
//   1.0  first version
//   1.1  CT input filter is 10k / 15k + 10 nF (protection): its 60 us lag
//        (1.3 deg at 60 Hz) is taken out (CT_LAG_US). Register map unchanged;
//        phase trims set with 1.0 are 1.3 deg off.
#define FW_VERSION "ac2 1.1"
#define FW_VERSION_REG 0x0101

#define RS485_TX 18
#define RS485_RX 17
#define RS485_DE 16
#define ADC_SPI spi1
#define SPI_SCK 26
#define SPI_MOSI 27
#define SPI_MISO 28
#define SPI_CS 22
#define SPI_BAUD 1000000u
static const uint DIAG_PINS[2] = {6, 7};
#define LED_L1 10
#define LED_L2 11
#define LED_FAULT 12

// ---- scaling -------------------------------------------------------------------
#define VREF 2.5                     // LM4040AIZ-2.5
#define ADC_COUNTS 4096.0
#define V_PER_COUNT (VREF / ADC_COUNTS / 2.0 * 221.0)   // line volts per count of OUTP - OUTN
#define CT_PER_COUNT (VREF / ADC_COUNTS * 2.5 / 1.5)    // CT volts per count at the node (10k / 15k)
#define CT_LAG_US 60.0                                  // the CT node lags by (10k || 15k) x 10 nF
#define SUP_PER_COUNT (VREF / ADC_COUNTS * 5.7)         // supply volts per count
#define I_MID 2048.0f                                    // currents are summed around mid-scale (VMID)
#define AC_PI 3.14159265358979323846

// ---- sampler (core 1) ------------------------------------------------------------
#define RING 16                      // scans kept (power of 2)
#define LOOKAHEAD 4                  // scans processed this far behind the newest
#define GAP_US 2000u                 // a longer gap between scans restarts everything
#define SYNC_TIMEOUT_US 100000u      // no crossing of the chosen leg for this long: try the next
#define LOST_US 100000u              // ... the same while a window runs
#define HYST_COUNTS 60.0f            // crossing hysteresis, about 5 V
#define USABLE_COUNTS 181.0          // RMS counts (~15 V) to sync to a leg
#define CH7_EVERY 32                 // CH7 read once per this many scans
#define TIMED_CYCLE_US 16666.667     // one cycle of a timed window (60 Hz)

// ---- flags and limits -------------------------------------------------------------
#define PRESENT_V 20.0
#define V_HYST 1.0
#define I_HYST 0.5
#define REVERSED_W (-50.0)
#define F_MIN 57.0
#define F_MAX 63.0
#define PF_MIN_VA 5.0
#define CH7_MAX 200                  // CH7 (GND) above this: ADC not answering (a clipped
                                     // OUTP at 4095 is not: only CH7, or every code of a window)
#define STALL_EXTRA_US 2000000u
#define SAVE_DELAY_US 2000000u       // settings saved 2 s after the last change
#define E_SAVE_US 3600000000ull      // energy saved every hour (if it changed)
#define BLINK_US 250000u             // 2 Hz blink: 250 ms on, 250 ms off

// ---- holding registers -------------------------------------------------------------
enum {
    H_UV = 0, H_OV, H_IMBAL, H_OC, H_CT1, H_CT2, H_GV1, H_GV2, H_GI1, H_GI2,
    H_PT1, H_PT2, H_WINDOW, H_COMMAND, N_HOLDING
};
#define N_SET H_COMMAND              // holding 0-12 are settings
#define N_INPUT 26
#define N_DISCRETE 16
#define CMD_RESET_ENERGY 0xA5A5u
#define CMD_RESET_MINMAX 0x5A5Au

typedef struct {
    int32_t def, min, max;
} set_info_t;

static const set_info_t SET_INFO[N_SET] = {
    [H_UV] = {1040, 0, 3000},        // 0.1 V
    [H_OV] = {1320, 0, 3000},
    [H_IMBAL] = {150, 0, 3000},
    [H_OC] = {5000, 0, 30000},       // 0.01 A
    [H_CT1] = {50, 1, 200},          // A per volt
    [H_CT2] = {50, 1, 200},
    [H_GV1] = {0, -2000, 2000},      // 0.01 %, s16
    [H_GV2] = {0, -2000, 2000},
    [H_GI1] = {0, -2000, 2000},
    [H_GI2] = {0, -2000, 2000},
    [H_PT1] = {0, -1000, 1000},      // 0.01 deg, s16
    [H_PT2] = {0, -1000, 1000},
    [H_WINDOW] = {30, 1, 600},       // line cycles
};

static bool set_signed(int i) { return i >= H_GV1 && i <= H_PT2; }

static bool set_ok(int i, uint16_t v) {
    if (i < 0 || i >= N_SET) return false;
    int32_t x = set_signed(i) ? (int32_t)(int16_t)v : (int32_t)v;
    return x >= SET_INFO[i].min && x <= SET_INFO[i].max;
}

// ---- status bits (input 0, discrete inputs 0-15) -------------------------------------
enum {
    ST_L1 = 0, ST_L2, ST_L1_UV, ST_L1_OV, ST_L2_UV, ST_L2_OV, ST_IN_PHASE, ST_OPEN_N,
    ST_DIAG1, ST_DIAG2, ST_ADC, ST_FREQ, ST_L1_OC, ST_L2_OC, ST_CT1_REV, ST_CT2_REV
};
#define BIT(n) (1u << (n))

// ---- flash layout: settings sector, then 2 sectors of energy log ----------------------
#define SET_OFFSET (MB_BOARD_FLASH_TOP - FLASH_SECTOR_SIZE)
#define LOG_SECTORS 2
#define LOG_OFFSET (SET_OFFSET - LOG_SECTORS * FLASH_SECTOR_SIZE)
#define LOG_PER_SECTOR ((int)(FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE))
#define LOG_SLOTS ((int)(LOG_SECTORS * LOG_PER_SECTOR))
#define SET_MAGIC 0x53324341u        // "AC2S"
#define SET_VERSION 1
#define LOG_MAGIC 0x45324341u        // "AC2E"

typedef struct {
    uint32_t magic;
    uint16_t version, count;
    uint16_t reg[N_SET];             // holding 0-12
    uint16_t pad;
    uint32_t crc;
} set_rec_t;

typedef struct {                     // one per 256-byte flash page
    uint32_t magic;
    uint32_t seq;                    // newest = highest
    uint32_t e_mwh[2][2];            // E1, E2 in mWh, low word first
    uint32_t crc;
} e_rec_t;

// ---- the sampler's data (core 1 only, except win_buf / win_full) ---------------------
enum { Q_V1 = 0, Q_V2, Q_I1, Q_I2 };
typedef struct {
    uint32_t t[4];                   // instants of V1, V2, I1, I2, us
    float x[4];                      // V1, V2 = OUTP - OUTN; I1, I2 = code - 2048
    uint16_t code[7];
} scan_t;

enum {
    S_V1, S_V1Q, S_V2, S_V2Q, S_I1, S_I1Q, S_I2, S_I2Q,
    S_V1A, S_P1, S_V2A, S_P2,        // voltage at the current's instant, and v x i
    S_I1N, S_I1NQ, S_I1N_I2,         // I1 at the I2 instant, squared, x I2
    S_V2P, S_V1V2, S_DV1V2,          // V2 at the V1 instant, v1 x v2, dv1/dt x v2
    S_SUP, NS
};

typedef struct {
    double s[NS];
    uint32_t n;                      // scans in the window
    double dur_us;
    float freq;                      // 0 = timed window (no leg to sync to)
    uint16_t or_all, and_all, ch7;   // ADC sanity over CH0-CH6, last CH7 code
} win_t;

static scan_t ring[RING];
static uint32_t n_scans;             // scans in the ring since the last restart
static uint32_t scan_count;          // for the CH7 schedule
static uint16_t ch7_code;

enum { W_SYNC, W_RUN };
static struct {
    int state, src;                  // src 0 = V1, 1 = V2, 2 = timed
    bool usable[2];
    bool armed;
    uint32_t sync_t, last_cross_t, start_t;
    uint32_t start_int;              // start crossing: whole us ...
    float start_frac;                // ... + fraction
    int cycles, want;
    float freq;                      // of the last window (60 until known)
    float trim_us[2];                // phase trims as times, for this window
    win_t acc;
} w;

static win_t win_buf[2];
static volatile bool win_full[2];
static int win_wr, win_rd;
static volatile uint32_t win_dropped;

// ---- core 0 state ----------------------------------------------------------------
static uint16_t set[N_SET];
static uint16_t status;
static bool have_window, stalled;
static uint64_t boot_us, last_win_us;
static double v_rms[2], i_rms[2], i_n, p_w[2], s_va[2], pf[2], freq_hz, phase_deg, supply_v;
static double e_mwh[2];
static uint16_t vmin[2], vmax[2];    // 0.1 V, 0 = not seen yet
static bool mm_present[2][2];        // leg present in the last / the one before
static uint16_t mm_v[2];             // last window's voltage, 0.1 V
static uint16_t windows;
static bool diag_low_seen[2];
static win_t last_win;               // for R?

static bool set_dirty;
static uint64_t set_changed_us;
static bool e_dirty, e_save_req;
static uint64_t e_next_save_us;
static uint32_t log_seq;
static int log_next;

static uint64_t now_us(void) { return time_us_64(); }

// Round to nearest (halves away from zero), clamped to +/-2e9.
static long round_l(double x) {
    if (x > 2e9) return 2000000000L;
    if (x < -2e9) return -2000000000L;
    return (long)(x < 0 ? x - 0.5 : x + 0.5);
}

static uint16_t clamp_u16(double x) {
    long v = round_l(x);
    return (uint16_t)(v < 0 ? 0 : v > 65535 ? 65535 : v);
}

static int16_t clamp_s16(double x) {
    long v = round_l(x);
    return (int16_t)(v < -32767 ? -32767 : v > 32767 ? 32767 : v);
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

// ---- MCP3208 --------------------------------------------------------------------
static uint16_t adc_read(unsigned ch) {
    // start bit, SGL = 1, D2 | D1 D0, then 12 bits come back (after a null bit)
    uint8_t tx[3] = {(uint8_t)(0x06u | (ch >> 2)), (uint8_t)((ch & 3u) << 6), 0};
    uint8_t rx[3];
    gpio_put(SPI_CS, 0);
    spi_write_read_blocking(ADC_SPI, tx, rx, 3);
    gpio_put(SPI_CS, 1);
    return (uint16_t)(((rx[1] & 0x0Fu) << 8) | rx[2]);
}

// ---- sampler (core 1) -------------------------------------------------------------------
#define R(k) (&ring[(k) & (RING - 1)])

// Quantity q at t0 + off (us), linear between the two scans around that instant
// (extrapolated from the end pair if it lies outside the ring).
static float interp(int q, uint32_t j, uint32_t t0, float off) {
    uint32_t lo = n_scans - RING, hi = n_scans - 1;
    uint32_t k = j;
    while (k + 1 < hi && (float)(int32_t)(R(k + 1)->t[q] - t0) <= off) k++;
    while (k > lo && (float)(int32_t)(R(k)->t[q] - t0) > off) k--;
    if (k >= hi) k = hi - 1;
    float a = (float)(int32_t)(R(k)->t[q] - t0), b = (float)(int32_t)(R(k + 1)->t[q] - t0);
    float xa = R(k)->x[q], xb = R(k + 1)->x[q];
    if (b <= a) return xa;
    return xa + (xb - xa) * (off - a) / (b - a);
}

static void acc_clear(void) {
    memset(&w.acc, 0, sizeof w.acc);
    w.acc.and_all = 0x0FFF;
}

static int choose_src(void) { return w.usable[0] ? 0 : w.usable[1] ? 1 : 2; }

static void window_start(uint32_t t) {
    acc_clear();
    w.cycles = 0;
    w.want = set[H_WINDOW] >= 1 && set[H_WINDOW] <= 600 ? set[H_WINDOW] : 30;
    double f = w.freq > 1.0f ? w.freq : 60.0;
    for (int k = 0; k < 2; k++) w.trim_us[k] = (float)((int16_t)set[H_PT1 + k] / 100.0 / 360.0 / f * 1e6 - CT_LAG_US);
    w.start_t = w.last_cross_t = t;
    w.state = W_RUN;
}

static void go_sync(uint32_t t) {
    w.src = choose_src();
    w.state = W_SYNC;
    w.sync_t = t;
    w.armed = false;
}

static double rms_counts(const win_t *a, int sum, int sumq) {
    if (!a->n) return 0;
    double m = a->s[sum] / a->n, v = a->s[sumq] / a->n - m * m;
    return v > 0 ? sqrt(v) : 0;
}

// Hand a finished window to core 0 (dropped if both buffers are still full).
static void window_close(double dur_us, float freq) {
    w.acc.dur_us = dur_us;
    w.acc.freq = freq;
    w.acc.ch7 = ch7_code;
    if (freq > 0) w.freq = freq;
    w.usable[0] = rms_counts(&w.acc, S_V1, S_V1Q) > USABLE_COUNTS;
    w.usable[1] = rms_counts(&w.acc, S_V2, S_V2Q) > USABLE_COUNTS;
    if (w.acc.n == 0 || !(dur_us > 0)) return;
    if (!win_full[win_wr]) {
        win_buf[win_wr] = w.acc;
        __dmb();
        win_full[win_wr] = true;
        win_wr ^= 1;
    } else {
        win_dropped++;
    }
}

static void accumulate(uint32_t j) {
    const scan_t *s = R(j), *sn = R(j + 1);
    double *a = w.acc.s;
    float v1 = s->x[Q_V1], v2 = s->x[Q_V2], i1 = s->x[Q_I1], i2 = s->x[Q_I2];
    float v1a = interp(Q_V1, j, s->t[Q_I1], w.trim_us[0]);
    float v2a = interp(Q_V2, j, s->t[Q_I2], w.trim_us[1]);
    float i1n = interp(Q_I1, j, s->t[Q_I2], w.trim_us[1] - w.trim_us[0]);
    float v2p = interp(Q_V2, j, s->t[Q_V1], 0.0f);
    float h = (float)(int32_t)(sn->t[Q_V1] - s->t[Q_V1]);
    float dv = h > 0 ? (sn->x[Q_V1] - v1) / h : 0.0f;
    float v2m = interp(Q_V2, j, s->t[Q_V1], h * 0.5f);
    a[S_V1] += v1;   a[S_V1Q] += (double)v1 * v1;
    a[S_V2] += v2;   a[S_V2Q] += (double)v2 * v2;
    a[S_I1] += i1;   a[S_I1Q] += (double)i1 * i1;
    a[S_I2] += i2;   a[S_I2Q] += (double)i2 * i2;
    a[S_V1A] += v1a; a[S_P1] += (double)v1a * i1;
    a[S_V2A] += v2a; a[S_P2] += (double)v2a * i2;
    a[S_I1N] += i1n; a[S_I1NQ] += (double)i1n * i1n; a[S_I1N_I2] += (double)i1n * i2;
    a[S_V2P] += v2p; a[S_V1V2] += (double)v1 * v2p;  a[S_DV1V2] += (double)dv * v2m;
    a[S_SUP] += s->code[6];
    for (int c = 0; c < 7; c++) {
        w.acc.or_all |= s->code[c];
        w.acc.and_all &= s->code[c];
    }
    w.acc.n++;
}

// One processed scan (LOOKAHEAD behind the newest): crossings, windows, sums.
static void process(uint32_t j) {
    const scan_t *s = R(j);
    int src = w.src;
    uint32_t t = s->t[src < 2 ? src : Q_V1];
    bool crossed = false;
    uint32_t c_int = 0;
    float c_frac = 0;
    if (src < 2) {
        float x = s->x[src];
        if (x < -HYST_COUNTS) {
            w.armed = true;
        } else if (w.armed && x >= 0.0f && j > 0) {
            const scan_t *p = R(j - 1);
            float px = p->x[src];
            float dt = (float)(int32_t)(t - p->t[src]);
            crossed = true;
            w.armed = false;
            c_int = p->t[src];
            c_frac = px < x ? dt * (-px) / (x - px) : 0.0f;
        }
    }

    if (w.state == W_SYNC) {
        if (src == 2) {
            window_start(t);
        } else if (crossed) {
            window_start(t);
            w.start_int = c_int;
            w.start_frac = c_frac;
        } else if ((uint32_t)(t - w.sync_t) > SYNC_TIMEOUT_US) {
            w.usable[src] = false;
            go_sync(t);
        }
    } else if (src < 2) {
        if (crossed) {
            w.cycles++;
            w.last_cross_t = t;
            if (w.cycles >= w.want) {
                double dur = (double)(int32_t)(c_int - w.start_int) + (double)(c_frac - w.start_frac);
                window_close(dur, dur > 0 ? (float)(w.cycles * 1e6 / dur) : 0.0f);
                if (choose_src() == src) {
                    window_start(t);
                    w.start_int = c_int;
                    w.start_frac = c_frac;
                } else {
                    go_sync(t);
                }
            }
        } else if ((uint32_t)(t - w.last_cross_t) > LOST_US) {
            w.usable[src] = false;       // that leg went away: drop the window
            go_sync(t);
        }
    } else if ((uint32_t)(t - w.start_t) >= (uint32_t)(w.want * TIMED_CYCLE_US)) {
        window_close((double)(uint32_t)(t - w.start_t), 0.0f);
        if (choose_src() == 2) window_start(t);
        else go_sync(t);
    }
    if (w.state == W_RUN) accumulate(j);
}

static void sampler_restart(uint32_t t) {
    n_scans = 0;
    go_sync(t);
}

// One scan of CH0..CH6 (core 1 calls this in a loop).
static void ac_scan(void) {
    scan_t *s = R(n_scans);
    uint32_t tc[7];
    for (unsigned ch = 0; ch < 7; ch++) {
        tc[ch] = time_us_32();
        s->code[ch] = adc_read(ch);
    }
    if (scan_count++ % CH7_EVERY == 0) ch7_code = adc_read(7);
    s->t[Q_V1] = tc[0] + (tc[1] - tc[0]) / 2u;
    s->t[Q_V2] = tc[2] + (tc[3] - tc[2]) / 2u;
    s->t[Q_I1] = tc[4];
    s->t[Q_I2] = tc[5];
    s->x[Q_V1] = (float)s->code[0] - (float)s->code[1];
    s->x[Q_V2] = (float)s->code[2] - (float)s->code[3];
    s->x[Q_I1] = (float)s->code[4] - I_MID;
    s->x[Q_I2] = (float)s->code[5] - I_MID;
    if (n_scans > 0 && (uint32_t)(tc[0] - R(n_scans - 1)->t[Q_I2]) > GAP_US) {
        *R(0) = *s;                  // stalled (or the clock jumped): start again
        sampler_restart(tc[0]);
    }
    n_scans++;
    if (n_scans >= RING) process(n_scans - 1 - LOOKAHEAD);
}

static void core1_main(void) {
    for (;;) ac_scan();
}

static void sampler_init(void) {
    memset(&w, 0, sizeof w);
    w.usable[0] = w.usable[1] = true;    // try V1, then V2, then a timed window
    w.freq = 60.0f;
    win_full[0] = win_full[1] = false;
    win_wr = win_rd = 0;
    win_dropped = 0;
    scan_count = 0;
    ch7_code = 0;
    sampler_restart(time_us_32());
}

// ---- results (core 0) ----------------------------------------------------------------
static double gain(int reg) { return 1.0 + (int16_t)set[reg] / 10000.0; }

static void clear_readings(void) {
    for (int k = 0; k < 2; k++) v_rms[k] = i_rms[k] = p_w[k] = s_va[k] = pf[k] = 0;
    i_n = freq_hz = phase_deg = supply_v = 0;
}

static void hyst(uint16_t *st, int bit, bool on, bool off) {
    if (on) *st |= (uint16_t)BIT(bit);
    else if (off) *st &= (uint16_t)~BIT(bit);
}

static void window_result(const win_t *a, uint64_t now) {
    double n = a->n, m[NS];
    for (int k = 0; k < NS; k++) m[k] = a->s[k] / n;
    last_win = *a;
    windows++;
    have_window = true;
    stalled = false;
    last_win_us = now;

    bool adc_bad = a->ch7 > CH7_MAX || a->or_all == 0 || a->and_all == 0x0FFF;
    double kv[2] = {V_PER_COUNT * gain(H_GV1), V_PER_COUNT * gain(H_GV2)};
    double ki[2] = {CT_PER_COUNT * set[H_CT1] * gain(H_GI1), CT_PER_COUNT * set[H_CT2] * gain(H_GI2)};
    supply_v = m[S_SUP] * SUP_PER_COUNT;
    v_rms[0] = kv[0] * rms_counts(a, S_V1, S_V1Q);
    v_rms[1] = kv[1] * rms_counts(a, S_V2, S_V2Q);
    i_rms[0] = ki[0] * rms_counts(a, S_I1, S_I1Q);
    i_rms[1] = ki[1] * rms_counts(a, S_I2, S_I2Q);
    p_w[0] = kv[0] * ki[0] * (m[S_P1] - m[S_V1A] * m[S_I1]);
    p_w[1] = kv[1] * ki[1] * (m[S_P2] - m[S_V2A] * m[S_I2]);
    double var = ki[0] * ki[0] * (m[S_I1NQ] - m[S_I1N] * m[S_I1N]) +
                 2.0 * ki[0] * ki[1] * (m[S_I1N_I2] - m[S_I1N] * m[S_I2]) +
                 ki[1] * ki[1] * (m[S_I2Q] - m[S_I2] * m[S_I2]);
    i_n = var > 0 ? sqrt(var) : 0;
    freq_hz = a->freq;

    bool diag[2];
    for (int k = 0; k < 2; k++) {
        diag[k] = diag_low_seen[k] || !gpio_get(DIAG_PINS[k]);
        diag_low_seen[k] = false;
    }
    if (adc_bad) {
        clear_readings();
        supply_v = 0;
    }
    bool present[2];
    for (int k = 0; k < 2; k++) {
        if (diag[k]) v_rms[k] = 0;
        present[k] = !adc_bad && v_rms[k] >= PRESENT_V;
        if (!present[k]) {
            p_w[k] = s_va[k] = pf[k] = 0;
        } else {
            s_va[k] = v_rms[k] * i_rms[k];
            pf[k] = s_va[k] >= PF_MIN_VA ? p_w[k] / s_va[k] : 0;
            if (pf[k] > 1) pf[k] = 1;
            if (pf[k] < -1) pf[k] = -1;
        }
    }
    if (present[0] && present[1]) {
        double f = a->freq > 1.0f ? a->freq : 60.0;
        double wus = 2.0 * AC_PI * f * 1e-6;          // rad per us
        double c = m[S_V1V2] - m[S_V1] * m[S_V2P];
        double s = m[S_DV1V2] / wus;
        phase_deg = atan2(s, c) * 180.0 / AC_PI;
    } else {
        phase_deg = 0;
    }
    if (!present[0] && !present[1]) freq_hz = adc_bad ? 0 : a->freq;

    // energy: imported only
    double hours = a->dur_us / 3.6e9;
    for (int k = 0; k < 2; k++)
        if (p_w[k] > 0) {
            e_mwh[k] += p_w[k] * hours * 1000.0;
            e_dirty = true;
        }

    // min / max: the previous window, if the leg was present before, during and
    // after it (a window half with and half without the leg is not a sag)
    for (int k = 0; k < 2; k++) {
        if (present[k] && mm_present[k][0] && mm_present[k][1]) {
            uint16_t v = mm_v[k];
            if (vmin[k] == 0 || v < vmin[k]) vmin[k] = v;
            if (v > vmax[k]) vmax[k] = v;
        }
        mm_present[k][1] = mm_present[k][0];
        mm_present[k][0] = present[k];
        mm_v[k] = clamp_u16(v_rms[k] * 10.0);
    }

    // status
    uint16_t st = status;
    for (int k = 0; k < 2; k++) {
        double v = v_rms[k] * 10.0, uv = set[H_UV], ov = set[H_OV];
        double i = i_rms[k] * 100.0, oc = set[H_OC];
        int b_uv = k ? ST_L2_UV : ST_L1_UV, b_ov = k ? ST_L2_OV : ST_L1_OV, b_oc = k ? ST_L2_OC : ST_L1_OC;
        hyst(&st, k ? ST_L2 : ST_L1, present[k], true);
        if (present[k]) {
            hyst(&st, b_uv, v < uv, v >= uv + V_HYST * 10.0);
            hyst(&st, b_ov, v > ov, v <= ov - V_HYST * 10.0);
            hyst(&st, b_oc, i > oc, i <= oc - I_HYST * 100.0);
        } else {
            st &= (uint16_t)~(BIT(b_uv) | BIT(b_ov) | BIT(b_oc));
        }
        hyst(&st, k ? ST_CT2_REV : ST_CT1_REV, present[k] && p_w[k] < REVERSED_W, true);
    }
    bool both = present[0] && present[1];
    bool in_phase = both && fabs(phase_deg) < 90.0;
    hyst(&st, ST_IN_PHASE, in_phase, true);
    hyst(&st, ST_OPEN_N, both && !in_phase && fabs(v_rms[0] - v_rms[1]) * 10.0 > set[H_IMBAL], true);
    hyst(&st, ST_ADC, adc_bad, true);
    hyst(&st, ST_FREQ, (present[0] || present[1]) && (freq_hz < F_MIN || freq_hz > F_MAX), true);
    status = st;
}

static void stall_check(uint64_t now) {
    uint64_t limit = (uint64_t)(set[H_WINDOW] * 1e6 / 50.0) + STALL_EXTRA_US;
    uint64_t since = now - (have_window ? last_win_us : boot_us);
    if (since > limit && !stalled) {
        stalled = true;
        clear_readings();
        status = (uint16_t)BIT(ST_ADC);
    }
}

static uint16_t status_now(void) {
    uint16_t st = status & (uint16_t)~(BIT(ST_DIAG1) | BIT(ST_DIAG2));
    if (!gpio_get(DIAG_PINS[0])) st |= (uint16_t)BIT(ST_DIAG1);
    if (!gpio_get(DIAG_PINS[1])) st |= (uint16_t)BIT(ST_DIAG2);
    return st;
}

static void reset_minmax(void) { vmin[0] = vmin[1] = vmax[0] = vmax[1] = 0; }

// ---- LEDs ---------------------------------------------------------------------------
static void leds_update(uint64_t now) {
    uint16_t st = status_now();
    bool blink = (now / BLINK_US) & 1u;
    for (int k = 0; k < 2; k++) {
        bool present = st & BIT(k ? ST_L2 : ST_L1);
        bool bad = st & (k ? (BIT(ST_L2_UV) | BIT(ST_L2_OV) | BIT(ST_L2_OC))
                           : (BIT(ST_L1_UV) | BIT(ST_L1_OV) | BIT(ST_L1_OC)));
        gpio_put(k ? LED_L2 : LED_L1, present && (!bad || blink));
    }
    bool fault = st & (BIT(ST_OPEN_N) | BIT(ST_DIAG1) | BIT(ST_DIAG2) | BIT(ST_ADC) | BIT(ST_FREQ));
    gpio_put(LED_FAULT, fault || ((st & BIT(ST_IN_PHASE)) && blink));
}

// ---- flash: settings ------------------------------------------------------------------
static void flash_write_page(uint32_t offset, const void *data, size_t n, bool erase_sector) {
    static uint8_t page[FLASH_PAGE_SIZE];    // must be in RAM, not flash
    memset(page, 0xFF, sizeof page);
    memcpy(page, data, n);
    watchdog_update();
    uint32_t irq = save_and_disable_interrupts();   // core 1 runs from RAM: it keeps sampling
    if (erase_sector) flash_range_erase(offset - offset % FLASH_SECTOR_SIZE, FLASH_SECTOR_SIZE);
    flash_range_program(offset, page, FLASH_PAGE_SIZE);
    restore_interrupts(irq);
    watchdog_update();
}

static void load_defaults(void) {
    for (int i = 0; i < N_SET; i++) set[i] = (uint16_t)SET_INFO[i].def;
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

// ---- flash: energy log (append-only over LOG_SECTORS sectors) --------------------------
static const uint8_t *log_page(int slot) {
    return (const uint8_t *)(XIP_BASE + LOG_OFFSET + (uint32_t)slot * FLASH_PAGE_SIZE);
}

static bool log_read(int slot, e_rec_t *r) {
    memcpy(r, log_page(slot), sizeof *r);
    return r->magic == LOG_MAGIC && r->crc == crc32(r, offsetof(e_rec_t, crc));
}

static bool page_blank(int slot) {
    const uint8_t *p = log_page(slot);
    for (unsigned i = 0; i < FLASH_PAGE_SIZE; i++)
        if (p[i] != 0xFF) return false;
    return true;
}

static void energy_load(void) {
    int best = -1;
    e_rec_t r, b = {0};
    for (int i = 0; i < LOG_SLOTS; i++)
        if (log_read(i, &r) && (best < 0 || (int32_t)(r.seq - b.seq) > 0)) {
            best = i;
            b = r;
        }
    if (best < 0) {
        e_mwh[0] = e_mwh[1] = 0;
        log_seq = 0;
        log_next = 0;
        return;
    }
    for (int k = 0; k < 2; k++) e_mwh[k] = (double)((uint64_t)b.e_mwh[k][1] << 32 | b.e_mwh[k][0]);
    log_seq = b.seq;
    log_next = (best + 1) % LOG_SLOTS;
}

static void energy_save(void) {
    e_rec_t r;
    memset(&r, 0, sizeof r);
    r.magic = LOG_MAGIC;
    r.seq = log_seq + 1;
    for (int k = 0; k < 2; k++) {
        uint64_t v = e_mwh[k] > 0 ? (uint64_t)e_mwh[k] : 0;
        r.e_mwh[k][0] = (uint32_t)v;
        r.e_mwh[k][1] = (uint32_t)(v >> 32);
    }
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

static void reset_energy(void) {
    e_mwh[0] = e_mwh[1] = 0;
    e_save_req = true;
}

static uint32_t wh(int k) {
    double x = k < 2 ? e_mwh[k] : e_mwh[0] + e_mwh[1];
    x /= 1000.0;
    return x >= 4294967295.0 ? 0xFFFFFFFFu : (uint32_t)x;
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
    return (status_now() >> a) & 1u;
}

void mb_set_coil(uint16_t a, bool on) { (void)a; (void)on; }

static uint16_t input_reg(uint16_t a) {
    switch (a) {
    case 0: return status_now();
    case 1: case 2: return clamp_u16(v_rms[a - 1] * 10.0);
    case 3: case 4: return clamp_u16(i_rms[a - 3] * 100.0);
    case 5: return clamp_u16(i_n * 100.0);
    case 6: case 7: return (uint16_t)clamp_s16(p_w[a - 6]);
    case 8: case 9: return clamp_u16(s_va[a - 8]);
    case 10: case 11: return (uint16_t)clamp_s16(pf[a - 10] * 1000.0);
    case 12: return clamp_u16(freq_hz * 100.0);
    case 13: return (uint16_t)clamp_s16(phase_deg * 10.0);
    case 14: case 16: case 18: return (uint16_t)(wh((a - 14) / 2) >> 16);
    case 15: case 17: case 19: return (uint16_t)wh((a - 15) / 2);
    case 20: return clamp_u16(supply_v * 100.0);
    case 21: return windows;
    case 22: return vmin[0];
    case 23: return vmax[0];
    case 24: return vmin[1];
    default: return vmax[1];                 // 25
    }
}

uint16_t mb_get_reg(uint8_t table, uint16_t a) {
    if (table == MB_INPUT) return input_reg(a);
    if (a < N_SET) return set[a];
    return 0;                                // H_COMMAND
}

static bool command(uint16_t v) {
    switch (v) {
    case 0: return true;
    case CMD_RESET_ENERGY: reset_energy(); return true;
    case CMD_RESET_MINMAX: reset_minmax(); return true;
    default: return false;
    }
}

uint8_t mb_set_reg(uint16_t a, uint16_t v) {
    if (a < N_SET) {
        if (!set_ok(a, v)) return MB_EX_VALUE;
        set[a] = v;
        set_dirty = true;
        set_changed_us = now_us();
        return 0;
    }
    return command(v) ? 0 : MB_EX_VALUE;     // H_COMMAND
}

void mb_on_request(void) {}

// ---- init and the core 0 loop ------------------------------------------------------
static void ac_init(void) {
    uint64_t now = now_us();
    boot_us = last_win_us = now;
    load_settings();
    set_dirty = false;
    energy_load();
    e_dirty = e_save_req = false;
    e_next_save_us = now + E_SAVE_US;
    status = 0;
    have_window = stalled = false;
    windows = 0;
    clear_readings();
    reset_minmax();
    memset(mm_present, 0, sizeof mm_present);
    memset(&last_win, 0, sizeof last_win);

    for (int k = 0; k < 2; k++) {
        gpio_init(DIAG_PINS[k]);
        gpio_set_dir(DIAG_PINS[k], GPIO_IN);
        gpio_pull_up(DIAG_PINS[k]);          // 10k on the board as well
        diag_low_seen[k] = false;
    }
    const uint leds[3] = {LED_L1, LED_L2, LED_FAULT};
    for (int k = 0; k < 3; k++) {
        gpio_init(leds[k]);
        gpio_put(leds[k], 0);
        gpio_set_dir(leds[k], GPIO_OUT);
    }
    gpio_init(SPI_CS);
    gpio_put(SPI_CS, 1);
    gpio_set_dir(SPI_CS, GPIO_OUT);
    spi_init(ADC_SPI, SPI_BAUD);
    spi_set_format(ADC_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(SPI_SCK, GPIO_FUNC_SPI);
    gpio_set_function(SPI_MOSI, GPIO_FUNC_SPI);
    gpio_set_function(SPI_MISO, GPIO_FUNC_SPI);
    sampler_init();
}

static void ac_poll(void) {
    uint64_t now = now_us();
    for (int k = 0; k < 2; k++)
        if (!gpio_get(DIAG_PINS[k])) diag_low_seen[k] = true;
    while (win_full[win_rd]) {
        __dmb();
        window_result(&win_buf[win_rd], now);
        __dmb();
        win_full[win_rd] = false;
        win_rd ^= 1;
    }
    stall_check(now);
    leds_update(now);

    // flash: at most one sector operation per pass
    if (set_dirty && now - set_changed_us >= SAVE_DELAY_US) {
        save_settings();
    } else if (e_save_req || (e_dirty && now >= e_next_save_us)) {
        energy_save();
        e_save_req = false;
        e_next_save_us = now + E_SAVE_US;
    }

#ifdef PICO_DEFAULT_LED_PIN
    // onboard LED: slow blink (1 Hz) = running
    gpio_put(PICO_DEFAULT_LED_PIN, (now / 500000u) & 1u);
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

static void print_readings(void) {
    for (int k = 0; k < 2; k++)
        printf("L%d %.1f V %.2f A %.0f W %.0f VA PF %.3f, min %.1f max %.1f V, E %.3f kWh\n", k + 1,
               v_rms[k], i_rms[k], p_w[k], s_va[k], pf[k], vmin[k] / 10.0, vmax[k] / 10.0, e_mwh[k] / 1e6);
    printf("N %.2f A, f %.2f Hz, phase %.1f deg, supply %.2f V, windows %u (dropped %lu)\n", i_n, freq_hz,
           phase_deg, supply_v, windows, (unsigned long)win_dropped);
    printf("STATUS %04X, last window %lu scans %.1f ms, CH7 %u\n", status_now(), (unsigned long)last_win.n,
           last_win.dur_us / 1000.0, last_win.ch7);
    const scan_t *s = R(n_scans - 1);
    printf("RAW");
    for (int c = 0; c < 7; c++) printf(" %u", s->code[c]);
    printf("\n");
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

    if (!strcmp(word, "R")) {
        if (!query) goto bad;
        print_readings();
        return;
    }
    if (!strcmp(word, "RESET")) {
        if (!strcmp(arg, "E")) reset_energy();
        else if (!strcmp(arg, "M")) reset_minmax();
        else goto bad;
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "SAVE")) {
        if (!none) goto bad;
        save_settings();
        energy_save();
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
        long x = strtol(sp, &end, 0);
        while (*end == ' ') end++;
        if (end == sp || *end || x < -32768 || x > 65535) goto bad;
        if (mb_set_reg((uint16_t)n, (uint16_t)x)) goto bad;
        printf("OK\n");
        return;
    }
    if (!strcmp(word, "GET")) {
        if (!parse_num(arg, 10, N_HOLDING - 1, &n)) goto bad;
        uint16_t r = mb_get_reg(MB_HOLDING, (uint16_t)n);
        if (n < N_SET && set_signed((int)n)) printf("GET %lu %d\n", n, (int16_t)r);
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
        printf("R? | SET n v | GET n | RESET E | RESET M | SAVE | M a [baud] | M? | P | V?\n");
        return;
    }
bad:
    printf("ERR %s\n", line);
}

int main(void) {
    stdio_init_all();          // USB CDC serial
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    mb_set_board_id(MB_BOARD_AC2);
    ac_init();                 // settings + energy from flash, SPI, pins, sampler state
    multicore_launch_core1(core1_main);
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

        // --- windows from core 1, flags, energy, LEDs, flash ---------------
        ac_poll();
    }
}
