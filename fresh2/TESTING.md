# FRESH2 power-up and test

Do the common steps in [../TESTING.md](../TESTING.md) first (C1-C3), with
one difference: **12 V goes in on J6 or J7 pin 4** (GND pin 3), not on tabs.
The hardware checks below need no firmware; the measurement tests use a
variable supply in place of the sensors and a test panel (LEDs and
resistors) on J1, so everything can be checked on the bench. Circuits:
[DESIGN.md](DESIGN.md). Register numbers: the fresh2 section of
[../lib/firmware/REGISTERS.md](../lib/firmware/REGISTERS.md).

## Before power

- [ ] U7 (SCL3300): no bridges between pins (loupe); every
      pin wetted. U7's ground pads 1, 3, 11, 12 all read 0 ohm to GND.
- [ ] Ohmmeter, J6 pin 4 to J7 pin 4: 0 ohm (the 12 V pass-through); J6
      pin 4 to GND: open.
- [ ] U2 (ULN2803A) in its socket the right way round (notch at the end
      with the square pin-1 pad, as the silk). J1 pins 1 and 3 to V+ (D80's cathode): 0 ohm.
- [ ] No conformal coating near U7 (README).

## Power and bias (no firmware needed)

- [ ] 12 V on J6 pin 4, limit 300 mA: idle current under 60 mA, nothing on J1.
- [ ] The same 12 V on J7 pin 4 (pass-through, before F80).
- [ ] D90 PWR (if fitted) lights; with USB only and no 12 V it stays off.
- [ ] 5.0 V / VSYS 4.7 V / 3V3 3.3 V as in step C3.
- [ ] S5V (J3 pin 1), no sensors plugged in: within 50 mV of the 5 V rail
      (with sensors, F1's few ohms drop 20-60 mV more: fine, it cancels).
- [ ] J1 pins 1, 3: V+ (12 V less D80's 0.4 V). U2 pin 10 the same; pin 9 0 V.
- [ ] U7 pins 4 and 9: 3.3 V. Pico pin 35 (ADC_VREF): 3.3 V.
- [ ] GP28 (Pico pin 34): S5V x 0.524, about 2.62 V; GP26 / GP27 (pins 31,
      32) about 0 V with nothing on J3 / J4.

## Level LEDs (with firmware)

A test panel on J1: six LEDs (red, green, red, red, green, red) each from V+
(pin 1) through 910R (red) or 820R (green) to OUT1-6 (pins 5, 7, 9, 11, 13,
15), as README "The level panel"; or one LED + 910R moved from pin to pin.

- [ ] Manual: `SET 12 2`, `SET 13 255`: all six LEDs on (and OUT7, OUT8 low:
      J1 pins 17, 19 under 1 V). Supply current up by about 10 mA per LED.
      `SET 13 1`: only OUT1. `SET 13 0`: all off; an off OUT reads V+ through
      its LED (about 10 V on the meter).
- [ ] An on OUT pin with its LED: 0.7-1.1 V (the ULN2803A's drop).
- [ ] Brightness: `SET 16 20`: the LEDs dim, no flicker to the eye; the
      current falls to about a fifth. `SET 16 100` back.
- [ ] Level mode: `SET 12 1`. Board flat, `ZERO T`: both greens on, all reds
      off; `L?` agrees.
- [ ] Raise the board's + width end 0.5 degree (a shim; `X?` shows the
      angle): the - end is now low, so OUT3 blinks and OUT2 goes off. 2
      degrees: OUT3 steady. The other way: OUT1. The same along the length
      axis with OUT4-6. If the wrong red lights, swap the sign in the axis
      code (holding 0 / 1) and note the mounting.
- [ ] Hold the board at about 0.30 degree (the band's edge) and rock it
      slightly: the LEDs don't flicker between green and blinking red
      (hysteresis).
- [ ] OUT7 / OUT8: `SET 13 64` in level mode: OUT7 on with the level LEDs
      still working; `SET 13 0`.
- [ ] Auto-off: `SET 17 1`: the panel goes dark after a minute; `SET 17 0`.

## Pressure inputs (with firmware)

A bench supply (or a 10k pot across 5 V and GND) in place of a sensor, on
J3 pin 2 (GND pin 3):

`A?` prints the volts at the connectors (the firmware scales by 42/22 for
the dividers, taking the ADC's reference as 3.30 V) and the mean codes;
`W?` the fresh tanks. One reading a second.

- [ ] `A?` ends `ADC ok` (input 0 bit 0) a second after start-up.
- [ ] `A?` S5V is the meter's J3 pin 1 within 2 % (the Pico's 3.3 V
      reference is not exact; the ratio doesn't depend on it).
- [ ] 0.50 V on SENSOR 1: GP26 (Pico pin 31) reads 0.262 V and `A?` SIG1
      about 0.500; 4.50 V: 2.357 V and about 4.500. At 4.50 V, `W?` ratio =
      SIG / S5V of the meter's readings within 2 % (the 1 % dividers'
      mismatch, which calibration removes); note the error. At 0.50 V
      allow 4 %: there each count of the ADC's offset is 0.3 % of the
      ratio (`ZERO n` takes it out).
- [ ] The same on SENSOR 2 (GP27, Pico pin 32, `A?` SIG2).
- [ ] 5 V straight onto a signal pin: 2.62 V at the Pico pin, nothing warm;
      `W?` shows that tank's status without bit 0 (a ratio over 0.92 reads
      as a faulty sensor). 0.40 V (ratio 0.08) or less: no reading either.
- [ ] Readings steady to about a count (`A?` codes) with the input fixed.
- [ ] The whole chain, board flat, `ZERO T` done, sensor position 0: 0.50 V
      on SENSOR 1 (S5V 5.00 V), `ZERO 1`, `W?` depth 0.0; then 1.00 V (ratio
      0.200: 750 Pa on the default 6000 Pa full scale): depth 76.5 mm,
      vol 20.5 (default table, 127 mm = 34.0 gal).
- [ ] A potted ABP sensor, cable checked with the ohmmeter first (it isn't
      reverse-polarity protected), port open: `A?` SIG about 0.5 V
      (0.1 x S5V); blow gently into its tube: the reading rises. At the tank
      fitting: about +0.83 V for 5 in (127 mm, 1.24 kPa) of water.
- [ ] Its vent, watching `A?` SIG (`W?` may show no reading meanwhile):
      pinch the vent tube shut and warm the potted sensor in your hand for
      a minute: SIG drifts (it can fall below the 0.08 limit). Let go: it
      snaps back, which shows the tube is open to the vent hole. With the
      tube open, warming the sensor barely moves the reading. Pinch it
      gently: nothing rates the reference side for pressure.

## Tilt (with firmware)

- [ ] `X?` ends `SCL3300 ok`: the firmware's start-up passed (return status
      01 after the STATUS reads, WHOAMI 0xC1); STATUS 0000; temperature
      near the room's.
- [ ] Board flat on the bench: X and Y within 1 degree of 0.
- [ ] Tilt the board 5 degrees along each axis (a wedge or a phone level):
      the reading follows within 0.2 degree.
- [ ] Tap the bench: `X?` moving 1 (discrete input 1), then 0 about 10 s
      after it is still.
- [ ] Correction sign: `ZERO T` flat; a fixed 1.00 V on SENSOR 1; `SET 21
      500` (sensor 500 mm toward +X). Raise the +X end 2 degrees and wait
      10 s (moving the board holds the reading): `X?` pitch +2.00, `W?`
      depth up by 500 x sin 2 = 17.4 mm (the sensor end is now higher, so
      the centre is deeper than the sensor sees). `SET 21 0`.
- [ ] Board on edge in mode 4: `X?` status shows SAT (0040), input 0 bit 6,
      moving. `SET 8 1` (mode 1): readings again. `SET 8 4` back.
- [ ] Left running for 10 minutes, `X?` stays `ok` every time you ask (no
      restarts: a restart shows `starting` for about 0.1 s).

## Pump input

- [ ] 12 V on J9 pin 1: GP22 high (discrete input 0 reads 1; at about
      0.2 mA D1 is below its knee, so expect 2.5-3.3 V at D1 rather than a
      sharp 3.3 V: note the value); 0 V: low.
- [ ] Discrete input 0 and input 0 bit 3 follow it. `SET 9 1`: `W?` tank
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
      falls). Note whether the Pico keeps running or restarts once while F1
      heats (the 5 V module may hit its 0.5 A limit first): either way it
      must answer again within a few seconds. Remove: S5V returns within a
      minute.
- [ ] **N3, sensor wires swapped** (5 V onto pin 2): GP26 reads 2.62 V, no
      damage (on the board; an ABP wired wrong can be damaged).
- [ ] **N4, an OUT on GND** (J1 pin 5 to pin 6) with OUT1 on: nothing flows,
      nothing warm.
- [ ] **N4, J1 V+ on GND** (pin 1 to pin 2), supply limited to 2 A: F80
      trips as in the bus test; remove the short and the board restarts.
- [ ] **N3, pump input reversed:** reads off; nothing warm.
