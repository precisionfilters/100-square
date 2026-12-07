# LEVEL16 power-up and test

Do the common steps in [../TESTING.md](../TESTING.md) first (C1-C3), with
one difference: **12 V goes in on J6 or J7 pin 4** (GND pin 3), not on tabs.
The hardware checks below need no firmware (flash `level16.uf2` for the rest;
the desktop program `../tools/square_test` shows every probe's raw swing); the
measurement tests use a resistor in place of the liquid, so you can
check calibration on the bench before going near a tank. Circuits:
[DESIGN.md](DESIGN.md).

## Power and bias (no firmware needed)

- [ ] Before power: D1 / D2 (BAT46) bands on their square pads. Diode
      test, red on GND, black on C3's R3 side (the COMC node): about
      0.25-0.4 V (D2). Red on COMC, black on 3V3 (C4 pin 1): about
      0.25-0.4 V (D1). A D1 in backwards holds COMC near 3 V and every
      probe reads dry.
- [ ] Before power: ohmmeter, J6 pin 4 to J7 pin 4: 0 ohm (the 12 V
      pass-through); J6 pin 4 to GND: open.
- [ ] 12 V on J6 pin 4, limit 100 mA: idle current under 50 mA.
- [ ] The same 12 V on J7 pin 4 (pass-through, before F80).
- [ ] D90 PWR (if fitted) lights; with USB only and no 12 V it stays off.
- [ ] 5.0 V / VSYS 4.7 V / 3V3 3.3 V as in step C3.
- [ ] VMID (RN1 pin 1 and RN3 pin 1, or C1): 1.60-1.70 V.
- [ ] Every probe node (RN1 pins 2-9, RN3 pins 2-9): the same 1.65 V.
- [ ] U2 and U3 (74HC4051) pin 16: 3.3 V. Pins 6, 7, 8: 0 V.

## Measurement (with firmware)

Use resistors in place of the liquid, between pin 1 (common) and a probe
pin (5, 7 ... 19) of J1, then of J2:

| Resistor | Stands in for | Expected swing |
|---|---|---|
| none (open) | dry | about 0 V |
| 4.7k | grey/black water | about 3.1 V |
| 47k | fresh water | about 2.2 V |
| 470k | antifreeze | about 0.58 V |

- [ ] `R?` shows those swings on the right probe, on all 16 (J2 pin 5 is
      probe 9). If a reading lands on the wrong probe, that switch's table
      in the firmware is wrong.
- [ ] Cross-bank check: 4.7k on probe 1 only (J1 pin 1 to pin 5): `R?` shows
      probe 12 (J2 pin 11, the same switch channel Y5 on U3) under 30.
      More means the ADC carries one bank's reading into the other.
- [ ] Set a threshold between the dry and wet readings. The channel reads
      wet over USB (`S?`) or Modbus with the resistor fitted (after the
      slosh delay) and dry without it.
- [ ] Its "changing" bit is set while the state is changing, for the
      slosh-delay time.
- [ ] Probe-order check: resistor on probe 3 but not on probe 1 (both in
      tank 1), held longer than the slosh delay: USB (`S?`) and Modbus
      report the fault. The same across tanks (probe 5 wet, probe 4 dry)
      is no fault: they are different tanks.
- [ ] Tanks: resistors on probes 1 and 2: `S?` tank 1 level 2. Move
      probe 4 to tank 3 (`G 4 3`): tank 1 has 3 probes, tank 3 has 5;
      `G 4 1` back. A probe in tank 0 isn't sampled (`R?` shows 0).
- [ ] Unplug the probe cables: every channel reads dry.
- [ ] Firmware running, meter on DC from J1 pin 1 to GND: about 0 V (C3
      passes only the swing; about 1.65 V there means C3 is shorted).

## In the tank

- [ ] Each tank's common (bottom screw) at the bottom on its own wire,
      level probes at their heights, all insulated from the tank and chassis.
- [ ] Empty tank: all dry. Fill slowly: each channel reads wet (USB `S?`
      or Modbus) as the liquid reaches its probe, in order.
- [ ] Note each channel's raw reading wet and dry. Set thresholds about
      halfway, and store them.

## RS485 and the bus connector

- [ ] Common step C5 through J6 (A, B on pins 1, 2), and again through J7:
      wet/dry discrete inputs and raw-signal registers match what USB shows.
- [ ] Two boards chained by one 4-pin cable, 12 V into the first: both power
      up and both answer on Modbus.
- [ ] Trip F80: supply limited to 2 A, short V+ (R90 pin 1) to
      GND for up to 60 s. Until F80 trips the supply sits at its limit and the
      next board browns out; once F80 is hot and has cut this board, 12 V is
      back on J7 pin 4 for the next board. Remove the short: this board
      restarts within a minute.

## Protection

Common step C7 (12 V input, RS485), on J6 pin 4. The probes are driven
only by this board, so with it off nothing on J1 is live (N1). Use the 47k
"fresh water" resistor from the measurement table:

- [ ] **N2, 12 V reversed** on J6 (pin 4 at 0 V, pin 3 at +12 V): under 1 mA,
      nothing warm; correct it and the board starts.
- [ ] **N3, COM swapped with a probe:** the resistor from probe 1 (pin 5) to
      probe 2 (pin 7), nothing on COM: neither reads wet, the others don't
      change. Put it back between COM and probe 1: probe 1 reads wet again.
- [ ] **N4, COM on GND** (J1 pin 1 to pin 2) for 10 s: every probe on both banks reads dry
      (all four tanks empty, no fault: one common feeds them all),
      the 12 V current rises by no more than a few mA, nothing gets warm.
      Remove: the readings come back.
- [ ] **N4, a probe on GND** (pin 5 to pin 6): that probe reads dry; the
      others don't change.
- [ ] Don't test N2 with the board on a tank whose liquid touches grounded
      metal: that is the known limit in the README (a plastic tank sees
      nothing).
