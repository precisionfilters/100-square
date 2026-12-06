# LPS1 design notes (laid out 2026-12-06)

A linear supply for the CNC machine's 12 V loads: a 120 V toroidal
transformer off the board, then a bridge, 20,000 uF and an LM338 on it. It
gives 12 V, 9 V or 5 V (two jumper pairs) at up to 3 A, split into three
fused outputs. It replaces the machine's three cheap switch-mode supplies,
whose separate 0 V returns made ground loops. One transformer gives one 0 V,
bonded to earth at one point (JP5). 99.5 x 99.5 mm series outline and holes
(`../BOARD_SERIES.md` section 1). No Pico, no banks, no RS485.

**No mains on the board.** The IEC inlet, switch, primary fuse and
transformer sit on the chassis. The board carries only the secondary's AC
(under 25 V peak), so it needs no mains creepage rules.

## 1. What it does

- **Isolated:** the transformer is the isolation barrier, and the board's
  0 V floats until JP5 ties it to earth.
- **Quiet:** nothing switches. Ripple at the output is under a millivolt in
  theory (section 3); the board adds no high-frequency noise at all.
- **Three outputs**, each with its own ATO fuse (F2-F4), so a short on one
  load's wiring takes out only that fuse. They share the regulator's 3 A.
- **Fails safe:** a crowbar blows F1 if the output ever runs above its
  setting (a failed LM338 is the usual cause), so the loads don't see the
  raw 20 V.

## 2. Block diagram

```
          J1 ─┐                      F1 5A          U1 LM338T              F2 ── J4 OUT1 +
  15 VAC      ├─ D1-D4 ── VRAW ──┬── ATO ── VREG ──┬─ IN   OUT ── OUT ──┬── F3 ── J6 OUT2 +
          J2 ─┘   SB560   C1 C2  │          (D8 red │      ADJ           │   F4 ── J8 OUT3 +
                         2x10mF  R43        across  │       │  R11 120   │
                                 4k7        F1)     │      ADJ─┴─ R12-R14 ── 0V   (JP1 / JP3)
                                                    │                    │
                                       Q2 BT151 ────┘   crowbar sense ───┘
                                       (SCR to 0 V)  <- Q1 <- U2 TL431 <- R31-R34 (JP2 / JP4)

  0 V ── J5 J7 J9 ── JP5 ── J3 EARTH (fit JP5 on one supply in the machine only)
```

## 3. How it works

### Rectifier and reservoir (D1-D4, C1, C2, R43)

A full-wave bridge of four **SB560** Schottkys (5 A, 60 V, 150 A surge) in
DO-201AD, standing. A Schottky drops about 0.5 V at these currents against
1 V for a silicon bridge, which saves 3 W and buys headroom. The 150 A surge
rating covers the first charge of the empty reservoir through a 100 VA toroid,
whose secondary has only about 0.1-0.2 ohm.

Two 10,000 uF 35 V snap-ins in parallel. Ripple at 3 A:
`3 A / (2 x 60 Hz x 20,000 uF) = 1.25 V peak to peak`.

Headroom, 12 V out on a 15 VAC secondary at 3 A:

| Mains | Secondary peak | Less the bridge (2 x 0.55 V) | Ripple trough | U1 needs (11.9 V + about 2.5 V dropout) | Margin |
|---|---|---|---|---|---|
| 120 V | 21.2 V | 20.1 V | 18.9 V | 14.4 V | 4.5 V |
| 108 V (-10 %) | 19.1 V | 18.0 V | 16.7 V | 14.4 V | 2.3 V |

At no load and +10 % mains the toroid's own regulation adds about 5-8 %, so
VRAW can reach about 25 V: inside the capacitors' 35 V and the LM338's 40 V
input-to-output limit.

R43 (4k7) empties C1 + C2 in a few minutes once the mains is off, even with
F1 blown. They hold about 4 J at 20 V: not dangerous, but a screwdriver
across them makes a spark.

### Regulator and voltage setting (U1, R11-R14, JP1, JP3)

LM338T: the LM317's 5 A big brother, same pinout (1 ADJ, 2 OUT and the tab,
3 IN).

`Vout = 1.25 V x (1 + R2 / R11)`, with R11 = 120 ohm and R2 = R12 + R13 + R14
less whatever the jumper shorts:

| Setting | Jumper | R2 | Vout |
|---|---|---|---|
| 12 V | none | 360 + 390 + 270 = 1020 ohm | 11.88 V |
| 9 V | JP1 shorts R14 | 360 + 390 = 750 ohm | 9.06 V |
| 5 V | JP3 shorts R13 + R14 | 360 ohm | 5.00 V |

- The LM338's ADJ current (about 50 uA) through R2 adds about 0.05 V at
  12 V.
- Tolerance: the reference is 1.25 V typical, about +-4 % at the datasheet's
  limits, so 12 V is 11.4-12.4 V worst case and usually within 1 %. Use 1 %
  resistors; they add little to that.
- R11 at 120 ohm draws 10.4 mA, well over the LM338's minimum load, so the
  output holds its voltage with nothing connected.
- **No jumper = 12 V, the highest setting.** A shunt that falls out can only
  raise the voltage to 12 V, which the crowbar allows. Lowering the voltage
  needs a jumper fitted.
- R11 sits at U1's pins and goes straight to the OUT pin, so the load
  current through the copper doesn't shift the reference.
- **C11** 10 uF on ADJ lifts ripple rejection to about 75 dB: the 1.25 V of
  ripple becomes well under 1 mV.
- **C12** 100 nF at U1's input, **C13** 470 uF and **C14** 100 nF at the
  output keep it stable with long load wires.
- **D6** (OUT to VREG) and **D5** (ADJ to OUT) are the datasheet's
  protection diodes. If the input is shorted (by the crowbar, or a fault),
  C13 and the loads' own capacitors empty through D6 rather than backwards
  through U1, and C11 empties through D5.
- **D9** (1N5822, OUT to 0 V, reversed) holds OUT above -0.5 V if an
  inductive load or another supply ever drags it negative.

### Crowbar (U2, Q1, Q2, R31-R38, JP2, JP4)

A TL431 watches OUT through R31-R34. When OUT passes the trip point, the
TL431 conducts. It pulls Q1's base down through R36, and Q1 drives the SCR's
gate through R37. The SCR (Q2, BT151) shorts **U1's input** (VREG) to 0 V.
C1 + C2 and the transformer then blow F1 within milliseconds, and D6 pulls
OUT down with VREG.

`Trip = 2.495 V x (1 + Rtop / 2k00)`:

| Setting | Jumper | Rtop | Trip | Highest normal output |
|---|---|---|---|---|
| 12 V | none | 2k67 + 3k40 + 3k01 = 9k08 | 13.8 V | 12.4 V |
| 9 V | JP2 shorts R31 | 3k40 + 3k01 = 6k41 | 10.5 V | 9.4 V |
| 5 V | JP4 shorts R31 + R32 | 3k01 | 6.25 V | 5.2 V |

- C31 (100 nF) with the divider's 1.6k gives a 0.16 ms time constant, so
  noise spikes and switch-on steps don't trip it.
- R35 holds Q1 off. The TL431 passes nothing below its threshold, so the
  crowbar draws only the divider's 1.1 mA.
- When it fires, about (OUT - 1 V) / 100 ohm reaches the gate: 50-130 mA
  against the BT151's 15 mA maximum trigger current. R38 holds the gate
  down otherwise, so dV/dt and noise can't fire it.
- **Why across U1's input and not across OUT:** with the SCR on OUT, a
  healthy LM338 would hold its current limit (3-5 A) into the SCR until its
  thermal shutdown stepped in. That is up to 80 W in U1 and about 5 W in an
  SCR with no heatsink, and F1 might never blow. Across the input, every trip
  ends the same way: F1 blows, the FUSE LED lights, everything else stays
  cool. The SCR carries the reservoir's discharge only until F1 opens. Its
  surge rating (about 100 A, 10 ms) is far above that pulse, which F1's
  let-through limits (check the two I2t ratings against each other at BOM
  time).

### LEDs

- **OUT** (green, D7, R41 1k5 from OUT): 2 mA at 5 V, 6.7 mA at 12 V.
- **FUSE** (red, D8, R42 4k7 across F1): dark while F1 is whole (no voltage
  across it). Once F1 opens, about 4 mA flows from VRAW through the LED into
  VREG and on through U1. With no load on the outputs, that trickle can lift
  OUT to about 3 V and the OUT LED glows faintly; with any load, OUT stays
  near 0 V.

## 4. Transformer and mains (off the board)

| Output | Secondary | VA | Notes |
|---|---|---|---|
| 12 V | 15 VAC | 100-120 VA | As designed: 2.3 V of headroom at -10 % mains |
| 9 V | 12 VAC | 80-100 VA | VRAW about 16 V: U1 makes about 20 W at 3 A |
| 5 V | 9 VAC | 60-80 VA | VRAW about 11.5 V: U1 makes about 19 W at 3 A |
| 5 V or 9 V on the 15 VAC transformer | 15 VAC | as above | Works, but U1 makes more heat: about 1.4 A at 5 V, 2.2 A at 9 V for the same 28 W |

- **VA:** a capacitor-input rectifier draws its current in short peaks, so
  the secondary's RMS current is about 1.6-1.8 times the DC: about 5 A at
  3 A out, 75 VA at 15 V. 100 VA gives margin, and the secondary must be
  rated 5 A or more.
- **Toroid with an electrostatic shield** (a foil between the windings,
  brought out on a lead that goes to earth): keeps mains-borne noise from
  coupling through the windings' capacitance. An ordinary toroid works too.
- **Dual-secondary toroids** (2 x 15 V) are common: put the two windings in
  parallel. Check the phasing first: in series they should read 30 V, not
  0 V.
- **Order 1's transformer: Hammond 1182N15** (120 VA, 15 V at 8 A with the
  secondaries in parallel). Its primaries are 117 V, so on 120 V mains
  everything runs about 3 % high: VRAW about 0.6 V more, and U1 up to about
  31 W at 3 A and high mains (Tj about 108 C at 40 C ambient, still inside
  125 C). The headroom at low mains improves by the same amount.
- **Primary:** IEC C14 inlet with a switch and a 5 x 20 mm fuse holder,
  **T1.6A slow-blow** for 100-120 VA at 120 V. A toroid's switch-on surge can
  blow a fast fuse, and occasionally a slow one. If it does, add a
  soft-start NTC (about 5 ohm, 3 A) in series with the primary rather than
  raising the fuse.
- **Earth:** the inlet's earth pin goes to the chassis, and the chassis to
  J3. JP5 bonds 0 V to earth here. **Fit JP5 on one device only**: the CNC
  controller, the motor drivers and the PC must not bond their 0 V to earth
  as well, or the loop is back. The controller's USB to the PC is the other
  usual loop: a USB isolator breaks it.

## 5. Copper and current

- AC1, AC2, VRAW and the main GND path (bridge, C1, C2, the 0 V tabs) are
  **2.5 mm tracks**. VREG, OUT and the three outputs are 2.0 mm. All of it
  runs on 1 oz copper, with GND pours on both layers as well.
- The heaviest current is the AC side's charging peaks, about 5 A RMS. A
  2.5 mm track carries that with a rise of about 15 C, and these runs are
  short: J1 / J2 to the bridge is 10-15 mm. The 3 A DC paths rise under
  10 C.
- Every high-current pad (tabs, fuse holders, bridge, C1, C2, Q2) ties solid
  into the pours, with no thermal spokes.
- Small parts hang off the power nets on 0.5 mm tracks, routed from one
  point: the divider (R11) from U1's OUT pin, the crowbar from OUT, and the
  LEDs.

## 6. Protection

| Fault | What happens |
|---|---|
| One output shorted | U1 current-limits (about 5 A, less at high input-output voltage) and all three outputs sag until that output's fuse blows, then the other two recover. Size F2-F4 to their loads (1-3 A), never above 3 A |
| All outputs overloaded together | U1's current limit, then its thermal shutdown. F1 (5 A) normally holds |
| U1 fails short | OUT rises to VRAW. The crowbar fires at 13.8 V (or 10.5 / 6.25 V), F1 blows, the FUSE LED lights. The loads see about 14 V for well under a millisecond |
| A load drives OUT high (a motor or spindle driver pumping energy back on deceleration) | U1 can't sink current, so OUT rises. Up to the trip point nothing happens; past it the crowbar blows F1. **Known limit.** If it happens, give the driver its own bulk capacitor at its supply input (1000-4700 uF, 25 V or more), so the pumped-back energy lands there |
| A load drags OUT below 0 V | D9 clamps it at about -0.5 V |
| U1's input shorted, outputs charged | D6 and D5 carry the outputs' and C11's charge round U1 |
| Wrong jumper pair (crowbar set below the regulator) | The crowbar fires at switch-on and blows F1. Nothing else is harmed: re-jumper and fit a new 5 A fuse |
| Transformer or bridge short | The primary's T1.6A fuse blows |
| AC tabs swapped | No effect (AC has no polarity) |
| 12 V or a battery wired to the OUT tabs, mains off | It back-feeds through D6 into VREG, F1 and C1 / C2, charging them (the first rush is limited by the source; a 1N4001 takes a 30 A surge). Avoid: the board is a supply, not a load |
| Mains surge | The transformer's leakage inductance, C1 / C2 and the LM338's line rejection absorb it. A spike can't reach the loads faster than the crowbar's 0.16 ms |

## 7. Heat

| Part | Loss | Cooling | Result |
|---|---|---|---|
| U1 at 12 V, 3 A | about 22 W at 120 V mains, 28 W at 132 V | Heatsink about 1 C/W, insulating pad (about 0.5 C/W), junction to case about 0.7 C/W (datasheet: to check) | Tj about 40 + 28 x 2.2 = 102 C at 40 C ambient (125 C limit) |
| D1-D4 (SB560) | about 0.8 W each | Their leads and the 2.5 mm tracks | Warm, under 80 C |
| C1, C2 | ripple about 3 A RMS each | Inside a 105 C part's rating | Lifetime many years if kept under 50 C: keep them away from the heatsink |
| R43, R41, R42 | 0.1 W or less | | |

A heatsink of about 1 C/W is a finned extrusion around 100 mm x 60 mm, or
the machine's aluminium case if the board mounts against it. At 1 A or so
the output needs far less: about 3 C/W.

## 8. Parts and lifecycle (CHECKLIST 4a)

| Ref | Part | Status |
|---|---|---|
| U1 | TI LM338T/NOPB, TO-220 | Active: datasheet revised May 2025 |
| **Still to check at BOM time** | SB560 (and its surge rating), BT151-650R (I2t against a 5 A ATO's let-through), TL431ACLP pin order, BC327-25, 1N5822, 1N4001, the 10,000 uF 35 V snap-ins (25 mm, 10 mm pitch, 3 A ripple), 470 uF 25 V, 10 uF 25 V, LEDs, 1287-ST, 178.6165 holders, the toroid, the inlet | |

## 9. Layout

- 53 parts on the series outline, all through-hole. Built by
  `build_lps1.py` with the series router; DRC clean, connector room clean.
- **Left edge:** AC IN tabs (J1, J2) beside the bridge, EARTH (J3) and JP5
  below them. **Right edge:** the three outputs, each + above its 0 V, with
  their fuses (F2-F4) standing just inside. **Bottom:** C1 and C2. **Top
  edge:** U1, its tab toward the edge for the heatsink, with F1 to its left
  and its small parts (R11, D5, D6, C11-C13) right under it.
- **Middle:** the voltage jumpers, with the regulator pair (JP3 / JP1)
  beside the crowbar pair (JP4 / JP2) in rows labelled 5V and 9V. Below
  them sit the crowbar parts and Q2.
- The voltage table is on the front silk; the math, the transformer table
  and the heatsink note are on the back, under C1 / C2.
- Power nets are routed in two passes: wide between the pads that carry the
  current, then 0.5 mm to the small parts. Stitching vias stay out of the
  silk notes (`STITCH_KEEPOUT`).

## 10. Choices

- **Linear, not switch-mode:** chosen for quiet and simplicity, and because
  the parts are easy to get and easy to repair. The cost is heat (section
  7) and the transformer's weight.
- **LM338 rather than LM317 + pass transistors:** one part, current limit
  and thermal shutdown built in, 5 A rating for 3 A use.
- **Schottky bridge rather than a GBU-style block:** about 3 W less heat
  and no heatsink, with the same 150 A surge class.
- **Crowbar across the regulator's input** (section 3): every trip ends with
  F1 blown, nothing hot.
- **ATO blade fuses:** the series already uses the 178.6165 holder (tow7,
  psu1), and the blades are cheap and easy to find.
- **12 V with no jumpers:** the failure modes of a missing shunt are a
  higher voltage that the crowbar still covers, never a lower one that
  confuses a load.
