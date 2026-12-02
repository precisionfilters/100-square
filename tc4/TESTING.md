# TC4 power-up and test

Do the common steps in [../TESTING.md](../TESTING.md) first (C1-C5). The
outputs, inputs and RS485 test exactly like IO16's
([../io16/TESTING.md](../io16/TESTING.md)), with 8 outputs (`O FF`) and 8
inputs (`I?` up to `FF`). This file adds the thermocouples. Circuits:
[DESIGN.md](DESIGN.md).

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

## Record

| Measurement | Expected | Measured |
|---|---|---|
| 12 V current, idle | 40-70 mA | |
| TC1-TC4 at 0 C | -2 to +2 C | |
| TC1-TC4 at boiling | 98-102 C (sea level) | |
| Cold junctions | room + 1-5 C, within 1 C of each other | |
