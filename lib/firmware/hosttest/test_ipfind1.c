// Host test: ipfind1 firmware - the frame reader (sniff.c) and the screens
// (pages.c), on synthetic frames built here byte by byte to the protocols'
// layouts: ARP (RFC 826 / 5227 probes and announcements), DHCP (RFC 2131 /
// 2132), mDNS (RFC 6762, with name compression, probes and known answers),
// LLDP (802.1AB), 802.1Q tags, IPv6. Then truncated, corrupted and random
// frames, which must never read outside the frame (build with
// -fsanitize=address to check that too). main.c (W5500, LCD, buttons) needs
// the Pico SDK and isn't here. Recorded captures from real chassis (DESIGN.md
// section 9) are to be added as more vectors.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sniff.c"
#include "pages.c"

static int fails;
static void check(bool ok, const char *what) {
    printf("  %s  %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) fails++;
}

// ---- frame builder ----------------------------------------------------------------------
static uint8_t F[1600];
static size_t FN;

static void b8(uint8_t v) { F[FN++] = v; }
static void b16(uint16_t v) { b8((uint8_t)(v >> 8)); b8((uint8_t)v); }
static void bmem(const void *p, size_t n) { memcpy(F + FN, p, n); FN += n; }
static void bip(const uint8_t ip[4]) { bmem(ip, 4); }
static void put16(size_t at, uint16_t v) { F[at] = (uint8_t)(v >> 8); F[at + 1] = (uint8_t)v; }

static const uint8_t PI[6] = {0xB8, 0x27, 0xEB, 0x12, 0x34, 0x56};
static const uint8_t SRV[6] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};   // a DHCP server / router
static const uint8_t PC[6] = {0x3C, 0x52, 0x82, 0x01, 0x02, 0x03};
static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static const uint8_t MDNS_MAC[6] = {0x01, 0x00, 0x5E, 0x00, 0x00, 0xFB};
static const uint8_t LLDP_MAC[6] = {0x01, 0x80, 0xC2, 0x00, 0x00, 0x0E};
static const uint8_t IP0[4] = {0, 0, 0, 0}, IPB[4] = {255, 255, 255, 255};
static const uint8_t IP_PI[4] = {192, 168, 1, 47}, IP_GW[4] = {192, 168, 1, 1}, IP_DNS[4] = {192, 168, 1, 53};
static const uint8_t IP_MDNS[4] = {224, 0, 0, 251};

static void eth(const uint8_t dst[6], const uint8_t src[6], uint16_t type, int vlan) {
    FN = 0;
    bmem(dst, 6);
    bmem(src, 6);
    if (vlan) {
        b16(0x8100);
        b16((uint16_t)vlan);
    }
    b16(type);
}

static void mk_arp(const uint8_t src[6], uint16_t op, const uint8_t spa[4], const uint8_t tpa[4], int vlan) {
    static const uint8_t Z[6] = {0};
    eth(BCAST, src, 0x0806, vlan);
    b16(1); b16(0x0800); b8(6); b8(4); b16(op);
    bmem(src, 6); bip(spa); bmem(Z, 6); bip(tpa);
    while (FN < 60) b8(0);   // Ethernet minimum: padding must not confuse anything
}

// IPv4 + UDP header; returns where the UDP payload starts. fix_udp() fills the lengths.
static size_t ip_hdr_at;
static size_t udp4(const uint8_t dmac[6], const uint8_t smac[6], const uint8_t sip[4], const uint8_t dip[4],
                   uint16_t sp, uint16_t dp, int vlan) {
    eth(dmac, smac, 0x0800, vlan);
    ip_hdr_at = FN;
    b8(0x45); b8(0); b16(0); b16(0x1234); b16(0x4000); b8(64); b8(17); b16(0);
    bip(sip); bip(dip);
    b16(sp); b16(dp); b16(0); b16(0);
    return FN;
}
static void fix_udp(void) {
    put16(ip_hdr_at + 2, (uint16_t)(FN - ip_hdr_at));
    put16(ip_hdr_at + 24, (uint16_t)(FN - ip_hdr_at - 20));
}

static size_t udp6(const uint8_t smac[6], uint16_t sp, uint16_t dp) {
    static const uint8_t MAC6[6] = {0x33, 0x33, 0x00, 0x00, 0x00, 0xFB};
    static const uint8_t SIP[16] = {0xFE, 0x80, 0, 0, 0, 0, 0, 0, 0xBA, 0x27, 0xEB, 0xFF, 0xFE, 0x12, 0x34, 0x56};
    static const uint8_t DIP[16] = {0xFF, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFB};
    eth(MAC6, smac, 0x86DD, 0);
    ip_hdr_at = FN;
    b8(0x60); b8(0); b16(0); b16(0); b8(17); b8(255);
    bmem(SIP, 16); bmem(DIP, 16);
    b16(sp); b16(dp); b16(0); b16(0);
    return FN;
}
static void fix_udp6(void) {
    put16(ip_hdr_at + 4, (uint16_t)(FN - ip_hdr_at - 40));
    put16(ip_hdr_at + 44, (uint16_t)(FN - ip_hdr_at - 40));
}

// DHCP: op 1 client / 2 server
static void dhcp_hdr(uint8_t op, const uint8_t chaddr[6], const uint8_t ciaddr[4], const uint8_t yiaddr[4]) {
    b8(op); b8(1); b8(6); b8(0);
    b16(0xABCD); b16(0x1234);   // xid
    b16(0); b16(0);             // secs, flags
    bip(ciaddr); bip(yiaddr); bip(IP0); bip(IP0);
    bmem(chaddr, 6);
    for (int i = 0; i < 10 + 64 + 128; i++) b8(0);   // chaddr pad, sname, file
    b8(0x63); b8(0x82); b8(0x53); b8(0x63);
}
static void opt(uint8_t code, const void *v, uint8_t n) { b8(code); b8(n); bmem(v, n); }

static void dhcp_discover(const uint8_t mac[6], const uint8_t *req, const char *hostname, uint8_t type) {
    udp4(BCAST, mac, IP0, IPB, 68, 67, 0);
    dhcp_hdr(1, mac, IP0, IP0);
    opt(53, &type, 1);
    if (req) opt(50, req, 4);
    if (hostname) opt(12, hostname, (uint8_t)strlen(hostname));
    b8(0); b8(0);   // pads
    b8(255);
    fix_udp();
}

static void dhcp_ack(const uint8_t client[6], const uint8_t yi[4], const uint8_t mask[4], const uint8_t router[4]) {
    udp4(client, SRV, IP_GW, yi, 67, 68, 0);
    dhcp_hdr(2, client, IP0, yi);
    uint8_t t = 5;
    opt(53, &t, 1);
    opt(54, IP_GW, 4);
    opt(1, mask, 4);
    opt(3, router, 4);
    b8(255);
    fix_udp();
}

// DNS name as labels: "a.b.c"
static void dname(const char *s) {
    while (*s) {
        const char *d = strchr(s, '.');
        size_t n = d ? (size_t)(d - s) : strlen(s);
        b8((uint8_t)n);
        bmem(s, n);
        s += n + (d ? 1 : 0);
    }
    b8(0);
}
static void rr_a_ptr(uint16_t ptr, const uint8_t ip[4]) {   // name given as a compression pointer
    b16((uint16_t)(0xC000 | ptr));
    b16(1); b16(0x8001); b16(0); b16(120); b16(4); bip(ip);
}

// ---- tests ---------------------------------------------------------------------------------
static struct sniff S;

static struct host *find(const uint8_t mac[6]) {
    for (int i = 0; i < S.n; i++)
        if (!memcmp(S.h[i].mac, mac, 6)) return &S.h[i];
    return NULL;
}
static bool ipeq(const uint8_t *a, const uint8_t *b) { return !memcmp(a, b, 4); }
static void feed(uint32_t t) { sniff_frame(&S, F, FN, t); }
// the frame in a heap block of exactly its length, so an over-read hits
// AddressSanitizer's red zone (built with -fsanitize=address)
static void feed_exact(const uint8_t *f, size_t n, uint32_t t) {
    uint8_t *p = malloc(n ? n : 1);
    memcpy(p, f, n);
    sniff_frame(&S, p, n, t);
    free(p);
}

static void test_arp(void) {
    printf("ARP: probe, announcement, requests (dhcpcd's sequence)\n");
    sniff_reset(&S);
    mk_arp(PI, 1, IP0, IP_PI, 0);
    feed(100);
    struct host *h = find(PI);
    check(h && h->has[SRC_PROBE] && ipeq(h->ip[SRC_PROBE], IP_PI), "probe: the address it's claiming (PROB)");
    check(h && !h->has[SRC_ARP], "probe: not yet an address in use");
    uint8_t ip[4];
    enum src from;
    check(h && sniff_best_ip(h, ip, &from) && from == SRC_PROBE, "probe alone: best is PROB");
    mk_arp(PI, 1, IP_PI, IP_PI, 0);   // announcement (gratuitous)
    feed(200);
    check(h->has[SRC_ARP] && ipeq(h->ip[SRC_ARP], IP_PI), "announcement: ARP");
    bool sure;
    check(!sniff_gateway(h, ip, &sure), "announcement: no gateway guess from its own address");
    for (int i = 0; i < 3; i++) {
        mk_arp(PI, 1, IP_PI, IP_GW, 0);
        feed(300 + (uint32_t)i);
    }
    mk_arp(PI, 1, IP_PI, IP_DNS, 0);
    feed(400);
    check(sniff_gateway(h, ip, &sure) && ipeq(ip, IP_GW) && !sure, "gateway: the address asked for most, a guess");
    check(sniff_best_ip(h, ip, &from) && from == SRC_ARP && ipeq(ip, IP_PI), "best: ARP over PROB");
    check(sniff_primary(&S) == 0 && sniff_is_pi(PI), "the Pi is the primary host");
    check(h->frames == 6 && h->first_ms == 100 && h->last_ms == 400, "frame count and times");
    mk_arp(PI, 2, IP_PI, IP_GW, 0);   // a reply: sender counts, target isn't a gateway guess
    feed(500);
    check(h->gwc_n[0] == 3, "a reply doesn't count as asking");
    // gateway table full of one-offs: a new address takes a slot of a one-off
    sniff_reset(&S);
    for (int i = 0; i < 6; i++) {
        uint8_t t[4] = {10, 0, 0, (uint8_t)(10 + i)}, s[4] = {10, 0, 0, 2};
        mk_arp(PI, 1, s, t, 0);
        feed(1);
        if (i == 0) { feed(2); feed(3); }   // 10.0.0.10 three times
    }
    h = find(PI);
    check(sniff_gateway(h, ip, &sure) && ip[3] == 10, "busy table: the frequent target survives");
}

static void test_dhcp(void) {
    printf("DHCP: DISCOVER / REQUEST from the Pi, ACK from a server\n");
    sniff_reset(&S);
    dhcp_discover(PI, IP_PI, "chassis-07", 1);
    feed(10);
    struct host *h = find(PI);
    check(h && h->has[SRC_LEASE] && ipeq(h->ip[SRC_LEASE], IP_PI), "DISCOVER option 50: LEAS");
    check(h && !h->has[SRC_PKT], "source 0.0.0.0: no PKT address");
    check(h && !strcmp(h->name, "chassis-07") && h->name_src == 3, "option 12: the hostname");
    uint8_t declined[4] = {192, 168, 1, 99};
    dhcp_discover(PI, declined, NULL, 4);   // DECLINE: option 50 is the address it refuses
    feed(11);
    check(ipeq(h->ip[SRC_LEASE], IP_PI), "DECLINE's option 50 ignored");
    uint8_t mask[4] = {255, 255, 255, 0};
    dhcp_ack(PI, IP_PI, mask, IP_GW);
    feed(20);
    check(h->has[SRC_ACK] && ipeq(h->ip[SRC_ACK], IP_PI), "ACK: yiaddr credited to chaddr (ACK)");
    check(h->has_mask && ipeq(h->mask, mask), "ACK: netmask");
    uint8_t ip[4];
    bool sure;
    check(sniff_gateway(h, ip, &sure) && sure && ipeq(ip, IP_GW), "ACK: router, sure");
    struct host *srv = find(SRV);
    check(srv && srv->has[SRC_PKT] && ipeq(srv->ip[SRC_PKT], IP_GW), "the server: its own IPv4 source");
    check(S.n == 2 && sniff_primary(&S) == 0, "two hosts, the Pi first");
    // FQDN option 81, ASCII form, when there is no option 12
    sniff_reset(&S);
    udp4(BCAST, PC, IP0, IPB, 68, 67, 0);
    dhcp_hdr(1, PC, IP0, IP0);
    uint8_t t = 3;
    opt(53, &t, 1);
    const uint8_t fq[] = {0x01, 0, 0, 'l', 'a', 'b', '-', 'p', 'c', '.'};
    opt(81, fq, sizeof fq);
    b8(255);
    fix_udp();
    feed(1);
    check(find(PC) && !strcmp(find(PC)->name, "lab-pc"), "option 81 (ASCII): the name, trailing dot dropped");
    // control characters in a name are dropped
    sniff_reset(&S);
    dhcp_discover(PI, NULL, "pi\x01\x1b[2Jx", 1);
    feed(1);
    check(!strcmp(find(PI)->name, "pi[2Jx"), "control characters dropped from names");
}

static void test_mdns(void) {
    printf("mDNS: announcement, probe, known answers, IPv6\n");
    sniff_reset(&S);
    // response: answer "pi-mdns.local A", compressed additional pointing back at it
    size_t u = udp4(MDNS_MAC, PI, IP_PI, IP_MDNS, 5353, 5353, 0);
    b16(0); b16(0x8400); b16(0); b16(1); b16(0); b16(1);
    size_t name_at = FN - u;
    dname("pi-mdns.local");
    b16(1); b16(0x8001); b16(0); b16(120); b16(4); bip(IP_PI);
    rr_a_ptr((uint16_t)name_at, IP_PI);
    fix_udp();
    feed(1);
    struct host *h = find(PI);
    check(h && h->has[SRC_MDNS] && ipeq(h->ip[SRC_MDNS], IP_PI), "response A record: MDNS");
    check(h && !strcmp(h->name, "pi-mdns"), "the name, \".local\" dropped");
    check(h && h->has[SRC_PKT], "and its IPv4 source: PKT");

    // a query from another host carrying a known answer about the Pi: not that host's
    sniff_reset(&S);
    u = udp4(MDNS_MAC, PC, (const uint8_t[4]){192, 168, 1, 20}, IP_MDNS, 5353, 5353, 0);
    b16(0); b16(0x0000); b16(1); b16(1); b16(0); b16(0);
    name_at = FN - u;
    dname("pi-mdns.local");
    b16(1); b16(1);
    rr_a_ptr((uint16_t)name_at, IP_PI);
    fix_udp();
    feed(1);
    h = find(PC);
    check(h && !h->has[SRC_MDNS] && !h->name[0], "a query's known answer isn't the sender's");

    // a probe: query with the proposed record in the authority section
    sniff_reset(&S);
    u = udp4(MDNS_MAC, PI, IP_PI, IP_MDNS, 5353, 5353, 0);
    b16(0); b16(0x0000); b16(1); b16(0); b16(1); b16(0);
    name_at = FN - u;
    dname("probe-me.local");
    b16(255); b16(1);
    rr_a_ptr((uint16_t)name_at, IP_PI);
    fix_udp();
    feed(1);
    h = find(PI);
    check(h && h->has[SRC_MDNS] && !strcmp(h->name, "probe-me"), "probe's authority record counts");

    // a service record (not .local host A) is ignored; DHCP's name wins over mDNS's
    sniff_reset(&S);
    dhcp_discover(PI, NULL, "from-dhcp", 1);
    feed(1);
    u = udp4(MDNS_MAC, PI, IP_PI, IP_MDNS, 5353, 5353, 0);
    b16(0); b16(0x8400); b16(0); b16(1); b16(0); b16(0);
    dname("other-name.local");
    b16(1); b16(0x8001); b16(0); b16(120); b16(4); bip(IP_PI);
    fix_udp();
    feed(2);
    h = find(PI);
    check(!strcmp(h->name, "from-dhcp") && h->has[SRC_MDNS], "DHCP's name kept over mDNS's; the address taken");

    // over IPv6
    sniff_reset(&S);
    udp6(PI, 5353, 5353);
    b16(0); b16(0x8400); b16(0); b16(1); b16(0); b16(0);
    dname("v6pi.local");
    b16(1); b16(0x8001); b16(0); b16(120); b16(4); bip(IP_PI);
    fix_udp6();
    feed(1);
    h = find(PI);
    check(h && h->has[SRC_MDNS] && !strcmp(h->name, "v6pi"), "mDNS over IPv6: A record and name");
    check(h && !h->has[SRC_PKT], "IPv6 source isn't an IPv4 address");

    // a compression pointer loop must end
    sniff_reset(&S);
    u = udp4(MDNS_MAC, PI, IP_PI, IP_MDNS, 5353, 5353, 0);
    b16(0); b16(0x8400); b16(0); b16(1); b16(0); b16(0);
    b16(0xC000 | 12);   // points at itself
    b16(1); b16(1); b16(0); b16(0); b16(4); bip(IP_PI);
    fix_udp();
    feed(1);
    check(find(PI) && !find(PI)->has[SRC_MDNS], "pointer loop: rejected, no hang");
}

static void test_lldp_vlan(void) {
    printf("LLDP, 802.1Q\n");
    sniff_reset(&S);
    eth(LLDP_MAC, SRV, 0x88CC, 0);
    b16((uint16_t)(1 << 9 | 7)); b8(4); bmem(SRV, 6);            // chassis id (MAC)
    b16((uint16_t)(2 << 9 | 4)); b8(5); bmem("ge1", 3);          // port id
    b16((uint16_t)(3 << 9 | 2)); b16(120);                       // TTL
    b16((uint16_t)(5 << 9 | 9)); bmem("switch-01", 9);           // system name
    b16((uint16_t)(8 << 9 | 12)); b8(5); b8(1); bip(IP_GW); b8(2);
    F[FN++] = 0; F[FN++] = 0; F[FN++] = 0; F[FN++] = 1; b8(0);   // interface numbering, OID length 0
    b16(0);                                                      // end
    feed(1);
    struct host *h = find(SRV);
    check(h && !strcmp(h->name, "switch-01") && h->name_src == 1, "system name");
    check(h && h->has[SRC_LLDP] && ipeq(h->ip[SRC_LLDP], IP_GW), "management address (LLDP)");

    sniff_reset(&S);
    mk_arp(PI, 1, IP_PI, IP_GW, 42);
    feed(1);
    h = find(PI);
    check(h && h->vlan == 42 && h->has[SRC_ARP], "tagged ARP: read through the tag, VLAN 42");
}

static void test_robust(void) {
    printf("Malformed frames\n");
    // every truncation of every kind of frame
    uint8_t keep[1600];
    size_t keepn;
    for (int kind = 0; kind < 5; kind++) {
        switch (kind) {
        case 0: mk_arp(PI, 1, IP_PI, IP_GW, 7); break;
        case 1: dhcp_discover(PI, IP_PI, "chassis-07", 1); break;
        case 2: dhcp_ack(PI, IP_PI, (const uint8_t[4]){255, 255, 0, 0}, IP_GW); break;
        case 3: {
            size_t u = udp4(MDNS_MAC, PI, IP_PI, IP_MDNS, 5353, 5353, 0);
            b16(0); b16(0x8400); b16(0); b16(2); b16(0); b16(0);
            size_t at = FN - u;
            dname("pi-mdns.local");
            b16(1); b16(0x8001); b16(0); b16(120); b16(4); bip(IP_PI);
            rr_a_ptr((uint16_t)at, IP_PI);
            fix_udp();
            break;
        }
        default: udp6(PI, 5353, 5353); b16(0); b16(0x8400); b16(0); b16(1); b16(0); b16(0);
            dname("x.local"); b16(1); b16(1); b16(0); b16(0); b16(4); bip(IP_PI); fix_udp6(); break;
        }
        memcpy(keep, F, FN);
        keepn = FN;
        for (size_t n = 0; n <= keepn; n++) {
            sniff_reset(&S);
            feed_exact(keep, n, 1);
        }
        // corrupt each byte in turn (0x00, 0xFF, 0xC0) at full length
        for (size_t i = 0; i < keepn; i++)
            for (int v = 0; v < 3; v++) {
                memcpy(F, keep, keepn);
                F[i] = (uint8_t)(v == 0 ? 0x00 : v == 1 ? 0xFF : 0xC0);
                sniff_reset(&S);
                feed_exact(F, keepn, 1);
            }
    }
    check(true, "every truncation and single-byte corruption of 5 frame kinds: no fault");
    // random frames
    srand(1);
    sniff_reset(&S);
    for (int k = 0; k < 20000; k++) {
        size_t n = (size_t)(rand() % 1515);
        for (size_t i = 0; i < n; i++) F[i] = (uint8_t)rand();
        if (n > 13 && (k & 1)) { F[12] = 0x08; F[13] = (uint8_t)((k & 2) ? 0x00 : 0x06); }
        feed_exact(F, n, (uint32_t)k);
    }
    check(S.frames == 20000, "20000 random frames read");
    check(S.n <= SNIFF_HOSTS, "host table stays within its 8");
    // too short, multicast source
    sniff_reset(&S);
    sniff_frame(&S, F, 10, 0);
    eth(BCAST, MDNS_MAC, 0x0800, 0);
    feed(0);
    check(S.bad == 2 && S.n == 0, "runt and multicast-source frames: counted bad, no host");
    // more hosts than fit
    sniff_reset(&S);
    for (int i = 0; i < 10; i++) {
        uint8_t m[6] = {0x02, 0, 0, 0, 0, (uint8_t)(i + 1)}, ip[4] = {10, 0, 0, (uint8_t)(i + 1)};
        mk_arp(m, 1, ip, IP_GW, 0);
        feed(0);
    }
    check(S.n == SNIFF_HOSTS && S.dropped_hosts == 2, "10 hosts: 8 kept, 2 frames counted as dropped");
}

// ---- screens --------------------------------------------------------------------------------
static char O[PAGE_ROWS][PAGE_COLS + 1];
static struct view V;
static int draw(int p) { return page_draw(&S, &V, p, O); }
static bool row(int r, const char *want) {
    char w[PAGE_COLS + 1];
    snprintf(w, sizeof w, "%-20s", want);
    bool ok = !strcmp(O[r], w);
    if (!ok) printf("        row %d: \"%s\", want \"%s\"\n", r, O[r], w);
    return ok;
}

static void test_pages(void) {
    printf("Screens\n");
    memset(&V, 0, sizeof V);
    V.fw = "0.1";
    V.vsys = 3.6f;
    sniff_reset(&S);
    int n = draw(0);
    check(n == 2 && row(0, "No Ethernet link") && row(3, "BAT 3.90V"), "nothing, no link: plug-in screen, battery");
    V.link = true;
    V.listen_s = 12;
    draw(0);
    check(row(0, "Listening 12s") && row(1, "Re-plug or power-"), "link, nothing yet: listening");
    draw(1);
    check(row(0, "Link up, 10 Mbit") && row(3, "ipfind1 fw 0.1"), "page 2: status");
    V.usb = true;
    V.chg = CHG_CHARGING;
    draw(0);
    check(row(3, "USB  charging"), "USB: charge state instead of volts");
    V.usb = false;

    // the Pi, fully seen
    dhcp_discover(PI, IP_PI, "chassis-07", 1);
    feed(1000);
    mk_arp(PI, 1, IP_PI, IP_PI, 0);
    feed(1100);
    for (int i = 0; i < 3; i++) {
        mk_arp(PI, 1, IP_PI, IP_GW, 0);
        feed(1200);
    }
    V.now_ms = 5200;
    n = draw(0);
    check(row(0, "192.168.1.47     ARP") && row(1, "GW 192.168.1.1 ?") && row(2, "chassis-07") &&
              row(3, "b8:27:eb:12:34:56 Pi"),
          "main page: IP + source, gateway guess, name, MAC + Pi");
    draw(1);
    check(row(0, "ARP  192.168.1.47") && row(1, "LEAS 192.168.1.47") && row(2, "ASKS 192.168.1.1") &&
              row(3, "NAME chassis-07"),
          "details: each source, the ARP targets, the name");
    draw(2);
    check(row(0, "5 fr, 4s ago"), "details, page 2: frames, age");
    check(n == 4, "pages: main, 2 details, status");
    draw(3);
    check(row(0, "Link up, 10 Mbit") && row(2, "5 frames, 1 hosts"), "last page: status");
    draw(4);
    check(row(0, "192.168.1.47     ARP"), "NEXT wraps to the main page");

    // the DHCP server's ACK: sure gateway, mask
    dhcp_ack(PI, IP_PI, (const uint8_t[4]){255, 255, 255, 0}, IP_GW);
    feed(1300);
    draw(0);
    check(row(1, "GW 192.168.1.1"), "gateway from the ACK: no ?");
    n = draw(1);
    check(row(0, "Host 1 of 2") && row(2, "ACK  192.168.1.47"), "two hosts: details say which; ACK listed second");
    check(n == 7, "pages: Pi main + 3 details, server main + 1 detail, status");

    // a non-Pi with an address seen first: the Pi still leads
    sniff_reset(&S);
    mk_arp(PC, 1, (const uint8_t[4]){10, 1, 1, 5}, (const uint8_t[4]){10, 1, 1, 1}, 0);
    feed(1);
    mk_arp(PI, 1, IP_PI, IP_PI, 0);
    feed(2);
    draw(0);
    check(row(3, "b8:27:eb:12:34:56 Pi"), "Pi first even when seen second");
    int found = -1;
    for (int p = 0; p < 10 && found < 0; p++) {
        draw(p);
        if (!strncmp(O[0], "Host 2 of 2", 11)) found = p;
    }
    check(found > 0, "the other host's details say Host 2 of 2");

    // link-local
    sniff_reset(&S);
    mk_arp(PI, 1, (const uint8_t[4]){169, 254, 10, 20}, (const uint8_t[4]){169, 254, 10, 20}, 0);
    feed(1);
    draw(0);
    check(row(0, "169.254.10.20     LL") && row(1, "link-local: no DHCP"), "link-local: LL, explained");

    // only a MAC so far
    sniff_reset(&S);
    eth(BCAST, PI, 0x88B5, 0);
    feed(1);
    draw(0);
    check(row(0, "IP  waiting...") && row(1, "GW  -") && row(2, "(no name yet)"), "a host with no address yet");

    // long name wraps on the details page
    sniff_reset(&S);
    dhcp_discover(PI, IP_PI, "a-very-long-chassis-hostname-01", 1);
    feed(1);
    draw(0);
    check(row(2, "a-very-long-chassis-"), "main page: name cut at 20");
    draw(1);
    check(row(1, "NAME") && row(2, "a-very-long-chassis-") && row(3, "hostname-01"), "details: name in full");

    // low battery blinks over the MAC line
    V.vsys = 2.9f;
    V.blink = true;
    draw(0);
    check(row(3, "BAT 3.20V LOW"), "low battery: warning in place of the MAC (blink on)");
    V.blink = false;
    draw(0);
    check(row(3, "b8:27:eb:12:34:56 Pi"), "blink off: the MAC");
    draw(-1);
    check(row(0, "Link up, 10 Mbit"), "negative page number wraps (status)");
}

int main(void) {
    test_arp();
    test_dhcp();
    test_mdns();
    test_lldp_vlan();
    test_robust();
    test_pages();
    printf("%s\n", fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
