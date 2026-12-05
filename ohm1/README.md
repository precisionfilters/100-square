# 100-square OHM1 (resistance meter, 2-wire / 4-wire, isolated)

Measures one resistance, 0 Ω to about 100 MΩ: 4-wire (Kelvin) from 0.1 mΩ
resolution up to 1.5 kΩ, 2-wire with lead null over the whole span. A
buzzer sounds on a short (threshold set over Modbus), and OPEN / SHORT /
LIVE / 4W lights show the state. The measuring side is isolated from the
RV's ground, so something bonded to the chassis can be measured, and a live
circuit on the terminals (up to 30 V DC) reads LIVE and damages nothing.
Reports over RS485 (Modbus RTU, board type 8) and USB. 99.5 x 99.5 mm
series board - see `../BOARD_SERIES.md`.

**Status: laid out, not built; no firmware yet.** The PCB passes DRC, the
connector-room check, the isolation-gap check in its build and the
schematic/netlist check.

## Files

| File | What |
|---|---|
| `ohm1_gerbers.zip` | Upload to JLCPCB / PCBWay (99.5 x 99.5 mm, 2 layers, 1 oz; includes paste: three surface-mount parts) |
| `ohm1.kicad_pcb` | Board, opens in KiCad 10 |
| `ohm1_schematic.pdf`, `ohm1.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` |
| `DESIGN.md` | How it measures, the ranges and accuracy, the isolation, protection and the draft Modbus map |
| `build_ohm1.py`, `silk_ohm1.py` | Regenerate the board with KiCad's Python (`../tools/rebuild.sh ohm1`) |
| `bom_ohm1.csv` | Parts list |

## Wiring (read this first)

```
            S+      F+      F-      S-          4 mm sockets on the bottom edge
            red     red     black   black       (19.05 mm apart; F+ F- take a double plug)

4-wire:  F+ and F- clips on the DUT's ends, S+ and S- clips inside them
2-wire:  F+ and F- only; set holding 0 = 0, short the leads, send NULL
J8 (JST-XH 4, left edge): 1 F+  2 S+  3 S-  4 F-   (in parallel with the sockets)
12 V system: J5 +12V (fuse 1 A), J50 GND; RS485 on J6/J7 as every board
```

- **30 V DC max, never mains.** Up to 30 V either way on any pair of
  terminals, board on or off, reads LIVE and harms nothing; up to about
  50 V it still survives (the 330R force resistors run hot). Above about
  58 V the flameproof 330R open.
- **Isolated, functionally.** The terminals float from the 12 V GND (3 mm
  gap, 1 kV DC converter). It keeps the measurement off the chassis; it is
  not a safety barrier.
- **Test current** 1.0 mA up to 1.5 kΩ; above that, at most 3.5 V
  open-circuit through 1 MΩ or 10 MΩ (F+ positive), so diodes and
  electrolytics in a circuit can show.
- **2-wire** is the default: K1 / K2 join each sense input to its force
  socket on the board. In 4-wire the sense leads must be on the DUT; an
  open one shows "sense open" and the 4W light blinks.

## Connectors

| Ref | What | Pins |
|---|---|---|
| J1 / J2 / J3 / J4 | S+ / F+ / F- / S- | Cliff S16N-2PC 4 mm sockets, right-angle (red, red, black, black) |
| J8 | Terminals in parallel | 1 = F+, 2 = S+, 3 = S-, 4 = F- (JST-XH 4) |
| J5 / J50 | 12 V in / GND | series standard (max 0.1 A, fuse 1 A) |
| J6 / J7 | RS485 | 1 = A, 2 = B, 3 = GND |

## Surface-mount parts

Three, all on the board on lengthened hand-solder pads (`../BOARD_SERIES.md`
section 3a): the **ADS1220** (TSSOP-16, 0.65 mm pitch), the **ISO7741**
(SOIC-16 wide) and four **BAV199** clamps (SOT-23). Solder them first, with
flux and a fine tip or hot air, and check the ADS1220's pins for bridges
under a lens. Everything else is through-hole.

## Pico pin map

| GPIO | Use |
|---|---|
| GP2, GP3, GP4, GP5 | Relays K1, K4, K3, K2 (ULN2003A) |
| GP6 | Buzzer PWM (ULN2003A) |
| GP8, GP9, GP10, GP11 | SPI1 MISO, CS, SCK, MOSI to the ADS1220 through the ISO7741 |
| GP16, GP17, GP18 | RS485 DE, RX, TX |
| GP19, GP20, GP21, GP22 | LEDs SHORT, OPEN, LIVE, 4W |
| GP25 | Pico LED: blinks per reading |

GP7 and GP12-15 are spare.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core: Pico, RS485 (MAX3485, JST-XH, jumpers), 5 V module, 12 V tabs and diodes, inline fuse | $16 |
| ADS1220 | $5 |
| ISO7741 isolator | $4.50 |
| NME0509SC isolated DC/DC | $8 |
| 2 x LP2950, MCP6022, ULN2003A + sockets | $4.20 |
| 4 reed relays | $16 |
| Precision and fusible resistors | $4.50 |
| 4 x Cliff 4 mm sockets | $16 |
| BAV199s, buzzer, LEDs, other R / C | $6 |
| PCB (5 for $30) | $6 |
| **Board** | **about $86** |

**Off board:** 4 mm test leads about $12; a can of conformal coating (about $15) does many boards. The relays and 4 mm sockets are a third of the board.

## Protection

The 12 V input, RS485, USB are the series' shared circuits; their results
are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits).
The cases (N1 board off with its connections live, N2 12 V reversed, N3
wires swapped within a connector, N4 a driven wire shorted to GND) are
`../BOARD_SERIES.md` section 3b; the full table is in `DESIGN.md`
"Protection".

| Connection | Protection | Results |
|---|---|---|
| F+, F- (J2, J3, J8 1 / 4) | 330R 2 W flameproof each; BAV199 to AVDD / AGND; 5V6 Zener holds AVDD | 30 V across them, board on or off: 34 mA, 0.39 W in each 330R, reads LIVE. Swapped: same reading. A terminal on the chassis: nothing (isolated) |
| S+, S- (J1, J4, J8 2 / 3) | 10k each; BAV199; 2k2 in series with K1 / K2 | 30 V: 2.4 mA. Sense clips wrong with 2-wire selected on a live circuit: 14 mA at most through the 2k2. S+ / S- swapped in 4-wire: "sense reversed", magnitude still right |
| Known limits | | Mains, or more than about 58 V, opens the 330R and can destroy the clamps and the ADS1220 (silk: "30 V DC MAX", "NOT FOR MAINS") |

## Firmware

Not written yet. The register map is drafted in `DESIGN.md` ("Draft Modbus
map", board type 8), with the ADS1220 settings for each conversion. USB
commands will be the series' (`R?`, `SAVE`, `SET`, `GET`, `M`, `P`, `V?`,
`?`) plus `NULL`, `CAL LO r`, `CAL 1M r`, `CAL 10M`, `W 2` / `W 4`,
`RANGE n` and `SCAN`.

Two rules from the design review that the firmware must follow (DESIGN.md
section 2): on the divider ranges, choose the PGA gain from its
common-mode limit (52-88 % of full scale), not 90 % of full scale; and
open K1 for the off reading and wait for stored charge to decay before
calling anything LIVE.

## After building

Check AVDD reads 5.0 V on the first board (the 5V6 Zener's leakage just
below its knee isn't specified), then coat the isolated side: the 10 MΩ
range relies on a clean, coated board.
