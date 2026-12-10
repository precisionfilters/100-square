// gpib1: SCPI DMM commands -> HP 3458A (gpib1 DESIGN.md, "SCPI command set").
//
// Takes the commands the 34401A and 34461A share, long and short forms, any
// case, ';' between commands and ':' to go back to the root. The bridge keeps
// the state the 3458A doesn't hold the SCPI way (trigger source, sample count,
// each function's range) and its own status registers and error queue.
//
// The meter's own setup is left alone until the first translated command, so
// it keeps free-running on the front panel while nobody uses it. Then:
// END ALWAYS, OFORMAT ASCII, TARM HOLD, TRIG AUTO, NRDGS 1,AUTO, MEM OFF.
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bridge_priv.h"

enum { F_DCV, F_ACV, F_DCI, F_ACI, F_OHM, F_OHMF, F_FREQ, F_PER, NF };
#define F_NONE (-1)
#define F_MISSING (-2)   // a SCPI function the 3458A doesn't have
static const char *const HP[NF] = {"DCV", "ACV", "DCI", "ACI", "OHM", "OHMF", "FREQ", "PER"};
static const char *const SCPI_FN[NF] = {"VOLT", "VOLT:AC", "CURR", "CURR:AC", "RES", "FRES", "FREQ", "PER"};

enum { TS_IMM, TS_BUS, TS_EXT };
static const char *const TS_NAME[] = {"IMM", "BUS", "EXT"};

static struct {
    bool ready;          // setup sent
    int fn;              // F_*, F_NONE = not known
    char range[NF][16];  // "AUTO" or the number sent
    int trig;
    unsigned count;
    bool mem, initiated;
    uint8_t ese, sre;
} st;

static int nrep;   // replies so far in this line ("a;b\n")

static void reply_begin(void) {
    if (nrep++) out_str(";");
}
static void reply(const char *s) {
    reply_begin();
    out_str(s);
}

// ---- SCPI keywords ------------------------------------------------------------------
// pattern "VOLTage": the capitals are the short form; either form, any case
static bool kw_n(const char *t, size_t n, const char *pat) {
    size_t sn = 0, ln = strlen(pat);
    while (sn < ln && isupper((unsigned char)pat[sn])) sn++;
    if (n != sn && n != ln) return false;
    for (size_t k = 0; k < n; k++)
        if (toupper((unsigned char)t[k]) != toupper((unsigned char)pat[k])) return false;
    return true;
}
static bool kw_s(const char *s, const char *pat) { return kw_n(s, strlen(s), pat); }

#define MAXTOK 8
struct hdr {
    int nt;
    const char *t[MAXTOK];
    size_t n[MAXTOK];
    bool query;
};

static bool kw(const struct hdr *H, int i, const char *pat) {
    return i < H->nt && kw_n(H->t[i], H->n[i], pat);
}

static bool parse_hdr(const char *h, struct hdr *H) {
    H->nt = 0;
    H->query = false;
    size_t len = strlen(h);
    if (len && h[len - 1] == '?') {
        H->query = true;
        len--;
    }
    size_t k = 0;
    while (k < len) {
        size_t s = k;
        while (k < len && h[k] != ':') k++;
        size_t e = k;
        while (e > s && isdigit((unsigned char)h[e - 1])) e--;   // SENSe1 -> SENSe
        if (H->nt == MAXTOK || e == s) return false;
        H->t[H->nt] = h + s;
        H->n[H->nt++] = e - s;
        k++;   // past ':'
    }
    return H->nt > 0;
}

// the function named at token i; *used = how many tokens it took
static int fn_at(const struct hdr *H, int i, int *used) {
    *used = 1;
    bool ac = kw(H, i + 1, "AC"), dc = kw(H, i + 1, "DC");
    if (kw(H, i, "VOLTage") || kw(H, i, "CURRent")) {
        bool volt = kw(H, i, "VOLTage");
        if (ac || dc) *used = 2;
        return volt ? (ac ? F_ACV : F_DCV) : (ac ? F_ACI : F_DCI);
    }
    if (kw(H, i, "RESistance")) return F_OHM;
    if (kw(H, i, "FRESistance")) return F_OHMF;
    if (kw(H, i, "FREQuency")) return F_FREQ;
    if (kw(H, i, "PERiod")) return F_PER;
    if (kw(H, i, "TEMPerature") || kw(H, i, "CAPacitance") || kw(H, i, "DIODe") || kw(H, i, "CONTinuity"))
        return F_MISSING;
    *used = 0;
    return F_NONE;
}

// a quoted function name, as FUNC "VOLT:AC" takes it
static int fn_of_string(const char *s) {
    char b[32];
    size_t n = strlen(s);
    if (n >= 2 && (s[0] == '"' || s[0] == '\'') && s[n - 1] == s[0]) {
        s++;
        n -= 2;
    }
    if (n >= sizeof b) return F_NONE;
    memcpy(b, s, n);
    b[n] = 0;
    struct hdr H;
    int used;
    if (!parse_hdr(b, &H) || H.query) return F_NONE;
    int f = fn_at(&H, 0, &used);
    return (f != F_NONE && used == H.nt) ? f : F_NONE;
}

// ---- parameters -------------------------------------------------------------------
#define MAXPAR 4
struct params {
    int n;
    char v[MAXPAR][32];
};

static bool parse_params(const char *p, struct params *P) {
    P->n = 0;
    while (isspace((unsigned char)*p)) p++;
    if (!*p) return true;
    for (;;) {
        if (P->n == MAXPAR) return false;
        const char *s = p;
        char q = 0;
        while (*p && (q || *p != ',')) {
            if (q && *p == q) q = 0;
            else if (!q && (*p == '"' || *p == '\'')) q = *p;
            p++;
        }
        size_t n = (size_t)(p - s);
        while (n && isspace((unsigned char)s[n - 1])) n--;
        while (n && isspace((unsigned char)*s)) s++, n--;
        if (n >= sizeof P->v[0]) return false;
        memcpy(P->v[P->n], s, n);
        P->v[P->n++][n] = 0;
        if (!*p) return true;
        p++;   // ','
    }
}

static bool num(const char *v, double *x) {
    char *end;
    *x = strtod(v, &end);
    return end != v && !*end;
}

// ON/1 -> 1, OFF/0 -> 0, ONCE -> 2 (when allowed)
static int onoff(const char *v, bool once_ok) {
    if (kw_s(v, "ON") || !strcmp(v, "1")) return 1;
    if (kw_s(v, "OFF") || !strcmp(v, "0")) return 0;
    if (once_ok && kw_s(v, "ONCE")) return 2;
    return -1;
}

// a range parameter as the 3458A takes it; false = not one
static bool range_arg(const char *v, char *out, double *x) {
    *x = 0;
    if (!*v || kw_s(v, "DEFault") || kw_s(v, "AUTO")) strcpy(out, "AUTO");
    else if (kw_s(v, "MINimum")) strcpy(out, "MIN");
    else if (kw_s(v, "MAXimum")) strcpy(out, "MAX");
    else if (num(v, x) && *x > 0) snprintf(out, 16, "%.6G", *x);
    else return false;
    return true;
}

static void bad_param(void) { err_push(-224, "Illegal parameter value"); }
static void undefined(void) { err_push(-113, "Undefined header"); }
static void missing_fn(void) { err_push(-241, "Hardware missing; the 3458A has no such function"); }

static int sendf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int sendf(const char *fmt, ...) {
    char b[96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    return dev_send(b);
}

// ---- meter state ----------------------------------------------------------------
// FUNC? answers "<function number>,<range>": 1 DCV, 2 ACV, 4 OHM, 5 OHMF, 6 DCI,
// 7 ACI, 9 FREQ, 10 PER (others: ACDCV, sampling ... not SCPI functions here)
static int meter_fn(void) {
    char r[48];
    if (dev_query("FUNC?", r, sizeof r)) return F_NONE;
    switch (atoi(r)) {
    case 1: return F_DCV;
    case 2: return F_ACV;
    case 4: return F_OHM;
    case 5: return F_OHMF;
    case 6: return F_DCI;
    case 7: return F_ACI;
    case 9: return F_FREQ;
    case 10: return F_PER;
    default: return F_NONE;
    }
}

static void state_defaults(void) {
    st.trig = TS_IMM;
    st.count = 1;
    st.mem = st.initiated = false;
    for (int f = 0; f < NF; f++) strcpy(st.range[f], "AUTO");
}

static void setup(void) {
    if (sendf("END ALWAYS") || sendf("OFORMAT ASCII") || sendf("TARM HOLD") || sendf("TRIG AUTO") ||
        sendf("NRDGS 1,AUTO") || sendf("MEM OFF"))
        return;
    state_defaults();
    st.fn = meter_fn();
    st.ready = true;
}

void t3458_attach(void) {
    // the *IDN? that found it left an error in the meter: read them out
    char r[80];
    for (int k = 0; k < 8; k++) {
        if (dev_query("ERRSTR?", r, sizeof r) || atoi(r) == 0) break;
    }
    st.ready = false;
    st.fn = F_NONE;
    st.ese = st.sre = 0;
}

void t3458_local(void) {
    sendf("TARM AUTO");   // free-running again on the front panel
    st.ready = false;
}

// ---- readings ------------------------------------------------------------------
// The meter sends " 1.23456789E+00" style numbers, one per EOI (END ALWAYS)
// or several separated by commas / CR LF (RMEM). Pass n of them on, comma
// separated, with a sign as the 34401A gives it.
static void put_reading(char *t, unsigned *got) {
    size_t n = strlen(t);
    while (n && isspace((unsigned char)t[n - 1])) t[--n] = 0;
    while (*t == ' ') t++;
    if (!*t) return;
    if (*got) out_str(",");
    if (*t != '+' && *t != '-') out_str("+");
    out_str(t);
    (*got)++;
}

static void read_readings(unsigned n) {
    char buf[256], acc[48];
    size_t an = 0;
    unsigned got = 0;
    reply_begin();
    while (got < n) {
        size_t g;
        bool ended;
        int r = dev_read_chunk(buf, sizeof buf, &g, &ended);
        for (size_t k = 0; k < g && got < n; k++) {
            char c = buf[k];
            if (c == ',' || c == '\r' || c == '\n') {
                acc[an] = 0;
                put_reading(acc, &got);
                an = 0;
            } else if (an < sizeof acc - 1) {
                acc[an++] = c;
            }
        }
        if (ended && an) {
            acc[an] = 0;
            put_reading(acc, &got);
            an = 0;
        }
        if (r || !g) break;
    }
}

// ---- commands ----------------------------------------------------------------------
static bool do_conf(int fn, const struct params *P) {
    if (fn == F_MISSING) {
        missing_fn();
        return false;
    }
    char rng[16], res[24] = "";
    double rx, rs;
    if (P->n > 2 || !range_arg(P->n ? P->v[0] : "", rng, &rx)) {
        bad_param();
        return false;
    }
    if (P->n == 2) {
        // SCPI gives the resolution in units, the 3458A as a % of the range
        const char *v = P->v[1];
        if (kw_s(v, "MINimum")) strcpy(res, ",MIN");
        else if (kw_s(v, "MAXimum")) strcpy(res, ",MAX");
        else if (kw_s(v, "DEFault")) ;
        else if (num(v, &rs) && rs > 0) {
            if (rx > 0) snprintf(res, sizeof res, ",%.6G", rs / rx * 100.0);
        } else {
            bad_param();
            return false;
        }
    }
    if (sendf("%s %s%s", HP[fn], rng, res)) return false;
    st.fn = fn;
    strcpy(st.range[fn], rng);
    // CONFigure also sets the trigger system back to one reading per READ?
    if (st.trig != TS_IMM && sendf("TRIG AUTO")) return false;
    if (st.count != 1 && sendf("NRDGS 1,AUTO")) return false;
    if (st.mem && sendf("MEM OFF")) return false;
    st.trig = TS_IMM;
    st.count = 1;
    st.mem = st.initiated = false;
    return true;
}

static void do_read(void) {
    if (st.trig == TS_BUS) {
        err_push(-214, "Trigger deadlock");
        return;
    }
    if (st.mem) {
        if (sendf("MEM OFF")) return;
        st.mem = false;
    }
    st.initiated = false;
    if (sendf("TARM SGL")) return;
    read_readings(st.count);
}

static void do_init(void) {
    if (sendf("MEM FIFO")) return;
    st.mem = true;
    if (sendf("TARM SGL")) return;
    st.initiated = true;
}

static void do_fetch(void) {
    if (!st.initiated) {
        err_push(-230, "Data corrupt or stale; INIT first");
        return;
    }
    if (sendf("RMEM 1,%u", st.count)) return;
    read_readings(st.count);
}

static void do_abort(void) {
    if (dev_check(gpib_sdc(bridge_addr()))) return;
    if (sendf("TARM HOLD")) return;
    if (st.mem && sendf("MEM OFF")) return;
    st.mem = st.initiated = false;
}

static void query_pass(const char *cmd) {   // ask the meter, answer with what it says
    char r[64];
    if (dev_query(cmd, r, sizeof r) == GPIB_OK) reply(r);
}

static void syst_err(void) {
    int code;
    char t[64], b[96];
    if (err_pop(&code, t, sizeof t)) {
        snprintf(b, sizeof b, "%+d,\"%s\"", code, t);
        reply(b);
        return;
    }
    char r[96];
    if (dev_query("ERRSTR?", r, sizeof r)) return;
    // the meter answers  <n>,"<text>"
    int n = atoi(r);
    const char *q = strchr(r, ',');
    if (n == 0 || !q) snprintf(b, sizeof b, "+0,\"No error\"");
    else snprintf(b, sizeof b, "%+d,%s", n, q + 1);
    reply(b);
}

static void idn(void) {
    if (g_set->idn[0]) {
        reply(g_set->idn);
        return;
    }
    char id[48], rev[32], b[128];
    if (dev_query("ID?", id, sizeof id) || dev_query("REV?", rev, sizeof rev)) return;
    for (char *c = rev; *c; c++)
        if (*c == ',') *c = '.';   // "9,2": a comma would split the *IDN? fields
    const char *model = strstr(id, "3458") ? "3458A" : id;
    snprintf(b, sizeof b, "HEWLETT-PACKARD,%s,0,%s", model, rev);
    reply(b);
}

static void common(const char *c) {
    char h[16];
    size_t n = 0;
    while (c[n] && !isspace((unsigned char)c[n]) && n < sizeof h - 1) h[n] = (char)toupper((unsigned char)c[n]), n++;
    h[n] = 0;
    struct params P;
    if (!parse_params(c + n, &P)) {
        bad_param();
        return;
    }
    char b[32];
    double x;
    if (!strcmp(h, "*IDN?")) {
        idn();
    } else if (!strcmp(h, "*RST")) {
        if (sendf("PRESET NORM")) return;
        st.ready = false;
        setup();
    } else if (!strcmp(h, "*CLS")) {
        if (sendf("CSB")) return;
        err_clear();
        bridge_esr = 0;
    } else if (!strcmp(h, "*OPC?")) {
        reply("1");   // each command is finished before the next one starts
    } else if (!strcmp(h, "*OPC")) {
        bridge_esr |= 0x01;
    } else if (!strcmp(h, "*WAI")) {
    } else if (!strcmp(h, "*TST?")) {
        reply("0");
    } else if (!strcmp(h, "*ESR?")) {
        snprintf(b, sizeof b, "%u", bridge_esr);
        bridge_esr = 0;
        reply(b);
    } else if (!strcmp(h, "*ESE?") || !strcmp(h, "*SRE?")) {
        snprintf(b, sizeof b, "%u", h[1] == 'E' ? st.ese : st.sre);
        reply(b);
    } else if (!strcmp(h, "*ESE") || !strcmp(h, "*SRE")) {
        if (P.n != 1 || !num(P.v[0], &x) || x < 0 || x > 255) bad_param();
        else if (h[1] == 'E') st.ese = (uint8_t)x;
        else st.sre = (uint8_t)x;
    } else if (!strcmp(h, "*STB?")) {
        // the meter's status byte: 128 data available, 32 error
        char r[16];
        if (dev_query("STB?", r, sizeof r)) return;
        int m = atoi(r);
        unsigned stb = 0;
        if (err_count() || (m & 32)) stb |= 0x04;   // error/event queue
        if (m & 128) stb |= 0x10;                   // MAV
        if (bridge_esr & st.ese) stb |= 0x20;       // ESB
        if (stb & st.sre) stb |= 0x40;              // MSS
        snprintf(b, sizeof b, "%u", stb);
        reply(b);
    } else if (!strcmp(h, "*TRG")) {
        if (st.trig != TS_BUS) err_push(-211, "Trigger ignored");
        else dev_check(gpib_get(bridge_addr()));
    } else {
        undefined();
    }
}

// <function>:... after [SENSe:]
static void fn_cmd(int fn, const struct hdr *H, int j, const struct params *P) {
    if (fn == F_MISSING) {
        missing_fn();
        return;
    }
    char rng[16];
    double x;
    bool cur = fn == st.fn;
    if (kw(H, j, "RANGe") && (H->nt == j + 1 || (H->nt == j + 2 && kw(H, j + 1, "UPPer")))) {
        if (H->query) {
            if (cur) query_pass("RANGE?");
            else reply(st.range[fn]);
        } else if (P->n != 1 || !range_arg(P->v[0], rng, &x)) {
            bad_param();
        } else if (!cur || !sendf("RANGE %s", rng)) {
            strcpy(st.range[fn], rng);
        }
    } else if (kw(H, j, "RANGe") && H->nt == j + 2 && kw(H, j + 1, "AUTO")) {
        int v;
        if (H->query) {
            if (cur) query_pass("ARANGE?");
            else reply(strcmp(st.range[fn], "AUTO") ? "0" : "1");
        } else if (P->n != 1 || (v = onoff(P->v[0], true)) < 0) {
            bad_param();
        } else if (!cur || !sendf("ARANGE %s", v == 2 ? "ONCE" : v ? "ON" : "OFF")) {
            if (v == 1) strcpy(st.range[fn], "AUTO");
        }
    } else if (kw(H, j, "NPLCycles") && H->nt == j + 1) {
        const char *v = P->n == 1 ? P->v[0] : "";
        if (H->query) query_pass("NPLC?");
        else if (kw_s(v, "MINimum")) sendf("NPLC MIN");
        else if (kw_s(v, "MAXimum")) sendf("NPLC MAX");
        else if (num(v, &x) && x > 0) sendf("NPLC %s", v);
        else bad_param();
    } else if (kw(H, j, "ZERO") && kw(H, j + 1, "AUTO") && H->nt == j + 2) {
        int v;
        if (H->query) query_pass("AZERO?");
        else if (P->n != 1 || (v = onoff(P->v[0], true)) < 0) bad_param();
        else sendf("AZERO %s", v == 2 ? "ONCE" : v ? "ON" : "OFF");
    } else {
        undefined();
    }
}

static void run(const char *header, const char *args) {
    struct hdr H;
    struct params P;
    if (!parse_hdr(header, &H)) {
        undefined();
        return;
    }
    if (!parse_params(args, &P)) {
        bad_param();
        return;
    }
    int used, fn;
    char b[64];
    double x;
    if (kw(&H, 0, "SYSTem")) {
        if (H.query && kw(&H, 1, "ERRor") && (H.nt == 2 || (H.nt == 3 && kw(&H, 2, "NEXT")))) syst_err();
        else if (H.query && H.nt == 2 && kw(&H, 1, "VERSion")) reply("1994.0");
        else undefined();
    } else if (kw(&H, 0, "CONFigure")) {
        if (H.nt == 1 && H.query) {
            if (st.fn < 0) {
                undefined();
                return;
            }
            snprintf(b, sizeof b, "\"%s %s\"", SCPI_FN[st.fn], st.range[st.fn]);
            reply(b);
        } else if ((fn = fn_at(&H, 1, &used)) != F_NONE && H.nt == 1 + used && !H.query) {
            do_conf(fn, &P);
        } else {
            undefined();
        }
    } else if (kw(&H, 0, "MEASure")) {
        if ((fn = fn_at(&H, 1, &used)) != F_NONE && H.nt == 1 + used && H.query) {
            if (do_conf(fn, &P)) do_read();
        } else {
            undefined();
        }
    } else if (kw(&H, 0, "READ") && H.nt == 1 && H.query) {
        do_read();
    } else if (kw(&H, 0, "INITiate") && (H.nt == 1 || (H.nt == 2 && kw(&H, 1, "IMMediate"))) && !H.query) {
        do_init();
    } else if (kw(&H, 0, "FETCh") && H.nt == 1 && H.query) {
        do_fetch();
    } else if (kw(&H, 0, "ABORt") && H.nt == 1 && !H.query) {
        do_abort();
    } else if (kw(&H, 0, "TRIGger") && kw(&H, 1, "SOURce") && H.nt == 2) {
        if (H.query) {
            reply(TS_NAME[st.trig]);
            return;
        }
        int t = P.n != 1 ? -1 : kw_s(P.v[0], "IMMediate") ? TS_IMM : kw_s(P.v[0], "BUS") ? TS_BUS
              : kw_s(P.v[0], "EXTernal") ? TS_EXT : -1;
        if (t < 0) bad_param();
        else if (!sendf("TRIG %s", t == TS_IMM ? "AUTO" : t == TS_BUS ? "HOLD" : "EXT")) st.trig = t;
    } else if (kw(&H, 0, "SAMPle") && kw(&H, 1, "COUNt") && H.nt == 2) {
        if (H.query) {
            snprintf(b, sizeof b, "%u", st.count);
            reply(b);
        } else if (P.n != 1 || !num(P.v[0], &x) || x < 1 || x > 50000 || x != (unsigned)x) {
            bad_param();
        } else if (!sendf("NRDGS %u,AUTO", (unsigned)x)) {
            st.count = (unsigned)x;
        }
    } else {
        int s = kw(&H, 0, "SENSe") ? 1 : 0;
        if (kw(&H, s, "FUNCtion") && H.nt == s + 1) {
            if (H.query) {
                if (st.fn < 0) st.fn = meter_fn();
                if (st.fn < 0) {
                    err_push(-230, "Data corrupt or stale; not a SCPI function");
                    return;
                }
                snprintf(b, sizeof b, "\"%s\"", SCPI_FN[st.fn]);
                reply(b);
            } else if (P.n != 1 || (fn = fn_of_string(P.v[0])) == F_NONE) {
                bad_param();
            } else if (fn == F_MISSING) {
                missing_fn();
            } else if (!sendf("%s %s", HP[fn], st.range[fn])) {
                st.fn = fn;
            }
        } else if (kw(&H, s, "ZERO")) {
            fn_cmd(st.fn < 0 ? F_DCV : st.fn, &H, s, &P);
        } else if ((fn = fn_at(&H, s, &used)) != F_NONE) {
            fn_cmd(fn, &H, s + used, &P);
        } else {
            undefined();
        }
    }
}

void t3458_line(const char *line) {
    if (!st.ready) {
        setup();
        if (!st.ready) return;
    }
    nrep = 0;
    char prefix[64] = "";   // the previous header's path, for ';' without ':'
    const char *p = line;
    while (*p) {
        // one command, up to ';' outside quotes
        const char *s = p;
        char q = 0;
        while (*p && (q || *p != ';')) {
            if (q && *p == q) q = 0;
            else if (!q && (*p == '"' || *p == '\'')) q = *p;
            p++;
        }
        char cmd[256];
        size_t n = (size_t)(p - s);
        if (*p) p++;
        while (n && isspace((unsigned char)*s)) s++, n--;
        if (!n) continue;
        if (n >= sizeof cmd) {
            err_push(-112, "Program mnemonic too long");
            continue;
        }
        memcpy(cmd, s, n);
        cmd[n] = 0;
        if (cmd[0] == '*') {
            common(cmd);
            continue;
        }
        size_t hn = 0;
        while (cmd[hn] && !isspace((unsigned char)cmd[hn])) hn++;
        char full[128];
        const char *h = cmd;
        size_t hlen = hn;
        if (h[0] == ':') {
            h++, hlen--;
            prefix[0] = 0;
        }
        if (strlen(prefix) + hlen >= sizeof full) {
            err_push(-112, "Program mnemonic too long");
            continue;
        }
        snprintf(full, sizeof full, "%s%.*s", prefix, (int)hlen, h);
        // the next command without ':' starts where this one's last node is
        char *last = strrchr(full, ':');
        if (last) snprintf(prefix, sizeof prefix, "%.*s", (int)(last - full + 1), full);
        else prefix[0] = 0;
        run(full, cmd + hn);
    }
    if (nrep) out_str("\n");
}
