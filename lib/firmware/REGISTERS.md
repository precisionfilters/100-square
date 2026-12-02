# 100-square Modbus register maps

Every Pico board answers Modbus RTU on its RS485 port: default address 1,
19200 baud, 8 data bits, no parity, 1 stop bit (8N1). This file is the
contract between the board firmware (`<board>/firmware/main.c`) and the
desktop test program (`../../tools/square_test/`). Change both together.

Addresses are zero-based, as sent on the wire. All 16-bit values are big
endian on the wire. "s16" means a signed 16-bit value (two's complement).

## Shared registers (every board, handled by `modbus_rtu.c`)

| Table | Address | Meaning |
|---|---|---|
| Holding | 100 | Modbus address 1-247 (saved in flash) |
| Holding | 101 | Baud rate / 100: 12, 24, 48, 96, 192, 384, 576, 1152 (saved; takes effect after the reply) |
| Input | 100 | Firmware version, 0x0201 = 2.1 |
| Input | 101 | Good frames for this node (wraps at 65535) |
| Input | 102 | Frames with a bad CRC, any address |
| Input | 103 | Board type: 1 io16, 2 tc4, 3 ui2, 4 level8, 5 bat1 |

Function codes: 01, 02, 03, 04, 05, 06, 15, 16. Unknown addresses give
exception 02, bad values exception 03. Address 0 is broadcast (writes only, no
reply). A board's own items always start at address 0 and are contiguous.

To find boards, read input registers 100-103 at each address.

## io16 (board type 1, firmware 2.1)

| Table | Address | Meaning |
|---|---|---|
| Coils | 0-15 | OUT1-16 |
| Discrete inputs | 0-6 | IN1-7 (debounced) |
| Input | 0 | IN1-7 as bits (bit 0 = IN1) |
| Holding | 0 | OUT1-16 as bits |
| Holding | 1 | Comms watchdog, 0.1 s steps (0 = off): all outputs off if no command for this long |
| Holding | 2 | Input debounce, ms (0-10000) |

## tc4 (board type 2, firmware 2.1)

| Table | Address | Meaning |
|---|---|---|
| Coils | 0-7 | OUT1-8 |
| Discrete inputs | 0-7 | IN1-8 (debounced) |
| Input | 0 | IN1-8 as bits |
| Input | 1-4 | TC1-TC4, 0.1 °C, s16 (-32768 = fault, see 5-8) |
| Input | 5-8 | TC1-TC4 fault: 0 OK, 1 open, 2 short to GND, 4 short to VCC, 8 converter not answering |
| Input | 9-12 | Cold junction of TC1-TC4, 0.01 °C, s16 |
| Holding | 0 | OUT1-8 as bits |
| Holding | 1 | Comms watchdog, 0.1 s steps (0 = off) |
| Holding | 2 | Input debounce, ms |

## ui2 (board type 3, firmware 1.0)

Two 20x4 displays, 8 LED outputs, 8 buttons, 2 encoders with push switches.

| Table | Address | Meaning |
|---|---|---|
| Coils | 0-7 | LED1-8 (the OUT-SINK bank, via the MCP23017) |
| Discrete inputs | 0-7 | Button 1-8 pressed now (debounced) |
| Discrete inputs | 8, 9 | Encoder 1, 2 switch pressed now |
| Input | 0 | Bits 0-7 buttons 1-8, bits 8-9 encoder switches (1 = pressed) |
| Input | 1, 2 | Encoder 1, 2 position in detents, s16 (wraps) |
| Input | 3-10 | Press counter, buttons 1-8 (counts each press, wraps at 65535) |
| Input | 11, 12 | Press counter, encoder 1, 2 switch |
| Input | 13 | Status: bit 0 MCP23017 answering, bit 1 backlights in idle (timed out) |
| Holding | 0 | LED1-8 as bits |
| Holding | 1, 2 | Backlight 1, 2 level, 0-100 % (default 40) |
| Holding | 3 | Idle timeout, s (0 = never, default 120): with no button/encoder activity for this long, both backlights go to the idle level |
| Holding | 4 | Idle level, 0-100 % (default 0 = off). Any button, encoder or switch activity wakes them; so does writing holding 1 or 2 |
| Holding | 5 | Encoder edges per detent, 1-4 (default 4) |
| Holding | 6 | Button debounce, ms, 0-1000 (default 20) |
| Holding | 7-9 | Reserved (read 0, writes ignored) |
| Holding | 10-49 | Display 1 text: line 1 = 10-19, line 2 = 20-29, line 3 = 30-39, line 4 = 40-49 |
| Holding | 50-89 | Display 2 text: line 1 = 50-59 ... line 4 = 80-89 |

Text: two characters per register, first character in the high byte; 10
registers = one 20-character line. Characters below 0x20 show as a space.
Write a whole line (or all four) with function 16. The firmware sends only
changed characters to the LCD.

Holding 1-6 are saved in flash (written 2 s after the last change). Text and
LEDs are not saved: at power-up the displays show the board name, its Modbus
address and "waiting for master" until text is written.

## level8 (board type 4, firmware 1.0)

Eight conductive probes plus a common probe. Probe 1 is the lowest.

| Table | Address | Meaning |
|---|---|---|
| Discrete inputs | 0-7 | Probe 1-8 wet (after hysteresis and slosh delay) |
| Input | 0 | Wet bits (bit 0 = probe 1) |
| Input | 1 | Fault bits: a probe reads wet while one below it reads dry, for longer than the slosh delay |
| Input | 2 | Changing bits: the slosh delay is running |
| Input | 3 | Level: how many probes from the bottom are wet without a gap (0-8) |
| Input | 4-11 | Raw swing of probe 1-8, ADC counts (0-4095, 4095 = 3.3 V peak to peak) |
| Holding | 0-7 | Threshold for probe 1-8, ADC counts (1-4095, default 300). Wet above the threshold |
| Holding | 8 | Hysteresis, % of threshold (1-100, default 70): dry again below 70 % of the threshold |
| Holding | 9 | Slosh delay, 0.1 s (0-65535, default 20 = 2 s) |
| Holding | 10 | Drive frequency, Hz (100-2000, default 1000) |
| Holding | 11 | Probes fitted, 1-8 (default 8). Probes above this are ignored: never wet, no faults, LED off |

Holding 0-11 are saved in flash (2 s after the last change). Probes above
holding 11 are not sampled and read 0 in input 4-11.
The first reading of a probe after power-up (or after it becomes fitted) is
reported at once, without the slosh delay. Raw readings drop at low drive
frequencies (about -25 % at 100 Hz), so set thresholds at the frequency used.

LEDs: on = wet, slow blink (1 Hz) = changing, fast blink (5 Hz) = fault.

## bat1 (board type 5, firmware 1.0)

One-shunt battery monitor. Current is positive while charging.

| Table | Address | Meaning |
|---|---|---|
| Coils | 0-7 | OUT1-8. Only outputs in mode 0 (manual) follow the coil; others follow their alarm |
| Discrete inputs | 0-6 | Alarms: 0 low SoC, 1 low voltage, 2 high voltage, 3 too cold to charge, 4 high temperature, 5 sensor fault, 6 any alarm |
| Input | 0 | Battery voltage, mV |
| Input | 1 | Current, 0.01 A, s16 (+ = charging) |
| Input | 2 | Power, W, s16 |
| Input | 3 | State of charge, 0.1 % (0-1000) |
| Input | 4 | Remaining capacity, 0.01 Ah |
| Input | 5 | Time to empty, minutes (65535 = not discharging) |
| Input | 6 | Time to full, minutes (65535 = not charging) |
| Input | 7, 8 | NTC1, NTC2 temperature, 0.1 °C, s16 (-32768 = open or shorted) |
| Input | 9 | Alarm bits (as discrete inputs 0-6) |
| Input | 10 | Output bits (OUT1-8 as driven) |
| Input | 11 | Status: bit 0 MCP3421 answering, bit 1 synced to full since power-up, bit 2 charging, bit 3 discharging |
| Input | 12 | Shunt voltage after offset, 0.01 mV, s16 (for calibration) |
| Input | 13 | Hours since the last full sync (65535 = never) |
| Holding | 0 | OUT1-8 as bits (manual outputs) |
| Holding | 1 | Capacity, 0.1 Ah (default 1000 = 100 Ah) |
| Holding | 2 | Full-sync voltage, mV (default 14200) |
| Holding | 3 | Full-sync tail current, 0.1 A (default 20 = 2 A) |
| Holding | 4 | Full-sync hold time, s (default 180) |
| Holding | 5 | Empty backstop voltage, mV (default 12000) |
| Holding | 6 | Empty backstop state of charge, 0.1 % (default 50 = 5 %) |
| Holding | 7 | Charge efficiency, 0.1 % (default 990) |
| Holding | 8 | Shunt rating, A (default 200) |
| Holding | 9 | Shunt rating, 0.1 mV (default 750 = 75 mV) |
| Holding | 10 | Current calibration, x 1/10000 (default 10000 = 1.0000) |
| Holding | 11 | Current offset, 0.001 mV of shunt voltage, s16 (set by command 1) |
| Holding | 12 | Voltage calibration, x 1/10000 (default 10000) |
| Holding | 13 | Low SoC alarm, 0.1 % (default 200 = 20 %) |
| Holding | 14 | Low voltage alarm, mV (default 12200) |
| Holding | 15 | High voltage alarm, mV (default 14600) |
| Holding | 16 | No-charge temperature, 0.1 °C, s16 (default 0): alarm 3 if charging below this (NTC1) |
| Holding | 17 | High temperature alarm, 0.1 °C, s16 (default 550 = 55 °C, NTC1) |
| Holding | 18-25 | OUT1-8 mode: 0 manual, 1-7 = follow alarm 0-6, plus 8 to invert (e.g. 9 = on while low SoC (alarm 0) is NOT present; 10 = while low voltage is NOT present) |
| Holding | 26 | Command (write only, reads 0): 1 zero the current now, 2 set full (100 %), 3 save the state of charge now, 4 load defaults |
| Holding | 27 | State of charge, 0.1 %: write to set it by hand (reads the present value) |

Holding 1-25 are saved in flash (2 s after the last change). The state of
charge is saved every 10 minutes and on command 3.

Alarms clear with hysteresis: SoC +2 %, voltages 200 mV, temperatures 2 °C.
A sensor fault (alarm 5) is an open/shorted NTC1 or a silent MCP3421.
