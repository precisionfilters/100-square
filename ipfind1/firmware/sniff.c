// sniff: see sniff.h. Every read is bounds-checked against the frame length:
// the frames come straight off the wire, from anything.
#include "sniff.h"

#include <string.h>

const char *const SRC_TAG[SRC_N] = {"ARP", "ACK", "PKT", "MDNS", "LLDP", "PROB", "LEAS"};

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static bool zero4(const uint8_t *p) { return !(p[0] | p[1] | p[2] | p[3]); }

void sniff_reset(struct sniff *s) { memset(s, 0, sizeof *s); }

bool sniff_link_local(const uint8_t ip[4]) { return ip[0] == 169 && ip[1] == 254; }

bool sniff_is_pi(const uint8_t m[6]) {
    static const uint8_t OUI[][3] = {
        {0xB8, 0x27, 0xEB},   // Raspberry Pi Foundation (Pi 1-3, the chassis' Pi 3B)
        {0xDC, 0xA6, 0x32},   // Raspberry Pi Trading (Pi 4)
        {0xE4, 0x5F, 0x01}, {0xD8, 0x3A, 0xDD}, {0x2C, 0xCF, 0x67}, {0x28, 0xCD, 0xC1},
    };
    for (size_t i = 0; i < sizeof OUI / sizeof OUI[0]; i++)
        if (!memcmp(m, OUI[i], 3)) return true;
    return false;
}

// An address a host can be said to have: not 0.0.0.0, broadcast, multicast or loopback
static bool unicast4(const uint8_t *ip) {
    return !zero4(ip) && ip[0] < 224 && ip[0] != 127 && ip[0] != 0;
}

static struct host *host_get(struct sniff *s, const uint8_t mac[6], uint32_t now) {
    for (int i = 0; i < s->n; i++)
        if (!memcmp(s->h[i].mac, mac, 6)) return &s->h[i];
    if (s->n == SNIFF_HOSTS) return NULL;
    struct host *h = &s->h[s->n++];
    memset(h, 0, sizeof *h);
    memcpy(h->mac, mac, 6);
    h->first_ms = now;
    return h;
}

static void set_ip(struct host *h, enum src k, const uint8_t *ip) {
    if (!unicast4(ip)) return;
    memcpy(h->ip[k], ip, 4);
    h->has[k] = true;
}

// keep printable ASCII only; drop a trailing "." and, for mDNS names, ".local"
static void set_name(struct host *h, uint8_t src, const char *p, size_t n, bool strip_local) {
    if (src < h->name_src) return;   // a better source already named it
    char b[SNIFF_NAME];
    size_t k = 0;
    for (size_t i = 0; i < n && k < sizeof b - 1; i++)
        if (p[i] >= 0x20 && p[i] <= 0x7E) b[k++] = p[i];
    while (k && b[k - 1] == '.') k--;
    if (strip_local && k > 6 && !memcmp(b + k - 6, ".local", 6)) k -= 6;
    if (!k) return;
    b[k] = 0;
    memcpy(h->name, b, k + 1);
    h->name_src = src;
}

static void gw_count(struct host *h, const uint8_t *ip) {
    if (!unicast4(ip) || sniff_link_local(ip)) return;
    int lo = 0;
    for (int i = 0; i < SNIFF_GWC; i++) {
        if (h->gwc_n[i] && !memcmp(h->gwc_ip[i], ip, 4)) {
            if (h->gwc_n[i] < 0xFFFF) h->gwc_n[i]++;
            return;
        }
        if (h->gwc_n[i] < h->gwc_n[lo]) lo = i;
    }
    if (h->gwc_n[lo] > 1) return;   // all slots taken by addresses asked for more than once
    memcpy(h->gwc_ip[lo], ip, 4);
    h->gwc_n[lo] = 1;
}

// ---- ARP --------------------------------------------------------------------------------
static void arp(struct host *h, const uint8_t *p, size_t n) {
    if (n < 28 || be16(p) != 1 || be16(p + 2) != 0x0800 || p[4] != 6 || p[5] != 4) return;
    uint16_t op = be16(p + 6);
    if (op != 1 && op != 2) return;
    const uint8_t *spa = p + 14, *tpa = p + 24;
    if (zero4(spa)) {                         // probe: "is anyone using tpa?"
        if (op == 1) set_ip(h, SRC_PROBE, tpa);
        return;
    }
    set_ip(h, SRC_ARP, spa);
    if (op == 1 && memcmp(spa, tpa, 4)) gw_count(h, tpa);   // not an announcement
}

// ---- DNS names (mDNS) -------------------------------------------------------------------
// Reads the name at m[off] into out ("a.b.c"); returns the offset just past it
// in the record, or -1 if it is malformed or runs off the message.
static long dns_name(const uint8_t *m, size_t mlen, size_t off, char *out, size_t outsz) {
    size_t k = 0;
    long end = -1;
    int jumps = 0;
    for (;;) {
        if (off >= mlen) return -1;
        uint8_t l = m[off];
        if ((l & 0xC0) == 0xC0) {             // compression pointer
            if (off + 1 >= mlen || ++jumps > 16) return -1;
            if (end < 0) end = (long)off + 2;
            off = (size_t)((l & 0x3F) << 8 | m[off + 1]);
            continue;
        }
        if (l & 0xC0) return -1;              // the reserved label types
        if (!l) {
            if (end < 0) end = (long)off + 1;
            break;
        }
        if (off + 1 + l > mlen) return -1;
        if (k && k < outsz - 1) out[k++] = '.';
        for (size_t i = 0; i < l && k < outsz - 1; i++) out[k++] = (char)m[off + 1 + i];
        off += 1 + l;
    }
    out[k] = 0;
    return end;
}

static void mdns(struct host *h, const uint8_t *m, size_t n) {
    if (n < 12) return;
    bool response = m[2] & 0x80;
    uint16_t qd = be16(m + 4), an = be16(m + 6), ns = be16(m + 8), ar = be16(m + 10);
    size_t off = 12;
    char name[128];
    for (unsigned i = 0; i < qd; i++) {
        long e = dns_name(m, n, off, name, sizeof name);
        if (e < 0 || (size_t)e + 4 > n) return;
        off = (size_t)e + 4;
    }
    // A response's answers and additionals are its own records. A query's
    // answers are records it already knows about other hosts (known-answer
    // suppression), so only its authority section (a probe) counts.
    unsigned total = an + ns + ar;
    for (unsigned i = 0; i < total; i++) {
        long e = dns_name(m, n, off, name, sizeof name);
        if (e < 0 || (size_t)e + 10 > n) return;
        const uint8_t *r = m + e;
        uint16_t type = be16(r), cls = be16(r + 2) & 0x7FFF, rdlen = be16(r + 8);
        off = (size_t)e + 10 + rdlen;
        if (off > n) return;
        bool own = response ? (i < an || i >= an + ns) : (i >= an && i < an + ns);
        if (!own || type != 1 || cls != 1 || rdlen != 4) continue;
        size_t L = strlen(name);
        if (L < 7 || strcmp(name + L - 6, ".local")) continue;   // a host name, not a service
        set_ip(h, SRC_MDNS, r + 10);
        set_name(h, 2, name, L, true);
    }
}

// ---- DHCP -------------------------------------------------------------------------------
static void dhcp(struct sniff *s, struct host *from, const uint8_t *p, size_t n, uint32_t now) {
    static const uint8_t COOKIE[4] = {0x63, 0x82, 0x53, 0x63};
    if (n < 240 || p[1] != 1 || p[2] != 6 || memcmp(p + 236, COOKIE, 4)) return;
    bool client = p[0] == 1;
    if (!client && p[0] != 2) return;
    int type = 0;
    const uint8_t *req = NULL, *mask = NULL, *router = NULL, *hn = NULL, *fq = NULL;
    size_t hn_n = 0, fq_n = 0;
    for (size_t i = 240; i < n;) {
        uint8_t c = p[i];
        if (c == 0) { i++; continue; }
        if (c == 255 || i + 1 >= n) break;
        size_t l = p[i + 1];
        const uint8_t *v = p + i + 2;
        if (i + 2 + l > n) break;
        if (c == 53 && l == 1) type = v[0];
        if (c == 50 && l == 4) req = v;
        if (c == 1 && l == 4) mask = v;
        if (c == 3 && l >= 4) router = v;
        if (c == 12 && l) { hn = v; hn_n = l; }
        if (c == 81 && l > 3 && !(v[0] & 0x04)) { fq = v + 3; fq_n = l - 3; }   // ASCII form only
        i += 2 + l;
    }
    if (client) {
        if (!from) return;
        if (req && (type == 1 || type == 3)) set_ip(from, SRC_LEASE, req);   // DISCOVER, REQUEST
        if (hn) set_name(from, 3, (const char *)hn, hn_n, false);
        else if (fq) set_name(from, 3, (const char *)fq, fq_n, false);
        return;
    }
    if (type != 5) return;   // only an ACK settles anything
    struct host *h = host_get(s, p + 28, now);   // the client it is for
    if (!h) return;
    set_ip(h, SRC_ACK, p + 16);
    if (mask) { memcpy(h->mask, mask, 4); h->has_mask = true; }
    if (router && unicast4(router)) { memcpy(h->router, router, 4); h->has_router = true; }
}

// ---- LLDP -------------------------------------------------------------------------------
static void lldp(struct host *h, const uint8_t *p, size_t n) {
    for (size_t i = 0; i + 2 <= n;) {
        unsigned t = p[i] >> 1, l = (unsigned)(p[i] & 1) << 8 | p[i + 1];
        i += 2;
        if (!t || i + l > n) break;
        const uint8_t *v = p + i;
        if (t == 5) set_name(h, 1, (const char *)v, l, false);           // system name
        if (t == 8 && l >= 6 && v[0] == 5 && v[1] == 1) set_ip(h, SRC_LLDP, v + 2);   // IPv4 mgmt
        i += l;
    }
}

// ---- UDP over IPv4 / IPv6 ------------------------------------------------------------------
static void udp(struct sniff *s, struct host *h, const uint8_t *u, size_t n, uint32_t now) {
    if (n < 8) return;
    uint16_t sp = be16(u), dp = be16(u + 2), ul = be16(u + 4);
    if (ul < 8) return;
    if (ul < n) n = ul;
    const uint8_t *d = u + 8;
    n -= 8;
    if ((sp == 68 && dp == 67) || (sp == 67 && dp == 68)) dhcp(s, h, d, n, now);
    else if ((sp == 5353 || dp == 5353) && h) mdns(h, d, n);
}

static void ipv4(struct sniff *s, struct host *h, const uint8_t *p, size_t n, uint32_t now) {
    if (n < 20 || p[0] >> 4 != 4) return;
    size_t ihl = (size_t)(p[0] & 0x0F) * 4, tot = be16(p + 2);
    if (ihl < 20 || tot < ihl || n < ihl) return;
    if (tot < n) n = tot;                     // drop Ethernet padding
    if (h) set_ip(h, SRC_PKT, p + 12);
    if ((be16(p + 6) & 0x1FFF) || p[9] != 17) return;   // a later fragment, or not UDP
    udp(s, h, p + ihl, n - ihl, now);
}

static void ipv6(struct sniff *s, struct host *h, const uint8_t *p, size_t n, uint32_t now) {
    if (n < 40 || p[0] >> 4 != 6 || p[6] != 17) return;   // UDP straight after the header only
    size_t pl = be16(p + 4);
    if (40 + pl < n) n = 40 + pl;
    udp(s, h, p + 40, n - 40, now);
}

// ---- frames --------------------------------------------------------------------------------
void sniff_frame(struct sniff *s, const uint8_t *f, size_t n, uint32_t now) {
    s->frames++;
    if (n < 14 || (f[6] & 1) || !(f[6] | f[7] | f[8] | f[9] | f[10] | f[11])) {
        s->bad++;                             // too short, or a multicast / zero source MAC
        return;
    }
    struct host *h = host_get(s, f + 6, now);
    if (!h) s->dropped_hosts++;
    size_t off = 12;
    uint16_t type = be16(f + off), vlan = 0;
    for (int tags = 0; (type == 0x8100 || type == 0x88A8) && tags < 2; tags++) {
        if (off + 6 > n) { s->bad++; return; }
        vlan = be16(f + off + 2) & 0x0FFF;
        off += 4;
        type = be16(f + off);
    }
    off += 2;
    if (h) {
        h->frames++;
        h->last_ms = now;
        h->vlan = vlan;
    }
    const uint8_t *p = f + off;
    size_t pn = n - off;
    switch (type) {
    case 0x0806: if (h) arp(h, p, pn); break;
    case 0x0800: ipv4(s, h, p, pn, now); break;
    case 0x86DD: ipv6(s, h, p, pn, now); break;
    case 0x88CC: if (h) lldp(h, p, pn); break;
    default: break;
    }
}

// ---- reading it back -------------------------------------------------------------------------
bool sniff_best_ip(const struct host *h, uint8_t ip[4], enum src *from) {
    for (int k = 0; k < SRC_N; k++)
        if (h->has[k]) {
            memcpy(ip, h->ip[k], 4);
            if (from) *from = (enum src)k;
            return true;
        }
    return false;
}

bool sniff_gateway(const struct host *h, uint8_t ip[4], bool *sure) {
    if (h->has_router) {
        memcpy(ip, h->router, 4);
        *sure = true;
        return true;
    }
    int best = -1;
    for (int i = 0; i < SNIFF_GWC; i++)
        if (h->gwc_n[i] && (best < 0 || h->gwc_n[i] > h->gwc_n[best])) best = i;
    if (best < 0) return false;
    memcpy(ip, h->gwc_ip[best], 4);
    *sure = false;
    return true;
}

int sniff_primary(const struct sniff *s) {
    int best = -1, rank = -1;
    for (int i = 0; i < s->n; i++) {
        uint8_t ip[4];
        int r = (sniff_best_ip(&s->h[i], ip, NULL) ? 2 : 0) + (sniff_is_pi(s->h[i].mac) ? 1 : 0);
        if (r > rank) {
            rank = r;
            best = i;
        }
    }
    return best;
}
