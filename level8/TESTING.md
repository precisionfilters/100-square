# LEVEL8 power-up and test

Do the common steps in [../TESTING.md](../TESTING.md) first (C1-C3). The
hardware checks below need no firmware (flash `level8.uf2` for the rest; the
desktop program `../tools/square_test` shows every probe's raw swing); the
measurement tests use a resistor in place of the liquid, so you can
check calibration on the bench before going near a tank. Circuits:
[DESIGN.md](DESIGN.md).

## Power and bias (no firmware needed)

- [ ] 12 V, limit 100 mA: idle current under 50 mA.
- [ ] 5.0 V / VSYS 4.7 V / 3V3 3.3 V as in step C3.
- [ ] VMID (RN1 pin 1, or C1): 1.60-1.70 V.
- [ ] Every probe node (RN1 pins 2-9): the same 1.65 V.
- [ ] 74HC4051 (U2) pin 16: 3.3 V. Pins 6, 7, 8: 0 V.

## Measurement (with firmware)

Use resistors in place of the liquid, between J1 pin 1 (common) and a probe
pin (5, 7 ... 19):

| Resistor | Stands in for | Expected swing |
|---|---|---|
| none (open) | dry | about 0 V |
| 4.7k | grey/black water | about 3.1 V |
| 47k | fresh water | about 2.2 V |
| 470k | antifreeze | about 0.58 V |

- [ ] The USB raw-reading command shows those swings on the right channel.
      If a reading lands on the wrong channel, the analog switch table in
      the firmware is wrong.
- [ ] Set a threshold between the dry and wet readings. The channel's LED
      lights with the resistor fitted (after the slosh delay) and goes out
      without it.
- [ ] Slow blink while the state is changing, for the slosh-delay time.
- [ ] Probe-order check: resistor on probe 5 but not on probe 3, held longer
      than the slosh delay: the LEDs show the fault (fast blink) and Modbus
      reports it.
- [ ] Unplug or stop the drive (firmware test mode): every channel reads dry.
      No DC appears on J1 pins 1 or 3 (meter on DC: about 0 V).

## In the tank

- [ ] Common probe at the bottom, level probes at their heights, all
      insulated from the tank.
- [ ] Empty tank: all dry. Fill slowly: each LED comes on as the liquid
      reaches its probe, in order.
- [ ] Note each channel's raw reading wet and dry. Set thresholds about
      halfway, and store them.

## RS485

- [ ] Common step C5: wet/dry discrete inputs and raw-signal registers match
      what the LEDs show.

## Protection

Common step C7 (12 V input, RS485). The probes are driven only by this
board, so with it off nothing on J1 is live (N1). Use the 47k "fresh water"
resistor from the measurement table:

- [ ] **N3, COM swapped with a probe:** the resistor from probe 1 (pin 5) to
      probe 2 (pin 7), nothing on COM: neither reads wet, the others don't
      change. Put it back between COM and probe 1: probe 1 reads wet again.
- [ ] **N4, COM on GND** (pin 1 to pin 2) for 10 s: every probe reads dry,
      the 12 V current rises by no more than a few mA, nothing gets warm.
      Remove: the readings come back.
- [ ] **N4, a probe on GND** (pin 5 to pin 6): that probe reads dry (or a
      wrong level); the others don't change.
- [ ] Don't test N2 with the board on a tank whose liquid touches grounded
      metal: that is the known limit in the README (a plastic tank sees
      nothing).
