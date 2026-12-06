# TACH2 design

Two pulse / tach inputs with a full signal-conditioning chain each, set by a
DIP switch and a jumper per channel rather than by fitting different parts.
Reads frequency, RPM, period, duty cycle and a pulse total (flow meters), and
gives each channel a scaled open-collector pulse output (to drive a gauge, or
as a test generator). Board type 9. The Pico, RS485 port, the 12 V feed from
the bus connector and the 5 V supply are the series block (`../lib/pico_rs485_block.py`).

**Status: laid out (2026-12-04), not built; no firmware yet.** Parts checked
against their datasheets and for lifecycle (all active, CHECKLIST 4a); the
results are under "Checks done". Two changes came out of the layout: OUT PU
became a jumper by J3 (the DIP switch is now 6 positions), and N got the same
100k + 150k to GND as P's ADC tap ("Divider and bias").

## What it reads

| Source | Typical signal | Settings |
|---|---|---|
| Engine tach wire (ECU tach output) | 0-12 V square, 10-400 Hz | SE on, threshold auto or 5 V |
| Alternator W terminal | 0-14 V half-wave, up to 1-2 kHz | SE on, threshold auto, 2 kHz filter |
| Hall / optical sensor, open collector | pulled up, square | SE on, PU12 or PU5, sensor power 12 V or 5 V |
| Magnetic pickup (VR), 2-wire | AC, 0.2 V to 100 V peak, rising with speed | SE off (both wires), threshold auto, 2 kHz or 20 kHz filter |
| Flow meter (Hall) | square, 1 Hz-1 kHz | as Hall; pulse total in litres / gallons |
| Fan tach (open collector) | 2 pulses per turn | PU5 or PU12 |

Range 0.1 Hz to 100 kHz per channel (filters off). The two channels are the
same; everything below is per channel unless it says otherwise.

## Block diagram

```
                 DIP: PU12 PU5                         DIP: F20k F2k   HYST+
 J1/J2 pin 2 SIG+ ─┬─ 100k ─┬─ P ──┬──────────────────┬──┤ ├──┬───── + LM2903 ── 4k7 to 3V3 ── GPx (count / time)
                   │        │     22k to VB (1.65 V)   │ 220p 2n2│       -   │            └ 4.7M (470k with HYST+) back to P
                   │      BAT46 x2 to GND / +5V        │        │       │
 J1/J2 pin 3 SIG- ─┼─ 100k ─┬─ N ──┴──────────────────┴────────┴───────┘
        (SE: to GND)        │     22k to VT (threshold, 0-3.3 V: PWM -> RC -> MCP6024 buffer)
                          BAT46 x2
 P ── 100k / 150k ── ADC (GP26 / GP27): signal levels for the auto threshold
 N ── 100k / 150k ── GND: the same load on N, so both sides divide alike
 J1/J2 pin 1 PWR ── MF-R010 (100 mA) ── jumper: V+ (12 V) or +5 V
 J3 OUT1/OUT2 ── MF-R010 ── BC337 (base 1k from a GPIO); jumper OUT PU: 2k2 to V+
 J6/J7 pin 4 +12V_BUS ── F80 MF-R050 (0.50 A) ── D80 1N5822 ── V+ ── 2k2 R90 ── D90 PWR (optional)
```

## The input chain

### Divider and bias

SIG+ and SIG- each go through **100k** to the comparator nodes P and N. P has
**22k to VB** (1.65 V, half the 3.3 V rail, buffered); N has **22k to VT**,
the threshold voltage from the Pico. So each node sees the input attenuated by

    k = 22k / (100k + 22k) = 0.180

and the comparator switches when

    0.180 (SIG+ - SIG-) = 0.820 (VT - VB)
    threshold at the input = 4.55 x (VT - 1.65 V)

VT runs 0-3.3 V, so the threshold can be set anywhere from **-7.5 V to
+7.5 V** at the input, in 3.7 mV steps (12-bit PWM). Negative and zero
thresholds are allowed: a VR sensor is usually read near its zero crossing.

**The ADC tap and its twin (added at layout).** P also carries the ADC
divider, 100k + 150k = 250k to GND. On P alone that would shift the
threshold by about 0.5 V at the input and make the two sides' gains differ by
7 %, so N carries an identical 100k + 150k to GND (its midpoint goes
nowhere). With the same three resistors on each node, each sees

    a = (1/100k) / (1/100k + 1/22k + 1/250k) = 0.168 of its input wire
    b = (1/22k)  / (same)                    = 0.765 of VB or VT

and the threshold is still (b / a) x (VT - VB) = **4.55 x (VT - 1.65 V)**.
P and N rest at 0.765 x 1.65 = 1.26 V, and each node's source resistance is
16.8k (was 18k): hysteresis stays 70 mV at the input (HYST+ about 0.77 V), and
the filter corners move up about 7 % (220p: 21.5 kHz, 2n2: 2.15 kHz).

- **Differential.** Both wires come in through the same network, so a
  2-wire magnetic pickup can float: the 22k pair sets its common mode near
  1.65 V, with no bias switch needed.
- **Single-ended (SE).** For one-wire signals, the SE switch ties SIG- to
  GND on the board (the same as wiring pin 3 to GND).
- **Input impedance** 122k on each wire: VR sensors and pulled-up open
  collectors don't notice it.

### Clamps and protection

Each of P and N has a **BAT46** Schottky to GND and one to +5 V. With 100k in
front, 60 V on an input pushes 0.55 mA into a clamp (Vf about 0.25 V, inside
the LM2903's -0.3 V input limit) and 36 mW into the 100k. The four clamps'
worst case, 2.2 mA, goes into the 5 V rail, which the Pico's 25 mA load
absorbs.

### Comparator

**LM2903P** (TI, DIP-8, dual: one half per channel), from +5 V, open
collector out with 4k7 to 3.3 V into the Pico. Checked (TI SLCS005):
input common mode 0 to Vcc - 1.5 V (3.5 V here); only one input needs to be
inside it for a correct output, and P can go to its 5.25 V clamp while N
(at most 0.82 x 3.3 V + the signal's share) stays inside; inputs must not go
below -0.3 V (the clamps hold -0.25 V); response about 1.3 us (1 us for the
B version), so 100 kHz has 10 us periods to spare. LM393P fits the same
holes.

- **Hysteresis:** 4.7M from the output back to P, against P's 16.8k source:
  11.8 mV at P = **70 mV at the input**. **HYST+** adds 470k in parallel:
  about **0.77 V at the input**, for noisy engine-bay signals.

### Filters

A C0G capacitor across P and N, against the 33.6k between them (16.8k each
side):

| DIP | Capacitor | Corner |
|---|---|---|
| F20k | 220 pF | 21.5 kHz |
| F2k | 2.2 nF | 2.15 kHz |
| both | 2.4 nF | 2.0 kHz |

Without either, the corner is set by the clamps' and comparator's few tens of
pF: about 300 kHz.

### Threshold: fixed or auto

- **VT** comes from a Pico PWM pin (12 bits, 30 kHz) through two 10k / 100n
  RC stages (ripple under 0.1 mV, settles in 5 ms) and an **MCP6024**
  follower (quad, DIP-14, rail-to-rail, on 3.3 V). The fourth follower
  buffers VB from a 10k / 10k divider of 3.3 V, so VB and VT are both
  ratiometric to the 3.3 V rail.
- **Fixed:** the threshold in mV at the input, set over Modbus.
- **Auto (default):** the Pico reads P through a 100k / 150k divider on its
  ADC (GP26 / GP27, 250 kS/s each), keeps the signal's recent minimum and
  maximum, and sets the threshold at a set fraction between them (default
  50 %, the midpoint). That follows a VR sensor's amplitude as it grows with
  speed, works on signals that sit on a DC offset (the job an AC-coupling
  capacitor would do), and cancels the clamps' leakage drift. Above about
  20 kHz the ADC sees less than the full swing, so the threshold sits a
  little lower: still correct, just with less noise margin.
- **No signal** (nothing for 2 s, or a swing under 0.15 V): status bit set,
  frequency 0, and the auto threshold rests at +0.5 V so noise isn't counted.

#### Auto threshold with a floating 2-wire (VR) pickup

The ADC sees only P, so the firmware has to know how the input is wired
(holding register 15 per channel). Referenced to GND (SE on, or SIG- on the
sensor's ground), N doesn't move and

    P = a x SIG+ + b x VB          input = (P - b x VB) / a

A floating 2-wire pickup has no ground of its own: its two wires settle
where the two 22k bias legs put them, half-way between P and N, so P
carries **half** the signal and also follows VT (the threshold it is
trying to set). With g = (1/22k) / (1/22k + 1/250k) = 0.919:

    P + N = g x (VB + VT)              (the pickup's common mode)
    P - N = a x input - b x (VT - VB)   (what the comparator sees; same threshold as above)
    P     = g (VB + VT) / 2 + a x input / 2 - b (VT - VB) / 2

    input = [2 (P - b x VB) - (g - b)(VB + VT)] / a

Using the grounded formula on a floating pickup would read half the swing
plus 0.458 x (VB + VT): the auto threshold would chase itself up to about
**+1.7 V** at the input and miss a slow, weak VR signal altogether (found in
the 2026-12-04 review). The firmware uses the second formula when holding
15 is 1, and VT is known because the firmware sets it.

**Wiring check:** with no signal, the firmware steps VT by 1 V and watches
P. Grounded, P doesn't move; floating, it moves (g - b) / 2 x 1 V = 77 mV
(46 mV, about 57 ADC counts, at the ADC). If that disagrees with holding 15,
status bit 6 is set, so a VR pickup left on the grounded setting shows up
on the test tool instead of just reading low.

### Pull-ups and sensor power

| DIP | What | Current |
|---|---|---|
| PU12 | 2k2 from SIG+ to V+ (about 13.4 V) | 6 mA into a shorted or sinking sensor |
| PU5 | 4k7 from SIG+ to +5 V | 1 mA |

- **Sensor power** (pin 1): a 3-pin jumper picks **V+ (12 V)** or **+5 V**,
  through a **Bourns MF-R010** PTC (checked: 100 mA hold, 200 mA trip, 60 V,
  radial 5.1 mm). A shorted sensor cable trips it; it resets when the short
  is gone.
- **DIP switch:** a 6-way through-hole slide switch, **CTS 206-6ST**
  (checked: in production; 50 mA / 24 V DC switching, 50 V DC across an
  open contact). Every position carries 6 mA or less.

## DIP switch per channel (6 positions)

| # | Name | On |
|---|---|---|
| 1 | SE | SIG- to GND (single-wire signals) |
| 2 | PU12 | 2k2 pull-up to V+ |
| 3 | PU5 | 4k7 pull-up to +5 V |
| 4 | F20k | 20 kHz filter |
| 5 | F2k | 2 kHz filter |
| 6 | HYST+ | about 0.7 V of hysteresis instead of 70 mV |

OUT PU was position 7 in the draft. The outputs are on the right edge and the
switches on the left, so it moved to a jumper beside J3 (JP5 / JP6, below):
on the switch, each output would have run right across the board.

## Pulse output

Per channel: **BC337** (45 V, 800 mA) with 1k base drive from a Pico pin
(2.6 mA: saturates at 100 mA), an **MF-R010** PTC in the collector, out on J3.
Open collector, **30 V, 100 mA max**; the OUT PU jumper (JP5 for OUT1, JP6
for OUT2) adds 2k2 to V+ for a 0 / 12 V square wave, for gauges that need
one. Not for inductive loads (use a relay board for those).

The firmware drives it from PIO:

- **Follow:** the input's frequency times a ratio (for example 4 pulses per
  turn in, 2 out: a 4-cylinder tach signal for a gauge set to 8 cylinders),
  with a set duty cycle.
- **Fixed:** a set frequency, for testing a gauge or the other channel.
- **Off.**

## Measuring

Each comparator output goes to one Pico pin, read two ways at once:

- A **PIO state machine** times every period and high time to 8 ns
  (125 MHz): frequency, period and duty cycle by reciprocal counting, so
  0.1 Hz reads as exactly as 10 kHz.
- A **PWM slice in edge-count mode** (the pin is a slice's B input) counts
  every pulse in hardware, for the total and for high frequencies.

Readings (per channel): frequency, RPM (pulses per turn set per channel),
period, duty cycle, pulse total (and scaled total: pulses per litre /
gallon), the signal's min / max at P, the threshold in use. Averaging over N
periods or a set time is a setting.

The pulse total is saved to flash every 5 minutes and on the Modbus / USB
`SAVE` command (flash wear: about 100,000 erases a sector, rotated over the
sectors of a reserved block, so years at a 5-minute interval).

## Pico pins (as laid out)

The layout moved the threshold PWMs and the output drives to the Pico's right
column, next to U3 and the outputs; the inputs and LEDs stay on the left.

| GP | Use |
|---|---|
| 10, 11 | CH1, CH2 pulse LEDs |
| 13 | CH1 comparator: PWM 6B count + PIO |
| 15 | CH2 comparator: PWM 7B count + PIO |
| 16, 17, 18 | RS485 DE, RX, TX (series block) |
| 19, 20 | OUT1, OUT2 (BC337 bases) |
| 21 | VT1: PWM 2B |
| 22 | VT2: PWM 3A |
| 26, 27 | ADC: P1, P2 (100k / 150k) |
| 28 | ADC: V+ through 47k / 10k + 100n (the 12 V supply, for status) |
| 25 | Pico LED: heartbeat |

GP0-9, GP12 and GP14 are spare. The PWM slices in use (2, 3 for the
thresholds; 6, 7 for counting) don't clash.

## Protection (BOARD_SERIES.md 3b)

Target: **SIG+ / SIG- survive +/-60 V DC** on either wire, board on or
off; signals up to +/-30 V in normal use (the DIP switch's 50 V open-contact
rating).

| Connection | Protection | N1 board off, live | N2 12 V reversed | N3 swapped | N4 short to GND |
|---|---|---|---|---|---|
| SIG+, SIG- (J1/J2 pins 2, 3) | 100k, BAT46 to GND and +5 V | 0.55 mA per wire into the unpowered 5 V rail (2.2 mA worst case: not enough to start the Pico); nothing hot | D80 blocks; a sensor grounded to the chassis then carries the reversed chain's current until its 3 A fuse blows (`../DESIGN.md` section 10) | SIG+ / SIG- swapped: a VR sensor reads the same frequency (the edge moves a little); a single-ended signal with SE on and swapped reads nothing | Reads no signal. With PU12 on: 6 mA through the 2k2 |
| PWR (pin 1) | MF-R010 100 mA | - | D80 blocks; a sensor grounded to the chassis then carries the reversed chain's current until its 3 A fuse blows (`../DESIGN.md` section 10) | PWR and GND swapped (plug reversed): the PTC trips. PWR on SIG+: 100k limits it | PTC trips, resets afterwards |
| OUT1, OUT2 (J3) | MF-R010 in the collector; BC337 45 V | Load voltage on an off transistor: nothing flows | - | OUT1 / OUT2 swapped: the wrong gauge moves | Off: nothing. On: it is already sinking. 12 V straight onto an output that's on (out of scope): the PTC trips |
| Bus J6 / J7 (12 V on pin 4, RS485) | F80 PTC 0.50 A, D80, RS485 module v2 | This board off (F80 tripped) with the bus live: fine, 12 V and A / B still pass to the next board | D80 blocks a reversed pin 4 (other ground paths: `../DESIGN.md` section 10) | A / B swapped: no comms. A mis-crimp with 12 V on A or B: the bus stops while it lasts, nothing harmed (module v2) | An overload on this board trips F80; the rest of the chain keeps running (a short on pin 4 before F80 blows the chain's fuse) |

Out of scope, recorded: with PU12 on, more than about 16 V on SIG+ drives
current back into V+ through the 2k2 (24 V: 5 mA, harmless; 60 V: 22 mA and
1 W in the 2k2, which burns). Leave PU12 off on anything that drives its own
voltage.

## Own consumption

At 5 V: Pico 25 mA, RS485 module 1 mA, LM2903 1 mA, MCP6024 0.5 mA, LEDs 3 mA,
VB divider 0.2 mA = about 30 mA (15 mA from 12 V). The power LED D90 (silk
"PWR", optional fit, R90 2k2 from V+) adds 4.4 mA at 12 V. Worst case adds both
sensor supplies at 100 mA (from 12 V directly, or 5 V through the R-78E),
both PU12 and both OUT PU pull-ups (24 mA): about **0.25 A from 12 V**.
Silkscreen: **max 0.25 A**. The 12 V comes from pin 4 of the bus connectors
(no tabs) through F80 (MF-R050, 0.50 A hold, 0.32 A at 60 C: 1.25 x the
0.25 A maximum in a hot bay; 7.9 mm wide, so the 8.0 x 5.0 mm outline) and
D80 1N5822 to V+; an overload here trips F80 and the rest of the chain
keeps running.

## Connectors

- **J1, J2: JST-XH 4-pin** per channel: **1 PWR, 2 SIG+, 3 SIG-, 4 GND**. A
  3-wire Hall sensor uses 1, 2, 4 (SE on); a 2-wire VR pickup uses 2, 3.
- **J3: JST-XH 3-pin**: **1 OUT1, 2 OUT2, 3 GND**.
- **J6, J7: JST-XH 4-pin bus** at the series positions (right edge):
  **1 A, 2 B, 3 GND, 4 +12 V**, straight through. No 12 V tabs.
- **LEDs:** one per channel, blinking with the pulses (below 10 Hz every
  pulse; above, a steady rate that says "signal present").

## Draft Modbus map (board type 9)

Per channel, channel n's registers at 20 x (n - 1) + the offset (CH1 0-19,
CH2 20-39).

| Table | Offset | Meaning |
|---|---|---|
| Input | 0 | Status: bit 0 signal present, 1 below the minimum frequency, 2 above 100 kHz, 3 swing too small for auto, 4 total saved since the last change, 5 output following, 6 input wiring doesn't match holding 15 (checked with no signal) |
| Input | 1, 2 | Frequency, mHz, u32 |
| Input | 3, 4 | RPM x 10, u32 (pulses per turn from holding 1) |
| Input | 5, 6 | Period, us, u32 |
| Input | 7 | Duty cycle, 0.1 % |
| Input | 8, 9 | Pulse total, u32 |
| Input | 10, 11 | Scaled total, x 0.001 units (pulses per unit from holding 4-5), u32 |
| Input | 12, 13 | Signal min / max at the input, mV, s16 (from P through the divider, worked out for the wiring in holding 15) |
| Input | 14 | Threshold in use, mV at the input, s16 |
| Holding | 0 | Threshold mode: 0 auto (default), 1 fixed |
| Holding | 1 | Pulses per turn, x 0.01 (1-10000, default 100 = 1.00) |
| Holding | 2 | Fixed threshold, mV at the input, s16 (-7500 to 7500, default 2500) |
| Holding | 3 | Auto threshold position, % between min and max (10-90, default 50) |
| Holding | 4, 5 | Pulses per unit for the scaled total, x 0.001, u32 |
| Holding | 6 | Averaging: periods per reading (1-1000, default 1) |
| Holding | 7 | No-signal timeout, 0.1 s (1-600, default 20) |
| Holding | 8 | Output mode: 0 off, 1 follow, 2 fixed |
| Holding | 9, 10 | Output ratio (follow), out / in x 0.001, u32 (default 1000) |
| Holding | 11, 12 | Output frequency (fixed), mHz, u32 |
| Holding | 13 | Output duty cycle, 0.1 % (default 500) |
| Holding | 14 | Command (reads 0): 1 reset the total, 2 save the total now |
| Holding | 15 | Input wiring: 0 referenced to GND (SE on, or SIG- on the sensor's ground; default), 1 floating 2-wire pickup (VR, SE off) |

Board-wide: input 40 = the 12 V supply, mV. Holding 0-13 and 15 of both
channels are saved in flash. USB commands as on the other boards (`R?`, `SAVE`,
`SET`, `GET`, `M`, `P`, `V?`, `?`) plus `TH n auto|mV`, `PPR n x`,
`OUT n off|follow r|fixed f`, `RESET n`, `WIRE n gnd|float`.

## Choices made (2026-12-04)

- **Two channels**, each with the full conditioning chain (instead of more,
  simpler channels).
- **Not isolated:** engine sensors share the chassis ground; protected to
  +/-60 V instead.
- **No ignition-coil input** (its 300-400 V spikes would be the only high
  voltage on the board); an inductive clamp pickup on a plug lead works on
  the normal input.
- **Pulse output per channel**, open collector 30 V / 100 mA, with a 12 V
  pull-up option (a jumper by J3, since the layout).
- **Pulse total saved every 5 minutes** and on `SAVE`; no hold-up capacitor.
- Defaults: XH connectors, 12 V / 5 V sensor power at 100 mA, +/-60 V
  inputs, 0.1 Hz-100 kHz, 2 kHz and 20 kHz filters, Modbus / USB settings
  and a pulse LED per channel.

## Checks done (2026-12-04)

- **BAT46 leakage** (ST datasheet): about 0.5 uA at 25 C and 1.5 V reverse,
  about 5 uA at 60 C. Through 16.8k that is up to 84 mV at P, but N has the
  same two clamps at the same voltage, so only the diodes' mismatch shows:
  tens of mV at P, a few hundred mV at the input when hot. The auto threshold
  measures it out; in fixed mode, don't trust thresholds under about 0.5 V on
  a hot board.
- **MCP6024-I/P** (DIP-14): active, stocked. Its load is 22k into a node
  near 1.26 V (under 0.1 mA); rail-to-rail output within about 25 mV of the
  rails, so the threshold range is +/-7.4 V rather than +/-7.5 V.
- **LM2903P** (TI, DIP-8): active, stocked, 1.3 us. Any LM2903 / LM393 in
  DIP-8 fits the same holes.
- **DIP switch:** CTS 206-6ST, in production (the draft's 8-way 206-8 is
  listed as discontinued at one distributor; the board now needs only 6).
- **BC337-40** (onsemi BC33740TA) and **BAT46** (ST, DO-35): active.
- **MF-R010** (Bourns): active; 5.1 mm leads in the 5.0 mm-pitch holes of
  the footprint used (1.0 mm holes for 0.5 mm leads).

## Layout

- **CH1 upper left, CH2 lower left**, mirror images of each other about
  y = 56.6 mm, so both channels' P and N nodes end next to U2 (under the
  Pico) with short traces. Each channel: Jn on the left edge, its DIP switch
  beside it, the front end in three columns (pull-ups and filter parts next
  to the switch, the P column, the N column), the PWR jumper and PTC by the
  connector, the LED and the comparator pull-up under the switch.
- **U3** and the threshold filters below U2; **outputs** (J3, BC337s, PTCs,
  OUT PU jumpers) top right under the 5 V supply, next to the GPIOs that
  drive them.
- Silkscreen: the front-end columns are too dense for a value beside every
  part, so their values are printed on the back under each part; the front
  carries the DIP legend and the threshold math.
