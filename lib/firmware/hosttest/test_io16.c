// Host test: usb_io firmware 2.0 Modbus RTU + USB commands.
#define main fw_main
#include "main.c"
#undef main
#include "modbus_rtu.c"
#include "sim_bus.c"

void gpio_put(uint p, bool v) { pins[p] = v; }

static uint16_t out_pins(void) {          // read OUT1-16 back from the GPIO levels
    uint16_t v = 0;
    for (int i = 0; i < N_OUT; i++) v |= (uint16_t)(pins[OUT_PINS[i]] << i);
    return v;
}

int main(void) {
    memset(stub_flash, 0xFF, sizeof stub_flash);
    io_init();
    mb_init(RS485_TX, RS485_RX, RS485_DE, FW_VERSION_REG);
    check(tx_sm == 0 && rx_sm == 1, "two state machines claimed");
    check(mb_address() == 1 && mb_baud() == 19200, "defaults: address 1, 19200");
    check(t35_us == 2005, "t3.5 at 19200 = 2005 us");
    printf("  clkdiv at 19200 = %.3f (125 MHz / 8 / 19200 = 813.802)\n", last_div);

    // known-answer CRC: 01 03 00 00 00 0A -> CRC C5CD (sent CD C5)
    uint8_t ka[] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x0A};
    check(crc16(ka, 6) == 0xCDC5, "CRC of 01 03 00 00 00 0A is sent as C5 CD");

    {   uint8_t r[] = {1, 15, 0, 0, 0, 16, 2, 0x05, 0x81};      // FC15: OUT1, OUT3, OUT9, OUT16
        bus("FC15 write coils 0-15 = 8105", r, 9);
        uint8_t w[] = {1, 15, 0, 0, 0, 16};
        check(reply_is(w, 6), "echo start + count");
        check(outputs == 0x8105 && out_pins() == 0x8105, "outputs 8105 on the GPIOs"); }
    {   uint8_t r[] = {1, 1, 0, 0, 0, 16};
        bus("FC1 read coils 0-15", r, 6);
        uint8_t w[] = {1, 1, 2, 0x05, 0x81};
        check(reply_is(w, 5), "coil bits 05 81"); }
    {   uint8_t r[] = {1, 5, 0, 3, 0xFF, 0};
        bus("FC5 coil 3 (OUT4) on", r, 6);
        check(reply_is(r, 6) && outputs == 0x810D, "echo, OUT4 on"); }
    {   uint8_t r[] = {1, 5, 0, 3, 0x12, 0x34};
        bus("FC5 bad value", r, 6);
        uint8_t w[] = {1, 0x85, 3};
        check(reply_is(w, 3), "exception 03"); }
    {   uint8_t r[] = {1, 1, 0, 10, 0, 7};
        bus("FC1 read coils 10-16 (one too far)", r, 6);
        uint8_t w[] = {1, 0x81, 2};
        check(reply_is(w, 3), "exception 02"); }
    in_stable = 0x45;                                            // IN1, IN3, IN7
    {   uint8_t r[] = {1, 2, 0, 0, 0, 7};
        bus("FC2 read discrete inputs 0-6", r, 6);
        uint8_t w[] = {1, 2, 1, 0x45};
        check(reply_is(w, 4), "input bits 45"); }
    {   uint8_t r[] = {1, 2, 0, 0, 0, 8};
        bus("FC2 read 8 inputs (only 7)", r, 6);
        uint8_t w[] = {1, 0x82, 2};
        check(reply_is(w, 3), "exception 02"); }
    {   uint8_t r[] = {1, 6, 0, 1, 0, 50};
        bus("FC6 HR1 watchdog = 5.0 s", r, 6);
        check(reply_is(r, 6) && comm_timeout_ms == 5000, "comm_timeout_ms 5000"); }
    {   uint8_t r[] = {1, 6, 0, 2, 0x4E, 0x20};
        bus("FC6 HR2 debounce = 20000 (too big)", r, 6);
        uint8_t w[] = {1, 0x86, 3};
        check(reply_is(w, 3) && debounce_ms == 20, "exception 03, unchanged"); }
    {   uint8_t r[] = {1, 3, 0, 0, 0, 3};
        bus("FC3 read HR0-2", r, 6);
        uint8_t w[] = {1, 3, 6, 0x81, 0x0D, 0, 50, 0, 20};
        check(reply_is(w, 9), "810D, 50, 20"); }
    {   uint8_t r[] = {1, 3, 0, 2, 0, 2};
        bus("FC3 read HR2-3 (HR3 missing)", r, 6);
        uint8_t w[] = {1, 0x83, 2};
        check(reply_is(w, 3), "exception 02"); }
    {   uint8_t r[] = {1, 16, 0, 0, 0, 1, 2, 0x00, 0x42};
        bus("FC16 HR0 = 0042", r, 9);
        uint8_t w[] = {1, 16, 0, 0, 0, 1};
        check(reply_is(w, 6) && out_pins() == 0x0042, "outputs 0042"); }
    {   uint8_t r[] = {1, 4, 0, 0, 0, 1};
        bus("FC4 read IR0", r, 6);
        uint8_t w[] = {1, 4, 2, 0, 0x45};
        check(reply_is(w, 5), "inputs 0045"); }
    mb_set_board_id(MB_BOARD_IO16);                              // as main() does
    {   uint8_t r[] = {1, 4, 0, 100, 0, 4};
        bus("FC4 read IR100-103", r, 6);
        check(tx_n == 13 && txcap[3] == 2 && txcap[4] == 1, "version 0201");
        check(txcap[9] == 0 && txcap[10] == MB_BOARD_IO16, "board type 1 (io16)"); }
    {   uint8_t r[] = {1, 4, 0, 100, 0, 5};
        bus("FC4 read IR100-104 (one too far)", r, 6);
        uint8_t w[] = {1, 0x84, 2};
        check(reply_is(w, 3), "exception 02"); }
    {   uint8_t r[] = {1, 0x2B, 0x0E, 1, 0};
        bus("FC43 (not supported)", r, 5);
        uint8_t w[] = {1, 0xAB, 1};
        check(reply_is(w, 3), "exception 01"); }
    {   uint32_t bad = frames_bad_crc;
        uint8_t r[] = {1, 3, 0, 0, 0, 1, 0x12, 0x34};            // wrong CRC, sent raw
        for (int i = 0; i < 8; i++) rxq[rq_t++] = r[i];
        isr_fn(); T_us += 12000; tx_n = 0; mb_poll();
        check(tx_n == 0 && frames_bad_crc == bad + 1, "bad CRC: no reply, counted"); }
    {   uint8_t r[] = {9, 3, 0, 0, 0, 1};
        bus("request for address 9", r, 6);
        check(tx_n == 0, "ignored"); }
    {   uint8_t r[] = {0, 5, 0, 15, 0xFF, 0};
        bus("broadcast FC5 coil 15 on", r, 6);
        check(tx_n == 0 && (outputs & 0x8000), "no reply, OUT16 on"); }

    // comms watchdog fed by Modbus: last_cmd_ms moves with every frame
    {   uint32_t before = last_cmd_ms;
        uint8_t r[] = {1, 3, 0, 0, 0, 1};
        bus("FC3 (feeds the comms watchdog)", r, 6);
        check(last_cmd_ms > before, "last_cmd_ms updated"); }

    // address and baud via Modbus, saved in flash
    {   uint8_t r[] = {1, 6, 0, 100, 0, 7};
        bus("FC6 HR100 address = 7", r, 6);
        check(reply_is(r, 6) && mb_address() == 7, "reply from 1, now 7"); }
    {   uint8_t r[] = {7, 6, 0, 101, 0, 96};
        bus("FC6 HR101 baud = 9600 (to addr 7)", r, 6);
        check(reply_is(r, 6), "reply sent at the old speed");
        check(mb_baud() == 9600 && t35_us == 4010, "now 9600, t3.5 = 4010 us"); }
    {   uint8_t r[] = {7, 6, 0, 101, 0, 97};
        bus("FC6 HR101 baud = 9700 (bad)", r, 6);
        uint8_t w[] = {7, 0x86, 3};
        check(reply_is(w, 3) && mb_baud() == 9600, "exception 03"); }
    {   uint8_t r[] = {7, 6, 0, 100, 0, 0};
        bus("FC6 HR100 address = 0 (bad)", r, 6);
        uint8_t w[] = {7, 0x86, 3};
        check(reply_is(w, 3), "exception 03"); }
    address = 1; baud = 19200;                                   // "power cycle"
    load_config();
    check(address == 7 && baud == 9600, "flash holds address 7, 9600 after reset");

    usb("M?");
    usb("M 12 38400");
    check(mb_address() == 12 && mb_baud() == 38400, "USB M 12 38400");
    usb("M 248");
    usb("M 5 1234");
    usb("M");
    usb("M 3");
    check(mb_address() == 3 && mb_baud() == 38400, "USB M 3 keeps the baud");
    usb("S 16 0");
    usb("O?");
    usb("I?");
    usb("A?");
    usb("V?");
    usb("H");

    printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails != 0;
}
