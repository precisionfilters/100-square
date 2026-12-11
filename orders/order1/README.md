# Order 1: planning notes

A place to collect thoughts for the first order: which boards, how many,
where from, and what has to be true before the files go out. Add notes
freely; turn them into decisions in the "Decided" list as they settle.

## Decided

- **Boards:** **ui2** (UI board), **bat1** (LiFePO4 battery monitor),
  **io16**, **relay4**, **tow7**, **ac2** (the AC power monitor, added
  2026-12-06), the **RS485 module** (`../../rs485mod/`) for the four that
  talk on the bus, **lps1** (the CNC machine's linear supply, added
  2026-12-06) and **gpib1** (the 3458A GPIB-to-Ethernet bridge, added
  2026-12-10).
- **RS485:** the series is committed to the plug-in RS485 module
  (2026-12-05): the Pico boards have only its socket (U4), the module
  carries the transceiver (THVD2410, v2), TERM, BIAS and an SM24CANB TVS. A
  problem with the module means a new module, not new main boards.
- **Bus connector and LEDs (2026-12-06):** J6 / J7 are 4-pin XH (A, B,
  GND, +12 V); ui2, bat1 and io16 keep their 12 V tabs and only pass pins
  3 and 4 on (their GND joins pin 3 through an MF-R040 PTC, F81), so the bus cables are XHP-4 with 2-pair 22 AWG stranded cable (A
  twisted with B, +12 V with GND). io16 and bat1 lost their per-channel
  LEDs and 2k2s (io16's inputs got 10k loads instead); each Pico board has
  an optional power LED (D90 + R90 2k2; not fitted on bat1 by default).
- **Module plug (2026-12-05):** standard header, not machined pins: U4 on
  the main boards is two 1x4 female headers (Sullins PPPC041LFBN-RC) on the
  DIP-8 pattern, and the module's plug is two 1x4 pieces of square-pin male
  header cut from a 1x40 strip (Sullins PRPC040SAAN-RC). Both in 1.0 mm
  holes. The machined socket would have needed round-pin strips at about
  $9.50 each; this is a few dollars in all. The module stands about 21 mm
  tall instead of 17.
- **Quantity:** 5 PCBs of each (JLCPCB's minimum), parts for **one of each**
  to start. RS485 module: single boards, not a panel (the price is about
  the same); 10 if JLC's quote for 10 is no more than for 5, else 5. Parts
  for four modules (ui2, bat1, io16, ac2).
- **PCBs:** JLCPCB.
- **Assembly:** none: bare boards, everything hand-soldered here,
  including the surface-mount parts: bat1's U3 (the MCP3421 shunt ADC,
  SOT-23-6), ac2's two AMC3330s (SOIC-16 wide) and the RS485 module's
  (SOIC-8, SOT-23, 0805s), all on hand-solder pads. ac2's gerbers carry a
  paste layer; no stencil is needed for hand soldering. JLC assembly was planned for it, but the
  quote forced Standard PCBA and took bat1's order to about $65: not worth
  it for one 6-pin chip. No pick-and-place files: everything is placed by
  hand.
- **Parts:** DigiKey, including bat1's MCP3421A0T-E/CH; relay4's four T9A
  power relays are **already on hand**: leave them out of the cart.
- **Picos:** original Pico (not Pico W, not Pico 2). Four: ui2, bat1, io16,
  ac2.
- **3D prints (JLC3DP, CBY resin):** a mounting frame (`../../mount/`) for
  ui2, bat1, io16 and relay4, and the **tow7 enclosure** (base and lid,
  `../../tow7/enclosure/`); tow7 mounts on the box's own studs, so it
  needs no frame. ac2 isn't on the frame either: it carries mains and goes
  in a closed enclosure (see "Open questions"). Also the **build fixture**
  (`../../fixture/`, one part; the board screws down into it) to hold the boards while
  they're built.
- **Bench gear:** already on hand.

## The seven boards

Together they cover most of the series' shared circuits: the 12 V input,
the Pico, RS485 (ui2, bat1, io16 on one bus with square_test), OUT-SINK
banks (ui2, bat1, io16, and relay4 driven from one), the IN bank (io16),
IN-SW (ui2), tow7's 15 A tabs and breakers, and ac2 adds the bus-powered
connector (12 V from J6 / J7 pin 4 through F80) and the series' only mains
measurement. lps1 stands apart: the CNC machine's supply.

| Board | Before ordering | Off-board parts | Bring-up needs | Notes |
|---|---|---|---|---|
| ui2 | ready (firmware builds) | Newhaven NHD-0420DZ-FSW-FBW 20x4 LCD, 16-way ribbon + IDC socket, 2 PEC11R encoders; panel LEDs and buttons for the banks (see "Bought elsewhere") | check encoder direction, the 74AHCT541's 5 V levels at J11 | |
| bat1 | ready (firmware builds) | 200 A / 75 mV shunt, 2 A fuse + holder, 3 sense fuses; 2 x 10k B3950 NTCs | calibration on the real battery (`../../bat1/README.md`) | U3 (MCP3421, SOT-23-6) is hand-soldered |
| io16 | ready (firmware builds) | ribbon cables for the banks | | drives relay4 |
| relay4 | ready (no firmware) | ribbon from io16 | | **two boards per 8-channel bank**: board A takes OUT1-4, board B (on A's THRU) OUT5-8. One is enough to test |
| RS485 module | ready (no firmware); plug: 2 x 1x4 cut from a 1x40 header | - | build one first and run it on the bench bus (square_test) before building the other three | plugs into U4 on ui2, bat1, io16, ac2 |
| tow7 | ready (no firmware) | 1 x 20 A and 2 x 10 A ATO auto-reset breakers, 20 insulated 1/4" receptacles, 12 AWG wire; for the box: 2 M25 cable glands (or PG16 / 1" grommets), 4 M3 thread-forming board screws, 6 M3 lid screws (length to check), 4 M5 / #10 mounting screws | check one 1287-ST tab in its holes on the first board | wiring board: no Pico, no RS485; goes in its own 3D-printed box (237 x 125.5 x 70 mm) |
| ac2 | ready (firmware 1.1 builds; capacitor row re-spaced 2026-12-06); 3 lines marked CHECK in `parts/ac2.csv` (the HV and 0.1 % resistors, the C0G 1n); the high-side 100n is the thin C315 part (its own cart line) | 2 x SCT-013-050 clamp-on CTs, 2 x 1 A fuse + line-rated holder, 3 fully insulated receptacles, a closed enclosure (bought elsewhere) | bring-up without mains first: 12 V on the bus, then the CTs, then mains (`../../ac2/TESTING.md`); mains wiring by someone qualified | U2 / U3 (AMC3330, SOIC-16 wide) hand-soldered; powered from the bus cable, no 12 V tabs |
| gpib1 | board ready (independent review's fixes in, 2026-12-10; regulator moved off the GPIB tracks); firmware 1.0 written, host-tested; 3 of the 16 CHECK lines are gpib1's (`parts/gpib1.csv`) | a GPIB cable (if not on hand), a 12 V supply (9-14 V, 0.5 A), 1 A fuse + holder, 2 receptacles | check the module's outline against a real module before the PCBs go out (`../../gpib1/DESIGN.md` open item 3); J1's pin mapping is settled from L-com's drawing (optional meter check, `../../gpib1/J1_pin_check.pdf`); then VSYS with 12 V and no USB | W5500-EVB-Pico2 instead of a Pico (DigiKey orders it in, about 6 weeks); no RS485; lab board, not on the RV |
| lps1 | ready (no firmware; independent review's fixes in, 2026-12-06); 5 of the 16 CHECK lines are lps1's (`parts/lps1.csv`) | Hammond 1182N15 toroid, Schurter inlet + fuse drawer + T1.6A, mica mounting kit (in the cart); a 0.7 C/W heatsink, thermal grease, 5 A and output ATO fuses, 9 receptacles (bought elsewhere) | bench supply first, then the crowbar checks, then the transformer: mains wiring checked by someone qualified (`../../lps1/TESTING.md`) | no Pico, no RS485; 120 V mains off the board, on the chassis |

## Where each board stands

From `../../CHECKLIST.md` (rows 20-24). The firmware of every board below
builds with the real Pico SDK (2026-12-05); the .uf2 files come from
`<board>/firmware/build/` (see each board's README to rebuild). Nothing in the series has been built
yet; the gerbers and BOMs exist for every board.

| Board | Firmware | Before ordering, per CHECKLIST | Notes |
|---|---|---|---|
| io16 | 2.1, host-tested, builds | ready | |
| tc4 | 2.2, host-tested, builds | ready | |
| ui2 | 2.0, host-tested, builds | ready | LCD bought separately |
| level16 | 1.0, host-tested, builds | nets traced (CHECKLIST row 7) | replaces level8 (2026-12-07); not in the cart yet |
| fresh2 | 1.0, host-tested, builds | nets traced (row 7); SCL3300, 20k / 22k 1 % into PARTS_REVIEW; MCP3424 dropped (Pico ADC), sensors Honeywell ABP | replaces tank5 (2026-12-07); not in the cart yet; SCL3300 hand-soldered |
| tilt6 | none needed | nets traced (row 7); pick the 10 mm LEDs | level panel on fresh2's OUT-SINK bank; not in the cart yet |
| bat1 | 1.1, host-tested, builds | ready | 200 A / 75 mV shunt bought separately |
| relay4 | none needed | ready | |
| tow7 | none needed | ready | check one 1287-ST tab in its holes on the first board; 3D-printed box |
| ac2 | 1.1, host-tested, builds | ready | in order 1; mains: bring-up without mains first |
| dc3 | 1.0, host-tested, builds | ready | |
| ohm1 | not written | firmware, tests, TESTING.md, parts review | |
| tach2 | not written | firmware, tests, parts review | |
| psu1 | none needed | re-check the parts in DESIGN.md section 8 | LRS-200-15 (or smaller, see `../../psu1/README.md`) bought separately |
| gpib1 | 1.0 (2026-12-10): host tests pass, SDK build clean; 3458A side unchecked on a real meter (`../../gpib1/TESTING.md`) | module outline on a real module | in order 1 (2026-12-10) |
| lps1 | none needed | the CHECK lines in the cart (the SCR is now a BT152, sized for the crowbar pulse: DESIGN.md section 3) | in order 1; heatsink and blade fuses bought separately |

## To do before ordering

- **DigiKey parts lists:** made, in `parts/` (see below). Upload them and
  sort out the lines marked CHECK.
- **Things DigiKey won't have:** buy from an auto-parts or hardware store
  (list below).

## DigiKey parts lists

In `parts/`, split by board (2026-12-11): one file per board with the parts
only that board uses, and `common.csv` with every part two or more boards
share, plus the cable parts for wiring them up on the bench (`cables /
off-board`). Together they are one of each board (ui2, bat1, io16, relay4,
tow7, ac2, lps1, gpib1) and four RS485 modules, no spares: 110 lines,
526 pieces.

| File | Lines | CHECK | What |
|---|---|---|---|
| `common.csv` | 37 | 4 | shared parts (Picos, R-78E, resistors, capacitors, diodes, headers, tabs, crimps ...) and the bench cable parts |
| `ui2.csv` | 10 | 0 | |
| `bat1.csv` | 2 | 0 | |
| `io16.csv` | 1 | 0 | |
| `tow7.csv` | 7 | 1 | |
| `ac2.csv` | 12 | 3 | |
| `lps1.csv` | 25 | 5 | including its off-board transformer, inlet, fuse drawer, primary fuse and TO-220 mica kit |
| `gpib1.csv` | 9 | 3 | |
| `rs485mod.csv` | 7 | 0 | the RS485 module's own parts, for four modules |

relay4 has no file: every part it uses is shared (in `common.csv`). Its
T9A relays are left out (on hand). A shared part's quantity covers all the
boards that use it, so building only some boards means buying from
`common.csv` by the `Customer Reference` counts.

- **Upload:** DigiKey's BOM Manager (myLists, "Upload a list"), one file at
  a time: map `Quantity`, `Manufacturer` and `Manufacturer Part Number`; the
  other columns are notes. Lines DigiKey can't match, or that are out of
  stock, get flagged there.
- **Columns:** `Need` is what the boards use (cable parts: an
  estimate); `Quantity` is what to buy: exactly enough for one of each
  board (2026-12-11; spares and price-break rounding taken out, so add
  your own if you want them). `Customer Reference` says which board uses
  how many.
- **Lines marked CHECK** (16; gpib1's three are part numbers written from
  the makers' naming, not yet matched on DigiKey: the 1x20 female header,
  the 3 mm yellow LED, the 10n 100 V): lps1's five (C13 stock, R43, the inlet's
  fuse drawer, the T1.6A fuse: DigiKey part numbers chosen from search
  results, not yet seen on the product pages; the BT152-600R SCR's status
  and stock); the white 5 mm LED for tow7 (clear lens;
  any 5 mm white works), the 16-way IDC socket and the ribbon cable (buy by
  the foot). The tow7 yellow (amber) and blue LEDs are diffused Kingbright
  parts, checked. The 1u capacitor shows a long lead time on some DigiKey
  sites: any 1u 50 V X7R radial with 2.54 mm leads will do. ac2's three:
  the 1.1M 1.6 kV resistors (Vishay VR25), the 10k 0.1 % (YAGEO MFP) and the
  1n C0G (KEMET): part numbers written from the series' naming, not yet
  matched on DigiKey; the line's note says what any substitute must meet.
  The 10 uF ceramic (TDK FG20, gpib1 C3, lps1 C11, ac2 C23) was out of stock
  at DigiKey on 2026-12-11: its note gives the size any substitute must fit.
- **Review fixes (2026-12-11):** lps1's T1.6A fuse is 2, not 1 (the fuse
  drawer is 2-pole: L and N); a third 1x40 male strip, for the
  W5500-EVB-Pico2's pins if it ships without them.
- **RS485 module socket and plug:** 2 x 1x4 female header per main board
  (U4), and two 1x40 male strips cut into 1x4 pieces for the plugs (32 pins
  for four modules) and lps1's five 1x2 jumpers.
- **Picos:** 4, no spare (the spare count is still an open question).
- **Part changes from the BOMs:** none in value; the ULN2803A is ST's (TI's
  DIP version is obsolete). io16's D11-D17 are onsemi 1N5226B (3.3 V,
  500 mW, DO-35) for the BOM's BZX55C3V3 / BZX79-C3V3: same voltage and
  package, a different zener family (softer knee at low current), so check
  on the first io16 that an input still reads high through its 47k. Where
  boards share a line, a part with a higher voltage rating stands in (ac2's
  1u 25 V and 10 uF 16 V come as 50 V and 25 V parts).
- **RS485:** no MAX3485s and no main-board RS485 resistors, capacitor or
  jumpers any more; the module's parts instead (THVD2410DR, SM24CANB,
  0805 resistors and capacitors, the jumper headers and shunts, the plug
  header). Module v2 (2026-12-06): THVD2410 and SM24CANB instead of
  SP3485EN and SM712, 2k7 bias instead of 330R, and a second 100n (C2, AC
  termination), so 12 V on A or B harms nothing (`../../DESIGN.md`
  section 4). The 2x40 header covers TERM too: a 2-pin
  piece cut across the two rows is a 1x2.

## Bought elsewhere (auto parts / hardware)

| What | Qty | For |
|---|---|---|
| ATO blade fuse 2 A + inline holder | 3 | ui2, bat1, relay4 (relay4 only if its J5 is fed) |
| ATO blade fuse 4 A + inline holder | 1 | io16 |
| ATO Type I auto-reset breaker 20 A / 10 A | 1 / 2 | tow7 F1 / F2, F3 |
| Fully insulated 1/4" (6.35 mm) female receptacles | 20 x 12-10 AWG (TE 63435-1 class) + 8 x 16-14 AWG + 2-8 x 16-14 AWG | tow7 tabs; the 12 V inputs (J5 / J50 on four boards); relay4 loads (2 for its load test, 8 for all four channels) |
| 12 AWG GXL/TXL wire | as needed | tow7 |
| 22-26 AWG stranded hook-up wire | as needed | JST XH cables (SXH-001T-P0.6 contacts take 22-28 AWG) |
| 2-pair 22 AWG stranded cable (A twisted with B, +12 V twisted with GND); not solid Cat5 | a few metres | RS485 + 12 V bus between boards (J6 / J7, XHP-4 ends) |
| 3 A time-delay blade fuse (or breaker) + inline holder | 1 | the bus cable's 12 V, once, where the cable starts (ac2 runs from it) |
| Panel LEDs (12 V, or LED + 2k2) and momentary buttons | 8 + 8 | ui2's LED bank (J1: V+ to an output pin, ui2 has no LED resistors on J1) and button inputs; or one LED + 2k2 and a jumper wire for bring-up |
| 200 A / 75 mV shunt | 1 | bat1 |
| 0.5-1 A inline fuses | 3 | bat1 shunt sense wires |
| 10k B3950 NTC with ring lug | 2 | bat1 |
| M3 x 10 thread-forming screws (pan head) | 16 + 4 + 4 | board to mounting frame (4 frames); tow7 board to box; board to build fixture |
| M3 lid screws for the tow7 box | 6 | length still to check |
| #8 washer-head wood screws, 1/2" | 16 | mounting frames to plywood (if panel-mounted) |
| M25 cable glands (or PG16 / 1" grommets) | 2 | tow7 box |
| M5 / #10 screws | 4 | tow7 box to the trailer |
| ATO blade fuse 5 A (plain, **not** a breaker) | 2-3 | lps1 F1, plus spares: the crowbar blows it |
| ATO blade fuses sized to each load, 1-3 A | 3 + spares | lps1 F2-F4 |
| Heatsink, 0.7 C/W or better (finned, rated at about 30 W in natural convection), or the machine's aluminium case wall | 1 | lps1 U1 |
| Thermal grease (a small tube) | 1 | lps1 U1, with the mica kit |
| Fully insulated 1/4" (6.35 mm) female receptacles | 8 x 16-14 AWG + 1 x 22-18 AWG | lps1 tabs (the 22-18 AWG one on J3 EARTH) |
| 16 AWG wire (and 18 AWG for EARTH) | as needed | lps1: transformer secondary, outputs |
| Fully insulated female receptacles for the inlet's tabs (measure the tabs first: 4.8 or 6.3 mm), 18 AWG | 4-6 | lps1's Schurter DD11 inlet: L, N, earth and the switched / fused side to the transformer primary |
| M3 standoffs + screws (length per enclosure) | 4 + 4 | lps1 in the machine's chassis; ac2 in its enclosure (neither goes on a mounting frame) |
| SCT-013-050 clamp-on CT (50 A : 1 V, voltage output; **not** the SCT-013-000) | 2 | ac2 CT1, CT2: cut the 3.5 mm plug off, crimp an XHP-3 (in the cart) |
| 1 A fuse (10 x 38 mm midget) + line-rated in-line or DIN holder | 2 + spares | ac2: at the panel end of each hot tap |
| Fully insulated 1/4" (6.35 mm) female receptacles, 22-18 AWG | 3 | ac2 J1-J3 (mains) |
| 18 AWG wire, 600 V | as needed | ac2: panel taps to J1-J3 |
| Closed enclosure for ac2 (non-conductive, with strain reliefs) | 1 | ac2 in the power centre; see "Open questions" |
| GPIB cable, 1-2 m, standard (IEEE-488 stacking ends) | 1, if not on hand | gpib1 to the 3458A |
| 12 V supply, 9-14 V, 0.5 A or more (not 24 V) | 1 | gpib1 |
| ATO blade fuse 1 A + inline holder | 1 | gpib1 |
| Fully insulated 1/4" (6.35 mm) female receptacles, 16-14 AWG | 2 | gpib1 J5 / J50 |
| 4-40 x 1/4" screws + nuts | 2 | gpib1 J1's bracket to the board |
| M3 standoffs + screws | 4 | gpib1 (lab board, not on a mounting frame) |
| Crimp tools: JST XH (SXH contacts), insulated 1/4" receptacles, IDC press | - | if not already on hand |

## Open questions

- PCB options: board colour, HASL (lead-free) or ENIG (the main README
  says ENIG if you can, bat1 at least: it resists corrosion better). 1.6 mm,
  2 layers, 1 oz copper for all seven.
- How many spare Picos?
- ac2's enclosure: a bought plastic box, or a 3D-printed one like tow7's
  (closed, with strain reliefs for the mains and CT cables)?

## For a later order with assembly

- JLC's quote for bat1 with assembly forced **Standard** PCBA (not
  Economic) and came to about $65 for 5 boards. Before trying again, find
  what forced Standard: board colour, surface finish, or C29454 being a
  "Standard only" part in JLC's library.
- JLC assembly needs a BOM and a placement (CPL) file per board, with an
  LCSC part number for every part; the repo makes neither. bat1's U3 is
  MCP3421A0T-E/CH, LCSC C29454.

## Notes

-
