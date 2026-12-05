# 100-square RELAY4 (4 x T9A power relays)

Four TE / Potter & Brumfield T9A 30 A relays driven straight from an OUT-SINK
bank, e.g. the IO16 board's J1 or J3. Two identical boards cover one
8-channel bank: the second plugs into the first one's THRU header.
99.5 x 99.5 mm series board - see `../BOARD_SERIES.md`.

## Files

| File | What |
|---|---|
| `relay4_gerbers.zip` | Upload to JLCPCB / PCBWay (2 layers, 100 x 100 mm tier) |
| `relay4.kicad_pcb` | Board, opens in KiCad 10 |
| `relay4_schematic.pdf`, `relay4.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` (so it always matches the PCB) |
| `DESIGN.md` | How each circuit works and why the values are what they are |
| `TESTING.md` | Power-up and test procedure, with expected readings |
| `build_relay4.py`, `silk_relay4.py` | Regenerate the board with KiCad's Python |
| `bom_relay4.csv` | Parts list |
| `../lib/rv_series.pretty` | Generic T9A footprint (+ `make_t9a_footprint.py`, simple 3D body) |

## Connectors

| Connector | Pins 1, 3 | Pins 5, 7, 9, 11 | Pins 13-19 | Even pins |
|---|---|---|---|---|
| J1 IN (left) | V+ | relays K1-K4 | passed to THRU | GND |
| J2 THRU (right) | V+ | IN channels 5-8 | not connected | GND |
| J50 GND, J5 +12 V (6.35 mm tabs, lower-left edge below J1) | J5 = +12 V (through D1), J50 = GND | | | |

- **Chaining:** ribbon from the IO16 OUT1-8 header to board A's IN, and from
  board A's THRU to board B's IN. Board A switches OUT1-4, board B OUT5-8.
- **Coil power** comes from bank V+ (pins 1, 3), which the ribbon joins to
  the driver board's V+. Normally leave relay4's J5 / J50 unconnected and let
  the driver board's 12 V feed power the coils (they are that bank's load,
  already in its 12 V maximum). Feed relay4's J5 only when the driver board
  has no 12 V feed of its own; it then powers the driver board too, through
  the ribbon, so fuse it for both. Never feed both from different supplies.
- **Loads** connect to the 6.35 mm quick-connect tabs on top of each relay,
  never through the PCB. The relay's contact pins are soldered for strength
  only and are isolated, with 3.2 mm clear of all other copper.

## Ratings

- **Contacts (normally open):** 20 A @ 28 VDC resistive, 30 A @ 240 VAC
  general purpose (TE datasheet, AgCdO, 1 W coil). For 12 V motors and pumps,
  plan on less than the resistive figure.
- **Coil:** 12 VDC, 144 ohm, 83 mA, 1 W; operates at 9 V, releases below 1.2 V.
- **12 V current: 0.35 A max for this board (4 coils + LEDs), 0.7 A when it
  also powers a second board through THRU. Fuse the 12 V feed at 2 A**
  (1.5 x 0.7 A), or for the whole group if it also powers the driver board. Fuse
  every load circuit separately, sized for its wire.

## Parts per relay

A 1N4001 flyback diode sits right across each coil (the ULN2803A at the far
end of the ribbon has its own too), and an LED + 2k2 lights while the relay is
energized.

The footprint is generic for the T9A PCB family (termination codes 1 and 2):
all three contact holes are present, so SPST-NO, SPST-NC and SPDT versions all
fit; single-throw relays just leave a hole empty.

Not yet built or tested.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| 4 x TE T9AS1D22-12 relays | $18 |
| 2 x 20-pin box headers | $1.20 |
| 12 V tabs, inline fuse | $3.20 |
| 4 LEDs, 5 diodes, 4 resistors | $1.80 |
| PCB (5 for $30) | $6 |
| **Board** | **about $30** |

**Off board:** Load receptacles, about $0.25 each. No Pico: it hangs off another board's bank.

## Protection

relay4 has no microcontroller. Its 12 V input is the series standard (D1
1N5822, see [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits));
the cases are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 IN / J2 THRU, channel pins | 144R coil to V+, 1N4001 across it, 2k2 + LED | N1, relay4's own 12 V off and the driver board on: the driver's bank V+ powers the coils through the ribbon, so the relays still switch (the normal way to run it); D1 keeps that V+ off J5. N2: D1 blocks; installed, the ribbon's GND carries the reversed supply until its fuse blows. N3, channels swapped: the wrong relay. N4, a channel pin on GND: that relay stays on with the full supply on its coil (up to 139 % of rated power at 14.6 V): it runs warm but is not harmed in normal use |
| J1 / J2 pins 1, 3 | V+ behind D1 | N4: the feeding board's fuse blows |
| K1-K4 contact tabs | not on any net; 3.2 mm keep-out; the load's own fuse | N3, NO and NC swapped: the load works backwards. **Known limit:** contacts rated 20 A at up to 28 VDC (30 A at 240 VAC); no DC rating above 28 V. Fuse every load (ATO, 20 A or less) near its source |
