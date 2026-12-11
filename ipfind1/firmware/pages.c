// pages: see pages.h
#include "pages.h"

#include <stdio.h>
#include <string.h>

#define MAXL 24   // detail lines per host

typedef char line_t[PAGE_COLS + 1];

static void put(line_t l, const char *s) {
    size_t n = strlen(s);
    if (n > PAGE_COLS) n = PAGE_COLS;
    memset(l, ' ', PAGE_COLS);
    memcpy(l, s, n);
    l[PAGE_COLS] = 0;
}

static void fmt_ip(char *b, size_t bn, const uint8_t ip[4]) {
    snprintf(b, bn, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

static float cell_v(const struct view *v) { return v->vsys + BAT_DIODE_V; }
static bool bat_low(const struct view *v) { return !v->usb && cell_v(v) < BAT_LOW_V; }

static void power_line(line_t l, const struct view *v) {
    static const char *const CHG[] = {"", "charging", "charged", "no cell"};
    char b[40];
    if (v->usb) snprintf(b, sizeof b, "USB  %s", CHG[v->chg]);
    else snprintf(b, sizeof b, "BAT %.2fV%s", (double)cell_v(v), bat_low(v) ? " LOW" : "");
    put(l, b);
}

// ---- one host --------------------------------------------------------------------------------
static void host_main(const struct host *h, const struct view *v, line_t o[PAGE_ROWS]) {
    char b[48], ipb[16];
    uint8_t ip[4];
    enum src from;
    bool have = sniff_best_ip(h, ip, &from);
    if (have) {
        fmt_ip(ipb, sizeof ipb, ip);
        snprintf(b, sizeof b, "%-15s %4s", ipb, sniff_link_local(ip) ? "LL" : SRC_TAG[from]);
    } else {
        snprintf(b, sizeof b, "IP  waiting...");
    }
    put(o[0], b);
    bool sure;
    if (have && sniff_link_local(ip)) snprintf(b, sizeof b, "link-local: no DHCP");
    else if (sniff_gateway(h, ip, &sure)) {
        fmt_ip(ipb, sizeof ipb, ip);
        snprintf(b, sizeof b, "GW %s%s", ipb, sure ? "" : " ?");
    } else snprintf(b, sizeof b, "GW  -");
    put(o[1], b);
    put(o[2], h->name[0] ? h->name : "(no name yet)");
    if (bat_low(v) && v->blink) {
        power_line(o[3], v);
    } else {
        const uint8_t *m = h->mac;
        snprintf(b, sizeof b, "%02x:%02x:%02x:%02x:%02x:%02x%s", m[0], m[1], m[2], m[3], m[4], m[5],
                 sniff_is_pi(m) ? " Pi" : "");
        put(o[3], b);
    }
}

static int host_details(const struct host *h, int idx, int nhosts, uint32_t now_ms, line_t o[MAXL]) {
    int n = 0;
    char b[48], ipb[16];
    if (nhosts > 1) {
        snprintf(b, sizeof b, "Host %d of %d", idx + 1, nhosts);
        put(o[n++], b);
    }
    for (int k = 0; k < SRC_N && n < MAXL; k++) {
        if (!h->has[k]) continue;
        fmt_ip(ipb, sizeof ipb, h->ip[k]);
        snprintf(b, sizeof b, "%-4s %s", SRC_TAG[k], ipb);
        put(o[n++], b);
    }
    if (h->has_mask && n < MAXL) {
        fmt_ip(ipb, sizeof ipb, h->mask);
        snprintf(b, sizeof b, "MASK %s", ipb);
        put(o[n++], b);
    }
    if (h->has_router && n < MAXL) {
        fmt_ip(ipb, sizeof ipb, h->router);
        snprintf(b, sizeof b, "GW   %s", ipb);
        put(o[n++], b);
    }
    for (int i = 0; i < SNIFF_GWC && n < MAXL; i++) {
        if (!h->gwc_n[i]) continue;
        fmt_ip(ipb, sizeof ipb, h->gwc_ip[i]);
        snprintf(b, sizeof b, "ASKS %s", ipb);
        put(o[n++], b);
    }
    size_t L = strlen(h->name);
    if (L && L <= PAGE_COLS - 5) {
        snprintf(b, sizeof b, "NAME %s", h->name);
        put(o[n++], b);
    } else if (L) {
        put(o[n++], "NAME");
        for (size_t i = 0; i < L && n < MAXL; i += PAGE_COLS) {
            char c[PAGE_COLS + 1];
            size_t k = L - i < PAGE_COLS ? L - i : PAGE_COLS;
            memcpy(c, h->name + i, k);
            c[k] = 0;
            put(o[n++], c);
        }
    }
    if (h->vlan && n < MAXL) {
        snprintf(b, sizeof b, "VLAN %u", h->vlan);
        put(o[n++], b);
    }
    if (n < MAXL) {
        snprintf(b, sizeof b, "%lu fr, %lus ago", (unsigned long)h->frames,
                 (unsigned long)((now_ms - h->last_ms) / 1000));
        put(o[n++], b);
    }
    return n;
}

static int detail_pages(int nl) { return (nl + PAGE_ROWS - 1) / PAGE_ROWS; }

// ---- screens with nothing to show yet ---------------------------------------------------------
static void waiting(const struct sniff *s, const struct view *v, line_t o[PAGE_ROWS]) {
    char b[40];
    if (!v->link) {
        put(o[0], "No Ethernet link");
        put(o[1], "Plug a patch cable");
        put(o[2], "into the chassis");
    } else {
        snprintf(b, sizeof b, "Listening %lus", (unsigned long)v->listen_s);
        put(o[0], b);
        put(o[1], "Re-plug or power-");
        put(o[2], "cycle the chassis");
    }
    (void)s;
    power_line(o[3], v);
}

static void status(const struct sniff *s, const struct view *v, line_t o[PAGE_ROWS]) {
    char b[40];
    put(o[0], v->link ? (v->link_100 ? "Link up, 100 Mbit" : "Link up, 10 Mbit") : "Link down");
    power_line(o[1], v);
    snprintf(b, sizeof b, "%lu frames, %d hosts", (unsigned long)s->frames, s->n);
    put(o[2], b);
    snprintf(b, sizeof b, "ipfind1 fw %s", v->fw);
    put(o[3], b);
}

int page_draw(const struct sniff *s, const struct view *v, int page, char out[PAGE_ROWS][PAGE_COLS + 1]) {
    line_t *o = (line_t *)out;
    int prim = sniff_primary(s);
    if (prim < 0) {   // nothing heard: the waiting screen, then status
        if (page % 2 == 0) waiting(s, v, o);
        else status(s, v, o);
        return 2;
    }
    uint32_t now_ms = v->now_ms;
    // count the pages: per host 1 main + its detail pages; then status
    static line_t det[MAXL];
    int total = 0;
    for (int k = 0; k < s->n; k++) {
        int i = k == 0 ? prim : (k <= prim ? k - 1 : k);
        total += 1 + detail_pages(host_details(&s->h[i], k, s->n, now_ms, det));
    }
    total += 1;
    int p = ((page % total) + total) % total;
    for (int k = 0; k < s->n; k++) {
        int i = k == 0 ? prim : (k <= prim ? k - 1 : k);
        const struct host *h = &s->h[i];
        int nl = host_details(h, k, s->n, now_ms, det);
        if (p == 0) {
            host_main(h, v, o);
            return total;
        }
        p--;
        if (p < detail_pages(nl)) {
            for (int r = 0; r < PAGE_ROWS; r++) put(o[r], p * PAGE_ROWS + r < nl ? det[p * PAGE_ROWS + r] : "");
            return total;
        }
        p -= detail_pages(nl);
    }
    status(s, v, o);
    return total;
}
