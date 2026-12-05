# 100-square UI2 (user-interface board)

A Raspberry Pi Pico panel controller for the RV series: two 20x4 character
displays, 8 LED outputs for 12 V panel indicators, 8 button inputs and two
rotary encoders with push switches, reachable over RS485 (Modbus RTU) or USB.
99.5 x 99.5 mm series board - see `../BOARD_SERIES.md`.

**Status: layout + firmware 1.2 (host-tested); not built.** The PCB passes
DRC; the firmware runs in the host simulator and as a virtual board, but
has not been built with the Pico SDK.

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
| `bom_ui2.csv` | Parts list |

## What's on it

| Block | Connector | Notes |
|---|---|---|
| Displays | J11 (left of the Pico), J12 (right of it): 16-pin (2x8) keyed box headers | 16-way IDC ribbon, its far end soldered into the display. HD44780 4-bit bus straight off the Pico: RS + D4-D7 shared, own E per display, R/W tied to GND. Contrast trimmer RV1/RV2 and a PWM-dimmed backlight (BC337) per display |
| LEDs | J1 (20-pin bank, OUT-SINK) | MCP23017 port A -> ULN2803A. 12 V panel indicators with built-in resistors go between V+ (pins 1/3) and LEDn |
| Buttons | J2 (20-pin bank, IN-SW, bottom edge) | Each button between its channel pin and the GND pin beside it. 10k pull-up + 10k series per channel. Buttons 1-7 on the MCP23017, button 8 on GP12 |
| Encoders | J8, J9 (JST-XH 5-pin, right edge above RS485) | 1 = A, 2 = GND (common), 3 = B, 4 = switch, 5 = GND. 10k pull-up, 10k series, 10 nF per line |
| RS485 | J6, J7 (JST-XH 3-pin) | Same as the IO16 boards: 1 = A, 2 = B, 3 = GND; TERM and BIAS jumpers |
| Power | J5 +12 V, J50 GND (6.35 mm tabs; D80 blocks a reversed supply) | 1 A switching regulator (R-78E5.0-1.0) feeds the displays and the Pico |

## Pico pin map

| GPIO | Use | GPIO | Use |
|---|---|---|---|
| GP0, GP1 | spare | GP16 | RS485 DE (+RE#) |
| GP2-GP5 | display D4, D5, D6, D7 | GP17 | RS485 RX (MAX3485 RO) |
| GP6, GP7 | display E2, E1 | GP18 | RS485 TX (MAX3485 DI) |
| GP8 | display RS | GP19, GP20, GP21 | encoder 2 switch, B, A |
| GP9 | spare | GP22 | encoder 1 switch |
| GP10, GP11 | backlight 1, 2 (PWM 5A, 5B) | GP26, GP27 | encoder 1 B, A |
| GP12 | button 8 | GP28 | spare |
| GP13 | MCP23017 INTB | | |
| GP14, GP15 | I2C1 SDA, SCL (MCP23017 at 0x20) | | |

## Wiring and power

- **Displays:** a 16-way ribbon (under ~30 cm) with a 2x8 IDC socket at the
  board end; strip its far end and solder conductor 1-16 into the 20x4
  HD44780 module's holes 1-16 in order (a 2x8 IDC socket puts conductor n on
  pin n, so the ribbon's red stripe = pin 1 = GND). The box header's key
  stops the socket going on backwards or one pin over, and the soldered
  display end can't move, so the cable can only go on one way. Don't fit a
  header and a push-on housing at the display end instead: that end could
  then slip a pin, which puts 5 V on the display's ground and can kill the
  display and the Pico.
  If your module has no backlight resistor of its own, fit R21/R22 =
  (5 V - LED forward voltage) / current instead of the wire link.
- **LEDs:** standard series OUT-SINK bank, so a relay board can plug in here
  too. Keep the bank to about 1 A total.
- **Buttons:** wire buttons to GND (the even pins); nothing else is needed. The
  inputs survive 12 V by mistake, but they are not meant for it.
- **12 V current: 1.25 A max, fuse at 2 A** (LED bank 1 A, plus about 0.45 A at
  5 V for two backlights and the Pico through the switching regulator). The
  displays need the 12 V input; on USB alone only the Pico runs.
- **Idle draw: about 15-20 mA from 12 V with the backlights off** (about
  13 Ah a month). Each lit backlight adds 30-80 mA, so the firmware dims and
  then switches them off after a period with no button or encoder activity.
- **Panel power switch:** ui2 can simply be switched off on its 12 V feed
  (switch after the fuse, rated 3 A DC or more). It's usable again within
  about half a second of switching on. While it's off, its LED outputs go
  dark, and the rest of the RS485 bus keeps working. Don't fit the BIAS
  jumpers on a board that gets switched off (fit them on an always-on board);
  TERM is fine either way.

## Firmware

`firmware/main.c` (Pico SDK, C), version 1.0: both displays, encoders,
MCP23017, backlight dimming with an idle timeout, Modbus RTU (map in
[../lib/firmware/REGISTERS.md](../lib/firmware/REGISTERS.md)) and USB text
commands (listed at the top of `main.c`). Host-tested on the PC
(`../lib/firmware/hosttest/`, 285 checks); not yet built with the real SDK or
run on hardware. Check the encoder direction on the bench: +1 is counted when
A changes before B.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core (with the 1 A 5 V module) | $17 |
| ULN2803A, MCP23017 + sockets | $3.30 |
| 2 resistor networks | $1.50 |
| 2 x 20-pin and 2 x 16-pin box headers | $2.20 |
| 2 x 3266Y contrast trimmers | $3 |
| 2 rotary encoders | $5 |
| BC337s, JST-XH 5-pin, 17 resistors, 8 capacitors | $3 |
| PCB (5 for $30) | $6 |
| **Board** | **about $41** |

**Off board:** 2 x 20x4 HD44780 displays, about $10 each, and 2 x 16-way ribbon cables, about $3 each: about $26.

## Protection

The 12 V input, RS485, USB and the OUT-SINK bank (J1) are the series' shared circuits; their results are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits). The cases (N1 board off with its connections live, N2 12 V reversed, N3 wires swapped within a connector, N4 a driven wire shorted to GND) are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 LED1-8 | ULN2803A, flyback diodes to V+ | N1-N4: nothing is harmed. **Known limit:** a shorted LED load, or 12 V on an output while it is on, burns the ULN2803A |
| J2 BTN1-8 | 10k pull-up to 3V3, 10k series to the MCP23017 (GP12 for button 8) | Buttons switch to GND and carry nothing of their own: N1 and N2 have nothing to do. N3: the wrong button reads. N4: reads pressed |
| J8 / J9 encoders | 10k pull-up, 10k series, 10n | As the buttons. N3, A / B swapped: turns the other way |
| J11 / J12 LCD (2x8 keyed box headers) | the key; the bus pins go straight to the Pico | N1 / N2: the displays are powered by this board, so they are off with it. N3: the keyed socket fits one way only, and the ribbon is soldered at the display. N4, a bus line on GND: the display shows garbage, the Pico's 2 mA drive is harmless. Known, out of scope: a push-on housing at the display end could slip a pin and put 5 V on the display's ground |
