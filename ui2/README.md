# 100-square UI2 (user-interface board)

A Raspberry Pi Pico panel controller for the RV series: two 20x4 character
displays, 8 LED outputs for 12 V panel indicators, 8 button inputs and two
rotary encoders with push switches, reachable over RS485 (Modbus RTU) or USB.
99.5 x 99.5 mm series board - see `../BOARD_SERIES.md`.

**Status: board layout only.** The PCB passes DRC; the firmware is not written
yet, and nothing has been built.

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
| Displays | J11, J12 (1x16, 2.54 mm) | HD44780 4-bit bus straight off the Pico: RS + D4-D7 shared, own E per display, R/W tied to GND. Contrast trimmer RV1/RV2 and a PWM-dimmed backlight (BC337) per display |
| LEDs | J1 (20-pin bank, OUT-SINK) | MCP23017 port A -> ULN2803A. 12 V panel indicators with built-in resistors go between V+ (pins 1/3) and LEDn |
| Buttons | J2 (20-pin bank, IN-SW, bottom edge) | Each button between its channel pin and the GND pin beside it. 10k pull-up + 10k series per channel. Buttons 1-7 on the MCP23017, button 8 on GP12 |
| Encoders | J8, J9 (JST-XH 5-pin, right edge above RS485) | 1 = A, 2 = GND (common), 3 = B, 4 = switch, 5 = GND. 10k pull-up, 10k series, 10 nF per line |
| RS485 | J6, J7 (JST-XH 3-pin) | Same as the IO16 boards: 1 = A, 2 = B, 3 = GND; TERM and BIAS jumpers |
| Power | J5 +12 V, J50 GND (6.35 mm tabs; D80 blocks a reversed supply) | 1 A switching regulator (in the 7805 holes) feeds the displays and the Pico |

## Pico pin map

| GPIO | Use | GPIO | Use |
|---|---|---|---|
| GP0, GP1, GP2 | encoder 1 A, B, switch | GP16 | RS485 DE (+RE#) |
| GP3, GP4, GP5 | encoder 2 A, B, switch | GP17 | RS485 RX (SP3485 RO) |
| GP6-GP9 | spare | GP18 | RS485 TX (SP3485 DI) |
| GP10, GP11 | backlight 1, 2 (PWM 5A, 5B) | GP19-GP22 | display D7, D6, D5, D4 |
| GP12 | button 8 | GP26, GP27 | display E2, E1 |
| GP13 | MCP23017 INTB | GP28 | display RS |
| GP14, GP15 | I2C1 SDA, SCL (MCP23017 at 0x20) | | |

## Wiring and power

- **Displays:** use a short 16-way ribbon or jumper cable (under ~30 cm) to a
  standard 20x4 HD44780 module (5 V). Pin 1 is GND and has the square pad on
  the board - a reversed cable puts 5 V on the display's ground and kills it.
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
