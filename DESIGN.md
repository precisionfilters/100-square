# 100-square design: the shared circuits

How the circuits that several boards share work, and why the values are what
they are. Each board's own `DESIGN.md` covers the rest and points back here.
Part tolerances and substitutes are in [PARTS_REVIEW.md](PARTS_REVIEW.md); the
mechanical and pinout rules are in [BOARD_SERIES.md](BOARD_SERIES.md).

## 1. How the boards fit together

```
   12 V battery / converter --- fuse --- 12 V tabs (J5, J50: io16 tc4 ui2 bat1)
                                 \-- 3 A fuse --- bus cable pin 4 (the other Pico boards)
                                                  |
   PC (USB) ---- Pico board ---- 20-pin ribbon ---- load board (relay4)
                    |
   RS485 (Modbus RTU) + 12 V, 4-wire daisy chain: io16 -- tc4 -- ui2 -- level16 -- PC adapter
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

The Pico boards with output banks (io16, tc4, ui2, bat1), relay4 and the
other non-Pico boards take 12 V on two 6.35 mm (1/4") quick-connect tabs at
the same spot, top left: **J50 = GND** (nearer the edge) and **J5 = +12 V**.
A 1N5822 Schottky diode (D80; D1 on relay4) in series with J5 feeds the
board's **V+**. On the boards with output banks, V+ is the bank supply (bank
pins 1 and 3), which also feeds the ULN2803A flyback diodes.

The light Pico boards (level16, fresh2, ac2, dc3, ohm1, tach2: 0.1-0.25 A)
take 12 V from **pin 4 of the 4-pin bus connector** instead (no tabs):
pin 4 -> F80 PTC -> D80 -> V+. One cable then carries RS485 and power, board
to board. The bus cable's 12 V is fused once where it starts (3 A, the XH
contacts' rating; time-delay), and each board's PTC trips on an overload on
that board without taking down the chain. PTCs are sized for a hot bay
(hold at 60 C at least 1.25 x the board's maximum): MF-R025 on level16 and
dc3, MF-R040 on ac2 and ohm1, MF-R050 on tach2 and fresh2. The banked boards would use up that 3 A on
their own, so they keep their tabs and only pass pin 4 on (BOARD_SERIES.md
section 4).

Every Pico board has an optional **power LED** (D90 + R90 2k2 from V+,
4.4 mA): on when 12 V reaches the board, not from USB alone. Leave it off
where the board's own draw matters (bat1).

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
Pico GPIO RX <-- RO  ├ THVD2410 (3.3 V) A ───────────────────┼── J6 pin 1 ── J7 pin 1 ── (to the next board)
Pico GPIO DE --> DE  │                 B ────────────────────┼── J6 pin 2 ── J7 pin 2
             └-> RE# ┘  SM24CANB TVS: A to GND, B to GND     │   GND ─ J6 pin 3 ── J7 pin 3
                        + TERM, BIAS, pull-up / pull-down    │  +12 V   J6 pin 4 ── J7 pin 4 (bus-fed boards: F80 -> D80 -> V+)
                     └───────────────────────────────────────┘
```

- **The RS485 module.** The whole RS485 circuit is on a small plug-in board
  (`rs485mod/`) in the main board's U4 (two 1x4 female headers on the
  DIP-8 pattern; the module's plug is standard square-pin header), in the
  standard 8-pin transceiver pinout. The main board has only the socket and J6 / J7. A
  transceiver killed by a wiring fault is a module swap, and an RS485 design
  fix is a new module rather than nine re-spun boards. Its parts (module
  references): U1 THVD2410, D1 SM24CANB, C1 100n, C2 100n, R1-R5, JP1 TERM,
  JP2 BIAS. (Module v2, 2026-12-06; v1 had an SP3485EN and an SM712, see
  "Wiring faults on the bus" below.)
- **One transceiver, half-duplex.** DE (driver enable) and RE# (receiver
  enable, active low) are tied together. High means transmit; low means
  receive. **R4 (10k)** on the module pulls DE low, so a board that is
  booting, resetting or crashed (or a module plugged into a board with no
  firmware) only ever listens and can't jam the bus.
- **R5 (10k)** pulls RO up. While the transceiver transmits, its receiver
  output floats, and R5 keeps the Pico's RX line idle-high instead of
  picking up noise.
- **U1 THVD2410** (TI): a 3.3 V half-duplex transceiver whose A and B
  survive +-70 V DC, powered or not, with a +-25 V common-mode range, a
  250 mA driver current limit and thermal shutdown. Its receivers are
  fail-safe: an open, shorted or idle bus reads as a 1. Its thresholds are
  only +-40-200 mV, though, so an AC-terminated bus still wants BIAS (below).
  1/8 unit load, up to 500 kbps.
- **D1 SM24CANB** (Littelfuse SM24CANB-02HTG, SOT-23, pin 3 common) guards A
  and B against surges and static on the bus cable: 24 V stand-off, starts
  to conduct at 26.7 V, clamps at 50 V (inside the THVD2410's 70 V). It
  stays off with 14.6 V on the bus.
- **J6 and J7 are the same bus**, wired straight through. The cable comes in
  on one and leaves on the other.
- **Termination (module JP1, R1 120 ohm + C2 100n):** RS485 is a
  transmission line. 120 ohm across A-B at **each physical end** of the
  cable absorbs reflections. Fit TERM on the first and last board only. It
  is AC termination: C2 in series passes the edges (120 ohm x 100n = 12 us,
  far longer than the cable's round trip) but no DC, so 12 V on the bus
  drives no current through R1, and an idle bus isn't loaded. At 19200
  baud on an RV-length bus, reflections barely matter anyway.
- **Bias (module JP2, R2/R3 2k7):** when nobody transmits, the bus floats.
  With AC termination nothing loads it at low frequency but the receivers
  (each THVD2410 about 96k, a 1-unit-load adapter 12k), so hum or noise of
  a few tens of mV between frames can cross a THVD2410's +-40-200 mV
  thresholds and read as start bits, and a PC's USB adapter reads it as
  data. Pulling A up and B down holds the idle bus at a defined "1" (A
  above B), 2-3 V across A-B with 2-10 modules, and 2k7 survives 14.6 V on
  the bus (79 mW in an 0805). **Fit both shunts on one board per bus, a
  board that is on whenever the bus is used.** Switch off a PC adapter's
  own 120 ohm, which would pull the bias to about 70 mV, under its 0.2 V
  threshold; if it can't be switched off, put the adapter at one end of
  the bus in place of that end's TERM. The shunts go along JP2's rows (pins 1-2 and
  3-4, the two bars on the silkscreen): turned 90 degrees they reverse the
  bias. (Module v1 had 330 ohm bias and DC termination for its SP3485, which
  needed 0.2 V with both ends terminated.)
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
        +--[10k]-- GND        (input load)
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
- **The input load** (10k to GND, 1.2 mA at 12 V) gives a leaky switch or a
  long floating wire a defined low; on its own the input is about 100k to
  GND. It holds a leak of up to about 0.4 mA under the 3.9 V threshold
  (the LED + 2k2 it replaced took about 1 mA). A 2-wire electronic sensor
  that leaks more needs 4k7 here (0.85 mA; 2.6 mA at 12 V, 45 mW at
  14.6 V). (Until 2026-12-06 an LED + 2k2 did this job and showed the input;
  the states now read over Modbus / USB.)

## 6. OUT-SINK bank: ULN2803A outputs (io16, tc4, ui2)

```
V+ (bank pins 1,3) ---+-------- load ---- OUTn (bank pin)
                      |                     |
                 COM (pin 10)          ULN2803A output
                flyback diodes              |
                                       Darlington to GND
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
- **No output LEDs** (since 2026-12-06): the state reads over Modbus / USB,
  and relay4 shows each relay's state with its own LED.
- **Voltage drop:** about 0.9-1.1 V across a saturated Darlington. A 12 V
  load sees about 11 V; relay coils (operate at 9 V) don't mind.

## 7. Indicator LEDs (power LED, relay4, tow7, psu1, ac2, ohm1, tach2, ui2's bank)

    R = (supply - LED forward voltage) / current

| Supply | Resistor | Current with a red LED (Vf about 2 V) |
|---|---|---|
| 12 V (14.4 V charging) | 2k2 | 4.5 mA (5.6 mA) |
| 24 V | 4k7 | 4.7 mA |
| 3.3 V (Pico pin: ac2, ohm1, tach2) | 1k | 1.3 mA |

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
- the 12 V input tabs (J5, J50), where fitted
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
| level16 | - |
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
| N2, installed with other boards | J50 lifts this board's GND to +12-14.6 V. Its other ground connections (bank-ribbon GND pins, a USB cable; RS485 pin 3 on a bus-fed board, or through F81, which trips, on a pass-through board) then carry the reversed supply to the other boards' GND until **this board's 12 V fuse blows**. Keep that fuse at the printed size: the XH contacts take 3 A, a ribbon wire about 1 A (the GND pins are in parallel). Don't have a laptop on USB while testing a reversed feed: its USB ground is in that path. Each board's own connections in this case are in its table |
| N3, J5 and J50 swapped | the same as N2 |
| Known, out of scope | Over 28 V (a 24 V system at 28.8 V charge) exceeds U5's input. There is no load-dump clamp: 12 V systems only |

### Bus 12 V (J6 / J7 pin 4)

Pass-through boards (io16, tc4, ui2, bat1) only join pin 4 from J6 to J7,
and pin 3 too, with their own GND tied to it through F81 (MF-R040 PTC).
Bus-fed boards take it through F80 (PTC) and D80 to V+. The chain is fused
once at its start: 3 A, time-delay (or a breaker).

| Case | Result |
|---|---|
| N1, a board off (F80 tripped, or nothing fitted) with the bus live | Pin 4 and A / B still pass to the next board |
| N2, the chain's feed reversed (pin 4 negative, pin 3 positive) | Each bus-fed board's D80 blocks. But every board's GND then sits at +12 V: a pass-through board's F81 trips (its GND is tied to the supply negative through J50), and a sensor or bank GND tied to the chassis, or a laptop on USB, shorts it until **the chain's fuse blows** (the 12 V input's "N2, installed" case). Nothing on a board is harmed with the fuse at 3 A; no laptop on USB while new bus cables go in |
| N3, a cable with pins 3 and 4 swapped | The same as N2, for every board beyond the swap |
| N3, pin 4 swapped with A or B | 12 V on A or B (RS485 table below); the boards beyond the swap lose 12 V, and the bus-fed ones' F80 / D80 hang on the other A or B line, which the drivers current-limit. Nothing is harmed |
| N4, an overload or short after F80 (V+ or its loads) | F80 trips (seconds at a few times its hold current, well under a second on a hard short) and the rest of the chain keeps running. A hard short close to the chain's start can blow the chain's fuse as well; a time-delay fuse makes that unlikely |
| N4, a short on pin 4 or its track to F80 | Before the PTC: the chain's fuse blows and every bus-fed board loses power |
| A pass-through board's J50 GND wire off | Its GND joins the bus cable's GND only through F81 (MF-R040 PTC): above about 0.8 A F81 trips and the board stops; below that the board keeps running on the bus GND, unnoticed but harmless. The bus and the other boards keep working |
| Known, out of scope | A bus cable in another 4-pin XH on a board (tach2 J1 / J2, ohm1 J8), or in ui2's 5-pin encoder headers J8 / J9 (one position down it shorts the chain's 12 V to GND and blows the chain's fuse): see those boards' READMEs |

### 5 V supply and USB

The Pico's own VBUS Schottky and D82 (1N5819) into VSYS share the supply
between USB and 12 V; either can be present alone or both together.

### RS485 (J6 / J7: 1 A, 2 B, 3 GND, 4 +12 V)

On the RS485 module (v2, 2026-12-06): THVD2410, A and B +-70 V DC
absolute, powered or not, +-25 V common mode; the driver is current-limited
to 250 mA and has thermal shutdown. D1 SM24CANB starts to conduct at 26.7 V
and clamps at 50 V, inside the THVD2410's rating. R1 (TERM) is AC-coupled
through C2 (100n 50 V); R2 / R3 (BIAS) are 2k7. All 0805. The module
replaced the series' earlier on-board MAX3485 (DIP-8) and its resistors
and jumpers (2026-12-05); v2 replaced v1's SP3485EN, SM712, 330R bias and
DC termination when the bus-powered connector (tank5, now fresh2) made 12 V on A or B
a real case: one wire in the wrong slot of the 4-pin housing.

| Case | Result |
|---|---|
| N1, this board off, the bus live | The unpowered THVD2410 stays high-impedance; nothing is harmed. If this board's module carries the BIAS jumpers, R2 (2k7 from A to 3V3) passes under 1 mA into its dead 3V3 rail: harmless, but the bus has no idle bias while the board is off. Put BIAS on a board that is powered whenever the bus is used |
| N2 | see 12 V input |
| N3, A and B swapped | No communication; nothing is harmed |
| N3, a cable with pin 1 and pin 3 swapped | One board's A or B lands on the other's GND: the driver current-limits, the bus is down, nothing is harmed |
| N3, a cable with pin 3 and pin 4 swapped (GND and +12 V) | The modules see at most +-18 V common mode: inside +-25 V, nothing is harmed. For the 12 V side see "Bus 12 V" above |
| N3, a cable with pin 1 or 2 swapped with pin 4, or fitted mirrored | 12 V on A or B (the row below); the boards beyond the swap lose 12 V, and the bus-fed ones' F80 / D80 hang on the other A or B line, which the drivers current-limit. Nothing is harmed |
| N4, A or B shorted to GND | The same: bus down, driver current-limited (and thermal shutdown) |
| 12-14.6 V on A or B (a 12 V wire shorted onto the bus, or on the 4-pin bus connector a wire in the wrong slot) | Bus down while it lasts; nothing is harmed. Every THVD2410 on the bus is inside its +-70 V; D1 stays off (26.7 V); no DC through R1 (C2 blocks it); with BIAS fitted, R3 takes 79 mW (B at 14.6 V) or R2 feeds 4-5 mA into that board's 3V3, which the Pico's own draw absorbs (if that board is off, its dead 3V3 rail takes the 5 mA). A node that transmits into it current-limits and, if it goes on, shuts down thermally (bench-test this: TESTING.md). **Modules only:** a PC's USB adapter (MAX485 class, often -8..+12.5 V on A / B) may not survive it; use a fault-protected adapter, or unplug it from the bus while wiring |
| Known, out of scope | More than +-70 V on A or B, or a surge beyond the SM24CANB's 500 W: replace the module |

### OUT-SINK bank (io16, tc4, ui2, bat1)

ULN2803A: 50 V, 500 mA per channel, flyback diodes to COM (= V+), **no
current limit and no thermal shutdown**.

| Case | Result |
|---|---|
| N1, board off (or V+ fed by another board) | The Pico's pins are low, so every output is off. A voltage on an OUTn pin clamps through the flyback diode into V+ |
| N2 | D80 blocks; the reversed path through the ULN2803A's substrate and flyback diodes ends at D80 |
| N3, wires swapped in the bank | The wrong load switches. A load between V+ and GND is always on; a load between OUTn and GND never turns on. Nothing is harmed |
| N4, a load wire shorted to GND | The load turns on (it is between V+ and GND); the ULN2803A carries nothing. The V+ wire shorted to GND blows the 12 V fuse |
| Known limit | **A shorted load (OUTn to V+), or 12 V on an OUTn pin while that channel is on**: the Darlington passes 0.5-1 A with about 12 V across it and burns. Fuse each load near its source; keep each channel under 300 mA |

### IN bank (io16, tc4)

INn -> 47k -> 3V3 Zener + 100n -> Pico; INn -> 10k -> GND.

| Case | Result |
|---|---|
| N1, board off, inputs at up to 14.6 V | 0.3 mA per input through the Pico's protection diode into its dead 3.3 V rail: inside the RP2040's limits, and too little to power it up (all 8 inputs: 2.4 mA) |
| N2, installed | The board's GND sits at +12-14.6 V, so an input held at the system's 0 V (a lamp or load on it) is 14.6 V below the board: the Zener conducts forward through 47k (0.3 mA). The 10k load passes 1.5 mA (21 mW). Nothing is harmed. A floating (switched-off) input sees nothing |
| N3, an input swapped with another | Wrong channel reads; nothing is harmed |
| N3, an input swapped with a GND pin | The switch's feed is shorted to GND: its own fuse must blow (fuse every field supply). The board's GND pin carries it until then |
| N4, an input wire shorted to GND | Reads off |
