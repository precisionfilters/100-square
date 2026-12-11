# 100-square BAT1 (battery monitor, one shunt)

State of charge for one 12 V LiFePO4 battery (designed around a LiTime 12 V
100 Ah). An external 200 A / 75 mV shunt in the battery negative measures every
amp in and out. The board counts amp-hours, reads battery voltage and two
temperatures, and reports over RS485 (Modbus RTU) and USB. Eight standard
alarm outputs can drive lamps, a buzzer or a disconnect contactor (through
relay4). 99.5 x 99.5 mm series board - see `../BOARD_SERIES.md`.

**Status: layout + firmware 1.1 (host-tested); not built.** The PCB passes
DRC; the firmware runs in the host simulator and as a virtual board, but
has not been built with the Pico SDK.

## Files

| File | What |
|---|---|
| `bat1_gerbers.zip` | Upload to JLCPCB / PCBWay (99.5 x 99.5 mm, 2 layers) |
| `bat1.kicad_pcb` | Board, opens in KiCad 10 |
| `bat1_schematic.pdf`, `bat1.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` (so it always matches the PCB) |
| `DESIGN.md` | How each circuit works and why the values are what they are |
| `TESTING.md` | Power-up and test procedure, with expected readings |
| `build_bat1.py`, `silk_bat1.py` | Regenerate the board with KiCad's Python |
| `bom_bat1.csv` | Parts list |

## Wiring (read this first)

```
battery +  ── main fuse ─────────────────────── + bus (chargers, inverter, loads)
   │  └── small fuse ── J2 pin 3 (BAT+ sense)
   │  └── F1 2 A ───── J5 pin 1 (+12 V)
battery −  ── SHUNT ─────────────────────────── − bus (EVERYTHING negative, incl. J5 pin 2)
         sense screws: battery side ── fuse ── J2 pin 1
                       load side    ── fuse ── J2 pin 2
```

- **Only the shunt connects to the battery negative post.** Every charger,
  the inverter, the chassis bond and every board's GND (the bus cable's GND at
  its 12 V feed point too) go to the shunt's load side. Anything that bypasses the shunt is invisible, and the state of
  charge drifts.
- **Kelvin sense:** use a separate twisted pair from the shunt's small sense
  screws, not the big bolts, with a 0.5-1 A fuse at the shunt end of each
  wire. J2 pin 3 gets its own fused wire from the battery + post, so the
  voltage is read at the battery, not at the end of a loaded cable.
- **Sign:** current into the battery (charging) reads positive; current out
  (discharge) reads negative.
- **NTC1** (J3): a 10k B3950 thermistor on the battery case, for the "too cold
  to charge" flag (LiFePO4 must not be charged below 0 C). **NTC2** (J4):
  ambient, optional.
- J6 / J7 are the series' 4-pin JST-XH bus connectors, wired straight
  through: 1 = A, 2 = B, 3 = GND, 4 = +12 V. This board draws too much for
  the bus's 3 A (1.05 A max), so it keeps its 12 V tabs and **pin 4 is only
  passed from J6 to J7** for the bus-fed boards further on (level16, fresh2,
  ac2, dc3, ohm1, tach2); nothing on this board uses it.
- Make the **J50 GND wire the heavier, shorter one**, so the output bank's
  return current has a good path: 16 AWG or heavier, to the same ground
  point as the bus feed's GND. Bus pin 3 is passed straight from J6 to J7
  and joins this board's GND only through **F81** (MF-R040 PTC), so little
  load current takes the bus cable's GND; if J50 comes off, the board's return
  current goes over the bus cable's GND through F81 instead: above about
  0.8 A (MF-R040's trip) F81 trips and the board stops; below that the
  board keeps running and nothing shows it (no harm: the 22 AWG wire
  carries that), so check J50 when wiring up. The RS485 reference needs no current, so the bus keeps working.
- **Bus cable:** XHP-4 housings, SXH-001T-P0.6 crimps, 2-pair 22 AWG
  stranded, **A twisted with B** and **+12 V twisted with GND**. Don't use
  solid Cat5: it crimps poorly. A shield is optional; connect it at one end
  only. The chain's 12 V is fused once where the bus cable starts (3 A).
- Unplugging this board's bus cable cuts RS485 (and the 12 V for bus-fed
  boards) to every board beyond it.
- A mis-crimp that puts 12 V on A or B stops the bus while it lasts; the
  RS485 module v2 (THVD2410) is not harmed.
- **No alarm-output LEDs:** read the outputs over Modbus or USB, or with a
  meter on the header pin; relay4 boards show their relays' state with their
  own LEDs.
- **Power LED** D90 (silk "PWR", R90 2k2 from V+): **not fitted by default**
  on bat1, because its 4.4 mA comes from the battery all the time (about
  3 Ah a month, almost half the board's own draw). Fit it if you want it: on
  when 12 V reaches the board, not from USB alone.

## Connectors

| Connector | Pins |
|---|---|
| J2 SHUNT (JST-XH 3) | 1 = shunt battery side, 2 = shunt load side, 3 = battery + |
| J3, J4 NTC (JST-XH 2) | 10k NTC between pins 1 and 2 |
| J1 OUT1-8 (20-pin bank, OUT-SINK) | Series pinout: 1,3 = V+, 5-19 = OUT1-8, even = GND. Up to about 300 mA per output |
| J6, J7 bus (JST-XH 4-pin, straight through) | 1 = A, 2 = B, 3 = GND, 4 = +12 V (pins 3 and 4 passed from J6 to J7; this board runs from its tabs, and its GND joins pin 3 through F81) |
| J5 +12 V / J50 GND | Series-standard 6.35 mm tabs, reverse-polarity protected (D80). **12 V current: about 10 mA for the board itself; 1.05 A max with the output bank fully loaded; fuse at 2 A** |

## Pico pin map

| GPIO | Use |
|---|---|
| GP8-GP15 | OUT8 ... OUT1 (ULN2803A, as IO16) |
| GP16, GP17, GP18 | RS485 DE, RX, TX |
| GP20, GP21 | I2C0 SDA, SCL to the MCP3421 (address 0x68) |
| GP26 (ADC0) | Battery voltage (divider x 5.7) |
| GP27, GP28 (ADC1, ADC2) | NTC1, NTC2 |

## Firmware

`firmware/main.c` (Pico SDK, C), version 1.0: MCP3421 current, battery
voltage, two NTCs, coulomb counting with full sync and empty backstop, time to
empty / full, alarms and output modes, settings and a state-of-charge log in
flash, Modbus RTU (map in
[../lib/firmware/REGISTERS.md](../lib/firmware/REGISTERS.md)) and USB text
commands for calibration (`Z`, `CAL I`, `CAL V`, `R?`; all listed at the top
of `main.c`). Host-tested on the PC (`../lib/firmware/hosttest/`, 512 checks,
including 12 simulated hours); not yet built with the real SDK or run on
hardware. See `DESIGN.md` for how the counting works. The very first start-up
(nothing saved yet) assumes a full battery: charge fully once, or set the
state of charge by hand.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core: Pico, RS485 (module + socket, 4-pin JST-XH), 5 V module, 12 V tabs and diodes, inline fuse | $16 |
| MCP3421 | $3 |
| ULN2803A + socket | $1.30 |
| 20-pin box header | $0.60 |
| 9 resistors (R90 optional), 1 optional LED (power, not fitted by default), 6 capacitors, 3 JST-XH | $2 |
| PCB (5 for $30) | $6 |
| **Board** | **about $29** |

**Off board:** 200 A / 75 mV shunt about $15, 2 NTC ring-lug probes about $4 each, 3 sense fuses about $3: about $26.

## Protection

The 12 V input, RS485, USB and the OUT-SINK bank (J1) are the series' shared circuits; their results are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits). The cases (N1 board off with its connections live, N2 12 V reversed, N3 wires swapped within a connector, N4 a driven wire shorted to GND) are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 OUT1-8 | ULN2803A, flyback diodes to V+ | N1-N4: nothing is harmed. **Known limit:** a shorted load, or 12 V on an output while it is on, burns the ULN2803A |
| J2 pins 1, 2 shunt | 10k each + 100n into the MCP3421 (its inputs take 2 mA) | N1: the shunt sits near 0 V, nothing flows. N2 installed: the shunt is 14.6 V below the board's GND, 1.4 mA per input. N3, pins 1 and 2 swapped: the current's sign flips. N4: reads wrong |
| J2 pin 3 battery + | 47k / 10k into GP26 | N1: about 0.25 mA into the dead rail. N3, pin 3 swapped with pin 1 or 2: 14.6 V through 10k, 1.4 mA into the MCP3421, inside its 2 mA; reads wrong, nothing is harmed. N4: the sense fuse blows |
| J3 / J4 NTC | 10k pull-up, 100n, straight to GP27 / GP28 | N1 / N2: passive, nothing live. N3: an NTC has no polarity; J3 and J4 swapped swaps the readings. N4: reads a short fault. Known, out of scope: 12 V on an NTC pin destroys the Pico |
| J6 / J7 +12 V (pin 4) and GND (pin 3) | Pin 4 passed J6 -> J7 only, not connected on this board; pin 3 passed J6 -> J7, joined to this board's GND through F81 (MF-R040 PTC) | N1, N2, N4: nothing on this board. J50 off: the board's return current goes through F81 and the bus GND; above about 0.8 A F81 trips and the board stops, below that it keeps running unnoticed (no harm). The bus keeps working either way. N3, a bus cable with pins 3 and 4 swapped: the chain's 12 V lands on pin 3, and F81 (to this board's GND, which J50 ties to the supply negative) trips; a hard short can blow the chain's 3 A fuse as well. Nothing else is harmed (`../DESIGN.md` section 10). The bus's 12 V is fused once at the cable's start (3 A); each bus-fed board has its own PTC and D80 |
| J6 / J7 A, B, GND | RS485 module v2 (THVD2410, SM24CANB, AC termination) | As the series (DESIGN.md section 10). A mis-crimped cable that puts 12 V on A or B stops the bus while it lasts and harms nothing (module v2 only) |
