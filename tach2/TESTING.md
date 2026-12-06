# TACH2 power-up and test

Do the series' common steps first (`../TESTING.md`: 12 V input, reverse
polarity, 5 V supply, RS485). 12 V goes in on J6 or J7 pin 4 (GND pin 3):
there are no 12 V tabs. Then, on a bench supply at 12 V with a 300 mA
limit. You need a signal generator (or a second Pico making a square wave),
a meter and, for the protection steps, a supply that reaches 60 V.

Voltages below are to GND (J6 pin 3, or J1 / J2 pin 4).

## Before firmware

1. All DIP positions off, JP3 / JP4 on 12V, JP5 / JP6 off. 12 V current
   about 15-25 mA (about 4 mA more with D90 fitted). J7 pin 4 has the same
   12 V (pass-through); D90 PWR (if fitted) lights, and stays off with USB
   only.
2. **VB** at U3 pin 8: 1.65 V (within 1 %; half of the 3.3 V rail as
   measured). **P1** at U2 pin 3 and **P2** at U2 pin 5, nothing on the
   inputs: 0.765 x VB = 1.26 V.
3. **Sensor power:** J1 pin 1 about 11.5 V (V+). JP3 on 5V: 5.0 V. The same
   for J2 / JP4.
4. **PTC:** J1 pin 1 to GND through an ammeter: about 0.2-0.3 A at first,
   falling to tens of mA within seconds as F1 trips. Take the short off:
   12 V returns within a minute. The same for J2 / F2.

## With firmware

5. Load the firmware (hold BOOTSEL and copy `tach2.uf2`). `R?` on the USB
   port shows both channels, no signal, and V+ about 11.5 V (input register
   40).
6. **Threshold:** fixed mode (holding 0 = 1), threshold 0 mV: VT1 at U3
   pin 1 reads VB (1.65 V). Threshold +4550 mV: VT1 = 2.65 V. -4550 mV:
   0.65 V. The same for CH2 at U3 pin 7.
7. **Switching point and hysteresis:** CH1 with SE on, threshold +2500 mV.
   A bench supply through 1k on SIG+, raised slowly from 0: the LED and the
   comparator output (GP13) switch at 2.5 V +/- 0.1 V, and back about 70 mV
   lower. HYST+ on: back about 0.77 V lower.
8. **Square wave:** 0-5 V, 1 kHz on SIG+ (SE on, auto threshold): 1000.0 Hz,
   duty 50 %, the LED steady. 100 kHz: reads 100 kHz. 0.5 Hz: reads 0.5 Hz
   after two pulses.
9. **VR-style signal:** a 1 V peak sine, 200 Hz, between SIG+ and SIG- with
   the generator floating (a small transformer, or a battery-powered
   generator), SE off: reads 200 Hz. Raise it to 20 V peak: still 200 Hz,
   min / max follow.
10. **Filters:** 0-5 V square at 1 kHz with F2k on: still 1000 Hz. At
    20 kHz with F2k on, the min / max swing (input registers 12, 13) falls
    to about a tenth of its F2k-off value. F20k: the same at 200 kHz.
11. **Pull-ups:** SIG+ open, PU12 on: min / max read about 11.5 V; to GND
    through a meter, 5-6 mA. PU5 on instead: about 5 V and 1 mA.
12. **Outputs:** OUT1 fixed 100 Hz, 50 % (`OUT 1 fixed 100`), a 1k resistor
    from J3 pin 1 to 12 V: a 0 / 12 V square on pin 1. JP5 on and the 1k
    off: the same square from the board's own 2k2. Follow mode, ratio 0.5,
    1 kHz on CH1: 500 Hz out. The same for OUT2 / JP6.
13. **Pulse total:** a burst of exactly 10,000 pulses: the total reads
    10000. `SAVE`, power off and on: still 10000.

## Protection

Common step C7 for the 12 V input (on J6 pin 4) and RS485, then:

14. **N1, board off with the inputs live:** 12 V off. 60 V DC (or the most
    the supply gives, up to 60 V) on CH1 SIG+, then on SIG-, then -60 V on
    each: under 0.7 mA flows, nothing gets warm. Switch 12 V on with it
    still there: the board starts and CH1 reads no signal (a DC input).
15. **The same with the board on:** at +60 V and -60 V on SIG+, CH1's
    comparator node P (U2 pin 3) stays between -0.3 V and 5.3 V; CH2 and
    RS485 keep working.
16. **N3, SIG+ and SIG- swapped** on the VR signal of step 9: still 200 Hz.
17. **N4, sensor power shorted:** step 4.
18. **N4, output shorted to 12 V while on:** OUT1 fixed 1 Hz, 90 % duty,
    J3 pin 1 straight to the 12 V supply (limit 1 A): F3 trips within
    seconds (the supply's current falls to tens of mA), Q1 survives. Take it
    off: OUT1 works again within a minute.
19. **Bus:** two boards chained by one 4-pin cable, 12 V into the first:
    both power up and answer on Modbus. Trip F80: supply limited to 2 A, short
    V+ (D80's cathode, the band) to GND for up to 60 s. Until F80 trips the
    supply sits at its limit and the next board browns out; once F80 is hot
    and has cut this board, 12 V is back on J7 pin 4 for the next board.
    Remove the short: this board restarts within a minute.
20. Known limits, don't test: PU12 on with more than about 16 V on SIG+
    (the 2k2 overheats at 60 V); more than 30 V on an output.

## Results

| Step | Date | Result |
|---|---|---|
| 1-4 | | |
| 5-13 | | |
| 14-19 | | |
