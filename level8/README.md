# 100-square LEVEL8 (8-channel tank level, Raspberry Pi Pico)

Conductive-probe level sensor for RV tanks (antifreeze, fresh, grey or black
water): one common probe plus up to 8 level probes, read by a Raspberry Pi
Pico and reported over RS485 (Modbus RTU) or USB. 99.5 x 99.5 mm series board -
see `../BOARD_SERIES.md`. It replaces level4 (now in `../archive/level4/`):
the sensitivity, slosh delay and wet/dry sense are firmware settings instead
of trimmers, RC delays and switches.

**Status: board layout only.** The PCB passes DRC; the firmware is not written
yet, and nothing has been built.

## Files

| File | What |
|---|---|
| `level8_gerbers.zip` | Upload to JLCPCB / PCBWay (99.5 x 99.5 mm, 2 layers) |
| `level8.kicad_pcb` | Board, opens in KiCad 10 |
| `level8_schematic.pdf`, `level8.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` (so it always matches the PCB) |
| `DESIGN.md` | How each circuit works and why the values are what they are |
| `TESTING.md` | Power-up and test procedure, with expected readings |
| `build_level8.py`, `silk_level8.py` | Regenerate the board with KiCad's Python |
| `../lib/pico_rs485_block.py`, `../lib/pico_rs485_silk.py` | RS485 + 5 V section, shared with the other Pico boards |
| `bom_level8.csv` | Parts list |

## Connectors

| Connector | What |
|---|---|
| J1 PROBES (right edge, standard PROBE bank) | pins 1, 3 = common probe; 5, 7 ... 19 = probes 1-8; even pins GND. Same pinout as level4, so its probe cable fits |
| J6, J7 BUS (JST-XH **4-pin**, right edge) | 1 = A, 2 = B, 3 = GND, **4 = +12 V**, straight through (daisy chain). This board runs from pin 4 (no 12 V tabs). **12 V current: 0.1 A max**; F80 (0.25 A PTC) is this board's fuse. U4 takes the plug-in RS485 module, with its TERM and BIAS jumpers, as on the other Pico boards |

## Bus connector and power

One 4-pin JST-XH carries the RS485 pair, GND and 12 V; J6 / J7 are wired
straight through, so one cable runs board to board. The board takes its
12 V from pin 4 through F80 (MF-R025 PTC, 0.25 A hold) and D80 (1N5822) to
V+. Details: [../tank5/README.md](../tank5/README.md#bus-connector) (tank5
was the first board with it).

- Fuse the bus's 12 V **once, where the bus cable starts**: 3 A (the XH
  contacts' rating), a time-delay (slow-blow) fuse or a breaker. An
  overload on this board trips F80, not the chain; a hard short right at
  the board can blow the chain's fuse as well, and a short on pin 4 itself
  always does.
- Add up the bus-fed boards' maximum currents on one chain (this one
  0.1 A): under 3 A.
- Unplugging a board's cable cuts RS485 and 12 V to every board beyond it.
- **Cable:** XHP-4 housings, SXH-001T-P0.6 crimps, 2-pair 22 AWG stranded,
  **A twisted with B** and **+12 V twisted with GND**. Don't use solid Cat5:
  it crimps poorly. A shield is optional; connect it at one end only.
- A mis-crimp that puts 12 V on A or B stops the bus while it lasts; the
  RS485 module v2 (THVD2410) is not harmed.

**Power LED.** D90 (silk "PWR", 3 mm, optional fit) with R90 2k2 from V+,
about 4.4 mA: on when 12 V reaches the board from the bus, not from USB
alone. There are no per-probe LEDs: read wet, slosh delay and probe fault
over Modbus or USB (`S?`).

## How a probe is read

The Pico drives the common probe with a ~1 kHz square wave (GP27 -> 1k ->
1 uF), so only AC reaches the liquid and the probes don't corrode. Each level
probe comes back through its own 100 nF cap to a node biased at 1.65 V
(100k), then through 10k to a 74HC4051 analog switch and the Pico's ADC
(GP26). When liquid bridges the common probe and a level probe, the node
follows the drive wave; the firmware samples it at the end of each half of the
wave and takes the difference. Dry gives about 0 V; wet gives up to about
2.8 V for conductive water and still about 0.5 V for a liquid around 500k.

| Pico pin | Use |
|---|---|
| GP2-GP9 | free (the probe LEDs were removed on 2026-12-06; firmware 1.0 still drives these pins, harmless with nothing on them) |
| GP13, GP14, GP15 | 74HC4051 S0, S1, S2 |
| GP26 (ADC0) | 74HC4051 output |
| GP27 | common-probe drive |
| GP16, GP17, GP18 | RS485 DE, RX, TX |

74HC4051 channel per probe (for the firmware): P1 = Y4, P2 = Y6, P3 = Y7,
P4 = Y5, P5 = Y3, P6 = Y0, P7 = Y1, P8 = Y2 (chosen for the board layout).

## Firmware

`firmware/main.c` (Pico SDK, C), version 1.0: probe drive and synchronous
sampling, per-probe threshold with hysteresis, slosh delay, probe-order fault,
LED outputs (GP2-GP9, no longer fitted), settings in flash, Modbus RTU (map in
[../lib/firmware/REGISTERS.md](../lib/firmware/REGISTERS.md)) and USB text
commands (`R?` shows every probe's raw swing for calibration). Host-tested on
the PC (`../lib/firmware/hosttest/`, 294 checks); not yet built with the real
SDK or run on hardware. Calibrate thresholds at the drive frequency in use:
the reading drops at low frequencies (about 25 % at 100 Hz).

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core: Pico, RS485 (module + socket, 4-pin JST-XH), 5 V module, F80 PTC and diodes | $16 |
| 74HC4051 + socket | $0.90 |
| 2 resistor networks | $1.50 |
| 20-pin box header | $0.60 |
| 1 optional LED (power), 4 resistors, 12 capacitors | $1 |
| PCB (5 for $30) | $6 |
| **Board** | **about $26** |

**Off board:** 9 stainless probes (316 rod or bolts) and wire, about $10.

## Protection

The 12 V input, RS485, USB are the series' shared circuits; their results are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits). The cases (N1 board off with its connections live, N2 12 V reversed, N3 wires swapped within a connector, N4 a driven wire shorted to GND) are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 COM (pins 1, 3) | C3 1u 50 V DC block, R3 1k to GP27 | N1: the probes are driven by this board only, so nothing is live. N3, COM swapped with a probe: readings wrong. N4, COM on grounded metal: reads dry, 3.3 mA peaks. **Known, N2 installed:** if the tank's liquid touches grounded metal, the board's GND jumping by 14.6 V steps through C3 into GP27 (about 11 mA for 1 ms, past the RP2040's rating). A plastic tank with plastic fittings sees nothing |
| J1 probes 1-8 | C 100n, 100k to VMID, 10k to the 74HC4051, then GP26 | N1: nothing live. N3: wrong levels read. N4: reads wet or dry. N2 installed, as COM but about 1.2 mA |
| J1 GND (even pins) | GND | Not used by the probes |
| J6 / J7 +12 V (pin 4) | F80 PTC 0.25 A, D80 1N5822 | N1, this board off (F80 tripped) with the bus live: fine, 12 V and A / B still pass to the next board. N2 / N3, pin 4 reversed or a cable with pins 3 and 4 swapped: D80 (and D81) block it here, but a pass-through board beyond it trips its F81, and any other ground path (a grounded sensor, a laptop on USB) shorts the chain's 12 V until its 3 A fuse blows (`../DESIGN.md` section 10). N4: an overload after F80 (V+ or its loads) trips F80 and the rest of the chain keeps running; a hard short may blow the chain's fuse too, and a short on pin 4 or its track to F80 always does |
| J6 / J7 A, B, GND | RS485 module v2 (THVD2410, SM24CANB, AC termination) | As the series (DESIGN.md section 10). A mis-crimped cable that puts 12 V on A or B stops the bus while it lasts and harms nothing (module v2 only) |
