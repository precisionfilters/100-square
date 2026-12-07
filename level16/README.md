# 100-square LEVEL16 (16-probe tank levels, up to 4 tanks, Raspberry Pi Pico)

Conductive-probe level sensor for the RV's holding tanks (grey, black, also
fresh or antifreeze): **16 probes in two banks**, grouped in firmware into
**up to 4 tanks**, each tank with its own common (its bottom screw), read by
a Raspberry Pi Pico and reported over RS485 (Modbus RTU) or USB. 99.5 x 99.5
mm series board - see `../BOARD_SERIES.md`. It replaces level8 (8 probes,
now in `../archive/level8/`) and is the probe half of the retired tank5
(`../archive/tank5/`), on tank5's layout. Fresh tanks on pressure sensors
and the trailer's tilt are fresh2's (`../fresh2/`).

**Status: board layout and firmware.** The PCB passes DRC; the firmware
(1.0, below) builds with the Pico SDK and passes its host tests. Nothing has
been built yet.

## Files

| File | What |
|---|---|
| `level16_gerbers.zip` | Upload to JLCPCB / PCBWay (99.5 x 99.5 mm, 2 layers) |
| `level16.kicad_pcb` | Board, opens in KiCad 10 |
| `level16_schematic.pdf`, `level16.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` (so it always matches the PCB) |
| `DESIGN.md` | How each circuit works and why the values are what they are |
| `TESTING.md` | Power-up and test procedure, with expected readings |
| `build_level16.py`, `silk_level16.py` | Regenerate the board with KiCad's Python |
| `../lib/pico_rs485_block.py`, `../lib/pico_rs485_silk.py` | RS485 + 5 V section, shared with the other Pico boards |
| `bom_level16.csv` | Parts list |

## Connectors

| Connector | What |
|---|---|
| J1 PROBES 1-8 (right edge, standard PROBE bank) | pins 1, 3 = common; 5, 7 ... 19 = probes 1-8; even pins GND. level8's (and level4's) pinout, so their probe cables fit |
| J2 PROBES 9-16 (left edge, standard PROBE bank, pin 1 at the bottom) | the same for probes 9-16 |
| J6, J7 BUS (JST-XH **4-pin**, right edge) | 1 = A, 2 = B, 3 = GND, **4 = +12 V**, straight through (daisy chain). This board runs from pin 4 (no 12 V tabs). **12 V current: 0.1 A max**; F80 (0.25 A PTC) is this board's fuse. U4 takes the plug-in RS485 module, with its TERM and BIAS jumpers, as on the other Pico boards; on this board it sits in the bottom middle, below the Pico, to give the right-hand bank's parts room |

## Bus connector and power

One 4-pin JST-XH carries the RS485 pair, GND and 12 V; J6 / J7 are wired
straight through, so one cable runs board to board. The board takes its
12 V from pin 4 through F80 (MF-R025 PTC, 0.25 A hold) and D80 (1N5822) to
V+. Details: [../fresh2/README.md](../fresh2/README.md#bus-connector).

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

## Wiring the tanks

- **Each tank:** its bottom screw is the common, on its own wire back to pin
  1 or 3 of the bank the tank's probes are on; its level probes on the odd
  pins. All the tanks share one drive, which is fine: a probe reads
  wet only when liquid joins it to its own tank's common. Default grouping:
  J1 probes 1-4 tank 1, 5-8 tank 2; J2 probes 9-12 tank 3, 13-16 tank 4.
  Any probe can go in any tank (a setting). Pins 1 and 3 of both headers
  are one common drive, so a tank's common can land on either header;
  keeping each tank's wires on one header just keeps the cabling tidy.
- Within a tank the **lowest-numbered probe is the bottom one**: wire them
  in order up the tank.
- 316 stainless screws; 4-core cable (common + 3 levels) per tank. The old
  DC monitor must be gone: every probe and every bottom screw must read
  open to chassis.

## How a probe is read

The Pico drives every common with a ~1 kHz square wave (GP27 -> 1k ->
1 uF), so only AC reaches the liquid and the probes don't corrode. Each level
probe comes back through its own 100 nF cap to a node biased at 1.65 V
(100k), then through 10k to its bank's 74HC4051 analog switch and the
Pico's ADC (J1: U2 -> GP26; J2: U3 -> GP28). When liquid bridges a common
and a level probe, the node follows the drive wave; the firmware samples it
at the end of each half of the wave and takes the difference. Dry gives
about 0 V; wet gives 3.0-3.3 V for grey or black water (1-10k) and still
about 0.55 V for a liquid around 500k. Both switches share the select lines, so one
tick reads a probe on each bank.

| Pico pin | Use |
|---|---|
| GP13, GP14, GP15 | 74HC4051 S0, S1, S2 (both U2 and U3) |
| GP16, GP17, GP18 | RS485 DE, RX, TX |
| GP26 (ADC0) | U2 output: probes 1-8 |
| GP27 | common-probe drive, both banks |
| GP28 (ADC2) | U3 output: probes 9-16 |
| LED (GP25) | status (the Pico's own LED; the only other LED is D90 PWR, on V+) |

74HC4051 channel per probe (for the firmware, chosen for the layout):

| | probe order |
|---|---|
| U2, probes 1-8 | Y5 Y3 Y7 Y0 Y1 Y6 Y2 Y4 |
| U3, probes 9-16 | Y4 Y6 Y7 Y5 Y3 Y0 Y1 Y2 |

## Firmware

`firmware/main.c` (Pico SDK, C; build with `firmware/CMakeLists.txt`, or
`bash ../tools/build_firmware.sh level16`), version 1.0. Board type 12. The
Modbus register map is in
[`../lib/firmware/REGISTERS.md`](../lib/firmware/REGISTERS.md#level16-board-type-12-firmware-10).
`python firmware/check_pins.py` checks every firmware pin and both switches'
channel tables against `build_level16.py`.

- **Reading:** the common drive toggles at twice the drive frequency (1 kHz
  default); each tick reads ADC0 (U2) and ADC2 (U3) just before the edge, so
  the probes of both banks on one switch channel are read together. After
  the switches move, 2 cycles are thrown away and 32 averaged: 272 ms for
  all 16 at 1 kHz. Channels with no probe in use are skipped. Swing is 0-4095
  (3.3 V peak to peak): dry about 0, antifreeze about 700-2700, water about
  2700-4000. Readings drop at low drive frequencies (about 25 % at 100 Hz):
  set the thresholds at the frequency in use.
- **Per probe:** wet above its threshold (default 300), dry again below 70 %
  of it; a change must last the slosh delay (2 s) before it is reported.
  The first reading after power-up is reported at once.
- **Per tank:** each probe belongs to tank 1-4 or to none (default 1-4, 5-8,
  9-12, 13-16). A tank's level is how many of its probes are wet from the
  bottom (its lowest-numbered probe) without a gap. A wet probe above a dry
  one in the same tank, for longer than the slosh delay, is a probe-order
  fault. A probe in no tank isn't sampled and reads 0. A broken common wire
  makes the tank read empty.
- **Status LED (GP25):** 1 Hz blink running; 5 Hz while a probe-order fault
  is present.

Setting up: wire the tanks (above); if a tank has other than 4 probes, move
probes with `G p t` (`G?` shows the grouping); with each tank's probes in
liquid read `R?`, and set each threshold well below the wet reading and well
above the dry one (`T n v`).

USB serial commands (any terminal, lines ending in CR or LF):

| Command | Does |
|---|---|
| `R?` | Raw swing of probes 1-16, ADC counts (0 for a probe in no tank) |
| `S?` | State: wet, changing and fault bits (hex, bit 0 = probe 1), then the levels of tanks 1-4 |
| `G?` / `G p t` | Tank of each probe / put probe p (1-16) in tank t (0-4, 0 = not used) |
| `T?` / `T n v` | Thresholds / threshold of probe n (1-16, 0 = all) = v (1-4095) |
| `SAVE`, `SET a v`, `GET a`, `E 0/1`, `M a [baud]`, `M?`, `P`, `V?`, `?` | As on the other boards; with `E 1` (default) an `S` line is printed whenever a probe or a level changes |

The host test `../lib/firmware/hosttest/test_level16.c` (287 checks) runs the
real firmware against two simulated 74HC4051s with DC offset, noise, hum and
switching rubbish, and checks the channel tables, thresholds, slosh delay,
the tank grouping and faults, drive frequency, settings in flash, Modbus and
the USB commands. `vboard_level16` is the same firmware as a virtual board on
TCP port 5028 (address 12 on the bus hub). `../tools/square_test` has a level16 tab (tanks,
probes, thresholds, grouping), a self-test and a simulated level16. Not yet
run on hardware.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core: Pico, RS485 (module + socket, 4-pin JST-XH), 5 V module, F80 PTC and diodes | $16 |
| 2 x 74HC4051 + sockets | $1.80 |
| 4 resistor networks | $3 |
| 2 x 20-pin box headers | $1.20 |
| 1 optional LED (power), 4 resistors, 22 capacitors | $1.50 |
| PCB (5 for $30) | $6 |
| **Board** | **about $30** |

**Off board:** up to 16 level probes and 4 bottom screws (316 stainless) and 4-core cable, about $15.

## Protection

The 12 V input, RS485, USB are the series' shared circuits; their results are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits). The cases (N1 board off with its connections live, N2 12 V reversed, N3 wires swapped within a connector, N4 a driven wire shorted to GND) are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 / J2 COM (pins 1, 3) | C3 1u 50 V DC block, R3 1k to GP27, D1 / D2 BAT46 clamps from the R3 / C3 node to 3V3 and GND | N1: the probes are driven by this board only, so nothing is live. N3, COM swapped with a probe: readings wrong. N4, COM on grounded metal: every probe reads dry, so all four tanks read empty with no fault (one common drive feeds them all), 3.3 mA peaks. N2 installed, a tank's liquid touching grounded metal: the board's GND jumps by 14.6 V and C3 passes the step to the R3 / C3 node, where D1 / D2 take it (a 14.6 uC pulse, far inside a BAT46's surge rating). The node stays within about 1 V of the rails, so R3 lets well under 1 mA reach GP27 (without the clamps: about 11 mA for 1 ms, past the RP2040's rating). A plastic tank with plastic fittings sees nothing |
| J1 / J2 probes 1-16 | C 100n, 100k to VMID, 10k to the 74HC4051, then GP26 / GP28 | N1: nothing live. N3: wrong levels read. N4: reads dry. N2 installed, as COM but about 1.2 mA |
| J1 / J2 GND (even pins) | GND | Not used by the probes |
| J6 / J7 +12 V (pin 4) | F80 PTC 0.25 A, D80 1N5822 | N1, this board off (F80 tripped) with the bus live: fine, 12 V and A / B still pass to the next board. N2 / N3, pin 4 reversed or a cable with pins 3 and 4 swapped: D80 (and D81) block it here, but a pass-through board beyond it trips its F81, and any other ground path (a grounded sensor, a laptop on USB) shorts the chain's 12 V until its 3 A fuse blows (`../DESIGN.md` section 10). N4: an overload after F80 (V+ or its loads) trips F80 and the rest of the chain keeps running; a hard short may blow the chain's fuse too, and a short on pin 4 or its track to F80 always does |
| J6 / J7 A, B, GND | RS485 module v2 (THVD2410, SM24CANB, AC termination) | As the series (DESIGN.md section 10). A mis-crimped cable that puts 12 V on A or B stops the bus while it lasts and harms nothing (module v2 only) |
