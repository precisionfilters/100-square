# TANK5 power-up and test

Do the common steps in [../TESTING.md](../TESTING.md) first (C1-C3), with
one difference: **12 V goes in on J6 or J7 pin 4** (GND pin 3), not on tabs.
The hardware checks below need no firmware; the measurement tests use
resistors and a variable supply in place of the tanks, so everything can be
checked on the bench. Circuits: [DESIGN.md](DESIGN.md).

## Before power

- [ ] U6 (MCP3424) and U7 (SCL3300): no bridges between pins (loupe); every
      pin wetted. U7's ground pads 1, 3, 11, 12 all read 0 ohm to GND.
- [ ] Ohmmeter, J6 pin 4 to J7 pin 4: 0 ohm (the 12 V pass-through); J6
      pin 4 to GND: open.
- [ ] No conformal coating near U7 (README).

## Power and bias (no firmware needed)

- [ ] 12 V on J6 pin 4, limit 150 mA: idle current under 60 mA.
- [ ] The same 12 V on J7 pin 4 (pass-through, before F80).
- [ ] D90 PWR (if fitted) lights; with USB only and no 12 V it stays off.
- [ ] 5.0 V / VSYS 4.7 V / 3V3 3.3 V as in step C3.
- [ ] S5V (J3 pin 1): within 50 mV of the 5 V rail.
- [ ] VMID (RN1 pin 1 and RN3 pin 1): 1.60-1.70 V.
- [ ] Every probe node (RN1 pins 2-9, RN3 pins 2-9): the same 1.65 V.
- [ ] U2 and U3 pin 16: 3.3 V. Pins 6, 7, 8: 0 V.
- [ ] U6 pin 6: 3.3 V. U7 pins 4 and 9: 3.3 V.

## Probes (with firmware)

As level8's TESTING.md, for both banks: a resistor between pin 1 (common)
and a probe pin of J1 (probes 1-8) and of J2 (probes 9-16):

| Resistor | Stands in for | Expected swing |
|---|---|---|
| none (open) | dry | about 0 V |
| 4.7k | grey/black water | about 3.1 V |
| 47k | fresh water | about 2.2 V |
| 470k | antifreeze | about 0.58 V |

`R?` prints the swings in ADC counts, 4095 = 3.3 V: 3.1 V is about 3850,
2.2 V about 2730, 0.58 V about 720, 2.6 V about 3230.

- [ ] Each of the 16 channels shows the swing on the right probe number in
      `R?`. A reading on the wrong probe means the firmware's switch table is
      wrong (U2 and U3 have different tables: README; `python
      firmware/check_pins.py` compares them with the board file).
- [ ] All 16 with 4.7k at once: each still above 2.6 V (one drive feeds
      both banks).
- [ ] Grouping: 4.7k on probes 1-3 (J1): `S?` ends `3 0 0` (tank 1 level 3).
      `G 3 2` (probe 3 to tank 2): `S?` ends `2 1 0` (probe 3 is now tank
      2's lowest-numbered probe, so its bottom). `G 3 1` puts it back.
- [ ] Order fault: 4.7k on probes 1 and 3 only (tank 1, probe 2 dry): after
      the slosh delay and 2 s more, `S?` shows fault bit 0004 and level 1.
- [ ] No DC on J1 / J2 pin 1 with the drive stopped.

## Pressure inputs (with firmware)

A bench supply (or a 10k pot across 5 V and GND) in place of a sensor, on
J3 pin 2 (GND pin 3):

`A?` prints the volts at the connectors (the firmware multiplies by 3 for
the dividers) and the raw codes; `W?` the fresh tanks.

- [ ] `A?` ends `MCP3424 ok` (0x68 answers; input 9 bit 0).
- [ ] CH1 (S5V / 3) at U6 pin 1: 1.65-1.70 V on the meter; `A?` S5V is the
      meter's J3 pin 1 within 0.5 %.
- [ ] 0.50 V on SENSOR 1: CH3 (U6 pin 11) reads 0.167 V and `A?` SIG1
      0.500; 4.50 V: 1.500 V and 4.500; `W?` ratio = SIG / S5V of the meter's
      readings within 0.5 %.
- [ ] The same on SENSOR 2 (CH4, U6 pin 13, `A?` SIG2) and AUX (CH2, U6
      pin 3, `A?` AUX).
- [ ] 5 V straight onto a signal pin: 1.67 V at U6, nothing warm; `W?` shows
      that tank's status without bit 0 (a ratio over 0.95 reads as a faulty
      sensor) and `A?` still `MCP3424 ok`.
- [ ] Readings steady to a few counts (`A?` codes) with the input fixed.
- [ ] The whole chain, board flat, `ZERO T` done, sensor position 0: 0.50 V
      on SENSOR 1, `ZERO 1`, `W?` depth 0.0; then 1.00 V (ratio 0.200, 625
      Pa): depth 63.7 mm, vol 17.1 (default table, 127 mm = 34.0 gal).
- [ ] A real sensor at the tank fitting: about 0.5 V empty, about +1.0 V for
      5 in (127 mm, 1.24 kPa) of water on a 0-5 kPa unit.

## Tilt (with firmware)

- [ ] `X?` ends `SCL3300 ok`: the firmware's start-up passed (return status
      01 after the STATUS reads, WHOAMI 0xC1); STATUS 0000; temperature
      near the room's.
- [ ] Board flat on the bench: X and Y within 1 degree of 0.
- [ ] Tilt the board 5 degrees along each axis (a wedge or a phone level):
      the reading follows within 0.2 degree.
- [ ] Tap the bench: `X?` moving 1 (discrete input 17), then 0 about 10 s
      after it is still.
- [ ] Correction sign: `ZERO T` flat; a fixed 1.00 V on SENSOR 1; `SET 50
      500` (sensor 500 mm toward +X). Raise the +X end 2 degrees and wait
      10 s (moving the board holds the reading): `X?` pitch +2.00, `W?`
      depth up by 500 x sin 2 = 17.4 mm (the sensor end is now higher, so
      the centre is deeper than the sensor sees). `SET 50 0`.
- [ ] Board on edge in mode 4: `X?` status shows SAT (0040), input 9 bit 6,
      moving. `SET 43 1` (mode 1): readings again. `SET 43 4` back.
- [ ] Left running for 10 minutes, `X?` stays `ok` every time you ask (no
      restarts: a restart shows `starting` for about 0.1 s).

## Pump input

- [ ] 12 V on J9 pin 1: GP22 high (about 3.3 V at D1); 0 V: low.
- [ ] Discrete input 16 and input 9 bit 3 follow it. `SET 44 1`: `W?` tank
      status bit 1 (held) while 12 V is on.

## RS485 and the bus connector

- [ ] Common step C5 through J6 (A, B on pins 1, 2), and again through J7.
- [ ] Two boards chained by one 4-pin cable, 12 V into the first: both power
      up and both answer on Modbus.
- [ ] Trip F80: supply limited to 2 A, short V+ (D80's cathode, the band) to
      GND for up to 60 s. Until F80 trips the supply sits at its limit and the
      next board browns out; once F80 is hot and has cut this board, 12 V is
      back on J7 pin 4 for the next board. Remove the short: this board
      restarts within a minute.

## Protection

Common step C7 (12 V input, RS485), on J6 pin 4. Then:

- [ ] **N2, 12 V reversed** on J6 (pin 4 at 0 V, pin 3 at +12 V): under 1 mA,
      nothing warm; correct it and the board starts.
- [ ] **N4, sensor 5 V shorted** (J3 pin 1 to pin 3) for 10 s: F1 trips (S5V
      falls), the Pico keeps running and answering. Remove: S5V returns
      within a minute.
- [ ] **N3, sensor wires swapped** (5 V onto pin 2): CH3 reads 1.67 V, no
      damage.
- [ ] **N4, a probe or COM on GND:** as level8 (that probe or that bank reads
      dry; nothing warm).
- [ ] **N3, pump input reversed:** reads off; nothing warm.
- [ ] Don't test N2 with the board on a tank whose liquid touches grounded
      metal (README).
