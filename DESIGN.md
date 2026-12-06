# 100-square design: the shared circuits

How the circuits that several boards share work, and why the values are what
they are. Each board's own `DESIGN.md` covers the rest and points back here.
Part tolerances and substitutes are in [PARTS_REVIEW.md](PARTS_REVIEW.md); the
mechanical and pinout rules are in [BOARD_SERIES.md](BOARD_SERIES.md).

## 1. How the boards fit together

```
   12 V battery / converter --- fuse --- 12 V tabs (J5, J50) on each board
                                                  |
   PC (USB) ---- Pico board ---- 20-pin ribbon ---- load board (relay4)
                    |
   RS485 (Modbus RTU), 3-wire daisy chain: io16 -- tc4 -- ui2 -- level8 -- PC adapter
```

- **Banks** (20-pin ribbon): eight channels plus a bank supply (pins 1 and 3)
  and a ground beside every signal (the even pins). One cable type for every
  bank.
- **RS485 bus:** every Pico board is a Modbus RTU slave with its own address.
  A PC with a USB-RS485 adapter, or a future master board, talks to all of
  them over one twisted pair.
- **USB:** every Pico board also has its USB port, for setup, firmware and
  testing from a PC.
- **Ground** is common everywhere: banks, RS485, USB and the 12 V negative.
  Nothing in the series is isolated.

## 2. 12 V input

Each board takes 12 V on two 6.35 mm (1/4") quick-connect tabs at the same
spot, top left: **J50 = GND** (nearer the edge) and **J5 = +12 V**. A 1N5822
Schottky diode (D80; D1 on relay4) in series with J5 feeds the board's **V+**.
On the boards with output banks, V+ is the bank supply (bank pins 1 and 3),
which also feeds the output LEDs and the ULN2803A flyback diodes.

- **Why tabs:** a crimped receptacle on a tab holds up to vibration better
  than a screw terminal, and tow7 and relay4's relays use the same 1/4" size,
  so one crimper and one receptacle type cover the series.
- **Fuse off-board** at about 1.5 x the board's worst-case current (printed
  next to the tabs). The fuse protects the wiring; the board can't protect
  the wiring itself.
- **Reverse polarity:** the diode blocks a reversed supply for the whole
  board. Without it, a reversed feed would run backwards through the
  ULN2803A's internal diodes, close to a short: a dead driver chip and a
  blown fuse. The cost is about 0.45 V of drop and some warmth at full load
  (io16 at 2.2 A: about 1 W in the diode, which is within its rating).
- **Boards in a chain:** V+ travels down the bank ribbon to a load board, so
  two boards that each have their own 12 V feed simply share V+ through
  their diodes; neither can back-feed the other's input.

## 3. 5 V supply and how the Pico is powered (Pico boards)

```
V+ --|>|-- VIN --[R-78E]-- +5V --|>|-- VSYS (Pico pin 39)
    D81 1N4001   U5           D82 1N5819
            C81 1u     C82 100n           USB VBUS --|>|-- VSYS (inside the Pico)
```

- **U5** is a RECOM R-78E5.0-0.5, a switching module with the 7805 pinout
  (the 1 A R-78E5.0-1.0 fits the same holes if a board ever needs it). It
  turns 10.5-15 V (7-28 V) into 5.0 V at up to 95 % efficiency, so it needs
  no heatsink and draws about half the 12 V current a 7805 would.
- **Why not a 7805:** a TO-220 standing up is about 19 mm tall and levers on
  its leads in an RV's vibration; laid flat it needs a 10.5 x 21 mm patch on
  every board. The R-78E is 11.6 x 8.5 x 10.4 mm, no taller than the 1N5822,
  the box headers or the 10 u electrolytics. It stands with its body toward
  the top edge (pins 8 mm in) and D81, C81, D82, C82 sit in a row under it.
- **D82** (Schottky, about 0.3 V drop) feeds the Pico's VSYS pin. The Pico
  already has its own Schottky from USB VBUS to VSYS, so the two sources are
  diode-OR'd: the Pico runs from 12 V, from USB, or both at once, and neither
  source can back-feed the other.
- **The Pico's own buck-boost** converter makes 3.3 V from VSYS (1.8-5.5 V
  in). Its 3V3 pin (up to about 300 mA) feeds the RS485 transceiver, the
  input pull-ups, the MCP23017, the MAX31855s and the 74HC4051.
- **Cost:** about 3-4 USD against 0.5 for a 7805. Another 7805-pinout
  switching module with a body no bigger than 11.6 x 8.5 mm also works
  (e.g. Traco TSR 0.5-2450); in a pinch a TO-220 7805 fits the same holes,
  standing up.

## 4. RS485 and Modbus RTU (Pico boards)

### Hardware

```
                     ┌──────── RS485 module (in U4) ────────┐
Pico GPIO TX --> DI  ┐                                       │
Pico GPIO RX <-- RO  ├ SP3485 (3.3 V) ─ A ──┬─ SM712 ─┬──────┼── J6 pin 1 ── J7 pin 1 ── (to the next board)
Pico GPIO DE --> DE  │                 B ──┴─ TVS  ──┴──────┼── J6 pin 2 ── J7 pin 2
             └-> RE# ┘  + TERM, BIAS, pull-up / pull-down    │   GND ─ J6 pin 3 ── J7 pin 3
                     └───────────────────────────────────────┘
```

- **The RS485 module.** The whole RS485 circuit is on a small plug-in board
  (`rs485mod/`) in the main board's U4 (two 1x4 female headers on the
  DIP-8 pattern; the module's plug is standard square-pin header), in the
  standard 8-pin transceiver pinout. The main board has only the socket and J6 / J7. A
  transceiver killed by a wiring fault is a module swap, and an RS485 design
  fix is a new module rather than nine re-spun boards. Its parts (module
  references): U1 SP3485EN, D1 SM712, C1 100n, R1-R5, JP1 TERM, JP2 BIAS.
- **One transceiver, half-duplex.** DE (driver enable) and RE# (receiver
  enable, active low) are tied together. High means transmit; low means
  receive. **R4 (10k)** on the module pulls DE low, so a board that is
  booting, resetting or crashed (or a module plugged into a board with no
  firmware) only ever listens and can't jam the bus.
- **R5 (10k)** pulls RO up. While the transceiver transmits, its receiver
  output floats, and R5 keeps the Pico's RX line idle-high instead of
  picking up noise.
- **D1 SM712** guards A and B against surges and static on the bus cable.
  Its stand-off is the RS485 common-mode range (-7 / +12 V), so it stays off
  in normal use; it conducts from about 13.3 V (or below about -7.5 V).
- **J6 and J7 are the same bus**, wired straight through. The cable comes in
  on one and leaves on the other.
- **Termination (module JP1, R1 120 ohm):** RS485 is a transmission line. A
  120 ohm resistor across A-B at **each physical end** of the cable absorbs
  reflections. Fit TERM on the first and last board only. At 19200 baud on
  an RV-length bus, reflections barely matter, but termination is cheap.
- **Bias (module JP2, R2/R3 330 ohm 1 %):** when nobody transmits, the bus
  floats and receivers could see noise as data. Pulling A up and B down holds
  the idle bus at a defined "1" (A above B). With both ends terminated (60
  ohm across A-B), the idle voltage is

      Vab = 3.3 V x 60 / (330 + 60 + 330) = 0.27 V

  (0.26 V with ten receivers on the bus, 0.256 V with a 3.2 V rail and 1 %
  parts), above the SP3485's 0.2 V threshold. 390 ohm gave only 0.23 V
  with ten receivers, too close to it. The shunts go along JP2's rows
  (pins 1-2 and 3-4, the two bars on the silkscreen): turned 90 degrees they
  reverse the bias and the idle bus reads as a 0. Fit both BIAS shunts on
  **exactly one** board per bus (or none, if the PC's adapter already
  biases). Bias on several boards just loads the bus.
- **Cable:** A and B on a twisted pair, and always run the GND wire. The bus
  can span hundreds of metres, far more than an RV needs.

### Firmware (lib/firmware)

- **Serial:** a PIO state machine runs the transmit side (8 PIO clocks per
  bit). It raises DE one bit time before the first start bit, and drops it
  right after the stop bit of the last byte waiting. The bus is handed back
  in a few microseconds, with no CPU timing involved. A second state machine
  receives, checks each stop bit and drops framing errors. Interrupts move
  bytes to and from buffers, so the main loop being busy can't lose or
  stretch a byte.
- **Frames:** a Modbus RTU frame ends after 3.5 character times of silence
  (2.0 ms at 19200 baud; 1.75 ms minimum above that). The frame is then
  checked (CRC-16), answered if it is addressed to this board, and carried
  out silently if it is a broadcast (address 0).
- **Registers 100 and up are the same on every board:**
  - holding 100: Modbus address
  - holding 101: baud rate / 100
  - input 100: firmware version
  - input 101 / 102: good frames / CRC errors

  Address and baud are saved in the Pico's flash. A baud change takes effect
  after the reply has been sent.
- **Safety:** a comms watchdog (holding register 1 or the USB `W` command)
  turns every output off if no request arrives in time. A hardware watchdog
  resets the Pico if the firmware hangs. Outputs are off at reset.

## 5. IN bank: voltage inputs (io16, tc4)

```
INn (bank) --[47k]--+-- Pico GPIO (internal ~50k pull-down)
        |           |
        |          ===100n    ▲ 3V3 Zener (cathode to the GPIO)
        |           |         |
        |          GND       GND
        +--[2k2]--|>|-- GND   (input LED, lit by the input itself)
```

- **Threshold:** the 47k series resistor and the Pico's internal pull-down
  (50-80k) form a divider. The RP2040 reads "high" above about 2.0 V at the
  pin, so

      Von = 2.0 V x (R + 50k) / 50k  -> about 3.9 V with 47k

  A different series resistor moves the threshold (10k -> about 2.4 V,
  100k -> about 6 V). That's the "field change" printed on the back of the
  board. Don't go below 10k (see Protection).
- **Protection:** the 3V3 Zener clamps the pin; the 47k limits the current
  (24 V in -> about 0.5 mA). With the board off (12 V off or its fuse blown)
  and an input still at 14.6 V, the current goes through the Pico's
  protection diode into its dead 3.3 V rail: 0.3 mA per input with 47k, safe
  for the RP2040 and too little to power it up. (10k gave 1.4 mA per input,
  over 10 mA for a full bank, which can half-power the Pico.)
- **Filter:** 47k with 100n is about a 5 ms low-pass; the firmware adds a
  20 ms debounce (settable).
- **The input LED** is powered by the input signal itself, so it shows what is
  really on the wire even with the Pico dead.

## 6. OUT-SINK bank: ULN2803A outputs (io16, tc4, ui2)

```
V+ (bank pins 1,3) ---+----------------+-------- load ---- OUTn (bank pin)
                      |                |                     |
                    [2k2]           COM (pin 10)        ULN2803A output
                      |          flyback diodes              |
                    LED --> OUTn                         Darlington to GND
Pico GPIO / MCP23017 ---> ULN2803A input (2.7k inside)
```

- **The ULN2803A** is eight Darlington transistors with base resistors and
  flyback diodes. A logic-high input pulls the output to ground, so a load
  between V+ and OUTn turns on. The flyback diodes go to COM, which is tied
  to V+, and clamp relay and solenoid coils when they switch off.
- **Current:** driven from 3.3 V logic, each channel saturates reliably up to
  about 300 mA (the datasheet's input-on voltage climbs above 3 V beyond
  that). The whole bank should stay under about 1 A: chip heat, plus about 1 A
  per ribbon wire.
- **Output LED:** V+ -> 2k2 -> LED -> OUTn. It lights when the channel sinks,
  so it shows the real output state, load or no load.
- **Voltage drop:** about 0.9-1.1 V across a saturated Darlington. A 12 V
  load sees about 11 V; relay coils (operate at 9 V) don't mind.

## 7. Indicator LEDs, everywhere

    R = (supply - LED forward voltage) / current

| Supply | Resistor | Current with a red LED (Vf about 2 V) |
|---|---|---|
| 12 V (14.4 V charging) | 2k2 | 4.5 mA (5.6 mA) |
| 24 V | 4k7 | 4.7 mA |
| 3.3 V (Pico pin, level8) | 1k | 1.3 mA |

## 8. Shared firmware habits

- **Outputs off first.** The firmware sets every output low before starting
  USB or RS485.
- **USB text protocol** (any terminal, 115200 baud is ignored by USB CDC):
  one command per line, hex values with bit 0 = channel 1, `V?` for the
  version, `M?` / `M a b` for the Modbus settings.
- **Input-change events** are pushed over USB (`I hh`), so a PC doesn't need
  to poll.
- **The Pico's own LED:** slow blink = running, solid = an output is on.

## 9. Weatherproofing: enclosure plus conformal coating

In an RV the threat is condensation, dust and vibration, not standing water.
So the boards go in a closed enclosure and get a **conformal coating**. They
are **not potted** in epoxy:

- **Potting makes them unrepairable.** Every board has sockets, jumpers and
  connectors, and the socketed chips are the parts most likely to be swapped.
- **Potting traps heat.** The 5 V regulator and the ULN2803As (up to about
  1 A per bank) rely on air around them.
- **Potting strains solder joints.** Epoxy expands at a different rate from
  the parts, and an RV cycles from freezing to over 50 C.

The coating matters most on **bat1**, which sits in the battery bay and
measures microvolts across the shunt. A damp film across its shunt filter
would read as current.

### Materials

- **Coating:** acrylic (IPC type AR), preferably with a UV tracer, for
  example MG Chemicals 419D or HumiSeal 1B31. It comes off with its solvent
  and can be soldered through, so repairs stay easy. Silicone (type SR)
  copes with more heat but is harder to rework. Don't use urethane: it is
  nearly impossible to strip.
- **Masking:** Kapton tape, and masking dots or liquid peelable mask (for
  example MG 4201A).
- **Cleaning:** 99 % isopropyl alcohol and a stiff brush.
- **Enclosure:** IP65 or better, with cable glands and a breathable vent
  (a Gore-type membrane plug). Without the vent, heating and cooling pump
  damp air in through the glands, and it condenses inside.

### Process

Coat each board **after it passes its bench tests** (checklist item 25) and
before it goes into the RV.

1. **Clean:** scrub off all flux, no-clean flux included, with isopropyl
   alcohol and a brush. Let it dry for at least an hour. Coating over flux
   traps it against the board.
2. **Remove the plug-in parts:** the socketed chips, the jumpers (note where
   they were), and a socketed Pico. They go back after the coating cures.
3. **Mask** everything in the table below. Any part that is pressed onto,
   adjusted or moved must stay uncoated.
4. **Coat:** two thin coats, sprayed or brushed, 10-15 minutes apart, on
   both sides. Keep the spray off the masked parts. Thin coats beat one
   thick coat, which cracks and traps solvent.
5. **Cure** for 24 hours at room temperature (check the can).
6. **Inspect** under a UV torch: no bare patches between pins, no coating on
   the masked parts. Peel the mask off.
7. **Refit** the chips, jumpers and Pico, then do test step C8.

### What to mask on each board

**Every board:**
- the 12 V input tabs (J5, J50)
- the 20-pin box headers
- the four mounting holes
- the DIP sockets

**Every Pico board, in addition:**
- the RS485 JST-XH connectors (J6, J7)
- the RS485 module socket (U4). Coat the module on its own: mask its plug
  pins and its TERM and BIAS pins
- the Pico's USB socket and BOOTSEL button (if it's soldered on); if it's
  socketed, its header sockets

| Board | Also mask |
|---|---|
| io16 | - |
| tc4 | Thermocouple sockets J11-J14 |
| ui2 | Display header J11; encoder connectors J8, J9; contrast trimmer RV1 |
| level8 | - |
| relay4 | The relays' quick-connect tabs, and the gap between each relay body and the board (coating wicked into a relay can foul its contacts) |
| bat1 | Shunt connector J2; NTC connectors J3, J4 |
| ac2 | Mains tabs J1-J3 and CT connectors J10, J11. Coat the mains section and the slots under U2 / U3 well: it adds to the isolation |

The SIP resistor networks, the regulator, the TO-92 transistors and the
MAX31855 and MCP3421 chips **are** coated.

### Mounting and wiring

- **Mount the boards upright** with the cable glands at the bottom of the
  enclosure, so water runs away from the boards.
- **Leave a drip loop** in every cable below its gland.
- **Board finish:** order ENIG rather than HASL where you can. It costs a
  few dollars more, and it resists corrosion better on any copper that the
  coating misses. It is worth it for bat1 at least.
- **Off the board:** don't put dielectric grease into the JST-XH or box
  connectors. Their contacts are tin-plated and rely on contact pressure; the
  enclosure is what keeps them dry.

## 10. Protection of the shared circuits

The series rule (`BOARD_SERIES.md` section 3b) asks for a known result in
four normal cases: **N1** board off with its connections live, **N2** 12 V
reversed, **N3** wires swapped within one connector, **N4** a driven wire
shorted to GND. These are the results for the circuits every board shares;
each board's README has a **Protection** table for its own connections and
points here for these.

### 12 V input (J5 / J50)

D80 (1N5822, 40 V 3 A) in series with J5; the fuse is off the board.

| Case | Result |
|---|---|
| N2, the board on its own | D80 blocks 14.6 V (40 V rating). Nothing runs, nothing is harmed |
| N2, installed with other boards | J50 lifts this board's GND to +12-14.6 V. Its other ground connections (RS485 pin 3, bank-ribbon GND pins, a USB cable) then carry the reversed supply to the other boards' GND until **this board's 12 V fuse blows**. Keep that fuse at the printed size: the XH contacts take 3 A, a ribbon wire about 1 A (the GND pins are in parallel). Don't have a laptop on USB while testing a reversed feed: its USB ground is in that path. Each board's own connections in this case are in its table |
| N3, J5 and J50 swapped | the same as N2 |
| Known, out of scope | Over 28 V (a 24 V system at 28.8 V charge) exceeds U5's input. There is no load-dump clamp: 12 V systems only |

### 5 V supply and USB

The Pico's own VBUS Schottky and D82 (1N5819) into VSYS share the supply
between USB and 12 V; either can be present alone or both together.

### RS485 (J6 / J7: 1 A, 2 B, 3 GND)

On the RS485 module: SP3485EN, A and B -7 to +12 V working (±15 V
absolute); the driver is current-limited to 250 mA (the datasheet gives no
thermal shutdown: a short to GND holds up to about 0.8 W in the SOIC-8, so
it survives only because a node transmits briefly). D1 SM712 starts to
conduct above about 13.3 V on A or B (or below about -7.5 V); its clamp
voltage (19 V at 1 A) is above the SP3485's ±15 V rating, so it softens a
surge but is not full protection. R1 (TERM) and R2 / R3 (BIAS) are 0805. The module replaced the series' earlier
on-board MAX3485 (DIP-8) and its resistors and jumpers (2026-12-05): a
cheaper transceiver, a TVS on the bus, and one part to swap.

| Case | Result |
|---|---|
| N1, this board off, the bus live | The unpowered SP3485 stays high-impedance; nothing is harmed. If this board's module carries the BIAS jumpers, R2 (330R from A to 3V3) passes a few mA from the bus into its dead 3V3 rail: harmless, but the bus has no idle bias while the board is off. Put BIAS on a board that is powered whenever the bus is used |
| N2 | see 12 V input |
| N3, A and B swapped | No communication; nothing is harmed |
| N3, a cable with pin 1 and pin 3 swapped | One board's A or B lands on the other's GND: the driver current-limits, the bus is down, nothing is harmed |
| N4, A or B shorted to GND | The same: bus down, driver current-limited |
| Known, out of scope (decided 2026-12-05) | 12-14.6 V on A or B (a 12 V wire shorted onto the bus): the SP3485's receiver is inside its ±15 V rating (driving low into it is outside its current-limit range, but a dead bus isn't addressed). D1 SM712 has no maximum breakdown: a unit near its 13.3 V minimum conducts tens to hundreds of mA from the battery, overheats and usually fails short, holding the bus down. With BIAS fitted, R3 (B to GND) burns even at 12.0 V (0.44 W in an 0805; 0.65 W at 14.6 V) and R2 (A to 3V3) pushes up to about 35 mA into the main board's 3V3: the Pico's regulator can't sink current, so on a lightly loaded board 3V3 can rise toward the RP2040's limit. R1 (TERM) heats while a node transmits. Keep 12 V wiring away from the bus cable and put BIAS on a busy board; a damaged module is a plug-in swap. A ±70 V fault-protected transceiver (TI THVD2410 / THVD2450, same SOIC-8 pinout) with a 24 V TVS and larger resistors was considered and not taken |

### OUT-SINK bank (io16, tc4, ui2, bat1)

ULN2803A: 50 V, 500 mA per channel, flyback diodes to COM (= V+), **no
current limit and no thermal shutdown**. Output LEDs: V+ -> 2k2 -> LED ->
OUTn.

| Case | Result |
|---|---|
| N1, board off (or V+ fed by another board) | The Pico's pins are low, so every output is off. A voltage on an OUTn pin clamps through the flyback diode into V+ |
| N2 | D80 blocks; the reversed path through the ULN2803A's substrate and flyback diodes ends at D80 |
| N3, wires swapped in the bank | The wrong load switches. A load between V+ and GND is always on; a load between OUTn and GND never turns on. Nothing is harmed |
| N4, a load wire shorted to GND | The load turns on (it is between V+ and GND); the ULN2803A carries nothing. The V+ wire shorted to GND blows the 12 V fuse |
| Known limit | **A shorted load (OUTn to V+), or 12 V on an OUTn pin while that channel is on**: the Darlington passes 0.5-1 A with about 12 V across it and burns. Fuse each load near its source; keep each channel under 300 mA |

### IN bank (io16, tc4)

INn -> 47k -> 3V3 Zener + 100n -> Pico; INn -> 2k2 -> LED -> GND.

| Case | Result |
|---|---|
| N1, board off, inputs at up to 14.6 V | 0.3 mA per input through the Pico's protection diode into its dead 3.3 V rail: inside the RP2040's limits, and too little to power it up (all 8 inputs: 2.4 mA) |
| N2, installed | The board's GND sits at +12-14.6 V, so an input held at the system's 0 V (a lamp or load on it) is 14.6 V below the board: the Zener conducts forward through 47k (0.3 mA). The input's LED sees up to 14.6 V reverse through 2k2 against a 5 V rating; most LEDs block it, a weak one may fail. Nothing else is harmed. A floating (switched-off) input sees nothing |
| N3, an input swapped with another | Wrong channel reads; nothing is harmed |
| N3, an input swapped with a GND pin | The switch's feed is shorted to GND: its own fuse must blow (fuse every field supply). The board's GND pin carries it until then |
| N4, an input wire shorted to GND | Reads off |
