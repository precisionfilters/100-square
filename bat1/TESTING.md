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
- [ ] Bus pass-through, power off: J6 pin 4 to J7 pin 4 0 ohm; J6 pin 4 to
      V+ (D80's cathode) and to GND: open (pin 4 isn't used on this board).
- [ ] Bus GND, power off: J6 pin 3 to J7 pin 3 0 ohm; J6 pin 3 to GND (J50)
      through F81: about 0.5-1.3 ohm with the meter leads nulled. 0 ohm means
      F81 is bridged, open means it's missing or not soldered.
- [ ] D90 PWR is normally not fitted on bat1. If it is: it lights with 12 V
      on the tabs (and the idle current is 4.4 mA higher), and stays off with
      USB only.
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
- [ ] Each output follows its alarm (force one with a USB command). There
      are no output LEDs: put a 10k from V+ (J1 pin 1) to the output pin and
      read it with a meter (on: under 1 V; off: close to V+), or read it
      back over Modbus.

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

## Protection

Common step C7 (12 V input, RS485, the OUT-SINK bank on J1), then J2-J4.
Use the bench supply (limit 100 mA) in place of the battery on J2 pin 3.

- [ ] **N1:** board off, 12 V on J2 pin 3: current into pin 3 about 0.2 mA;
      the Pico doesn't start. Power up: the voltage reads normally.
- [ ] **N3, shunt pins 1 and 2 swapped:** the current's sign flips (the
      "With firmware" step already shows this).
- [ ] **N3, J2 pin 3 swapped with pin 1** (12 V onto the shunt input, through
      10k): readings go wrong; nothing gets warm. Put it right, then repeat
      the zero-current check: still under +/-10 mA (the MCP3421 is unharmed).
- [ ] **N4, J2 pin 3 shorted to GND** (in use, the sense fuse blows): the
      voltage reads about 0 V and the low-voltage alarm comes on; nothing
      gets warm. Remove: it reads 12 V again.
- [ ] **N4, NTC1 shorted** (J3 pins together): T1 reads a fault (-32768) and
      alarm 5 (sensor fault) comes on. Open it: the reading comes back.
- [ ] **N3, J3 and J4 swapped:** the two temperatures swap.
- [ ] Don't put 12 V on an NTC pin (known limit: it destroys the Pico).

## After conformal coating

- [ ] Repeat the zero-current check (J2 pins 1 and 2 shorted together):
      still under +/-10 mA. A higher reading means leakage on the shunt
      filter: clean that area again and recoat.
