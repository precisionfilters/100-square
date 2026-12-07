# 100-square PSU1 v1 (15 A backup supply)

The 12 V system's supply: 120 VAC in, about 14.9 V DC out, with a battery
that takes over with no gap when AC fails. An off-board Mean Well
**LRS-200-15** turns 120 VAC into 15 V (isolated, output negative bonded to
earth). This board passes it to the output through MOSFET switches. When AC
fails, it switches to the battery. It float-charges the battery at 13.8 V and
cuts it off below 11.6 V. The output goes through a **15 A auto-reset
breaker**.

No Pico and no banks: seven LEDs show what it's doing. There is **no mains
on this board**: 120 VAC goes only to the supply's own terminals. The board
uses the series outline and M3 holes, and all parts are through-hole.

How it works, the thresholds, heat and protection: [DESIGN.md](DESIGN.md).

## Files

| File | What |
|---|---|
| `psu1_gerbers.zip` | Upload to JLCPCB / PCBWay: 2 layers, 1.6 mm, 1 oz copper, HASL (the bare lanes get tinned) |
| `psu1.kicad_pcb` | Board, opens in KiCad 10 |
| `psu1_schematic.pdf`, `psu1.kicad_sch` | One-page schematic (A1), generated from the board by `../lib/make_schematic.py` |
| `DESIGN.md` | Circuit, thresholds, copper, heat, protection, parts lifecycle |
| `TESTING.md` | Bring-up on bench supplies, then the 15 A load test |
| `build_psu1.py`, `silk_psu1.py` | Regenerate the board with KiCad's Python (`bash ../tools/rebuild.sh psu1`) |
| `bom_psu1.csv` | Parts list, including the supply, heatsinks, receptacles and fuses |
| `../lib/rv_series.pretty` | The tab footprint, and the TO-220 + Aavid 576802B heatsink footprint (`../lib/make_to220_heatsink_footprint.py`) |

## Tabs (Keystone 1287-ST, 1/4" quick-connect)

| Tab | Where | What |
|---|---|---|
| **J1 VIN+** | middle left, in the VIN lane | Supply +V |
| **J2 VIN-** | right edge, top | Supply -V |
| **J3 BAT+** | middle, in the BAT lane | Battery + (**20 A ATO fuse at the battery**) |
| **J4 BAT-** | right edge | Battery - |
| **J5, J6 OUT+** | right edge, lower | 12 V system + (after F1) |
| **J7, J8 OUT-** | right edge | 12 V system - |

All the negatives are the same copper (GND, a lane of its own along the right
edge). Use whichever you like.

## LEDs

| LED | Colour | On when |
|---|---|---|
| AC | green | the supply is on (VIN present) |
| OUT | green | the output (after F1) is live |
| ON BAT | yellow | running from the battery |
| CHG | yellow | charging above about 0.12 A |
| BAT OFF | red | AC is on but there is no usable battery (missing, cut off or reversed): no backup |
| BAT REV | red | the battery is wired backwards |
| FUSE | red | F1 is open (output shorted or overloaded). It needs a load on the output to light fully |

**JP1 CHARGE:** fitted = the charger runs. Pull the jumper for a battery
with its own charger, such as the RV's house bank on a converter.

## Without a battery

The board runs fine with nothing on J3 / J4. **Pull JP1.**

- On AC it works as normal: 14.9 V, up to 14 A, through F1, with the same
  LEDs.
- When AC fails, the output goes off. When AC comes back, the output
  returns about 15 ms after VIN passes 14.19 V.
- BAT OFF (red) stays lit. That's correct: it means "no backup".
- With JP1 fitted and no battery, the charger holds BAT+ at 13.8 V. The
  board then reads that as a good battery and BAT OFF goes dark. The output
  still works, but the LED misleads you. That's why JP1 comes out.
- A battery can be added later: connect it, then refit JP1 if it should be
  charged.
- The cost is the AC switch's drop: about 0.12 V and 1.8 W at 15 A. If a
  battery will never be fitted, a Mean Well supply with an inline 15 A fuse
  does the same job; the board adds only the breaker socket, LEDs and tabs.
  Then use the 12 V model, the LRS-200-12 (17 A, trims 10.2-13.8 V; set
  about 13.5 V): the 15 V model was only chosen to charge a battery.

Battery or not, keep the supply's V ADJ above about 14.4 V. Below the
14.19 V AC-OK threshold, the AC switch never closes.

## Wiring

- **Supply:** LRS-200-15. Set its 115 / 230 V switch to **115 V** before
  first power, and V ADJ to **14.9 V** at no load. AC comes in through a
  **fused C14 inlet with a switch** on the enclosure, with a **T6.3 A 250 V
  time-lag** fuse. Run the supply's FG to the inlet's earth, and a short wire
  from -V to FG (that bonds the output negative to earth; leave it off to
  float the output). The supply needs free air around it: it is fanless,
  100 % load to 50 °C.
- **Supply to board:** 12 AWG from +V to J1 and -V to J2, with insulated
  1/4" receptacles.
- **Battery:** 12 AWG to J3 / J4, with a **20 A ATO fuse in the + lead at the
  battery** (required: it protects the wire). Use a 4S LiFePO4 pack with its
  own BMS rated 20 A or more, or a lead-acid battery. Don't use a 3S Li-ion
  pack: 13.8 V overcharges it.
- **Loads:** 12 AWG from J5 / J6 and J7 / J8. Fan out with WAGO 221s, as
  tow7.
- **Optional:** the power lanes have no solder mask on top. A bare 12 AWG
  copper wire soldered along a lane adds copper, but the lanes don't need it
  at 15 A (they run 4-5 °C warm).

## Supply options (Mean Well LRS, 15 V models)

Any 15 V model in Mean Well's LRS family works with this board unchanged:
every one trims from 13.5 to 18 V, so V ADJ reaches 14.9 V, and all are
fanless, 30 mm tall, with screw terminals and hiccup-mode overload
protection. Pick by the load. Figures are from Mean Well's datasheets
(2026-12).

| Model | 15 V rating | Load on AC (charger running, 0.8 A) | F1 in the ATO socket | AC input | Size (mm) |
|---|---|---|---|---|---|
| **LRS-200-15** (default) | 14 A, 210 W | 13.2 A | 15 A breaker | 115 / 230 V switch | 215 x 115 x 30 |
| LRS-150-15 | 10 A, 150 W | 9.2 A | 10 A breaker | 115 / 230 V switch | 159 x 97 x 30 |
| LRS-150F-15 | 10 A, 150 W | 9.2 A | 10 A breaker | 85-264 VAC, no switch | 159 x 97 x 30 |
| LRS-100-15 | 7 A, 105 W | 6.2 A | 5 A breaker or 7.5 A fuse | 85-264 VAC, no switch | 129 x 97 x 30 |
| LRS-75-15 | 5 A, 75 W | 4.2 A | 5 A breaker | 85-264 VAC, no switch | 99 x 97 x 30 |
| LRS-50-15 | 3.4 A, 51 W | 2.6 A | 3 A fuse | 85-264 VAC, no switch | 99 x 82 x 30 |
| LRS-35-15 | 2.4 A, 36 W | 1.6 A | 2 A fuse | 85-264 VAC, no switch | 99 x 82 x 30 |

- **F1 no bigger than the supply's rating.** On battery, F1 is the only
  limit. Sized to the supply, it stops a load from running on the battery
  that the supply couldn't carry once AC is back. The socket takes a plain
  ATO fuse as well as an auto-reset breaker.
- **Keep the load under the "Load on AC" column.** The charger takes up to
  0.8 A from the supply after an outage. Past the supply's rating it goes
  into hiccup: the board sees AC drop out and runs from the battery until
  the supply recovers. On the LRS-35 / 50 the charger is a big share of the
  supply; pull JP1 if the battery has a charger of its own.
- **AC input:** the LRS-150F and smaller run on 85-264 VAC with no selector,
  so skip the "set to 115 V" step for them. The inlet's T6.3 A fuse suits
  all of them.
- **Mounting:** the hole pattern changes with the size: check it against the
  enclosure. Give each the same free air as the LRS-200.
- **Not the LRS-350-15** (23.2 A, with a fan): more than the board's 15 A
  tabs and breaker.
- **No battery at all?** Use the 12 V model instead (LRS-xx-12, trims
  10.2-13.8 V; set about 13.5 V) with an inline fuse, and leave this board
  out: see [Without a battery](#without-a-battery).

## Ratings

- **Output: 15 A** through the board. The lanes are good for 20 A; the
  1287-ST tabs are rated 15 A, so the single supply and battery tabs run at
  their rating at full load: use good crimps and keep them tight.
  On AC the supply limits it to 14 A (about 13 A while the charger runs flat
  out). On battery, F1 limits it to 15 A.
- **Output voltage:** 14.9 V on AC. On battery it is the battery voltage less
  under 0.1 V.
- **Battery cut-off:** off below 11.6 V, back on above 13.0 V (so a small
  LiFePO4 pack doesn't cycle on and off after a cut-off; normally it comes
  back once AC has charged it).
- **Charger:** 13.8 V float, 0.12-0.8 A (R1 5.6 Ohm sets it). It stays off
  while the battery is below about 10 V (a flat or shorted battery would
  overheat R1), trickling about 1 mA into it: enough to wake a LiFePO4
  pack's BMS. Bring a lead-acid battery that low up with a proper charger.
- **Backup time at 15 A:** about 10 minutes from a 3 Ah pack.
- **Draw from the battery with AC off:** about 8 mA, still about 6 mA after
  the cut-off. Disconnect a small pack if the RV is stored without shore
  power.

## Series exceptions

- **No banks, no 12 V input tabs, no RS485.** It's the supply, not a node.
  Same outline, holes and 1 oz copper as the rest of the series.
- About 25 mm tall over the heatsinks.

## Before ordering

- Check the parts DESIGN.md section 8 still lists as "to check": 1N4751A,
  P6KE20A, 1N5822, 1N4148, BAT46, the small capacitors, the LEDs, 1287-ST,
  the fused C14 inlet and the T6.3 A fuse. C1 is the Rubycon
  25ZLH470MEFC8X16: it must be 8 mm, and many 470 uF 25 V parts are 10 mm.
- **The heatsinks are live:** each clips onto its MOSFET's drain tab, and its
  solder pin is a drain connection. Q1 is at VIN, Q2 and Q4 at OUT, Q3 at BAT.
  Neighbours sit 2.7 mm apart: seat them square, and keep anything metal
  (the enclosure included) off them.
- KiCad 10 ships no 3D model for the 576802B heatsink, so the renders show
  bare TO-220s.
- As for tow7: check one 1287-ST tab drops into its holes on the first board.

Not yet built or tested.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| 4 x IRFB7440 + 4 x Aavid 576802B heatsinks | $15 |
| 8 x 1287-ST tabs | $5 |
| ATO holder + 15 A breaker | $5 |
| IRF4905, 2 x LM339 + sockets, 2 x TL431, 8 small transistors | $8 |
| Diodes (zeners, 2 TVS, 1N5822, 14 small) | $4 |
| About 50 resistors, 5 W resistor, PTC, capacitors | $7 |
| 7 LEDs, jumper | $2 |
| PCB (5 for $30) | $6 |
| **Board** | **about $52** |

**Off board:** LRS-200-15 about $30-35, fused C14 inlet with switch and T6.3 A fuses $5-12, battery-lead ATO fuse and holder about $4, receptacles and wire about $8-10: about $45-60. A battery adds $30-60 (a small LiFePO4 pack), or nothing on the RV's own.

## Protection

Full table: DESIGN.md section 6 (cases from `../BOARD_SERIES.md` 3b).

| Connection | Protection | Result |
|---|---|---|
| BAT+ / BAT- reversed | battery cut-off stays off; VCTL diodes; Q12 locks the charger off | No load current; BAT REV LED on (about 4 mA in all; about 8 mA with AC on, through the lock-out) |
| BAT+ surges | D5 P6KE20CA, 30 V clamp on VPUMP, 15 V gate zeners | Clamped at 27.7 V |
| Battery wiring short | 20 A ATO fuse at the battery; the charger's under-10 V lock-out | The fuse opens; a short on the board side keeps the charger off |
| OUT shorted | F1 15 A Type I breaker; the supply's own limit | F1 trips, FUSE LED on. **Known limit:** a Type I breaker cycles while the short stays. A Type II breaker or a plain 15 A ATO fuse fits the same socket |
| Another supply on OUT, board off | Q2 / Q4 body diodes face the output | Only the OUT LED's 2.5 mA flows |
| Reversed supply on OUT | D6 P6KE20A | D6 conducts and F1 trips. **Known limit:** D6 may fail short |
| VIN reversed | Q1's body diode, BAT46 clamp, 1N4148s | The board runs on battery; under 10 mA from VIN. **Known limit:** the CHG LED sits reverse-biased at about 14 V (through 4.7k, under 3 mA) |
| **Known limit** | a battery wired to the OUT tabs | On AC the supply pushes it to 14.9 V with only its own current limit: don't |
