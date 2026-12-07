// Modbus RTU slave over RS485 - see modbus_rtu.h.
//
// Bytes move between the PIO state machines and two buffers in the PIO
// interrupt, so the main loop can be busy for a while (USB, SPI) without
// losing bytes or stretching a reply.  A frame ends after 3.5 character
// times of silence (at least 1.75 ms, as the Modbus spec says above 19200).

#include "modbus_rtu.h"

#include <string.h>

#include "hardware/clocks.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include "rs485_uart.pio.h"

#define MB_PIO pio0
#define MB_PIO_IRQ PIO0_IRQ_0
#define MB_MAX_FRAME 256

// ---- settings kept in the last 4 kB sector of the Pico's flash ------------
#define CFG_OFFSET (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)
#define CFG_MAGIC 0x4D425254u   // "MBRT"

typedef struct {
    uint32_t magic;
    uint32_t address;
    uint32_t baud;
    uint32_t check;             // magic ^ address ^ baud ^ 0xFFFFFFFF
} mb_cfg_t;

static const uint32_t BAUDS[] = {1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200};

static uint8_t address = MB_DEFAULT_ADDRESS;
static uint32_t baud = MB_DEFAULT_BAUD;
static uint32_t pending_baud;   // set by mb_configure, applied once the TX side is idle
static uint16_t version, board_id;
static uint32_t frames_ok, frames_bad_crc;

void mb_set_board_id(uint16_t board) { board_id = board; }

static uint tx_sm, rx_sm, tx_offset, rx_offset, de_pin;
static uint32_t t35_us;

// filled by the PIO interrupt
static volatile uint8_t rx_buf[MB_MAX_FRAME];
static volatile uint32_t rx_len;
static volatile bool rx_overflow;
static volatile uint32_t rx_last_us;
static volatile uint8_t tx_buf[MB_MAX_FRAME];
static volatile uint32_t tx_len, tx_pos;

static bool baud_ok(uint32_t b) {
    for (unsigned i = 0; i < sizeof BAUDS / sizeof BAUDS[0]; i++)
        if (BAUDS[i] == b) return true;
    return false;
}

static void load_config(void) {
    const mb_cfg_t *c = (const mb_cfg_t *)(XIP_BASE + CFG_OFFSET);
    if (c->magic == CFG_MAGIC && c->check == (c->magic ^ c->address ^ c->baud ^ 0xFFFFFFFFu) &&
        c->address >= 1 && c->address <= 247 && baud_ok(c->baud)) {
        address = (uint8_t)c->address;
        baud = c->baud;
    }
}

static void save_config(void) {
    static uint8_t page[FLASH_PAGE_SIZE];
    mb_cfg_t c = {CFG_MAGIC, address, baud, 0};
    c.check = c.magic ^ c.address ^ c.baud ^ 0xFFFFFFFFu;
    const mb_cfg_t *now = (const mb_cfg_t *)(XIP_BASE + CFG_OFFSET);
    if (memcmp(now, &c, sizeof c) == 0) return;      // already there: spare the flash
    memset(page, 0xFF, sizeof page);
    memcpy(page, &c, sizeof c);
    uint32_t irq = save_and_disable_interrupts();     // nothing may run from flash now
    flash_range_erase(CFG_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(CFG_OFFSET, page, FLASH_PAGE_SIZE);
    restore_interrupts(irq);
}

// ---- PIO UART -------------------------------------------------------------
static void set_baud(uint32_t b) {
    float div = (float)clock_get_hz(clk_sys) / (8.0f * (float)b);
    pio_sm_set_clkdiv(MB_PIO, tx_sm, div);
    pio_sm_set_clkdiv(MB_PIO, rx_sm, div);
    pio_sm_clkdiv_restart(MB_PIO, tx_sm);
    pio_sm_clkdiv_restart(MB_PIO, rx_sm);
    // 3.5 characters of 11 bits; never less than 1.75 ms
    t35_us = 38500000u / b;
    if (t35_us < 1750u) t35_us = 1750u;
}

static void __isr mb_pio_isr(void) {
    while (!pio_sm_is_rx_fifo_empty(MB_PIO, rx_sm)) {
        uint8_t b = (uint8_t)(pio_sm_get(MB_PIO, rx_sm) >> 24);
        if (rx_len < MB_MAX_FRAME) rx_buf[rx_len++] = b;
        else rx_overflow = true;
        rx_last_us = time_us_32();
    }
    while (tx_pos < tx_len && !pio_sm_is_tx_fifo_full(MB_PIO, tx_sm))
        pio_sm_put(MB_PIO, tx_sm, tx_buf[tx_pos++]);
    if (tx_pos >= tx_len)
        pio_set_irq0_source_enabled(MB_PIO, (enum pio_interrupt_source)(pis_sm0_tx_fifo_not_full + tx_sm), false);
}

static bool tx_busy(void) {
    return tx_pos < tx_len || !pio_sm_is_tx_fifo_empty(MB_PIO, tx_sm) || gpio_get(de_pin);
}

static uint16_t crc16(const uint8_t *p, size_t n) {
    uint16_t crc = 0xFFFF;
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
    return crc;
}

static void send(const uint8_t *p, size_t n) {
    uint16_t crc = crc16(p, n);
    uint32_t irq = save_and_disable_interrupts();
    for (size_t i = 0; i < n; i++) tx_buf[i] = p[i];
    tx_buf[n] = (uint8_t)crc;            // CRC goes low byte first
    tx_buf[n + 1] = (uint8_t)(crc >> 8);
    tx_pos = 0;
    tx_len = (uint32_t)n + 2;
    restore_interrupts(irq);
    pio_set_irq0_source_enabled(MB_PIO, (enum pio_interrupt_source)(pis_sm0_tx_fifo_not_full + tx_sm), true);
}

void mb_init(unsigned tx, unsigned rx, unsigned de, uint16_t fw_version) {
    version = fw_version;
    de_pin = de;
    load_config();

    tx_sm = (uint)pio_claim_unused_sm(MB_PIO, true);
    rx_sm = (uint)pio_claim_unused_sm(MB_PIO, true);
    tx_offset = pio_add_program(MB_PIO, &rs485_tx_program);
    rx_offset = pio_add_program(MB_PIO, &rs485_rx_program);

    // transmit: line idle high, driver off (receive) before the pins go to the PIO
    pio_sm_set_pins_with_mask(MB_PIO, tx_sm, 1u << tx, (1u << tx) | (1u << de));
    pio_sm_set_pindirs_with_mask(MB_PIO, tx_sm, (1u << tx) | (1u << de), (1u << tx) | (1u << de));
    pio_gpio_init(MB_PIO, tx);
    pio_gpio_init(MB_PIO, de);
    pio_sm_config c = rs485_tx_program_get_default_config(tx_offset);
    sm_config_set_out_shift(&c, true, false, 32);     // LSB first, no autopull
    sm_config_set_out_pins(&c, tx, 1);
    sm_config_set_sideset_pins(&c, tx);
    sm_config_set_set_pins(&c, de, 1);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_mov_status(&c, STATUS_TX_LESSTHAN, 1);
    pio_sm_init(MB_PIO, tx_sm, tx_offset, &c);

    // receive (the RS485 module's 10k pulls RO up while the transceiver's receiver is off; so does this)
    pio_sm_set_consecutive_pindirs(MB_PIO, rx_sm, rx, 1, false);
    pio_gpio_init(MB_PIO, rx);
    gpio_pull_up(rx);
    c = rs485_rx_program_get_default_config(rx_offset);
    sm_config_set_in_pins(&c, rx);
    sm_config_set_jmp_pin(&c, rx);
    sm_config_set_in_shift(&c, true, false, 32);      // LSB first, no autopush
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
    pio_sm_init(MB_PIO, rx_sm, rx_offset, &c);

    set_baud(baud);
    irq_set_exclusive_handler(MB_PIO_IRQ, mb_pio_isr);
    irq_set_enabled(MB_PIO_IRQ, true);
    pio_set_irq0_source_enabled(MB_PIO, (enum pio_interrupt_source)(pis_sm0_rx_fifo_not_empty + rx_sm), true);
    pio_sm_set_enabled(MB_PIO, tx_sm, true);
    pio_sm_set_enabled(MB_PIO, rx_sm, true);
}

uint8_t mb_address(void) { return address; }
uint32_t mb_baud(void) { return pending_baud ? pending_baud : baud; }
uint32_t mb_frames_ok(void) { return frames_ok; }
uint32_t mb_frames_bad_crc(void) { return frames_bad_crc; }

bool mb_configure(uint8_t a, uint32_t b) {
    if (a < 1 || a > 247 || !baud_ok(b)) return false;
    address = a;
    uint32_t old = mb_baud();
    baud = b;
    save_config();
    if (b != old) pending_baud = b;
    return true;
}

// ---- data model: board items first, then the shared registers at 100+ ----
static bool reg_exists(uint8_t table, uint16_t a) {
    if (a < mb_count(table)) return true;
    if (table == MB_HOLDING) return a == 100 || a == 101;
    if (table == MB_INPUT) return a >= 100 && a <= 103;
    return false;
}

static bool range_ok(uint8_t table, uint16_t start, uint16_t n) {
    for (uint32_t a = start; a < (uint32_t)start + n; a++)
        if (a > 0xFFFF || !reg_exists(table, (uint16_t)a)) return false;
    return true;
}

static uint16_t reg_read(uint8_t table, uint16_t a) {
    if (a < mb_count(table)) return mb_get_reg(table, a);
    if (table == MB_HOLDING) return a == 100 ? address : (uint16_t)(mb_baud() / 100u);
    switch (a) {
    case 100: return version;
    case 103: return board_id;
    case 101: return (uint16_t)frames_ok;
    default: return (uint16_t)frames_bad_crc;
    }
}

static uint8_t reg_write(uint16_t a, uint16_t v) {
    if (a < mb_count(MB_HOLDING)) return mb_set_reg(a, v);
    if (a == 100) return (v <= 0xFF && mb_configure((uint8_t)v, mb_baud())) ? 0 : MB_EX_VALUE;
    return mb_configure(address, (uint32_t)v * 100u) ? 0 : MB_EX_VALUE;
}

static uint16_t be16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

// Handle one complete frame (address .. CRC).
static void handle_frame(const uint8_t *f, size_t n) {
    if (n < 4) return;
    if (crc16(f, n) != 0) {                 // CRC over the whole frame incl. its CRC = 0
        frames_bad_crc++;
        return;
    }
    bool broadcast = f[0] == 0;
    if (f[0] != address && !broadcast) return;
    frames_ok++;
    mb_on_request();

    const uint8_t *p = f + 1;               // PDU: function code + data
    size_t pn = n - 3;
    uint8_t fc = p[0];
    static uint8_t out[MB_MAX_FRAME];
    size_t on = 0;
    uint8_t ex = 0;
    out[on++] = address;
    out[on++] = fc;

    switch (fc) {
    case 1:                                 // read coils
    case 2: {                               // read discrete inputs
        uint8_t table = fc == 1 ? MB_COILS : MB_DISCRETE;
        if (pn != 5) { ex = MB_EX_VALUE; break; }
        uint16_t start = be16(p + 1), cnt = be16(p + 3);
        if (cnt < 1 || cnt > 2000) { ex = MB_EX_VALUE; break; }
        if ((uint32_t)start + cnt > mb_count(table)) { ex = MB_EX_ADDRESS; break; }
        uint8_t nb = (uint8_t)((cnt + 7) / 8);
        out[on++] = nb;
        memset(out + on, 0, nb);
        for (uint16_t i = 0; i < cnt; i++)
            if (mb_get_bit(table, (uint16_t)(start + i))) out[on + i / 8] |= (uint8_t)(1u << (i % 8));
        on += nb;
        break;
    }
    case 3:                                 // read holding registers
    case 4: {                               // read input registers
        uint8_t table = fc == 3 ? MB_HOLDING : MB_INPUT;
        if (pn != 5) { ex = MB_EX_VALUE; break; }
        uint16_t start = be16(p + 1), cnt = be16(p + 3);
        if (cnt < 1 || cnt > 125) { ex = MB_EX_VALUE; break; }
        if (!range_ok(table, start, cnt)) { ex = MB_EX_ADDRESS; break; }
        out[on++] = (uint8_t)(cnt * 2);
        for (uint16_t i = 0; i < cnt; i++) {
            uint16_t v = reg_read(table, (uint16_t)(start + i));
            out[on++] = (uint8_t)(v >> 8);
            out[on++] = (uint8_t)v;
        }
        break;
    }
    case 5: {                               // write single coil
        if (pn != 5) { ex = MB_EX_VALUE; break; }
        uint16_t a = be16(p + 1), v = be16(p + 3);
        if (v != 0xFF00 && v != 0x0000) { ex = MB_EX_VALUE; break; }
        if (a >= mb_count(MB_COILS)) { ex = MB_EX_ADDRESS; break; }
        mb_set_coil(a, v == 0xFF00);
        memcpy(out + 1, p, 5);              // reply = echo of the request
        on = 6;
        break;
    }
    case 6: {                               // write single register
        if (pn != 5) { ex = MB_EX_VALUE; break; }
        uint16_t a = be16(p + 1);
        if (!reg_exists(MB_HOLDING, a)) { ex = MB_EX_ADDRESS; break; }
        ex = reg_write(a, be16(p + 3));
        if (!ex) {
            memcpy(out + 1, p, 5);
            on = 6;
        }
        break;
    }
    case 15: {                              // write multiple coils
        if (pn < 6) { ex = MB_EX_VALUE; break; }
        uint16_t start = be16(p + 1), cnt = be16(p + 3);
        uint8_t nb = p[5];
        if (cnt < 1 || cnt > 1968 || nb != (cnt + 7) / 8 || pn != 6u + nb) { ex = MB_EX_VALUE; break; }
        if ((uint32_t)start + cnt > mb_count(MB_COILS)) { ex = MB_EX_ADDRESS; break; }
        for (uint16_t i = 0; i < cnt; i++)
            mb_set_coil((uint16_t)(start + i), (p[6 + i / 8] >> (i % 8)) & 1u);
        memcpy(out + 1, p, 5);              // reply: function, start, count
        on = 6;
        break;
    }
    case 16: {                              // write multiple registers
        if (pn < 6) { ex = MB_EX_VALUE; break; }
        uint16_t start = be16(p + 1), cnt = be16(p + 3);
        uint8_t nb = p[5];
        if (cnt < 1 || cnt > 123 || nb != cnt * 2 || pn != 6u + nb) { ex = MB_EX_VALUE; break; }
        if (!range_ok(MB_HOLDING, start, cnt)) { ex = MB_EX_ADDRESS; break; }
        // All or nothing: a value refused part-way through the block puts back
        // the registers already written (last first, so each step returns to a
        // state that was accepted before), then answers with the exception.
        static uint16_t was[123];
        uint16_t done = 0;
        for (; done < cnt && !ex; done++) {
            uint16_t a = (uint16_t)(start + done);
            was[done] = reg_read(MB_HOLDING, a);
            ex = reg_write(a, be16(p + 6 + 2 * done));
        }
        if (ex)
            for (uint16_t i = (uint16_t)(done - 1); i-- > 0;)   // the refused one changed nothing
                (void)reg_write((uint16_t)(start + i), was[i]);
        if (!ex) {
            memcpy(out + 1, p, 5);
            on = 6;
        }
        break;
    }
    default:
        ex = MB_EX_FUNCTION;
        break;
    }

    if (broadcast) return;                  // never answer a broadcast
    if (ex) {
        out[1] = (uint8_t)(fc | 0x80);
        out[2] = ex;
        on = 3;
    }
    send(out, on);
}

void mb_poll(void) {
    static uint8_t frame[MB_MAX_FRAME];
    size_t n = 0;
    bool overflow = false;
    uint32_t irq = save_and_disable_interrupts();
    if (rx_len && (uint32_t)(time_us_32() - rx_last_us) >= t35_us) {
        n = rx_len;
        for (size_t i = 0; i < n; i++) frame[i] = rx_buf[i];
        overflow = rx_overflow;
        rx_len = 0;
        rx_overflow = false;
    }
    restore_interrupts(irq);
    if (n && !overflow && !tx_busy()) handle_frame(frame, n);

    if (pending_baud && !tx_busy()) {
        set_baud(pending_baud);
        pending_baud = 0;
    }
}
