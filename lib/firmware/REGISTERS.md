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
| Input | 103 | Board type: 1 io16, 2 tc4, 3 ui2, 4 level8, 5 bat1, 6 ac2, 7 dc3 |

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

## tc4 (board type 2, firmware 2.2)

| Table | Address | Meaning |
|---|---|---|
| Coils | 0-7 | OUT1-8 |
| Discrete inputs | 0-7 | IN1-8 (debounced) |
| Input | 0 | IN1-8 as bits |
| Input | 1-4 | TC1-TC4, 0.1 °C, s16, linearised to the NIST type K curve (-32768 = fault, see 5-8) |
| Input | 5-8 | TC1-TC4 fault: 0 OK, 1 open, 2 short to GND, 4 short to VCC, 8 converter not answering |
| Input | 9-12 | Cold junction of TC1-TC4, 0.01 °C, s16 |
| Holding | 0 | OUT1-8 as bits |
| Holding | 1 | Comms watchdog, 0.1 s steps (0 = off) |
| Holding | 2 | Input debounce, ms |

## ui2 (board type 3, firmware 2.0)

One character display (20x4, 16x2, 20x2 or 16x4), 8 LED outputs, 8 buttons,
2 encoders with push switches. Firmware 2.0 is for the v2 board (one display
behind a 74AHCT541); 1.x was for the two-display v1 board, which had a
second backlight on holding 2 and display 2 text on holding 50-89.

| Table | Address | Meaning |
|---|---|---|
| Coils | 0-7 | LED1-8 (the OUT-SINK bank, via the MCP23017) |
| Discrete inputs | 0-7 | Button 1-8 pressed now (debounced) |
| Discrete inputs | 8, 9 | Encoder 1, 2 switch pressed now |
| Input | 0 | Bits 0-7 buttons 1-8, bits 8-9 encoder switches (1 = pressed) |
| Input | 1, 2 | Encoder 1, 2 position in detents, s16 (wraps) |
| Input | 3-10 | Press counter, buttons 1-8 (counts each press, wraps at 65535) |
| Input | 11, 12 | Press counter, encoder 1, 2 switch |
| Input | 13 | Status: bit 0 MCP23017 answering, bit 1 backlight in idle (timed out) |
| Holding | 0 | LED1-8 as bits |
| Holding | 1 | Backlight level, 0-100 % (default 40) |
| Holding | 2 | Reserved (read 0, writes ignored) |
| Holding | 3 | Idle timeout, s (0 = never, default 120): with no button/encoder activity for this long, the backlight goes to the idle level |
| Holding | 4 | Idle level, 0-100 % (default 0 = off). Any button, encoder or switch activity wakes it; so does writing holding 1 |
| Holding | 5 | Encoder edges per detent, 1-4 (default 4) |
| Holding | 6 | Button debounce, ms, 0-1000 (default 20) |
| Holding | 7 | Display size: 0 = 20x4 (default), 1 = 16x2, 2 = 20x2, 3 = 16x4. A change clears and redraws the display |
| Holding | 8, 9 | Reserved (read 0, writes ignored) |
| Holding | 10-49 | Display text: line 1 = 10-19, line 2 = 20-29, line 3 = 30-39, line 4 = 40-49 |

Text: two characters per register, first character in the high byte; 10
registers = one 20-character line. Characters below 0x20 show as a space.
Write a whole line (or all four) with function 16. The firmware sends only
changed characters to the LCD. The text registers are always 4 lines x 20
characters, whatever the display: a smaller one shows the top-left part
(16x2: lines 1-2, columns 1-16). The rest is kept and reads back as written,
so a master can write the same 4 x 20 layout to any size.

Holding 1 and 3-7 are saved in flash (written 2 s after the last change).
Text and LEDs are not saved: at power-up the display shows the board name,
its Modbus address, the firmware version and display size, and "no master
yet" (16 columns wide; a 2-line display shows the first two lines) until text
is written.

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

## bat1 (board type 5, firmware 1.1)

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

## ac2 (board type 6, firmware 1.1)

AC power monitor for a 120/240 V split-phase service (RV 50 A: legs L1, L2
and neutral), up to 50 A per leg. Voltages through AMC3330 isolated
amplifiers, currents from clip-on CTs (1 V rms at their rating), all on an
MCP3208. Every value is computed over a window of whole line cycles
(holding 12) between zero crossings of V1 (of V2 if L1 is absent; a fixed
cycles / 60 Hz time if neither is there), with the DC removed, and updates
once per window.

| Table | Address | Meaning |
|---|---|---|
| Discrete inputs | 0-15 | Status bits, as input 0 |
| Input | 0 | Status: bit 0 L1 present (20 V or more), 1 L2 present, 2 L1 under-voltage, 3 L1 over-voltage, 4 L2 under-voltage, 5 L2 over-voltage, 6 legs in phase (both present, phase difference under 90°: a 30 A to 50 A "dogbone" adapter or a generator in 120 V-only mode), 7 open neutral suspected (both present, not in phase, \|V1 - V2\| > holding 2), 8 AMC3330 #1 DIAG low, 9 AMC3330 #2 DIAG low, 10 ADC not answering, 11 frequency outside 57-63 Hz (only while a leg is present), 12 L1 over-current, 13 L2 over-current, 14 CT1 reversed (P1 < -50 W), 15 CT2 reversed |
| Input | 1, 2 | V1, V2 RMS, 0.1 V |
| Input | 3, 4 | I1, I2 RMS, 0.01 A |
| Input | 5 | Neutral current RMS, 0.01 A, from the waveforms i1 + i2 (both CTs on the hots, arrow toward the load) |
| Input | 6, 7 | P1, P2 real power, W, s16 (+ = taken from the line) |
| Input | 8, 9 | S1, S2 apparent power, VA |
| Input | 10, 11 | PF1, PF2, 0.001, s16 (sign = direction of the real power) |
| Input | 12 | Frequency, 0.01 Hz (0 = no leg present) |
| Input | 13 | Phase of V2 relative to V1, 0.1°, s16 (+ = V2 leads; about ±1800 on a normal split-phase service, about 0 when in phase) |
| Input | 14-15 | E1 energy, Wh, u32 (high word first) |
| Input | 16-17 | E2 energy, Wh, u32 |
| Input | 18-19 | Total energy, Wh, u32 (E1 + E2) |
| Input | 20 | 12 V supply, 0.01 V |
| Input | 21 | Measurement windows completed (wraps at 65535) |
| Input | 22, 23 | V1 min, max since reset, 0.1 V (0 = not seen yet) |
| Input | 24, 25 | V2 min, max since reset, 0.1 V |
| Holding | 0 | Under-voltage limit, 0.1 V (0-3000, default 1040 = 104.0 V) |
| Holding | 1 | Over-voltage limit, 0.1 V (0-3000, default 1320) |
| Holding | 2 | Open-neutral imbalance, 0.1 V (0-3000, default 150) |
| Holding | 3 | Over-current limit, 0.01 A (0-30000, default 5000 = 50 A) |
| Holding | 4, 5 | CT1, CT2 rating, A per volt (1-200, default 50) |
| Holding | 6-9 | Gain trim V1, V2, I1, I2, 0.01 %, s16 (-2000..2000, default 0) |
| Holding | 10, 11 | Phase trim I1, I2, 0.01°, s16 (-1000..1000, default 0); + = the CT's output leads the line current by this much |
| Holding | 12 | Averaging window, line cycles (1-600, default 30 = 0.5 s at 60 Hz) |
| Holding | 13 | Command (reads 0): 0xA5A5 reset the energy counters, 0x5A5A reset min/max; other values exception 03 |

Holding 0-12 are saved in flash (2 s after the last change). The energy
counters count imported energy only (P > 0) and are saved to flash once an
hour (if they changed) and at once on the reset command, so up to an hour of
counting is lost at a power cut. Min / max are kept in RAM (they start again
at power-up), and a window counts only if the leg was present in it and in
the windows before and after it.

Under / over-voltage clear 1 V inside the limit, over-current 0.5 A below
it; all three are off while the leg is absent. A leg whose DIAG is low reads
0 V and is not present. P, S and PF read 0 while the leg is absent; PF reads
0 below 5 VA. "ADC not answering" is CH7 (tied to GND) reading over 200,
every code of a window 0 or every code 4095, or no window for the window
time + 2 s; all readings are then 0. Above about 166 V rms a leg's AMC3330
output reaches the 2.5 V ADC reference and clips (code 4095): the voltage
then reads low, but this is not an ADC fault.

LEDs: L1 / L2 on while that leg is present and within its limits, blinking
(2 Hz) while present but under/over-voltage or over-current, off when absent.
FAULT on for open neutral, a DIAG low, ADC fault or frequency out of range;
blinking for legs in phase.

## dc3 (board type 7, firmware 1.0)

Three-channel DC power monitor, one INA228 per channel (CH1 0x40, CH2 0x41,
CH3 0x44 on I2C0). Current is positive flowing from IN to OUT ("forward").
The board's own shunts are 5 mR (10 A / 50 mV); an external shunt is set
with its rating in holding 10n+0 and 10n+1.

Channel n (1-3) uses input registers 16(n-1) to 16(n-1)+15, discrete inputs
8(n-1) to 8(n-1)+7 and holding registers 10(n-1) to 10(n-1)+9. The
offsets within a channel's block:

| Table | Offset | Meaning |
|---|---|---|
| Discrete inputs | 0-7 | The status bits of input +0 |
| Input | +0 | Status: bit 0 INA228 answering, 1 over-current seen (latched until command 20), 2 under-voltage, 3 over-voltage, 4 forward (current over +0.2 % of the shunt rating), 5 reverse (under -0.2 %), 6 not in use (holding +9 = 0; all other bits 0), 7 shunt over range (\|shunt\| 163 mV or more: the reading is clipped) |
| Input | +1 | Voltage at IN (the INA228's VBUS), 0.01 V |
| Input | +2, +3 | Current, mA, s32 (high word first) |
| Input | +4, +5 | Power, 0.1 W, s32 (voltage from holding +5 x current) |
| Input | +6, +7 | Energy forward, Wh, u32 |
| Input | +8, +9 | Energy reverse, Wh, u32 |
| Input | +10, +11 | Charge forward, mAh, u32 |
| Input | +12, +13 | Charge reverse, mAh, u32 |
| Input | +14 | Shunt voltage after the offset, 0.01 mV, s16 |
| Input | +15 | Over-current events (wraps at 65535) |
| Holding | +0 | Shunt rating, A (1-10000, default 10) |
| Holding | +1 | Shunt rating, 0.1 mV (10-1600, default 500 = 50 mV; with +0 the board's 5 mR) |
| Holding | +2 | Current calibration, x 1/10000 (5000-20000, default 10000) |
| Holding | +3 | Current offset, 0.1 µV of shunt voltage, s16 (default 0; set by commands 1-3) |
| Holding | +4 | Voltage calibration, x 1/10000 (5000-20000, default 10000) |
| Holding | +5 | Voltage for power: 0 own (default), 1-3 that channel's voltage (for a shunt in the negative wire, whose own voltage reads about 0 V) |
| Holding | +6 | Over-current limit, 0.1 A (0 = off, default) |
| Holding | +7 | Under-voltage alarm, 0.01 V (0 = off, default; 0-9000) |
| Holding | +8 | Over-voltage alarm, 0.01 V (0 = off, default; 0-9000) |
| Holding | +9 | Channel in use: 1 (default) or 0 |

Board-wide:

| Table | Address | Meaning |
|---|---|---|
| Input | 48 | Readings completed, all channels together (wraps) |
| Holding | 30 | Averages per reading: 1, 4, 16, 64 (default), 128, 256, 512 or 1024; a reading takes averages x 2.1 ms (135 ms at 64) |
| Holding | 31 | Command (reads 0): 1-3 zero the current of CH1-3 (no current flowing!), 10 reset all energy and charge counters, 11-13 reset CH1-3's counters, 20 clear the over-current flags, 99 load default settings; other values (or zeroing a channel that isn't answering, or whose offset would exceed ±3.2 mV) exception 03 |

Holding 0-30 are saved in flash (2 s after the last change). The counters
are saved every hour (if they changed) and at once after a reset command,
so up to an hour of counting is lost at a power cut.

The firmware reads each INA228's shunt and bus voltage registers and does
its own scaling, so energy and charge can be counted separately in each
direction: every reading (the average of all conversions since the one
before) is multiplied by the time since the previous one. Power uses the
newest voltage of the channel named in holding +5.

Over-current: the limit is written to the chip's SOVL / SUVL registers
(both directions, the offset included) and compared on every single 1 ms
conversion, not on the average, so a short peak is caught. The chips' ALERT
line (GP22) makes the firmware read them at once. An event is counted each
time the current goes over the limit; the status bit stays until command 20.

Under / over-voltage clear 0.2 V inside the limit. A channel whose INA228
doesn't answer (or has the wrong device ID, or gives no reading for 3
readings + 0.5 s) reads 0 with status bit 0 off and is tried again every
second. A chip that lost its settings is set up again at once.
