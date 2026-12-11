// ipfind1 firmware: Chassis IP Finder on a W5500-EVB-Pico2.
//
// Listens on the Ethernet port (W5500 socket 0 in MACRAW mode, MAC filter and
// multicast blocking off, own IP 0.0.0.0, nothing ever sent) and shows what
// the chassis says about itself on the 20x4 display (sniff.c reads the frames,
// pages.c draws the screens).
//
//   CAPTURE (GP14)   clear everything and listen again
//   NEXT (GP15)      next page; held 1 s: backlight on / off
//   link up again after 1 s or more down (re-plug, chassis rebooted): clear
//   USB serial       status, hosts, clear, dump (frames as a text2pcap hex
//                    dump), help
//
// Pins (ipfind1 DESIGN.md section 5): GP2-5 LCD D7-D4, GP6 E, GP7 RS (R/W to
// GND: write only), GP10 backlight (Q2 base divider), GP14 / GP15 buttons
// (10k pull-ups, 100n), GP26 CHG_STAT (U2 STAT through R4 22k; ADC0),
// GP16-21 W5500, GP24 VBUS sense, GP25 module LED, GP29 VSYS / 3 (ADC3).
#include <stdio.h>
#include <string.h>

#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "hardware/watchdog.h"
#include "pages.h"
#include "pico/stdlib.h"
#include "pico/unique_id.h"
#include "sniff.h"
#include "socket.h"
#include "wizchip_conf.h"

#define FW_VERSION "0.1"

#define LCD_RS 7
#define LCD_E 6
static const uint LCD_DATA[4] = {5, 4, 3, 2};   // D4, D5, D6, D7
#define PIN_BL 10
#define PIN_CAP 14
#define PIN_NEXT 15
#define PIN_W_MISO 16
#define PIN_W_CS 17
#define PIN_W_SCK 18
#define PIN_W_MOSI 19
#define PIN_W_RST 20
#define PIN_VBUS 24
#define PIN_LED 25
#define PIN_CHG 26   // ADC0
#define ADC_CHG 0
#define PIN_VSYS 29  // ADC3
#define ADC_VSYS 3

static struct sniff S;
static uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

// ---- LCD (ui2's non-blocking driver, 20x4 only) ------------------------------------------
#define LCD_CHARS (PAGE_COLS * PAGE_ROWS)
#define LCD_CMD_US 60   // 37 us at 270 kHz; 53 us at a slow 190 kHz oscillator
static const uint8_t ROW_ADDR[PAGE_ROWS] = {0x00, 0x40, 0x14, 0x54};
static const struct {
    uint8_t val;
    bool nibble;
    uint16_t wait_us;
} LCD_INIT[] = {
    {0x3, true, 4500}, {0x3, true, 200}, {0x3, true, 200},   // 8-bit, three times: from any state
    {0x2, true, 200},                                         // 4-bit
    {0x28, false, LCD_CMD_US},                                // 4-bit, 2 lines, 5x8
    {0x0C, false, LCD_CMD_US},                                // display on, no cursor
    {0x06, false, LCD_CMD_US},                                // increment, no shift
    {0x01, false, 2500},                                      // clear
};
#define LCD_INIT_STEPS 8
#define LCD_RESYNC_STEPS 7   // the same without the clear
#define LCD_RESYNC_MS 5000   // redo the set-up now and then: a glitch can't stick

static struct {
    uint8_t step, last_step;
    uint32_t ready_us;
    int16_t shown[LCD_CHARS];   // what it shows; -1 = not known
    int16_t addr;               // its address counter; -1 = not known
    uint8_t scan;
} lcd;
static uint8_t text[LCD_CHARS];

static void lcd_nibble(bool rs, uint8_t v) {
    gpio_put(LCD_RS, rs);
    for (int i = 0; i < 4; i++) gpio_put(LCD_DATA[i], (v >> i) & 1u);
    busy_wait_us(1);
    gpio_put(LCD_E, 1);
    busy_wait_us(1);
    gpio_put(LCD_E, 0);   // latched on this falling edge
    busy_wait_us(1);
}

static void lcd_byte(bool rs, uint8_t v) {
    lcd_nibble(rs, (uint8_t)(v >> 4));
    lcd_nibble(rs, (uint8_t)(v & 0x0F));
}

static void lcd_begin(uint8_t steps, uint32_t delay_us) {
    lcd.step = 0;
    lcd.last_step = steps;
    lcd.ready_us = time_us_32() + delay_us;
}

static int16_t lcd_next_addr(int16_t a) {   // 2-line mode: 00-27, 40-67
    if (a == 0x27) return 0x40;
    if (a == 0x67) return 0x00;
    return (int16_t)(a + 1);
}

// at most one step, init byte or character, and only if the display is ready
static void lcd_service(void) {
    if ((int32_t)(time_us_32() - lcd.ready_us) < 0) return;
    if (lcd.step < lcd.last_step) {
        uint8_t v = LCD_INIT[lcd.step].val;
        if (LCD_INIT[lcd.step].nibble) lcd_nibble(false, v);
        else lcd_byte(false, v);
        lcd.ready_us = time_us_32() + LCD_INIT[lcd.step].wait_us;
        if (++lcd.step == lcd.last_step) {
            bool cleared = lcd.last_step == LCD_INIT_STEPS;
            for (int i = 0; i < LCD_CHARS; i++) lcd.shown[i] = cleared ? ' ' : -1;
            lcd.addr = cleared ? 0 : -1;
        }
        return;
    }
    for (int k = 0; k < LCD_CHARS; k++) {
        int i = (lcd.scan + k) % LCD_CHARS, r = i / PAGE_COLS, c = i % PAGE_COLS;
        uint8_t want = text[i] < 0x20 || text[i] > 0x7E ? ' ' : text[i];
        if (lcd.shown[i] == want) continue;
        int16_t a = (int16_t)(ROW_ADDR[r] + c);
        if (lcd.addr != a) {
            lcd_byte(false, (uint8_t)(0x80 | a));
            lcd.addr = a;
            lcd.scan = (uint8_t)i;
        } else {
            lcd_byte(true, want);
            lcd.shown[i] = want;
            lcd.addr = lcd_next_addr(a);
            lcd.scan = (uint8_t)((i + 1) % LCD_CHARS);
        }
        lcd.ready_us = time_us_32() + LCD_CMD_US;
        return;
    }
}

// ---- power: VSYS, USB, charger status ------------------------------------------------------
static float adc_volts(uint ch) {
    adc_select_input(ch);
    uint32_t sum = 0;
    for (int i = 0; i < 8; i++) sum += adc_read();
    return (float)sum / 8.0f * (3.3f / 4096.0f);
}

// U2 STAT reaches GP26 through R4 22k: low = charging, high (VBUS) = charged,
// open = shutdown / no cell. Read on the ADC, first with the pin's pull-up,
// then its pull-down (50-80k):
//   charging  STAT sinks D2's 3 mA at about 0.3 V: the pull-up only lifts the
//             pin to 0.95-1.25 V                                -> up < 1.8 V
//   charged   STAT drives 5 V through 22k: the pin sits at the clamp, the ADC
//             reads full scale (3.3 V) even against the pull-down -> dn > 3.1 V
//   open      D2 still leaks VBUS -> R3 -> D2 -> R4 into the pin: 30-50 uA,
//             2.3-2.9 V against the pull-down                   -> dn < 3.1 V
// `status` on the USB console prints both readings, to check on the bench.
static float chg_up, chg_dn;
static enum chg read_chg(bool usb) {
    if (!usb) return CHG_NONE;   // U2 is fed from VBUS: off
    gpio_set_pulls(PIN_CHG, true, false);
    busy_wait_us(300);
    chg_up = adc_volts(ADC_CHG);
    gpio_set_pulls(PIN_CHG, false, true);
    busy_wait_us(300);
    chg_dn = adc_volts(ADC_CHG);
    gpio_disable_pulls(PIN_CHG);
    if (chg_up < 1.8f) return CHG_CHARGING;
    if (chg_dn > 3.1f) return CHG_DONE;
    return CHG_NO_CELL;
}

// ---- W5500 in MACRAW ------------------------------------------------------------------------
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

static void raw_open(void) {
    close(0);
    // flags 0: MAC filter off (every frame on the wire), broadcast, multicast and IPv6 all let in
    socket(0, Sn_MR_MACRAW, 0, 0);
    uint8_t nb = SOCK_IO_NONBLOCK;
    ctlsocket(0, CS_SET_IOMODE, &nb);
}

static void w5500_start(const uint8_t mac[6]) {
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
    // all 16 KB of receive buffer to socket 0; it never transmits
    uint8_t tx[8] = {2, 0, 0, 0, 0, 0, 0, 0}, rx[8] = {16, 0, 0, 0, 0, 0, 0, 0};
    w5500_ok = wizchip_init(tx, rx) == 0 && getVERSIONR() == 0x04;
    if (!w5500_ok) return;
    wiz_NetInfo ni;
    memset(&ni, 0, sizeof ni);   // IP, mask, gateway 0.0.0.0: it answers nothing
    memcpy(ni.mac, mac, 6);
    ni.dhcp = NETINFO_STATIC;
    wizchip_setnetinfo(&ni);
    raw_open();
}

// ---- USB console --------------------------------------------------------------------------
static bool dump;

static void dump_frame(const uint8_t *f, size_t n) {   // text2pcap's hex dump format
    for (size_t o = 0; o < n; o += 16) {
        printf("%06zx ", o);
        for (size_t i = o; i < n && i < o + 16; i++) printf(" %02x", f[i]);
        putchar('\n');
    }
    putchar('\n');
}

static void print_hosts(void) {
    printf("%lu frames, %d hosts (%lu frames from hosts that didn't fit), %lu bad\n",
           (unsigned long)S.frames, S.n, (unsigned long)S.dropped_hosts, (unsigned long)S.bad);
    for (int i = 0; i < S.n; i++) {
        const struct host *h = &S.h[i];
        const uint8_t *m = h->mac;
        printf("%d  %02x:%02x:%02x:%02x:%02x:%02x%s  %lu frames  name \"%s\"", i, m[0], m[1], m[2], m[3], m[4],
               m[5], sniff_is_pi(m) ? " (Raspberry Pi)" : "", (unsigned long)h->frames, h->name);
        if (h->vlan) printf("  vlan %u", h->vlan);
        putchar('\n');
        for (int k = 0; k < SRC_N; k++)
            if (h->has[k])
                printf("   %-4s %u.%u.%u.%u\n", SRC_TAG[k], h->ip[k][0], h->ip[k][1], h->ip[k][2], h->ip[k][3]);
        if (h->has_mask) printf("   mask %u.%u.%u.%u\n", h->mask[0], h->mask[1], h->mask[2], h->mask[3]);
        if (h->has_router) printf("   router %u.%u.%u.%u\n", h->router[0], h->router[1], h->router[2], h->router[3]);
        for (int g = 0; g < SNIFF_GWC; g++)
            if (h->gwc_n[g])
                printf("   asks for %u.%u.%u.%u x%u\n", h->gwc_ip[g][0], h->gwc_ip[g][1], h->gwc_ip[g][2],
                       h->gwc_ip[g][3], h->gwc_n[g]);
    }
}

static char con[64];
static size_t con_n;
static uint32_t t_clear;
static int page;

static void clear_capture(void) {
    sniff_reset(&S);
    t_clear = now_ms();
    page = 0;
}

static void console_line(char *l) {
    if (!strcmp(l, "hosts")) print_hosts();
    else if (!strcmp(l, "clear")) {
        clear_capture();
        printf("cleared\n");
    } else if (!strcmp(l, "dump")) {
        dump = !dump;
        printf("dump %s%s\n", dump ? "on" : "off",
               dump ? ": every frame as hex (text2pcap file.txt out.pcap); dump again to stop" : "");
    } else if (!strcmp(l, "status")) {
        uint8_t phy = w5500_ok ? getPHYCFGR() : 0;
        printf("ipfind1 %s  W5500 %s  link %s%s\n", FW_VERSION, w5500_ok ? "ok" : "NOT ANSWERING",
               phy & PHYCFGR_LNK_ON ? "up" : "down", phy & PHYCFGR_LNK_ON ? (phy & PHYCFGR_SPD_100 ? " 100M" : " 10M") : "");
        printf("VSYS %.2f V, USB %s, CHG_STAT %.2f V (pull-up) %.2f V (pull-down)\n",
               (double)(adc_volts(ADC_VSYS) * 3.0f), gpio_get(PIN_VBUS) ? "yes" : "no", (double)chg_up,
               (double)chg_dn);
    } else if (*l) {
        printf("status  link, power\nhosts   everything heard, per host\nclear   start again (= CAPTURE)\n"
               "dump    print every frame as hex, on / off\n");
    }
}

static void console_poll(void) {
    for (int k = 0; k < 64; k++) {
        int c = getchar_timeout_us(0);
        if (c < 0) return;
        if (c == '\r' || c == '\n') {
            if (!con_n && c == '\n') continue;
            putchar('\n');
            con[con_n] = 0;
            console_line(con);
            con_n = 0;
        } else if ((c == '\b' || c == 0x7F) && con_n) {
            con_n--;
            fputs("\b \b", stdout);
        } else if (c >= 0x20 && c < 0x7F && con_n < sizeof con - 1) {
            con[con_n++] = (char)c;
            putchar(c);
        }
    }
}

// ---- buttons --------------------------------------------------------------------------------
struct button {
    uint pin;
    bool down;          // debounced
    uint32_t t_change;  // raw level last changed
    uint32_t t_down;
    bool raw, held;     // held: the long press already acted
};
static struct button B_CAP = {PIN_CAP, false, 0, 0, false, false}, B_NEXT = {PIN_NEXT, false, 0, 0, false, false};
enum { EV_NONE, EV_PRESS, EV_HOLD };

// EV_PRESS on release of a short press, EV_HOLD once a press passes 1 s
static int button_poll(struct button *b, uint32_t now) {
    bool raw = !gpio_get(b->pin);   // low = pressed
    if (raw != b->raw) {
        b->raw = raw;
        b->t_change = now;
    }
    if (now - b->t_change < 30 || raw == b->down) {   // 30 ms debounce
        if (b->down && !b->held && now - b->t_down >= 1000) {
            b->held = true;
            return EV_HOLD;
        }
        return EV_NONE;
    }
    b->down = raw;
    if (raw) {
        b->t_down = now;
        b->held = false;
        return EV_NONE;
    }
    return b->held ? EV_NONE : EV_PRESS;
}

// ---- main ------------------------------------------------------------------------------------
int main(void) {
    stdio_init_all();
    uint32_t outs = (1u << LCD_RS) | (1u << LCD_E) | (1u << PIN_BL) | (1u << PIN_LED);
    for (int i = 0; i < 4; i++) outs |= 1u << LCD_DATA[i];
    gpio_init_mask(outs | (1u << PIN_CAP) | (1u << PIN_NEXT) | (1u << PIN_VBUS));
    gpio_set_dir_out_masked(outs);
    gpio_put(PIN_BL, 1);
    gpio_disable_pulls(PIN_CAP);   // R9 / R10 pull them up
    gpio_disable_pulls(PIN_NEXT);
    gpio_disable_pulls(PIN_VBUS);
    adc_init();
    adc_gpio_init(PIN_CHG);
    adc_gpio_init(PIN_VSYS);

    pico_unique_board_id_t id;
    pico_get_unique_board_id(&id);
    uint8_t mac[6] = {0x02};   // locally administered; it never sends, but the W5500 wants one
    memcpy(mac + 1, id.id + PICO_UNIQUE_BOARD_ID_SIZE_BYTES - 5, 5);

    for (int i = 0; i < LCD_CHARS; i++) lcd.shown[i] = -1;
    lcd.addr = -1;
    lcd_begin(LCD_INIT_STEPS, 50000);   // > 40 ms after power-up
    memset(text, ' ', sizeof text);
    watchdog_enable(3000, true);
    w5500_start(mac);
    clear_capture();

    static uint8_t frame[1536];
    bool link = false, link_100 = false, bl = true, usb = false;
    float vsys = 0;
    enum chg chg = CHG_NONE;
    uint32_t t_link = 0, t_power = 0, t_draw = 0, t_resync = now_ms(), t_down = 0, led_until = 0;
    for (;;) {
        watchdog_update();
        uint32_t now = now_ms();
        console_poll();

        // frames: up to 8 per pass, so the buttons and display keep up with a busy link
        for (int k = 0; w5500_ok && k < 8 && getSn_RX_RSR(0) > 0; k++) {
            uint8_t addr[4];
            uint16_t port;
            int32_t n = recvfrom(0, frame, sizeof frame, addr, &port);
            if (n <= 0) {   // an oversize frame closes the socket (SOCKFATAL_PACKLEN)
                raw_open();
                break;
            }
            sniff_frame(&S, frame, (size_t)n, now);
            if (dump) dump_frame(frame, (size_t)n);
            led_until = now + 30;
        }
        if (w5500_ok && getSn_SR(0) != SOCK_MACRAW) raw_open();
        gpio_put(PIN_LED, (int32_t)(led_until - now) > 0);

        if (now - t_link >= 100) {
            t_link = now;
            uint8_t phy = w5500_ok ? getPHYCFGR() : 0;
            bool up = phy & PHYCFGR_LNK_ON;
            if (up && !link && t_down && now - t_down >= 1000) clear_capture();   // re-plugged
            if (!up && link) t_down = now;
            link = up;
            link_100 = phy & PHYCFGR_SPD_100;
        }
        if (now - t_power >= 500) {
            t_power = now;
            usb = gpio_get(PIN_VBUS);
            vsys = adc_volts(ADC_VSYS) * 3.0f;
            chg = read_chg(usb);
        }

        int ev = button_poll(&B_CAP, now);
        if (ev == EV_PRESS) clear_capture();
        ev = button_poll(&B_NEXT, now);
        if (ev == EV_PRESS) {
            page++;
            t_draw = 0;
        } else if (ev == EV_HOLD) {
            bl = !bl;
            gpio_put(PIN_BL, bl);
        }

        if (now - t_draw >= 200) {
            t_draw = now;
            struct view v = {link, link_100, (now - t_clear) / 1000, now, usb, vsys, chg, (now / 1000) & 1,
                             FW_VERSION};
            char out[PAGE_ROWS][PAGE_COLS + 1];
            int total = page_draw(&S, &v, page, out);
            page %= total;
            for (int r = 0; r < PAGE_ROWS; r++) memcpy(text + r * PAGE_COLS, out[r], PAGE_COLS);
        }
        if (now - t_resync >= LCD_RESYNC_MS && lcd.step >= lcd.last_step) {
            t_resync = now;
            lcd_begin(LCD_RESYNC_STEPS, 0);
        }
        lcd_service();
    }
}
