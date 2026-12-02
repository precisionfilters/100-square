// Simulated Pico hardware + RS485 bus for host tests of the Modbus firmware.
// #include'd after main.c and modbus_rtu.c (same translation unit).
static bool pins[30];
uint8_t stub_flash[65536];
PIO pio0_inst;
static uint8_t rxq[1024];
static int rq_h, rq_t;
static uint8_t txcap[512];
static int tx_n;
static bool txirq;
static void (*isr_fn)(void);
static uint32_t T_us;
static int next_sm;

void gpio_init(uint p) { pins[p] = 0; }
void gpio_set_dir(uint p, bool d) { (void)p; (void)d; }
bool gpio_get(uint p) { return pins[p]; }
void gpio_pull_down(uint p) { (void)p; }
void gpio_pull_up(uint p) { (void)p; }
uint32_t time_us_32(void) { return T_us; }
absolute_time_t get_absolute_time(void) { return T_us / 1000; }
uint32_t to_ms_since_boot(absolute_time_t t) { return (uint32_t)t; }
int getchar_timeout_us(uint32_t u) { (void)u; return -1; }
bool stdio_init_all(void) { return 1; }
bool stdio_usb_connected(void) { return 1; }
void watchdog_enable(uint32_t a, bool b) { (void)a; (void)b; }
void watchdog_update(void) {}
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
static float last_div;
void pio_sm_set_clkdiv(PIO p, uint s, float d) { (void)p; (void)s; last_div = d; }
void pio_sm_clkdiv_restart(PIO p, uint s) { (void)p; (void)s; }
bool pio_sm_is_rx_fifo_empty(PIO p, uint s) { (void)p; (void)s; return rq_h == rq_t; }
uint32_t pio_sm_get(PIO p, uint s) {
    (void)p; (void)s;
    uint8_t b = rxq[rq_h];
    rq_h = (rq_h + 1) % (int)sizeof rxq;     // a ring: tests may send any number of requests
    return (uint32_t)b << 24 | 0x00ABCDu;
}
bool pio_sm_is_tx_fifo_full(PIO p, uint s) { (void)p; (void)s; return false; }
bool pio_sm_is_tx_fifo_empty(PIO p, uint s) { (void)p; (void)s; return true; }
void pio_sm_put(PIO p, uint s, uint32_t v) { (void)p; (void)s; txcap[tx_n++] = (uint8_t)v; }
void pio_set_irq0_source_enabled(PIO p, enum pio_interrupt_source src, bool e) {
    (void)p;
    if (src == pis_sm0_tx_fifo_not_full + tx_sm) txirq = e;
}

static int fails;
static void check(bool ok, const char *what) {
    printf("  %s  %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) fails++;
}

// Put a request on the bus (CRC appended), let the frame time out, run the
// firmware and collect the reply bytes.
static int bus(const char *label, const uint8_t *req, int n) {
    uint16_t c = crc16(req, (size_t)n);
    for (int i = 0; i < n; i++) { rxq[rq_t] = req[i]; rq_t = (rq_t + 1) % (int)sizeof rxq; }
    rxq[rq_t] = (uint8_t)c; rq_t = (rq_t + 1) % (int)sizeof rxq;
    rxq[rq_t] = (uint8_t)(c >> 8); rq_t = (rq_t + 1) % (int)sizeof rxq;
    isr_fn();                              // RX FIFO not empty
    tx_n = 0;
    mb_poll();                             // too early: frame not finished yet
    if (tx_n) check(false, "replied before 3.5 char of silence");
    T_us += 12000;
    mb_poll();
    while (txirq) isr_fn();                // TX FIFO not full -> feed it
    T_us += 1000;
    mb_poll();                             // apply any pending baud change
    printf("%-34s ->", label);
    for (int i = 0; i < tx_n; i++) printf(" %02X", txcap[i]);
    if (!tx_n) printf(" (no reply)");
    printf("\n");
    if (tx_n) check(crc16(txcap, (size_t)tx_n) == 0, "reply CRC");
    return tx_n;
}

static bool reply_is(const uint8_t *want, int n) {
    if (tx_n != n + 2) return false;
    return memcmp(txcap, want, (size_t)n) == 0;
}

static void usb(const char *cmd) {
    char b[64];
    strcpy(b, cmd);
    printf("USB %-12s <- ", cmd);
    fflush(stdout);
    handle_line(b);
}
