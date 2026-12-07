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
| Input | 103 | Board type: 1 io16, 2 tc4, 3 ui2, 4 level8 (retired), 5 bat1, 6 ac2, 7 dc3, 10 tank5 (retired), 11 fresh2, 12 level16 (8 ohm1, 9 tach2: drafts) |

Function codes: 01, 02, 03, 04, 05, 06, 15, 16. Unknown addresses give
exception 02, bad values exception 03. A write-multiple (16) with a bad value
changes nothing: the registers before it are put back (since 2026-12-07; a
command register earlier in the block has already run). Address 0 is
broadcast (writes only, no reply). A board's own items always start at address 0 and are contiguous.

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

## level8 (board type 4, firmware 1.0; retired)

**Retired 2026-12-07:** replaced by level16 (16 probes in up to 4 tanks); the board
moves to `archive/level8/`. This section stays for reference.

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

## tank5 (board type 10, firmware 1.0; retired)

**Retired 2026-12-07:** split into level8 (probes) and fresh2; the board
is in `archive/tank5/` (kept on disk, not in git). This section stays for its
fresh-tank block, which fresh2 uses.


Every tank on one board: 16 conductive probes (J1 = probes 1-8, J2 = 9-16)
grouped into up to 3 holding tanks, 2 fresh tanks on 0.5-4.5 V pressure
sensors (J3, J4), a spare input (J8 AUX), an SCL3300 tilt sensor and a
pump-running input (J9). How it measured: `archive/tank5/firmware/main.c`
(header) and `archive/tank5/README.md`; fresh2's `main.c` has the same
fresh-tank code.

| Table | Address | Meaning |
|---|---|---|
| Discrete inputs | 0-15 | Probe 1-16 wet (after hysteresis and slosh delay) |
| Discrete inputs | 16 | Pump running (J9, 50 ms debounce) |
| Discrete inputs | 17 | Moving (motion within the last "still time", holding 42) |
| Input | 0 | Wet bits (bit 0 = probe 1) |
| Input | 1 | Fault bits: a probe reads wet while one below it in the same tank reads dry, for longer than the slosh delay |
| Input | 2 | Changing bits: the slosh delay is running |
| Input | 3-5 | Tank 1-3 level: how many of the tank's probes, from the bottom, are wet without a gap |
| Input | 6-8 | Tank 1-3: number of probes in the tank |
| Input | 9 | Status: bit 0 MCP3424 answering, 1 SCL3300 started and answering, 2 moving, 3 pump running, 4 tilted beyond holding 40, 5 S5V (sensor supply) outside 4.5-5.5 V, 6 SCL3300 saturated (shaken hard, or modes 3 / 4 more than 10° off flat) |
| Input | 10-25 | Raw swing of probe 1-16, ADC counts (0-4095; 0 for a probe in no tank) |
| Input | 26-33 | Fresh tank 1, the block below |
| Input | 34-41 | Fresh tank 2 |
| Input | 42 | AUX (J8) signal, mV at the connector |
| Input | 43 | AUX / S5V, 0.0001 (0 without a good S5V reading) |
| Input | 44 | S5V, the sensors' supply, mV |
| Input | 45 | Pitch, 0.01°, s16: the angle of the axis in holding 35, minus its zero (+ = that axis's + end up) |
| Input | 46 | Roll, 0.01°, s16: the axis in holding 36 |
| Input | 47-49 | SCL3300 angle X, Y, Z, 0.01°, s16, before the zero (0.5 s means) |
| Input | 50 | SCL3300 temperature, 0.1 °C, s16 |
| Input | 51 | SCL3300 STATUS, last read (bit 9 DIGI1, 8 DIGI2, 7 CLK, 6 SAT, 5 TEMP, 4 PWR, 3 MEM, 2 PD, 1 MODE_CHANGE, 0 PIN_CONTINUITY) |
| Input | 52 | Motion: the largest peak-to-peak acceleration of any axis in the last 0.5 s, mg |
| Holding | 0-15 | Threshold for probe 1-16, ADC counts (1-4095, default 300). Wet above the threshold |
| Holding | 16-31 | Tank of probe 1-16: 0 none, 1-3 (default probes 1-4 tank 1, 5-8 tank 2, 9-16 tank 3). In a tank the lowest-numbered probe is the bottom one. A probe in no tank is not sampled |
| Holding | 32 | Hysteresis, % of threshold (1-100, default 70) |
| Holding | 33 | Slosh delay, 0.1 s (0-65535, default 20 = 2 s) |
| Holding | 34 | Drive frequency, Hz (100-2000, default 1000) |
| Holding | 35 | Length axis: the SCL3300 axis along the RV, 0 +X, 1 +Y, 2 +Z, 3 -X, 4 -Y, 5 -Z (default 0 = +X) |
| Holding | 36 | Width axis, the same codes (default 1 = +Y) |
| Holding | 37-39 | Zero of angle X, Y, Z, 0.01°, s16 (-9000..9000, default 0); command 1 sets them |
| Holding | 40 | Tilt limit, 0.1° (1-100, default 30 = 3.0°): beyond it, status bit 4 and fresh-tank bit 2 |
| Holding | 41 | Motion threshold, mg peak to peak in 0.5 s (1-1000, default 20) |
| Holding | 42 | Still time after motion, s (0-3600, default 10) |
| Holding | 43 | SCL3300 mode 1-4 (default 4, inclination, low noise). Modes 3 and 4 only within 10° of the board lying flat: a board mounted on edge needs mode 1. A change restarts the sensor |
| Holding | 44 | Hold the fresh readings while the pump runs: 0 no (default), 1 yes (a sensor on the pump's suction line) |
| Holding | 45 | Fresh-tank averaging, readings (1-16, default 4; one reading about every 1.07 s) |
| Holding | 46 | Command (reads 0): 1 learn the tilt zero (RV parked level, not moving), 2 zero fresh tank 1 (empty), 3 zero fresh tank 2, 99 load defaults; 0 does nothing. Other values, or a command that can't run now: exception 03 |
| Holding | 47-72 | Fresh tank 1, the block below |
| Holding | 73-98 | Fresh tank 2 |

Fresh tank n uses input registers 26 + 8(n-1) and holding registers
47 + 26(n-1). The offsets within a block:

| Table | Offset | Meaning |
|---|---|---|
| Input | +0 | Volume, 0.1 of the fill table's unit (default table: gallons) |
| Input | +1 | Percent of the fill table's top point, 0.1 % (0-1000) |
| Input | +2 | Depth at the centre of the tank's floor, tilt-corrected, 0.1 mm, s16 |
| Input | +3 | Head at the sensor, 0.1 mm, s16 (live: neither held nor corrected) |
| Input | +4 | Sensor ratio SIG / S5V, averaged, 0.0001 |
| Input | +5 | Sensor signal, mV at the connector |
| Input | +6 | Status: bit 0 reading OK, 1 held (moving, or pumping with holding 44 = 1), 2 tilted beyond the limit, 3 the sensor's end may be dry (it is tilted up with no water over it: reads low), 4 above the fill table's top point, 5 not tilt-corrected (SCL3300 not answering), 6 fill table not increasing (volume 0), 7 not in use |
| Input | +7 | Sensor readings (wraps at 65535) |
| Holding | +0 | In use: 1 (default) or 0 |
| Holding | +1 | Sensor full scale, Pa (100-65535, default 5000 = 0-5 kPa) |
| Holding | +2 | Zero: the ratio with the tank empty, 0.0001 (0-5000, default 1000 = 0.5 V on 5 V); command 2 / 3 sets it |
| Holding | +3 | Sensor position from the centre of the tank's floor, along the length axis (+ toward its + end), mm, s16 (-5000..5000) |
| Holding | +4 | The same across, along the width axis, mm, s16 |
| Holding | +5 | Fill-table points, 2-10 (default 2) |
| Holding | +6..+15 | Depth at the centre of point 1-10, 0.1 mm, increasing (default 0, 1270) |
| Holding | +16..+25 | Volume of point 1-10, 0.1 unit, not decreasing (default 0, 340: 5 in = 34.0 gal) |

Input +0..+4 read 0 while status bit 0 is off (no sensor, S5V wrong, the
MCP3424 not answering; +5, the signal mV, still shows what the connector
sees while the ADC answers, to find the fault; a sensor reads as missing below 5 % or above 95 % of
its supply).

How a fresh tank is worked out: head at the sensor = (ratio - zero) / 0.8 x
full scale / 9.80665 Pa per mm; the sensor sits h = along x sin(pitch) +
across x sin(roll) above the floor's centre, so depth at the centre =
(head + h) x sqrt(1 - sin² pitch - sin² roll), the mean depth of a tank with
vertical sides while the water covers its floor. The fill table turns that
into volume (straight lines between points; below the first point its
volume, above the last the last volume and bit 4). Depth, volume and percent
hold their last value while moving (any axis over the motion threshold peak
to peak in 0.5 s, or the sensor saturated, and for the still time after),
and while the pump runs if holding 44 = 1; the first reading after power-up
is always reported. USB `CAL n i v` stores the depth now as point i of tank
n with volume v (fill a known amount at a time).

Holding 0-45 and 47-98 are saved in flash (2 s after the last change).

## fresh2 (board type 11, firmware 1.0)

tank5 without the holding-tank probes, plus a level panel: 2 fresh tanks on
0.5-4.5 V pressure sensors (J3, J4) read by the Pico's ADC, an SCL3300 tilt
sensor, a pump-running input (J9) and an 8-channel OUT-SINK bank (J1 LEVEL
LEDS, ULN2803A) for a 6-LED level panel. The pressure, tilt and pump parts
work as tank5's, at new addresses. How it measures and drives the LEDs:
`fresh2/firmware/main.c` (header).

| Table | Address | Meaning |
|---|---|---|
| Discrete inputs | 0 | Pump running (J9, 50 ms debounce) |
| Discrete inputs | 1 | Moving (motion within the last "still time", holding 7) |
| Discrete inputs | 2-9 | OUT1-8 driven now: on or blinking (0 while the LEDs have timed out) |
| Input | 0 | Status: bit 0 ADC reading (set once the first 1 s reading is in), 1 SCL3300 started and answering, 2 moving, 3 pump running, 4 tilted beyond holding 5, 5 S5V (sensor supply) outside 4.5-5.5 V, 6 SCL3300 saturated (shaken hard, or modes 3 / 4 more than 10° off flat), 7 LEDs timed out (auto-off, holding 17) |
| Input | 1-8 | Fresh tank 1, tank5's block (below) |
| Input | 9-16 | Fresh tank 2 |
| Input | 17-18 | Reserved, read 0 (were the AUX input, dropped 2026-12-07) |
| Input | 19 | S5V, the sensors' supply, mV |
| Input | 20 | Pitch, 0.01°, s16: the angle of the length axis (holding 0), minus its zero (+ = that axis's + end up) |
| Input | 21 | Roll, 0.01°, s16: the width axis (holding 1) |
| Input | 22-24 | SCL3300 angle X, Y, Z, 0.01°, s16, before the zero (0.5 s means) |
| Input | 25 | SCL3300 temperature, 0.1 °C, s16 |
| Input | 26 | SCL3300 STATUS, last read (bit 9 DIGI1, 8 DIGI2, 7 CLK, 6 SAT, 5 TEMP, 4 PWR, 3 MEM, 2 PD, 1 MODE_CHANGE, 0 PIN_CONTINUITY) |
| Input | 27 | Motion: the largest peak-to-peak acceleration of any axis in the last 0.5 s, mg |
| Input | 28 | LED outputs: bits 0-7 OUT1-8 driven now (on or blinking, as discrete 2-9); bits 8-15 the same outputs blinking. 0 while timed out |
| Holding | 0 | Length axis: the SCL3300 axis along the RV, 0 +X, 1 +Y, 2 +Z, 3 -X, 4 -Y, 5 -Z (default 0 = +X) |
| Holding | 1 | Width axis, the same codes (default 1 = +Y) |
| Holding | 2-4 | Zero of angle X, Y, Z, 0.01°, s16 (-9000..9000, default 0); command 1 sets them |
| Holding | 5 | Tilt limit, 0.1° (1-100, default 30 = 3.0°): beyond it, status bit 4 and fresh-tank bit 2 |
| Holding | 6 | Motion threshold, mg peak to peak in 0.5 s (1-1000, default 20) |
| Holding | 7 | Still time after motion, s (0-3600, default 10) |
| Holding | 8 | SCL3300 mode 1-4 (default 4, inclination, low noise). Modes 3 and 4 only within 10° of the board lying flat: a board mounted on edge needs mode 1. A change restarts the sensor |
| Holding | 9 | Hold the fresh readings while the pump runs: 0 no (default), 1 yes |
| Holding | 10 | Fresh-tank averaging, readings (1-16, default 4; one reading a second) |
| Holding | 11 | Command (reads 0): 1 learn the tilt zero (RV parked level, not moving), 2 zero fresh tank 1 (empty), 3 zero fresh tank 2, 99 load defaults; 0 does nothing. Other values, or a command that can't run now: exception 03 (1: no tilt reading, moving, or an angle beyond +-90.00°; 2 / 3: no reading from that tank, or its sensor ratio above 0.5, which is not an empty tank) |
| Holding | 12 | LED mode: 0 off, 1 level indicator (default), 2 manual (OUT1-6 follow holding 13 bits 0-5) |
| Holding | 13 | Manual output bits, 0-255 (bit n-1 = OUTn; default 0). OUT1-6 use them in mode 2 only; OUT7 and OUT8 (spares) follow bits 6 and 7 in every mode |
| Holding | 14 | Level band, 0.01° (1-1000, default 30 = 0.30°); must stay below holding 15 |
| Holding | 15 | Near band, 0.01° (2-3000, default 100 = 1.00°); must be above holding 14. To widen both past the old near band, write 15 first |
| Holding | 16 | Brightness, % (1-100, default 100): PWM duty of an output that is on, about 1 kHz; 100 keeps it on steadily |
| Holding | 17 | Auto-off, minutes (0-1440, default 0 = always on): all eight outputs go dark this long after power-up or after the pattern (which outputs are on / blinking) last changed. A new pattern, or any write to holding 12-17 (even of the same value), lights them again |
| Holding | 18-43 | Fresh tank 1, tank5's block (below) |
| Holding | 44-69 | Fresh tank 2 |

Fresh tank n uses input registers 1 + 8(n-1) and holding registers
18 + 26(n-1), with tank5's offsets and defaults (see the tank5 section: the
block tables, what input +0..+4 read without a reading, and how a fresh tank
is worked out). Its status bit 1 (held) refers to holding 9 here, bit 2 to
holding 5. Differences from tank5: the full scale (holding +1) defaults to
**6000 Pa** (a 0-60 mbar Honeywell ABP, ABPDANT060MGAA5), and the
inputs are read by the Pico's ADC (GP26-28, 1000 rounds averaged into a
reading a second), so "the MCP3424 not answering" there reads "the ADC
has no reading yet" here, and a sensor reads as missing below **8 %** or
above **92 %** of its supply (tank5: 5 % / 95 %), clear of an ABP3's 5 % /
95 % clipping.

Level indicator (mode 1), per axis, with a = the axis angle minus its zero
(input 20 / 21; + = that axis's + end up):

| Output | Width axis | Output | Length axis |
|---|---|---|---|
| OUT1 | + end low (red) | OUT4 | + end low (red) |
| OUT2 | level (green) | OUT5 | level (green) |
| OUT3 | - end low (red) | OUT6 | - end low (red) |

- |a| within the level band (holding 14): the green on, both reds off.
- Between the level and near bands: the low end's red blinks at 1 Hz
  (500 ms on, 500 ms off); a > 0 means the - end is low (OUT3 / OUT6),
  a < 0 the + end (OUT1 / OUT4). The green is off.
- Beyond the near band (holding 15): the low end's red on steadily.
- Hysteresis: moving out past a band edge changes the LEDs at once; coming
  back in, the angle has to be 0.05° inside the edge (or half the band, if
  that is less), so an LED doesn't flicker on an edge.
- The angles are live (0.5 s means), also while moving.
- SCL3300 not started or not answering: OUT1-6 off except OUT2 and OUT5,
  which blink together at 4 Hz (125 ms on, 125 ms off).

Mode 0: OUT1-6 off. In every mode OUT7 / OUT8 follow holding 13 bits 6 / 7,
and all eight are dimmed by holding 16 and darkened by the auto-off.

Without a tilt reading (the SCL3300 not answering, or no 0.5 s mean yet)
inputs 20-25 and 27 read 0.
A fill-table entry takes any value on write; the table is checked when it
is used (an unusable table gives volume 0 and tank status bit 6).

Holding 0-10 and 12-69 are saved in flash (2 s after the last change).

## level16 (board type 12, firmware 1.0)

16 conductive probes in two PROBE banks (J1 = probes 1-8, J2 = 9-16) with
one common drive, grouped into up to 4 tanks. It replaces level8 and is the
probe half of the retired tank5, with a fourth tank and the registers
renumbered. How it measures: `level16/firmware/main.c` (header).

| Table | Address | Meaning |
|---|---|---|
| Discrete inputs | 0-15 | Probe 1-16 wet (after hysteresis and slosh delay) |
| Input | 0 | Wet bits (bit 0 = probe 1) |
| Input | 1 | Fault bits: a probe reads wet while one below it in the same tank reads dry, for longer than the slosh delay |
| Input | 2 | Changing bits: the slosh delay is running |
| Input | 3-6 | Tank 1-4 level: how many of the tank's probes, from the bottom, are wet without a gap (0-16) |
| Input | 7-10 | Tank 1-4: number of probes in the tank (0-16) |
| Input | 11 | Tank fault bits: bit n-1 = a probe of tank n has a probe-order fault (input 1) |
| Input | 12-27 | Raw swing of probe 1-16, ADC counts (0-4095, 4095 = 3.3 V peak to peak; 0 for a probe in no tank) |
| Holding | 0-15 | Threshold for probe 1-16, ADC counts (1-4095, default 300). Wet above the threshold |
| Holding | 16-31 | Tank of probe 1-16: 0 none, 1-4 (default probes 1-4 tank 1, 5-8 tank 2, 9-12 tank 3, 13-16 tank 4). In a tank the lowest-numbered probe is the bottom one. A probe in no tank is not sampled |
| Holding | 32 | Hysteresis, % of threshold (1-100, default 70): dry again below 70 % of the threshold |
| Holding | 33 | Slosh delay, 0.1 s (0-65535, default 20 = 2 s) |
| Holding | 34 | Drive frequency, Hz (100-2000, default 1000) |
| Holding | 35 | Command (reads 0): 99 load defaults; 0 does nothing. Other values: exception 03 |

Holding 0-34 are saved in flash (2 s after the last change).
A probe in no tank reads 0 in input 12-27, is never wet and never faults; a
tank with no probes reads level 0 and count 0. The first reading of a probe
after power-up (or after it joins a tank) is reported at once, without the
slosh delay. Both banks' probes on the same switch channel are read together:
a sweep of all 16 takes 272 ms at 1 kHz; channels with no probe in use are
skipped. Raw readings drop at low drive frequencies (about -25 % at 100 Hz),
so set thresholds at the frequency used.

No LEDs on the board; the Pico's own LED blinks at 1 Hz, at 5 Hz while a
probe-order fault is present.
