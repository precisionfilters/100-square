# LEVEL16 design

A 16-probe conductive tank-level sensor (two banks of 8, up to 4 tanks) around a Raspberry Pi Pico, reporting
over RS485 (Modbus RTU) and USB. RS485 and the 5 V supply are the series'
shared circuits ([../DESIGN.md](../DESIGN.md)); this file covers the probe
measurement. The firmware (`firmware/main.c`) does what is described
here; its Modbus map is in
[../lib/firmware/REGISTERS.md](../lib/firmware/REGISTERS.md).

## Block diagram

```
GP27 ─[1k R3]─┬─||─ COM ──> J1 pins 1,3 and J2 pins 1,3 (every tank's bottom screw)
         COMC │ 1u C3
              └─ D1 / D2 BAT46 clamps to 3V3 / GND
probe 1-8  ─> J1 ─||─ PN ─[10k RN2]─ U2 74HC4051 ─ GP26 (ADC0)
probe 9-16 ─> J2 ─||─ PN ─[10k RN4]─ U3 74HC4051 ─ GP28 (ADC2)
                100n  └[100k RN1 / RN3]─ VMID 1.65 V (R1/R2 10k, C1 100u)
                                      S0-S2: GP13-GP15, both switches

J6/J7 pin 4 +12V_BUS ─[F80 PTC 0.25 A]─ D80 1N5822 ─ V+ ─ D81 ─ U5 5 V ─ Pico
                                               V+ ─[2k2 R90]─ D90 PWR (optional)
```

## Why conductive probes, and why AC

Water conducts; air doesn't. A probe at a given height and a common probe
that reaches the bottom form a switch that the liquid closes. Probes at
different heights give the level points; several tanks share the board,
each with its own common (its bottom screw).

**DC would destroy the probes.** A steady current through the liquid causes
electrolysis: one probe corrodes, the other plates, and the liquid gets
contaminated. So the probes only ever see **AC**:
- The common probe is driven through a capacitor (C3).
- Each level probe comes back through its own capacitor (C21-C28 on J1,
  C31-C38 on J2).

There is no DC path through the liquid, even if a firmware fault stops the
drive with GP27 held high.

## The measurement

1. **Drive.** GP27 toggles at about 1 kHz between 0 and 3.3 V. Through R3
   (1k, which limits current into a shorted cable) and C3, the common probe
   swings about 3.3 V peak to peak. C3 blocks DC, so only the swing is
   defined: nothing holds the commons at any DC level.
2. **The probe node.** Each level probe's node PNn is held at 1.65 V (VMID)
   through 100k (RN1). When liquid bridges the common probe and probe n, the
   liquid resistance Rl and the 100k (RN1 for J1, RN3 for J2) form a divider. The node then swings by
   about

       swing = 3.3 V x 100k / (100k + Rl)

   | Liquid between the probes | Rl (typical) | Swing |
   |---|---|---|
   | Dry (air) | far above 10M | about 0 V |
   | Grey or black water | 1-10k | 3.0-3.3 V |
   | Fresh water | 10-50k | 2.2-3.0 V |
   | RV antifreeze (propylene glycol) | 50-500k | 0.55-2.2 V |

   The node stays inside 0-3.3 V, centred on 1.65 V, so the ADC sees the whole
   swing.
3. **Selection.** RN2 / RN4 (10k per channel) connect each node to its
   bank's 74HC4051 analog switch, which also limits current from a probe
   fault. Three pins (S0-S2, shared) select one of eight inputs on both
   switches; U2's output goes to ADC0 (GP26), U3's to ADC2 (GP28), and the
   firmware converts both on each tick.
4. **Synchronous detection.** For the selected probe, the firmware samples the
   ADC just before each drive edge: once at the end of the high half, once at
   the end of the low half. Their difference is the swing, and the probe's
   DC level cancels out. Averaging many cycles rejects mains hum and RF
   pickup, because noise isn't locked to our 1 kHz.

### Values

- **100k bias (RN1)** sets the sensitivity range. A bigger value reads
  poorer conductors, but makes the node more sensitive to leakage and noise.
  100k covers water through antifreeze.
- **100n DC blocks (C21-C38)** with the 100k bias give a 16 Hz high-pass, far
  below the 1 kHz drive, so the full swing passes. **1u (C3)** on the common
  drives both banks' commons.
- **D1 / D2 (BAT46)** clamp COMC, the node between R3 and C3, to 3V3
  and GND. In use COMC stays between 0 and 3.3 V (it is GP27 less R3's
  drop), so they never conduct. They are there for a ground step: with
  12 V reversed (BOARD_SERIES 3b, N2) the board's GND moves by 14.6 V,
  and if a tank's liquid touches grounded metal, C3 passes that step to
  COMC. Without them it went through R3 into GP27's own protection
  diodes, about 11 mA for 1 ms. With them it goes into the rails, and R3
  lets well under 1 mA reach GP27.
- **The analog switch** runs on 3.3 V (74HC, not 4000-series), with VEE and
  enable tied to GND. Its on-resistance (about 100-200 ohm) is negligible
  next to the 10k.

## Two banks on one drive

Each bank is level8's (retired) circuit (100n DC block, 100k to VMID, 10k into a
74HC4051); the second bank adds U3 on ADC2 (GP28) and shares the select lines,
so a reading picks the same channel on both switches and converts each.

**One common drive for both banks.** GP27 -> 1k -> 1u feeds pins 1 / 3 of
both headers. With all 16 probes wet in low-resistance water, each probe
node loads the drive through about 100k: 16 in parallel is about 6k, so the
drive at the commons drops by 1k / 7k, about 14 %. C3 (1u) in series with
the sixteen 100n DC blocks also sags during each half cycle (about 4.5 ms
time constant), about 5 % more at 1 kHz: about 19 % in all, against about
3 % with one probe wet. So a probe's reading depends a little on how many
others are wet; the thresholds sit far below the wet swing, so the level
doesn't change. (C3 at 4.7u would cut the sag to about 1 %.) **VMID** carries
twice level8's load, so C1 is 100u (level8 47u).

**Tanks share a bank's common without cross-talk.** A probe reads wet only
when liquid joins it to a common screw; two tanks' liquids never touch. A
tank's common is its bottom screw on its own wire (isolated common: nothing
on chassis), so the inverter, charger and pump currents stay out.

**U2's channel order** differs from level8's: U2 lies on its side under RN2
with pins 9-16 toward it, and the order (probes 1-8 = Y5 Y3 Y7 Y0 Y1 Y6 Y2
Y4) lets the eight runs come straight down. U3 keeps level8's order. The
firmware keeps one table per switch.

## Firmware logic

- **Tanks.** Each probe belongs to tank 1-4 or none (a setting; default J1
  probes 1-4 tank 1, 5-8 tank 2, J2 probes 9-12 tank 3, 13-16 tank 4).
  Within a tank the lowest-numbered probe is the bottom one. A probe in no
  tank isn't sampled. The level of a tank is the number of its probes,
  from the bottom, that read wet without a gap.
- **Threshold per probe,** stored in flash and set over USB or Modbus. The
  USB port shows each probe's raw swing (`R?`), so you calibrate by reading
  the number dry and wet in the real liquid and setting the threshold in
  between. Hysteresis (wet above T, dry below 0.7 x T by default) stops
  chatter at the edge.
- **Slosh delay:** a probe must hold its new state for a settable time
  (default 2 s) before the reported level changes, so driving doesn't
  flicker the reading.
- **Probe-order check, per tank:** liquid can't be at a tank's third probe
  but not its first. A higher probe reading wet while a lower one in the
  same tank reads dry, for longer than the slosh delay, is a **probe fault**
  (a dirty, shorted or miswired probe).
- **States over Modbus / USB:** wet, changing (slosh delay running), fault
  and the tank levels (`S?`). No per-probe LEDs.
- **Known limit,** as any common-probe system: a broken common wire makes
  that tank read empty. All four tanks share one drive (GP27, R3, C3): a
  common wire shorted to ground, or a failed R3 / C3, makes **every** tank
  read empty, with no fault.

## Analog switch channel order

The probe nodes are wired to the 74HC4051s in the order that routed
cleanly, not Y0-Y7 in sequence. The firmware keeps one table per switch:

| Probe | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| U2 input | Y5 | Y3 | Y7 | Y0 | Y1 | Y6 | Y2 | Y4 |

| Probe | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 16 |
|---|---|---|---|---|---|---|---|---|
| U3 input | Y4 | Y6 | Y7 | Y5 | Y3 | Y0 | Y1 | Y2 |

## Installing probes

- **Stainless steel** (316) rods or bolts, insulated from the tank and the
  chassis.
- **The common probe reaches the tank bottom**; level probes stop at their
  trip heights.
- **Keep probes clear of the walls** if the tank is metal, so the liquid
  path is probe to probe, not through the tank.
- **One multi-core cable per tank** (common + its level probes, e.g.
  4-core for 3 levels), twisted or shielded, from the tank to J1 or J2, is fine for
  several metres.
- **Tanks sharing a bank share the drive,** which is fine: a probe reads wet
  only when liquid joins it to its own tank's common, and two tanks' liquids
  never touch. Each common is the tank's bottom screw on its own wire
  (isolated common: nothing on chassis), so the inverter, charger and pump
  currents stay out. Every probe and bottom screw must read open to chassis. For long runs, a lower drive frequency (a firmware setting)
  reduces the cable's capacitive coupling, which otherwise looks like a
  "slightly wet" reading.

## 12 V current and the bus feed

Only the Pico, the two analog switches, the transceiver and the power LED
(4.4 mA, if fitted): under 0.1 A from 12 V. The 12 V comes from pin 4 of the bus connectors J6 / J7
(no tabs) through F80 (MF-R025, 0.25 A hold, 0.16 A at 60 C) and D80
(1N5822) to V+. The bus cable is fused once at its start (3 A, the XH
contacts' rating), too big to protect a board; F80 trips on an overload here
and leaves the rest of the chain running (a hard short can blow the chain's
fuse too). The bus connector itself is described in
[../fresh2/DESIGN.md](../fresh2/DESIGN.md).
