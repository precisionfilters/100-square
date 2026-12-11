# 100-square UI2 (user-interface board)

A Raspberry Pi Pico panel controller for the RV series: one character
display (20x4; 16x2, 20x2 and 16x4 also work), 8 LED outputs for 12 V panel
indicators, 8 button inputs and two rotary encoders with push switches,
reachable over RS485 (Modbus RTU) or USB. 99.5 x 99.5 mm series board - see
`../BOARD_SERIES.md`.

**Status: v2 layout + firmware 2.0 (host-tested); not built.** The PCB
passes DRC; the firmware runs in the host simulator and as a virtual board,
but has not been built with the Pico SDK. v2 replaced v1's two directly
driven displays with one display behind a 74AHCT541 level buffer.

**Display:** Newhaven **NHD-0420DZ-FSW-FBW** (20x4, 5 V, ST7066U
controller, white side backlight with its resistor on the module, about
30-40 mA). Any 5 V HD44780-compatible module with the standard 1x16 pin row
works: set holding 7 (or USB `R 7 n`) to its size. Avoid the yellow-green
NHD-0420DZ-FL-YBW: its backlight draws 280-336 mA.

## Files

| File | What |
|---|---|
| `ui2_gerbers.zip` | Upload to JLCPCB / PCBWay (99.5 x 99.5 mm, 2 layers) |
| `ui2.kicad_pcb` | Board, opens in KiCad 10 |
| `ui2_schematic.pdf`, `ui2.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` (so it always matches the PCB) |
| `DESIGN.md` | How each circuit works and why the values are what they are |
| `TESTING.md` | Power-up and test procedure, with expected readings |
| `build_ui2.py`, `silk_ui2.py` | Regenerate the board with KiCad's Python |
| `../lib/pico_rs485_block.py`, `../lib/pico_rs485_silk.py` | RS485 + 5 V section, shared with io16 / tc4 |
| `firmware/main.c` | Pico firmware (version history at the top) |
| `bom_ui2.csv` | Parts list |

## What's on it

| Block | Connector | Notes |
|---|---|---|
| Display | J11 (right of the Pico): 16-pin (2x8) keyed box header | 16-way IDC ribbon, its far end soldered into the display. HD44780 4-bit bus: RS, E, D4-D7 from the Pico through U6 (74AHCT541, 3.3 V in, 5 V out), R/W tied to GND. Contrast trimmer RV1 and a PWM-dimmed backlight (Q1 BC337) |
| LEDs | J1 (20-pin bank, OUT-SINK) | MCP23017 port A -> ULN2803A. 12 V panel indicators with built-in resistors go between V+ (pins 1/3) and LEDn |
| Buttons | J2 (20-pin bank, IN-SW, bottom edge) | Each button between its channel pin and the GND pin beside it. 10k pull-up + 10k series per channel. Buttons 1-7 on the MCP23017, button 8 on GP12 |
| Encoders | J8, J9 (JST-XH 5-pin, right edge above the bus connectors; pin 1 at (95.5, 20.0) and (95.5, 39.7)) | 1 = A, 2 = GND (common), 3 = B, 4 = switch, 5 = GND. 10k pull-up, 10k series, 10 nF per line |
| RS485 bus | J6, J7 (JST-XH 4-pin) | Same as the other Pico boards: 1 = A, 2 = B, 3 = GND, 4 = +12 V, straight through. Pin 4 is only passed from J6 to J7 (ui2 runs from its tabs). U4 takes the plug-in RS485 module, which carries the transceiver and the TERM and BIAS jumpers |
| Power | J5 +12 V, J50 GND (6.35 mm tabs; D80 blocks a reversed supply) | 0.5 A switching regulator (R-78E5.0-0.5, the series module) feeds the display, U6 and the Pico. Power LED D90 (silk "PWR", optional fit, R90 2k2 from V+, about 4.4 mA): on when 12 V reaches the board, not from USB alone |

## Pico pin map

| GPIO | Use | GPIO | Use |
|---|---|---|---|
| GP0, GP1 | spare | GP16 | RS485 DE (+RE#) |
| GP2-GP5 | display D7, D6, D5, D4 (via U6) | GP17 | RS485 RX (transceiver RO) |
| GP6 | display E (via U6) | GP18 | RS485 TX (transceiver DI) |
| GP7 | display RS (via U6) | GP19, GP20, GP21 | encoder 2 switch, B, A |
| GP8, GP9 | spare | GP22 | encoder 1 switch |
| GP10 | backlight (PWM 5A) | GP26, GP27 | encoder 1 B, A |
| GP11 | spare | GP28 | spare |
| GP12 | button 8 | | |
| GP13 | MCP23017 INTB | | |
| GP14, GP15 | I2C1 SDA, SCL (MCP23017 at 0x20) | | |

## Wiring and power

- **Display:** a 16-way ribbon (under ~30 cm) with a 2x8 IDC socket at the
  board end; strip its far end and solder conductor 1-16 into the display
  module's holes 1-16 in order (a 2x8 IDC socket puts conductor n on
  pin n, so the ribbon's red stripe = pin 1 = GND). The box header's key
  stops the socket going on backwards or one pin over, and the soldered
  display end can't move, so the cable can only go on one way. Don't fit a
  header and a push-on housing at the display end instead: that end could
  then slip a pin, which puts 5 V on the display's ground and can kill the
  display (U6 stands between it and the Pico).
  Check that the module's 16 holes run 1-16 as GND, VDD, V0, RS, R/W, E,
  D0-D7, LED+, LED-: some 16x2 modules put the two backlight pins ahead of
  pin 1. If your module has no backlight resistor of its own, fit R21 =
  (5 V - LED forward voltage) / current instead of the wire link.
- **Other sizes:** a 16x2, 20x2 or 16x4 module plugs in the same way. Set
  holding 7 (1 = 16x2, 2 = 20x2, 3 = 16x4; saved in flash) or send `R 7 1`
  on USB. The master can keep writing 4 lines of 20: the display shows its
  top-left part.
- **LEDs:** standard series OUT-SINK bank, so a relay board can plug in here
  too. Keep the bank to about 1 A total.
- **Buttons:** wire buttons to GND (the even pins); nothing else is needed. The
  inputs survive 12 V by mistake, but they are not meant for it.
- **12 V current: 1.15 A max, fuse at 2 A** (LED bank 1 A, plus up to about
  0.25 A at 5 V for the backlight, U6 and the Pico through the switching
  regulator). The display needs the 12 V input; on USB alone only the Pico
  runs (U6 is then unpowered, and its inputs take the Pico's 3.3 V without
  feeding the 5 V rail).
- J6 / J7 are the series' 4-pin JST-XH bus connectors, wired straight
  through: 1 = A, 2 = B, 3 = GND, 4 = +12 V. This board draws too much for
  the bus's 3 A (1.15 A max), so it keeps its 12 V tabs and **pin 4 is only
  passed from J6 to J7** for the bus-fed boards further on (level16, fresh2,
  ac2, dc3, ohm1, tach2); nothing on this board uses it.
- Make the **J50 GND wire the heavier, shorter one**, so the LED bank's
  return current has a good path: 16 AWG or heavier, to the same ground
  point as the bus feed's GND. Bus pin 3 is passed straight from J6 to J7
  and joins this board's GND only through **F81** (MF-R040 PTC), so little
  load current takes the bus cable's GND; if J50 comes off, the board's return
  current goes over the bus cable's GND through F81 instead: above about
  0.8 A (MF-R040's trip) F81 trips and the board stops; below that the
  board keeps running and nothing shows it (no harm: the 22 AWG wire
  carries that), so check J50 when wiring up. The RS485 reference needs no current, so the bus keeps working.
- **Bus cable:** XHP-4 housings, SXH-001T-P0.6 crimps, 2-pair 22 AWG
  stranded, **A twisted with B** and **+12 V twisted with GND**. Don't use
  solid Cat5: it crimps poorly. A shield is optional; connect it at one end
  only. The chain's 12 V is fused once where the bus cable starts (3 A).
- Unplugging this board's bus cable cuts RS485 (and the 12 V for bus-fed
  boards) to every board beyond it.
- A mis-crimp that puts 12 V on A or B stops the bus while it lasts; the
  RS485 module v2 (THVD2410) is not harmed.
- **Idle draw: about 15 mA from 12 V with the backlight off** (about
  11 Ah a month); the power LED, if fitted, adds 4.4 mA (about 3 Ah a
  month). The lit backlight adds 15-80 mA depending on the module
  (about 15-20 mA for the NHD-0420DZ-FSW-FBW), so the firmware dims and
  then switches it off after a period with no button or encoder activity.
- **Panel power switch:** ui2 can simply be switched off on its 12 V feed
  (switch after the fuse, rated 3 A DC or more). It's usable again within
  about half a second of switching on. While it's off, its LED outputs go
  dark, and the rest of the RS485 bus keeps working. Don't fit the BIAS
  jumpers on the RS485 module of a board that gets switched off (fit them on
  an always-on board's module); TERM is fine either way.

## Firmware

`firmware/main.c` (Pico SDK, C), version 2.0: the display (size set by
holding 7), encoders, MCP23017, backlight dimming with an idle timeout,
Modbus RTU (map in
[../lib/firmware/REGISTERS.md](../lib/firmware/REGISTERS.md)) and USB text
commands (listed at the top of `main.c`). Host-tested on the PC
(`../lib/firmware/hosttest/`, 314 checks); not yet built with the real SDK or
run on hardware. Check the encoder direction on the bench: +1 is counted when
A changes before B. Firmware 1.x was for the two-display v1 board and does
not run this one (nor 2.0 the v1 board).

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core | $16 |
| ULN2803A, MCP23017, 74AHCT541 + sockets | $4.50 |
| 2 resistor networks | $1.50 |
| 2 x 20-pin and 1 x 16-pin box headers | $1.70 |
| 3266Y contrast trimmer | $1.50 |
| 2 rotary encoders | $5 |
| BC337, JST-XH 5-pin, 17 resistors, 9 capacitors, 1 optional LED (power) | $2.60 |
| PCB (5 for $30) | $6 |
| **Board** | **about $39** |

**Off board:** the NHD-0420DZ-FSW-FBW display, about $20, and a 16-way ribbon cable, about $3: about $23. A generic 20x4 or 16x2 module costs $5-10.

## Protection

The 12 V input, RS485, USB and the OUT-SINK bank (J1) are the series' shared circuits; their results are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits). The cases (N1 board off with its connections live, N2 12 V reversed, N3 wires swapped within a connector, N4 a driven wire shorted to GND) are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 LED1-8 | ULN2803A, flyback diodes to V+ | N1-N4: nothing is harmed. **Known limit:** a shorted LED load, or 12 V on an output while it is on, burns the ULN2803A |
| J2 BTN1-8 | 10k pull-up to 3V3, 10k series to the MCP23017 (GP12 for button 8) | Buttons switch to GND and carry nothing of their own: N1 and N2 have nothing to do. N3: the wrong button reads. N4: reads pressed |
| J8 / J9 encoders | 10k pull-up, 10k series, 10n | As the buttons. N3, A / B swapped: turns the other way. **Known, not fixed (2026-12-11):** a 4-pin bus plug pushed into J8 or J9 (5-pin XH, on the same edge as J6 / J7) one position down puts the bus +12 V on pin 5 (GND): the chain's 3 A fuse blows and every bus-fed board loses power; nothing is harmed. In pins 1-4 the 12 V lands on the switch line behind 10k: harmless. Label the encoder cables |
| J11 LCD (2x8 keyed box header) | the key; U6 (74AHCT541) between the bus pins and the Pico | N1 / N2: the display is powered by this board, so it is off with it. N3: the keyed socket fits one way only, and the ribbon is soldered at the display. N4, a bus line on GND: the display shows garbage and the Pico never sees it, but U6's output drives into the short, which can pass more than its 25 mA rating: a lasting short may cost U6 (socketed, about $1). Known, out of scope: a push-on housing at the display end could slip a pin and put 5 V on the display's ground |
| J6 / J7 +12 V (pin 4) and GND (pin 3) | Pin 4 passed J6 -> J7 only, not connected on this board; pin 3 passed J6 -> J7, joined to this board's GND through F81 (MF-R040 PTC) | N1, N2, N4: nothing on this board. J50 off: the board's return current goes through F81 and the bus GND; above about 0.8 A F81 trips and the board stops, below that it keeps running unnoticed (no harm). The bus keeps working either way. N3, a bus cable with pins 3 and 4 swapped: the chain's 12 V lands on pin 3, and F81 (to this board's GND, which J50 ties to the supply negative) trips; a hard short can blow the chain's 3 A fuse as well. Nothing else is harmed (`../DESIGN.md` section 10). The bus's 12 V is fused once at the cable's start (3 A); each bus-fed board has its own PTC and D80 |
| J6 / J7 A, B, GND | RS485 module v2 (THVD2410, SM24CANB, AC termination) | As the series (DESIGN.md section 10). A mis-crimped cable that puts 12 V on A or B stops the bus while it lasts and harms nothing (module v2 only) |
