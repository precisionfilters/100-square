// Virtual tc4: the real firmware, its RS485 port on TCP (default 5022).
// Loopback: IN n follows OUT n. Thermocouples: TC1 23.25 C, TC2 100.00 C,
// TC3 open (fault), TC4 -5.50 C; every cold junction 24.0 C.
#define main fw_main
#include "main.c"
#undef main
#define send mb_rtu_send        // modbus_rtu.c has a static send(); winsock has one too
#include "modbus_rtu.c"
#undef send
#include "vboard_bus.c"

static int selected = -1;
spi_inst_t *spi0_inst;
static uint32_t frame(int quarter, int sixteenth, int fault) {
    uint32_t w = ((uint32_t)(quarter & 0x3FFF) << 18) | ((uint32_t)(sixteenth & 0xFFF) << 4);
    if (fault) w |= 0x10000u | (uint32_t)fault;
    return w;
}
static uint32_t frames[4];
void gpio_put(uint p, bool v) {
    pins[p] = v;
    for (int i = 0; i < 4; i++)
        if (TC_CS[i] == p && !v) selected = i;
}
unsigned spi_init(spi_inst_t *s, unsigned b) { (void)s; return b; }
void spi_set_format(spi_inst_t *s, unsigned a, int b, int c, int d) { (void)s; (void)a; (void)b; (void)c; (void)d; }
void gpio_set_function(unsigned p, int f) { (void)p; (void)f; }
int spi_read_blocking(spi_inst_t *s, uint8_t r, uint8_t *dst, size_t n) {
    (void)s; (void)r;
    uint32_t w = selected >= 0 ? frames[selected] : 0;
    for (size_t i = 0; i < n; i++) dst[i] = (uint8_t)(w >> (24 - 8 * i));
    return (int)n;
}
static void vb_board_tick(void) {
    for (int i = 0; i < N_IN; i++) pins[IN_PINS[i]] = pins[OUT_PINS[i]];
}
int main(int argc, char **argv) {
    frames[0] = frame(93, 384, 0);        // 23.25 C
    frames[1] = frame(400, 384, 0);       // 100.00 C
    frames[2] = frame(0, 384, 1);         // open
    frames[3] = frame(-22, 384, 0);       // -5.50 C
    vb_start(argc > 1 ? atoi(argv[1]) : 5022);
    return fw_main();
}
