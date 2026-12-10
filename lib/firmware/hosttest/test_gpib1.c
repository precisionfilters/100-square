// Host test: gpib1 firmware - the IEEE-488 controller (gpib.c), the bridge
// (bridge.c), the 3458A translator (t3458.c) and the settings (settings.c),
// against simulated instruments on a simulated bus.
//
// The bus is simulated at the wire level: the instruments run the IEEE-488
// acceptor and source handshakes, and the SN75160B/SN75161B directions are
// modelled, so the firmware only sees what the real pins would show (a pin
// the transceiver drives towards the bus reads back the bridge's own level).
// Asserting a pin whose transceiver is receiving counts as a failure.
// main.c (W5500, USB console, flash, LEDs) needs the Pico SDK and isn't here.
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gpib.c"
#include "settings.c"
#include "bridge.c"
#include "t3458.c"

static int fails;
static void check(bool ok, const char *what) {
    printf("  %s  %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) fails++;
}

// ---- simulated bus ------------------------------------------------------------------
static uint64_t T;                 // microseconds
static bool te_hi;                 // GP22
static bool c_ln[8];               // control GPIOs driven low by the bridge
static bool c_drive;               // DIO GPIOs driven
static uint8_t c_dat;
static int contention;
static char cont_what[120];
static int tx_n, rx_n;

#define NDEV 2
struct sdev {
    bool on;
    int addr;
    bool lads, tads, spms;
    int ah;                        // acceptor: 1 = byte taken, waiting for DAV false
    bool nrfd, ndac, dav, eoi;
    uint8_t dat;
    int sh;                        // source: 0 idle, 1 byte on the lines, 2 DAV asserted
    uint64_t t_put;
    char in[4096];
    size_t inn;
    uint8_t out[16384], oeoi[16384];
    size_t outn, outp;
    uint64_t ready_at;             // no output before this
    uint64_t busy_until;           // holds NRFD (busy) until this
    uint8_t stb;
    void (*msg)(struct sdev *, const char *);
    void (*get)(struct sdev *);
    char log[16384];               // messages received, "\n"-separated, starting with "\n"
    int ngets, nclr;
};
static struct sdev D[NDEV];

static bool ctl_drives(int l) {
    switch (l) {
    case L_ATN: case L_REN: case L_IFC: return true;
    case L_SRQ: return false;
    case L_DAV: return te_hi;
    case L_NRFD: case L_NDAC: return !te_hi;
    default: return te_hi || c_ln[L_ATN];   // EOI
    }
}

static bool dev_ln(int l) {
    bool v = false;
    for (int i = 0; i < NDEV; i++) {
        struct sdev *d = &D[i];
        if (!d->on) continue;
        v |= (l == L_NRFD && d->nrfd) || (l == L_NDAC && d->ndac) || (l == L_DAV && d->dav) ||
             (l == L_EOI && d->eoi) || (l == L_SRQ && (d->stb & 0x40));
    }
    return v;
}

static bool busv(int l) { return (ctl_drives(l) && c_ln[l]) || dev_ln(l); }

static uint8_t bus_data(void) {
    uint8_t v = (te_hi && c_drive) ? c_dat : 0;
    for (int i = 0; i < NDEV; i++)
        if (D[i].on && D[i].sh) v |= D[i].dat;
    return v;
}

static void contend(const char *what) {
    if (!contention) snprintf(cont_what, sizeof cont_what, "%s", what);
    contention++;
}

static void check_dir(void) {
    static const char *const NAME[] = {"REN", "IFC", "NDAC", "NRFD", "DAV", "EOI", "ATN", "SRQ"};
    for (int l = 0; l < 8; l++)
        if (c_ln[l] && !ctl_drives(l)) {
            char b[64];
            snprintf(b, sizeof b, "%s asserted while its transceiver receives", NAME[l]);
            contend(b);
        }
    if (c_drive && !te_hi) contend("DIO driven with TE low");
}

static void say_n(struct sdev *d, const void *s, size_t n, bool eoi) {
    const uint8_t *p = s;
    for (size_t k = 0; k < n && d->outn < sizeof d->out; k++) {
        d->oeoi[d->outn] = eoi && k == n - 1;
        d->out[d->outn++] = p[k];
    }
}
static void say(struct sdev *d, const char *s) { say_n(d, s, strlen(s), true); }

static void d_clear(struct sdev *d) {
    d->inn = 0;
    d->outn = d->outp = 0;
    d->nclr++;
}

static void d_cmd(struct sdev *d, uint8_t b) {
    b &= 0x7F;
    if (b == 0x3F) d->lads = false;
    else if (b == 0x5F) d->tads = false;
    else if (b >= 0x20 && b <= 0x3E) { if ((b & 0x1F) == d->addr) d->lads = true; }
    else if (b >= 0x40 && b <= 0x5E) d->tads = (b & 0x1F) == d->addr;
    else if ((b == 0x04 && d->lads) || b == 0x14) d_clear(d);
    else if (b == 0x08 && d->lads) {
        d->ngets++;
        if (d->get) d->get(d);
    } else if (b == 0x18) d->spms = true;
    else if (b == 0x19) d->spms = false;
}

static void d_data(struct sdev *d, uint8_t b, bool eoi) {
    if (d->inn < sizeof d->in - 1) d->in[d->inn++] = (char)b;
    if (eoi || b == '\n') {
        while (d->inn && (d->in[d->inn - 1] == '\n' || d->in[d->inn - 1] == '\r')) d->inn--;
        d->in[d->inn] = 0;
        d->inn = 0;
        size_t L = strlen(d->log);
        snprintf(d->log + L, sizeof d->log - L, "%s\n", d->in);
        if (d->msg) d->msg(d, d->in);
    }
}

static void sim_step(void) {
    for (int pass = 0; pass < 3; pass++) {
        for (int i = 0; i < NDEV; i++) {
            struct sdev *d = &D[i];
            if (!d->on) continue;
            if (busv(L_IFC)) d->lads = d->tads = d->spms = false;
            bool atn = busv(L_ATN);
            bool talker = !atn && d->tads;
            if (!talker) {
                d->sh = 0;
                d->dav = d->eoi = false;
                d->dat = 0;
            }
            if (atn || d->lads) {
                if (!busv(L_DAV)) {
                    d->ah = 0;
                    d->ndac = true;
                    d->nrfd = !atn && T < d->busy_until;   // the interface chip takes commands at once
                } else if (d->ah == 0 && !d->nrfd) {
                    uint8_t b = bus_data();
                    bool e = busv(L_EOI);
                    d->nrfd = true;
                    d->ah = 1;
                    if (atn) d_cmd(d, b);
                    else d_data(d, b, e);
                    d->ndac = false;
                }
            } else {
                d->nrfd = d->ndac = false;
                d->ah = 0;
            }
            if (talker) {
                if (d->sh == 0 && (d->spms || (d->outp < d->outn && T >= d->ready_at))) {
                    d->dat = d->spms ? d->stb : d->out[d->outp];
                    d->eoi = !d->spms && d->oeoi[d->outp];
                    d->sh = 1;
                    d->t_put = T;
                }
                if (d->sh == 1 && !busv(L_NRFD) && T >= d->t_put + 1) {
                    d->dav = true;
                    d->sh = 2;
                }
                if (d->sh == 2 && !busv(L_NDAC)) {
                    d->dav = d->eoi = false;
                    d->dat = 0;
                    d->sh = 0;
                    if (d->spms) d->stb &= (uint8_t)~0x40;
                    else if (++d->outp == d->outn) d->outp = d->outn = 0;
                }
            }
        }
    }
}

// ---- the HAL, over the simulation ---------------------------------------------------
void hal_te(bool talk) {
    te_hi = talk;
    check_dir();
    sim_step();
}
void hal_assert(int line, bool on) {
    c_ln[line] = on;
    check_dir();
    sim_step();
}
bool hal_read(int line) {
    T++;
    sim_step();
    return ctl_drives(line) ? c_ln[line] : busv(line);
}
void hal_data_out(uint8_t b) {
    c_drive = true;
    c_dat = b;
    check_dir();
    sim_step();
}
void hal_data_in(void) {
    c_drive = false;
    sim_step();
}
uint8_t hal_data_read(void) {
    sim_step();
    return (te_hi && c_drive) ? c_dat : bus_data();
}
uint32_t hal_us(void) { return (uint32_t)T; }
void hal_delay_us(uint32_t us) {
    T += us;
    sim_step();
}
bool hal_idle(void) {
    T += 9;   // a wait loop pass is ~10 us here: long timeouts run quickly
    return false;
}
void hal_activity(bool rx) {
    if (rx) rx_n++;
    else tx_n++;
}

// ---- instruments ------------------------------------------------------------------
// a 33220A-like SCPI function generator
static double fg_freq = 1000;
static int fg_err;
static void scpi_msg(struct sdev *d, const char *m) {
    char b[96];
    if (!strcmp(m, "*IDN?")) say(d, "Agilent Technologies,33220A,MY44000001,2.02-2.02-22-2\n");
    else if (!strncmp(m, "FREQ ", 5)) fg_freq = atof(m + 5);
    else if (!strcmp(m, "FREQ?")) {
        snprintf(b, sizeof b, "%+.15E\n", fg_freq);
        say(d, b);
    } else if (!strcmp(m, "SYST:ERR?")) {
        say(d, fg_err ? "-113,\"Undefined header\"\n" : "+0,\"No error\"\n");
        fg_err = 0;
    } else if (!strcmp(m, "DATA:BIN?")) {
        // a definite-length block with LF and CR inside: only EOI ends it
        say_n(d, "#16\x01\n\x02\r\x03\xff\n", 10, true);
    } else if (!strcmp(m, "SLOW?")) {
        d->ready_at = T + 3000000;
        say(d, "+3\n");
    } else if (!strcmp(m, "BUSY")) {
        d->busy_until = T + 200000;
    } else if (!strcmp(m, "NEVER?") || !strncmp(m, "DISP:TEXT ", 10)) {
    } else {
        fg_err = 1;
    }
}

// an 8904A-like HP-IB instrument: no *IDN?, no ID?; replies end in CR LF, no EOI
static void hpib_msg(struct sdev *d, const char *m) {
    if (!strcmp(m, "OUT")) say_n(d, "  1000.0HZ\r\n", 12, false);
}

// a 3458A: the commands the translator uses
static struct {
    int nrdgs, nerr, fn, stbv;
    bool mem, hold;
    double next;
    double memv[64];
    int memn;
    char nplc[16], range[16];
} M;
static void m_take(struct sdev *d) {
    char b[40];
    for (int k = 0; k < M.nrdgs; k++) {
        double v = M.next++;
        if (M.mem) {
            if (M.memn < 64) M.memv[M.memn++] = v;
        } else {
            snprintf(b, sizeof b, " %.8E\r\n", v);
            say(d, b);   // END ALWAYS: EOI with every reading
        }
    }
    d->ready_at = T + 20000;   // 20 ms a reading
}
static void m3458_msg(struct sdev *d, const char *m) {
    char b[600];
    if (!strcmp(m, "ID?")) say(d, "HP3458A\r\n");
    else if (!strcmp(m, "REV?")) say(d, "9,2\r\n");
    else if (!strcmp(m, "ERRSTR?")) {
        say(d, M.nerr ? "1,\"UNDEFINED COMMAND\"\r\n" : "0,\"NO ERROR\"\r\n");
        if (M.nerr) M.nerr--;
    } else if (!strcmp(m, "STB?")) {
        snprintf(b, sizeof b, "%d\r\n", M.stbv);
        say(d, b);
    } else if (!strcmp(m, "FUNC?")) {
        snprintf(b, sizeof b, "%d,1.0E+1\r\n", M.fn);
        say(d, b);
    } else if (!strcmp(m, "NPLC?")) {
        snprintf(b, sizeof b, "%s\r\n", M.nplc);
        say(d, b);
    } else if (!strcmp(m, "RANGE?")) {
        snprintf(b, sizeof b, "%s\r\n", M.range);
        say(d, b);
    } else if (!strcmp(m, "AZERO?")) {
        say(d, "1\r\n");
    } else if (!strncmp(m, "DCV", 3)) M.fn = 1;
    else if (!strncmp(m, "ACV", 3)) M.fn = 2;
    else if (!strncmp(m, "NPLC ", 5)) snprintf(M.nplc, sizeof M.nplc, "%s", m + 5);
    else if (!strncmp(m, "RANGE ", 6)) snprintf(M.range, sizeof M.range, "%s", m + 6);
    else if (!strncmp(m, "NRDGS ", 6)) M.nrdgs = atoi(m + 6);
    else if (!strcmp(m, "MEM FIFO")) {
        M.mem = true;
        M.memn = 0;
    } else if (!strcmp(m, "MEM OFF")) M.mem = false;
    else if (!strcmp(m, "TRIG HOLD")) M.hold = true;
    else if (!strcmp(m, "TRIG AUTO") || !strcmp(m, "TRIG EXT")) M.hold = false;
    else if (!strcmp(m, "TARM SGL")) {
        if (!M.hold) m_take(d);
    } else if (!strncmp(m, "RMEM 1,", 7)) {
        int n = atoi(m + 7), L = 0;
        for (int k = 0; k < n && k < M.memn; k++)
            L += snprintf(b + L, sizeof b - (size_t)L, "%s %.8E", k ? "," : "", M.memv[k]);
        snprintf(b + L, sizeof b - (size_t)L, "\r\n");
        say(d, b);
    } else if (strcmp(m, "PRESET NORM") && strcmp(m, "END ALWAYS") && strcmp(m, "OFORMAT ASCII") &&
               strcmp(m, "TARM HOLD") && strcmp(m, "TARM AUTO") && strcmp(m, "CSB") &&
               strncmp(m, "AZERO ", 6) && strncmp(m, "ARANGE ", 7)) {
        M.nerr++;   // *IDN? lands here
    }
}
static void m3458_get(struct sdev *d) {
    if (M.hold) m_take(d);
}

// ---- helpers ------------------------------------------------------------------------
static struct settings S;
static char ob[65536];
static size_t obn;
static void cap(const char *s, size_t n) {
    if (obn + n < sizeof ob) {
        memcpy(ob + obn, s, n);
        obn += n;
        ob[obn] = 0;
    }
}
static const char *run_line(const char *l, bool inter) {
    obn = 0;
    ob[0] = 0;
    bridge_line(l, cap, inter);
    return ob;
}
static const char *L(const char *l) { return run_line(l, false); }
static bool is(const char *l, const char *want) { return !strcmp(L(l), want); }

static void sim_reset(void) {
    memset(D, 0, sizeof D);
    for (int i = 0; i < NDEV; i++) strcpy(D[i].log, "\n");
    memset(c_ln, 0, sizeof c_ln);
    c_drive = false;
    te_hi = false;
    contention = 0;
    T = 0;
}
static struct sdev *add_dev(int i, int addr, void (*msg)(struct sdev *, const char *)) {
    struct sdev *d = &D[i];
    d->on = true;
    d->addr = addr;
    d->msg = msg;
    return d;
}
static bool logged(int i, const char *msg) {   // the instrument received this line
    char b[300];
    snprintf(b, sizeof b, "\n%s\n", msg);
    return strstr(D[i].log, b) != NULL;
}
static void log_clear(int i) { strcpy(D[i].log, "\n"); }
static void checkf(bool ok, const char *fmt, ...) {
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    check(ok, b);
}
static void no_contention(const char *where) {
    checkf(contention == 0, "%s: no pin driven against its transceiver (%d%s%s)", where, contention,
           contention ? ", first: " : "", contention ? cont_what : "");
}
static void start(void) {   // fresh bridge on a fresh bus
    bridge_init(&S);
    bridge_power(true);
    gpib_init();
}

int main(void) {
    char o[512];

    printf("-- settings\n");
    settings_default(&S);
    check(settings_valid(&S) && S.ip[0] == 192 && S.timeout_ms == 10000 && S.addr == 0, "defaults valid");
    check(settings_cmd(&S, "ip 10.1.2.3", o, sizeof o) == SET_CHANGED && S.ip[0] == 10 && S.ip[3] == 3 &&
          settings_valid(&S), "ip 10.1.2.3");
    check(settings_cmd(&S, "ip 10.1.2", o, sizeof o) == SET_ERR && settings_cmd(&S, "ip 1.2.3.256", o, sizeof o) == SET_ERR &&
          settings_cmd(&S, "ip 1.2.3.4x", o, sizeof o) == SET_ERR && S.ip[0] == 10, "bad addresses refused");
    check(settings_cmd(&S, "MASK 255.255.0.0", o, sizeof o) == SET_CHANGED && S.mask[2] == 0 &&
          settings_cmd(&S, "gw 10.1.0.1", o, sizeof o) == SET_CHANGED && S.gw[3] == 1, "mask, gw (any case)");
    check(settings_cmd(&S, "addr 22", o, sizeof o) == SET_CHANGED && S.addr == 22 &&
          settings_cmd(&S, "addr 31", o, sizeof o) == SET_ERR && settings_cmd(&S, "addr auto", o, sizeof o) == SET_CHANGED &&
          S.addr == 0, "addr 22 / 31 refused / auto");
    check(settings_cmd(&S, "mode 3458", o, sizeof o) == SET_CHANGED && S.mode == MODE_3458 &&
          settings_cmd(&S, "mode foo", o, sizeof o) == SET_ERR && settings_cmd(&S, "mode auto", o, sizeof o) == SET_CHANGED,
          "mode");
    check(settings_cmd(&S, "timeout 50", o, sizeof o) == SET_ERR && settings_cmd(&S, "timeout 2000", o, sizeof o) == SET_CHANGED &&
          S.timeout_ms == 2000, "timeout");
    check(settings_cmd(&S, "idn ACME,DMM,1,1", o, sizeof o) == SET_CHANGED && !strcmp(S.idn, "ACME,DMM,1,1") &&
          settings_cmd(&S, "idn", o, sizeof o) == SET_CHANGED && !S.idn[0], "idn set / cleared");
    check(settings_cmd(&S, "show", o, sizeof o) == SET_SHOW && strstr(o, "ip 10.1.2.3\n") && strstr(o, "addr auto\n") &&
          strstr(o, "timeout 2000\n"), "show");
    check(settings_cmd(&S, "*IDN?", o, sizeof o) == SET_NOT && !o[0] && settings_cmd(&S, "", o, sizeof o) == SET_NOT,
          "not a settings command -> SET_NOT");
    S.timeout_ms++;
    check(!settings_valid(&S), "changed without the CRC -> invalid");
    check(settings_cmd(&S, "defaults", o, sizeof o) == SET_CHANGED && settings_valid(&S) && S.ip[0] == 192, "defaults");

    printf("-- line assembly\n");
    {
        static struct linebuf lb;
        linebuf_reset(&lb);
        const char *in = "AB\r\nCD\nEF\r\0GH\r";
        int lines = 0;
        char got[4][8];
        for (size_t k = 0; k < 14; k++)
            if (linebuf_put(&lb, (uint8_t)in[k], true) && lines < 4) strcpy(got[lines++], lb.buf);
        check(lines == 4 && !strcmp(got[0], "AB") && !strcmp(got[1], "CD") && !strcmp(got[2], "EF") &&
              !strcmp(got[3], "GH"), "CR LF, LF, CR NUL, CR all end a line once");
        const uint8_t tn[] = {255, 251, 1, 'X', 255, 250, 24, 1, 255, 240, 'Y', 255, 241, '\n'};
        bool done = false;
        for (size_t k = 0; k < sizeof tn; k++) done = linebuf_put(&lb, tn[k], true);
        check(done && !strcmp(lb.buf, "XY"), "telnet IAC WILL / SB..SE / NOP dropped");
        for (int k = 0; k < BRIDGE_LINE_MAX + 10; k++) linebuf_put(&lb, 'a', false);
        check(!linebuf_put(&lb, '\n', false), "too long a line is dropped");
        check(!linebuf_put(&lb, 'z', false) && linebuf_put(&lb, '\n', false) && !strcmp(lb.buf, "z"), "the next line is fine");
    }

    printf("-- finding the instrument\n");
    settings_default(&S);
    sim_reset();
    start();
    check(c_ln[L_REN] && !c_ln[L_IFC] && te_hi, "init: REN on, IFC done, talking");
    int first;
    uint32_t mask;
    check(gpib_find(&first, &mask) == GPIB_ENODEV && mask == 0, "empty bus -> no instrument");
    check(L("*IDN?")[0] == 0 && is("!ERR?", "-241,\"Hardware missing; no GPIB instrument found\"\n"),
          "a line with no instrument -> -241");
    add_dev(0, 9, scpi_msg);
    check(gpib_find(&first, &mask) == GPIB_OK && first == 9 && mask == 1u << 9, "one instrument at 9");
    add_dev(1, 22, m3458_msg);
    D[0].addr = 5;
    check(gpib_find(&first, &mask) == GPIB_OK && first == 5 && mask == ((1u << 5) | (1u << 22)), "two: 5 and 22, lowest first");
    D[1].on = false;
    no_contention("find");

    printf("-- SCPI instrument (33220A)\n");
    sim_reset();
    struct sdev *fg = add_dev(0, 10, scpi_msg);
    start();
    check(bridge_find() == DEV_SCPI && bridge_addr() == 10 && !strncmp(bridge_idn(), "Agilent Technologies,33220A", 27),
          "found at 10 as SCPI by *IDN?");
    check(is("*IDN?", "Agilent Technologies,33220A,MY44000001,2.02-2.02-22-2\n"), "*IDN? passes through");
    check(is("FREQ 2000", "") && logged(0, "FREQ 2000") && fg_freq == 2000, "FREQ 2000: sent, no reply read");
    check(is("FREQ?", "+2.000000000000000E+03\n"), "FREQ? -> reply");
    check(is("DISP:TEXT \"OK?\"", "") && is("!ERR?", "+0,\"No error\"\n"), "'?' inside quotes isn't a query");
    {
        const char *r = L("DATA:BIN?");
        check(obn == 10 && !memcmp(r, "#16\x01\n\x02\r\x03\xff\n", 10), "binary block with LF / CR inside: read to EOI");
    }
    uint64_t t0 = T;
    check(is("SLOW?", "+3\n") && T - t0 >= 3000000, "a reply 3 s late (timeout 10 s)");
    t0 = T;
    check(is("NEVER?", "") && is("!ERR?", "-365,\"Time out error; GPIB\"\n") && T - t0 >= 10000000 && T - t0 < 10500000,
          "no reply: -365 after the 10 s timeout");
    check(!strcmp(run_line("NEVER?", true), "!ERR -365,\"Time out error; GPIB\"\n"), "interactive: the error is printed");
    L("!ERR?");
    check(is("!TMO 500", "") && is("!TMO?", "500\n"), "!TMO 500");
    t0 = T;
    L("NEVER?");
    check(T - t0 < 700000, "!TMO: the timeout is now 0.5 s");
    L("!ERR?");
    L("!TMO 10000");
    t0 = T;
    check(is("BUSY", "") && is("FREQ?", "+2.000000000000000E+03\n") && T - t0 >= 200000, "waits while it holds NRFD");
    check(is("!DEV?", "10,SCPI,\"Agilent Technologies,33220A,MY44000001,2.02-2.02-22-2\"\n"), "!DEV?");
    fg->stb = 0x50;
    check(is("!SRQ?", "1\n"), "!SRQ? -> 1 (RQS set)");
    check(is("!STB?", "80\n") && fg->stb == 0x10 && is("!SRQ?", "0\n"), "!STB? serial poll -> 80, clears RQS");
    check(is("!CLR", "") && fg->nclr == 1 && is("!TRG", "") && fg->ngets == 1, "!CLR -> SDC, !TRG -> GET");
    check(is("!LOC", "") && is("!IFC", "") && is("FREQ?", "+2.000000000000000E+03\n"), "!LOC, !IFC, still works");
    check(is("!RAW FREQ?", "+2.000000000000000E+03\n"), "!RAW on a SCPI instrument = passthrough");
    check(is("!XYZ", "") && is("!ERR?", "-113,\"Undefined header; !HELP lists the bridge commands\"\n"), "!XYZ -> -113");
    check(strstr(L("!HELP"), "!READ") != NULL && is("!IDN?", "100-square,GPIB1,0," BRIDGE_VERSION "\n"), "!HELP, !IDN?");
    fg->on = false;
    check(is("FREQ?", "") && bridge_kind() == DEV_NONE && is("!ERR?", "-240,\"Hardware error; instrument not answering\"\n"),
          "switched off: -240, looks again next time");
    fg->on = true;
    check(is("FREQ?", "+2.000000000000000E+03\n") && bridge_kind() == DEV_SCPI, "switched on again: found");
    bridge_power(false);
    check(is("FREQ?", "") && is("!ERR?", "-240,\"Hardware error; no 5 V for the GPIB transceivers\"\n"), "no 5 V -> -240");
    bridge_power(true);
    no_contention("SCPI");
    check(tx_n > 0 && rx_n > 0, "TX and RX activity reported");

    printf("-- HP-IB instrument (8904A)\n");
    sim_reset();
    add_dev(0, 26, hpib_msg);
    start();
    check(bridge_find() == DEV_HPIB && bridge_addr() == 26 && !bridge_idn()[0], "found at 26: no *IDN?, no ID? -> HPIB");
    check(logged(0, "*IDN?") && logged(0, "ID?") && D[0].nclr == 2, "asked *IDN? then ID?, cleared after each");
    log_clear(0);
    check(is("FRA1KZ", "") && logged(0, "FRA1KZ"), "FRA1KZ sent as is");
    check(is("OUT", "") && is("!READ", "  1000.0HZ\n"), "!READ: CR LF reply without EOI, ends at LF");
    L("!TMO 300");
    check(is("!READ", "") && is("!ERR?", "-365,\"Time out error; GPIB\"\n"), "!READ with nothing to read -> -365");
    L("!TMO 10000");
    no_contention("HPIB");

    printf("-- 3458A translator\n");
    sim_reset();
    memset(&M, 0, sizeof M);
    M.nrdgs = 1;
    M.next = 1;
    M.fn = 1;
    strcpy(M.nplc, "10");
    strcpy(M.range, "10");
    struct sdev *dm = add_dev(0, 22, m3458_msg);
    dm->get = m3458_get;
    start();
    check(bridge_find() == DEV_3458 && !strcmp(bridge_idn(), "HP3458A"), "found at 22: ID? -> 3458A");
    check(M.nerr == 0 && logged(0, "ERRSTR?"), "the *IDN? error read out of the meter");
    check(!logged(0, "TARM HOLD"), "meter left free-running until the first command");
    log_clear(0);
    check(is("*IDN?", "HEWLETT-PACKARD,3458A,0,9.2\n"), "*IDN? from ID? and REV?");
    check(logged(0, "END ALWAYS") && logged(0, "OFORMAT ASCII") && logged(0, "TARM HOLD") && logged(0, "NRDGS 1,AUTO"),
          "first command: setup sent");
    log_clear(0);
    check(is("CONF:VOLT:DC 10,0.00001", "") && logged(0, "DCV 10,0.0001"), "CONF:VOLT:DC 10,1e-5 -> DCV 10,0.0001 (%)");
    check(is("READ?", "+1.00000000E+00\n") && logged(0, "TARM SGL"), "READ? -> TARM SGL, signed reading");
    log_clear(0);
    check(is("SAMP:COUN 3;:READ?", "+2.00000000E+00,+3.00000000E+00,+4.00000000E+00\n") && logged(0, "NRDGS 3,AUTO"),
          "SAMP:COUN 3;:READ? -> three readings");
    check(is("SAMP:COUN?", "3\n"), "SAMP:COUN? -> 3");
    log_clear(0);
    check(is("measure:voltage:ac?", "+5.00000000E+00\n") && logged(0, "ACV AUTO") && logged(0, "NRDGS 1,AUTO"),
          "measure:voltage:ac? (long, lower case) -> ACV AUTO, count back to 1");
    log_clear(0);
    check(is("VOLT:RANG 100", "") && !logged(0, "RANGE 100") && is("VOLT:RANG?", "100\n"),
          "VOLT:RANG 100 while on ACV: kept for DCV");
    check(is("FUNC \"VOLT\"", "") && logged(0, "DCV 100") && is("FUNC?", "\"VOLT\"\n"), "FUNC \"VOLT\" -> DCV 100");
    check(is("SENS:VOLT:DC:RANG 10;NPLC 1", "") && logged(0, "RANGE 10") && logged(0, "NPLC 1"),
          "SENS:VOLT:DC:RANG 10;NPLC 1 (relative path)");
    check(is("VOLT:NPLC 100", "") && logged(0, "NPLC 100") && is("VOLT:NPLC?", "100\n"), "NPLC 100, NPLC?");
    check(is("ZERO:AUTO OFF", "") && logged(0, "AZERO OFF") && is("VOLT:RANG:AUTO ON", "") && logged(0, "ARANGE ON"),
          "ZERO:AUTO OFF, VOLT:RANG:AUTO ON");
    check(is("SYST:ERR?", "+0,\"No error\"\n"), "SYST:ERR? -> +0 (bridge, then meter)");
    check(is("FOO:BAR", "") && is("SYST:ERR?", "-113,\"Undefined header\"\n"), "FOO:BAR -> -113");
    check(is("CONF:TEMP", "") && is("SYST:ERR?", "-241,\"Hardware missing; the 3458A has no such function\"\n"),
          "CONF:TEMP -> -241");
    check(is("*ESR?", "48\n") && is("*ESR?", "0\n"), "*ESR? -> 48 (command + execution error), then 0");
    check(is("CONF:VOLT 1,MAX,3", "") && is("SYST:ERR?", "-224,\"Illegal parameter value\"\n"), "too many parameters -> -224");
    log_clear(0);
    check(is("TRIG:SOUR BUS", "") && logged(0, "TRIG HOLD") && is("TRIG:SOUR?", "BUS\n"), "TRIG:SOUR BUS -> TRIG HOLD");
    check(is("READ?", "") && is("SYST:ERR?", "-214,\"Trigger deadlock\"\n"), "READ? with BUS -> -214");
    check(is("INIT", "") && logged(0, "MEM FIFO") && logged(0, "TARM SGL"), "INIT -> MEM FIFO, TARM SGL");
    check(is("*TRG", "") && dm->ngets == 1 && M.memn == 1, "*TRG -> GET, a reading into memory");
    check(is("FETC?", "+6.00000000E+00\n") && logged(0, "RMEM 1,1"), "FETC? -> RMEM 1,1");
    int nclr = dm->nclr;
    log_clear(0);
    check(is("ABOR", "") && dm->nclr == nclr + 1 && logged(0, "TARM HOLD") && logged(0, "MEM OFF"),
          "ABOR -> device clear, TARM HOLD, MEM OFF");
    check(is("TRIG:SOUR IMM;:SAMP:COUN 2;:INIT;*TRG", "") && is("SYST:ERR?", "-211,\"Trigger ignored\"\n"),
          "*TRG with IMM -> -211");
    check(is("FETC?", "+7.00000000E+00,+8.00000000E+00\n"), "INIT with IMM, FETC? -> two readings from memory");
    check(is("*IDN?;SAMP:COUN?", "HEWLETT-PACKARD,3458A,0,9.2;2\n"), "two queries in a line -> a;b");
    log_clear(0);
    check(is("!RAW DCV 1", "") && logged(0, "DCV 1") && is("!RAW NPLC?", "100\n"), "!RAW: not translated");
    M.stbv = 128;
    check(is("*STB?", "16\n"), "*STB?: meter data available -> MAV");
    log_clear(0);
    check(is("*RST", "") && logged(0, "PRESET NORM") && logged(0, "END ALWAYS") && logged(0, "TARM HOLD"),
          "*RST -> PRESET NORM + setup");
    check(is("*CLS", "") && logged(0, "CSB"), "*CLS -> CSB");
    check(is("*OPC?", "1\n") && is("*ESE 32", "") && is("*ESE?", "32\n") && is("*SRE?", "0\n"), "*OPC?, *ESE, *SRE?");
    log_clear(0);
    check(is("!LOC", "") && logged(0, "TARM AUTO"), "!LOC -> TARM AUTO, go to local");
    log_clear(0);
    check(is("READ?", "+9.00000000E+00\n") && logged(0, "TARM HOLD"), "after !LOC: setup again on the next command");
    no_contention("3458A");

    printf("-- settings: fixed address, forced mode\n");
    sim_reset();
    add_dev(0, 5, scpi_msg);
    add_dev(1, 22, m3458_msg);
    memset(&M, 0, sizeof M);
    M.nrdgs = 1;
    settings_default(&S);
    S.addr = 22;
    start();
    check(bridge_find() == DEV_3458 && bridge_addr() == 22, "addr 22: the 3458A, not the lower 5");
    S.addr = 7;
    check(bridge_find() == DEV_NONE, "addr 7 with nothing there -> none");
    S.addr = 5;
    S.mode = MODE_HPIB;
    log_clear(0);
    check(bridge_find() == DEV_HPIB && !logged(0, "*IDN?"), "mode hpib: not asked anything");
    S.mode = MODE_SCPI;
    check(bridge_find() == DEV_SCPI && !strncmp(bridge_idn(), "Agilent", 7), "mode scpi");
    no_contention("settings");

    printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails != 0;
}
