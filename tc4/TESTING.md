# TC4 power-up and test

Do the common steps in [../TESTING.md](../TESTING.md) first (C1-C5). The
outputs, inputs and RS485 test exactly like IO16's
([../io16/TESTING.md](../io16/TESTING.md)), with 8 outputs (`O FF`) and 8
inputs (`I?` up to `FF`); there are no input or output LEDs on tc4 either,
so states are read over USB / Modbus or with a meter, as there. This file
adds the thermocouples. Circuits: [DESIGN.md](DESIGN.md).

## Power and bus connector

- [ ] Bus pass-through, power off: J6 pin 4 to J7 pin 4 0 ohm; J6 pin 4 to
      V+ (D80's cathode) and to GND: open (pin 4 isn't used on this board).
- [ ] D90 PWR (if fitted) lights with 12 V on the tabs, and stays off with
      USB only.

## Before power: the MAX31855 chips

- [ ] Under a magnifier (underside, below each socket): no bridges between
      the 1.27 mm SOIC pins of U11-U14; every pin is wetted.
- [ ] Resistance, each chip's pin 4 (VCC) to pin 1 (GND): not a short.
- [ ] After power-up: 3.3 V on pin 4 of each chip.

## Thermocouples (J11-J14)

Use an ungrounded type-K probe with a miniature (SMP) plug.
- [ ] Nothing plugged in: `T?` shows `OC OC OC OC` (open circuit) on all
      four.
- [ ] `J?` shows each chip's own temperature: a few degrees above room
      temperature, all four within about 1 C of each other.
- [ ] Probe in J11 at room temperature: TC1 reads within about 2 C of room
      temperature. Repeat in J12-J14.
- [ ] Hold the probe tip: the reading rises within a second or two.
- [ ] Ice water (crushed ice, stirred): 0 C +/- 2 C.
- [ ] Boiling water: 100 C +/- 2 C at sea level (about 1 C lower per 300 m
      of altitude).
- [ ] Fault check: touch the probe's sheath to GND while it's plugged in
      (only if the probe's junction is grounded or the sheath is
      conductive). It reads `SCG`, and recovers when released.

## Modbus

- [ ] Input registers 1-4 (temperatures in 0.1 C), 5-8 (fault codes), 9-12
      (cold junctions in 0.01 C) agree with `T?` and `J?`.

## Protection

Common step C7 (12 V input, RS485, the OUT-SINK and IN banks), then the
thermocouples. Use insulated-junction probes only: a grounded-junction probe
is the known limit (it can damage the MAX31855).

- [ ] **N1:** a probe plugged in, board off: nothing to see (a thermocouple
      makes millivolts). Power up: it reads normally.
- [ ] **N3, T+ and T- swapped** (wires reversed in a plug): warming the tip
      makes the reading **fall**. Nothing is harmed; correct the plug and it
      reads properly again.
- [ ] **N4, a lead touching GND** (a bare lead at the plug, or a
      conductive sheath, touched to J50 for a second): `SCG` is reported,
      and the reading recovers when released.
- [ ] Probe A in J11 and probe B in J12 swapped: the readings swap; no
      faults.

## Record

| Measurement | Expected | Measured |
|---|---|---|
| 12 V current, idle | 40-70 mA (+4.4 mA with D90 fitted) | |
| TC1-TC4 at 0 C | -2 to +2 C | |
| TC1-TC4 at boiling | 98-102 C (sea level) | |
| Cold junctions | room + 1-5 C, within 1 C of each other | |
