# PSU1 power-up and test

The common steps in [../TESTING.md](../TESTING.md) apply where they fit
(C1 bare board, C2 assembled; no Pico, no RS485). Bring it up on two
current-limited bench supplies before the LRS-200-15 and a real battery go
on. Circuit and thresholds: [DESIGN.md](DESIGN.md).

- Bench supply A stands in for the LRS-200-15: + to J1 (VIN+), - to J2.
- Bench supply B stands in for the battery: + to J3 (BAT+), - to J4.
- A resistor or an electronic load goes on J5 (OUT+) / J7 (OUT-).

## Bare board

- [ ] **First board:** a 1287-ST tab drops into its holes with no force, and
      a crimped receptacle pushes on and pulls off cleanly.
- [ ] No lane is shorted to another. Between each pair of J1 (VIN), J3 (BAT),
      J5 (OUT) and J2 (GND): open.
- [ ] J2, J4, J7, J8: all under 0.1 ohm to each other (GND).

## Assembled, before power

- [ ] U1 / U2 out of their sockets for the first power-up.
- [ ] Diode and LED orientation, cathode band as drawn on the silk.
      Electrolytics: + as marked.
- [ ] Each heatsink clipped square on its TO-220, its pin soldered.
      Neighbouring heatsinks don't touch (about 2.7 mm apart).
- [ ] F1 empty. **JP1 out** (the charger off) until the Charger steps.

## Control supply (supply A only)

- [ ] Supply A at 14.9 V, limit 100 mA: under 20 mA drawn. AC LED on.
- [ ] VCTL (D21 / D22 cathodes): about 14.3 V. VREF (U3 cathode): 4.99 V
      (4.94-5.04). REF (U3 ref pin): 2.495 V.
- [ ] Off. Fit U1 / U2. Supply A at 14.9 V: VPUMP (C4 +) about 26 V (24-28),
      under 30 V.
- [ ] Gate to source of Q1 and Q2 (G pin to the S_A lane): about 9 V. Q3 / Q4:
      0 V (no battery, so BATOK is low). BAT OFF LED on.
- [ ] OUT (C1 +): 14.9 V. Fit F1: J5 reads 14.9 V, OUT LED on.

## Thresholds

- [ ] **AC:** sweep supply A down from 14.9 V. Q1 / Q2 turn off (OUT drops,
      their Vgs goes to 0) at **13.96 V** (13.8-14.1). Sweep up: they turn
      back on at **14.19 V** (14.05-14.35), after a short delay.
- [ ] **Battery:** supply A off, supply B at 13.5 V, limit 2 A, a 1 A load on
      OUT. OUT is about 13.5 V and ON BAT is lit. Sweep B down: OUT turns off
      at **11.6 V** (11.45-11.75). Sweep up: OUT comes back at **13.0 V**
      (12.85-13.15).

## Change-over

- [ ] Supply A at 14.9 V, supply B at 12.8 V (or a small battery through its
      fuse), a 2 A load. OUT is 14.9 V, ON BAT off.
- [ ] Switch supply A off. OUT drops to about 12.8 V with no dropout (on a
      scope: no dip toward 0 V). ON BAT on. On a two-channel scope, Q4's
      gate (G_4) starts to rise about 3 ms after Q1 / Q2's gate (G_A) has
      fallen: never both on together.
- [ ] Supply A back on. OUT returns to 14.9 V and ON BAT goes off. On a
      scope, OUT sits about 0.5 V below the battery for about 15 ms before it
      steps up (Q4's body diode, then the break-before-make).

## Charger

- [ ] Supply A at 14.9 V, no battery, **fit JP1**: BAT+ floats at
      **13.8 V** (13.65-13.95). BAT OFF goes out (13.8 V reads as a good
      battery).
- [ ] Pull JP1: BAT+ falls to about 10 V and stays there (the charger is
      off; the lock-out's 1 mA trickle holds it). Refit it.
- [ ] **Lock-out:** a 10 Ohm 5 W resistor on J3 / J4 in place of the
      battery (a flat or shorted one). The charger stays off: under 2 mA
      flows, CHG off, R1 cold.
- [ ] A discharged 12 V battery on J3 / J4 through its 20 A fuse and an
      ammeter: the current is about (14.45 V - Vbat) / 5.6 ohm, e.g. 0.26 A at
      13.0 V. CHG LED on above about 0.12 A. R1 warm, not hot.

## Protection

- [ ] **Battery reversed:** supply A off, supply B reversed on J3 / J4 at
      12.8 V, limit 100 mA. BAT REV LED on, about 4 mA drawn, OUT off.
      Supply A on at 14.9 V: OUT 14.9 V, BAT OFF on, the charger off. About
      8 mA now flows from VIN through the lock-out (R52, R56, Q12, D20) into
      B: harmless.
- [ ] **VIN reversed:** supply A reversed on J1 / J2 at 14.9 V, limit 100 mA;
      supply B at 12.8 V. Under 10 mA from A (U4 and the charger's control
      transistors conduct a little); the board runs on supply B (ON BAT on).
      The CHG LED is reverse-biased at about 14 V through 4.7k meanwhile
      (see DESIGN.md section 6): keep this test short.
- [ ] **Back-feed:** board unpowered, 12 V at limit 100 mA on J5 / J7. Only
      about 2.5 mA flows (the OUT LED); J1 and J3 stay at 0 V.
- [ ] **D6:** board unpowered, F1 fitted, diode test red on J7, black on J5:
      about 0.6 V. A reversed supply on OUT goes through D6 and trips F1.
- [ ] **FUSE LED:** supply A, a 1 A load. Pull F1: the FUSE LED lights and
      the OUT LED goes out. Refit F1.

## Load test (LRS-200-15 and the real battery)

- [ ] Supply's 115 V switch set and V ADJ at 14.9 V before first power.
      Fused C14 inlet, FG to earth, -V to FG.
- [ ] 15 A load on OUT on AC for 30 minutes. Heatsinks 20-25 °C above room
      temperature. Lanes, tabs and F1 warm, not hot.
- [ ] The same on battery, as long as the battery allows. Q3 / Q4 run a
      little warmer: about 7 V of gate drive.
- [ ] Pull AC under the 15 A load and restore it: the load never drops out.
- [ ] Don't short the output on purpose: a Type I breaker cycles for as
      long as a short stays (the known limit in the README).
