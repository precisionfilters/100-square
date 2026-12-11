// gpib1 bridge (see bridge.h): one instrument on the bus, found by itself.
//
// SCPI instruments (34465A, 33220A ...) and older HP-IB ones (8904A) get the
// line as it is; the bridge reads a reply when the line has a '?' outside
// quotes. Lines starting with '!' are the bridge's own commands. A 3458A goes
// through the SCPI translator (t3458.c) instead.
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bridge_priv.h"

const struct settings *g_set;
uint8_t bridge_esr;

static struct {
    int kind, addr;
    uint32_t mask;      // every listener found
    char idn[96];
} dev;

static bool power_ok = true;
static uint32_t tmo_override_ms;   // !TMO, 0 = the setting
static bridge_out_fn out_fn;

static const char *const KIND_NAME[] = {"NONE", "SCPI", "HPIB", "3458A"};

// ---- output -----------------------------------------------------------------
void out_n(const char *s, size_t n) {
    if (out_fn && n) out_fn(s, n);
}
void out_str(const char *s) { out_n(s, strlen(s)); }

// ---- error queue (SCPI style: oldest first, -350 when it overflows) -------------
#define ERR_N 10
static struct { int code; char text[64]; } errq[ERR_N];
static int err_head, err_n;
static unsigned err_seq;   // errors pushed so far

void err_push(int code, const char *text) {
    err_seq++;
    if (code <= -100 && code > -200) bridge_esr |= 0x20;        // command error
    else if (code <= -200 && code > -300) bridge_esr |= 0x10;   // execution error
    else if (code <= -300 && code > -400) bridge_esr |= 0x08;   // device-dependent
    else if (code <= -400 && code > -500) bridge_esr |= 0x04;   // query error
    int slot;
    if (err_n < ERR_N) {
        slot = (err_head + err_n++) % ERR_N;
    } else {
        slot = (err_head + ERR_N - 1) % ERR_N;
        code = -350;
        text = "Queue overflow";
    }
    errq[slot].code = code;
    snprintf(errq[slot].text, sizeof errq[slot].text, "%s", text);
}

bool err_pop(int *code, char *text, size_t max) {
    if (!err_n) return false;
    *code = errq[err_head].code;
    snprintf(text, max, "%s", errq[err_head].text);
    err_head = (err_head + 1) % ERR_N;
    err_n--;
    return true;
}

void err_clear(void) { err_head = err_n = 0; }
int err_count(void) { return err_n; }

// ---- instrument I/O -------------------------------------------------------------
uint32_t dev_tmo_us(void) {
    return (tmo_override_ms ? tmo_override_ms : g_set->timeout_ms) * 1000u;
}

static int end_mode(void) { return dev.kind == DEV_SCPI ? GPIB_END_EOI : GPIB_END_LF; }

int dev_check(int r) {
    if (r == GPIB_OK) return r;
    if (r == GPIB_ETIMEOUT) {
        err_push(-365, "Time out error; GPIB");
    } else {
        // it stopped listening: switched off or unplugged. Look for it again next time.
        err_push(-240, "Hardware error; instrument not answering");
        dev.kind = DEV_NONE;
    }
    return r;
}

static int dev_write(const char *s, size_t n) {
    return dev_check(gpib_write(dev.addr, s, n, true, dev_tmo_us()));
}

int dev_send(const char *cmd) {
    static char b[BRIDGE_LINE_MAX + 2];   // 8 KB: too big for the 2 KB stack
    size_t n = strlen(cmd);
    if (n > BRIDGE_LINE_MAX) n = BRIDGE_LINE_MAX;
    memcpy(b, cmd, n);
    b[n++] = '\n';
    return dev_write(b, n);
}

int dev_read_chunk(char *buf, size_t max, size_t *got, bool *ended) {
    return dev_check(gpib_read(dev.addr, buf, max, got, ended, GPIB_END_LF, dev_tmo_us()));
}

static void trim(char *s) {
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    size_t k = 0;
    while (isspace((unsigned char)s[k])) k++;
    memmove(s, s + k, n - k + 1);
}

int dev_query(const char *cmd, char *reply, size_t max) {
    reply[0] = 0;
    int r = dev_send(cmd);
    if (r) return r;
    size_t got;
    bool ended;
    r = dev_read_chunk(reply, max - 1, &got, &ended);
    reply[got] = 0;
    trim(reply);
    return r;
}

// Read a whole reply and pass it on as it comes. SCPI: the bytes as they are
// (binary blocks too), with "\n" added if the instrument's own LF is missing.
// HP-IB: the final CR LF becomes "\n".
static void stream_reply(void) {
    char buf[512];
    size_t got;
    bool ended;
    bool scpi = dev.kind == DEV_SCPI;
    bool held_cr = false, any = false;
    char last = 0;
    for (;;) {
        int r = gpib_read(dev.addr, buf, sizeof buf, &got, &ended, end_mode(), dev_tmo_us());
        size_t n = got;
        bool cr_now = false;
        if (!scpi) {
            if (ended) {
                while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) n--;
            } else if (n && buf[n - 1] == '\r') {
                n--;
                cr_now = true;
            }
            if (held_cr && (n || !ended)) out_n("\r", 1);
        }
        if (n) {
            out_n(buf, n);
            last = buf[n - 1];
            any = true;
        }
        held_cr = cr_now;
        if (r) {
            dev_check(r);
            break;
        }
        if (ended) break;
    }
    if (any && !(scpi && last == '\n')) out_n("\n", 1);
}

// a '?' outside quotes: the line wants an answer
static bool is_query(const char *s) {
    char q = 0;
    for (; *s; s++) {
        if (q) {
            if (*s == q) q = 0;
        } else if (*s == '"' || *s == '\'') {
            q = *s;
        } else if (*s == '?') {
            return true;
        }
    }
    return false;
}

static void passthrough(const char *line) {
    if (dev_send(line) == GPIB_OK && is_query(line)) stream_reply();
}

// ---- finding the instrument -------------------------------------------------------
// a query with a short timeout that queues no errors: used to ask what's there
static bool probe(const char *cmd, char *reply, size_t max) {
    char b[16];
    size_t n = (size_t)snprintf(b, sizeof b, "%s\n", cmd);
    reply[0] = 0;
    if (gpib_write(dev.addr, b, n, true, 1000000u)) return false;
    size_t got;
    bool ended;
    int r = gpib_read(dev.addr, reply, max - 1, &got, &ended, GPIB_END_LF, 1000000u);
    reply[got] = 0;
    trim(reply);
    return r == GPIB_OK && reply[0];
}

static void identify(void) {
    char rep[96];
    int mode = g_set->mode;
    dev.idn[0] = 0;
    if (mode == MODE_HPIB) {
        dev.kind = DEV_HPIB;
        return;
    }
    if (mode == MODE_SCPI || mode == MODE_AUTO) {
        if (probe("*IDN?", rep, sizeof rep)) {
            snprintf(dev.idn, sizeof dev.idn, "%s", rep);
            dev.kind = (mode == MODE_AUTO && strstr(rep, "3458")) ? DEV_3458 : DEV_SCPI;
            if (dev.kind == DEV_3458) t3458_attach();
            return;
        }
        if (mode == MODE_SCPI) {
            dev.kind = DEV_SCPI;
            return;
        }
        gpib_sdc(dev.addr);   // whatever the *IDN? left half-parsed
    }
    // not SCPI: the older HP way
    bool got = probe("ID?", rep, sizeof rep);
    if (got) snprintf(dev.idn, sizeof dev.idn, "%s", rep);
    else gpib_sdc(dev.addr);
    if (mode == MODE_3458 || (got && strstr(rep, "3458"))) {
        dev.kind = DEV_3458;
        t3458_attach();
    } else {
        dev.kind = DEV_HPIB;
    }
}

int bridge_find(void) {
    dev.kind = DEV_NONE;
    dev.addr = 0;
    dev.idn[0] = 0;
    if (!power_ok) return DEV_NONE;
    int first;
    if (gpib_find(&first, &dev.mask)) return DEV_NONE;
    int a = first;
    if (g_set->addr) a = (dev.mask & (1u << g_set->addr)) ? g_set->addr : 0;
    if (!a) return DEV_NONE;
    dev.addr = a;
    identify();
    return dev.kind;
}

int bridge_kind(void) { return dev.kind; }
int bridge_addr(void) { return dev.addr; }
const char *bridge_idn(void) { return dev.idn; }
void bridge_power(bool ok) {
    if (!ok) dev.kind = DEV_NONE;
    power_ok = ok;
}

void bridge_init(const struct settings *s) {
    g_set = s;
    dev.kind = DEV_NONE;
    err_clear();
    bridge_esr = 0;
    tmo_override_ms = 0;
}

// ---- the bridge's own commands ----------------------------------------------------
static bool word(const char **p, const char *name) {   // case-insensitive, whole word
    size_t n = strlen(name);
    for (size_t k = 0; k < n; k++)
        if (toupper((unsigned char)(*p)[k]) != name[k]) return false;
    char c = (*p)[n];
    if (c && !isspace((unsigned char)c)) return false;
    *p += n;
    while (isspace((unsigned char)**p)) (*p)++;
    return true;
}

static bool need_dev(void) {
    if (!power_ok) {
        err_push(-240, "Hardware error; no 5 V for the GPIB transceivers");
        return false;
    }
    if (dev.kind == DEV_NONE && bridge_find() == DEV_NONE) {
        err_push(-241, "Hardware missing; no GPIB instrument found");
        return false;
    }
    return true;
}

static void print_dev(void) {
    char b[160];
    snprintf(b, sizeof b, "%d,%s,\"%s\"\n", dev.addr, KIND_NAME[dev.kind], dev.idn);
    out_str(b);
}

static const char HELP[] =
    "!IDN?  bridge identity        !DEV?  address,kind,\"instrument *IDN?\"\n"
    "!FIND  look for the instrument again\n"
    "!READ  read a reply           !RAW <cmd>  send as is (3458A: not translated)\n"
    "!CLR   device clear           !TRG  trigger (GET)      !LOC  go to local\n"
    "!IFC   interface clear        !STB?  serial poll       !SRQ?  SRQ line 0/1\n"
    "!TMO <ms>, !TMO?  bus timeout for now (setting: timeout)\n"
    "!ERR?  next bridge error, +0 when none\n";

static void bang(const char *p) {
    char b[160];
    if (word(&p, "HELP")) {
        out_str(HELP);
    } else if (word(&p, "IDN?")) {
        out_str("100-square,GPIB1,0," BRIDGE_VERSION "\n");
    } else if (word(&p, "DEV?")) {
        print_dev();
    } else if (word(&p, "FIND")) {
        bridge_find();
        print_dev();
    } else if (word(&p, "ERR?")) {
        int code;
        char t[64];
        if (err_pop(&code, t, sizeof t)) snprintf(b, sizeof b, "%+d,\"%s\"\n", code, t);
        else snprintf(b, sizeof b, "+0,\"No error\"\n");
        out_str(b);
    } else if (word(&p, "TMO?")) {
        snprintf(b, sizeof b, "%lu\n", (unsigned long)(dev_tmo_us() / 1000u));
        out_str(b);
    } else if (word(&p, "TMO")) {
        char *end;
        long t = strtol(p, &end, 10);
        if (end == p || *end || t < 100 || t > 600000) err_push(-224, "Illegal parameter value; 100-600000 ms");
        else tmo_override_ms = (uint32_t)t;
    } else if (word(&p, "SRQ?")) {
        out_str(gpib_srq() ? "1\n" : "0\n");
    } else if (word(&p, "IFC")) {
        gpib_ifc();
    } else {
        // the rest talk to the instrument
        enum { B_READ, B_CLR, B_TRG, B_LOC, B_STB, B_RAW, B_NONE } c =
            word(&p, "READ") ? B_READ : word(&p, "CLR") ? B_CLR : word(&p, "TRG") ? B_TRG
            : word(&p, "LOC") ? B_LOC : word(&p, "STB?") ? B_STB : word(&p, "RAW") ? B_RAW : B_NONE;
        if (c == B_NONE) {
            err_push(-113, "Undefined header; !HELP lists the bridge commands");
        } else if (c == B_RAW && !*p) {
            err_push(-109, "Missing parameter; !RAW <command>");
        } else if (need_dev()) {
            uint8_t stb = 0;
            switch (c) {
            case B_READ: stream_reply(); break;
            case B_CLR: dev_check(gpib_sdc(dev.addr)); break;
            case B_TRG: dev_check(gpib_get(dev.addr)); break;
            case B_LOC:
                if (dev.kind == DEV_3458) t3458_local();
                dev_check(gpib_gtl(dev.addr));
                break;
            case B_STB:
                if (dev_check(gpib_spoll(dev.addr, &stb)) == GPIB_OK) {
                    snprintf(b, sizeof b, "%u\n", stb);
                    out_str(b);
                }
                break;
            default:
                if (dev_send(p) == GPIB_OK && is_query(p)) stream_reply();
            }
        }
    }
}

// ---- one line -----------------------------------------------------------------------
void bridge_line(const char *line, bridge_out_fn out, bool interactive) {
    static char l[BRIDGE_LINE_MAX + 1];
    out_fn = out;
    snprintf(l, sizeof l, "%s", line);
    trim(l);
    if (!l[0]) return;
    unsigned seq0 = err_seq;
    if (l[0] == '!') bang(l + 1);
    else if (need_dev()) {
        if (dev.kind == DEV_3458) t3458_line(l);
        else passthrough(l);
    }
    if (interactive) {
        // the newest entries in the queue are this line's (unless it read them itself)
        unsigned n = err_seq - seq0;
        if (n > (unsigned)err_n) n = (unsigned)err_n;
        for (unsigned k = 0; k < n; k++) {
            int i = (err_head + err_n - (int)n + (int)k) % ERR_N;
            char b[96];
            snprintf(b, sizeof b, "!ERR %+d,\"%s\"\n", errq[i].code, errq[i].text);
            out_str(b);
        }
    }
    out_fn = NULL;
}

// ---- line assembly ------------------------------------------------------------------
void linebuf_reset(struct linebuf *lb) {
    lb->n = 0;
    lb->iac = 0;
    lb->cr = false;
    lb->over = false;
}

bool linebuf_put(struct linebuf *lb, uint8_t c, bool telnet) {
    if (telnet) {
        // IAC (255) then: WILL/WONT/DO/DONT (251-254) + an option byte,
        // SB (250) ... IAC SE (240), IAC IAC = a data 255 (dropped), or a lone command
        switch (lb->iac) {
        case 1:
            lb->iac = (c >= 251 && c <= 254) ? 2 : (c == 250) ? 3 : 0;
            return false;
        case 2: lb->iac = 0; return false;
        case 3: if (c == 255) lb->iac = 4; return false;
        case 4: lb->iac = (c == 240) ? 0 : 3; return false;
        default:
            if (c == 255) {
                lb->iac = 1;
                return false;
            }
        }
    }
    bool after_cr = lb->cr;
    lb->cr = (c == '\r');
    if ((c == '\n' || c == 0) && after_cr) return false;   // the rest of CR LF / CR NUL
    if (c == '\n' || c == '\r') {
        bool whole = !lb->over;
        lb->buf[lb->n] = 0;
        lb->n = 0;
        lb->over = false;
        return whole;
    }
    if (lb->over) return false;
    if (lb->n >= BRIDGE_LINE_MAX) {
        lb->over = true;
        lb->n = 0;
        return false;
    }
    lb->buf[lb->n++] = (char)c;
    return false;
}
