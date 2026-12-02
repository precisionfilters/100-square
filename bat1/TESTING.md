# BAT1 power-up and test

Do the common steps in [../TESTING.md](../TESTING.md) first (C1-C3). The
hardware checks below need no firmware; flash `bat1.uf2` for the calibration
steps at the end (USB commands `Z`, `CAL I`, `CAL V`, or the bat1 tab of
`../tools/square_test`). Circuits:
[DESIGN.md](DESIGN.md).

## Before power: the MCP3421

- [ ] Under a magnifier: U3's six pins soldered, no bridges, pin 1 (dot)
      matching the silkscreen.
- [ ] Resistance from U3 pin 5 (VDD) to pin 2 (GND): not a short.

## Power and analog front end (no firmware needed)

- [ ] 12 V, limit 100 mA: idle current about 10-20 mA. Below about 15 mA is
      the target, as this board is always on.
- [ ] 5 V (switcher output) / VSYS / 3V3 as in step C3.
- [ ] U3 pin 5: 3.3 V.
- [ ] J2 open: U3 pins 1 and 6 both read about 0 V.
- [ ] 12 V on J2 pin 3 (battery + sense): ADC0 (Pico pin 31) reads
      12.0 / 5.7 = 2.11 V.
- [ ] 10k resistor (stands in for an NTC at 25 C) on J3: Pico pin 32 reads
      about 1.65 V. Same for J4 at pin 34. With J3/J4 open: about 3.3 V.

## With firmware

Bench simulation of the shunt, no battery needed: make a small voltage with a
divider from the 3.3 V rail. For example, 10k from 3V3 to J2 pin 2 and
10 ohm from J2 pin 2 to GND, with J2 pin 1 grounded, gives about 3.3 mV.

- [ ] Zero the current with J2 pins 1 and 2 shorted together: reading under
      +/-10 mA.
- [ ] With the 3.3 mV divider: the reading is about 3.3 mV / 0.375 milliohm
      = **8.8 A**. Pins swapped: the sign flips.
- [ ] Voltage: set the voltage calibration against a multimeter on J2
      pin 3; readback within 0.02 V from 11 V to 15 V.
- [ ] NTC1 in ice water: 0 C +/- 1 C. In your hand: about 30-35 C.
- [ ] Each output follows its alarm (force one with a USB command).

## On the battery

- [ ] Wire it as in the README: shunt in the negative, nothing else on the
      battery negative post, J5 GND on the load side.
- [ ] No load and no charger: current reads 0 +/- 0.02 A (the board's own
      10 mA is measured too, so expect about -0.01 A).
- [ ] Known load (for example a 5 A lamp) and a clamp meter on the battery
      cable: the readings agree within about 1 %. Adjust the current
      calibration if not.
- [ ] Charge to full: the state of charge syncs to 100 % at the end of
      charge (14.2 V or more, under 2 A for 3 minutes).
- [ ] Discharge a known amount (for example 10 A for 1 hour): the counter
      shows 10 Ah used +/- 1 %.

## After conformal coating

- [ ] Repeat the zero-current check (J2 pins 1 and 2 shorted together):
      still under +/-10 mA. A higher reading means leakage on the shunt
      filter: clean that area again and recoat.
