// Host test: usb_io_tc firmware 2.0 Modbus thermocouple registers + USB T?/J?.
#define main fw_main
#include "main.c"
#undef main
#include "modbus_rtu.c"
#include "sim_bus.c"

static uint32_t frames[4];
static int selected = -1;
spi_inst_t *spi0_inst;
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
    uint32_t w = frames[selected];
    for (size_t i = 0; i < n; i++) dst[i] = (uint8_t)(w >> (24 - 8 * i));
    return (int)n;
}
static uint32_t frame(int quarter, int sixteenth, int fault) {
    uint32_t w = ((uint32_t)(quarter & 0x3FFF) << 18) | ((uint32_t)(sixteenth & 0xFFF) << 4);
    if (fault) w |= 0x10000u | (uint32_t)fault;
    return w;
}
static int16_t reg(int i) { return (int16_t)((txcap[3 + 2 * i] << 8) | txcap[4 + 2 * i]); }

int main(void) {
    memset(stub_flash, 0xFF, sizeof stub_flash);
    io_init();
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    // Chip readings, then the linearised value (NIST type K, worked in Python):
    frames[0] = frame(93, 400, 0);        // chip +23.25 C, CJ 25.00 -> 23.20
    frames[1] = frame(-1, -16, 0);        // chip -0.25 C,  CJ -1.00 -> -0.21
    frames[2] = frame(5400, 381, 0);      // chip +1350.00 C, CJ 23.8125 -> 1396.08
    frames[3] = frame(0, 392, 1);         // open, CJ 24.50
    in_stable = 0x81;
    {   uint8_t r[] = {1, 4, 0, 0, 0, 13};
        bus("FC4 read IR0-12", r, 6);
        check(tx_n == 5 + 26, "13 registers");
        printf("   IR: ");
        for (int i = 0; i < 13; i++) printf("%d ", reg(i));
        printf("\n");
        check(reg(0) == 0x81, "IR0 inputs 81");
        check(reg(1) == 232 && reg(2) == -2 && reg(3) == 13961 && reg(4) == -32768,
              "temps 23.2, -0.2, 1396.1 (linearised), fault");
        check(reg(5) == 0 && reg(6) == 0 && reg(7) == 0 && reg(8) == 1, "faults 0 0 0 open");
        check(reg(9) == 2500 && reg(10) == -100 && reg(11) == 2381 && reg(12) == 2450,
              "cold junctions 25.00 -1.00 23.81 24.50"); }
    // The MAX31855's straight-line error, taken out (true temps, CJ 25.00 C):
    frames[0] = frame(-568, 400, 0);      // chip -142.00 -> -200.05
    frames[1] = frame(987, 400, 0);       // chip  246.75 ->  249.99
    frames[2] = frame(2826, 400, 0);      // chip  706.50 ->  700.00
    {   uint8_t r[] = {1, 4, 0, 1, 0, 3};
        bus("FC4 read IR1-3 (NIST linearisation)", r, 6);
        check(reg(0) == -2001 && reg(1) == 2500 && reg(2) == 7000,
              "-200.1, 250.0, 700.0 C (chip said -142.0, 246.8, 706.5)"); }
    frames[1] = frame(0, 400, 2);
    frames[2] = frame(0, 400, 4);
    frames[3] = 0;
    {   uint8_t r[] = {1, 4, 0, 5, 0, 4};
        bus("FC4 read IR5-8 (faults)", r, 6);
        check(reg(0) == 0 && reg(1) == 2 && reg(2) == 4 && reg(3) == 8, "0 SCG SCV no-reply"); }
    {   uint8_t r[] = {1, 4, 0, 12, 0, 2};
        bus("FC4 read IR12-13 (13 missing)", r, 6);
        uint8_t w[] = {1, 0x84, 2};
        check(reply_is(w, 3), "exception 02"); }
    {   uint8_t r[] = {1, 6, 0, 0, 1, 0};
        bus("FC6 HR0 = 0100 (only 8 outputs)", r, 6);
        uint8_t w[] = {1, 0x86, 3};
        check(reply_is(w, 3), "exception 03"); }
    {   uint8_t r[] = {1, 15, 0, 0, 0, 8, 1, 0xA5};
        bus("FC15 coils 0-7 = A5", r, 8);
        check(outputs == 0xA5, "outputs A5"); }
    {   uint8_t r[] = {1, 2, 0, 0, 0, 8};
        bus("FC2 read inputs 0-7", r, 6);
        uint8_t w[] = {1, 2, 1, 0x81};
        check(reply_is(w, 4), "81"); }
    usb("T?");
    usb("J?");
    usb("M?");
    usb("V?");
    printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails != 0;
}
