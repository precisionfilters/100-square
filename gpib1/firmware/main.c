// gpib1 firmware: GPIB (IEEE-488) to Ethernet SCPI bridge on a W5500-EVB-Pico2.
//
//   TCP 5025  raw SCPI: one command per line, replies end in LF
//   TCP 5024  telnet: the same, with a "SCPI> " prompt and bridge errors printed
//   USB       console: settings (static IP, instrument address, mode,
//             timeout), "> <command>" to talk to the instrument, "help"
//
// The bridge finds the one instrument on the bus by itself (gpib_find, then
// *IDN? or ID?). A 3458A gets SCPI translated (t3458.c); anything else gets
// the line as it is, with the reply read when the line has a '?'.
//
// Pins (gpib1 DESIGN.md): GP0-7 REN IFC NDAC NRFD DAV EOI ATN SRQ (RN2 470R
// to U3, RN3 10k pull-ups), GP8-15 DIO1-8 (RN1 470R to U2), GP22 TE (U2 and
// U3, R1 2k2 pull-down), GP16-21 W5500 (module), GP25 STATUS LED (module),
// GP26 TX LED, GP27 RX LED, GP28 +5V sense (10k/10k).
#include <stdio.h>
#include <string.h>

#include "bridge.h"
#include "gpib.h"
#include "gpib_hal.h"
#include "hardware/adc.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "pico/stdlib.h"
#include "pico/unique_id.h"
#include "settings.h"
#include "socket.h"
#include "wizchip_conf.h"

#define PIN_DIO1 8
#define DIO_MASK (0xFFu << PIN_DIO1)
#define CTL_MASK 0xFFu
#define PIN_W_MISO 16
#define PIN_W_CS 17
#define PIN_W_SCK 18
#define PIN_W_MOSI 19
#define PIN_W_RST 20
#define PIN_TE 22
#define PIN_LED 25
#define PIN_TX 26
#define PIN_RX 27
#define PIN_5V 28   // ADC2
#define ADC_5V 2

#define SET_OFFSET (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)

static struct settings S;
static uint8_t mac[6];
static uint32_t tx_until, rx_until;   // activity LED off times (ms)
static bool five_ok = true;

// ---- the GPIB pins (gpib_hal.h) ------------------------------------------------------
void hal_te(bool talk) {
    gpio_put(PIN_TE, talk);
    busy_wait_us_32(1);   // the transceivers turn round in tens of ns
}
void hal_assert(int line, bool on) { gpio_set_dir((uint)line, on); }   // output latch is 0
bool hal_read(int line) { return !gpio_get((uint)line); }
void hal_data_out(uint8_t b) {
    gpio_put_masked(DIO_MASK, (uint32_t)(uint8_t)~b << PIN_DIO1);
    gpio_set_dir_out_masked(DIO_MASK);
}
void hal_data_in(void) { gpio_set_dir_in_masked(DIO_MASK); }
uint8_t hal_data_read(void) { return (uint8_t)~(gpio_get_all() >> PIN_DIO1); }
uint32_t hal_us(void) { return time_us_32(); }
void hal_delay_us(uint32_t us) { busy_wait_us_32(us); }
bool hal_idle(void) {
    watchdog_update();   // a long measurement keeps the first byte waiting
    return false;
}
void hal_activity(bool rx) {
    uint32_t t = to_ms_since_boot(get_absolute_time()) + 20;
    if (rx) rx_until = t;
    else tx_until = t;
}

static void pins_init(void) {
    gpio_init_mask(CTL_MASK | DIO_MASK | (1u << PIN_TE) | (1u << PIN_LED) | (1u << PIN_TX) | (1u << PIN_RX));
    for (uint p = 0; p < 16; p++) {
        gpio_disable_pulls(p);   // RN3 pulls the control lines up; the transceivers drive DIO
        gpio_put(p, 0);          // control lines: output = asserted (low)
    }
    gpio_set_dir_in_masked(CTL_MASK | DIO_MASK);
    gpio_disable_pulls(PIN_TE);   // R1 2k2 holds TE low until we drive it
    gpio_put(PIN_TE, 0);
    gpio_set_dir(PIN_TE, GPIO_OUT);
    gpio_set_dir_out_masked((1u << PIN_LED) | (1u << PIN_TX) | (1u << PIN_RX));
    adc_init();
    adc_gpio_init(PIN_5V);
}

// no 5 V: the transceivers are off, so don't drive anything into them
static void pins_safe(void) {
    gpio_set_dir_in_masked(CTL_MASK | DIO_MASK);
    gpio_put(PIN_TE, 0);
}

static float volts_5v(void) {
    adc_select_input(ADC_5V);
    return adc_read() * (3.3f / 4096.0f) * 2.0f;   // 10k/10k divider
}

// ---- settings in flash ---------------------------------------------------------------
static void settings_load(void) {
    const struct settings *f = (const struct settings *)(XIP_BASE + SET_OFFSET);
    if (settings_valid(f)) S = *f;
    else settings_default(&S);
}

static void settings_save(void) {
    static uint8_t page[FLASH_PAGE_SIZE];
    memset(page, 0xFF, sizeof page);
    settings_seal(&S);
    memcpy(page, &S, sizeof S);
    watchdog_update();
    uint32_t irq = save_and_disable_interrupts();   // nothing may run from flash now
    flash_range_erase(SET_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(SET_OFFSET, page, FLASH_PAGE_SIZE);
    restore_interrupts(irq);
    watchdog_update();
}

// ---- W5500 ----------------------------------------------------------------------------
static void w_cs_sel(void) { gpio_put(PIN_W_CS, 0); }
static void w_cs_desel(void) { gpio_put(PIN_W_CS, 1); }
static uint8_t w_rb(void) {
    uint8_t b;
    spi_read_blocking(spi0, 0xFF, &b, 1);
    return b;
}
static void w_wb(uint8_t b) { spi_write_blocking(spi0, &b, 1); }
static void w_rbuf(uint8_t *p, uint16_t n) { spi_read_blocking(spi0, 0xFF, p, n); }
static void w_wbuf(uint8_t *p, uint16_t n) { spi_write_blocking(spi0, p, n); }

static bool w5500_ok;

static void net_apply(void) {
    wiz_NetInfo ni;
    memset(&ni, 0, sizeof ni);
    memcpy(ni.mac, mac, 6);
    memcpy(ni.ip, S.ip, 4);
    memcpy(ni.sn, S.mask, 4);
    memcpy(ni.gw, S.gw, 4);
    ni.dhcp = NETINFO_STATIC;
    wizchip_setnetinfo(&ni);
}

static void w5500_start(void) {
    spi_init(spi0, 25 * 1000 * 1000);
    gpio_set_function(PIN_W_MISO, GPIO_FUNC_SPI);
    gpio_set_function(PIN_W_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_W_MOSI, GPIO_FUNC_SPI);
    gpio_init(PIN_W_CS);
    gpio_put(PIN_W_CS, 1);
    gpio_set_dir(PIN_W_CS, GPIO_OUT);
    gpio_init(PIN_W_RST);
    gpio_put(PIN_W_RST, 0);
    gpio_set_dir(PIN_W_RST, GPIO_OUT);
    sleep_ms(2);
    gpio_put(PIN_W_RST, 1);
    sleep_ms(50);
    reg_wizchip_cs_cbfunc(w_cs_sel, w_cs_desel);
    reg_wizchip_spi_cbfunc(w_rb, w_wb);
    reg_wizchip_spiburst_cbfunc(w_rbuf, w_wbuf);
    // 8 KB each way for the two server sockets
    uint8_t sz[2][8] = {{8, 8, 0, 0, 0, 0, 0, 0}, {8, 8, 0, 0, 0, 0, 0, 0}};
    w5500_ok = wizchip_init(sz[0], sz[1]) == 0 && getVERSIONR() == 0x04;
    if (w5500_ok) net_apply();
}

// ---- the two TCP servers ----------------------------------------------------------------
struct conn {
    uint8_t sn;
    uint16_t port;
    bool telnet, up;
    struct linebuf lb;
};
static struct conn C[2] = {{0, 5025, false, false, {{0}}}, {1, 5024, true, false, {{0}}}};
static struct conn *cur;   // where bridge output goes
static uint8_t txb[1024];
static size_t txn;

// send() returns SOCK_BUSY (0) without taking the data while the previous
// SEND is still going out, so keep at it until all of txb is taken; give up
// on a socket error (the client went away) or after 10 s (a client that
// stopped reading), feeding the watchdog meanwhile
static void net_flush(void) {
    size_t off = 0;
    absolute_time_t end = make_timeout_time_ms(10000);
    while (cur && off < txn) {
        int32_t r = send(cur->sn, txb + off, (uint16_t)(txn - off));
        if (r > 0) {
            off += (size_t)r;
        } else if (r == SOCK_BUSY && !time_reached(end)) {
            watchdog_update();
        } else {
            break;
        }
    }
    txn = 0;
}

static void net_put(char c) {
    if (txn == sizeof txb) net_flush();
    txb[txn++] = (uint8_t)c;
}

static void net_out(const char *s, size_t n) {
    for (size_t k = 0; k < n; k++) {
        if (s[k] == '\n' && cur && cur->telnet) net_put('\r');
        net_put(s[k]);
    }
}

static void net_str(const char *s) { net_out(s, strlen(s)); }

static const char *const KIND[] = {"no instrument", "SCPI", "HP-IB", "3458A (SCPI translated)"};

static void serve(struct conn *c) {
    static uint8_t rx[512];
    switch (getSn_SR(c->sn)) {
    case SOCK_ESTABLISHED: {
        if (!c->up) {
            c->up = true;
            linebuf_reset(&c->lb);
            if (c->telnet) {
                char b[200];
                snprintf(b, sizeof b, "gpib1 %s: %s at %d %s\n!HELP for the bridge commands\nSCPI> ",
                         BRIDGE_VERSION, KIND[bridge_kind()], bridge_addr(), bridge_idn());
                cur = c;
                net_str(b);
                net_flush();
                cur = NULL;
            }
        }
        uint16_t len = getSn_RX_RSR(c->sn);
        if (!len) break;
        int32_t n = recv(c->sn, rx, len < sizeof rx ? len : sizeof rx);
        for (int32_t k = 0; k < n; k++) {
            if (!linebuf_put(&c->lb, rx[k], c->telnet)) continue;
            cur = c;
            bridge_line(c->lb.buf, net_out, c->telnet);
            if (c->telnet) net_str("SCPI> ");
            net_flush();
            cur = NULL;
        }
        break;
    }
    case SOCK_CLOSE_WAIT:
        disconnect(c->sn);
        c->up = false;
        break;
    case SOCK_CLOSED:
        c->up = false;
        socket(c->sn, Sn_MR_TCP, c->port, SF_TCP_NODELAY);
        break;
    case SOCK_INIT:
        listen(c->sn);
        break;
    default:
        break;
    }
}

// ---- USB console ------------------------------------------------------------------------
static struct linebuf con;

static void con_out(const char *s, size_t n) { fwrite(s, 1, n, stdout); }

static void print_status(void) {
    printf("gpib1 %s  mac %02x:%02x:%02x:%02x:%02x:%02x\n", BRIDGE_VERSION, mac[0], mac[1], mac[2], mac[3],
           mac[4], mac[5]);
    printf("ethernet %s, link %s, ip %u.%u.%u.%u (ports 5025 raw, 5024 telnet)\n",
           w5500_ok ? "ok" : "W5500 NOT ANSWERING", w5500_ok && wizphy_getphylink() == PHY_LINK_ON ? "up" : "down",
           S.ip[0], S.ip[1], S.ip[2], S.ip[3]);
    printf("+5V %.2f V%s\n", volts_5v(), five_ok ? "" : "  LOW: the GPIB transceivers are off");
    printf("instrument: %s at %d %s\n", KIND[bridge_kind()], bridge_addr(), bridge_idn());
}

static const char CON_HELP[] =
    "status                  network, +5V, instrument\n"
    "show                    the settings\n"
    "ip / mask / gw a.b.c.d  static address (save to use it)\n"
    "addr auto | 1-30        instrument address, auto = find it\n"
    "mode auto | scpi | hpib | 3458   what the instrument is, auto = ask it\n"
    "timeout <ms>            bus timeout per byte (a slow reading waits this long)\n"
    "idn <text>              3458A *IDN? reply; idn alone = from the meter\n"
    "defaults                all settings back to the defaults\n"
    "save                    keep the settings in flash and use them\n"
    "find                    look for the instrument again\n"
    "> <command>             send a command to the instrument, e.g. > *IDN?\n"
    "reboot\n";

static void console_line(char *l) {
    while (*l == ' ' || *l == '\t') l++;
    if (!*l) return;
    if (l[0] == '>') {
        bridge_line(l + 1, con_out, true);
        return;
    }
    if (!strcmp(l, "help") || !strcmp(l, "?")) {
        fputs(CON_HELP, stdout);
    } else if (!strcmp(l, "status")) {
        print_status();
    } else if (!strcmp(l, "save")) {
        settings_save();
        if (w5500_ok) net_apply();
        bridge_find();
        printf("saved\n");
    } else if (!strcmp(l, "find")) {
        bridge_find();
        printf("instrument: %s at %d %s\n", KIND[bridge_kind()], bridge_addr(), bridge_idn());
    } else if (!strcmp(l, "reboot")) {
        watchdog_reboot(0, 0, 0);
        for (;;) tight_loop_contents();
    } else {
        static char out[600];
        int r = settings_cmd(&S, l, out, sizeof out);
        if (r == SET_NOT) printf("ERR unknown command; help lists them\n");
        else printf("%s%s", out, r == SET_SHOW ? "" : "\n");
    }
}

static void console_poll(void) {
    for (int k = 0; k < 64; k++) {
        int c = getchar_timeout_us(0);
        if (c < 0) return;
        if (c == '\b' || c == 0x7F) {
            if (con.n) {
                con.n--;
                fputs("\b \b", stdout);
            }
            continue;
        }
        if (c == '\r' || (c == '\n' && !con.cr)) putchar('\n');   // echo for a terminal
        else if (c != '\n') putchar(c);
        if (linebuf_put(&con, (uint8_t)c, false)) console_line(con.buf);
    }
}

// ---- LEDs ------------------------------------------------------------------------------
static void leds(uint32_t now, bool link) {
    if (!five_ok) {   // no +5V: TX and RX take turns at 2 Hz
        bool ph = (now / 250) & 1;
        gpio_put(PIN_TX, ph);
        gpio_put(PIN_RX, !ph);
    } else {
        gpio_put(PIN_TX, (int32_t)(tx_until - now) > 0);
        gpio_put(PIN_RX, (int32_t)(rx_until - now) > 0);
    }
    // STATUS: fast blink = no Ethernet link, slow blink = no instrument, on = ready
    bool on = !link ? (now / 125) & 1 : bridge_kind() == DEV_NONE ? (now / 500) & 1 : true;
    gpio_put(PIN_LED, on);
}

int main(void) {
    stdio_init_all();
    pins_init();
    settings_load();
    pico_unique_board_id_t id;
    pico_get_unique_board_id(&id);
    mac[0] = 0x02;   // locally administered, from the chip's unique id
    memcpy(mac + 1, id.id + PICO_UNIQUE_BOARD_ID_SIZE_BYTES - 5, 5);
    watchdog_enable(3000, true);
    bridge_init(&S);
    five_ok = volts_5v() > 4.5f;
    bridge_power(five_ok);
    if (five_ok) gpib_init();
    else pins_safe();
    w5500_start();
    if (five_ok) bridge_find();
    linebuf_reset(&con);

    uint32_t t_check = 0, t_find = 0;
    bool link = false;
    for (;;) {
        watchdog_update();
        uint32_t now = to_ms_since_boot(get_absolute_time());
        console_poll();
        if (w5500_ok) {
            serve(&C[0]);
            serve(&C[1]);
        }
        if (now - t_check >= 250) {
            t_check = now;
            link = w5500_ok && wizphy_getphylink() == PHY_LINK_ON;
            bool ok = volts_5v() > 4.5f;
            if (ok != five_ok) {
                five_ok = ok;
                bridge_power(ok);
                if (ok) {
                    gpib_init();
                    bridge_find();
                } else {
                    pins_safe();
                }
            }
        }
        // nothing found yet: look again every 5 s (the instrument may be switched on later)
        if (five_ok && bridge_kind() == DEV_NONE && now - t_find >= 5000) {
            t_find = now;
            bridge_find();
        }
        leds(now, link);
    }
}
