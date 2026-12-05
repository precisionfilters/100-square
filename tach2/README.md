# 100-square TACH2 (two tach / pulse inputs, pulse outputs)

Two pulse inputs, each with its own signal conditioning set by a DIP switch
and a jumper: engine tach wires, alternator W terminals, Hall and optical
sensors, 2-wire magnetic (VR) pickups, flow meters, fan tachs. Reads
frequency, RPM, period, duty cycle and a pulse total (litres / gallons for
a flow meter), 0.1 Hz to 100 kHz. Each channel also has an open-collector
pulse output (a scaled copy of its input for a gauge, or a fixed test
frequency). Inputs survive +/-60 V. Reports over RS485 (Modbus RTU, board
type 9) and USB. 99.5 x 99.5 mm series board - see `../BOARD_SERIES.md`.

**Status: laid out, not built; no firmware yet.** The PCB passes DRC, the
connector-room check and the schematic/netlist check.

## Files

| File | What |
|---|---|
| `tach2_gerbers.zip` | Upload to JLCPCB / PCBWay (99.5 x 99.5 mm, 2 layers, 1 oz; all through-hole) |
| `tach2.kicad_pcb` | Board, opens in KiCad 10 |
| `tach2_schematic.pdf`, `tach2.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` |
| `DESIGN.md` | How the input chain works, the threshold math, protection, the draft Modbus map |
| `TESTING.md` | Power-up, signal and protection tests |
| `build_tach2.py`, `silk_tach2.py` | Regenerate the board with KiCad's Python (`../tools/rebuild.sh tach2`) |
| `bom_tach2.csv` | Parts list |

## Wiring (read this first)

```
J1 CH1 / J2 CH2 (JST-XH 4, left edge):  1 PWR  2 SIG+  3 SIG-  4 GND
J3 OUT (JST-XH 3, right edge):          1 OUT1  2 OUT2  3 GND
12 V system: J5 +12V (max 0.25 A, fuse 1 A), J50 GND; RS485 on J6/J7 as every board
```

| Sensor | Wires to | DIP | Jumper |
|---|---|---|---|
| Engine tach wire, alternator W | SIG+ (and GND) | SE | - |
| Hall / optical, open collector (3 wires) | PWR, SIG+, GND | SE, PU5 or PU12 | PWR 12V or 5V, as the sensor needs |
| Magnetic (VR) pickup, 2 wires | SIG+, SIG- | (SE off) | Set the channel to floating: holding 15 = 1 or `WIRE n float` |
| Flow meter (Hall) | PWR, SIG+, GND | SE, PU5 or PU12 | PWR as the meter needs |
| Fan tach | SIG+, GND (fan powered elsewhere) | SE, PU5 or PU12 | - |

- **+/-60 V** on SIG+ or SIG-, board on or off, harms nothing. Signals up to
  +/-30 V in normal use (the DIP switch's rating).
- **PU12 off on anything that drives its own voltage above about 16 V** (the
  pull-up's 2k2 would carry the difference back into the 12 V rail).
- **Sensor power** (pin 1): 12 V or 5 V by the PWR jumper, 100 mA through a
  self-resetting PTC.
- **Outputs:** open collector, 30 V and 100 mA max, not for relays or other
  coils (use a relay board). The OUT PU jumper by J3 gives a 0 / 12 V square
  wave instead (2k2 to 12 V).

## Settings

### DIP switch (one per channel, S1 for CH1, S2 for CH2)

| # | Name | On |
|---|---|---|
| 1 | SE | SIG- to GND: single-wire signals |
| 2 | PU12 | 2k2 pull-up on SIG+ to 12 V (6 mA) |
| 3 | PU5 | 4k7 pull-up on SIG+ to 5 V (1 mA) |
| 4 | F20k | 20 kHz low-pass filter |
| 5 | F2k | 2 kHz low-pass filter |
| 6 | HYST+ | about 0.77 V of hysteresis instead of 70 mV (noisy signals) |

### Threshold

Auto by default: the firmware watches the signal's minimum and maximum and
switches halfway between them. It reads only SIG+'s side, so tell it when
the input is a floating 2-wire pickup (holding 15 = 1, `WIRE n float`);
otherwise a VR pickup's threshold settles near +1.7 V and slow, weak
signals are missed. The firmware checks the wiring with no signal and sets
status bit 6 if the setting looks wrong (DESIGN.md). Or fixed, set over Modbus / USB in mV at the
input, -7.4 V to +7.4 V. The math is on the silkscreen:

    threshold at the input = 4.55 x (VT - 1.65 V)    (100k in, 22k bias)

## Connectors and jumpers

| Ref | What | Pins / positions |
|---|---|---|
| J1 / J2 | CH1 / CH2 input | 1 = PWR, 2 = SIG+, 3 = SIG-, 4 = GND (JST-XH 4) |
| J3 | Pulse outputs | 1 = OUT1, 2 = OUT2, 3 = GND (JST-XH 3) |
| JP3 / JP4 | CH1 / CH2 sensor power | 12V or 5V (as the silkscreen) |
| JP5 / JP6 | OUT1 / OUT2 pull-up | fit for a 0 / 12 V output |
| J5 / J50 | 12 V in / GND | series standard (max 0.25 A, fuse 1 A) |
| J6 / J7 | RS485 | 1 = A, 2 = B, 3 = GND |

## Pico pin map

| GPIO | Use |
|---|---|
| GP10, GP11 | CH1, CH2 pulse LEDs |
| GP13, GP15 | CH1, CH2 comparator outputs (PWM 6B / 7B edge count + PIO timing) |
| GP16, GP17, GP18 | RS485 DE, RX, TX |
| GP19, GP20 | OUT1, OUT2 (BC337 bases) |
| GP21, GP22 | VT1, VT2 threshold PWM (2B, 3A) |
| GP26, GP27 | ADC: CH1, CH2 signal level (P x 150k / 250k) |
| GP28 | ADC: V+ x 10k / 57k |
| GP25 | Pico LED: heartbeat |

GP0-9, GP12 and GP14 are spare.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core: Pico, RS485 (MAX3485, JST-XH, jumpers), 5 V module, 12 V tabs and diodes, inline fuse | $16 |
| LM2903, MCP6024 + sockets | $3.70 |
| 2 x 6-way DIP switches | $3 |
| 4 x MF-R010 PTCs | $1.60 |
| 8 BAT46 | $2.40 |
| 40 resistors, 13 capacitors, LEDs, BC337s, headers, JST-XH | $7 |
| PCB (5 for $30) | $6 |
| **Board** | **about $40** |

**Off board:** None beyond the sensors and wire.

## Protection

The 12 V input, RS485, USB are the series' shared circuits; their results
are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits).
The cases (N1 board off with its connections live, N2 12 V reversed, N3
wires swapped within a connector, N4 a driven wire shorted to GND) are
`../BOARD_SERIES.md` section 3b; the full table is in `DESIGN.md`
"Protection".

| Connection | Protection | Results |
|---|---|---|
| SIG+, SIG- (J1 / J2 pins 2, 3) | 100k each; BAT46 to GND and +5 V | +/-60 V, board on or off: 0.6 mA per wire, nothing hot. Swapped: a VR sensor reads the same; a single-wire signal swapped with SE on reads nothing. Shorted: no signal (6 mA with PU12 on) |
| PWR (J1 / J2 pin 1) | MF-R010 PTC, 100 mA | Shorted or plugged in reversed: the PTC trips and resets afterwards |
| OUT1, OUT2 (J3) | MF-R010 in the collector; BC337 45 V | Swapped: the wrong gauge moves. 12 V straight onto an output that's on: the PTC trips |
| Known limits | | PU12 on with more than about 16 V on SIG+ (60 V burns the 2k2); more than 30 V on an output |

## Firmware

Not written yet. The register map is drafted in `DESIGN.md` ("Draft Modbus
map", board type 9). USB commands will be the series' (`R?`, `SAVE`, `SET`,
`GET`, `M`, `P`, `V?`, `?`) plus `TH n auto|mV`, `PPR n x`,
`OUT n off|follow r|fixed f` and `RESET n`.
