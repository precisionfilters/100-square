# 100-square RS485 module

The RS485 port of every Pico board (io16, tc4, ui2, level16, bat1, ac2, dc3,
ohm1, tach2), on a small board of its own that plugs into the main board's
U4: two 1x4 female headers on the DIP-8 pattern. The main boards carry
only that socket and the two bus connectors (J6, J7); everything else is
here.

Why a module: the transceiver is the part a wiring fault kills, so it is a
plug-in swap; a surface-mount transceiver costs a fraction of a DIP one;
the module adds a TVS the main boards never had; and an RS485 fix is a new
module, not nine re-spun boards.

**v2 (2026-12-06):** 12 V on A or B (a short, or a wire in the wrong slot
of the bus-powered 4-pin connector) harms nothing: the THVD2410 takes
+-70 V, the termination is AC (no DC through R1), the TVS stays off below
26.7 V and the 2k7 bias resistors take it. The bus stops while the fault
lasts. That covers the modules; a PC's USB adapter on the bus may not
survive it (see `../DESIGN.md` section 10). v1 (SP3485EN, SM712, 330R bias, DC termination) lost its TVS and
bias resistors to that fault.

## Files

| File | What |
|---|---|
| `rs485mod_gerbers.zip` | Upload to JLCPCB / PCBWay (23.4 x 16.2 mm, 2 layers) |
| `rs485mod.kicad_pcb` | Board, opens in KiCad 10 |
| `rs485mod_schematic.pdf`, `rs485mod.kicad_sch` | Schematic, generated from the board by `../lib/make_schematic.py` |
| `build_rs485mod.py`, `silk_rs485mod.py` | Regenerate the board with KiCad's Python (or `bash ../tools/rebuild.sh rs485mod`) |
| `bom_rs485mod.csv` | Parts list |

## The circuit

Standard 8-pin transceiver pinout at the plug: 1 RO -> RX485, 2 RE# and
3 DE <- DE485, 4 DI <- TX485, 5 GND, 6 A, 7 B, 8 3V3. The series' shared
RS485 design (`../DESIGN.md` section 4) explains the values.

| Ref | Part | Job |
|---|---|---|
| U1 | THVD2410DR (TI), SOIC-8 | 3.3 V half-duplex transceiver; A / B +-70 V, powered or not; fail-safe receivers (open, shorted or idle bus reads 1); 250 mA current limit and thermal shutdown |
| D1 | SM24CANB-02HTG (Littelfuse), SOT-23 | TVS on A and B: 24 V stand-off, conducts from 26.7 V, clamps at 50 V (inside U1's 70 V) |
| C1 | 100n | Decoupling, right under U1 between its pins 5 (GND) and 8 (3V3) |
| R5 | 10k | RO pull-up (RX idle-high while U1 transmits) |
| R4 | 10k | DE pull-down (a booting board only listens) |
| JP1, R1, C2 | TERM, 120R + 100n | AC termination: fit on the two boards at the ends of the bus. C2 passes the edges, blocks DC |
| JP2, R2, R3 | BIAS, 2k7 | A to 3V3, B to GND: holds the idle bus at 2-3 V (A above B), so noise between frames can't read as data. Fit both shunts on one board per bus, a board that is on whenever the bus is used, **along the rows** (pins 1-2 and 3-4: the two bars beside the header). 3V3 and GND are on the diagonal, so shunts turned 90 degrees can't short them, but they reverse the bias and the idle bus reads as a 0 |
| J1 | 2 x 1x4 male pin header | The plug, underneath: two 1x4 pieces of standard square-pin header, cut from a 1x40 strip |

## Building one

- Every part is on top. U1 (THVD2410: SOIC-8, check pin 1) and D1 first (hand-solder pads), then the
  0805s, then the two jumper headers.
- The plug: two 1x4 pieces of standard male pin header (square 0.64 mm
  pins), cut from a single-row 1x40 strip, under the module with their
  plastic against it, long pins pointing down. Plug both pieces into a
  main board's U4 (two 1x4 female headers) to hold them 7.62 mm apart and
  straight, lay the module over their short ends, and solder on top.
- Trim the jumper headers' tails flush underneath: they sit over the main
  board.
- Before plugging it in: no bridges on U1, and between pins 5 (GND) and 8
  (3V3) the meter reads open.
- Plug it in pin 1 to pin 1 ("1" beside the square pad, and on the main
  board's outline): the module's notch goes over the notch in the outline.
  Turned round, it puts 3V3 on TX485 and GND on RX485.
- Pull it out by its long edges (the main boards keep 0.8 mm clear along
  them and 1.5 mm at the ends: `../lib/check_connector_room.py`).

## Fit on the main boards

The module covers U4 pin 1 + (-1.4 .. 22.0, -1.4 .. 14.8) mm, less a
5 x 1 mm notch at the top right (tc4's D28 sits there). On the main boards
U4's courtyard is that outline (`../lib/pico_rs485_silk.py`), so DRC keeps
every other part out from under the module, and its silkscreen shows where
it goes. With the jumpers and shunts it stands about 21 mm above the main
board (8.5 mm female headers, the 2.5 mm plug plastic, the board, and the
jumpers and shunts on top).
