# 100-square parts review

Every part on the eight current boards (io16, tc4, ui2, level8, relay4, bat1, tow7, ac2): what
it does, how exact it has to be, and where values can be merged so the whole
series runs from a small, common parts kit. Counts are taken from the board
files.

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
  electrolytics anywhere in the series.
- **Worst-case resistor power** is about 0.07 W (2k2 LED resistor at 14.4 V).
  On a 24 V system the 2k2 output-LED resistors would dissipate 0.22 W, close
  to their 1/4 W rating; use 4k7 there (already noted in the BOMs).
- **Sockets** for every DIP chip (DIP-8, DIP-16, DIP-18, DIP-28), but not for
  the resistor networks.

## Every part, by function

### Resistors

| Value | Qty (boards) | Job | How exact | Works with |
|---|---|---|---|---|
| 10k | 47 (io16 9, tc4 10, ui2 17, level8 4, bat1 7) | Pull-ups and pull-downs, input series resistors, encoder filters, I2C pull-ups, NTC pull-ups, dividers | Pull-ups: not critical. Input series on io16/tc4: **sets the input threshold** (see the silkscreen math) | Pull-ups/downs 4k7-47k; encoder filter 4k7-22k; divider: any matched pair 4k7-47k |
| 2k2 | 57 (io16 23, tc4 16, relay4 4, bat1 8, tow7 6) | Indicator LEDs fed from 12 V (about 4.5 mA) | Brightness only | 1k8-3k3 at 12 V; 4k7 for 24 V systems |
| 1k | 13 (ui2 2, level8 9, bat1 2) | Backlight transistor base (ui2); common-probe drive and troubleshooting LEDs from 3.3 V, about 1.3 mA (level8); shunt sense filter (bat1) | Not critical (bat1's pair is calibrated out) | Base: 470-1k5. Probe drive: 470-2k2. LEDs: 470-1k. Shunt filter: a matched pair 470-2k2 |
| 390 | 10 (one pair per Pico board) | RS485 bias, A to 3.3 V and B to GND | **Semi-critical**: must give at least 0.2 V across A-B with both bus ends terminated | 330-430. Not 470 or higher (falls below 0.2 V) |
| 120 | 5 | RS485 termination | **Critical**: matches the cable | 100-130 (twisted pair is 100-120 ohm) |
| 47k | 1 (bat1 R15) | Battery-voltage divider top (with 10k: x 5.7, 0-18.8 V) | Not critical (calibrated in firmware) | 39k-56k 1 %. Kept on purpose: a divider from kit values (10k/2k2) would draw 1.2 mA from the battery around the clock, 47k/10k draws 0.25 mA |
| Wire link | 2 (ui2 R21, R22) | Backlight series link | A lead offcut, unless the LCD lacks its own backlight resistor | (5 V - Vf) / I if needed |
| 10k trimmer | 2 (ui2) | LCD contrast | Not critical | 5k-20k, any 3-pin trimmer in the 3266Y footprint |

### Resistor networks

| Part | Qty | Job | How exact | Works with |
|---|---|---|---|---|
| 10k x8 bussed, SIP-9 | 1 (ui2) | Button pull-ups | Not critical | 4k7-47k bussed |
| 100k x8 bussed, SIP-9 | 1 (level8) | Probe-node bias to 1.65 V | **Sets the sensitivity range**: higher = reads poorer conductors; firmware thresholds are calibrated against it | 47k-220k |
| 10k x8 isolated, DIP-16 | 2 (ui2, level8) | Button series resistors (ui2); probe node to analog switch (level8) | Not critical | 1k-22k (10k limits a 12 V wiring mistake to under 1 mA) |

### Capacitors

| Value | Qty | Job | How exact | Works with |
|---|---|---|---|---|
| 100n | 44 | Decoupling at every chip; input filters (io16/tc4); probe DC blocks (level8); shunt, voltage and NTC filters (bat1); regulator output | Not critical | Decoupling 100n-1u; input filter 47n-220n (with the 10k it sets about a 1 ms filter); probe DC block 47n-470n |
| 10n | 10 (tc4 4, ui2 6) | Across each thermocouple input (MAX31855 datasheet value); encoder filters | Thermocouple: **use 10n** (datasheet). Encoder: not critical | Encoder filter 4n7-47n |
| 1u | 7 (one per Pico board, plus 2 on level8) | Regulator input; mid-supply filter and common-probe DC block (level8) | Not critical | Regulator input 330n-1u or more; others 1u-4u7, X7R 50 V |

### Semiconductors

| Part | Qty | Job | Works with |
|---|---|---|---|
| Raspberry Pi Pico | 5 | Controller | Original Pico or Pico W (RP2040). **Not** Pico 2 (RP2350 input erratum E9) |
| ULN2803A | 5 | 8-channel sinking output driver | ULN2803A from any maker (TI, ST, Toshiba ULN2803APG). TBD62083APG is a lower-drop drop-in |
| SP3485 | 5 | 3.3 V RS485 transceiver | SP3485CP/EN, MAX3485, SN65HVD3082E (standard 8-pin pinout, 3.3 V) |
| MCP23017-E/SP | 1 | I2C expander (ui2) | DIP version only for this footprint |
| 74HC4051 | 1 | 8-channel analog switch (level8) | 74HC4051 or CD74HC4051 (not the 4000-series CD4051: higher on-resistance at 3.3 V) |
| MAX31855KASA+ | 4 | Type-K thermocouple converter (tc4) | K version only (the letter is the thermocouple type) |
| MCP3421A0T-E/CH | 1 | 18-bit ADC across the battery shunt (bat1), I2C 0x68 | MCP3421A1-A7 work with a firmware address change. SOT-23-6, the one surface-mount part on bat1 |
| BC337 | 2 | Backlight switch (ui2) | BC337-25/-40, 2N4401 (same TO-92 pinout: check C-B-E order) |
| R-78E5.0-0.5 | 5 (io16, tc4, level8, bat1, ac2) | 12 V to 5 V for the Pico: switching module, 7805 pinout, 10.4 mm tall, no heatsink, low self-draw | R-78E5.0-1.0, Traco TSR 0.5-2450. A TO-220 7805 fits the holes in a pinch (standing, 19 mm tall, triples bat1's battery drain) |
| R-78E5.0-1.0 | 1 (ui2) | 12 V to 5 V, 1 A, for two LCD backlights | Traco TSR 1-2450; not a 7805 here (it would need a heatsink) |
| 1N4001 | 9 | Reverse protection for the regulators; relay coil flyback (relay4) | 1N4002-1N4007 |
| 1N5819 | 5 | 5 V into Pico VSYS (OR'd with USB) | Any 1 A Schottky, 20 V or more (SB120, SR1100) |
| 1N5822 | 6 (one per board with a 12 V input) | Reverse-polarity protection in series with +12 V (D80; D1 on relay4), up to io16's 2.2 A | 1N5820/5821, SB340-SB360, any 3 A Schottky in DO-201AD. Not a 1N4001-type: it drops twice as much |
| 3V3 Zener | 15 (io16 7, tc4 8) | Input clamp | BZX55C3V3, BZX79-C3V3, 1N5226B, 1N4728A |
| 3 mm LED | 59 | Indicators | Any 3 mm LED. Red is brightest at low current |
| 1N4148 | 6 (tow7) | Blocks reverse voltage and brake-magnet spikes from each line LED | 1N914, any small-signal diode of 75 V or more. Not 1N4001: its leads don't fit the 0.8 mm holes |
| 5 mm LED, coloured | 6 (tow7) | Line indicators, colour-coded: blue brake, green tail, red +12V AUX, amber turns, white reverse | Any 5 mm LED; diffused reads best in daylight |

### Connectors and mechanical

| Part | Qty | Notes |
|---|---|---|
| 2x10 shrouded box header, 2.54 mm | 11 | One part for every bank on every board |
| JST XH B3B-XH-A | 15 | RS485 (2 per Pico board), bat1 shunt input, ac2 CT inputs (2); cable side XHP-3 + SXH-001T-P0.6 |
| JST XH B2B-XH-A | 2 | NTC thermistors (bat1); cable side XHP-2 |
| JST XH B5B-XH-A | 2 | Encoders (ui2); cable side XHP-5 |
| 6.35 mm (1/4") PCB quick-connect tab, Keystone 1287-ST (12 V input) | 12 | J5 (+12 V) and J50 (GND) on every board except tow7 |
| Pin header strip, 2.54 mm | - | 1x2 TERM and 2x2 BIAS (5 boards), 1x16 LCD (ui2): cut from one 2x40 and one 1x40 strip |
| Jumper shunts, 2.54 mm | 15 | 3 per Pico board (TERM + 2 x BIAS) |
| DIP sockets | 8-pin x5, 16-pin x1, 18-pin x5, 28-pin x1 | |
| T9A relay (T9AS1D22-12) | 4 | relay4 only |
| Omega PCC-SMP-K socket | 4 | tc4 only |
| 200 A / 75 mV shunt | 1 | bat1, off-board in the battery negative |
| 10k B3950 NTC with ring lug | 2 | bat1, off-board |
| 6.35 mm (1/4") PCB quick-connect tab, Keystone 1287-ST | 19 | tow7 terminals. Plain 1287 fits the same holes. Same 6.35 mm size as relay4's relay tabs, so one receptacle and one crimper cover both boards |
| 6.35 mm female receptacle, fully insulated, 12-10 AWG | 19 (+ 8 for relay4 loads) | Off-board, crimped on 12 AWG GXL/TXL wire |
| ATO/ATC PCB fuse holder (Littelfuse 178.6165) | 3 | tow7; rated 20 A or more. Fit Type I auto-reset breakers: 1 x 20 A, 2 x 10 A |
| M3 standoffs + screws | 4 per board | Series-standard holes |

## Consolidation (applied 2026-12-01)

Five value changes took seven single-use lines out of the kit. None changed a
footprint or the PCB layout.

| # | Change | Why it's safe | Effect |
|---|---|---|---|
| 1 | ui2 R1, R2 (I2C pull-ups) **4k7 -> 10k** | A short on-board I2C bus at 100-400 kHz: 10k with about 20 pF rises in about 0.2 us, well inside the 0.3-1 us limits | Removes 4k7 |
| 2 | ui2 RN2 (button series) **1k isolated -> 10k isolated** | The MCP23017 input draws under 1 uA, so 10k drops under 10 mV. A 12 V wiring mistake now pushes under 1 mA into the chip instead of about 9 mA | Same DIP-16 network as level8; removes the 1k pack |
| 3 | level8 R11-R18 (LED resistors) **470 -> 1k** | Indicator current drops from about 2.5 mA to about 1.3 mA. Still clearly visible indoors with ordinary red LEDs | Removes 470 |
| 4 | Regulator input caps C81 on io16, tc4, ui2, level8 **330n -> 1u** | More input capacitance only helps the regulator; same 2.5 mm MLCC | Removes 330n (1u is already stocked for level8) |
| 5 | ui2 R21, R22 **0R -> wire link** | They are only links | Removes the 0R part |

The whole series now uses:

- **Resistors:** 10k, 2k2, 1k, 390, 120, plus one 47k on bat1.
- **Resistor networks:** 10k bussed SIP-9, 100k bussed SIP-9, 10k isolated DIP-16.
- **Capacitors:** 100n, 10n, 1u (all 50 V X7R).
- **Diodes:** 1N4001, 1N5819, 1N5822, 3V3 Zener, 3 mm LED.

**ac2-only parts** (all needed by the mains measurement, none replaceable by
a kit value): AMC3330 x 2, MCP3208, LM4040AIZ-2.5 (TO-92), 1.1M high-voltage
resistors x 4, 10k 0.1 % x 2, 1k5 1 %, 22k, 3k3, 47k, disc capacitors (1n C0G,
1n, 100n, 1u), a 10u electrolytic. See `ac2/bom_ac2.csv`.

**Optional, not recommended now:**
- **relay4's 1N5822 -> 1N5819.** It fits the holes and carries the 0.7 A worst case, but runs warm; the 3 A part has margin for a 12 V bus.

## Series starter kit (one of every board)

| Part | Qty in one set | Buy |
|---|---|---|
| 10k 1/4 W | 47 | 100 |
| 2k2 1/4 W | 57 | 100 |
| 1k 1/4 W | 13 | 25 |
| 390 1/4 W | 10 | 25 |
| 120 1/4 W | 5 | 10 |
| 47k 1/4 W 1 % | 1 | 10 |
| 100n 50 V X7R | 44 | 100 |
| 10n 50 V X7R | 10 | 25 |
| 1u 50 V X7R | 7 | 10 |
| 3 mm red LED | 59 | 100 |
| 3V3 Zener | 15 | 25 |
| 1N4001 / 1N5819 | 9 / 5 | 25 / 10 |
| 2x10 shrouded header | 11 | 20 |

Order one or two spares of each IC, and of the sockets.
