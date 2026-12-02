# IO16 power-up and test

Do the common steps in [../TESTING.md](../TESTING.md) first (C1-C5). These
tests use the USB serial port: open it in a terminal and type the commands
shown. Circuits: [DESIGN.md](DESIGN.md).

## Outputs (J1 OUT1-8, J3 OUT9-16)

No load:
- [ ] `O FFFF` lights all 16 output LEDs. `O 0000` turns them off.
- [ ] Walk each output: `S 1 1` ... `S 16 1`, one LED at a time. Check the
      LED next to the right header pin (OUT1 is J1 pin 5, OUT9 is J3 pin 5).
- [ ] With an output on, OUTn to GND reads about 0.7-1.0 V; off, it reads
      close to V+.

Load (12 V lamp, or 100 ohm 2 W, between bank V+ on pin 1 and OUTn):
- [ ] The lamp lights when the output is on. OUTn to GND stays under 1.2 V
      at 120 mA.
- [ ] Repeat on at least one channel of each bank (U2 and U3).

Safety:
- [ ] `W 2000`, then send nothing: after 2 s, `! WATCHDOG` appears and
      every output turns off. `W 0` turns the watchdog off again.
- [ ] Reset (unplug USB and 12 V): every output is off at power-up.

## Inputs (J2 IN1-7)

Feed the input from the bench supply's second channel, or the 12 V supply
through a switch, onto the odd pins 5-17; GND is any even pin.
- [ ] 12 V on IN1 (pin 5): input LED D21 lights, `I?` returns `I 01`, and an
      `I 01` event line appears on its own.
- [ ] Repeat for IN2-IN7 (pins 7-17): bits 02, 04 ... 40.
- [ ] Threshold: ramp IN1 up slowly from 0 V. It reads on between about 2.2
      and 2.6 V (with the fitted 10k).
- [ ] (Optional) 24 V on an input: reads on, nothing gets warm.
- [ ] Pin 19 (the old IN8) is not connected to anything.

## RS485 / Modbus

Common step C5, then:
- [ ] Write coil 0 on, `write_bit(0, 1, functioncode=5)`: OUT1 turns on.
- [ ] Read discrete inputs 0-6 with IN1 high: the first bit is set.
- [ ] Holding register 1 = 20 (2 s watchdog), then stop polling: the outputs
      turn off.

## Record

| Measurement | Expected | Measured |
|---|---|---|
| 12 V current, idle | 30-60 mA | |
| 12 V current, all outputs on, no load | about 130 mA | |
| 5 V (U5 out) / VSYS / 3V3 | 5.0 / 4.7 / 3.3 V | |
| IN1 switching threshold | 2.2-2.6 V | |
| OUT drop at 120 mA | under 1.2 V | |
