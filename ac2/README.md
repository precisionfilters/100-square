# 100-square AC2 (AC power monitor, two legs)

Measures a 120/240 V split-phase service (RV 50 A shore power or a
generator): RMS volts on each leg, amps on each leg through clamp-on CTs
(up to 50 A per leg; reads to about 70 A), real power, VA, power factor,
frequency, neutral current, energy, and the faults that damage RVs (open
neutral, legs in phase, over/under-voltage). Reports over RS485 (Modbus
RTU) and USB. 99.5 x 99.5 mm series board - see `../BOARD_SERIES.md`.

**Status: layout + firmware 1.1 (host-tested); not built.** The PCB passes
DRC and the isolation check; the firmware runs in the host simulator and as a
virtual board, but has not been built with the Pico SDK.

> **Mains warning.** J1-J3 and everything inside the white outline on the
> board (bottom left) is at line voltage. Wire it with the power off, keep
> the board in a closed enclosure, and use fully insulated receptacles. If
> you aren't comfortable working inside a power centre, have an electrician
> do the connections.

## Files

| File | What |
|---|---|
| `ac2_gerbers.zip` | Upload to JLCPCB / PCBWay (99.5 x 99.5 mm, 2 layers, with paste; note the two internal slots; paste for the two AMC3330s) |
| `ac2.kicad_pcb` | Board, opens in KiCad 10 |
| `ac2_schematic.pdf`, `ac2.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` |
| `DESIGN.md` | How each circuit works, the isolation design and the maths |
| `TESTING.md` | Bring-up without mains first, then on the line, with expected readings |
| `build_ac2.py`, `silk_ac2.py` | Regenerate the board with KiCad's Python |
| `bom_ac2.csv` | Parts list |
| `firmware/` | Pico firmware (Modbus map in `../lib/firmware/REGISTERS.md`, board type 6) |

## Wiring (read this first)

```
power centre / transfer switch (power OFF)
  L1 bus ── 1 A fuse (in-line holder) ── 18 AWG ── J1 L1
  L2 bus ── 1 A fuse (in-line holder) ── 18 AWG ── J3 L2
  neutral bar ─────────────────────────── 18 AWG ── J2 N
  CT1 clamped round the L1 conductor, arrow toward the loads ── J10 CT1
  CT2 clamped round the L2 conductor, arrow toward the loads ── J11 CT2
12 V and RS485: the 4-pin bus cable on J6 / J7 (pin 4 = +12 V), as every Pico board
```

- **Fuse each hot tap at the panel end.** The 50 A breaker can't protect
  18 AWG wire; the fuse at the tap point does. Use a fuse holder rated for
  the line (e.g. a midget 10 x 38 mm fuse in an in-line or DIN holder).
- **Tabs:** 1/4" (6.35 mm) fully insulated female receptacles on all three
  mains wires; nothing bare.
- **CTs:** any clamp-on CT with a **voltage** output of 1 V at its rating
  (SCT-013-050 is 50 A : 1 V). Set its rating in holding register 4 / 5 if
  it isn't 50 A.
- **CT connectors J10 / J11** are JST-XH 3-pin (the bus connectors J6 / J7
  are the 4-pin size of the same family): cut the CT's 3.5 mm plug off and crimp an XHP-3 housing (SXH-001T-P0.6
  contacts). Pin 1 (T) = the wire that went to the plug tip, pin 2 (S) =
  the sleeve wire, pin 3 (G) = cable shield if it has one, else empty. If a
  leg's power reads negative, the two wires are swapped (or the CT faces
  the wrong way); swapping them back fixes it. Don't use a current-output CT (e.g. SCT-013-000) without a
  burden: unplugged from the board while clamped on a loaded wire, its
  secondary can reach a dangerous voltage.
- **30 A service** (one 120 V leg): wire L1 and N only, fit CT1 only. L2
  reads as absent, which is not a fault.
- The CT and 12 V sides are isolated from the mains by the two AMC3330s
  (reinforced, 8 mm creepage) and 6 mm of clear board between the mains
  section and everything else. Board GND is the 12 V negative.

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

## Readings and faults (Modbus, board type 6)

Per leg: V, A, W, VA, PF, Wh; plus frequency, the phase of L2 against L1
(about 180° normally), neutral current, the 12 V supply and min/max voltage.
Status bits flag: leg present, under/over-voltage (default 104 / 132 V),
over-current (50 A), **legs in phase** (a 30-to-50 A adapter or a generator in
120 V-only mode), **open neutral suspected** (legs differ by more than 15 V),
an isolator not running (DIAG), ADC fault, frequency outside 57-63 Hz, and a
CT on backwards. Full map: `../lib/firmware/REGISTERS.md`.

LEDs: **L1**, **L2** on when the leg is present and within limits, blinking
when it is out of limits; **FAULT** on for open neutral, an isolator or ADC
fault or bad frequency, blinking when the legs are in phase.

## Calibration

The voltage path is accurate to about 0.5 % out of the box (0.1 % sense
resistor, the AMC3330's 0.2 % gain); the CTs are a few percent. With a
trusted meter, adjust holding registers 6-9 (gain, 0.01 % steps) and, for
power factor, 10-11 (CT phase, 0.01° steps). The test tool's AC2 page does it.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core: Pico, RS485 (module + socket, 4-pin JST-XH), 5 V module, F80 PTC and diodes | $16 |
| 2 x AMC3330 isolated amplifiers | $13 |
| MCP3208 + socket | $3.90 |
| LM4040 reference | $1 |
| 4 high-voltage + 2 x 0.1 % resistors | $4.60 |
| 21 resistors, 30 capacitors, 3 LEDs + 1 optional power LED | $5.60 |
| 3 line tabs, 2 CT jacks (JST-XH) | $2.20 |
| PCB (5 for $30) | $6 |
| **Board** | **about $52** |

**Off board:** 2 x SCT-013-050 clamp-on CTs about $10 each, 2 line fuses and holders about $8: about $28.

## Protection

The 12 V input, RS485, USB are the series' shared circuits; their results are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits). The cases (N1 board off with its connections live, N2 12 V reversed, N3 wires swapped within a connector, N4 a driven wire shorted to GND) are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 L1 / J3 L2 / J2 N | 2 x 1.1M (1.6 kV each) into the AMC3330's isolated input; 1 A panel fuse | N1, board off with mains on: the AMC3330's high side is unpowered and 77 µA flows into its input clamp, harmless. N2: the mains side is isolated from the 12 V side. N3, L1 and L2 swapped: legs swapped against the CTs, power and PF wrong. L and N swapped: phase inverted, a false "legs in phase" flag. Known, out of scope: mains on the bus connector or on a CT connector destroys parts |
| J6 / J7 +12 V (pin 4) | F80 PTC 0.40 A, D80 1N5822 | N1, this board off (F80 tripped) with the bus live: fine, 12 V and A / B still pass to the next board. N2 / N3, pin 4 reversed or a cable with pins 3 and 4 swapped: D80 (and D81) block it here, but a pass-through board beyond it trips its F81, and any other ground path (a grounded sensor, a laptop on USB) shorts the chain's 12 V until its 3 A fuse blows (`../DESIGN.md` section 10). N4: an overload after F80 (V+ or its loads) trips F80 and the rest of the chain keeps running; a hard short may blow the chain's fuse too, and a short on pin 4 or its track to F80 always does |
| J6 / J7 A, B, GND | RS485 module v2 (THVD2410, SM24CANB, AC termination) | As the series (DESIGN.md section 10). A mis-crimped cable that puts 12 V on A or B stops the bus while it lasts and harms nothing (module v2 only) |
| J10 / J11 CT (1 tip, 2 VMID, 3 GND) | 10k / 15k divider, 10n; voltage-output CT (1 V at rating) with its own burden | N1, board off with load current flowing: under 0.1 mA into the MCP3208. N2: the CT floats. N3, CT backwards on the wire or tip / sleeve swapped: power reads negative and the CT-reversed flag is set. CT1 and CT2 swapped: readings on the wrong leg. N4: a tip on GND reads wrong. **Known limit:** a current-output CT with no burden (SCT-013-000) is not supported and can destroy U6 and R21 |
