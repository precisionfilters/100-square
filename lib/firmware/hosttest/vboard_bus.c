// Virtual board: runs a board's real firmware on the PC and serves its RS485
// port over TCP (raw Modbus RTU bytes, exactly what the USB-RS485 adapter
// would carry), so the desktop test program can talk to it with no hardware.
//
// #include'd after main.c and modbus_rtu.c (same translation unit), like
// sim_bus.c, but in real time: watchdog_update(), which every firmware calls
// once per main-loop pass, services the socket and the clock. The board's
// vboard_<board>.c provides its peripherals and calls vb_run(port).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winsock2.h>
#include <windows.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")

static bool pins[30];
uint8_t stub_flash[65536];
PIO pio0_inst;
static uint8_t rxq[4096];
static int rq_h, rq_t;
static uint8_t txcap[1024];
static int tx_n;
static bool txirq;
static void (*isr_fn)(void);
static uint64_t T_us;
static int next_sm;
static SOCKET vb_listen = INVALID_SOCKET, vb_client = INVALID_SOCKET;
static LARGE_INTEGER vb_f, vb_t0;
static void vb_board_tick(void);         // provided by vboard_<board>.c

static uint64_t vb_now_us(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (uint64_t)((t.QuadPart - vb_t0.QuadPart) * 1000000 / vb_f.QuadPart);
}

void gpio_init(uint p) { pins[p] = 0; }
void gpio_set_dir(uint p, bool d) { (void)p; (void)d; }
bool gpio_get(uint p) { return pins[p]; }
void gpio_pull_down(uint p) { (void)p; }
void gpio_pull_up(uint p) { (void)p; }
uint32_t time_us_32(void) { return (uint32_t)T_us; }
absolute_time_t get_absolute_time(void) { return T_us / 1000; }
uint32_t to_ms_since_boot(absolute_time_t t) { return (uint32_t)t; }
int getchar_timeout_us(uint32_t u) { (void)u; return -1; }
bool stdio_init_all(void) { return 1; }
bool stdio_usb_connected(void) { return 0; }   // USB text output off: this is the RS485 view
void watchdog_enable(uint32_t a, bool b) { (void)a; (void)b; }
void sleep_us(uint64_t u) { (void)u; }
uint32_t clock_get_hz(int c) { (void)c; return 125000000; }
void irq_set_exclusive_handler(unsigned n, void (*f)(void)) { (void)n; isr_fn = f; }
void irq_set_enabled(unsigned n, bool e) { (void)n; (void)e; }
uint32_t save_and_disable_interrupts(void) { return 0; }
void restore_interrupts(uint32_t s) { (void)s; }
void flash_range_erase(uint32_t o, size_t n) { memset(stub_flash + o, 0xFF, n); }
void flash_range_program(uint32_t o, const uint8_t *d, size_t n) { memcpy(stub_flash + o, d, n); }
int pio_claim_unused_sm(PIO p, bool r) { (void)p; (void)r; return next_sm++; }
uint pio_add_program(PIO p, const pio_program_t *g) { (void)p; (void)g; return 0; }
void pio_sm_set_pins_with_mask(PIO p, uint s, uint32_t v, uint32_t m) { (void)p; (void)s; (void)v; (void)m; }
void pio_sm_set_pindirs_with_mask(PIO p, uint s, uint32_t v, uint32_t m) { (void)p; (void)s; (void)v; (void)m; }
void pio_sm_set_consecutive_pindirs(PIO p, uint s, uint b, uint n, bool o) { (void)p; (void)s; (void)b; (void)n; (void)o; }
void pio_gpio_init(PIO p, uint g) { (void)p; (void)g; }
void sm_config_set_out_shift(pio_sm_config *c, bool a, bool b, uint t) { (void)c; (void)a; (void)b; (void)t; }
void sm_config_set_in_shift(pio_sm_config *c, bool a, bool b, uint t) { (void)c; (void)a; (void)b; (void)t; }
void sm_config_set_out_pins(pio_sm_config *c, uint a, uint b) { (void)c; (void)a; (void)b; }
void sm_config_set_sideset_pins(pio_sm_config *c, uint a) { (void)c; (void)a; }
void sm_config_set_set_pins(pio_sm_config *c, uint a, uint b) { (void)c; (void)a; (void)b; }
void sm_config_set_in_pins(pio_sm_config *c, uint a) { (void)c; (void)a; }
void sm_config_set_jmp_pin(pio_sm_config *c, uint a) { (void)c; (void)a; }
void sm_config_set_fifo_join(pio_sm_config *c, enum pio_fifo_join j) { (void)c; (void)j; }
void sm_config_set_mov_status(pio_sm_config *c, enum pio_mov_status_type t, uint n) { (void)c; (void)t; (void)n; }
void pio_sm_init(PIO p, uint s, uint o, const pio_sm_config *c) { (void)p; (void)s; (void)o; (void)c; }
void pio_sm_set_enabled(PIO p, uint s, bool e) { (void)p; (void)s; (void)e; }
void pio_sm_set_clkdiv(PIO p, uint s, float d) { (void)p; (void)s; (void)d; }
void pio_sm_clkdiv_restart(PIO p, uint s) { (void)p; (void)s; }
bool pio_sm_is_rx_fifo_empty(PIO p, uint s) { (void)p; (void)s; return rq_h == rq_t; }
uint32_t pio_sm_get(PIO p, uint s) {
    (void)p; (void)s;
    uint8_t b = rxq[rq_h];
    rq_h = (rq_h + 1) % (int)sizeof rxq;
    return (uint32_t)b << 24 | 0x00ABCDu;    // data in the top byte, as the PIO RX program leaves it
}
bool pio_sm_is_tx_fifo_full(PIO p, uint s) { (void)p; (void)s; return false; }
bool pio_sm_is_tx_fifo_empty(PIO p, uint s) { (void)p; (void)s; return true; }
void pio_sm_put(PIO p, uint s, uint32_t v) { (void)p; (void)s; if (tx_n < (int)sizeof txcap) txcap[tx_n++] = (uint8_t)v; }
void pio_set_irq0_source_enabled(PIO p, enum pio_interrupt_source src, bool e) {
    (void)p;
    if (src == pis_sm0_tx_fifo_not_full + tx_sm) txirq = e;
}

// Called once per firmware main-loop pass.
void watchdog_update(void) {
    T_us = vb_now_us();
    if (vb_client == INVALID_SOCKET) {
        SOCKET c = accept(vb_listen, NULL, NULL);
        if (c != INVALID_SOCKET) {
            u_long nb = 1;
            ioctlsocket(c, FIONBIO, &nb);
            vb_client = c;
            fprintf(stderr, "vboard: client connected\n");
        }
    } else {
        uint8_t buf[512];
        int n = recv(vb_client, (char *)buf, sizeof buf, 0);
        if (n > 0) {
            for (int i = 0; i < n; i++) {
                rxq[rq_t] = buf[i];
                rq_t = (rq_t + 1) % (int)sizeof rxq;
            }
            isr_fn();                          // RX FIFO not empty
        } else if (n == 0 || WSAGetLastError() != WSAEWOULDBLOCK) {
            closesocket(vb_client);
            vb_client = INVALID_SOCKET;
            fprintf(stderr, "vboard: client gone\n");
        }
    }
    while (txirq) isr_fn();                    // TX FIFO not full -> the ISR feeds it
    if (tx_n && vb_client != INVALID_SOCKET) send(vb_client, (const char *)txcap, tx_n, 0);
    tx_n = 0;
    vb_board_tick();
    Sleep(1);                                  // about 1 ms per pass, like a busy Pico loop
}

static void vb_start(int port) {
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    timeBeginPeriod(1);
    QueryPerformanceFrequency(&vb_f);
    QueryPerformanceCounter(&vb_t0);
    memset(stub_flash, 0xFF, sizeof stub_flash);
    vb_listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // this PC only
    BOOL yes = 1;
    setsockopt(vb_listen, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof yes);
    if (bind(vb_listen, (struct sockaddr *)&a, sizeof a) || listen(vb_listen, 1)) {
        fprintf(stderr, "vboard: can't listen on 127.0.0.1:%d\n", port);
        exit(1);
    }
    u_long nb = 1;
    ioctlsocket(vb_listen, FIONBIO, &nb);
    fprintf(stderr, "vboard: listening on 127.0.0.1:%d\n", port);
}
