# AC2 design notes

## 1. Isolation (the part that matters)

The board has two worlds:

- **Mains side** (bottom left, inside the white outline): J1 L1, J2 N, J3 L2,
  the voltage dividers and the high side of U2 / U3. Its reference is neutral.
- **Low-voltage side** (everything else): Pico, ADC, CT inputs, RS485, 12 V.
  Its reference is GND = the 12 V negative, shared with every other board and
  with a laptop on USB.

Neutral is not ground in an RV (they are bonded at the pedestal, not in the
coach), it can sit several volts off, and with an open neutral it can be near
120 V. So nothing on the low-voltage side may connect to the mains side.
Only the two AMC3330 isolated amplifiers cross:

| | |
|---|---|
| AMC3330 | Reinforced isolation (DIN EN IEC 60747-17), VIOWM 1200 V rms, VIOTM 6000 V pk, 4250 V rms for 1 min (UL1577), 8 mm package creepage and clearance |
| Land pattern | TI's "HV / isolation option" (DWE0016A): pad rows 9.75 mm apart, 8.1 mm between them (`lib/make_dwe16_footprint.py`) |
| Slot | 9.8 x 1.0 mm routed slot under each package, between the pad rows |
| Board | Mains copper only inside `MAINS_BOX`; low-voltage copper (tracks, vias, GND pour) only outside `LV_KEEPOUT`, which is the mains box grown by 6 mm. A rule area keeps the GND pour out. `build_ac2.py` checks every pad, track, via and pour after the build and fails if anything is inside the wrong area |
| HV nets | L1, L1A, L2, L2A route with 1.5 mm extra clearance to every other mains net |
| Standoff | The M3 standoff at the bottom left is more than 6 mm from mains copper |

6 mm on the board is well above what IEC 62368-1 asks for reinforced
insulation at 150 V rms working voltage (pollution degree 2); the AMC3330
itself is rated far higher. The CT inputs are isolated by the CTs.

The mains side draws only the divider current (about 50 µA per leg). Its
supply comes from the AMC3330's own isolated DC/DC converter, so there's no
mains power supply on the board. No on-board fuse: a TR5-style fuse's 35 A
breaking capacity is not enough for a 50 A service's fault current, and the
only mains current on the board passes through 2.2 MOhm. The fuses go at
the panel end of the taps, where they also protect the wire.

## 2. Voltage measurement

```
L1 ── R1 1.1M ── R2 1.1M ──┬── VS1 ── U2 INP     U2 (AMC3330, gain 2)
                           R3 10k   C1 1n         OUTP, OUTN ── U6 CH0, CH1
N  ────────────────────────┴──────── U2 INN, HGND
```

- Ratio (2 x 1.1M + 10k) / 10k = 221. 120 V rms = 170 V peak -> 0.77 V at
  INP; linear range ±1 V = 156 V rms; clips at ±1.25 V = 195 V rms.
- R1, R2: high-voltage axial resistors (e.g. Vishay VR25, 1.6 kV each),
  7.62 mm pitch, laid **end to end in one row** with the L1 (L2) end
  outermost, so a surge spreads over two parts. No low-voltage pad sits
  beside an L or L-A pad: measured on the board, L1 / L2 copper is at least
  5.5 mm from every other net (more than 8 mm from VS1 / VS2), and the
  mid-point L1A / L2A at least 4.4 mm. (An earlier, folded layout put the
  L1 end 2 mm from VS1, so a flashover there would have skipped both
  resistors.) R3 / R13 stand upright between the two capacitor rows.
- R3: 10k 0.1 % (sets the gain). C1 1 nF C0G: input filter (16 kHz with R3),
  as TI recommends.
- Decoupling exactly as TI SBASA34B section 7.4: 1 u + 1 n on DCDC_OUT /
  HLDO_IN, 100 n + 1 n on HLDO_OUT (all to N); 100 n on DCDC_IN / LDO_OUT,
  1 n + 1 u on VDD (to GND). Through-hole disc capacitors (2.5 mm pitch)
  right at the pins (series rule: through-hole wherever a part comes in it).
  The high-side row stands with the bodies' thickness along it, so it is
  spaced for real leaded MLCCs (2026-12-06): 3.16 mm beside the 1 u (KEMET
  C320 size, 3.18 mm thick), 2.84 mm between the others (C315 size,
  2.54 mm). That makes the high-side 100 n a C315 part too; the BOM says
  which. R13 moved 0.4 mm left to make room.
- Outputs: OUTP and OUTN each swing ±(Vin) around 1.44 V (0.2-2.7 V at
  clipping), straight into MCP3208 CH0/CH1 (CH2/CH3 for L2). The firmware
  subtracts them: line V = (codeP - codeN) x 2.5 / 4096 / 2 x 221.
- With the 2.5 V reference, OUTP reaches the top of the ADC range (2.5 V)
  at about 166 V rms, just past the AMC3330's linear range (156 V rms):
  readings above that are flagged over-voltage, not trusted.
- Loss of the high side (DC/DC fault): DIAG goes low (GP6 / GP7) and the
  outputs go to negative full scale; the firmware reports 0 V and a fault.

## 3. Current measurement

```
CT tip ── R21 10k ──┬── ICT1 ── U6 CH4
                    R22 15k ── VMID ── CT sleeve
                   C21 10n ── GND
```

- The CT's own burden gives 1 V rms at its rating. The 10k / 15k divider
  scales by 1.5 / 2.5: 70 A rms = 1.98 V peak at the CT = 1.19 V peak at
  the ADC, inside 0-2.5 V around VMID = 1.25 V.
- The CT floats: its current loops through R21, R22 and back to the sleeve,
  so no signal current flows in VMID. VMID (R25 / R26 22k + C23 10 u) only
  has to hold DC; the firmware removes the mean anyway.
- C21 10 nF: anti-alias and charge reservoir for the ADC's sample cap
  (6k source, 60 µs, 1.3° at 60 Hz; the firmware takes the 60 µs out as a
  fixed time, `CT_LAG_US`, before the phase trims).
- **Board off, CT live:** the CT still drives up to about 2 V peak, but
  VMID and the ADC's supply are at 0 V, so the negative half-cycles pull the
  MCP3208 input below GND. Through 10k / 15k that is under 0.1 mA into its
  protection diode (1k / 1k5 allowed about 1 mA). The CT's own burden
  resistor carries its current, so an unplugged or unpowered board never
  leaves a CT open-circuit.
- I = (Vadc - mean) x 2.5 / 1.5 x rating (A per volt, holding 4 / 5).

## 4. ADC and reference

- U6 MCP3208, 12-bit, DIP-16 in a socket, SPI1 (GP26 SCK, GP27 MOSI, GP28
  MISO, GP22 CS) at 1 MHz; about 4.5 kHz per channel (75 samples per cycle).
- VREF: U7 LM4040AIZ-2.5 (0.1 %, TO-92; the LM4040 comes in TO-92 only at
  2.5 / 4.1 / 5 / 10 V) fed from VSYS through 3k3 (0.5-0.8 mA, works on USB
  power alone). 1 LSB = 0.61 mV = 0.07 V on the line, 0.05 A on a 50 A CT.
- CH6: V+ through 47k / 10k (x 5.7) for the 12 V supply; CH7: GND (an "ADC
  answering" check).
- Conversions are sequential, about 30 µs apart; the firmware time-stamps
  each one and interpolates so V and I line up for power and power factor.

## 5. Everything else

- LEDs L1, L2, FAULT on GP10-12 (1k, about 1.3 mA). Power LED D90 (silk
  "PWR", optional fit) with R90 2k2 from V+, about 4.4 mA: on when 12 V
  reaches the board, not from USB alone.
- AMC3330 DIAG to GP6 / GP7 with 10k pull-ups.
- Supply: 12 V from pin 4 of the 4-pin bus connectors J6 / J7 (no tabs),
  through F80 (MF-R040 PTC, 0.40 A hold) and D80 1N5822 to V+, then the
  R-78E5.0-0.5 switcher; the two AMC3330s draw up to 82 mA from 3.3 V.
  12 V draw about 60 mA; silk says 0.15 A max. The bus cable is fused once
  at its start (3 A); F80 (0.25 A at 60 C) trips on an overload on this
  board and the rest of the chain keeps running.
- RS485: shared block; U4 takes the plug-in RS485 module, which carries the
  transceiver, its pull-up / pull-down and the TERM and BIAS jumpers.

## 6. Layout notes

- Mains section bottom left: tabs on the bottom edge (12 V tab spacing and
  finger room), dividers above them, AMC3330s across the boundary at y = 66.
- Under each AMC3330 body a 1 mm strip on each side carries N (mains side)
  and LDO_OUT to DCDC_IN (low side); everything else fans out between the
  decoupling caps.
- CT inputs on the right edge: JST-XH 3-pin, the same family and
  orientation as the 4-pin bus connectors (1 = CT tip, 2 = sleeve to VMID, 3 = GND for a
  shield). Cut the CT's 3.5 mm plug off and crimp an XHP-3 housing, tip
  wire to pin 1 (the tip/sleeve order sets the sign of the power reading).
  ADC between them and the Pico.
- Known ERC items: the Pico's GND/AGND quirk, and the AMC3330 symbol's
  high-side ground pins (both isolators share N on purpose).
