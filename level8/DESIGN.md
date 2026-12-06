# LEVEL8 design

An 8-probe conductive tank-level sensor around a Raspberry Pi Pico, reporting
over RS485 (Modbus RTU) and USB. RS485 and the 5 V supply are the series'
shared circuits ([../DESIGN.md](../DESIGN.md)); this file covers the probe
measurement. The firmware (`firmware/main.c`) does what is described
here; its Modbus map is in
[../lib/firmware/REGISTERS.md](../lib/firmware/REGISTERS.md).

## Block diagram

```
GP27 ──[1k R3]──||── COM ──> J1 pins 1,3 ──> common probe (reaches the tank bottom)
                1u C3                                     │ liquid
                                                          ▼
level probe n ──> J1 pin 2n+3 ──||── PNn ──[10k RN2]── 74HC4051 ── ADC0 (GP26)
                               100n C1n  │                ▲ S0-S2 from GP13-GP15
                                      [100k RN1]
                                         │
                       VMID 1.65 V (R1/R2 10k divider + C1 47u)
J6/J7 pin 4 +12V_BUS ─[F80 PTC 0.25 A]─ D80 1N5822 ─ V+ ─ D81 ─ U5 5 V ─ Pico
V+ ─[2k2 R90]─ D90 PWR (optional)        GP2-GP9: free (no LEDs)
```

## Why conductive probes, and why AC

Water conducts; air doesn't. A probe at a given height and a common probe
that reaches the bottom form a switch that the liquid closes. Eight probes at
different heights give eight level points.

**DC would destroy the probes.** A steady current through the liquid causes
electrolysis: one probe corrodes, the other plates, and the liquid gets
contaminated. So the probes only ever see **AC**:
- The common probe is driven through a capacitor (C3).
- Each level probe comes back through its own capacitor (C11-C18).

There is no DC path through the liquid, even if a firmware fault stops the
drive with GP27 held high.

## The measurement

1. **Drive.** GP27 toggles at about 1 kHz between 0 and 3.3 V. Through R3
   (1k, which limits current into a shorted cable) and C3, the common probe
   swings about 3.3 V peak to peak around 0 V.
2. **The probe node.** Each level probe's node PNn is held at 1.65 V (VMID)
   through 100k (RN1). When liquid bridges the common probe and probe n, the
   liquid resistance Rl and the 100k form a divider. The node then swings by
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
3. **Selection.** RN2 (10k per channel) connects each node to the 74HC4051
   analog switch, which also limits current from a probe fault. Three pins
   (S0-S2) select one of eight inputs, and the switch output goes to the
   Pico's ADC0.
4. **Synchronous detection.** For the selected probe, the firmware samples the
   ADC just before each drive edge: once at the end of the high half, once at
   the end of the low half. Their difference is the swing, and the probe's
   DC level cancels out. Averaging many cycles rejects mains hum and RF
   pickup, because noise isn't locked to our 1 kHz.

### Values

- **100k bias (RN1)** sets the sensitivity range. A bigger value reads
  poorer conductors, but makes the node more sensitive to leakage and noise.
  100k covers water through antifreeze.
- **100n DC blocks (C1n)** with the 100k bias give a 16 Hz high-pass, far
  below the 1 kHz drive, so the full swing passes. **1u (C3)** on the common
  probe drives all eight probes in parallel (worst case about 12.5k) with a
  13 Hz corner.
- **The analog switch** runs on 3.3 V (74HC, not 4000-series), with VEE and
  enable tied to GND. Its on-resistance (about 100-200 ohm) is negligible
  next to the 10k.

## Firmware logic (to be written)

- **Threshold per probe,** stored in flash and set over USB or Modbus. The
  USB port shows each channel's raw swing, so you calibrate by reading the
  number dry and wet in the real liquid and setting the threshold in between.
  Hysteresis (for example, wet above T, dry below 0.7 x T) stops chatter at
  the edge.
- **Slosh delay:** a probe must hold its new state for a settable time (for
  example, 2 s) before the reported level changes, so driving doesn't flicker
  the reading.
- **Probe-order check:** liquid can't be at probe 5 but not at probe 3. A
  higher probe reading wet while a lower one reads dry, for longer than the
  slosh delay, is reported as a **probe fault** (a dirty, shorted or
  miswired probe).
- **States over Modbus / USB:** wet, changing (slosh delay running) and
  fault per probe are read over Modbus or USB (`S?`). The board has no
  per-probe LEDs (removed 2026-12-06; GP2-GP9 are free). The firmware still
  drives its old LED pins, which is harmless with nothing on them.

## Analog switch channel order

The probe nodes are wired to the 74HC4051 in the order that routed cleanly,
not Y0-Y7 in sequence. The firmware uses this table:

| Probe | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| 74HC4051 input | Y4 | Y6 | Y7 | Y5 | Y3 | Y0 | Y1 | Y2 |

## Installing probes

- **Stainless steel** (316) rods or bolts, insulated from the tank and the
  chassis.
- **The common probe reaches the tank bottom**; level probes stop at their
  trip heights.
- **Keep probes clear of the walls** if the tank is metal, so the liquid
  path is probe to probe, not through the tank.
- **Twisted or shielded multi-core cable** from the tank to J1 is fine for
  several metres. For long runs, a lower drive frequency (a firmware setting)
  reduces the cable's capacitive coupling, which otherwise looks like a
  "slightly wet" reading.

## 12 V current and the bus feed

Only the Pico, the transceiver and the power LED (4.4 mA, if fitted): under
0.1 A from 12 V. The 12 V comes from pin 4 of the bus connectors J6 / J7
(no tabs) through F80 (MF-R025, 0.25 A hold, 0.16 A at 60 C) and D80
(1N5822) to V+. The bus cable is fused once at its start (3 A, the XH
contacts' rating), too big to protect a board; F80 trips on an overload here
and leaves the rest of the chain running (a hard short can blow the chain's
fuse too). The bus connector itself is described in
[../tank5/DESIGN.md](../tank5/DESIGN.md) (the first board with it).
