// sniff: what the hosts on the link say about themselves, read from raw
// Ethernet frames (no FCS). Plain C, no Pico SDK: host-tested on synthetic
// frames (lib/firmware/hosttest/test_ipfind1.c).
//
// Every frame is credited to its Ethernet source MAC. For each host it keeps
// one IPv4 address per source (see enum src), its likely gateway, its name,
// the netmask and router a DHCP server gave it, and LLDP's system name.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SNIFF_HOSTS 8
#define SNIFF_NAME 64     // longest name kept (DNS labels are 63)
#define SNIFF_GWC 4       // ARP targets counted per host

// Where an address came from, best first. sniff_best_ip() takes the first one
// the host has.
enum src {
    SRC_ARP,       // ARP sender address (request, reply or announcement): in use now
    SRC_ACK,       // a DHCP server's ACK to it (yiaddr): its lease
    SRC_PKT,       // the source address of its IPv4 packets
    SRC_MDNS,      // an mDNS A record it sends for its own name
    SRC_LLDP,      // LLDP management address
    SRC_PROBE,     // ARP probe (sender 0.0.0.0, RFC 5227): the address it is about to take
    SRC_LEASE,     // DHCP DISCOVER / REQUEST option 50: the last lease it remembers
    SRC_N
};
extern const char *const SRC_TAG[SRC_N];   // 4 characters at most, for the display

struct host {
    uint8_t mac[6];
    uint8_t ip[SRC_N][4];
    bool has[SRC_N];
    uint8_t gwc_ip[SNIFF_GWC][4];   // addresses it ARPs for (not its own), and how often
    uint16_t gwc_n[SNIFF_GWC];
    uint8_t router[4], mask[4];     // from a DHCP ACK (option 3, option 1)
    bool has_router, has_mask;
    char name[SNIFF_NAME];          // hostname: DHCP option 12 / 81, else mDNS, else LLDP
    uint8_t name_src;               // 0 none, 1 LLDP, 2 mDNS, 3 DHCP (a better source replaces it)
    uint16_t vlan;                  // 802.1Q VLAN id of its last tagged frame, 0 = untagged
    uint32_t frames;
    uint32_t first_ms, last_ms;
};

struct sniff {
    struct host h[SNIFF_HOSTS];
    int n;                          // hosts in h
    uint32_t frames;                // all frames seen
    uint32_t dropped_hosts;         // frames from hosts that didn't fit
    uint32_t bad;                   // frames too short or malformed (counted, then ignored)
};

void sniff_reset(struct sniff *s);
void sniff_frame(struct sniff *s, const uint8_t *f, size_t n, uint32_t now_ms);

// best address and its source; false if the host has none yet
bool sniff_best_ip(const struct host *h, uint8_t ip[4], enum src *from);
// the router from a DHCP ACK (sure = true), else the address it ARPs for most (a guess)
bool sniff_gateway(const struct host *h, uint8_t ip[4], bool *sure);
// the host to show first: a Raspberry Pi with an address, then any host with an
// address, then any host; ties go to the one seen first. -1 if none
int sniff_primary(const struct sniff *s);
bool sniff_is_pi(const uint8_t mac[6]);
bool sniff_link_local(const uint8_t ip[4]);   // 169.254.0.0/16
