# DC3 power-up and test

Do the series' common steps first (`../TESTING.md`: 12 V input, reverse
polarity, 5 V supply, RS485). 12 V goes in on J6 or J7 pin 4 (GND pin 3):
there are no 12 V tabs. Then, on a bench supply:

## Before the adapters go in

1. With no adapters fitted, power from 12 V on J6 pin 4. The same 12 V is
   on J7 pin 4 (pass-through); D90 PWR (if fitted) lights. Check 3.3 V on
   each socket's pin 6 to pin 7.
2. Check the address straps with a meter, socket pins 1 / 2: CH1 GND / GND,
   CH2 GND / 3V3, CH3 3V3 / GND.
3. Each adapter on its own, under a magnifier: no bridges between the 0.5 mm
   pins, and pin n of the chip reaches DIP pin n (beep it through).

## With the adapters

4. Load the firmware (`firmware/`, hold BOOTSEL and copy `dc3.uf2`). Fit
   the adapters, pin 1 to the square pad. On the USB serial port, `SCAN`
   answers `SCAN 40 INA228 41 INA228 44 INA228`, and `R?` shows all three
   channels answering.
5. Each channel: a bench supply at 12 V on IN, a load on OUT. Bus voltage
   reads the supply (within 0.1 %). Then put 1 A, 5 A and 10 A through it
   against a meter in series: within 1 % before calibration. Feel the shunt
   and tabs after 10 minutes at 10 A: warm, not hot.
6. Reverse the current (supply on OUT): the reading goes negative, and the
   energy and charge count in the reverse registers.
7. At 48-58 V (a 48 V bench supply), check bus voltage and that the TVS
   stays cold.

## Calibration (each channel)

8. No current through the channel: `Z n`. The current then reads 0.000 A
   (within a few mA).
9. A known current (10 A, a meter in series): `CAL I n 10.00` (use the
   meter's reading). With an external shunt, set its rating first
   (holding 10(n-1) and 10(n-1)+1), then zero and calibrate the same way.
10. A known voltage on IN: `CAL V n 12.00`.
11. Over-current: set holding 10(n-1)+6 to 5.0 A (50), pass 6 A: status bit 1
    comes on and the event count goes up; `CLR` clears it.

## Protection

Common step C7 for the 12 V input (on J6 pin 4) and RS485, then each
channel. These use a second bench supply on the channel ("the channel
supply").

12. **N1, board off with the channel live:** the channel supply at 48 V (or
    the highest you have) on CH1 IN with a load on OUT, 12 V off: nothing
    gets warm, the TVS stays cold. Switch 12 V on: CH1 reads the voltage
    and current at once.
13. **N3, IN and OUT swapped** (step 6): the current reads negative, the
    voltage reads the load side.
14. **N4, a short downstream:** the channel supply at 12 V, limit 3 A, on
    IN; OUT shorted to GND. CH1 reads about 3 A; nothing on the board gets
    warm in 10 s. With the over-current limit set to 2.0 A, the flag and the
    event count come on.
15. **N2 installed, the case the BAT46s are for** (one channel is enough):
    the 12 V supply reversed (+ to J6 pin 3, - to J6 pin 4), limit 200 mA,
    and CH1 IN joined to the supply's negative through a 10 ohm resistor (a
    source that is off, with a load on it). The supply runs into its limit
    (in use, the bus's 3 A fuse blows). Measure the adapter's pin 10 (IN+)
    to pin 7 (GND): no lower than -0.5 V. Put the supply right: `SCAN` still finds
    all three INA228s and CH1 reads normally.
16. **Bus:** two boards chained by one 4-pin cable, 12 V into the first:
    both power up and answer on Modbus. Trip F80: supply limited to 2 A, short
    V+ (D80's cathode, the band) to GND for up to 60 s. Until F80 trips the
    supply sits at its limit and the next board browns out; once F80 is hot
    and has cut this board, 12 V is back on J7 pin 4 for the next board.
    Remove the short: this board restarts within a minute.
17. Don't put more than 85 V on a channel, or join a separate negative
    more than 0.3 V below the board's GND, J6 pin 3 (the known limits).
