# 100-square TANK5 (3 probe tanks + 2 pressure tanks, Raspberry Pi Pico)

One board for every tank in the RV: up to **16 conductive probes** for the
holding tanks (grey / black: 3 tanks, or any split of 16 probes), **two
pressure sensors** for flat fresh-water tanks, and a **tilt sensor** to
correct those for the RV not being level. Read by a Raspberry Pi Pico and
reported over RS485 (Modbus RTU) or USB. 99.5 x 99.5 mm series board - see
`../BOARD_SERIES.md`. Planning notes: `../fresh1/NOTES.md` (pressure) and
`../level16/NOTES.md` (probes).

It runs from the series' **bus connector**: 12 V and RS485 on one 4-pin
JST-XH, daisy-chained (no 12 V tabs). tank5 was the first board with it; it
is now the standard on every Pico board. See "Bus connector" below.

**Status: board layout and firmware.** The PCB passes DRC; the firmware
(1.0, below) builds with the Pico SDK and passes its host tests on simulated
hardware. Nothing has been built yet.

## Files

| File | What |
|---|---|
| `tank5_gerbers.zip` | Upload to JLCPCB / PCBWay (99.5 x 99.5 mm, 2 layers) |
| `tank5.kicad_pcb` | Board, opens in KiCad 10 |
| `tank5_schematic.pdf`, `tank5.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` |
| `DESIGN.md` | How each circuit works and why the values are what they are |
| `TESTING.md` | Power-up and test procedure, with expected readings |
| `build_tank5.py`, `silk_tank5.py` | Regenerate the board with KiCad's Python |
| `../lib/pico_rs485_block.py`, `../lib/pico_rs485_silk.py` | RS485 + 5 V section, shared with the other Pico boards (`BUS_POWER = True` here) |
| `bom_tank5.csv` | Parts list |

## Connectors

| Connector | What |
|---|---|
| J1 PROBES 1-8 (right edge, standard PROBE bank) | pins 1, 3 = common probe; 5, 7 ... 19 = probes 1-8; even pins GND. level8's pinout |
| J2 PROBES 9-16 (left edge, standard PROBE bank, pin 1 at the bottom) | the same for probes 9-16 |
| J3 SENSOR 1, J4 SENSOR 2 (JST-XH 3-pin, bottom edge) | 1 = 5 V, 2 = signal (0.5-4.5 V), 3 = GND |
| J8 AUX (JST-XH 3-pin) | the same; a spare input (propane sender with R32 fitted, temperature, a third pressure sensor) |
| J9 PUMP (JST-XH 2-pin) | 1 = 12 V while the water pump runs, 2 = GND (optional: hold the fresh reading while pumping) |
| J6, J7 BUS (JST-XH **4-pin**, right edge) | 1 = A, 2 = B, 3 = GND, **4 = +12 V**, straight through (daisy chain). **12 V current: 0.15 A max**; F80 (0.40 A PTC) is this board's fuse |

**Power LED.** D90 (silk "PWR", 3 mm, optional fit) with R90 2k2 from V+,
about 4.4 mA: on when 12 V reaches the board from the bus, not from USB
alone.

## Wiring the tanks

- **Holding tanks (probes).** Each tank: its bottom screw is the common, on
  its own wire back to pin 1 or 3 of its bank; level probes on the odd pins.
  Tanks sharing a bank share the drive, which is fine: a probe reads wet only
  when liquid joins it to a common. The firmware groups probes into tanks
  (which probes belong to which tank is a setting). The old DC monitor must be
  gone: every probe and every bottom screw must read open to chassis.
  316 stainless screws; 4-core cable (common + 3 levels) per tank.
- **Fresh tanks (pressure).** A 0-5 kPa (or 0-2.5 kPa), 0.5-4.5 V ratiometric
  316L transmitter on a bottom fitting **away from the pump's suction**, e.g.
  teed in before the low-point drain. Full (5 in of water) is about 1.24 kPa,
  so a 0-5 kPa sensor uses about a quarter of its range: the 18-bit ADC still
  resolves well under 1 Pa (about 0.03 gal). Keep the cable short and away from
  the pump and inverter wiring.
- **Mount the board rigidly to the chassis**, flat, in any orientation that
  is fixed: the tilt sensor reads the board's angle. Its offset is learned
  once with the RV parked level.

## Bus connector

One 4-pin JST-XH carries the RS485 pair, GND and 12 V, and J6 / J7 are wired
straight through, so one cable runs board to board. Pins 1-3 keep the old
3-pin bus pinout (A, B, GND); 12 V is on pin 4, next to GND only. All the series'
Pico boards have it: level8, tank5, ac2, dc3, ohm1 and tach2 run from pin 4
(each through its own PTC); io16, tc4, ui2 and bat1 draw too much for the
bus, keep their 12 V tabs and only pass pin 4 from J6 to J7.

- Fuse the 12 V **once, where the bus cable starts**: 3 A (the XH contacts'
  rating, 22 AWG), a time-delay fuse or a breaker. Each board then has its
  own PTC (F80 here), so an overload on one board trips that board, not the
  chain; a hard short right at a board can blow the chain's fuse as well.
- Add up the bus-fed boards' maximum currents on one chain: under 3 A.
- Unplugging a board's cable cuts power and RS485 to every board beyond it.
- A board that is off (F80 tripped) still passes the bus and 12 V through.
- **Cable:** 2-pair 22 AWG stranded (the largest XH crimps take; e.g.
  RS485 / instrument cable), **A twisted with B** (pins 1, 2) and **+12 V
  twisted with GND** (pins 4, 3); XHP-4 housings, SXH-001T-P0.6 crimps. The A / B twist cancels noise from the
  pump, inverter and alternator wiring and matches the 120 R terminators;
  the 12 V / GND twist keeps the power loop small. Don't use solid Cat5: it
  crimps poorly in XH. A shield is optional; connect it at one end only.
- The 12 V return shares the GND wire, which RS485 tolerates (see
  DESIGN.md). 22 AWG is about 0.05 ohm / m per wire: the whole chain's
  current drops about 0.1 V per amp per metre of cable (out and back), so a
  chain near 3 A over 5 m loses about 1.6 V.

## Pico pins

| Pico pin | Use |
|---|---|
| GP2, GP3, GP4, GP5 | SPI0 to the SCL3300 tilt sensor U7: SCK, MOSI, MISO, CS |
| GP13, GP14, GP15 | 74HC4051 S0, S1, S2 (both U2 and U3) |
| GP16, GP17, GP18 | RS485 DE, RX, TX |
| GP20, GP21 | I2C0 SDA, SCL to the MCP3424 U6 (address 0x68) |
| GP22 | pump running (J9, through 47k + 3.3 V Zener) |
| GP26 (ADC0) | U2 output: probes 1-8 |
| GP27 | common-probe drive, both banks |
| GP28 (ADC2) | U3 output: probes 9-16 |
| LED (GP25) | status (the Pico's own LED; the only other LED is D90 PWR, on V+) |

74HC4051 channel per probe (for the firmware, chosen for the layout):

| | probe order |
|---|---|
| U2, probes 1-8 | Y5 Y3 Y7 Y0 Y1 Y6 Y2 Y4 |
| U3, probes 9-16 | Y4 Y6 Y7 Y5 Y3 Y0 Y1 Y2 (level8's) |

MCP3424 channels: **CH3 = SENSOR 1, CH4 = SENSOR 2, CH2 = AUX, CH1 = the
sensors' 5 V** (each divided by 3: 20k over 10k).

## Handling the SCL3300

- MSL3: once its bag is open, solder it within a week, or bake it first
  (125 C, 24 h).
- **No conformal coating** on or near it, and no flux left under it (its
  datasheet).
- Hand-solder pads: tin one corner pad, place it, then the rest with plenty
  of flux; the centre ground pads join under the body.

## Firmware

`firmware/main.c` (Pico SDK, C; build with `firmware/CMakeLists.txt`, or
`bash ../tools/build_firmware.sh tank5`). Board type 10. The Modbus register
map is in
[`../lib/firmware/REGISTERS.md`](../lib/firmware/REGISTERS.md#tank5-board-type-10-firmware-10).
`python firmware/check_pins.py` checks every firmware pin, both switch
tables and the MCP3424 channels against `build_tank5.py`.

- **Probes:** level8's AC drive and synchronous sampling, both banks at once
  (ADC0 and ADC2 on every tick; 272 ms for all 16). Each probe has a
  threshold and belongs to tank 1, 2, 3 or none (holding 16-31, default
  J1 probes 1-4 tank 1, 5-8 tank 2, J2 tank 3); within a tank the
  lowest-numbered probe is the bottom. Per tank: level (wet probes from the
  bottom without a gap) and probe-order faults. Probes in no tank aren't
  sampled.
- **Fresh tanks:** the MCP3424 converts S5V, SENSOR 1, SENSOR 2 and AUX in
  turn at 18 bits (about 1.07 s a round); each sensor is read as SIG / S5V,
  so the 5 V supply cancels. Head at the sensor -> depth at the tank's
  centre, corrected for pitch and roll and the sensor's position (holding
  +3 / +4 of the tank's block: mm from the centre of the tank floor), then
  volume from a fill table of up to 10 points. Held while the RV moves (and
  10 s after), and while the pump runs if asked (holding 44).
- **Tilt:** the SCL3300 is started per Murata's sequence (SW reset, mode,
  angle outputs, settle, STATUS x3, WHOAMI = C1h), then read every 20 ms;
  every frame's CRC and return status are checked, and a sensor that resets
  or reports an error is started again. Mode 4 (default) needs the board
  within 10 degrees of flat: mounted on edge, set mode 1 (holding 43) and
  the two horizontal axes (holding 35, 36).
- **Status LED (GP25):** 1 Hz blink running; 5 Hz the MCP3424 or the SCL3300
  isn't answering.

Setting up in the RV: mount the board, park the RV level and send `ZERO T`;
drain each fresh tank and send `ZERO 1` / `ZERO 2`; enter each sensor's
position (holding 50 / 51 and 76 / 77); then fill a known amount at a time,
sending `CAL n i v` at each step (n tank, i point 1-10, v volume x 10).

USB serial commands (any terminal, lines ending in CR or LF):

| Command | Does |
|---|---|
| `R?` | Raw swing of probes 1-16 (for setting thresholds) |
| `S?` | Probes: wet, changing, fault bits (hex), level of tanks 1-3 |
| `W?` | Fresh tanks: volume, percent, depth, head at the sensor, ratio, status |
| `A?` | MCP3424: volts at S5V, SENSOR 1 / 2 and AUX, raw codes |
| `X?` | Tilt: pitch, roll, the three angles, temperature, STATUS, motion |
| `G?` / `G p t` | Tank of each probe / put probe p in tank t (0 = none) |
| `T?` / `T n v` | Thresholds / probe n's (0 = all) to v |
| `ZERO T` | Learn the tilt zero (RV parked level) |
| `ZERO n` | Fresh tank n is empty: zero its sensor |
| `CAL n i v` | Fresh tank n: fill-table point i is volume v (0.1 units) at the depth now |
| `SAVE`, `SET a v`, `GET a`, `E 0/1`, `M a [baud]`, `M?`, `P`, `V?`, `?` | As on the other boards |

The host test `../lib/firmware/hosttest/test_tank5.c` runs the real
firmware against a simulated MCP3424, SCL3300 and probe front end, with a
model tank for the tilt correction. Not done yet: a tank5 tab in
`../tools/square_test` and a virtual board.

## Protection

The 12 V input, RS485, USB are the series' shared circuits; their results are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits), except the bus connector, below. The cases (N1 board off with its connections live, N2 12 V reversed, N3 wires swapped within a connector, N4 a driven wire shorted to GND) are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 / J2 COM (pins 1, 3) | C3 1u 50 V DC block, R3 1k to GP27 | As level8. N1: nothing live (this board drives the probes). N3, COM swapped with a probe: readings wrong. N4, COM on grounded metal: reads dry, 3.3 mA peaks. **Known, N2 installed:** if a tank's liquid touches grounded metal, GND jumping by 14.6 V steps through C3 into GP27 (about 11 mA for 1 ms). Plastic tanks and fittings see nothing |
| J1 / J2 probes | 100n, 100k to VMID, 10k to the 74HC4051 | As level8. N1: nothing live. N3: wrong levels. N4: reads wet or dry |
| J3 / J4 / J8 5 V (pin 1) | F1 PTC 0.1 A from +5V | N4 (cable short): F1 trips, the Pico's 5 V stays up; resets when cleared. N1: nothing live |
| J3 / J4 / J8 signal (pin 2) | 20k into U6 (10k to GND) | N3, 5 V on the signal pin: 1.67 V at U6, inside its range. N1, a sensor powered from elsewhere while the board is off: under 0.25 mA into U6's input diodes. N4: reads 0 |
| J9 PUMP | R22 47k, D1 3.3 V Zener, C12 | As io16's inputs. N1: about 0.25 mA into the dead rail. N3, reversed: D1 conducts forward (about -0.7 V at GP22, 0.25 mA through 47k): wrong reading only |
| J6 / J7 +12 V (pin 4) | F80 PTC 0.40 A, D80 1N5822 | N1, this board off (F80 tripped) with the bus live: fine, 12 V and A / B still pass to the next board. N2 / N3, pin 4 reversed or a cable with pins 3 and 4 swapped: D80 (and D81) block it here, but a pass-through board beyond it trips its F81, and any other ground path (a grounded sensor, a laptop on USB) shorts the chain's 12 V until its 3 A fuse blows (`../DESIGN.md` section 10). N4: an overload after F80 (V+ or its loads) trips F80 and the rest of the chain keeps running; a hard short may blow the chain's fuse too, and a short on pin 4 or its track to F80 always does. Wire in the wrong slot: see below |
| J6 / J7 A, B, GND | RS485 module v2 (THVD2410, SM24CANB, AC termination) | As the series (DESIGN.md section 10). A mis-crimped cable that puts 12 V on A or B stops the bus while it lasts and harms nothing (module v2; a v1 module, SP3485 / SM712, would lose its TVS and bias resistors: use v2 on this bus) |
