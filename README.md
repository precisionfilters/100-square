# 100-square

A series of pin-compatible 99.5 x 99.5 mm circuit boards for RV control and
monitoring.
Every board has the same outline and M3 holes, the same 20-pin ribbon-cable
bank pinout, 12 V input in the same spot (tabs, or pin 4 of the 4-pin RS485 bus connector on the light Pico boards; reverse-polarity protected),
and (Pico boards) the
same RS485 Modbus port. The rules are in [BOARD_SERIES.md](BOARD_SERIES.md).
tow7 (a wiring board), psu1 and lps1 (supplies) share only the outline and holes.

## Boards

| Folder | Board | Status |
|---|---|---|
| [io16/](io16/) | IO16 v2: Pico, 16 outputs, 7 inputs, RS485 Modbus + USB | Layout + firmware 2.1 (host-tested); not built |
| [tc4/](tc4/) | TC4 v2: Pico, 8 outputs, 8 inputs, 4 type-K thermocouples, RS485 Modbus + USB | Layout + firmware 2.2 (host-tested); not built |
| [ui2/](ui2/) | UI2 v2: Pico, one 20x4 display (16x2 / 20x2 / 16x4 by setting) behind a 74AHCT541, 8 LED outputs, 8 buttons, 2 encoders, RS485 Modbus + USB | Layout + firmware 2.0 (host-tested); not built |
| [level16/](level16/) | Holding-tank levels: Pico, 16 conductive probes in two banks, up to 4 tanks, RS485 Modbus + USB. Replaces level8 | Layout + firmware 1.0 (host-tested); not built |
| [fresh2/](fresh2/) | Fresh tanks and trailer level: Pico, 2 pressure sensors (Honeywell ABP, potted at the tank) on the Pico's ADC, tilt sensor, pump input, 8 outputs for a 6-LED level panel at the trailer front, RS485 Modbus + USB. Replaces tank5 (probes now on level16) | Layout + firmware 1.0 (host-tested); not built |
| [bat1/](bat1/) | Battery monitor: one shunt, state of charge for a 12 V LiFePO4, 2 temperatures, 8 alarm outputs, RS485 Modbus + USB | Layout + firmware 1.1 (host-tested); not built |
| [tilt6/](tilt6/) | Trailer level panel for fresh2: six 10 mm LEDs in a cross (bubble-level style), on a ribbon from fresh2's LED bank (no Pico) | Layout; not built |
| [relay4/](relay4/) | 4 x 30 A relays (TE T9A) on an output bank, with pass-through | Layout; not built |
| [tow7/](tow7/) | TOW7 v2: 7-way trailer light pass-through on 1/4" quick-connect tabs, LED per line, fused extra outputs, breakaway switch tab (series outline and holes only) | Layout; not built |
| [ac2/](ac2/) | AC power monitor: 120/240 V split phase, V / A / W / PF / energy per leg via 2 x AMC3330 isolated amplifiers and clamp-on CTs, open-neutral and in-phase detection, RS485 Modbus + USB | Layout + firmware 1.1 (host-tested); not built |
| [dc3/](dc3/) | DC power monitor: 3 channels, 0-60 V, 10 A each through the board (or an external shunt), V / A / W / energy / charge via INA228s on plug-in adapters, RS485 Modbus + USB | Layout + firmware 1.0 (host-tested); not built |
| [ohm1/](ohm1/) | Resistance meter: 2-wire / 4-wire, 0 Ω to about 100 MΩ, isolated, short buzzer and OPEN / SHORT / LIVE / 4W lights, 4 mm sockets, RS485 Modbus + USB | Layout; no firmware yet; not built |
| [tach2/](tach2/) | Two tach / pulse inputs: frequency, RPM, duty, pulse totals, 0.1 Hz-100 kHz, +/-60 V, DIP-switched conditioning (pull-ups, filters, hysteresis, single-ended / differential), sensor power, a pulse output per channel, RS485 Modbus + USB | Layout; no firmware yet; not built |
| [psu1/](psu1/) | PSU1: 15 A backup supply for the 12 V system: off-board Mean Well LRS-200-15 (120 VAC in), battery takeover with no gap, 13.8 V float charger, battery cut-off at 11.6 V, 15 A auto-reset breaker, 7 LEDs (no Pico) | Layout; not built |
| [lps1/](lps1/) | LPS1: linear 12 V / 9 V / 5 V supply, 3 A, for the CNC machine: off-board 120 V toroid, LM338 on an off-board heatsink, voltage by jumpers, crowbar, three fused outputs, one 0 V-to-earth bond (no Pico) | Layout; not built |
| [rs485mod/](rs485mod/) | RS485 module: the RS485 port of every Pico board (THVD2410 +-70 V transceiver, TERM / BIAS jumpers, SM24CANB TVS; v2) on a 23 x 16 mm plug-in for the boards' U4 socket | Layout; not built |
| [gpib1/](gpib1/) | GPIB1: lab bridge, not an RV board: Keysight / HP 3458A on GPIB as a SCPI DMM over raw TCP (port 5025), W5500-EVB-Pico2, SN75160B + SN75161B, 12 V tabs; its exceptions to the series rules are in its README | Laid out, DRC clean, reviewed; firmware 1.0 (host-tested); not built |
| [ipfind1/](ipfind1/) | IPFIND1: Chassis IP Finder, handheld, not an RV board: plugs into a chassis' Ethernet port and listens (ARP, DHCP, mDNS) to show its IP, gateway, hostname and MAC on a 20x4 LCD; W5500-EVB-Pico2, protected 18650 + USB-C charging; its exceptions to the series rules are in its README | Laid out, DRC clean; firmware 0.1 (host-tested); not built |

Earlier designs are in [archive/](archive/).

| Document | What |
|---|---|
| [BOARD_SERIES.md](BOARD_SERIES.md) | The series rules: outline, holes, bank pinout, power, RS485 |
| [DESIGN.md](DESIGN.md) | How the shared circuits work (each board has its own `DESIGN.md` too), and weatherproofing (section 9) |
| [TESTING.md](TESTING.md) | Common power-up and test steps (each board has its own `TESTING.md` too) |
| [PARTS_REVIEW.md](PARTS_REVIEW.md) | Every part, how exact it must be, substitutes, and the series parts kit |
| [CHECKLIST.md](CHECKLIST.md) | What "done" means for a board, and where each board stands |
| [lib/firmware/REGISTERS.md](lib/firmware/REGISTERS.md) | Every Pico board's Modbus register map |
| [tools/square_test/](tools/square_test/) | Desktop test program (Rust, egui) for the boards over a USB-RS485 adapter |
| [orders/](orders/) | Planning notes for each order (`order1/`: the first one) |
| [mount/](mount/) | 3D-printed frame that slides any board in the series into a slotted enclosure, or screws it to plywood |
| [fixture/](fixture/) | 3D-printed build fixture: holds any board by its edge and corners on 1" legs both ways, so it can be flipped for soldering |

Each board folder has its own README (connectors, wiring, 12 V current and
fuse), a one-page schematic (`<board>_schematic.pdf`), a parts list
(`bom_*.csv`), `*_gerbers.zip` for ordering, renders, and the scripts that
generate the board.

## Folder layout

| Path | What |
|---|---|
| `<board>/build_<board>.py` | Parts, placement and routing order for that board |
| `<board>/silk_<board>.py` | Its silkscreen text |
| `<board>/firmware/` | Pico firmware in C (Pico SDK), where written |
| `lib/pcb_router.py`, `lib/pcb_finish.py` | Shared board generator: router, GND pours, stitching, silkscreen, save |
| `lib/make_schematic.py` | Draws each board's one-page schematic from its `.kicad_pcb` |
| `lib/100square.kicad_sym` | Symbols for parts KiCad's library lacks (T9A relay, thermocouple socket) |
| `<board>/fp-lib-table`, `<board>/sym-lib-table` | Point KiCad at the series footprints and symbols in `lib/` |
| `lib/pico_rs485_block.py`, `lib/pico_rs485_silk.py` | The RS485 + 5 V section every Pico board shares |
| `lib/firmware/` | Shared Modbus RTU / RS485 firmware (PIO UART) |
| `lib/rv_series.pretty`, `lib/rv_series.3dshapes` | Footprints and 3D bodies not in KiCad's library (+ the scripts that make them) |
| `lib/datasheets/` | Datasheets those footprints were drawn from |

## Rebuilding a board

**In git:** the sources only: build scripts, footprints, firmware, the test
program and the docs. Everything a script produces is ignored (see
`.gitignore`): the `.kicad_pcb` boards, schematics and their PDFs, Gerber
zips and renders. So is `archive/`. After a fresh clone, or after any change,
regenerate and check with one command (Git Bash, KiCad 10 installed):

    bash tools/rebuild.sh            # all boards
    bash tools/rebuild.sh io16 tc4   # just those

It builds each board, then requires DRC 0/0, the connector-room check at 0
problems and the schematic to match the board, and writes the renders, Gerber
zip and schematic PDF. The steps it runs are below.


Needs KiCad 10. From the board's folder:

    "%LOCALAPPDATA%\Programs\KiCad\10.0\bin\python.exe" build_<board>.py

This places and routes the board and writes `<board>.kicad_pcb`. Then check
and export:

    kicad-cli pcb drc --severity-all <board>.kicad_pcb
    kicad-cli pcb export gerbers -l "F.Cu,B.Cu,F.Mask,B.Mask,F.Silkscreen,B.Silkscreen,Edge.Cuts" -o <temp folder> <board>.kicad_pcb
    kicad-cli pcb export drill -o <temp folder> <board>.kicad_pcb
    kicad-cli pcb render --side top -w 1600 -h 1600 --quality high -o render_top.png <board>.kicad_pcb

Then redraw the schematic from the board and export it:

    "%LOCALAPPDATA%\Programs\KiCad\10.0\bin\python.exe" ..\lib\make_schematic.py <board>.kicad_pcb "100-square <NAME>" <rev>

(tow7 adds `centre=J1` so its 7-way input sits on the left.)
    kicad-cli sch export pdf -o <board>_schematic.pdf <board>.kicad_sch

The schematic is drawn in the traditional style: signals flow left to right
through the Pico, every connection is a wire, and supplies use power and
ground symbols. Because it is generated from the board, its netlist always
matches the PCB (checked with `kicad-cli sch export netlist`). KiCad's ERC
reports one error on the Pico boards: its own Pico symbol marks the GND and
AGND pins as power outputs, so joining them is flagged. That is a quirk of the
library symbol, not of the design.

Zip the Gerber and drill files into `<board>_gerbers.zip` (tc4 also
needs `F.Paste` for its surface-mount chips). Every board in this folder
passes DRC with no errors and no unconnected nets as stored.

## Cost estimates

Rough parts cost per board at typical single-quantity distributor prices
(2026-12). These are from memory, not live quotes, so allow 10-20 %. Each
board's README has its own breakdown. The PCB counts as $6: 5 boards for $30.

| Board | Board parts + PCB | Off board | Biggest costs |
|---|---|---|---|
| [io16](io16/README.md) | about $31 | ribbon cables | series core ($16) |
| [tc4](tc4/README.md) | about $94 | type-K probes, $10-15 each | MAX31855s ($26), Omega sockets ($40) |
| [ui2](ui2/README.md) | about $39 | display + cable, about $23 | encoders, series core |
| [level16](level16/README.md) | about $30 | probes, about $15 | series core |
| [fresh2](fresh2/README.md) | about $66 | 2 Honeywell ABP pressure sensors, potted, about $30-45 a tank; level panel (tilt6) about $9 with its PCB | SCL3300 ($39), series core |
| [bat1](bat1/README.md) | about $29 | shunt, NTCs, fuses: about $26 | series core |
| [tilt6](tilt6/README.md) | about $9 | ribbon, clear-lid box: about $18 | 10 mm LEDs |
| [relay4](relay4/README.md) | about $30 | load receptacles | 4 relays ($18) |
| [tow7](tow7/README.md) | about $35 | receptacles, WAGOs: about $10 | 20 tabs ($12), breakers ($9) |
| [ac2](ac2/README.md) | about $52 | 2 CTs + line fuses: about $28 | AMC3330s ($13) |
| [dc3](dc3/README.md) | about $57 | channel fuses, about $5 | INA228s ($15) |
| [ohm1](ohm1/README.md) | about $86 | test leads, about $12 | reed relays ($16), 4 mm sockets ($16) |
| [tach2](tach2/README.md) | about $40 | - | series core |
| [psu1](psu1/README.md) | about $52 | supply, inlet, fuses: $45-60 (+ battery) | MOSFETs + heatsinks ($15) |
| [lps1](lps1/README.md) | about $37 | toroid, inlet, heatsink: $65-100 | snap-in capacitors ($8) |
| [rs485mod](rs485mod/README.md) | about $6 (its PCB: the parts are in each Pico board's series core) | - | one per Pico board: order 10 PCBs if the price is the same as 5 |
| **One of each** | **about $715** | **about $405** | |

What one of each board actually costs you:

- **PCBs:** every design is its own order, so 16 x $30 = **$480** (the RS485
  module included). That buys 5 of each, not one. Later copies cost only
  their parts.
- **Parts:** about $615 without the PCBs.
- **Off board:** about $405 (no battery).
- **Shared:** a USB-RS485 adapter (about $10) and the bank ribbon cables
  (about $3 each).
- **Total: about $1,510-1,560 plus shipping.**

Buying for all the boards at once brings the parts down by roughly 10-15 %.
Ten boards share the Pico, the RS485 module, the 5 V module and JST-XH parts, and the
resistors, LEDs and capacitors reach the 10- and 100-piece price breaks.

## Ordering

Upload `<board>_gerbers.zip` to JLCPCB, PCBWay or similar: 2 layers, 1.6 mm,
1 oz copper; the outline fits their 100 x 100 mm price tier. Parts are in
`bom_<board>.csv`; everything is through-hole except the parts in
BOARD_SERIES.md section 3a: the MAX31855 chips on tc4 (on the underside, below each
thermocouple socket), the MCP3421 on bat1, the AMC3330s on ac2, and the
ADS1220, ISO7741 and BAV199s on ohm1. All of them are on hand-solder pads.

Choose the ENIG finish if you can (bat1 at least): it resists corrosion
better than HASL. After the bench tests, every board is cleaned, masked and
conformal coated before it goes into the RV: see [DESIGN.md](DESIGN.md)
section 9.

## Firmware

Pico boards use the Raspberry Pi Pico SDK (easiest: VS Code with the
"Raspberry Pi Pico" extension, then "Import Project" on the board's
`firmware/` folder). Builds pull the shared Modbus code from
`lib/firmware/`, so keep the folder layout. Use an original Pico (RP2040),
not a Pico 2.

- **Register maps:** [lib/firmware/REGISTERS.md](lib/firmware/REGISTERS.md),
  the contract between the firmware and the test program.
- **Host tests:** `bash lib/firmware/hosttest/run_tests.sh` compiles every
  board's firmware for the PC (clang) against stand-ins for the Pico SDK and
  a simulated RS485 bus, and runs its checks.
- **Virtual boards:** `bash lib/firmware/hosttest/build_vboards.sh` builds
  `build/vboard_<board>.exe`: the real firmware running on the PC, its RS485
  port served as raw Modbus RTU on TCP (io16 5021, tc4 5022, ui2 5023, bat1
  5025, ac2 5026, dc3 5027, level16 5028), with simulated inputs (loopback, a filling tank, a
  battery cycle). Point the test program at `127.0.0.1:<port>` to try it
  with no hardware.
- **Test program:** [tools/square_test/](tools/square_test/) talks to the
  boards through any USB-RS485 adapter (or to a virtual board over TCP):
  scan, a tab per board, raw registers, traffic log, and a self test per
  board. `cargo run --release --example check_boards -- <COMn or host:port>`
  runs the self test without the GUI.
