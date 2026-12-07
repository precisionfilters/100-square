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
12 V and RS485: the 4-pin bus cable on J6 / J7 (pin 4 = +12 V), as every Pico board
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

## Bus connector and power

One 4-pin JST-XH carries the RS485 pair, GND and 12 V; J6 / J7 are wired
straight through (1 = A, 2 = B, 3 = GND, 4 = +12 V), so one cable runs
board to board. The board takes its 12 V from pin 4 through F80 (MF-R040 PTC,
0.40 A hold) and D80 (1N5822) to V+; it has no 12 V tabs. Details:
[../fresh2/README.md](../fresh2/README.md#bus-connector) (tank5, fresh2's predecessor, was the first
board with it).

- Fuse the bus's 12 V **once, where the bus cable starts**: 3 A (the XH
  contacts' rating), a time-delay (slow-blow) fuse or a breaker. An
  overload on this board trips F80, not the chain; a hard short right at
  the board can blow the chain's fuse as well, and a short on pin 4 itself
  always does.
- Add up the bus-fed boards' maximum currents on one chain (this one
  0.15 A): under 3 A.
- Unplugging a board's cable cuts RS485 and 12 V to every board beyond it.
- **Cable:** XHP-4 housings, SXH-001T-P0.6 crimps, 2-pair 22 AWG stranded,
  **A twisted with B** and **+12 V twisted with GND**. Don't use solid Cat5:
  it crimps poorly. A shield is optional; connect it at one end only.
- A mis-crimp that puts 12 V on A or B stops the bus while it lasts; the
  RS485 module v2 (THVD2410) is not harmed.

**Power LED.** D90 (silk "PWR", 3 mm, optional fit) with R90 2k2 from V+,
about 4.4 mA: on when 12 V reaches the board from the bus, not from USB
alone.

## Connectors

| Ref | What | Pins |
|---|---|---|
| J1 / J2 / J3 / J4 | S+ / F+ / F- / S- | Cliff S16N-2PC 4 mm sockets, right-angle (red, red, black, black) |
| J8 | Terminals in parallel | 1 = F+, 2 = S+, 3 = S-, 4 = F- (JST-XH 4) |
| J6 / J7 | Bus (JST-XH 4-pin, straight through) | 1 = A, 2 = B, 3 = GND, 4 = +12 V; this board runs from pin 4 (max 0.15 A; F80 0.40 A PTC is its fuse) |

## Surface-mount parts

Three, all on the board on lengthened hand-solder pads (`../BOARD_SERIES.md`
section 3a): the **ADS1220** (TSSOP-16, 0.65 mm pitch), the **ISO7741**
(SOIC-16 wide) and four **BAV199** clamps (SOT-23). Solder them first, with
flux and a fine tip or hot air, and check the ADS1220's pins for bridges
under a lens. Everything else is through-hole.

## Pico pin map

| GPIO | Use |
|---|---|
| GP2, GP3, GP4, GP5 | Relays K1, K4, K3, K2 (TBD62003APG) |
| GP6 | Buzzer PWM (TBD62003APG) |
| GP8, GP9, GP10, GP11 | SPI1 MISO, CS, SCK, MOSI to the ADS1220 through the ISO7741 |
| GP16, GP17, GP18 | RS485 DE, RX, TX |
| GP19, GP20, GP21, GP22 | LEDs SHORT, OPEN, LIVE, 4W |
| GP25 | Pico LED: blinks per reading |

GP7 and GP12-15 are spare.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core: Pico, RS485 (module + socket, 4-pin JST-XH), 5 V module, F80 PTC and diodes | $16 |
| ADS1220 | $5 |
| ISO7741 isolator | $4.50 |
| NME0509SC isolated DC/DC | $8 |
| 2 x LP2950, MCP6022, TBD62003APG + sockets | $4.20 |
| 4 reed relays | $16 |
| Precision and fusible resistors | $4.50 |
| 4 x Cliff 4 mm sockets | $16 |
| BAV199s, buzzer, LEDs (+ optional power LED), other R / C | $6 |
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
| J6 / J7 +12 V (pin 4) | F80 PTC 0.40 A, D80 1N5822 | N1, this board off (F80 tripped) with the bus live: fine, 12 V and A / B still pass to the next board. N2 / N3, pin 4 reversed or a cable with pins 3 and 4 swapped: D80 (and D81) block it here, but a pass-through board beyond it trips its F81, and any other ground path (a grounded sensor, a laptop on USB) shorts the chain's 12 V until its 3 A fuse blows (`../DESIGN.md` section 10). N4: an overload after F80 (V+ or its loads) trips F80 and the rest of the chain keeps running; a hard short may blow the chain's fuse too, and a short on pin 4 or its track to F80 always does |
| J6 / J7 A, B, GND | RS485 module v2 (THVD2410, SM24CANB, AC termination) | As the series (DESIGN.md section 10). A mis-crimped cable that puts 12 V on A or B stops the bus while it lasts and harms nothing (module v2 only) |
| J8, a bus cable plugged in by mistake (out of scope: wrong connector) | | Also 4-pin XH. The bus's +12 V reaches F- through the 330R (inside its 30 V rating), A / B / GND reach F+ / S+ / S-: nothing is harmed, readings are wrong |
| Known limits | | Relays need the bus drop at this board under 0.7 V when hot (DESIGN.md, "Why 12 V coils"). Mains, or more than about 58 V, opens the 330R and can destroy the clamps and the ADS1220 (silk: "30 V DC MAX", "NOT FOR MAINS") |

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
