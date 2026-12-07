# PSU1 design notes (reviewed and laid out 2026-12-04)

A 15 A backup-power board for the 12 V system. An off-board Mean Well
LRS-200-15 makes 15 V from 120 VAC; this board passes it to the output and
switches to a battery when AC fails. It also float-charges the battery and
cuts the battery off when it runs low. Output fuse: an auto-reset breaker.
No Pico: LEDs only. 99.5 x 99.5 mm series outline and holes
(`../BOARD_SERIES.md` section 1). No banks and no RS485: it's the supply,
not a node.

**No mains on the board.** 120 VAC goes to the supply's own terminals, so
the board carries only 15 V and needs no mains isolation rules.

## 1. What it does

| | |
|---|---|
| Supply | Mean Well **LRS-200-15**, off board: 15 V, 14 A, fanless, 215 x 115 x 30 mm |
| Output on AC | **14.9 V** (supply's V ADJ set to 14.9 V), **14 A** continuous (the supply's rating; 13.2 A while the charger runs flat out) |
| Output on battery | battery voltage less under 0.1 V at 15 A: 12.8-13.4 V from a 4S LiFePO4 pack, 11.6-12.7 V from a lead-acid RV battery |
| Board rating | **15 A** through every path. Lanes good for 20 A; the 1287-ST tabs are rated 15 A, so J1 / J2 (supply) and J3 / J4 (battery) each run at their rating at full load (the output has two tabs each side) |
| Change-over | no gap either way: a MOSFET body diode carries the load in the moments before its MOSFET turns on |
| Battery input | one input, for a small backup pack or the RV's own 12 V system; float-charged at **13.8 V**, 0.2-0.8 A; CHARGE jumper turns the charger off |
| Battery cut-off | disconnects below **11.6 V**, reconnects above **13.0 V** |
| Output fuse | ATO blade socket with a **15 A Type I auto-reset breaker** |
| Isolation | in the supply: 3.75 kV AC input to output |
| Indication | 7 LEDs: AC, OUT, ON BATTERY, CHARGING, BAT OFF, BAT REVERSED, FUSE |

Backup time at the full 15 A: about 10 minutes from a 3 Ah LiFePO4 pack;
about 2 hours at 1 A.

## 2. Block diagram

```
 120 VAC --- fused inlet T6.3A --- LRS-200-15 (115 V switch setting) --- FG to earth
                                     +V  -V
                                     |    |  (12 AWG)
 J1 VIN+ ----------------------------+    +--------------------- J2 VIN- = GND
   | VM
   +--[ Q1 >|< Q2 ]--(S_A)  "AC switch": back-to-back N-FETs, on 15 ms after AC is OK
   |                |
   |                +--- OUT_INT --- C1 --- F1 15 A breaker --- J5 J6 OUT+
   |                |                       FUSE LED across F1, OUT LED, D6 P6KE20A
   |   [ Q4 ] "run switch": N-FET, on when no AC and battery OK
   |                |   its body diode takes over the instant VM drops
   |              S_B
   |   [ Q3 ] "battery switch": N-FET, on while the battery is above the cut-off
   |                |
   +--F2--R1--Q5--D2--+-- J3 BAT+ --- (20 A fuse at the battery)
     charger 13.8 V   |
                      D5 P6KE20CA, BAT REV LED
 GND = J2 = J4 BAT- = J7 J8 OUT-

 VPUMP (about 2 x VCTL) from a charge pump drives the N-FET gates above the rail.
```

## 3. How it works

### Why N-channel MOSFETs and a charge pump

At 15 A the switches' resistance sets the heat. A through-hole P-channel
MOSFET is 9-20 mOhm (2-4.5 W each, big heatsinks). The Infineon IRFB7440
N-channel MOSFET is 2.5 mOhm max (about 4 mOhm hot): **0.9 W at 15 A**. An
N-channel high-side switch needs its gate about 10 V above the rail. A
small charge pump, built from a spare comparator section and two
transistors, provides that. The drop from input to output is about 0.12 V
at 15 A.

### Power path

- **On AC:** the supply's 15 V (VM) reaches the output through Q1 + Q2,
  back to back, so off they block both ways. The battery switch Q3 is on,
  and the run switch Q4 is off; Q4's body diode is reverse-biased because
  OUT (14.9 V) is above the battery.
- **AC fails:** VM sags (the supply holds up for 12 ms at full load). Below
  **13.96 V**, the comparators turn Q1 / Q2 off and Q4 on. If VM drops
  faster than Q4 turns on, Q4's body diode carries the load from the battery
  first. No gap. Q4's turn-on is held back about 3 ms (C17 100n on EN,
  charged through R73 47k) so that Q1 / Q2, whose gates drain through 100k
  in about 1.5 ms, are off before Q4 closes: the supply and the battery are
  never switched together. EN falls at once through D26 / D27, so Q4 still
  turns off immediately when AC returns.
- **AC returns:** VM is isolated (Q1 / Q2 off), so it rises freely. Above
  **14.19 V**, Q4 turns off at once (its body diode keeps the battery feeding
  the output), and Q1 / Q2 turn on **15 ms later**. That gap is the
  break-before-make: the supply is never connected straight to the battery,
  and it never charges a low battery at its full 14 A.
- **Why the AC switch is two MOSFETs:** one MOSFET's body diode would let the
  supply charge the battery at full current when AC returns, pinning VM
  below the AC-OK threshold forever. Back to back, VM is free.
- **Why the battery switch and run switch are separate:** Q3 alone is the
  low-voltage cut-off. Keeping it on during AC is what lets Q4's body diode
  take over with no gap.

### Charge pump and gate drives (U2D, Q9, Q10)

- U2D runs as an oscillator, about 7 kHz. Q9 / Q10 (BC337 / BC327 emitter
  followers) buffer it into a 1 uF flying capacitor. D11 / D12 (1N4148s) and
  a 10 uF reservoir make **VPUMP**:

      VPUMP = 2 x VCTL - 2.6 V:  26 V on AC, 22 V on a 13 V battery, 19 V at 11.6 V

- 2.2k in series and a 30 V zener (1N4751A) clamp VPUMP when the battery
  line surges.
- Each switch has a PNP (BC327) from VPUMP. A comparator output pulling low
  turns the PNP on (base 100k, base-emitter 220k). The PNP drives the gate
  through 10k, with 100k gate-source and a 15 V zener (1N4744A) gate-source:

      Vgs = (VPUMP - 1.3 V - Vsource) x 100k / 110k:
            9.0 V on AC, 7.2 V on a 13 V battery, 5.9 V at 11.6 V

  (IRFB7440: 2.0 mOhm typical at 10 V, 3.0 mOhm at 6 V.)
- Off: the PNP is off and the 100k pulls the gate to the source; Vgs = 0 and
  nothing is drawn from the battery or VM.
- Turn-off through 100k takes about 1 ms (two gates) or 0.5 ms (one gate).
  Turn-on through 10k takes about 50 us. The 15 ms delay on Q1 / Q2 is far
  longer than Q4's turn-off.

### Logic (U1, U2: LM339 quad comparators)

Every comparator compares with the 2.495 V reference (REF). Outputs are
open-collector, pulled up to VREF (4.99 V).

| Section | Inputs | Output | Meaning |
|---|---|---|---|
| U1A | VM x 10k / 56.4k vs REF, 1M hysteresis | ACOK high | AC OK above 14.19 V, not OK below 13.96 V |
| U1B | BAT x 25.5k / 125.5k vs REF, 340k hysteresis | BATOK high | battery OK: off below 11.6 V, back on above 13.0 V |
| U1C | ACOK delayed (100k / 220 nF, diode for a fast release) | low = Q1 / Q2 on | AC switch, 15 ms after AC OK |
| U1D | BATOK | low = Q3 on | battery switch |
| U2A | ACOK | NACOK high when no AC | |
| U2B | E = NACOK AND BATOK (diodes, 47k pull-up) | low = Q4 on, ON BAT LED | run on battery |
| U2C | BATOK | low = BAT OFF LED (fed from VM, so only with AC) | AC on but no usable battery |
| U2D | oscillator | charge pump | |

Thresholds (the math goes on the back silkscreen):

    AC:  rising 2.495 x 56.4 / 9.90 (10k || 1M) = 14.19 V;  falling 13.96 V (1M from VREF)
    BAT: off below 11.6 V, on above 13.0 V                  (R 100k / 25.5k, hysteresis 340k)
         falling: 2.495 + 100k (2.495 / 25.5k - 2.495 / 350k) = 11.57 V  (BATOK high: 340k + 10k to VREF)
         rising:  2.495 + 100k (2.495 / 25.5k + 2.395 / 340k) = 12.98 V  (BATOK low, about 0.1 V)

**Why 13.0 V (2026-12-04 review):** with the first 12.5 V, a small LiFePO4
pack cut off under load rests back at 12.8-13.2 V, reconnects, sags under
the load, and cuts off again, over and over. A LiFePO4 at rest reaches
13.0 V only with some charge left (about 20 % or more), and a lead-acid
battery (12.7 V full at rest) not at all, so after a cut-off the battery
normally comes back only once AC has charged it (the charger feeds BAT+
directly, so it works while Q3 is off). **Known limit:** a small pack
stopped by a heavy load's sag while still well charged can still rest
above 13.0 V and cycle; a latch until AC returns would need another
part and a re-layout.

A battery already between 11.6 and 13.0 V when first connected with no AC
may start on or off (a full lead-acid battery, at 12.7 V, among them).

### Charger (Q5, U4, Q11, Q12)

The same as the first draft, fed from VM:

- VM -> F2 (MF-R110) -> R1 5.6 Ohm 5 W -> Q5 (IRF4905 P-FET) -> D2 1N5822 ->
  BAT+.
- R1 sets the current: (14.45 V - Vbat) / 5.6 Ohm = 0.12 A at 13.8 V,
  0.26 A at 13.0 V, 0.53 A at 11.5 V, 0.80 A at 10 V (3.6 W in R1, rare).
- U4 (TL431) watches BAT+ through 22.6k / 4.99k (low enough that its 2-4 uA
  REF current adds only 0.05-0.09 V; D32, a BAT46, stops REF being pulled
  below its -0.05 mA limit by a reversed battery). Above **13.8 V** it turns
  Q11 on, which closes Q5. That's a constant 13.8 V float: right for
  lead-acid (13.5-13.8 V) and for LiFePO4 (3.45 V/cell, about 95 % full,
  kind to the cells).
- JP1 CHARGE is in Q5's gate pull-down. Remove it to stop charging, for a
  battery that has its own charger (the RV's house bank, say).
- Q12 locks the charger off if the battery is reversed, **and below about
  10 V**: R98 10.7k / R57 33k from CH1 hold its base at about 11.25 V on AC,
  so it conducts (through D20) whenever BAT+ is below about 10 V. Without
  it a flat battery (1.15 A, 7.4 W in R1 at 8 V) or a shorted BAT lead
  (2.6 A, 37 W) would overload R1 long before F2 tripped. Above 10 V, R1
  sees at most 3.6 W. Q12's own current (about 1 mA) trickles into BAT+,
  which is enough to wake a LiFePO4 pack whose BMS has switched off; a
  lead-acid battery below 10 V needs a proper charger first.
- The CHARGING LED (Q13 senses the drop across R1) is on above about 0.12 A.
- A 3 Ah pack charges from the cut-off in about 8-10 hours. That's slow, but
  this is a standby battery.

### Control supply and reference (U3)

- VCTL is whichever is higher of VM and BAT+, through two 1N4148s, so the
  board starts on AC alone, on battery alone, or with both.
- U3 (TL431, 10k / 10k) makes VREF = 4.99 V from VCTL through 2.2k. Its ref
  pin (2.495 V) is every comparator's threshold.
- Draw from the battery with AC off is about 8 mA running. It is still about
  6 mA after the cut-off, about 0.15 Ah a day: disconnect a small pack if
  the RV is stored without shore power.

### LEDs

All 3 mm, 4.7k, about 2.5 mA (the math goes on the back silkscreen).

| LED | Colour | On when | Driven from |
|---|---|---|---|
| AC | green | supply output up | VM to GND (1N4148 in series against VIN reversed) |
| OUT | green | output live | OUT+ to GND |
| ON BAT | yellow | running on battery | VCTL -> 1N4148 -> U2B |
| CHG | yellow | charging above about 0.12 A | Q13 collector |
| BAT OFF | red | AC on but no usable battery (missing, cut off, reversed): no backup | VM -> U2C |
| BAT REV | red | battery reversed | GND -> LED -> 1N4148 -> 4.7k -> BAT+ |
| FUSE | red | breaker open (output shorted or overloaded) | across F1 |

## 4. Supply, AC wiring and fusing (off the board)

- **Mean Well LRS-200-15.** Set its 115 / 230 V switch to **115 V** before
  first power. At the wrong setting on 120 V it doesn't start. Set V ADJ to
  **14.9 V** at no load (the factory setting is 15.0 V; either is fine for
  the series boards). It is fanless: 100 % load to 50 C, falling to 50 % at
  70 C. 80 % load below 100 VAC.
- **AC input fusing:** a fused C14 inlet with a switch on the enclosure,
  **T6.3 A 250 V time-lag** (5 x 20 mm, ceramic). The supply draws 4 A max
  at 115 VAC, with a 60 A cold-start inrush. The RV's 15 A or 20 A branch
  breaker protects the cord.
- **Earth:** the supply's FG terminal goes to the inlet's earth.
- **Ground:** a short wire from the supply's -V to FG bonds the output
  negative to earth (the "with ground" of the brief). Leave it off to float
  the output, e.g. if the RV chassis is already bonded and you get
  ground-loop trouble.
- **15 V to the board:** 12 AWG from +V / -V to J1 / J2, 1/4" insulated
  receptacles. No fuse needed: the supply limits at 110-140 % (hiccup).
- **Battery:** 12 AWG to J3 / J4, with a **20 A ATO fuse at the battery** in
  the + lead (required).
- **Loads:** 12 AWG from J5 / J6 and J7 / J8; fan out with WAGO 221s, as
  tow7.

## 5. Copper and current

Every 15 A path (J1 -> Q1 / Q2 -> F1 -> J5 / J6, J3 -> Q3 / Q4 -> OUT_INT,
GND) is a **9 mm lane on both layers**, as tow7: about 23 A for a 10 C rise
with 1 oz copper, so **about 4-5 C at 15 A**. The paths are short (40-60 mm)
because the tabs sit beside their MOSFETs.

**Copper wire instead of traces:** not needed for current or reliability.
At 15 A the lanes barely warm, and the PCB isn't stressed. The parts that
actually work hard are the tab-to-receptacle contacts and the breaker's
blades. The plan is to leave the solder mask off the top of the power lanes
(tinned by the board house's HASL). Then you can solder a bare 12 AWG copper
wire along any lane later if you want the belt and braces. It costs nothing
and changes nothing if unused.

## 6. Protection (cases N1-N4, `../BOARD_SERIES.md` 3b)

| Connection | Case | Result |
|---|---|---|
| BAT+ / BAT- | N2 battery reversed | BATOK low, so Q3 and Q4 stay off. S_B sits at -12 V through Q3's body diode, Q4 sees 27 V (rated 40 V), and no load current flows. VCTL diode blocks; charger locked off by Q12 (with AC on, that lock-out passes about 8 mA from VIN through R52, R56 4.7k, R98, Q12 and D20 into the battery: harmless); D5 is bidirectional so it doesn't conduct at 13 V; BAT REV LED on (2.5 mA) |
| BAT+ | surges on the RV system | D5 P6KE20CA clamps at 27.7 V; VCTL parts are rated 36-37 V; VPUMP clamped at 30 V; gate zeners hold Vgs under 15 V |
| BAT+ | N4 short in the battery wiring | 20 A ATO fuse at the battery (required). A short on the board side of that fuse, or a flat battery below about 10 V: the charger stays locked off (Q12), so R1 is never overloaded |
| OUT+ / OUT- | N4 output shorted | on AC: the supply hiccups and/or F1 trips; on battery: F1 trips (or the battery fuse blows). FUSE LED on. A Type I breaker cycles while the short stays (known limit; see 9) |
| OUT+ | N1 another supply back-feeding the output, board off | no VCTL, so all gates are off; Q2's and Q4's body diodes both face the output and block. Only the OUT LED's 2.5 mA flows |
| OUT+ | reversed supply on the output | D6 P6KE20A conducts and F1 trips; D6 may fail short (it then stays shorted and F1 keeps tripping). Known limit |
| VIN+ / VIN- | N2 supply wired reversed | Q1's body diode holds S_A at -14 V; Q2 sees under 30 V; the AC detect tap has a BAT46 clamp; the AC LED's 1N4148 blocks; the charger's D2 blocks. The board runs on battery. Under 10 mA flows from VIN (U4 and the charger's control transistors conduct a little). **Known limit:** the CHG LED is reverse-biased at about 14 V through 4.7k, beyond a typical LED's 5 V rating (under 3 mA). A diode in series with F2 would block it, at the cost of about 0.4 V of charger headroom |
| VIN+ | N1 board unpowered, supply on | the board just starts |
| Known limit | battery wired to the OUT tabs | works as a direct connection, but on AC the supply pushes it to 14.9 V with only its own current limit: don't |

## 7. Heat (15 A, 50 C ambient)

| Part | Loss | Cooling | Result |
|---|---|---|---|
| Q1, Q2 (AC, continuous) | 0.9 W each (4 mOhm hot, max) | Aavid 576802B03900G clip heatsink each, 27.3 C/W | Tj about 77 C (175 C max) |
| Q3, Q4 (battery) | 0.9 W each at Vgs 7 V | same heatsink | Tj about 80 C. An RV house battery may carry the load for hours, so these get heatsinks too |
| F1 breaker | about 1-1.5 W | in its socket (22.5 A continuous) | |
| Lanes | about 0.3 W in all | | 4-5 C rise |
| R1 | up to 3.6 W at a 10 V battery, usually under 1 W | 5 W wirewound, spaced off the board | |
| Supply | about 18 W at full load | its own case, convection | needs free air around it |

Without heatsinks, Q1-Q4 would reach about 106 C at 50 C ambient: still in
spec. The heatsinks are there for margin.

## 8. Parts and lifecycle (CHECKLIST 4a, checked 2026-12-04)

| Ref | Part | Status |
|---|---|---|
| PS1 | Mean Well LRS-200-15 (off board) | Active (DigiKey); spec dated 2025-09-12 |
| Q1-Q4 | Infineon IRFB7440PBF, N-FET 40 V 2.5 mOhm, TO-220 (G D S) | Active (DigiKey, Future); datasheet rev 2.1, 2026-09-16 |
| HS1-HS4 | Aavid 576802B03900G TO-220 heatsink, 27.3 C/W | Active (Future) |
| F1 | Littelfuse 178.6165.0002 ATO PCB holder, 22.5 A continuous | Active (Littelfuse) |
| F1 blade | 15 A ATO/ATC Type I auto-reset breaker | generic, as tow7 |
| U1 U2 | TI LM339N, quad comparator, DIP-14 | Active (TI, DigiKey) |
| U3 U4 | TI TL431ACLP, TO-92 | Active (DigiKey). Not onsemi's TL431ACLP, which is obsolete |
| Q5 | Infineon IRF4905PBF (charger only, 0.8 A max) | Active (DigiKey, Arrow) |
| Q6-Q8 Q10 Q11 Q13 | onsemi BC32740TA (PNP) | Active (DigiKey) |
| Q9 Q12 | onsemi BC33740TA (NPN) | Active (checked for tach2) |
| Gate zeners | onsemi 1N4744A (15 V 1 W) | Active (Arrow, Future) |
| F2 | Bourns MF-R110 | Active (DigiKey) |
| D5 | Littelfuse P6KE20CA | Active (DigiKey), thin stock |
| R1 | Vishay AC05 5.6 Ohm 5 W | In production (Octopart) |
| C1 | Rubycon 25ZLH470MEFC8X16 (470 uF 25 V, 8 x 16 mm, 3.5 mm pitch) | Same as lps1 C13; stock thin on some DigiKey sites. Any 470 uF 25 V low-ESR in **8 mm** will do: many are 10 mm and won't fit |
| **Still to check** | 1N4751A, P6KE20A, 1N5822, 1N4148, BAT46, 10 uF 50 V, 1 uF 50 V MLCC, LEDs, 1287-ST, fused C14 inlet, T6.3A fuse | at BOM time |

## 9. Layout

- About 115 parts on the series outline, all through-hole. Built by
  `build_psu1.py` with the series router; DRC clean.
- **Power row along the bottom:** Q1-Q4 with their heatsinks across the
  board (y 84). Each FET pair faces the other way, so each drain is reached
  from its heatsink side and each source from the lane between the pair.
  Lanes (zones on both layers, about 8-11 mm wide):
  - VIN (J1) -> Q1
  - S_A between Q1 and Q2
  - BAT (J3) -> Q3
  - S_B between Q3 and Q4
  - OUT: along the bottom edge from Q2 and Q4 to F1, with 3.8 mm necks to
    the drains
  - OUTF: from F1 to J5 / J6 on the right edge
  - GND: along the right edge with J2, J4, J7, J8; the pour on both layers
    is GND too.
- The tops of the lanes have no solder mask (kept clear of the tabs' silk)
  for an optional 12 AWG wire.
- **Charger:** F2, R1, Q5 and the current sense in the pocket left of the
  VIN lane. D2 sits above the S_A lane; a channel above S_A carries the
  charger's feed across.
- **Control area above the power row:** the LED row along the top edge, then
  the LED resistors, U1 / U2, the reference and charge pump, the comparator
  resistors, and the gate drivers just above the lanes they drive.
- JP1 CHARGE sits at the top-left corner, with finger room.
- The heatsinks are live (drain) and neighbours sit 2.7 mm apart. KiCad 10
  has no 3D model for the 576802B, so the renders show bare TO-220s.
- Height: TO-220 + heatsink about 25 mm.

## 10. Choices (agreed at review)

1. **Supply:** LRS-200-15 (14 A on AC). The board is the same for every
   smaller 15 V LRS model (LRS-35-15 to LRS-150-15, all trim to 14.9 V);
   size F1 to the supply's rating. The list, with the load each allows
   while the charger runs, is in the README ("Supply options").
2. **Output on AC 14.9 V**, as before (the supply's trimmer).
3. **Battery:** a 4S LiFePO4 pack with its own BMS rated 20 A or more, about
   3 Ah for 10 minutes at 15 A, with a 20 A fuse at the pack. Or the RV
   house battery (pull JP1 if it has its own charger). Not a 3S Li-ion pack:
   13.8 V float overcharges it.
4. **Breaker type:** Type I resets itself, but cycles on a lasting short.
   A Type II (stays open until power is removed) or a plain 15 A ATO fuse
   fits the same socket.
5. **Name:** PSU1 for now.
