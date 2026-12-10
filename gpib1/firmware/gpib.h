// gpib1: IEEE-488 controller-in-charge, bit-banged. The bridge is always the
// system controller at address 0 and talks to one instrument at a time.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    GPIB_OK = 0,
    GPIB_ENOLISTEN = -1,   // nobody is listening (no instrument, or not at that address)
    GPIB_ETIMEOUT = -2,    // the handshake stopped
    GPIB_EABORT = -3,      // hal_idle() asked to stop
    GPIB_ENODEV = -4,      // gpib_find: no instrument on the bus
};

// gpib_read stops at the END message (EOI) and, with GPIB_END_LF, also after
// a line feed. SCPI instruments always send EOI, so EOI alone is binary-safe.
#define GPIB_END_EOI 0
#define GPIB_END_LF 1

void gpib_init(void);          // pins to idle, IFC, REN on
void gpib_ifc(void);           // interface clear: unaddresses everything
void gpib_ren(bool on);

// send n bytes to the instrument at addr; EOI on the last byte if eoi
int gpib_write(int addr, const void *buf, size_t n, bool eoi, uint32_t tmo_us);

// read up to max bytes from the instrument at addr. *got = bytes read; *ended
// = the instrument signalled the end (EOI, or LF with GPIB_END_LF), false if
// the buffer filled first (call again for the rest). tmo_us applies to each byte.
int gpib_read(int addr, void *buf, size_t max, size_t *got, bool *ended, int end_mode,
              uint32_t tmo_us);

// find the instruments: *mask gets bit a for each listener at address a
// (1-30), *first the lowest. GPIB_ENODEV if there is none.
int gpib_find(int *first, uint32_t *mask);

int gpib_sdc(int addr);                   // selected device clear
int gpib_get(int addr);                   // group execute trigger
int gpib_gtl(int addr);                   // go to local
int gpib_spoll(int addr, uint8_t *stb);   // serial poll
bool gpib_srq(void);                      // SRQ line asserted
const char *gpib_strerror(int r);
