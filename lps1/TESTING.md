# LPS1 power-up and test

The common steps in [../TESTING.md](../TESTING.md) apply where they fit (C1
bare board, C2 assembled; no Pico, no RS485). Bring the regulator and
crowbar up on a current-limited bench supply first, then the transformer,
then a 3 A load. Circuit and values: [DESIGN.md](DESIGN.md).

The bench supply stands in for the rectified VRAW: + on F1's input side
(C1's + pin is easiest to clip to), - on any 0 V tab. The bridge stays out of
these first steps.

## Bare board

- [ ] **First board:** a 1287-ST tab drops into its holes with no force, and
      a crimped receptacle pushes on and pulls off cleanly. A snap-in
      capacitor's pins fit the 10 mm pitch.
- [ ] No shorts: between J1, J2, VRAW (C1 +), VREG (U1 pin 3), OUT (U1 pin
      2), J4, J6, J8 and 0 V (J5): all open from each other. J3 EARTH open
      to 0 V with JP5 out.
- [ ] J5, J7, J9: under 0.1 ohm to each other.

## Assembled, before power

- [ ] Diode orientation, band (cathode) as drawn on the silk: D1-D4, D5,
      D6, D9. LEDs: flat side as drawn. Electrolytics: + as marked, C1 / C2
      especially.
- [ ] U2 (TL431) and Q1 (BC327): flat faces as drawn; they are different
      parts in the same package, so check the markings.
- [ ] U1 on its heatsink with the insulating pad and shoulder washer:
      **meter from U1's tab (or pin 2) to the heatsink: open.**
- [ ] F2-F4 empty, F1 fitted (5 A). No jumpers (12 V).

## Regulator, on the bench supply

- [ ] Bench supply 20 V, limit 200 mA, on C1 + / 0 V. OUT LED on.
- [ ] OUT (U1 pin 2 to 0 V): **11.6-12.2 V** (11.88 V nominal). The supply
      draws about 20 mA (divider, crowbar sense, LED).
- [ ] VRAW down to 15 V: OUT doesn't move by more than 20 mV.
- [ ] Power off. Fit **JP1 + JP2**. Power on: **8.8-9.3 V**.
- [ ] Power off. JP1 + JP2 out, **JP3 + JP4** in. Power on: **4.85-5.15 V**.
- [ ] Back to no jumpers (12 V) for the next steps, unless this supply will
      run at 9 V or 5 V: then test the crowbar at that setting as well.

## Crowbar

The crowbar is tested from the output side, without blowing F1: pull F1, and
drive OUT from the bench supply through a 100 ohm resistor.

- [ ] Power off, **F1 out**, no jumpers. Bench supply + through **100 ohm**
      to OUT (any OUT pin on F2-F4's holders, or U1 pin 2), - to 0 V. Limit
      200 mA.
- [ ] Raise the supply slowly from 12 V. At **13.6-14.0 V** on OUT the
      crowbar fires: Q2 shorts VREG, D6 pulls OUT down to about 2 V, and
      about 120 mA flows through the 100 ohm, which keeps the SCR latched.
      Note the trip voltage. (Meanwhile the FUSE LED sits reverse-biased at
      about 13 V through 9.4k, under 1.5 mA even if it breaks down: keep this
      test short.)
- [ ] Supply off and on again: the SCR has unlatched (OUT back to the supply
      voltage, less the 100 ohm drop, if it's below the trip point).
- [ ] With JP2 (9 V crowbar only): trip at **10.3-10.7 V**. With JP4 (5 V):
      **6.1-6.4 V**. Then back to the jumpers this supply will use.

## Transformer

- [ ] **Mains wiring checked by someone qualified** before first power:
      inlet earth to the chassis, the switch and fuse in the live side, no
      bare mains anywhere a finger can reach. T1.6A slow-blow fitted.
- [ ] Secondary unloaded, board disconnected: **15-16.5 VAC** on a 15 V
      transformer at 120 V mains (it reads high with no load).
      Dual-secondary: the two windings in parallel, phasing checked (series
      reads 30 V, not 0 V).
- [ ] Board connected, no load: VRAW (C1 +) **about 21-23 V**; OUT 11.9 V.
- [ ] JP5 fitted (if this is the system's one earth bond): 0 V to J3 under
      1 ohm. Otherwise J3 open to 0 V.
- [ ] **The crowbar for real, once:** mains off, fit **JP4 alone** (crowbar
      at 6.25 V, regulator still at 12 V), no load. Mains on: the crowbar
      fires as OUT passes 6.25 V, and F1 blows within a second; the FUSE LED
      lights. Mains off, wait for C1 / C2 to empty (R43, a few minutes),
      take JP4 out, fit a new 5 A fuse. This proves F1 opens on a trip, and
      the wrong-pair case from the README. Don't do it on a bench supply:
      a current-limited supply may not blow F1, leaving the SCR to carry the
      limit current.

## Load test

- [ ] Fit F2 (3 A). 3 A load on J4 / J5 (a 4 ohm 50 W resistor at 12 V, or
      an electronic load) for 30 minutes.
- [ ] OUT at the tabs: within 1 % of the no-load reading.
- [ ] VRAW's lowest point (scope, or a meter on AC to see the ripple): ripple
      about 1.2-1.4 V peak to peak; trough at least 16 V on 120 V mains.
- [ ] Ripple on OUT (scope, AC coupled, 20 MHz limit, short ground lead):
      **under 5 mV peak to peak**.
- [ ] Heatsink under 40 C above room after 30 minutes (U1's tab under about
      90 C). C1 / C2 and the bridge diodes warm, not hot. Tracks cool.
- [ ] Short-circuit: 3 A load still on F2, short J6 / J7 with F3 fitted as a
      1 A fuse. F3 blows, the 3 A load sags for a moment and comes back. F1
      stays whole.

## In the machine

- [ ] Every load's 0 V wire goes to a 0 V tab here; the old supplies are out.
- [ ] Only one 0 V-to-earth bond in the whole machine: JP5 here. Check the
      controller and the drivers for their own (some have a jumper or a
      screw to earth).
- [ ] USB isolator between the PC and the controller.
- [ ] Run a job with the motors decelerating hard: the crowbar doesn't trip.
      If it does, see DESIGN.md section 6 (bulk capacitor at the driver).
