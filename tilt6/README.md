# 100-square TILT6 (trailer level panel, 6 LEDs)

A passive panel for the front of the trailer: six 10 mm LEDs in a cross,
driven by fresh2's OUT-SINK bank (its J1 LEVEL LEDS) over a 20-way ribbon.
It reads like a bubble level: the two greens in the middle light when the
trailer is level, and a red on an arm lights on the side that is low,
blinking when it is nearly level. Work the jacks until both greens are on.
99.5 x 99.5 mm series board - see `../BOARD_SERIES.md`. No microcontroller:
fresh2's tilt sensor and firmware decide what lights.

**Status: board layout.** Passes DRC; nothing built yet.

## Files

| File | What |
|---|---|
| `tilt6_gerbers.zip` | Upload to JLCPCB / PCBWay (2 layers, 100 x 100 mm tier) |
| `tilt6.kicad_pcb` | Board, opens in KiCad 10 |
| `tilt6_schematic.pdf`, `tilt6.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` |
| `DESIGN.md` | How it works and why the values are what they are |
| `TESTING.md` | Test procedure |
| `build_tilt6.py`, `silk_tilt6.py` | Regenerate the board with KiCad's Python |
| `bom_tilt6.csv` | Parts list |

## The LEDs

| LED | Where | fresh2 output (J1 pin) | Lights when |
|---|---|---|---|
| D1 red | left arm, "LOW" | OUT1 (5) | the left side is low (as you face the panel) |
| D2 green | centre, "WIDTH" | OUT2 (7) | level side to side (within 0.30 degree) |
| D3 red | right arm, "LOW" | OUT3 (9) | the right side is low |
| D4 red | top arm, "FRONT LOW" | OUT4 (11) | the front (tongue end) is low |
| D5 green | centre, "LENGTH" | OUT5 (13) | level front to back |
| D6 red | bottom arm, "REAR LOW" | OUT6 (15) | the rear is low |

A red is **steady** when that side is more than 1.00 degree low and
**blinks** (1 Hz) between 0.30 and 1.00 degree; both bands are fresh2
settings (its holding 14 / 15). **Both greens blinking fast** (4 Hz) means
fresh2's tilt sensor isn't answering: don't trust the panel. Brightness and
auto-off are fresh2 settings too (holding 16 / 17).

**Setting it up.** Which red means which side depends on how fresh2 is
mounted, so it is set once on fresh2: with the trailer parked level send
`ZERO T`, then lower the left side a little (or raise the right: a jack,
or a block under the wheel) and check D1 (the left red) lights; if D3 lights instead, flip the sign of fresh2's
width axis code (holding 1: +X <-> -X, codes 0 <-> 3, 1 <-> 4, 2 <-> 5).
Then the same at the front: lower the front and check D4 (the top red)
lights, else flip the length axis (holding 0).
fresh2's `L?` shows which outputs are on.

## Connector

| Connector | What |
|---|---|
| J1 LEVEL LEDS (left edge, 20-pin box header) | 1, 3 = V+ (12 V from fresh2); 5-15 = OUT1-6, one LED each; 17, 19 (fresh2's spare OUT7 / OUT8) and **all even pins not connected** |

The series bank's even pins are GND; this board leaves them open, because
the LEDs need only V+ and their OUT pin. A ribbon with one socket crimped
the wrong way round (pin n to pin 21 - n) then meets only open pins and
every LED stays off; with them grounded, it would tie fresh2's V+ to its
outputs.

**Cable:** 20-way 1.27 mm grey ribbon with a keyed 2x10 IDC socket at each
end, both crimped the same way (red stripe to pin 1 at both ends), fresh2
J1 to tilt6 J1. 0.1 A at most: any length that reaches.

## Mounting

The LEDs are on the front and stand about 17 mm tall; the board fits the
series' standoffs and the same enclosures as the other boards. Outside, use
an IP65 box with a **clear lid** (polycarbonate), the board on standoffs so
the LED tops sit a few mm behind the lid, and the ribbon in through a cable
gland at the bottom. Mount it where you can see it from the tongue jack and
from beside the stabiliser jacks, out of direct sun if you can (the lid
glares).

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| 6 x 10 mm LEDs (4 red, 2 green) | $2 |
| 6 resistors | $0.60 |
| 20-pin box header | $0.60 |
| PCB (5 for $30) | $6 |
| **Board** | **about $9** |

**Off board:** a 20-way ribbon with 2 IDC sockets, about $3; a clear-lid
IP65 box and a cable gland, about $15.

## Protection

tilt6 has no supply of its own: fresh2's J1 feeds it (V+ there is behind
fresh2's F80 PTC and D80). The cases are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 V+ (pins 1, 3) | fresh2's F80 PTC 0.50 A | N1, fresh2 off: nothing live. N2: fresh2's D80 blocks a reversed supply before it reaches the ribbon. N4, V+ shorted on the panel: fresh2's F80 trips; the rest of the bus keeps running |
| J1 OUT1-6 | 910R / 820R in series with each LED | N3, two OUT wires swapped: the wrong LED lights. N4, an OUT wire on V+ (resistor bypassed by a fault on the panel): fresh2's ULN2803A channel can burn when it turns on (`../DESIGN.md` section 10, OUT-SINK known limit). The resistors sit right beside their LEDs, and in the ribbon every OUT wire lies between two GND wires (fresh2's even pins), never beside V+. A ribbon crimped backwards: every LED off, nothing harmed (above) |
| LEDs | their resistors | An LED fitted backwards doesn't light. When its output turns on it sees about 11 V reverse through its resistor, past the usual 5 V reverse rating: the resistor keeps the current to a few mA at most and it usually survives, but turn it round before relying on it |
