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
| `psu1_schematic.pdf`, `psu1.kicad_sch` | One-page schematic (A2), generated from the board by `../lib/make_schematic.py` |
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
  battery will never be fitted, the LRS-200-15 with an inline 15 A fuse does
  the same job; the board adds only the breaker socket, LEDs and tabs.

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
  P6KE20A, 1N5822, 1N4148, BAT46, the capacitors (C1 is 470 uF 25 V, 8 mm),
  the LEDs, 1287-ST, the fused C14 inlet and the T6.3 A fuse.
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
