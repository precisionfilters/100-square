# OHM1 design

One-channel resistance meter, 2-wire or 4-wire, 0 Ω to about 100 MΩ, with a
short-circuit buzzer (threshold set over Modbus), OPEN / SHORT / LIVE / 4W
lights, and the measuring side isolated from the RV's ground. Board type 8.
The Pico, RS485 port, the 12 V feed from the bus connector and the 5 V
supply are the series block (`../lib/pico_rs485_block.py`).

**Status: laid out (2026-12-04), not built.** Circuit checked against the
datasheets (2026-12-03); layout notes under "Layout" at the end.

## Block diagram

```
 PICO SIDE (board GND)                  │ 3 mm gap │  ISOLATED SIDE (AGND, floats)
                                        │          │
 bus 12V ─ F80 ─ D80 ─ V+ ─ R-78E ─ 5V ───► NME0509 ─► 9 V (1k preload) ┬─ LP2950-50 ─► AVDD 5.0 V (+1N4734A 5V6 clamp)
                                        │          │                    └─ LP2950-33 ─► DVDD 3.3 V
 Pico GP10 SCK  ─────────────────────────► ISO7741 ─► SCLK ┐
 Pico GP11 MOSI ─────────────────────────►  A,B,C  ─► DIN  │  ADS1220 ─ AIN0 ← S+ (10k)
 Pico GP9 CS    ─────────────────────────►         ─► CS   │  24-bit  ─ AIN1 ← S- (10k)
 Pico GP8 MISO  ◄─────────────────────────  D      ◄─ DOUT/DRDY       ─ AIN2 ← buffer of FP (10k)
                                        │          │                  ─ AIN3 → IDAC1 → 100R → FP → F+
 GP2-5 ─ TBD62003A ─ reed coils K1-K4 ═══╪══ contacts                  ─ REFP0 = RT ← FM ← F-;  Rref 1k50 RT → AGND
 GP6 PWM ─ TBD62003A ─ buzzer            │  K1 S+↔F+, K2 S-↔F- (2-wire, each through 2k2)
 GP19-22 ─ LEDs                          │  K4 AVDD → 9M1 → 1M00 → FP (divider on); K3 shorts the 9M1
 GP16/17/18 RS485 (series block)         │  MCP6022 follower of FP: ADC buffer and guard driver
```

The isolation is functional: it keeps the measurement off the RV's ground so
something bonded to the chassis can be measured without a ground loop, and
lets the board survive a live circuit on its terminals. It is **not** a
safety barrier: the terminals are rated 30 V DC, never mains.

## How it measures

Three ways, chosen automatically (or fixed by Modbus):

### 1. Low range: current source, 0 to 1.5 kΩ (2-wire or 4-wire)

```
AVDD ─ ADS1220 IDAC1 (1.0 mA, out of AIN3)
        └─ 100R ─ FP ─ 330R 2W ─ F+ jack ══ DUT ══ F- jack ─ 330R 2W ─ FM ─ 100R ─ RT ─ Rref 1k50 0.1 % ─ AGND
                            │ K1 ─ 2k2 ─ S+ jack     S- jack ─ 2k2 ─ K2 │           │                  │
                            S+ jack ─ 10k ─ AIN0     S- jack ─ 10k ─ AIN1          REFP0            REFN0
```

- **Ratiometric.** The same 1.0 mA flows through the DUT and the 1.50 kΩ
  reference resistor, and Rref's voltage (1.5 V) is the ADC's reference
  (REFP0 / REFN0, taken right at Rref's pads). The reading is
  `R = Rref × code / 2^23 / gain`: the current's exact value (±6 % between
  parts) and its drift cancel. What remains is Rref's 0.1 % and the PGA's
  gain error (±0.015 % typical, ±0.1 % max); calibration takes them out at
  one gain, and the other gains then agree within about 0.015 %.
- **Autoranging by gain**, full scale = Rref / gain: 128 → 11.7 Ω,
  64 → 23.4 Ω, 32 → 46.9 Ω, 16 → 93.8 Ω, 8 → 188 Ω, 4 → 375 Ω,
  2 → 750 Ω, 1 → 1500 Ω. Up a range at 90 % of full scale, down at 40 %.
- **Resolution** at gain 128, 20 SPS: 0.09 µV rms noise (datasheet table)
  / 1 mA = about 0.1 mΩ. Averaging (holding 8) halves it per 4x.
- **Thermal EMFs cancelled.** Every 4th conversion is an "off" one:
  IDAC1 off and IDAC2 (same 1.0 mA) sent straight into RT through the
  REFP0 pin, so Rref still holds the reference but no current flows in
  the DUT. The off reading (thermocouple voltages in the leads, the ADC's
  offset, and its input current through the sense resistors) changes
  slowly and is subtracted from the on readings. It is also the **live
  check**: more than 50 mV (holding 7) with no current means the DUT is
  powered → LIVE, no reading. (If the off reading clips at the present
  gain, it is repeated at gain 1 to get the voltage, up to ±1.5 V.)
- **Why 1.0 mA and 1.5 kΩ:** the IDAC needs its pin at most AVDD − 0.9 V =
  4.1 V. The loop is 100 + 330 + DUT + 330 + 100 + 1500 Ω = 2.36 kΩ + DUT,
  so the DUT and leads can be up to 1.74 kΩ: the range goes up at
  1.35 kΩ, leaving 390 Ω for long leads. The reference is 1.5 V, above the
  ADS1220's 0.75 V minimum.
- **Common mode.** With the PGA on, the ADS1220 needs the inputs' average
  at least AVSS + 0.2 V + ½ × gain × VIN, and **also at least ¼ AVDD =
  1.25 V** (datasheet eq. 14). S- sits at 1.93 V in the on reading (Rref's
  1.5 V plus the 100R and 330R) and both inputs at 1.5 V in the off
  reading, so every gain is inside. (This is why Rref is 1.5 kΩ: with 1 kΩ
  the off reading would sit at 1.0 V, below the 1.25 V limit.)
- **4-wire:** K1 and K2 open, the sense leads go to the DUT on their own
  clips; lead and contact resistance drop out. **2-wire:** K1 joins S+ to
  F+ and K2 joins S- to F-, at the jacks (outside the protection), so the
  sense inputs see the force jacks. The leads' own resistance is then in
  the reading: short the leads and send command 1 (null), and it is
  subtracted from then on.
- **2k2 in series with K1 and K2.** Only the ADC's input current flows
  there (a few nA, and the off reading takes it out), so it costs no
  accuracy. It is there for one mistake: 2-wire selected, sense clips
  fitted the wrong way round, on a live circuit. Without it K1 / K2 would
  short the circuit through a reed contact (welded contact, burnt clip
  leads); with it the current is at most 14 mA at 30 V (0.4 W in a 0.6 W
  resistor).
- **Sense lead check (4-wire):** every 16th reading the ADS1220's 10 µA
  burn-out sources are switched on for one conversion (gain 1). A
  connected sense pair shifts the reading by about 10 µA × 20k = 0.2 V; an
  open one runs to the rail → status "sense open". S+ and S- swapped gives
  a negative reading → status "sense reversed", and the magnitude is
  reported.

### 2. Divider ranges, 1.5 kΩ to 100 MΩ (always 2-wire)

```
AVDD (at the ADS1220's AVDD pin) ─ K4 ─ T ─ 9M1 1 % ─ A ─ 1M00 0.1 % ─ FP ─ 330R ─ F+ ══ DUT ══ F- ─ 330R ─ FM ─ 100R ─ RT ─ Rref ─ AGND
                                        └──── K3 ────┘                  │                                                 ↑
                                                                  100k ─ MCP6022 follower ─ 10k ─ AIN2          IDAC2 1.0 mA (lift)
                                                                                         └─ 1k ─ guard pour
```

- **K4 switches the divider on**; K3 shorts the 9M1, so K4 + K3 is the
  1 MΩ range and K4 alone the 10.1 MΩ range. K1 and K2 are closed (sense
  joined to force), IDAC1 is off. Resistors in series rather than one
  relay each, because the SIL reed relays' open contacts are only
  10^10 Ω (typical): an open K3 sits across the 9M1 (0.09 %, steady,
  calibrated out), and an open K4 only leaks into nodes driven at 1 mA.
- **IDAC2 1.0 mA into RT lifts the DUT's low end to 1.5 V**, so the inputs
  stay inside the PGA's common-mode window, including the 1.25 V minimum.
  The divider then has 3.5 V to work with.
- **Ratiometric to AVDD** (VREF = AVDD − AVSS): AVDD's exact value cancels.
  Three conversions:
  - `s = S- / AVDD` (AIN1 single-ended, PGA bypassed: S- is low-impedance)
  - `yb = (FP − S-) / AVDD` through the buffer (AIN2 − AIN1, with the PGA),
    used from 15 kΩ up: then `R = Rr × yb / (1 − s − yb) − 330`
  - `yd = (S+ − S-) / AVDD` straight from the sense inputs (AIN0 − AIN1),
    used below 15 kΩ, where the buffer's offset would matter more than the
    input current: `R = (Rr + 330) × yd / (1 − s − yd)`
- **Why the buffer.** The ADS1220's input current is only given as curves:
  about ±3 nA at 25 °C with the PGA on, 10 nA or more at 85 °C. Through the
  10 MΩ range's 5 MΩ source impedance that would be 15 mV, about 1 %. The
  follower (MCP6022, 1 pA typical) carries FP to AIN2 at low impedance.
  Its offset (0.5 mV max) is measured in every off reading (below) and
  subtracted; what is left is its common-mode error over the 1.5-4.8 V
  swing (at most 0.02 % at the 74 dB minimum CMRR), which the calibration
  takes out near the calibration point.
- **PGA gain on the divider ranges: switch on the common-mode limit, not
  full scale.** With VREF = AVDD, full scale at gain G is ±5 V / G, but the
  PGA also needs (eq. 14) both `AVSS + 0.2 V + ½ G VIN ≤ VCM` and
  `VCM ≤ AVDD − 0.2 V − ½ G VIN`, with VCM = S- + VIN / 2 and S- near 1.5 V.
  That runs out first: `VIN ≤ 2 (S- − 0.2) / (G − 1)` and
  `VIN ≤ 2 (AVDD − 0.2 − S-) / (G + 1)`. With S- = 1.5 V the usable part
  of full scale is 66 % at G 1, 88 % at 2, 69 % at 4, 59 % at 8 and 52-55 %
  from 16 up (found in the 2026-12-04 review: a 90 % up-range point would
  read wrong from about 50 % on). So `yb` and `yd` pick their gain from
  these two limits, using S- from that cycle's `s` conversion: the highest
  G whose limit is above 1.1 × |VIN|; up-range (lower G) when |VIN| passes
  90 % of the limit, down-range when it falls below 40 % of the next G's
  limit. (The low range is not affected: its VREF is Rref's 1.5 V, so
  G × VIN never exceeds 1.5 V and VCM stays inside at every gain.)
- **Off reading on the divider ranges:** every 10 s, and on entering a
  divider range, K4 opens for one set of conversions: no divider current,
  so `yb` and `yd` read their offsets (buffer offset, input current
  through the sense resistors, thermal EMFs), and anything above the live
  threshold → LIVE. K4 then makes about 3 million operations a year of
  continuous use (reed relays: 10^8 or more).
- **Stored charge is not LIVE.** C11 (1 nF, AIN0-AIN1) sits on S+, which K1
  joins to F+, so when K4 opens it is still charged to the test voltage
  and can only discharge through the DUT: τ = 1 nF × R, 0.1 s at 100 MΩ,
  and about 1.3 s (8 τ) to fall from 3.5 V to the 1 mV a 0.1 % off reading
  needs. A long cable under test adds its own capacitance the same way.
  So above 15 kΩ (where `yb` is used) the off reading also **opens K1**:
  FP then sees only the buffer's input and the DUT, and C11 is out of the
  way (it keeps its charge, near the on reading's, until K1 closes again).
  And the firmware **checks for decay**: off readings repeat until two in
  a row agree within 10 % (or 2 s pass). A reading that keeps falling is
  stored charge in the DUT: status "ranging" until it settles, and **LIVE
  only for a steady voltage above the threshold**. The first on reading
  after K4 and K1 close again is discarded (C11 recharges through about
  10 MΩ at most: 10 ms).
- **Ranges:** 1 MΩ from 1.5 kΩ to 3 MΩ (best 15 kΩ - 2 MΩ); 10.1 MΩ from
  2 MΩ up. Up-range above 3 MΩ, down below 2 MΩ. At 1.5 kΩ the 1 MΩ range
  sees 5 mV (gain 128), so the hand-over from the low range is seamless.
- **Top of the range:** S+ must stay below 4.8 V, so the DUT can be up to
  about 16 × the range resistor: 160 MΩ on the 10 MΩ range. Readings above
  20 MΩ are rough (±2 %: board leakage). The OPEN threshold (holding 6,
  default 20 MΩ) decides what counts as open.
- **Test voltage and current:** at most about 3.5 V open-circuit, F+
  positive; 3.5 µA at most on the 1 MΩ range, 0.35 µA on the 10 MΩ range.
- **10 MΩ range calibration by transfer:** measure any resistor of 2 to
  3 MΩ on both ranges (command 5); the firmware scales the 10 MΩ range to
  agree with the 1 MΩ range (0.1 %). So the 9M1 can be 1 %, and the
  open K3's leakage across it is taken out too.

### 3. Fast short check (the buzzer)

The normal readings run at 20 SPS with the ADS1220's 50 + 60 Hz filter
(about 10 readings a second). For the buzzer that is too slow, so while
the state is OPEN, or the reading is within 4 x of the short threshold,
every cycle starts with one fast conversion (330 SPS, about 3 ms) in the
range already set up; nothing is switched. A short on the divider ranges
collapses `yd` to almost 0 at once (20 Ω is 70 µV on the 1 MΩ range, 7 µV
on the 10 MΩ range: enough to see, with the hysteresis, though not to read
accurately); the firmware then drops to the low range for the reading. Two
fast readings below the threshold in a row → SHORT, buzzer on: **under
30 ms from touching the leads together** (leads apart read OPEN, so the
check is running). SHORT clears above threshold + hysteresis (holding 3,
default 10 %).

## Accuracy

| Range | Span | Uncalibrated (parts' tolerance) | After calibration | Readings / s |
|---|---|---|---|---|
| Low, 4-wire | 0-1.5 kΩ | ±(0.2 % + 0.3 mΩ) | ±(0.05 % + 0.3 mΩ) | about 15 |
| Low, 2-wire, leads nulled | 0-1.5 kΩ | ±(0.2 % + 20 mΩ) | ±(0.05 % + 20 mΩ) (lead and contact changes) | about 15 |
| 1 MΩ divider | 1.5-15 kΩ | ±0.3 % | ±0.1 % | about 8 |
| 1 MΩ divider | 15 kΩ-3 MΩ | ±0.25 % | ±0.05 % | about 8 |
| 10 MΩ divider | 2-20 MΩ | ±1.3 % | ±0.2 % (transfer from the 1 MΩ range) | about 8 |
| 10 MΩ divider | 20-100 MΩ | ±5 % | ±2 % with a clean, coated board | about 8 |

"Uncalibrated" adds the resistor tolerance and the PGA's ±0.1 % max gain
error. Temperature: 15-25 ppm/°C from the resistors plus the PGA's
4 ppm/°C max; the ADS1220's reference drift cancels (ratiometric).

## The ADS1220

TSSOP-16 (0.65 mm), surface mount only (no DIP version). Hand-solder pads
made with `lib/make_handsolder_footprints.py` (pads lengthened outward), on
the board itself so the conformal coating covers it.

| Pin | Name | Connection |
|---|---|---|
| 1 | SCLK | ISO7741 OUTB |
| 2 | CS | ISO7741 OUTC |
| 3 | CLK | AGND (internal 4.096 MHz oscillator) |
| 4 | DGND | AGND |
| 5 | AVSS | AGND (star point at Rref's low end) |
| 6 | AIN3 / REFN1 | 100R → FP (IDAC1 out) |
| 7 | AIN2 | Buffer output through 10k; 1 nF C0G to AIN1 |
| 8 | REFN0 | Rref low end (Kelvin) |
| 9 | REFP0 | Rref top = RT (Kelvin; IDAC2 out) |
| 10 | AIN1 | S- after 10k |
| 11 | AIN0 / REFP1 | S+ after 10k; 1 nF C0G to AIN1 |
| 12 | AVDD | 5.0 V iso, 100 nF + 10 µF; the divider's top (K4) taps here |
| 13 | DVDD | 3.3 V iso, 100 nF |
| 14 | DRDY | not used (DOUT/DRDY carries it) |
| 15 | DOUT/DRDY | ISO7741 IND |
| 16 | DIN | ISO7741 OUTA |

Register settings (the firmware writes all four before each conversion
type, single-shot; SPI mode 1, 1 MHz):

| | Low, on | Low, off | Divider s | Divider yb | Divider yd | Fast check |
|---|---|---|---|---|---|---|
| MUX | AIN0-AIN1 | AIN0-AIN1 | AIN1-AVSS | AIN2-AIN1 | AIN0-AIN1 | as the range |
| Gain / PGA | 1-128 / on | as on | 1 / bypassed | 1-128 / on | 1-128 / on | as the range |
| Data rate | 20 SPS normal | 20 SPS | 20 SPS | 20 SPS | 20 SPS | 330 SPS |
| VREF | REFP0/REFN0 | REFP0/REFN0 | AVDD | AVDD | AVDD | as the range |
| 50/60 Hz FIR (only at 20 SPS) | both | both | both | both | both | off |
| IDAC magnitude | 1000 µA | 1000 µA | 1000 µA | 1000 µA | 1000 µA | 1000 µA |
| I1MUX / I2MUX | AIN3 / off | off / REFP0 | off / REFP0 | off / REFP0 | off / REFP0 | as the range |
| DRDYM | 1 (DOUT/DRDY shows data ready: one return channel through the isolator) ||||||

## Isolation

- **Power:** Murata **NME0509SC** (SIP-4: 1 −Vin, 2 +Vin, 3 −Vout,
  4 +Vout; 5 V → 9 V, 1 W, 1 kV DC), fed from the R-78E's 5 V output. It
  needs 10 % load (11 mA) or its output rises (to about double below
  5 %), so a **1k preload** on the 9 V (9 mA) plus the circuits' 6 mA holds
  it near 9.3 V.
  - **LP2950-50LPR** (TI, TO-92, the current LP2950: 42 V max input,
    stable with a 1 µF or larger ceramic) → **AVDD 5.0 V**: ADS1220 AVDD
    and IDACs, the MCP6022, and the clamp rail. 5 V rather than 3.3 V
    because the IDAC needs 4.1 V of headroom (above). A **1N5819** from
    its output to its input stops it being back-fed through the clamps
    when the board is off (case N1). (The older LP2950CZ-5.0 is
    obsolete at DigiKey.)
  - **LP2950-33LPR** (TO-92) from the 9 V → **DVDD 3.3 V**: ADS1220 DVDD
    and ISO7741 side 2. Kept off the clamp rail, because the ISO7741's
    absolute maximum is 6 V and the clamped AVDD can reach about 6.0 V.
- **Data:** TI **ISO7741** (SOIC-16 wide, 3 channels forward + 1 back,
  5 kV rms): SCLK, DIN, CS across, DOUT/DRDY back. Both sides at 3.3 V.
  EN1/EN2 tied on. TI's DW land pattern is identical to the DWE one, so
  ac2's `TI_DWE0016A_SOIC-16W_..._HV_HandSolder` footprint is reused
  (8.1 mm between the rows). Outputs default high when side 1 is off, so
  CS rests high (deselected).
- **Relays:** the reed relays carry the switching across: coil on the
  Pico side, contacts on the isolated side (1 kV DC coil to contact for
  the 12 V-coil version used).
- **Board:** a 3 mm copper-free gap between the two grounds, crossed only
  by the NME0509, the ISO7741 and the four relays. The relays' coil pins
  sit in a Pico-side "tongue" reaching down into the isolated side, with
  the gap kept all round it. The build checks the gap on every track,
  via and pour (`ISOLATION: ok` in its output).

## Reed relays K1-K4

Standex **SIL12-1A72-71Q** (SIL, 1 Form A, 12 V coil 1000 Ω = 12 mA;
option Q = built-in diode **and** magnetic shield, which matters with four
reeds 5.7 mm apart; 200 V / 0.5 A / 10 W switching, 250 V across the open
contact, 10^10 Ω across it (typical), 1 kV DC coil to contact). Coils on
**V+**, driven by a **TBD62003APG** (Toshiba; DIP-16, the ULN2003A's
pinout, COM to V+) from GP2-GP5 (table
under "Pico pins"; channels 1 and 2 spare, inputs grounded).

Why 12 V coils: pull-in is 8.4 V maximum at 20 °C and rises 0.4 %/°C, so
9.7 V at 60 °C and 10.1 V at the relay's 70 °C limit (or with a warm coil).
Budget from the lowest supply the RV runs on, 11.6 V (psu1 cuts the
battery there): since 2026-12-06 V+ comes from the bus cable's pin 4
through F80 (MF-R040: 1.29 ohm at most after a trip, 0.2 V at 0.15 A) and
D80 (0.45 V), and U10 is a DMOS TBD62003APG (under 3 ohm on: 0.04 V at a
coil's 12 mA). The coil gets 11.6 - 0.2 - 0.45 - 0.04 = 10.9 V less the
cable's drop, so **the cable may drop at most 0.8 V to ohm1** (10.1 V
pull-in). It drops about 0.1 V per amp of the chain's bus-fed current per
metre (out and back, 22 AWG), plus about 0.02 V per board passed (XH
contacts), plus a pass-through board's load current sharing the GND wire
(BOARD_SERIES.md section 4): e.g. 0.85 A (every bus-fed board at its
maximum) over 6 m. Nearer the bus's start is better. A ULN2003A in U10
fits the socket but drops 0.7-0.9 V (Darlington), which this budget can't
spare: use the TBD62003APG. The first draft's SIL05-1A72-71D (option D:
diode, no shield) got 4.1-4.3 V against a pull-in of 4.06 V at 60 °C: no
margin.
Pins: contacts 1 and 7 (the two ends), coil 3 (+) and 5 (−) in the middle,
so the 3 mm gap runs between pins 1 / 3 and 5 / 7 (pad edges about 3.5 mm
apart) with the coil tracks leaving on the Pico side.

| Relay | Closed in | Joins |
|---|---|---|
| K1 | 2-wire, and both divider ranges (opens with K4 for the off reading above 15 kΩ) | S+ jack to F+ jack through 2k2 |
| K2 | 2-wire, and both divider ranges | S- jack to F- jack through 2k2 |
| K3 | 1 MΩ range | Shorts the 9M1 |
| K4 | Both divider ranges (opens every 10 s for the off reading) | AVDD to the divider |

At most four are on at once (48 mA from V+).

## Buffer and guard

A Microchip **MCP6022-I/P** (dual, PDIP-8, CMOS, rail-to-rail in and out;
datasheet DS20001685E, checked: offset 0.5 mV max at 25 °C; input bias
1 pA typical, 150 pA max at 85 °C; common-mode range VSS − 0.3 V to
VDD + 0.3 V; CMRR 74 dB min at 5 V; 1.0 mA per amplifier, 1.35 mA max;
pinout 1 OUT A, 2 -IN A, 3 +IN A, 4 VSS, 5 +IN B, 6 -IN B, 7 OUT B,
8 VDD) on the isolated 5 V. Its bias current at 85 °C, through the 10 MΩ
range's source impedance, would cost about 0.1 %; at cabin temperatures
it is a few pA and doesn't show. Above 60 pF a unity-gain follower wants
a series output resistor (datasheet section 4.3): the 1k to the guard pour
and the 10k to AIN2 are that resistor, so the op-amp never drives the
guard's capacitance directly.

Alternative in the same holes (standard dual op-amp pinout): TI
**LMC6482AIN/NOPB** (TI SNOS674J, checked: 0.75 mV max offset, 4 pA max
bias at 85 °C, CMRR 70 dB min, rail-to-rail in and out). Active at TI;
the leaded LMC6482AIN without /NOPB is obsolete, so order the /NOPB one.
Either part gives the 0.2 % on the 10 MΩ range. Half A is a follower of FP (input through 100k),
its output to AIN2 through 10k (the ADC buffer) and through 1k to a guard:
a copper pour on both layers (net GUARD, x 15-48 mm, y 68 mm to the bottom
edge) in place of AGND round the high-impedance front end, so every pad and
track of the FP / S+ nets there (the F+ and S+ jacks' pads, the 1M00's low
end, the 100R, the 10k into AIN0, the buffer's input) sits in it. The guard
is within a millivolt of the high-impedance node, so leakage across the
board into it is negligible; leakage from the guard to AGND is fed by the
op-amp, not by the measurement. Half B is
unused (input to AGND, follower). With the board coated, the 10 MΩ range
should hold 0.2 % in a humid RV.

## Protection (BOARD_SERIES.md 3b)

Target: **any voltage up to 30 V DC, either polarity, on any pair of
terminals, indefinitely, board on or off** reads LIVE and damages nothing;
up to 50 V it still survives.

Per force lead: **330R 2 W flameproof (fusible) metal film**, then the
clamp node (FP / FM). No PTC: with 330R in series, a 50 mA-hold PTC would
only reach its 100 mA trip current at about 75 V, where the 330R are
already past 2 W, so it would never protect anything.
Per sense lead: **10k 0.6 W** then the clamp node at AIN0 / AIN1. Each of
the four clamp nodes has a **BAV199** pair (SOT-23 on hand-solder pads;
pin 1 to AGND, pin 3 to the node, pin 2 to AVDD; 3 pA typical, 5 nA max
at 75 V; 140 mA continuous with both diodes used). AVDD is held by a
**1N4734A** 5.6 V Zener (5.32-5.88 V; 1.3 W Vishay rating) so the clamp
current can't pump the rail up (the LDO can't sink): about 6.0 V at
65 mA, under the ADS1220's 7 V. FP and FM reach the ADS1220 through 100R
so its own input diodes carry at most about 4 mA (its limit is 10 mA).
The Zener's leakage at 5.0 V, just under its knee, is not specified
(only 10 µA at 2 V): check on the first board that AVDD reaches 5.0 V.

At 30 V across F+ / F-: (30 − 0.9 − 5.6 − 0.9) V / 660 Ω = 34 mA: 0.38 W
in each 330R (2 W part), 0.19 W in the Zener, 34 mA in the clamp diodes.
At 50 V: 65 mA, 1.4 W in each 330R: hot but inside the rating. Above
about 58 V the 330R pass 2 W; the flameproof part opens instead of
burning (a repair, not a fire).

| Connection | Protection | N1 board off, live | N2 12 V reversed | N3 swapped | N4 short to GND |
|---|---|---|---|---|---|
| F+, F- (jacks and XH-4 pins 1, 4) | 330R 2 W flameproof, BAV199 to the clamped rail | Up to 30 V DC: 34 mA into the 5V6 Zener (back-powering the ADS1220 to about 5.7 V, inside its rating; the 1N5819 keeps it out of the LDO); nothing hot. Up to 50 V: 330R at 1.4 W | Isolated side not involved | F+ / F- swapped: same reading (current direction only matters for diodes in the DUT) | Isolated: a terminal on the RV chassis does nothing. Terminals shorted together: reads 0, SHORT |
| S+, S- (jacks and XH-4 pins 2, 3) | 10k 0.6 W, BAV199; 2k2 0.6 W in series with K1 / K2 | 30 V: 2.4 mA each | - | Sense clips on the wrong DUT ends with 2-wire selected, on a live circuit: K1 / K2 pass at most 14 mA through the 2k2. S+ / S- swapped in 4-wire: status "sense reversed", magnitude still right. Force and sense swapped (F+ ↔ S+): still a correct 4-wire reading | As above |
| Bus J6 / J7 (12 V on pin 4, RS485) | F80 PTC 0.40 A, D80, RS485 module v2 in U4 | This board off (F80 tripped) with the bus live: fine, 12 V and A / B still pass to the next board | D80 blocks a reversed pin 4 (other ground paths: `../DESIGN.md` section 10) | A / B swapped: no comms, no damage. A mis-crimp with 12 V on A or B: the bus stops while it lasts, nothing harmed (module v2) | An overload on this board trips F80; the rest of the chain keeps running (a short on pin 4 before F80 blows the chain's fuse) |
| Buzzer, LEDs | On the board only | - | - | - | - |

Out of scope, recorded: mains or anything above about 58 V on the
terminals opens the flameproof 330R and can destroy the clamps and the
ADS1220; the silkscreen says **"30 V DC MAX - NOT FOR MAINS"** beside the
jacks.

## Buzzer and lights

- **Buzzer:** Same Sky **CEM-1206S** (12 mm magnetic transducer, externally
  driven, 5 V, 2.4 kHz, 47 Ω, 45 mA max, 9.5 mm tall, pins 6.5 mm apart),
  from 5 V through 33R to TBD62003APG channel 3 (62 mA peak, about 31 mA at
  50 % duty), driven by PWM on GP6 at holding 5's pitch (default
  2400 Hz) with duty = volume (holding 4, 0 = mute). The driver's COM diode
  clamps its kick.
- **Power LED** D90 (silk "PWR", 3 mm, optional fit) with R90 2k2 from V+,
  about 4.4 mA: on when 12 V reaches the board, not from USB alone.
- **LEDs**, 3 mm, from the Pico's pins through 1k (1.3 mA, the level8
  value):

| LED | Colour | GP | On when |
|---|---|---|---|
| SHORT | green | 19 | below the short threshold (with the buzzer) |
| OPEN | amber | 20 | above the open threshold, or nothing connected |
| LIVE | red | 21 | voltage on the terminals: no reading |
| 4W | yellow | 22 | 4-wire selected; blinks when a sense lead is open |

## Connectors

- **Four 4 mm shrouded banana sockets, PCB mount, right-angle** (Cliff
  **S16N-2PC**, FCR7370R red / FCR7370B black: 1 kV CAT III, 10 A, four
  1.2 mm holes on a 10.16 mm square; or Schützinger SWEB 8094) on the
  bottom edge, plugs going in from the edge, left to right **S+ red,
  F+ red, F- black, S- black**, 19.05 mm (0.75") apart: the force pair in
  the middle takes a double banana plug, the sense sockets sit outside it.
  Silkscreen: the names in the gaps ("<S+ F+>", "<F+ F->", "<F- S->"),
  "F force  S sense", "2W: use F+ F- only", "30 V DC MAX", "NOT FOR
  MAINS".
- **JST-XH 4-pin** (B4B-XH-A) in parallel, for wiring to a panel or a
  fixed sensor: **1 F+, 2 S+, 3 S-, 4 F-** (outer pins force, inner pins
  sense, so a 2-wire cable on pins 1 and 4 works with sense unused in
  2-wire mode).
- The 4-pin bus connectors J6 / J7 (JST-XH B4B-XH-A: 1 A, 2 B, 3 GND,
  4 +12 V, straight through) at the series positions, pin 1 at (95.5, 60.7)
  and (95.5, 77.2). No 12 V tabs: the board runs from pin 4 through F80
  (MF-R040 PTC, 0.40 A hold, above the RS485 module by J6) and D80.

## Pico pins

| GP | Use |
|---|---|
| 2 | K1 via TBD62003APG channel 7 |
| 3 | K4 via channel 6 |
| 4 | K3 via channel 5 |
| 5 | K2 via channel 4 |
| 6 | Buzzer PWM (slice 3 A) via channel 3 |
| 8 | SPI1 RX ← ISO7741 OUTD ← DOUT/DRDY (also polled for data ready) |
| 9 | CS (GPIO) → ISO7741 INC → CS |
| 10 | SPI1 SCK → ISO7741 INB → SCLK |
| 11 | SPI1 TX → ISO7741 INA → DIN |
| 19-22 | LEDs SHORT, OPEN, LIVE, 4W |
| 16, 17, 18 | RS485 DE, RX, TX (series block) |
| 25 | Pico LED: blinks per reading |

The order comes from the layout: GP2-6 sit beside the TBD62003APG's inputs in
the order those run (so the tracks don't cross), and GP8-11 beside the
ISO7741's Pico-side pins. GP7 and GP12-15 are spare.

## Own consumption

At 5 V: Pico 25 mA, RS485 module up to 30 mA (transmitting into a
terminated bus; 1 mA listening), buzzer 31 mA, LEDs 5 mA, isolated supply
about 40 mA (15 mA at 9.3 V at 77 %, plus the NME0509's own loss) = about
130 mA, so about 75 mA from 12 V through the R-78E (D81 in front, about
80 %). The relays take 48 mA straight from V+ with all four on: about
125 mA from 12 V in all, plus 4.4 mA for the power LED if fitted. The
silkscreen says **max 0.15 A**; F80 (MF-R040, 0.40 A hold, 0.25 A at 60 C)
is the board's fuse on the bus's 12 V.

## Draft Modbus map (board type 8)

| Table | Address | Meaning |
|---|---|---|
| Discrete inputs | 0-9 | The status bits of input 0 |
| Input | 0 | Status: bit 0 reading valid, 1 SHORT, 2 OPEN, 3 LIVE, 4 sense lead open (4-wire), 5 sense leads reversed, 6 ADS1220 not answering, 7 4-wire in use, 8 lead null in use, 9 ranging (reading not settled) |
| Input | 1, 2 | Resistance, mΩ, u32 (high word first); 0xFFFFFFFF when open, live, or above 4.29 MΩ |
| Input | 3, 4 | Resistance, Ω, u32; 0xFFFFFFFF when open or live |
| Input | 5 | Range in use: 0 none, 1 low (current), 2 1 MΩ divider, 3 10 MΩ divider |
| Input | 6 | PGA gain in use (1-128) |
| Input | 7 | Voltage across the terminals at the last off reading, mV, s16 (reads to ±1500; beyond that it shows the limit, with LIVE set) |
| Input | 8 | Readings completed (wraps) |
| Input | 9 | SHORT events (wraps) |
| Input | 10, 11 | Last raw ADC code, s32 (bring-up) |
| Holding | 0 | Wiring: 0 2-wire (default), 1 4-wire (the divider ranges are always 2-wire) |
| Holding | 1 | Range: 0 auto (default), 1 low only, 2 1 MΩ, 3 10 MΩ |
| Holding | 2 | Short threshold, 0.1 Ω (0-10000, default 200 = 20.0 Ω) |
| Holding | 3 | Short hysteresis, % (0-50, default 10) |
| Holding | 4 | Buzzer volume 0-10 (0 = mute, default 5) |
| Holding | 5 | Buzzer pitch, Hz (1000-4000, default 2400) |
| Holding | 6 | Open threshold, 10 kΩ steps (10-10000 = 100 kΩ-100 MΩ, default 2000 = 20 MΩ) |
| Holding | 7 | Live threshold, mV (10-1500, default 50) |
| Holding | 8 | Readings averaged (1-16, default 1) |
| Holding | 9 | Speed: 0 20 SPS with 50/60 Hz rejection (default), 1 fast (90 SPS, no mains rejection) |
| Holding | 10 | Lead resistance subtracted in 2-wire, mΩ (0-10000; set by command 1) |
| Holding | 11 | Low range calibration, x 1/10000 (9000-11000, default 10000) |
| Holding | 12 | 1 MΩ range calibration, x 1/10000 (9000-11000) |
| Holding | 13 | 10 MΩ range calibration, x 1/10000 (9000-11000) |
| Holding | 14, 15 | Calibration resistor, mΩ, u32 (for commands 3 and 4) |
| Holding | 16 | Command (reads 0): 1 null the leads (2-wire, leads shorted), 2 clear the null, 3 calibrate the low range to holding 14-15 (resistor fitted, 4-wire), 4 calibrate the 1 MΩ range to holding 14-15, 5 transfer the 1 MΩ calibration to the 10 MΩ range (a 2-3 MΩ resistor fitted), 99 defaults; exception 03 if the reading isn't valid or the factor would leave its range |

Holding 0-15 are saved in flash. USB commands as on the other boards
(`R?`, `SAVE`, `SET`, `GET`, `M`, `P`, `V?`, `?`) plus `NULL`, `CAL LO r`,
`CAL 1M r`, `CAL 10M`, `W 2` / `W 4`, `RANGE n` and `SCAN` (does the
ADS1220 answer).

## Choices made in review

Settled by the datasheet check: the reed relay (SIL12-1A72-71Q; was
SIL05-1A72-71D, changed 2026-12-04 for pull-in margin and the shield), the
buzzer (CEM-1206S), the ISO7741 footprint (ac2's), the LDOs (LP2950-50 /
-33 LPR).

Decided in review (2026-12-04): three surface-mount parts, all on the
board on hand-solder pads (exceptions to BOARD_SERIES.md section 3a, as
none has a through-hole equivalent that is as good and easy to buy):

- **ADS1220**, TSSOP-16 (0.65 mm): no through-hole version.
- **ISO7741**, SOIC-16 wide (1.27 mm), on ac2's footprint, not
  4 x 6N137 (about 50 mA more and four times the space).
- **4 x BAV199**, SOT-23 (0.95 mm), 3 pA, not 1N3595 (DO-35, stock is
  patchy and one maker has an end-of-life notice).

Also decided (2026-12-04), as proposed:

- **Buffer / guard op-amp:** MCP6022-I/P (changed from the LMC6482 in
  review: better offset, a second maker, easier to buy), with the
  LMC6482AIN/NOPB as the alternative in the same holes. Both checked, see
  "Buffer and guard".
- **Banana sockets:** Cliff S16N-2PC, right-angle, from the board edge.
- **9M1 resistor:** 1 %, with transfer calibration from the 1 MΩ range.
- **No GUARD terminal:** the XH stays 4-pin.
- **No NULL push button:** null by Modbus (holding 16 = 1) or USB (`NULL`).

No choices are open.

## Layout

Built by `build_ohm1.py` (placement, routing, pours, silk), 0 DRC
violations / 0 unconnected, isolation gap checked, connector room checked.

- **Pico side** (top and right): the Pico, the RS485 block, the TBD62003APG
  driving the relay coils and the buzzer, the four lights.
- **Isolated side** (left and bottom): the relays K4 K3 K1 K2 down the left
  edge, the ISO7741 and NME0509 astride the gap, the LDOs below them, the
  ADS1220 in the middle, the clamps and force resistors round it, the
  sockets along the bottom edge.
- **Pours:** GND on the Pico side, AGND on the isolated side, and a GUARD
  pour (the buffered FP, through R14 1k) on both layers in place of AGND
  round the high-impedance front end (x 15-48 mm, y 68 mm to the bottom
  edge).
- **Hand-drawn copper** (the router gets the rest): the relay coil wiring
  (the coil tongue is only 10 mm wide); the ADS1220's fan-out from its
  0.65 mm pitch and the band over the chip (DIN, DOUT, DVDD, AVDD to its
  upper right-hand pins, nested); the ISO7741's CS / SCLK / DIN columns;
  the NME0509's V9 and AGND outputs to the LDOs on the bottom (U8 is turned
  round so these two don't cross); DVDD from U8 to the ADS1220 on the
  bottom; K1B on the bottom; ground vias for the clamp pairs D2 / D4.
- **No cap on the NME0509's output** (C2 in the first draft): the module
  needs none, and C4 sits at the LDO inputs.
- **R8** (K2's 2k2) sits at the left edge beside J8, **R7** (K1's) beside
  the S+ socket.
