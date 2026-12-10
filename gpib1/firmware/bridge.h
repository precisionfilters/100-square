// gpib1 bridge: one network/console line in, the instrument's reply out.
// Pure C over gpib.h; no Pico SDK, host-tested.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "settings.h"

#define BRIDGE_VERSION "1.0"
#define BRIDGE_LINE_MAX 8192   // longest command line (an arb waveform as text is long)

enum { DEV_NONE, DEV_SCPI, DEV_HPIB, DEV_3458 };

typedef void (*bridge_out_fn)(const char *s, size_t n);

void bridge_init(const struct settings *s);   // keeps the pointer; call gpib_init() first
void bridge_power(bool ok);                   // false: the transceivers have no 5 V
int bridge_find(void);                        // find and identify the instrument: DEV_*
int bridge_kind(void);
int bridge_addr(void);
const char *bridge_idn(void);

// Run one line. Replies go to out, ending in "\n". interactive (telnet,
// console): also print "!ERR ..." for bridge errors this line caused.
void bridge_line(const char *line, bridge_out_fn out, bool interactive);

// Line assembly for the TCP ports and the console. Ends a line at LF, CR,
// CR LF or CR NUL; with telnet, drops IAC option sequences.
struct linebuf {
    char buf[BRIDGE_LINE_MAX + 1];
    size_t n;
    uint8_t iac;     // telnet IAC parser state
    bool cr;         // last character was CR
    bool over;       // line too long: dropping it
};
void linebuf_reset(struct linebuf *lb);
bool linebuf_put(struct linebuf *lb, uint8_t c, bool telnet);   // true: buf holds a line
