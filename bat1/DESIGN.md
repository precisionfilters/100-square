# BAT1 design

A one-shunt battery monitor for a 12 V LiFePO4 battery. RS485, the 5 V supply
and the output bank are the series' shared circuits
([../DESIGN.md](../DESIGN.md)); this file covers the measurement and the
state-of-charge logic. The firmware (`firmware/main.c`) does what
is described here; its Modbus map is in
[../lib/firmware/REGISTERS.md](../lib/firmware/REGISTERS.md).

## Block diagram

```
shunt battery side ──[10k R11]─┬── MCP3421 Vin+ ┐
                               = C11 100n        ├ 18-bit ΔΣ, PGA x8 ── I2C0 ── Pico GP20/GP21
shunt load side    ──[10k R12]─┴── MCP3421 Vin- ┘
battery + sense ──[47k R15]──┬──[10k R16]── GND        ┐
                             └── C15 100n ── ADC0 GP26  │
3V3 ──[10k R17]──┬── NTC1 (J3) ── GND, C16 ── ADC1 GP27 ├ Pico
3V3 ──[10k R18]──┬── NTC2 (J4) ── GND, C17 ── ADC2 GP28 ┘
GP15..GP8 ── ULN2803A ── J1 OUT1-8 (alarms, disconnect contactor via relay4)
J5 12 V ── D80 ── V+ ── R90 2k2 ── D90 PWR (optional, not fitted by default)
J6/J7 bus: 1 A, 2 B to the RS485 module; pin 4 (+12 V) J6 <──> J7 only;
pin 3 (bus GND) J6 <──> J7, board GND ── F81 PTC ── pin 3
```

## Current: the shunt and the MCP3421

- **The shunt** is a precision resistor in the battery negative: 200 A /
  75 mV = 0.375 milliohm. Every amp in or out drops 0.375 mV across it.
  100 A gives 37.5 mV, and the shunt runs cool well inside its rating (a shunt
  run near its full rating heats up and drifts).
- **Why the negative side:** the voltage across the shunt then sits within a
  few tens of mV of the board's ground, so a plain ADC can read it with no
  high-voltage front end.
- **The MCP3421** is an 18-bit delta-sigma ADC. With its gain set to x8, it
  reads +/-256 mV differential in steps of 1.95 uV, which is **5.2 mA of
  battery current per step**. At 18 bits it converts 3.75 times a second.
  Each conversion averages over the whole 267 ms, so PWM ripple from a
  trolling-motor controller or an inverter averages out instead of aliasing.
- **Sign:** Vin+ is the shunt's battery side. During discharge, current flows
  from the load side to the battery side, so the battery side is negative and
  the reading is negative. Charging reads positive.
- **The 10k + 10k + 100 nF filter** (about 80 Hz, far above the 3.75
  readings a second) keeps radio-frequency noise out of the ADC. The 10k
  values are for protection: if J2's battery + wire (pin 3) is swapped with
  a shunt wire, or the board is off while the battery is connected, the
  14.6 V reaches an MCP3421 input through 10k: about 1.4 mA into its
  protection diodes, inside the chip's 2 mA limit (1k let through 11 mA).
- **Gain loss:** the 20k in series works against the MCP3421's differential
  input impedance (2.25 MΩ / PGA 8 = 281k), so the chip sees 6.6 % less than
  the shunt. The firmware divides it back out (`MCP_FRONT_GAIN`); the
  chip-to-chip spread of that impedance (a percent or so) and the shunt's own
  tolerance go with the current-calibration setting (`CAL I`).
- **Offset:** the firmware zeros the current reading with no current flowing
  (a USB command, done once with the battery disconnected or the loads off
  and nothing charging).

## Battery voltage

The divider R15/R16 is 47k over 10k, a ratio of 5.7, so 0-18.8 V maps onto
the Pico's 0-3.3 V ADC. It draws only 0.25 mA from the battery. C15 filters
it. The Pico's ADC is only good to about 1 %, so the firmware averages many
samples and applies a voltage calibration factor, set once against a
multimeter. The voltage is needed only for the full and empty sync points,
not for the amp-hour count.

## Temperature

Each NTC thermistor (10k at 25 C, B = 3950) pulls its ADC input down from a
10k pull-up to 3.3 V. The ADC reference is the same 3.3 V, so the reading is
ratiometric and supply changes cancel. The firmware converts with the beta
equation:

    R = 10k x V / (3.3 V - V)
    1/T = 1/298.15 + ln(R / 10k) / 3950      (T in kelvin)

An open (unplugged) NTC reads near 3.3 V and a shorted one near 0 V; both are
reported as faults, not temperatures.

## State of charge

1. **Count:** every conversion (3.75 a second), add current x time to the
   amp-hour counter. Charging current is multiplied by the charge efficiency
   (99 %).
2. **Full sync:** when the voltage is at least 14.2 V and the charge current
   has tapered below 2 A (2 % of capacity) for 3 minutes, the battery is full:
   set 100 % and zero the counter. LiFePO4 reaches this on every complete
   charge, so drift doesn't accumulate.
3. **Empty backstop:** if the voltage falls below 12.0 V with less than about
   0.1 C of discharge current, the battery is nearly empty whatever the
   counter says: pull the state of charge down to 5 %. This catches drift
   if it hasn't seen a full charge for a long time.
4. **Why not voltage:** a LiFePO4 cell holds about 3.25-3.35 V from about 20 %
   to 90 %, so voltage can't tell 30 % from 80 %. Counting is the only way.
5. **Saving:** the state of charge and counter go to flash every 10 minutes
   (and on a USB request), so a power cut costs at most 10 minutes of
   counting. Flash endures about 100 000 writes per sector, so a rotating
   save over a few sectors lasts decades.
6. **Time to go:** remaining Ah / average current over the last few minutes
   gives time to empty while discharging and time to full while charging.

## Own consumption

| Load | Current from the battery |
|---|---|
| Pico at 125 MHz, through the switcher (about 85 % efficient) | about 9 mA |
| Divider and NTCs | 0.25 mA + 0.3 mA |
| RS485 module idle (THVD2410 receiving: about 1.8 mA, 3.5 mA max, at 3.3 V) | about 0.7 mA |
| Power LED D90 (optional, not fitted by default; not in the total) | +4.4 mA if fitted |
| **Total** | **about 10 mA, roughly 7 Ah a month** |

The power LED D90 is optional and **not fitted by default** on bat1: if
fitted it adds 4.4 mA (about 3 Ah a month). The board is powered from the
load side of the shunt, so this draw is counted like any other load.
Slowing the Pico's clock when idle (a firmware option) can roughly halve
it.

## Alarm outputs

The standard OUT-SINK bank: 8 outputs, up to about 300 mA each, with no
LEDs of their own (their state is read over Modbus or USB). Each output can
be assigned to an alarm:
- low state of charge
- low or high voltage
- too cold to charge
- sensor fault

A low-battery disconnect is an output driving a relay4 channel, whose 30 A
contacts switch a contactor or the loads directly. The outputs only act
when the battery monitor itself is powered, so the battery's own BMS remains
the last line of protection.

## 12 V feed and the bus connector

bat1 keeps its 12 V tabs (J5 / J50, D80): with the output bank loaded it
draws up to 1.05 A, too much to share the bus's 3 A. The 4-pin bus
connectors J6 / J7 pass pin 4 (+12 V) from one to the other for the bus-fed
boards further on; nothing on bat1 uses it. Make the J50 wire the heavier,
shorter one, so the output bank's return current mostly stays off the bus
cable's 22 AWG GND wire.
