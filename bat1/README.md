# 100-square BAT1 (battery monitor, one shunt)

State of charge for one 12 V LiFePO4 battery (designed around a LiTime 12 V
100 Ah). An external 200 A / 75 mV shunt in the battery negative measures every
amp in and out. The board counts amp-hours, reads battery voltage and two
temperatures, and reports over RS485 (Modbus RTU) and USB. Eight standard
alarm outputs can drive lamps, a buzzer or a disconnect contactor (through
relay4). 99.5 x 99.5 mm series board - see `../BOARD_SERIES.md`.

**Status: board layout only.** The PCB passes DRC; the firmware is not written
yet, and nothing has been built.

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
  the inverter, the chassis bond and every board's GND go to the shunt's load
  side. Anything that bypasses the shunt is invisible, and the state of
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

## Connectors

| Connector | Pins |
|---|---|
| J2 SHUNT (JST-XH 3) | 1 = shunt battery side, 2 = shunt load side, 3 = battery + |
| J3, J4 NTC (JST-XH 2) | 10k NTC between pins 1 and 2 |
| J1 OUT1-8 (20-pin bank, OUT-SINK) | Series pinout: 1,3 = V+, 5-19 = OUT1-8, even = GND. Up to about 300 mA per output |
| J6, J7 RS485 | 1 = A, 2 = B, 3 = GND |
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
