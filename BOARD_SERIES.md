# 100-square - interface standard

Every board in this folder that joins the series follows these rules, so boards
stack on the same standoffs, fit the same enclosure, and connect with the same
ribbon cables without damage.

## 1. Outline and mounting (identical on every board)

| Item | Value |
|---|---|
| Board outline | **99.5 x 99.5 mm** rectangle, origin at top-left (0, 0) |
| Mounting holes | 4 x M3, 3.2 mm non-plated (`MountingHole_3.2mm_M3`) |
| Hole centres | **(4.0, 4.0), (95.5, 4.0), (4.0, 95.5), (95.5, 95.5)** - 4.0 mm in from every edge |
| Hole keep-out | nothing within 3.5 mm of a hole centre (courtyard) |
| Layers | 2, 1.6 mm, 1 oz copper |
| Fab size | 99.5 mm + outline line = 99.6 mm in the Gerber job file: inside the 100 x 100 mm price tier |

Hole spacing is 91.5 mm in both directions, so boards stack with M3 standoffs
in any of the four 90-degree orientations.

## 2. Bank connector (one part, every bank, every board)

- **20-pin (2 x 10) shrouded box header, 2.54 mm, vertical**
  (KiCad `Connector_IDC:IDC-Header_2x10_P2.54mm_Vertical`), mating with a
  20-way IDC ribbon socket.
- The **ground row (even pins) faces the nearest board edge**; the signal row
  faces inward. Pin 1 is marked on the silkscreen.

### Pinout

| Pins | Function |
|---|---|
| 1, 3 | **Bank supply or common** - V+ on output banks (up to 2 A over the two wires), the probe common on probe banks. **Never ground.** Left not connected on banks that don't use it. |
| 5, 7, 9, 11, 13, 15, 17, 19 | Channels 1-8 |
| 2, 4, ... 20 (all even) | GND |

Because pins 1 and 3 are never ground, plugging a cable into the wrong bank
can't short a supply. On a ribbon every signal wire sits beside a ground wire.

### Bank types

Each header is labelled on the silkscreen with its type and pinout.

| Type | Channels | Electrical |
|---|---|---|
| **OUT-SINK** | 8 | Open-collector, sinks to GND (ULN2803A). Up to about 300 mA per channel when driven from 3.3 V logic, about 1 A per bank. Flyback diodes to bank V+. Loads go between bank V+ (pins 1, 3) and a channel pin. |
| **IN** | up to 8 | Voltage inputs, on above about 2.4 V (resistor-adjustable), 5-24 V tolerant, about 60 k input impedance. Pins 1, 3 n/c; unused channel pins n/c. |
| **IN-SW** | 8 | Contact-closure inputs: each switch goes between its channel pin and the GND pin beside it. 10 k pull-up to 3.3 V and 10 k series on the board. Pins 1, 3 n/c. For panel buttons. |
| **ANALOG** | up to 8 | 0-16 V full scale (resistor-adjustable), about 49 k input impedance. Pins 1, 3 n/c. Unused channel pins are GND. |
| **OUT-LOGIC** | 8 | Push-pull logic level, about 9 V high / 0 V low, through 1 k. Pins 1, 3 n/c. Drives IN banks directly. |
| **THERMOCOUPLE** | - | Not a bank: thermocouple wire must land on the board right at its converter (any extra copper junction off-board is an uncompensated error), so these use miniature TC sockets on the board edge, not the 20-pin header. |
| **PROBE** | 8 | Conductive level probes. Pins 1, 3 = common probe (AC drive behind a capacitor), channels = level probes (AC-coupled). |
| **THRU** | 4 | Pass-through on a board that uses only part of a bank: it takes channels 1-4 and passes the bank's channels 5-8 out on pins 5-11, so an identical board plugged into THRU picks them up as its 1-4. Pins 1, 3 = the bank's V+; pins 13-19 not connected. |

Compatibility rules:
- **OUT-SINK to a load board** (relays, lamps, solenoids): the load board puts
  each load between pins 1/3 (bank V+) and the channel pin. Fully compatible.
  The 4-relay board does exactly this and chains in pairs through THRU.
- **IN to a board that drives voltages** (5-24 V high = on): fully compatible.
- **OUT-LOGIC to IN** (e.g. level board to IO16): fully compatible - this is
  how a PC reads the level sensors.
- **OUT-SINK straight into IN** does not work without pull-ups (a sinking output
  only pulls low). A future revision of IN banks may add pull-up footprints to
  bank V+; until then, use a load board in between.

## 3. Ground and power

- **12 V input on the Pico boards (2026-12-06):** the light ones (level16,
  fresh2, ac2, dc3, ohm1, tach2) take 12 V from pin 4 of the 4-pin bus
  connector through their own PTC (F80) and D80, and have no 12 V tabs
  (section 4). The heavy ones (io16, tc4, ui2, bat1: their output banks
  draw more than the bus's 3 A allows) keep the tabs below and only pass
  the bus's pin 4 on.
- **Every other board, and the heavy Pico boards, have a 12 V DC input** on two 6.35 mm (1/4") male
  quick-connect tabs (Keystone 1287-ST), standing upright at the **standard
  position** on the Pico boards, top left, blades along Y: **J50 = GND at
  (5.0, 14.0)** and **J5 = +12 V at (17.0, 14.0)**, 12 mm apart so each
  receptacle has 6 mm of finger room on both sides; the diode D80 stands at
  (31.4, 16.0), beyond that room, and the 5 V supply sits on the top edge
  right of the Pico. relay4 has relays in that corner, so its tabs sit on its
  lower-left edge (see its README). Wire with insulated 1/4" receptacles
  (16-14 AWG for most boards).
- **Every board blocks a reversed supply:** a 1N5822 Schottky in series with
  +12 V (D80 on the Pico boards, D1 on relay4) feeds the board's V+, so a
  reversed feed reaches nothing, output banks included. It drops about 0.45 V.
- Boards that power themselves (e.g. from USB) still fit the tabs so a GND
  connection is always available; their +12 V tab feeds the board's bank V+.
- **A ribbon joins the two boards' V+** (bank pins 1 and 3 are each board's
  V+, behind its own 1N5822). Two boards on one ribbon are one supply
  group: either board's 12 V feed powers both (a Pico board's 5 V module
  and Pico included), and with both fed, the two diodes share the load.
  Feed a group from **one** 12 V tab, on the board whose fuse covers the
  group's total, and leave the other board's 12 V tabs unconnected (relay4
  normally takes its coil power from the driver board's bank this way).
- GND is common to every board through the even bank pins and the power
  terminal; nothing in the series is isolated unless a board says so.
- **Every board states its maximum 12 V current and the fuse to use**, on the
  silkscreen next to the power terminal and in its README (worst case: every
  output bank at its limit plus logic and LEDs). Fuse the 12 V feed off-board at
  about 1.5 x that maximum, rounded up to a standard blade-fuse value. A
  bus-fed board's fuse is its F80 PTC, sized for a hot bay: hold current
  **at 60 C** at least 1.25 x the board's maximum (a PTC holds only about
  65 % of its rated current at 60 C, 55 % at 70 C). The bus cable is fused
  once, at its start.
- **Power LED** on every Pico board (optional fit): D90 3 mm + R90 2k2 from
  V+, about 4.4 mA, on when 12 V reaches the board (tabs or bus), not from
  USB alone; silk "PWR". Not fitted on bat1 by default (battery drain).
  Per-channel indicator LEDs are left off the I/O boards (io16, tc4, bat1,
  level16, since 2026-12-06): the states read over Modbus / USB, and relay4
  shows its relays. Boards whose LEDs are the user's only display (relay4,
  tow7, psu1, ohm1's LIVE warning) keep them.

## 3a. Through-hole parts; hand-solder pads on the rest

Every board is soldered by hand, so:

- **Use through-hole parts** (axial, radial, DIP, TO-92, TO-220, SIP)
  wherever the chosen part, or an equivalent, comes in one. That includes
  passives: no surface-mount resistors or capacitors.
- **No electrolytic capacitors unless approved** (rule from 2026-12-10).
  The only reason: they tend to be the first part to fail.
  Use ceramics (radial X7R MLCC) for bulk and decoupling. Where a circuit
  really needs an electrolytic (hundreds of uF, a supply's output), it needs
  the user's approval, recorded in the board's DESIGN.md or BOM. An
  approved electrolytic is a **premium part**: a 105 C long-life series
  from Nichicon, Rubycon, Nippon Chemi-Con or Panasonic, with its ripple
  rating checked, never a generic one ("high quality type not el-cheapos",
  2026-12-11). The default ceramic is TDK FG20X7R1H106KRT06 (10 uF 50 V
  X7R, 5 mm pitch, KiCad `C_Disc_D6.0mm_W4.4mm_P5.00mm`).
  Boards from before the rule, settled 2026-12-11: **to ceramic** ac2 C23,
  lps1 C11, ohm1 C5, psu1 C4 C11; **electrolytic approved** (no ceramic
  does the job) lps1 C1 C2 (10,000 uF reservoir, Nichicon LGU), lps1 C13
  and psu1 C1 (470 uF output, Rubycon ZLH), level16 C1 (100 uF VMID,
  Rubycon ZLH).
- **Surface mount only when the part has no through-hole version** (e.g.
  MAX31855, MCP3421, AMC3330). Each such part says so in the board's BOM.
- **Every surface-mount footprint has extended pads.** Use KiCad's
  `_HandSolder` / `_Handsoldering` variant where there is one; otherwise make
  one in `lib/rv_series.pretty` with `lib/make_handsolder_footprints.py` (or a
  part's own generator, e.g. `make_dwe16_footprint.py`). Pads are lengthened
  **outward only**: the inner ends stay on the standard land pattern, so pin
  spacing, row spacing and any isolation creepage between the rows don't
  change.
- Boards with surface-mount parts include the paste layer(s) in their Gerbers.

| Board | Surface-mount part | Why | Footprint |
|---|---|---|---|
| tc4 | MAX31855K (x 4) | SOIC-8 only | `SOIC-8_3.9x4.9mm_P1.27mm_HandSolder` (pads 2.7 mm) |
| bat1 | MCP3421 | SOT-23-6 only (no DIP) | KiCad `SOT-23-6_Handsoldering` |
| ac2 | AMC3330 (x 2) | SOIC-16 wide only (isolated amplifier) | `TI_DWE0016A_..._HV_HandSolder` (TI HV pattern, pads 2.6 mm, 8.1 mm between rows kept) |
| dc3 | INA228 (x 3) | VSSOP-10 only (0.5 mm pitch, too fine for the board) | none on the board: each sits on a generic MSOP-10 to DIP-10 adapter in two 1x5 female headers (`INA228_MSOP10-DIP10_Adapter_W7.62mm_Socket`, `lib/make_ina228_adapter_footprint.py`) |
| ohm1 | ADS1220 | TSSOP-16 or VQFN only | `TSSOP-16_4.4x5mm_P0.65mm_HandSolder` (pads 2.3 mm; the 0.65 mm pitch is fanned out to the router's grid in `build_ohm1.py`) |
| ohm1 | ISO7741 | SOIC-16 wide only (digital isolator) | the ac2 `TI_DWE0016A_..._HV_HandSolder` (TI's DW pattern is the same) |
| ohm1 | BAV199 (x 4) | SOT-23 only (low-leakage clamp pair) | KiCad `SOT-23_Handsoldering` |
| fresh2 | SCL3300-D01 | DFL-12 only (inclinometer) | `Murata_SCL3300_DFL-12_8.6x7.6mm_P1.0mm_HandSolder` (pads 2.0 mm, from Murata's land pattern; the 1.0 mm pitch fanned out to the router's grid in `build_fresh2.py`) |

## 3b. Known protection on every input and output

Every pin that leaves the board has a **known** protection: what limits the
current, what clamps the voltage, and what it survives. It doesn't have to be
perfect, but it must be written down, and **the normal cases below may not
destroy a part**. Blowing the off-board fuse or reading wrongly is
acceptable. A burnt part, a burnt trace or a damaged chip is not.

The cases that must be survived, each on its own:

| # | Case |
|---|---|
| N1 | **Board off, inputs live.** The board unpowered (12 V off, its fuse blown, or not yet connected) while its inputs, outputs, sensors, ribbons and RS485 bus are still live from the RV and the other boards |
| N2 | **12 V reversed** at J5 / J50, or on the bus cable's pin 4 (pins 3 and 4 swapped: every board beyond it), on its own or with other boards on the same bus |
| N3 | **Pins swapped within one connector or group**: pin order, RS485 A / B, a sense pair or sensor wires swapped, IN / OUT tabs swapped, an unkeyed cable fitted reversed or one pin over |
| N4 | **A short to GND** on an output or sensor wire (a chafed wire), where the board drives it |

Out of scope: a cable in the wrong connector, 12 V on a signal pin, a system
above the board's rating. Where a result is known for one of these anyway,
the README records it, but no part is added for it.

Each board's README has a **Protection** table: every connection, its
protection, and the result of each case that applies. Where a case still
damages something and fixing it costs more than it is worth, the README says
so in that table and the silkscreen warns about it.

## 4. RS485 bus (boards with a microcontroller)

Boards that talk to a PC or to each other do it over one shared RS485 bus,
**Modbus RTU**, default **address 1, 19200 baud, 8N1** (address and baud set
per board and kept in flash). USB stays as a second port where a board has it.

- **Connector:** two **JST XH 4-pin, 2.5 mm, vertical** (B4B-XH-A) on the
  right edge, wired straight through so boards daisy-chain:
  **1 = A, 2 = B, 3 = GND, 4 = +12 V** (see "12 V on the bus connector"
  below). Twisted pair for A/B; always run the GND wire.
- **Standard position:** pin 1 of the two connectors at **(95.5, 60.7)** and
  **(95.5, 77.2)**, rotated 270 (pins downward), below the right-edge bank
  header: 16.5 mm apart, clear of the corner standoff, with the RS485 module
  kept out of the connectors' finger room.
- **Transceiver: the RS485 module** (`rs485mod/`, 23.4 x 16.2 mm), a small
  board that plugs into the main board's **U4** (two 1x4 female headers on
  the DIP-8 pattern, 1.0 mm holes; pin 1 at **(64.5, 60.0)**) in the standard 8-pin transceiver pinout: 1 RO, 2 RE#,
  3 DE, 4 DI, 5 GND, 6 A, 7 B, 8 3V3. Everything RS485 is on the module:
  the 3.3 V half-duplex THVD2410 (SOIC-8; A / B survive +-70 V), the DE pull-down (DE + RE# tied,
  so a booting board only listens), the RO pull-up, decoupling, TERM, BIAS
  and an SM24CANB TVS on A/B (module v2, 2026-12-06). A dead transceiver is a module swap, and an
  RS485 fix is a new module, not a re-spun board. The main board has only
  the socket: the module covers U4 pin 1 + (-1.4 .. 22.0, -1.4 .. 14.8) mm,
  less a 5 x 1 mm notch at the top right, and U4's courtyard is that outline,
  so DRC keeps every other part out from under it. A board whose right side
  is full may move the module (`RS485_AT` in its build script; J6 / J7 stay
  put and A / B run further): level16 has it in the bottom middle, below the
  Pico.
- **Termination:** 120 R + 100n in series (AC termination: no DC current,
  even with 12 V on the bus) across A-B on the module's **TERM** jumper,
  fitted only on the two boards at the physical ends of the cable.
- **Cable:** A and B **twisted together** as one pair: the receivers read
  only A minus B, so noise picked up equally by both wires cancels, and the
  120 R terminators match a twisted pair's impedance (about 120 ohm). GND
  runs in the same cable (the common-mode reference). 22 AWG stranded, the
  largest the XH crimps take (22-28 AWG); solid Cat5 crimps poorly in XH.
  On the bus-powered 4-pin cable: two twisted pairs, **A with B** and
  **+12 V with GND** (a small loop for the 12 V current, so its pulses
  couple less into the data pair), e.g. 2-pair 22 AWG stranded RS485 /
  instrument cable. A shield is optional at RV lengths; if there is one,
  connect it at one end only.
- **12 V on the bus connector** (series standard 2026-12-06, first on
  tank5). J6 / J7 are JST-XH **4-pin**: 1 = A, 2 = B, 3 = GND, **4 = +12 V**,
  straight through. The board script
  sets `BUS_POWER` before exec'ing `lib/pico_rs485_block.py`:
  - `True` (**bus-fed**: level16, fresh2, ac2, dc3, ohm1, tach2): no 12 V tabs;
    pin 4 -> F80 PTC (`BUS_PTC`, hold at 60 C at least 1.25 x `BUS_MAX`,
    the board's maximum; both are printed in the back RS485 notes) -> D80
    -> V+, placed by `BUS_POWER_POS`. An overload trips that board's PTC,
    not the chain; a hard short right at the board can blow the chain's
    fuse as well, and a short on pin 4 before F80 always does.
  - `"thru"` (**pass-through**: io16, tc4, ui2, bat1, 1.05-2.2 A each): pin 4
    only runs from J6 to J7; the board keeps its 12 V tabs. Make its tab
    GND wire the heavier, shorter one (16 AWG or heavier, to the bus feed's
    ground point). Pin 3 (the bus GND) is passed straight from J6 to J7
    as well (1.5 mm) and joins the board's GND only through **F81**
    (MF-R040 PTC, placed by `GND_PTC_POS`): the RS485 reference needs no
    current, little load current takes the bus GND, and with J50 off F81
    trips instead of loading the 22 AWG wire and XH contacts.
  The bus cable's 12 V is fused once at its start (3 A, the XH contact
  rating; a time-delay fuse or a breaker, so a board's PTC gets the first
  chance at a short): add up the bus-fed boards' maximums on one chain (0.1-0.25 A
  each). 4 pins, not 5: two 5-pin housings with their finger room don't fit
  between the IN header and the corner standoff. A mis-crimp can put 12 V
  on A / B: module v2 (THVD2410, AC termination, 2k7 bias) survives it, the
  bus just stops while it lasts. See `fresh2/DESIGN.md`.
- **Bias:** 2k7 A to 3.3 V and B to GND on the module's **BIAS** jumpers
  (a 2x2 header fitted with two shunts along its rows, marked by two bars on
  the silkscreen; 3V3 and GND sit on the diagonal, so shunts turned 90
  degrees can't short 3V3, but they reverse the bias, the idle bus reads
  0 and nothing gets through). **Fit it on one board per bus, a board that
  is on whenever the bus is used.** The THVD2410s read a dead bus as 1, but
  their thresholds are only +-40-200 mV and an AC-terminated bus has no DC
  load at idle, so unbiased, noise between frames can read as start bits.
  With AC termination the biased idle bus sits at 2-3 V across A-B. A PC
  adapter: switch off its own 120 R (it would pull the bias to about 70 mV,
  under its threshold); if it can't be switched off, put the adapter at one
  end of the bus in place of that end's TERM.
- **Power:** a board with an RS485 port must run from the 12 V input alone (the
  Pico boards: 1N5822 -> V+ -> 1N4001 -> R-78E5.0-0.5 switcher -> 1N5819 -> VSYS,
  top edge right of the Pico, the module body toward the edge).
- The Pico boards share this whole section as code: `lib/pico_rs485_block.py`
  (socket, connectors and placement), `lib/pico_rs485_silk.py` (silkscreen),
  `rs485mod/` (the module, a board of its own) and
  `lib/firmware/` (PIO UART + Modbus RTU slave). Modbus registers 100 and up
  are the same on every board: holding 100 = address, 101 = baud / 100;
  input 100 = firmware version, 101 / 102 = good / bad-CRC frame counts.

## 4a. Room around connectors

Every connector leaves room for its mating part and for the fingers that
unplug it, not just a clean courtyard. `lib/check_connector_room.py <board>`
checks it, and a board isn't done until it reports 0 problems:

| Connector | Keep clear (no other part) |
|---|---|
| 1/4" quick-connect tab | the insulated receptacle (8.5 x 6.5 mm) plus 6 mm on both faces you pinch |
| 20-pin box header | 4 mm at both ends (to pull the plug), 1.5 mm along the sides |
| JST-XH | 3 mm all round |
| Pin headers (jumpers, cables) | 1.5 mm all round |
| Thermocouple socket | 1.5 mm round the socket (its plug pushes in from outside the board edge) |
| 4 mm banana socket (right-angle, board edge) | 1.5 mm round the socket's body (the plug pushes in from outside the board edge) |
| Mounting holes | a 4 mm radius for the standoff |

Finger room may overlap another connector's finger room (you unplug one at a
time) or run off the board edge. Beyond the minimum: spread parts out
wherever the board has room.

## 5. Silkscreen conventions

- Front: bank name, pin 1 marker and a pinout legend beside every header; part
  values above each column of repeated parts.
- Back: the resistor math a user would need to change thresholds, ranges or
  LED brightness in the field.

## 6. Files per board

Each board lives in its own subfolder with `build_*.py` (+ `silk_*.py`), the
`.kicad_pcb`, `*_gerbers.zip`, `bom_*.csv`, `README.md` and renders. Every
board also has a **one-page schematic**, `<board>.kicad_sch` and
`<board>_schematic.pdf`, in the traditional style (wires flowing left to
right, power and ground symbols). It is generated from the board by
`lib/make_schematic.py`, so it never drifts from the PCB; regenerate it
whenever the board changes. It also has a **`DESIGN.md`** (theory of operation for its
own circuits; the shared ones are in the root `DESIGN.md`) and a **`TESTING.md`**
(power-up and test steps after the common ones in the root `TESTING.md`). Parts come
from the common kit in `PARTS_REVIEW.md` wherever the circuit allows. Every
board folder must have **`render_top.png`, a top-down 3D view** (KiCad
`kicad-cli pcb render --side top -w 1600 -h 1600 --quality high`), refreshed
whenever the board changes; `render_bottom.png` and `render_angle.png` are
optional extras. Boards are
generated with KiCad 10's Python and checked with KiCad DRC (all severities)
before export.

Only the Gerber zip is kept: export Gerbers and drill files to a temporary
folder and zip them, rather than leaving a `gerbers/` folder beside the zip.
DRC reports (`drc.json`) and KiCad's per-user `*.kicad_prl` files are not kept
either.

A board's `build_*.py` holds only its parts, placement and routing order. The
shared generator is `lib/pcb_router.py` (nets, footprints, grid maze router)
and `lib/pcb_finish.py` (stub cleanup, GND stitching, outline, pours,
silkscreen, save); Pico boards also exec `lib/pico_rs485_block.py` and
`lib/pico_rs485_silk.py`. Fix the router once, in `lib/`.

Shared parts not in KiCad's library live in `lib/rv_series.pretty` (footprints)
and `lib/rv_series.3dshapes` (simple 3D bodies), with the scripts that
generate them; the source datasheets are in `lib/datasheets/`.

## 7. Boards

| Folder | Board | 12 V max | Fuse | Series status |
|---|---|---|---|---|
| `io16/` | IO16 v2: Raspberry Pi Pico, 2 x OUT-SINK (16), 1 x IN (7, pin 19 n/c), no per-channel LEDs, RS485 Modbus + USB (4-pin bus, pin 4 passed through; 12 V tabs) | 2.2 A | 4 A | **Compliant** |
| `tc4/` | TC4 v2 (I/O + thermocouples): Pico, 1 x OUT-SINK (8), 1 x IN (8), 4 x type-K (MAX31855K under each socket on the board's underside; Omega PCC-SMP sockets, TC1 on the left edge, TC2-TC4 on the bottom edge), no per-channel LEDs, RS485 Modbus + USB (4-pin bus, pin 4 passed through; 12 V tabs) | 1.15 A | 2 A | **Compliant** |
| `ui2/` | UI board: Pico, 1 x 20x4 HD44780-type display (16x2 / 20x2 / 16x4 by setting) via a 74AHCT541 level buffer, 1 x OUT-SINK (8 LEDs, via MCP23017 + ULN2803A), 1 x IN-SW (8 buttons), 2 rotary encoders, RS485 Modbus + USB (4-pin bus, pin 4 passed through; 12 V tabs) | 1.15 A | 2 A | **Compliant** |
| `level16/` | RV holding-tank levels, 16 probes in up to 4 tanks: Raspberry Pi Pico, 2 x PROBE (8 each, one common drive, two 74HC4051s), no per-channel LEDs, RS485 Modbus + USB, 12 V from the 4-pin bus. Replaces level8; tank5's probe half on tank5's layout | 0.1 A | F80 PTC 0.25 A | **Compliant** |
| `fresh2/` | Fresh tanks and trailer level: Pico, 2 pressure-sensor inputs on the Pico's ADC, SCL3300 tilt sensor, pump-running input, 1 x OUT-SINK (8: a 6-LED level panel at the trailer front, 2 spare), no per-channel LEDs; RS485 Modbus + USB, 12 V from the 4-pin bus. Replaces tank5 (its probes moved to level16) | 0.25 A (the level panel included) | F80 PTC 0.50 A on the board; the bus cable fused once (3 A) | **Compliant** |
| `bat1/` | Battery monitor, one 200 A / 75 mV shunt: Pico, MCP3421 shunt ADC, battery voltage, 2 NTC inputs, 1 x OUT-SINK (8 alarm outputs, no LEDs), RS485 Modbus + USB (4-pin bus, pin 4 passed through; 12 V tabs) | 1.05 A (about 10 mA itself) | 2 A | **Compliant** |
| `tilt6/` | Trailer level panel: 6 x 10 mm LEDs in a cross with their resistors, a load board on fresh2's OUT-SINK bank (J1 IN: 1, 3 V+, 5-15 OUT1-6; 17, 19 and the even pins not connected, so a reversed ribbon is harmless); no GND net, no pours | 0.1 A from fresh2's bank V+ (2 LEDs on in use, 20 mA) | fresh2's F80 | **Compliant** (load board) |
| `relay4/` | 4 x T9A 30 A relays on an OUT-SINK bank, IN + THRU (two boards per bank) | 0.35 A (0.7 A with THRU board) | 2 A | **Compliant** |
| `tow7/` | TOW7 v2, 7-way trailer light pass-through on 6.35 mm quick-connect tabs: 7 in, 7 out, LED per line, 2 extra GND, a BRAKE tab for the breakaway switch, fused +12V AUX, TAIL and REV outputs (Trailer Light Interface Rev J on the series outline) | LEDs only (lines 15 A each, the tab's rating) | - (extra outputs fused on board: 20 / 10 / 10 A) | **Outline and holes only**: no banks or 12 V input (a wiring board) |
| `ac2/` | AC power monitor, 120/240 V split phase: Pico, 2 x AMC3330 reinforced isolated amplifiers (mains section bottom left, 6 mm isolation gap, slots), MCP3208 ADC, 2 CT inputs on JST-XH (the RS485 connector), L1 / N / L2 on 1287-ST tabs, RS485 Modbus + USB, 12 V from the 4-pin bus | 0.15 A (about 60 mA) | F80 PTC 0.40 A | **Compliant** (no banks; mains on board, see `ac2/DESIGN.md` section 1) |
| `dc3/` | DC power monitor, 3 channels (one per edge), 0-60 V, 10 A each on the board or an external shunt: Pico, 3 x INA228 on plug-in adapters, 5 mR through-hole shunts, IN / OUT on 1287-ST tabs, RS485 Modbus + USB, 12 V from the 4-pin bus | 0.1 A (about 60 mA) | F80 PTC 0.25 A | **Compliant** (no banks: a measurement board) |
| `ohm1/` | Resistance meter, 2-wire / 4-wire, 0 Ω to about 100 MΩ, isolated measuring side (30 V DC tolerant): Pico, ADS1220 with ratiometric current source and divider ranges, ISO7741 + NME0509, 4 reed relays, short buzzer, 4 mm sockets on the bottom edge + JST-XH, RS485 Modbus + USB, 12 V from the 4-pin bus | 0.15 A (about 125 mA) | F80 PTC 0.40 A | **Compliant** (no banks: a measurement board) |
| `tach2/` | Two tach / pulse inputs, 0.1 Hz-100 kHz, +/-60 V: Pico, per channel a 100k / 22k differential divider with BAT46 clamps, LM2903 comparator, PWM-set threshold (MCP6024 buffers), 6-way DIP switch (SE, pull-ups, filters, hysteresis), 12 V / 5 V sensor power through a PTC, JST-XH; BC337 pulse output per channel; RS485 Modbus + USB, 12 V from the 4-pin bus | 0.25 A (about 15 mA itself) | F80 PTC 0.50 A | **Compliant** (no banks: a measurement board) |
| `psu1/` | PSU1, 15 A backup supply: off-board Mean Well LRS-200-15 (14.9 V), back-to-back IRFB7440 AC switch, battery cut-off and run switch (N-FETs, charge-pump gate drive, LM339 logic), 13.8 V float charger, 15 A ATO auto-reset breaker, 7 LEDs, 1287-ST tabs; no mains on the board | n/a: it is the supply (15 A out) | F1 15 A on the output; 20 A ATO at the battery; T6.3 A at the AC inlet | **Outline and holes only**: no banks, no 12 V input, no RS485 (the supply) |
| `lps1/` | LPS1, linear 12 V / 9 V / 5 V supply, 3 A (for the CNC machine): off-board 120 V toroid (15 VAC for 12 V), SB560 Schottky bridge, 2 x 10,000 uF, LM338T at the top edge for an off-board heatsink, voltage by two jumper pairs, TL431 + BT152 crowbar across the regulator's input, three ATO-fused outputs, 0 V-to-earth jumper, 2 LEDs, 1287-ST tabs; no mains on the board | n/a: it is a supply (3 A out) | F1 5 A main (the crowbar blows it); F2-F4 per output; T1.6A at the AC inlet | **Outline and holes only**: no banks, no 12 V input, no RS485 (a supply) |
| `gpib1/` | GPIB1, lab bridge (not an RV board): Keysight / HP 3458A on GPIB as a SCPI DMM over raw TCP 5025; W5500-EVB-Pico2 (RP2350 + W5500 + RJ45), SN75160B + SN75161B, board-mount IEEE-488 receptacle, TX / RX LEDs, 12 V tabs; no RS485, no banks (see `gpib1/README.md`) | 0.25 A (about 175 mA at 12 V, 230 mA at 9 V) | 1 A | **Outline, holes and 12 V tabs only**: no banks, no RS485 (a lab instrument) |
| `ipfind1/` | IPFIND1, Chassis IP Finder (handheld, not an RV board): listens on a chassis' Ethernet port (W5500 MACRAW, sends nothing) and shows its IP, gateway, hostname and MAC; W5500-EVB-Pico2, NHD-0420H1Z 3.3 V 20x4 LCD on sockets over the board, Keystone 1043P protected 18650 on the back, MCP73831 charger from the module's USB-C, slide power switch, CAPTURE / NEXT buttons; no 12 V, no RS485, no banks (see `ipfind1/README.md`) | n/a: battery (about 190 mA from the cell) | the cell's own protection; Q1 reverse-cell block | **Outline and holes only**: no banks, no 12 V input, no RS485 (a handheld tool) |

### Archive (`archive/`, not part of the series)

| Folder | Board | 12 V max | Fuse | Status |
|---|---|---|---|---|
| `archive/rv_level_1ch/` | RV antifreeze level sensor, 1 channel (the first design) | 0.51 A | 1 A | Not compliant: 80 x 56.5 mm, screw terminals |
| `archive/level4/` | RV level sensor, 4 channels, analog detectors, OUT-SINK + OUT-LOGIC; superseded by `level8/` (now `level16/`) | 1.05 A | 2 A | Compliant, retired |
| `archive/rv_level_4ch/` | RV antifreeze level sensor, 4 channels, superseded by `level8/` | 0.64 A | 1 A | Not compliant: 99.5 x 82.5 mm, screw terminals |
| `archive/tank5/` | Every RV tank on one board (16 probes, 2 pressure sensors, tilt); the first bus-fed board. Split 2026-12-07 into `fresh2/` and the probe board, `level16/` | 0.15 A | F80 PTC 0.40 A | Compliant, retired |
| `archive/level8/` | RV level sensor, 8 probes + common, Pico, 1 x PROBE, RS485 + USB, bus-fed; replaced 2026-12-07 by `level16/` (16 probes, 4 tanks) | 0.1 A | F80 PTC 0.25 A | Compliant, retired |
| `archive/level8_unfinished/` | 8-channel level sensor - too dense to route on 2 layers with this generator | - | - | Unfinished - do not order (no Gerbers) |
