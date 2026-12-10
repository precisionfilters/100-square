// gpib1: IEEE-488 controller, bit-banged over the SN75160B / SN75161B.
//
// Transceiver directions (gpib1 DESIGN.md, "GPIB interface"): U3's DC is tied
// low, so ATN, REN and IFC always transmit and SRQ always receives. TE (both
// chips) picks the rest:
//   TE high (talk):   DIO, DAV, EOI transmit; NRFD, NDAC receive
//   TE low (listen):  DIO, DAV receive; NRFD, NDAC transmit;
//                     EOI transmits while ATN is asserted, receives otherwise
// A pin in the receive direction is driven by its transceiver, so the code
// never asserts it (the 470R resistors would limit the fight, but it's wrong).
// Reading a transmit-direction pin gives back the bridge's own level, which is
// why NDAC (listener check) can only be read with TE high.
//
// Idle state between operations: TE high, ATN released, REN asserted.
#include "gpib.h"

#include "gpib_hal.h"

#define MY_ADDR 0
#define UNL 0x3F
#define UNT 0x5F
#define GTL 0x01
#define SDC 0x04
#define GET 0x08
#define SPE 0x18
#define SPD 0x19
#define LAD(a) (0x20 | (a))
#define TAD(a) (0x40 | (a))

#define T1_US 2               // data settle before DAV (T1 >= 2 us without HS488)
#define CMD_TMO_US 100000u    // bytes under ATN: every device answers in microseconds
#define FIND_WAIT_US 1500u    // an unaddressed device lets go of NDAC well within this

static bool talking;

static void to_talk(void) {
    hal_assert(L_NRFD, false);   // about to become receive pins
    hal_assert(L_NDAC, false);
    hal_te(true);
    talking = true;
    hal_data_out(0);             // DIO driven false, not floating into U2
}

static void to_listen(void) {    // call with ATN asserted, so EOI stays ours
    hal_assert(L_DAV, false);
    hal_assert(L_EOI, false);
    hal_data_in();
    hal_te(false);
    talking = false;
    hal_assert(L_NRFD, true);    // not ready yet
    hal_assert(L_NDAC, true);
}

static bool wait_line(int line, bool want, uint32_t tmo_us, int *err) {
    uint32_t t0 = hal_us();
    while (hal_read(line) != want) {
        if ((uint32_t)(hal_us() - t0) > tmo_us) {
            *err = GPIB_ETIMEOUT;
            return false;
        }
        if (hal_idle()) {
            *err = GPIB_EABORT;
            return false;
        }
    }
    return true;
}

// back to idle after an error
static void recover(void) {
    hal_assert(L_DAV, false);
    hal_assert(L_EOI, false);
    if (!talking) {
        hal_assert(L_ATN, true);
        to_talk();
    }
    hal_data_out(0);
    hal_assert(L_ATN, false);
}

// source handshake for one byte (TE high)
static int put_byte(uint8_t b, bool eoi, uint32_t tmo_us) {
    int err = GPIB_OK;
    // an active acceptor always holds NRFD or NDAC; neither = nobody listening
    if (!hal_read(L_NDAC) && !hal_read(L_NRFD)) return GPIB_ENOLISTEN;
    hal_data_out(b);
    if (eoi) hal_assert(L_EOI, true);
    if (!wait_line(L_NRFD, false, tmo_us, &err)) return err;
    hal_delay_us(T1_US);
    hal_assert(L_DAV, true);
    if (!wait_line(L_NDAC, false, tmo_us, &err)) return err;
    hal_assert(L_DAV, false);
    if (eoi) hal_assert(L_EOI, false);
    hal_activity(false);
    return GPIB_OK;
}

// command bytes under ATN; ATN stays asserted afterwards
static int command(const uint8_t *c, int n) {
    if (!talking) to_talk();
    hal_assert(L_ATN, true);
    hal_delay_us(5);
    for (int k = 0; k < n; k++) {
        int r = put_byte(c[k], false, CMD_TMO_US);
        if (r) return r;
    }
    return GPIB_OK;
}

void gpib_ren(bool on) { hal_assert(L_REN, on); }

void gpib_ifc(void) {
    hal_assert(L_ATN, false);
    to_talk();
    hal_assert(L_IFC, true);
    hal_delay_us(150);   // >= 100 us
    hal_assert(L_IFC, false);
}

void gpib_init(void) {
    hal_data_in();
    for (int l = L_REN; l <= L_SRQ; l++) hal_assert(l, false);
    to_talk();
    gpib_ifc();
    gpib_ren(true);
}

int gpib_write(int addr, const void *buf, size_t n, bool eoi, uint32_t tmo_us) {
    const uint8_t c[] = {UNL, TAD(MY_ADDR), LAD((uint8_t)addr)};
    int r = command(c, 3);
    if (r == GPIB_OK) {
        hal_assert(L_ATN, false);
        hal_delay_us(5);
        const uint8_t *p = buf;
        for (size_t k = 0; k < n && r == GPIB_OK; k++) r = put_byte(p[k], eoi && k == n - 1, tmo_us);
    }
    if (r) recover();
    else hal_data_out(0);
    return r;
}

int gpib_read(int addr, void *buf, size_t max, size_t *got, bool *ended, int end_mode,
              uint32_t tmo_us) {
    uint8_t *p = buf;
    *got = 0;
    *ended = false;
    const uint8_t c[] = {UNL, LAD(MY_ADDR), TAD((uint8_t)addr)};
    int r = command(c, 3);
    if (r) {
        recover();
        return r;
    }
    to_listen();
    hal_assert(L_ATN, false);
    while (*got < max) {
        hal_assert(L_NRFD, false);                       // ready for data
        if (!wait_line(L_DAV, true, tmo_us, &r)) break;
        hal_assert(L_NRFD, true);
        uint8_t b = hal_data_read();
        bool eoi = hal_read(L_EOI);
        hal_assert(L_NDAC, false);                       // accepted
        if (!wait_line(L_DAV, false, tmo_us, &r)) break;
        hal_assert(L_NDAC, true);
        hal_activity(true);
        p[(*got)++] = b;
        if (eoi || (end_mode == GPIB_END_LF && b == '\n')) {
            *ended = true;
            break;
        }
    }
    // take control back: NRFD is held, so the talker can't start another byte
    hal_assert(L_NRFD, true);
    hal_assert(L_NDAC, true);
    hal_assert(L_ATN, true);
    hal_delay_us(5);
    to_talk();
    const uint8_t u[] = {UNT};
    int r2 = command(u, 1);
    hal_assert(L_ATN, false);
    return r ? r : r2;
}

int gpib_find(int *first, uint32_t *mask) {
    *mask = 0;
    *first = 0;
    for (int a = 1; a <= 30; a++) {
        const uint8_t c[] = {UNL, LAD((uint8_t)a)};
        int r = command(c, 2);
        if (r) {          // no acceptor even under ATN: the bus is empty (or dead)
            recover();
            return r == GPIB_ENOLISTEN ? GPIB_ENODEV : r;
        }
        hal_assert(L_ATN, false);
        // only an addressed listener keeps holding NDAC once ATN goes away
        uint32_t t0 = hal_us();
        bool held = true;
        while ((uint32_t)(hal_us() - t0) < FIND_WAIT_US)
            if (!hal_read(L_NDAC)) {
                held = false;
                break;
            }
        if (held) {
            *mask |= 1u << a;
            if (!*first) *first = a;
        }
    }
    const uint8_t u[] = {UNL};
    int r = command(u, 1);
    hal_assert(L_ATN, false);
    if (r) return r;
    return *mask ? GPIB_OK : GPIB_ENODEV;
}

static int addressed_cmd(int addr, uint8_t what) {
    const uint8_t c[] = {UNL, LAD((uint8_t)addr), what};
    int r = command(c, 3);
    if (r) recover();
    else hal_assert(L_ATN, false);
    return r;
}

int gpib_sdc(int addr) { return addressed_cmd(addr, SDC); }
int gpib_get(int addr) { return addressed_cmd(addr, GET); }
int gpib_gtl(int addr) { return addressed_cmd(addr, GTL); }

int gpib_spoll(int addr, uint8_t *stb) {
    const uint8_t c[] = {UNL, LAD(MY_ADDR), SPE, TAD((uint8_t)addr)};
    int r = command(c, 4);
    if (r) {
        recover();
        return r;
    }
    to_listen();
    hal_assert(L_ATN, false);
    hal_assert(L_NRFD, false);
    if (wait_line(L_DAV, true, CMD_TMO_US, &r)) {
        hal_assert(L_NRFD, true);
        *stb = hal_data_read();
        hal_assert(L_NDAC, false);
        if (wait_line(L_DAV, false, CMD_TMO_US, &r)) hal_assert(L_NDAC, true);
    }
    hal_assert(L_NRFD, true);
    hal_assert(L_NDAC, true);
    hal_assert(L_ATN, true);
    hal_delay_us(5);
    to_talk();
    const uint8_t u[] = {SPD, UNT};
    int r2 = command(u, 2);
    hal_assert(L_ATN, false);
    return r ? r : r2;
}

bool gpib_srq(void) { return hal_read(L_SRQ); }

const char *gpib_strerror(int r) {
    switch (r) {
    case GPIB_OK: return "ok";
    case GPIB_ENOLISTEN: return "no listener";
    case GPIB_ETIMEOUT: return "timeout";
    case GPIB_EABORT: return "aborted";
    case GPIB_ENODEV: return "no instrument";
    default: return "error";
    }
}
