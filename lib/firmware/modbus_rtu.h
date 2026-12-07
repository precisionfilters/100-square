// Modbus RTU slave over RS485 (plug-in transceiver module + PIO UART) for the Pico boards of the
// 100-square series. Shared by every Pico board (io16, tc4, ui2, bat1, ac2, dc3, fresh2,
// level16; level8 and tank5 retired).
//
// The board's main.c provides its data model (the mb_* callbacks below) and
// calls mb_poll() from its main loop.  Supported function codes:
//   01 read coils             02 read discrete inputs
//   03 read holding registers 04 read input registers
//   05 write single coil      06 write single register
//   15 write multiple coils   16 write multiple registers
// Address 0 is broadcast: writes are carried out, nothing is sent back.
//
// Registers 100 and up are the same on every board and handled here:
//   holding 100  Modbus address 1-247        (saved in flash)
//   holding 101  baud rate / 100: 12, 24, 48, 96, 192 (default), 384, 576, 1152
//                (saved in flash; takes effect after the reply has gone out)
//   input   100  firmware version, 0x0201 = 2.1
//   input   101  good frames for this node (wraps at 65535)
//   input   102  frames with a bad CRC (any address)
//   input   103  board type: 1 io16, 2 tc4, 3 ui2, 4 level8 (retired), 5 bat1, 6 ac2,
//                7 dc3, 10 tank5 (retired), 11 fresh2, 12 level16 (8 ohm1 and 9 tach2 are
//                taken by their drafts)
//                (0 = not set)
//
// Flash: the address and baud rate live in the last 4 kB sector. A board that
// saves settings of its own uses the sectors below it (MB_BOARD_FLASH_TOP is
// the offset just past the space it may use).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define MB_COILS 1
#define MB_DISCRETE 2
#define MB_HOLDING 3
#define MB_INPUT 4

#define MB_DEFAULT_ADDRESS 1
#define MB_DEFAULT_BAUD 19200u

// Modbus exception codes
#define MB_EX_FUNCTION 1
#define MB_EX_ADDRESS 2
#define MB_EX_VALUE 3

#define MB_BOARD_IO16 1
#define MB_BOARD_TC4 2
#define MB_BOARD_UI2 3
#define MB_BOARD_LEVEL8 4      // retired 2026-12-07 (archive/level8, replaced by level16): kept so 4 isn't reused
#define MB_BOARD_BAT1 5
#define MB_BOARD_AC2 6
#define MB_BOARD_DC3 7
#define MB_BOARD_TANK5 10      // retired 2026-12-07 (archive/tank5): kept so 10 isn't reused
#define MB_BOARD_FRESH2 11
#define MB_BOARD_LEVEL16 12
#define MB_BOARD_FLASH_TOP (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)

void mb_init(unsigned tx_pin, unsigned rx_pin, unsigned de_pin, uint16_t fw_version);
void mb_set_board_id(uint16_t board);    // input register 103
void mb_poll(void);
uint8_t mb_address(void);
uint32_t mb_baud(void);
uint32_t mb_frames_ok(void);
uint32_t mb_frames_bad_crc(void);
// Check, save to flash and apply (the baud rate once any reply has been sent).
// Returns false and changes nothing if either value is not allowed.
bool mb_configure(uint8_t address, uint32_t baud);

// ---- provided by the board ------------------------------------------------
// Number of board-specific items in each table (addresses 0 .. count-1).
uint16_t mb_count(uint8_t table);
bool mb_get_bit(uint8_t table, uint16_t addr);       // MB_COILS or MB_DISCRETE
void mb_set_coil(uint16_t addr, bool on);
uint16_t mb_get_reg(uint8_t table, uint16_t addr);   // MB_HOLDING or MB_INPUT
uint8_t mb_set_reg(uint16_t addr, uint16_t value);   // 0 = OK, else an MB_EX_ code
void mb_on_request(void);                            // a frame for this node arrived
