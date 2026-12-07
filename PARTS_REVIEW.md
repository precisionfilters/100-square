# 100-square parts review

Every part on the nine current boards (io16, tc4, ui2, level16, relay4, bat1, tow7, ac2, dc3): what
it does, how exact it has to be, and where values can be merged so the whole
series runs from a small, common parts kit. Counts are taken from the board
files. The rows for the parts every Pico board shares (power, RS485 socket
and connectors, power LED) count all ten Pico boards, fresh2, ohm1 and tach2
included; those three boards' own parts are in their BOMs (fresh2's ULN2803A,
box header, socket and PTC are counted here too). tilt6's 10 mm LEDs and
910R / 820R resistors are in its BOM (they don't merge with the 2k2 LED
resistors: those LEDs run at 4.5 mA); its box header is counted here.

**Status: consolidation applied 2026-12-01** (the five changes listed under
"Consolidation" below). They didn't touch the PCB layouts (the footprints
stayed the same); only values in the BOMs, schematics, READMEs and a few
silkscreen notes changed. The tables below show the parts as they are now.

## General rules for the whole series

- **Resistors:** 1/4 W metal film, 1 % or 5 %, mounted upright. Only the
  values called "critical" below need to be the stated value. Every other
  resistor works anywhere in the range given.
- **Capacitors:** ceramic (MLCC or disc), X7R or better, **50 V rated** (the
  12 V system sees spikes well above 12 V). 2.5 mm lead pitch. No
  electrolytics on the Pico boards; ac2 has one, level16 one (C1, its 100 uF
  mid-supply filter: VMID ripple with 16 wet probes stays near 1 mV), and the supplies (psu1,
  lps1) need theirs (lps1's are listed under "lps1-only parts").
- **Worst-case resistor power** is about 0.07 W (2k2 LED resistor at 14.4 V).
  On a 24 V system the 2k2 LED resistors would dissipate 0.22 W, close
  to their 1/4 W rating; use 4k7 there (already noted in the BOMs).
- **Sockets** for every DIP chip (DIP-8, DIP-16, DIP-18, DIP-28), but not for
  the resistor networks.

## Every part, by function

### Resistors

| Value | Qty (boards) | Job | How exact | Works with |
|---|---|---|---|---|
| 10k | 40 (ui2 15, tc4 8, io16 7, bat1 7, level16 2, lps1 1), + 2 per RS485 module (0805) | Input loads to GND (io16 / tc4, since 2026-12-06), pull-ups and pull-downs (on the RS485 module: RO pull-up, DE pull-down), encoder filters, I2C pull-ups, NTC pull-ups, dividers, bat1's shunt sense pair | Pull-ups: not critical. bat1 R11/R12: **keep 10k or more** (they hold the MCP3421 inside 2 mA if a sense wire is swapped; the firmware corrects the gain for 10k) | Pull-ups/downs 4k7-47k; encoder filter 4k7-22k; divider: any matched pair 4k7-47k |
| 2k2 | 20 (R90 power LED on each of the 10 Pico boards, relay4 4, tow7 6) | Indicator LEDs fed from 12 V (about 4.5 mA) | Brightness only | 1k8-3k3 at 12 V; 4k7 for 24 V systems |
| 1k | 4 (ui2 1, level16 1, lps1 2) | Backlight transistor base (ui2); common-probe drive (level16); crowbar drive (lps1) | Not critical | Base: 470-1k5. Probe drive: 470-2k2 |
| 2k7 | 2 per RS485 module (0805, 1 %) | RS485 bias, A to 3.3 V and B to GND (one always-on board per bus) | Not critical: 2-3 V idle with AC termination; must take 14.6 V across it (79 mW, 0805 125 mW) | 2k2-3k3 0805 |
| 120 | 1 per RS485 module (0805, 1 %) | RS485 termination | **Critical**: matches the cable | 100-130 (twisted pair is 100-120 ohm) |
| 47k | 16 (io16 7, tc4 8, bat1 1) | io16/tc4 input series resistors; bat1's battery-voltage divider top (with 10k: x 5.7, 0-18.8 V) | Inputs: **sets the input threshold** (about 3.9 V; see the silkscreen math) and limits the current into an unpowered Pico. Divider: not critical (calibrated in firmware) | Inputs: 33k-100k (not below 10k). Divider: 39k-56k 1 % |
| Wire link | 1 (ui2 R21) | Backlight series link | A lead offcut, unless the LCD lacks its own backlight resistor | (5 V - Vf) / I if needed |
| 10k trimmer | 1 (ui2) | LCD contrast | Not critical | 5k-20k, any 3-pin trimmer in the 3266Y footprint |

### Resistor networks

| Part | Qty | Job | How exact | Works with |
|---|---|---|---|---|
| 10k x8 bussed, SIP-9 | 1 (ui2) | Button pull-ups | Not critical | 4k7-47k bussed |
| 100k x8 bussed, SIP-9 | 2 (level16) | Probe-node bias to 1.65 V | **Sets the sensitivity range**: higher = reads poorer conductors; firmware thresholds are calibrated against it | 47k-220k |
| 10k x8 isolated, DIP-16 | 3 (ui2 1, level16 2) | Button series resistors (ui2); probe node to analog switch (level16) | Not critical | 1k-22k (10k limits a 12 V wiring mistake to under 1 mA) |

### Capacitors

| Value | Qty | Job | How exact | Works with |
|---|---|---|---|---|
| 100n | 52 (lps1 3, level16 18), + 1 per RS485 module (0805) | Decoupling at every chip; input filters (io16/tc4); probe DC blocks (level16); shunt, voltage and NTC filters (bat1); regulator output | Not critical | Decoupling 100n-1u; input filter 47n-220n (with the 10k it sets about a 1 ms filter); probe DC block 47n-470n |
| 10n | 10 (tc4 4, ui2 6) | Across each thermocouple input (MAX31855 datasheet value); encoder filters | Thermocouple: **use 10n** (datasheet). Encoder: not critical | Encoder filter 4n7-47n |
| 1u | 7 (one per Pico board, plus 1 on level16) | Regulator input; common-probe DC block (level16; its mid-supply filter is a 100 uF electrolytic) | Not critical | Regulator input 330n-1u or more; others 1u-4u7, X7R 50 V |

### Semiconductors

| Part | Qty | Job | Works with |
|---|---|---|---|
| Raspberry Pi Pico | 6 | Controller | Original Pico or Pico W (RP2040). **Not** Pico 2 (RP2350 input erratum E9) |
| ULN2803A | 6 | 8-channel sinking output driver | ULN2803A from any maker (TI, ST, Toshiba ULN2803APG). TBD62083APG is a lower-drop drop-in |
| THVD2410 | 1 per RS485 module | 3.3 V RS485 transceiver, SOIC-8 on the module (`rs485mod/`, v2); the Pico boards have only its socket (U4) | THVD2410DR (TI): A / B +-70 V, fail-safe. **Not** SP3485 / MAX3485 / SN65HVD308x: none survive 12 V on A or B, a real fault with the bus-powered connector |
| SM24CANB | 1 per RS485 module | TVS on A and B: 24 V stand-off, 50 V clamp | SM24CANB-02HTG (Littelfuse), SOT-23. **Not** SM712 (conducts from 13.3 V) |
| MCP23017-E/SP | 1 | I2C expander (ui2) | DIP version only for this footprint |
| 74AHCT541 | 1 | Display level buffer, 3.3 V in, 5 V out (ui2) | SN74AHCT541N, 74AHCT541 in DIP-20 from any maker. **Not** 74HCT541 (its input clamps would feed the Pico's 3.3 V into the unpowered 5 V rail on USB power), **not** 74HC541 (needs 3.5 V highs at 5 V) |
| 74HC4051 | 2 | 8-channel analog switch (level16, one per probe bank) | 74HC4051 or CD74HC4051 (not the 4000-series CD4051: higher on-resistance at 3.3 V) |
| MAX31855KASA+ | 4 | Type-K thermocouple converter (tc4) | K version only (the letter is the thermocouple type) |
| MCP3421A0T-E/CH | 1 | 18-bit ADC across the battery shunt (bat1), I2C 0x68 | MCP3421A1-A7 work with a firmware address change. SOT-23-6, the one surface-mount part on bat1 |
| BC337 | 1 | Backlight switch (ui2) | BC337-25/-40, 2N4401 (same TO-92 pinout: check C-B-E order) |
| R-78E5.0-0.5 | 10 (U5 on every Pico board) | 12 V to 5 V for the Pico: switching module, 7805 pinout, 10.4 mm tall, no heatsink, low self-draw | R-78E5.0-1.0, Traco TSR 0.5-2450. A TO-220 7805 fits the holes in a pinch (standing, 19 mm tall, triples bat1's battery drain) |
| 1N4001 | 15 (D81 on the 10 Pico boards, relay4 4, lps1 1) | Reverse protection for the regulators (lps1: D5, an LM338 protection diode; D6 is a 1N5401); relay coil flyback (relay4) | 1N4002-1N4007 |
| 1N5819 | 11 (D82 on the 10 Pico boards, ohm1 D6) | 5 V into Pico VSYS (OR'd with USB); ohm1 D6 AVDD -> 9 V | Any 1 A Schottky, 20 V or more (SB120, SR1100) |
| 1N5822 | 12 (D80 on each Pico board, D1 on relay4, D9 on lps1) | Reverse-polarity protection in series with +12 V (D80; D1 on relay4), up to io16's 2.2 A; lps1 D9 holds its output above -0.5 V | 1N5820/5821, SB340-SB360, any 3 A Schottky in DO-201AD. Not a 1N4001-type: it drops twice as much |
| 3V3 Zener | 15 (io16 7, tc4 8) | Input clamp | BZX55C3V3, BZX79-C3V3, 1N5226B: DO-35 only. **Not** 1N4728A (DO-41: its leads, up to about 0.86 mm, don't fit the 0.8 mm holes) |
| 3 mm LED | 16 (D90 power LED on each Pico board, optional fit; relay4 4; lps1 2, green OUT and red FUSE) | Indicators. The I/O boards' per-channel LEDs were dropped 2026-12-06 (io16 23, tc4 16, bat1 8, level8 8) | Any 3 mm LED. Red is brightest at low current |
| PTC, radial, 5.1 mm leads | 10: Bourns MF-R025 x 2 (level16, dc3), MF-R040 x 6 (F80 on ac2, ohm1; F81 on io16, tc4, ui2, bat1), MF-R050 x 2 (tach2, fresh2) | F80: each bus-fed board's fuse on the bus's 12 V; F81: a pass-through board's GND to the bus GND (hold at 60 C at least 1.25 x the board's maximum: a PTC holds about 65 % of its rating at 60 C) | Littelfuse 30R025 / 30R040 / 30R050, any radial PTC of 30 V or more with the same hold current and derating |
| 1N4148 | 6 (tow7) | Blocks reverse voltage from each line LED | 1N914, any small-signal diode of 75 V or more. Not 1N4001: its leads don't fit the 0.8 mm holes |
| 1N5408 | 1 (tow7 D7) | Brake-magnet freewheel, GND to BRAKE | 1N5406-1N5408, any 3 A rectifier of 600 V or more in DO-201AD |
| BAT46 | 9 (dc3) | Hold each INA228 input above -0.3 V | Any 100 V small Schottky in DO-35. Not BAT85 / BAT43 (30 V) |
| 5 mm LED, coloured | 6 (tow7) | Line indicators, colour-coded: blue brake, green tail, red +12V AUX, amber turns, white reverse | Any 5 mm LED; diffused reads best in daylight |

### Connectors and mechanical

| Part | Qty | Notes |
|---|---|---|
| 2x10 shrouded box header, 2.54 mm | 14 | One part for every bank on every board |
| 2x8 shrouded box header, 2.54 mm | 1 | ui2 J11 display (keyed; 16-way IDC ribbon soldered at the display) |
| JST XH B4B-XH-A | 20 | RS485 + 12 V bus (2 per Pico board: 1 A, 2 B, 3 GND, 4 +12 V); cable side XHP-4 + SXH-001T-P0.6, 2-pair 22 AWG stranded |
| JST XH B3B-XH-A | 3 | bat1 shunt input, ac2 CT inputs (2); cable side XHP-3 |
| JST XH B2B-XH-A | 2 | NTC thermistors (bat1); cable side XHP-2 |
| JST XH B5B-XH-A | 2 | Encoders (ui2); cable side XHP-5 |
| 6.35 mm (1/4") PCB quick-connect tab, Keystone 1287-ST (12 V input) | 10 | J5 (+12 V) and J50 (GND) on io16, tc4, ui2, bat1 and relay4 (the bus-fed Pico boards take 12 V on the bus connector) |
| Pin header strip, 2.54 mm | - | On each RS485 module: 1x2 TERM and 2x2 BIAS cut from one 2x40 strip; the plug, 2 x 1x4, cut from a 1x40 strip (a 2x40 won't split into rows) |
| RS485 module socket (U4) | 2 per Pico board | 1x4 female header, 2.54 mm, 8.5 mm tall (e.g. Sullins PPPC041LFBN-RC), two on the DIP-8 pattern in 1.0 mm holes; the module's plug is standard square-pin header. A DIP-8 transceiver still plugs in |
| Jumper shunts, 2.54 mm | - | 3 per RS485 module (TERM + 2 x BIAS) |
| DIP sockets | 8-pin x2 (ohm1 U6, tach2 U2), 16-pin x2, 18-pin x6, 28-pin x1 | U4 (the RS485 module) uses female headers, not a DIP socket |
| T9A relay (T9AS1D22-12) | 4 | relay4 only |
| Omega PCC-SMP-K socket | 4 | tc4 only |
| 200 A / 75 mV shunt | 1 | bat1, off-board in the battery negative |
| 10k B3950 NTC with ring lug | 2 | bat1, off-board |
| 6.35 mm (1/4") PCB quick-connect tab, Keystone 1287-ST | 20 | tow7 terminals. Plain 1287 fits the same holes. Same 6.35 mm size as relay4's relay tabs, so one receptacle and one crimper cover both boards |
| 6.35 mm female receptacle, fully insulated, 12-10 AWG | 20 (+ 8 for relay4 loads) | Off-board, crimped on 12 AWG GXL/TXL wire |
| ATO/ATC PCB fuse holder (Littelfuse 178.6165) | 3 (+ 4 on lps1) | tow7; rated 20 A or more. Fit Type I auto-reset breakers: 1 x 20 A, 2 x 10 A. lps1: F1 takes a plain 5 A fuse (never a breaker: the crowbar must blow it), F2-F4 fuses sized per load |
| M3 standoffs + screws | 4 per board | Series-standard holes |

## Consolidation (applied 2026-12-01)

Five value changes took seven single-use lines out of the kit. None changed a
footprint or the PCB layout.

| # | Change | Why it's safe | Effect |
|---|---|---|---|
| 1 | ui2 R1, R2 (I2C pull-ups) **4k7 -> 10k** | A short on-board I2C bus at 100-400 kHz: 10k with about 20 pF rises in about 0.2 us, well inside the 0.3-1 us limits | Removes 4k7 |
| 2 | ui2 RN2 (button series) **1k isolated -> 10k isolated** | The MCP23017 input draws under 1 uA, so 10k drops under 10 mV. A 12 V wiring mistake now pushes under 1 mA into the chip instead of about 9 mA | Same DIP-16 network as level8; removes the 1k pack |
| 3 | level8 R11-R18 (LED resistors; LEDs since removed) **470 -> 1k** | Indicator current drops from about 2.5 mA to about 1.3 mA. Still clearly visible indoors with ordinary red LEDs | Removes 470 |
| 4 | Regulator input caps C81 on io16, tc4, ui2, level8 **330n -> 1u** | More input capacitance only helps the regulator; same 2.5 mm MLCC | Removes 330n (1u is already stocked for level8) |
| 5 | ui2 R21, R22 **0R -> wire link** | They are only links | Removes the 0R part |

The whole series now uses:

- **Resistors:** 10k, 47k, 2k2, 1k (plus 2k7 and 120 in 0805, on the RS485 module only).
- **Resistor networks:** 10k bussed SIP-9, 100k bussed SIP-9, 10k isolated DIP-16.
- **Capacitors:** 100n, 10n, 1u (all 50 V X7R).
- **Diodes:** 1N4001, 1N5819, 1N5822, 3V3 Zener, 3 mm LED.

**ac2-only parts** (all needed by the mains measurement, none replaceable by
a kit value): AMC3330 x 2, MCP3208, LM4040AIZ-2.5 (TO-92), 1.1M high-voltage
resistors x 4, 10k 0.1 % x 2, CT dividers 10k 1 % x 2 and 15k 1 % x 2, 22k, 3k3, 47k, disc capacitors (1n C0G,
1n, 100n, 1u), a 10u electrolytic. See `ac2/bom_ac2.csv`.

**dc3-only parts:** 3 x INA228 (VSSOP-10) on MSOP-10 to DIP-10 adapters in
1x5 female headers, 3 x 5 mR 3 W shunt (TT OAR3-R005FI, 15.24 mm leads),
3 x P6KE68A TVS, nine 10R, nine BAT46 clamps and one 4k7 pair, and six more 1287-ST tabs for
the channels. See `dc3/bom_dc3.csv`.

**fresh2-only parts** (the tank sensors' front end and the tilt sensor):
MCP3424-E/SL (18-bit 4-channel I2C ADC, SOIC-14, address 0x68 with Adr0 /
Adr1 to GND; the MCP3428 has the same pins but only 16 bits, and the
firmware uses 18-bit conversions), Murata SCL3300-D01 (3-axis
inclinometer, DFL-12, MSL3: bake it if the bag has been open, no conformal
coating near it; nothing else does its job in a hand-solderable package),
4 x 20k 1 % and 4 x 10k 1 % metal film (the /3 dividers: the ratio sets the
reading, so 1 % or better; the kit's 10k is not enough unless it is 1 %),
2 x 4k7 (I2C pull-ups; 2k2-10k work), a Bourns MF-R010 PTC (sensor 5 V),
three JST XH 3-pin and one 2-pin connector, and four 100n X7R MLCCs at the
SCL3300's pins. Its 47k, 3V3 Zener and the other 100n come from the kit.
See `fresh2/bom_fresh2.csv`.

**lps1-only parts** (the linear supply; none of them replaceable by a kit
value): LM338T (TO-220, on an off-board 0.7 C/W heatsink with a mica kit),
BT152-600R SCR (sized for the crowbar's 200-380 A pulse), TL431ACLP,
BC327-40, a 1N5401 (D6: 200 A surge), 4 x SB560 (5 A Schottky, DO-201AD),
2 x 10,000 uF 35 V snap-in (25 mm, 10 mm pitch), 470 uF 25 V, 10 uF 25 V;
1 % resistors 120, 360, 390, 270, 2k67, 3k40, 3k01, 2k00; 100, 1k5, 4k7
(two, one of them 0.5 W); 1x2 headers and shunts (JP1-JP5); nine
1287-ST tabs. Off board: a 120 V toroid (100-120 VA), an IEC inlet with
switch and fuse holder, a T1.6A fuse. Its 10k, two 1k, three 100n, one
1N4001, a 1N5822 and two LEDs come from the kit (counted above). See
`lps1/bom_lps1.csv`.

**Optional, not recommended now:**
- **relay4's 1N5822 -> 1N5819.** It fits the holes and carries the 0.7 A worst case, but runs warm; the 3 A part has margin for a 12 V bus.

## Series starter kit (one of every board)

| Part | Qty in one set | Buy |
|---|---|---|
| 10k 1/4 W | 40 | 100 |
| 2k2 1/4 W | 20 | 50 |
| 1k 1/4 W | 4 | 10 |
| 47k 1/4 W 1 % | 16 | 25 |
| 100n 50 V X7R | 43 | 100 |
| 10n 50 V X7R | 10 | 25 |
| 1u 50 V X7R | 7 | 10 |
| 3 mm red LED (+ 1 green for lps1) | 16 | 25 |
| PTC MF-R025 / MF-R040 / MF-R050 | 2 / 6 / 2 | 5 / 10 / 4 |
| JST XH B4B-XH-A + XHP-4 | 20 + cables | 25 + 25 |
| 3V3 Zener | 15 | 25 |
| 1N4001 / 1N5819 | 15 / 11 | 25 / 15 |
| 2x10 shrouded header | 14 | 20 |
| RS485 module, per module | THVD2410DR, SM24CANB; 0805: 2 x 10k, 2 x 2k7, 120 1 %, 2 x 100n 50 V; 1x2 + 2x2 header, 3 shunts, 2 x 1x4 male header (the plug) | one set per Pico board, plus spares |

Order one or two spares of each IC, and of the sockets.

## On hand, not used yet

Parts already in the drawer. Check this list before choosing a new part for a
future board.

| Part | What it is | Where it fits | Not for |
|---|---|---|---|
| TIP120 (several) | NPN Darlington, TO-220: 60 V, 5 A, gain about 1000. Drops about 1 V when on at small currents and about 2 V at 3 A; about 2 W with no heatsink | A DC load above an output channel's 300 mA, up to a couple of amps: a fan or a small pump, or PWM speed control (relay4 can't do that). From a Pico GPIO, a 1k base resistor gives about 0.5-1 A of load current. From an OUT-SINK channel, the channel pulls low, so it needs a pull-up to the base, and the logic is inverted. Add a flyback diode across an inductive load; above about 1 A, add a heatsink | Power paths (psu1's FET switches: too much drop and heat), small-signal spots where a BC337 does it (ui2 backlight, tach2 pulse outputs), or as a ULN2803A replacement |
