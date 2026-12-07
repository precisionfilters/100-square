# 100-square DC3 (DC power monitor, three channels)

Measures three DC circuits, each up to 60 V (48 V systems included) and
10 A through the board: volts, amps (both directions), watts, and energy and
charge counted in hardware. Any channel can take an external shunt instead
for more current. Reports over RS485 (Modbus RTU) and USB. 99.5 x 99.5 mm
series board - see `../BOARD_SERIES.md`.

**Status: not built.** The PCB passes DRC, the connector-room check and the
schematic/netlist check. Firmware 1.0 is written and passes its host tests
(198 checks against emulated INA228s) and the square_test self test on the
virtual board; it has not been built with the Pico SDK yet.

## Files

| File | What |
|---|---|
| `dc3_gerbers.zip` | Upload to JLCPCB / PCBWay (99.5 x 99.5 mm, 2 layers, 1 oz; no surface-mount pads on this board) |
| `dc3.kicad_pcb` | Board, opens in KiCad 10 |
| `dc3_schematic.pdf`, `dc3.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` |
| `DESIGN.md` | How a channel works, the INA228 settings and the maths |
| `TESTING.md` | Bring-up on a bench supply |
| `firmware/` | Pico firmware (C, Pico SDK): `main.c`, `CMakeLists.txt` |
| `build_dc3.py`, `silk_dc3.py` | Regenerate the board with KiCad's Python |
| `bom_dc3.csv` | Parts list |

## Wiring (read this first)

```
source (battery, bus bar, charger output)
  + ── channel fuse ── 14 AWG ── CHn IN  ┐ 5 mR shunt on the board
  load / next device ── 14 AWG ── CHn OUT ┘
  system negative ── must be common with the 12 V GND (bus GND, J6 / J7 pin 3)
12 V and RS485: the 4-pin bus cable on J6 / J7 (pin 4 = +12 V), as every Pico board
```

- **Channels:** CH1 on the left edge (OUT above IN), CH2 on the bottom edge
  (OUT left, IN right), CH3 on the right edge (IN above OUT). Current may
  flow either way: IN to OUT reads positive.
- **10 A per channel on the board**, 0-60 V. Use 14 AWG and insulated 1/4"
  receptacles. Fuse each channel at its source for the wire.
- **Common negative.** Each INA228 measures against board GND, so the
  measured system's negative must be joined to the 12 V negative (the usual
  case: one chassis ground, or a non-isolated 48-to-12 V converter). The board
  can't measure a system that is isolated from the 12 V side.
- **High-side:** the board goes in the positive wire, so loads keep their
  ground.

### External shunt (over 10 A)

Leave that channel's 5 mR shunt (R1 / R2 / R3) out. Wire the external
shunt's two small sense screws to the channel's tabs, each through a 0.5-1 A
fuse at the shunt end: the supply side to IN, the load side to OUT. Then set
the shunt's rating in the channel's Modbus registers. 50, 75 and 100 mV
shunts all fit the INA228's +/-163.84 mV range.

- **Shunt in the positive wire:** volts, amps and watts all read.
- **Shunt in the negative wire** (like most battery shunts): amps read
  correctly, but the channel's voltage reads about 0 V, because VBUS comes
  from IN. Use another channel's voltage for that bus's watts: holding
  10(n-1)+5 = the channel that measures the bus in its positive wire.

## Bus connector and power

One 4-pin JST-XH carries the RS485 pair, GND and 12 V; J6 / J7 are wired
straight through (1 = A, 2 = B, 3 = GND, 4 = +12 V), so one cable runs
board to board. The board takes its 12 V from pin 4 through F80 (MF-R025 PTC,
0.25 A hold) and D80 (1N5822) to V+; it has no 12 V tabs. Details:
[../fresh2/README.md](../fresh2/README.md#bus-connector) (tank5, fresh2's predecessor, was the first
board with it).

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
alone.

## Connectors

| Ref | What | Pins |
|---|---|---|
| J1 / J2 | CH1 IN / OUT | 1287-ST tabs |
| J3 / J4 | CH2 IN / OUT | 1287-ST tabs |
| J8 / J9 | CH3 IN / OUT | 1287-ST tabs |
| J6 / J7 | Bus (JST-XH 4-pin, straight through) | 1 = A, 2 = B, 3 = GND, 4 = +12 V; this board runs from pin 4 (max 0.1 A; F80 0.25 A PTC is its fuse) |

## The INA228 adapters

The INA228 comes only as a 0.5 mm-pitch VSSOP-10, so each one sits on a
generic MSOP-10 to DIP-10 adapter (300 mil rows) that plugs into two 1x5
female header strips. Chip pin n must come out on DIP pin n (the usual
adapter layout). Pin 1 (square pad) is marked by the bar on the silkscreen.
The I2C address is set by board wiring, not by the adapter, so all three
adapters are the same and interchangeable.

## Pico pin map

| GPIO | Use |
|---|---|
| GP16, GP17, GP18 | RS485 DE, RX, TX |
| GP20, GP21 | I2C0 SDA, SCL (4k7 pull-ups): INA228 CH1 0x40, CH2 0x41, CH3 0x44 |
| GP22 | ALERT (all three INA228s, open drain, 10k pull-up) |

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core: Pico, RS485 (module + socket, 4-pin JST-XH), 5 V module, F80 PTC and diodes | $16 |
| 3 x INA228 | $15 |
| 3 MSOP adapters + 6 socket strips | $6 |
| 3 x 5 mOhm 3 W shunts | $4.50 |
| 9 BAT46, 3 1.5KE68A | $5 |
| Resistors and capacitors, optional power LED | $1.80 |
| 6 channel tabs | $3.60 |
| PCB (5 for $30) | $6 |
| **Board** | **about $57** |

**Off board:** One fuse per channel sized for its wire, about $5 in all.

## Protection

The 12 V input, RS485, USB are the series' shared circuits; their results are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits). The cases (N1 board off with its connections live, N2 12 V reversed, N3 wires swapped within a connector, N4 a driven wire shorted to GND) are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| CH IN (J1 / J3 / J8) | 6 mm pours, 5 mR shunt; 1.5KE68A to GND; 100R into IN+, 1k into VBUS, BAT46 from GND at each pin; the channel's own fuse | N1, board off with channels at up to 60 V: the INA228 inputs take 85 V with the chip unpowered, nothing flows. N2 alone: D80 blocks. **N2 installed:** the board's GND rises to +12-14.6 V; a channel held near the system's 0 V pulls the TVS forward, and the BAT46s keep the INA228 pins above -0.4 V until the bus's 3 A fuse blows (F80 is not in this path). N3, IN and OUT swapped: the current reads negative and VBUS reads the load side. N4, a short downstream: the channel fuse clears; the INA228 sees about 1.5 V across the shunt (rated ±40 V) |
| CH OUT (J2 / J4 / J9) | through the shunt to IN; 100R into IN- with a BAT46 | As IN. A source on the OUT side (a battery behind a charger) needs its own fuse |
| J6 / J7 +12 V (pin 4) | F80 PTC 0.25 A, D80 1N5822 | N1, this board off (F80 tripped) with the bus live: fine, 12 V and A / B still pass to the next board. N2 / N3, pin 4 reversed or a cable with pins 3 and 4 swapped: D80 (and D81) block it here, but a pass-through board beyond it trips its F81, and any other ground path (a grounded sensor, a laptop on USB) shorts the chain's 12 V until its 3 A fuse blows (`../DESIGN.md` section 10). N4: an overload after F80 (V+ or its loads) trips F80 and the rest of the chain keeps running; a hard short may blow the chain's fuse too, and a short on pin 4 or its track to F80 always does |
| J6 / J7 A, B, GND | RS485 module v2 (THVD2410, SM24CANB, AC termination) | As the series (DESIGN.md section 10). A mis-crimped cable that puts 12 V on A or B stops the bus while it lasts and harms nothing (module v2 only) |
| Known limits | | The measured system's negative must be common with the board's GND (bus pin 3): a separate negative more than 0.3 V below the board's GND, or a total over 85 V, can destroy the INA228. 48 V on the bus's pin 4 destroys U5 (out of scope) |

## Firmware

`firmware/main.c` (Pico SDK, C; build with `firmware/CMakeLists.txt`). The
Modbus register map is in
[`../lib/firmware/REGISTERS.md`](../lib/firmware/REGISTERS.md#dc3-board-type-7-firmware-10):
per channel volts, amps (mA, s32), watts, energy and charge counted
separately in each direction, shunt mV, status bits and over-current events;
settings per channel for the shunt rating, calibration, offset, the voltage
used for power, an over-current limit and under / over-voltage alarms.

USB serial commands (any terminal, lines ending in CR or LF):

| Command | Does |
|---|---|
| `R?` | All readings, with the raw shunt and bus codes and the counters |
| `Z n` | Zero channel n's current (no current flowing) |
| `CAL I n a` / `CAL V n v` | Calibrate channel n's current to a known `a` amps / its voltage to `v` volts |
| `CAL?` | Calibration factors and offsets |
| `RESET [n]` | Energy and charge counters of channel n (or all) to 0 |
| `CLR` | Clear the over-current flags |
| `SCAN` | Which INA228s answer (bring-up) |
| `SAVE`, `SET n v`, `GET n`, `M a [baud]`, `M?`, `P`, `V?`, `?` | As on the other boards |

The desktop tester `../tools/square_test` has a dc3 tab, and the virtual
board `../lib/firmware/hosttest/build/vboard_dc3.exe` (port 5027) runs the
real firmware against emulated INA228s.
