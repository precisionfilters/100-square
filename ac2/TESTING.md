# AC2 testing

Do sections A-C **without mains connected**. Only section D uses line
voltage; do it with the board in its enclosure or on an insulated surface,
with an isolation transformer if you have one, and never touch the bottom-left
section while it is live.

## A. Before power

1. Inspect the AMC3330s (U2, U3): no bridges, pin 1 at the dot, every pin
   wetted on its long pad.
2. Resistance J1-J2 and J3-J2: about 2.21 MOhm. J1-J3: about 4.4 MOhm.
3. Resistance from J1, J2, J3 to GND (J50), to the RS485 GND and to the USB
   shield: open (over 100 MOhm on a meter's top range). If not, stop.
4. 12 V tabs: no short J5-J50.

## B. 12 V, no mains, no CTs

| Step | Expect |
|---|---|
| 12 V current | 40-80 mA (the AMC3330 DC/DC converters run without mains) |
| 5 V (U5 out), 3.3 V | 5.0 V, 3.3 V |
| VREF (U7 cathode, middle pin) | 2.500 V ±3 mV |
| VMID (C23 +) | 1.25 V |
| AMC3330 HLDO_OUT to N (pin 5 to pin 8, measured on the mains side, no mains connected) | 3.2 V |
| DIAG (GP6, GP7) | high (3.3 V): both isolators running |
| Modbus: board type 6, V1 / V2 | about 0 V (inputs at N), status "not present" |
| 12 V supply reading (input 20) | within 0.1 V of a meter on J5-J50 |

## C. CTs without mains

A low-voltage AC source is enough: wind 10 turns of wire through the CT and
pass 1-3 A AC from a transformer (or clamp the CT round a known load's lead
on a separate, normally wired outlet - the board's mains tabs stay
disconnected). Currents read, but power reads 0 with no voltage.

## D. On the line

1. Power off; wire J1, J2, J3 and the CTs as in the README; close the
   enclosure; power on.
2. V1, V2 within 1 % of a meter; phase about ±180°; frequency 60.00 Hz.
3. A known resistive load (heater, kettle) on L1: I1, P1 = V x I, PF 0.99+.
   If P1 is negative, the CT is backwards (status bit 15/14). Repeat on L2.
4. Load on both legs: neutral current = |I1 - I2| for resistive loads.
5. Calibrate (README, "Calibration").
6. Faults to try, if you have the means: unplug one hot (leg absent);
   a 30-to-50 A adapter (legs in phase); a variac on an isolated test rig
   for under/over-voltage.

## E. Protection

Without mains (sections A-C), using the 12 V bench supply and the CT test
current from section C. Mains-side swaps (L1 / L2, L / N) are not tested:
their results are known (README, Protection) and the test isn't worth the
risk.

1. Common step C7 for the 12 V input and RS485.
2. **N1, board off with CT current:** CT1 carrying 1-3 A, 12 V off for 10 s,
   then on: I1 reads normally at once.
3. **N3, CT backwards** (turned round on the wire): with no mains, I1 still
   reads its amps; on the line (section D, step 3) the power goes negative
   and the CT-reversed flag is set.
4. **N3, CT1 and CT2 swapped** (J10 / J11 plugs): the currents swap legs.
5. **N4, CT tip on GND** (J10 pin 1 to pin 3) while it carries current:
   I1 reads wrong (about 0 A); remove the short: it reads normally.
6. **N2:** reversed 12 V (limit 100 mA): no current, and the isolation of
   step A3 still reads open afterwards.
7. Don't use a current-output CT with no burden (SCT-013-000): that is the
   known limit.

## Results

| Date | Step | Reading | OK |
|---|---|---|---|
| | | | |
