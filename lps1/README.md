# 100-square LPS1 v1 (linear 12 V / 9 V / 5 V supply, 3 A)

A plain linear supply for 12 V loads that hate noise and ground loops, made
for the CNC machine: one transformer, one 0 V, bonded to earth at one point.
An off-board 120 V toroidal transformer feeds the board. The board rectifies
and filters, regulates with an LM338, and splits the output into **three
fused outputs** that share one 3 A rating. Two pairs of jumpers set
**12 V, 9 V or 5 V**. If the output ever runs high, a crowbar shorts the
regulator's input and blows the main fuse, so a failed regulator can't take
the loads with it.

No switching and no Pico, so there is nothing to make noise: two LEDs show
OUT and a blown fuse. There is **no mains on this board**: 120 VAC goes
only to the inlet, switch, primary fuse and transformer on the chassis. The
board uses the series outline and M3 holes, and all parts are through-hole.

How it works, the values, heat and protection: [DESIGN.md](DESIGN.md).

## Files

| File | What |
|---|---|
| `lps1_gerbers.zip` | Upload to JLCPCB / PCBWay: 2 layers, 1.6 mm, 1 oz copper |
| `lps1.kicad_pcb` | Board, opens in KiCad 10 |
| `lps1_schematic.pdf`, `lps1.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` |
| `DESIGN.md` | Circuit, voltage setting, crowbar, transformer choice, heat, protection |
| `TESTING.md` | Bring-up on a bench supply, then the transformer and a 3 A load |
| `build_lps1.py`, `silk_lps1.py` | Regenerate the board with KiCad's Python (`bash ../tools/rebuild.sh lps1`) |
| `bom_lps1.csv` | Parts list, including the transformer, heatsink, inlet and receptacles |

## Wiring

```
IEC inlet (switch, T1.6A) ── 120 V primary ┐
     earth pin ──── chassis ── J3 EARTH     │ toroid, 100-120 VA
                                            └ secondary ── J1 / J2 AC IN
J4 OUT1 + / J5 0V ── load 1     (F2)
J6 OUT2 + / J7 0V ── load 2     (F3)       all three share 3 A
J8 OUT3 + / J9 0V ── load 3     (F4)
U1 (top edge) ── mica pad + grease ── heatsink, 0.7 C/W or better
```

- **One 0 V for the whole machine.** Run every load's 0 V back to its own
  0 V tab here, and remove the machine's other supplies. **JP5** bonds this
  0 V to earth (J3): fit it on this supply, and on no other supply or device
  in the machine. Then the controller's USB is the only other path to earth;
  a USB isolator breaks that one.
- **Transformer:** secondary to J1 / J2 (either way round). Use **15 VAC for
  12 V**, 12 VAC for 9 V, 9 VAC for 5 V (more in DESIGN.md section 4). A
  toroid with an electrostatic shield between its windings keeps mains noise
  out best; earth the shield lead. Use 16 AWG or heavier from the secondary.
- **U1** bolts to the heatsink at the board's top edge; its tab stands 1 mm
  over the edge, so the heatsink face can run past the board. Its tab is
  OUT, so use a mica or Kapton MT pad with grease and a shoulder washer
  (not a silicone pad: it runs U1 too hot), then check with a meter that the
  tab doesn't touch the heatsink. Fix the heatsink and the board to the same
  plate, so vibration doesn't work U1's leads.
- **Q2's tab is live** (VREG, about 20 V), but it needs no heatsink: keep
  metal off it.

## Output voltage

| Output | Jumpers | Transformer | Most current |
|---|---|---|---|
| **12 V** (11.9 V) | none | 15 VAC | 3 A |
| **9 V** (9.06 V) | **JP1 + JP2** | 12 VAC | 3 A |
| **5 V** (5.00 V) | **JP3 + JP4** | 9 VAC | 3 A |
| 5 V from a 15 VAC transformer | JP3 + JP4 | 15 VAC | about 1.4 A (U1's heat) |

Always fit a pair. JP1 / JP3 set the regulator; JP2 / JP4 set the crowbar to
match. **For 9 V and 5 V, solder wire links** into the pair, not shunts: on a
vibrating machine a shunt can shake out, and with both gone the loads get
12 V and the crowbar, back at 13.8 V, allows it. Shunts are for the bench.
If you fit only the crowbar jumper, the crowbar fires at switch-on and
blows F1: FUSE LED on (check Q2 before the new fuse, TESTING.md). If you fit
only the regulator jumper, the output is right but the crowbar still trips
at 13.8 V, so it no longer protects a 9 V or 5 V load.

## Tabs (Keystone 1287-ST, 1/4" quick-connect)

| Tab | Where | What |
|---|---|---|
| J1, J2 AC IN | left edge, top | Transformer secondary |
| J3 EARTH | left edge, middle | Chassis / inlet earth (JP5 bonds it to 0 V) |
| J4, J6, J8 OUT1-3 + | right edge | After F2, F3, F4 |
| J5, J7, J9 0V | right edge, below each + | 0 V |

## LEDs

| LED | Colour | On when |
|---|---|---|
| OUT | green | the output is up (2 mA at 5 V, 7 mA at 12 V) |
| FUSE | red | F1 has blown: the crowbar fired (the output ran high) or the board drew too much. Find out why before you fit a new one |

## Ratings

- **Output:** 12 V, 9 V or 5 V, **3 A in total** across the three outputs.
- **Regulation:** about 1 % from no load to 3 A at U1; about 2 % at the
  tabs (F2-F4 and the tracks after the sense point drop 0.1-0.17 V).
- **Ripple:** under 5 mV (the LM338 rejects about 75 dB with C11).
- **Crowbar:** 13.8 V, 10.5 V or 6.25 V; when it fires, F1 blows.
- **Fuses:** F1 5 A main (a plain fuse, not an auto-reset breaker); F2-F4
  sized per load, 1-3 A.
- **Heat:** up to about 28 W in U1 at 3 A and high mains, about 31 W on
  order 1's Hammond 1182N15 (117 V primary): heatsink 0.7 C/W or better,
  mica + grease. In a hot enclosure, derate to 2 A. The board itself stays
  cool.
- **Height:** about 45-50 mm over C1 / C2.

## Series exceptions

- **No banks, no RS485, no Pico, no 12 V input tabs.** It's a supply, not a
  node. Same outline, holes and 1 oz copper as the rest of the series.
- **Two tall parts:** the 25 mm snap-in reservoirs.

## Before ordering

- Check the parts DESIGN.md section 8 still lists as "to check".
- First board: check that a 1287-ST tab drops into its holes, and that a
  25 mm snap-in capacitor's pins fit the 10 mm pitch.

Not yet built or tested.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| 2 x 10,000 uF 35 V snap-in | $8 |
| LM338T, BT152, TL431, BC327 | $7 |
| 4 x ATO holder + fuses | $6 |
| 9 x 1287-ST tabs | $6 |
| 5 Schottkys, 1N4001, 1N5401, capacitors, 15 resistors (8 at 1 %), 2 LEDs, headers | $5 |
| PCB (5 for $30) | $6 |
| **Board** | **about $38** |

**Off board:** 100-120 VA toroid (120 V, 15 V secondary) about $35-55, IEC
inlet with switch and fuse holder $8-12, 0.7 C/W heatsink about $20-35 (or
the enclosure wall), mica kit and receptacles about $8: about $70-110.

## Protection

Full table: DESIGN.md section 6.

| Fault | Protection | Result |
|---|---|---|
| An output shorted | F2-F4; U1's current limit and thermal shutdown | U1 limits the current and all three outputs sag until that output's fuse blows; then the other two come back |
| U1 fails short (input to output) | Crowbar (U2, Q1, Q2) and F1 | OUT steps up, Q2 shorts U1's input about 40 us later, D6 pulls OUT down and F1 blows: the loads see up to VRAW (about 20 V) for about 40 us |
| Something drives OUT high (a motor driver pumping back) | Crowbar | F1 blows; replace it once the cause is found. **Known limit:** a regenerating stepper or spindle driver can trip it: see DESIGN.md section 6 |
| A load drives OUT below 0 V | D9 | Clamped at about -0.5 V |
| U1's input shorted (the crowbar, or a fault) while C13 and the loads' capacitors are charged | D6 (OUT to VREG), D5 (ADJ to OUT) | They empty into the short through the diodes, not backwards through U1 |
| Transformer secondary shorted / bridge failed | Primary fuse T1.6A | The inlet fuse blows |
| Mains surge | Transformer, C1 / C2, LM338 | Passed on only as a slow rise, which U1 regulates out |
