# GPIB1 design

A bridge that makes a Keysight / HP 3458A (GPIB only, its own pre-SCPI command
set) look like a SCPI DMM on the network: plain SCPI text over raw TCP, no
VISA, no VXI-11 or HiSLIP. The bridge is always the GPIB system controller and
controller-in-charge, with one instrument on the bus.

```
C++ test code --TCP 5025 raw SCPI--> W5500 --SPI0--> RP2350 --GP0-15--> SN75160B / SN75161B --> GPIB --> 3458A
human (telnet / PuTTY) --TCP 5024, prompt--^
```

Board: the series' 99.5 x 99.5 mm outline and M3 holes (BOARD_SERIES.md 1),
so it fits the same standoffs, `mount/` and `fixture/`.

The circuit was reviewed before layout (CHECKLIST.md A1), and the layout had
an independent review on 2026-12-10. Parts
were checked on 2026-12-10 (CHECKLIST.md A4a): all Active and in stock
except U1, which DigiKey orders in (about 6 weeks). See `bom_gpib1.csv`.

## Block diagram

```
J5 / J50 12 V tabs (9-14 V) --|>|-- VIN --+--[2k2]-- D3 12V -- GND
                                          |
                                          +--[U4 R-78E5.0-0.5]-- +5V --+-- U2 SN75160B VCC (20)
                                D1 1N5822                             +-- U3 SN75161B VCC (20)
                                                                      +--|>|-- VSYS (U1 pin 39)
                                                                      |  D2 1N5819
                                                                      +--[10k]--+--[10k]-- GND     (+5V sense, GP28)

GP0-GP7  --[RN2 8 x 470R]-- U3 REN IFC NDAC NRFD DAV EOI ATN SRQ
             RN3 8 x 10k to 3V3 on GP0-7                          U3 bus side --> GPIB 5-11, 17
GP8-GP15 --[RN1 8 x 470R]-- U2 D1-D8 (pins 19-12)     U2 B1-B8 (2-9) --> GPIB 1-4, 13-16
GP22 TE  --+-- U2 TE (1), U3 TE (1)    2k2 to GND: listen at boot
U2 PE (11) -- GND                      open-collector drivers, always
U3 DC (11) -- GND                      always the controller
GP26 --[1k]-- D4 TX -- GND    GP27 --[1k]-- D5 RX -- GND    (GPIB bytes out / in)
GPIB 18-24 -- GND           GPIB 12 (shield) --[1M || 10n]-- GND (JP1 shorts it)
J1 GPIB receptacle on the board edge --standard GPIB cable--> 3458A
U1 W5500-EVB-Pico2: GP16-21 to its W5500, RJ45 and USB-C on the module
```

## Pico pins

The module is a WIZnet W5500-EVB-Pico2: RP2350, W5500, RJ45 and USB-C, Pico 2
pinout, in two 20-pin sockets. GP16-21 are its W5500 (16 MISO, 17 CS, 18 SCK,
19 MOSI, 20 reset, 21 interrupt). As on a Pico 2, GP23 sets its regulator
(an SGM62112 buck-boost) to PWM mode, GP24 senses USB and GP29 reads
VSYS / 3. USB-C VBUS reaches VSYS through a BAT60A Schottky on the module.
It has its own BOOTSEL and RUN buttons, so the board needs none.

| GPIO | Net | Goes to | Direction |
|---|---|---|---|
| GP0 | REN | RN2 -> U3 pin 19 | out |
| GP1 | IFC | RN2 -> U3 pin 18 | out |
| GP2 | NDAC | RN2 -> U3 pin 17 | in when talking, out when listening |
| GP3 | NRFD | RN2 -> U3 pin 16 | in when talking, out when listening |
| GP4 | DAV | RN2 -> U3 pin 15 | out when talking, in when listening |
| GP5 | EOI | RN2 -> U3 pin 14 | see "EOI" below |
| GP6 | ATN | RN2 -> U3 pin 13 | out |
| GP7 | SRQ | RN2 -> U3 pin 12 | in |
| GP8-GP15 | DIO1-DIO8 | RN1 -> U2 D1-D8 (pins 19, 18 ... 12) | both (TE) |
| GP22 | TE | U2 pin 1, U3 pin 1; 2k2 to GND | out: high = talk, low = listen |
| GP26 | LED_TX | 1k -> D4 TX -> GND (1.3 mA) | out |
| GP27 | LED_RX | 1k -> D5 RX -> GND (1.3 mA) | out |
| GP25 | STATUS | the module's own LED | out |
| GP28 | 5V_SENSE | +5V / 2 (10k / 10k, 100n) | ADC2 in |
| GP16-21 | W5500 | on the module | - |

GP0-7 and GP8-15 are each consecutive so one PIO state machine can read or
write a whole byte and the handshake lines. Control is on GP0-7 in U3's
terminal-pin order (GP0 = pin 19 ... GP7 = pin 12) and data on GP8-15 in U2's
(DIO1 = pin 19 ... DIO8 = pin 12), so each network's tracks run straight
across from the module to its chip.

**No spare pins.** Every header GPIO is used (GP16-21 are the W5500's), so
there is no room for a display. One could be had for two pins: TX and RX
on one GPIO (high lights one LED, low the other, input neither: they never
light together, since GPIB is half duplex) and the 5 V sense dropped, which
leaves GP26 / GP27 for a 4-pin I2C OLED. Not done in v1: the IP address is
on the USB console and in `SYST:COMM:LAN:ADDR?`. GP26-28 are the ADC pins, which
are **not** 5 V tolerant; none of them touches a transceiver (two drive LEDs;
the 5 V sense is divided to 2.5 V).

## Transceivers

**U2 SN75160B** (data) and **U3 SN75161B** (control), TI, DIP-20 in sockets.
They give the 48 mA bus drivers, the IEEE-488 bus terminations and receiver
hysteresis, and they don't load the bus when unpowered (VCC = 0). Supply
4.75-5.25 V; ICC 90 mA max (U2), 110 mA max (U3).

**DC is tied to GND.** In the SN75161B function table, DC low is the
controller: ATN, REN and IFC transmit and SRQ receives, which is all this
bridge does. Then TE alone sets the rest:

| TE (GP22) | U2 data | DAV | NRFD, NDAC | EOI |
|---|---|---|---|---|
| high: the bridge talks | transmit | transmit | receive | transmit |
| low: the bridge listens | receive | receive | transmit | transmit while ATN is asserted, receive when it is released |

**EOI** (GP5). With DC low, U3's EOI channel transmits whenever TE is high
(the bridge talks: commands with ATN asserted, or data). With TE low it
receives while ATN is released (the 3458A ends its reply with EOI) and
transmits while ATN is asserted (a parallel poll, which the bridge never
does). So the firmware treats GP5 like an open-drain pin: it stays an input,
held at "false" by RN3, and is driven low only to assert EOI on the last
byte it sends. GP5 is then never driving against U3's EOI output, whatever
TE and ATN do. A slip anyway is a fight through 470R (about 6 mA), not
damage.

**PE is tied to GND**, so the data drivers are always passive pull-up
(open-collector), as IEEE-488 asks for a mixed bus and parallel poll. 3-state
would settle faster, but the bridge mostly receives (the meter's drivers set
the speed of a reading dump), and the GPIO went to the TX LED.

**Logic levels.** The transceivers' terminal-side outputs are bipolar: VOH
2.7 V minimum, 3.5 V typical. Their inputs switch at 0.8 V / 2.0 V, so the
RP2350's 3.3 V drives them directly. The GPIO never sees 5 V from them, so
the board doesn't rely on the RP2350's 5 V tolerance, nor on the A4 stepping
(Raspberry Pi says A2 and A4 share the same 5 V tolerant pads; only A4 was
formally validated). The firmware logs the chip ID at boot and does nothing
more with it. The A2's E9 input erratum (an input with its pull-down
enabled can latch at about 2 V; Raspberry Pi recommends an external
pull-down of 8.2k or less) doesn't matter here: the control lines are
pulled up by 10k, the data lines float only while TE holds U2 in listen,
and TE's pull-down is 2k2.

## Series resistors and pull-ups

```
R = 470R in every line:  a fight, 3.3 V output against a 0.5 V low:  (3.3 - 0.5) / 470 = 6 mA
                         3.5 V high into an unpowered pad:            under 6 mA
RN3 10k pull-ups to 3V3 on GP0-7:   5 V absent or GPIO not yet set:  all control lines false
```

- **RN1, RN2:** 8 x 470R isolated networks, DIP-16 (Bourns 4116R-1-471LF), between the
  GPIOs and the transceivers. They limit any fight to about 6 mA, damp the
  edges, and limit the current into the RP2350 if the transceivers are live
  while its 3V3 is not.
- **RN3:** 8 x 10k to 3V3 (bussed SIP-9, Bourns 4609X-101-103, as on ui2) on the GPIO side of GP0-7.
  Out of reset the RP2350's pins are inputs with about 50k pull-downs. With
  DC tied low, U3 always transmits ATN, REN and IFC, and with TE low also NRFD,
  NDAC and EOI. Read through a pull-down, those would assert ATN, IFC and REN
  on the bus while the Pico boots. 10k beats the 50k pull-down, so every
  control line reads false until the firmware takes it.
- **TE** has 2k2 to GND: the bridge listens until the firmware says
  otherwise. Not 10k: the TE inputs of U2 and U3 are TTL-style and source
  up to 100 uA each when low (IIL), so 10k could sit at 2 x 100 uA x 10k =
  2 V, right at the 2.0 V input-high level. 2k2 gives 0.44 V, and the
  GPIO drives 3.3 V / 2k2 = 1.5 mA into it when talking.

## Power

```
J5 12 V --|>|-- VIN --[U4 R-78E5.0-0.5]-- +5V --> U2, U3, the sense divider
          D1 1N5822                       +5V --|>|-- VSYS (U1 pin 39)
                                                D2 1N5819
                                          USB VBUS --|>|-- VSYS (on the module)
```

- **12 V on the series tabs** (J5 +12 V, J50 GND, Keystone 1287-ST). The transceivers need 4.75-5.25 V. USB 5 V can sag below
  4.75 V at the far end of a cable under load, so they run from their own
  5 V module, the series' R-78E5.0-0.5 (7-28 V in).
  **Input 9-14 V** (a 12 V adapter or battery): plugging a supply in
  can ring the input up to about twice its voltage through the wiring's
  inductance, with only C1 (1u ceramic) to damp it, and 2 x 14 V is the
  R-78E's 28 V limit. Don't use a 24 V supply.
  D1 blocks reversed wires.
- **Layout: the switching regulator is away from the GPIB tracks.** U4,
  D1 and C1-C3 sit in the lower right; the router keeps every GPIB net
  (bus, terminal and GPIO side) out of that corner (`NET_KEEPOUT` in
  `build_gpib1.py`), so the nearest GPIB track is 6.5 mm from U4. In the
  first layout ATN ran on the back straight under U4 and IFC beside C1:
  the two lines where a glitch does the most harm (a false ATN turns data
  into commands, IFC resets the bus).
- **USB** stays for setup (the serial console) and UF2 updates. With USB
  alone the module runs but the transceivers are off: their bus side doesn't
  load the bus, and the firmware sees +5V missing on GP28 and reports it
  instead of talking to the meter.
- **No sequencing FET.** +5V feeds the transceivers and, through D2, VSYS, so
  the module's 3.3 V comes up within milliseconds of +5V. The transceivers
  hold their outputs disabled while their supply ramps (TI: "power-up/
  power-down protection, glitch free"), and RN1 / RN2 limit what's left. To
  check at bring-up: scope +5V against 3V3 at power-on and power-off.
- **Ground.** Board GND is the GPIB logic ground, the module's GND and USB
  ground. The 3458A's GPIB ground is its chassis (earth); its measuring input
  floats on its own guard, so the GPIB ground doesn't touch the measurement.
  Ethernet is transformer-isolated on the module. A plug-in adapter's output
  usually floats, so in use the only earth is the meter's. Unplug USB from a
  PC in ppm work so the PC's ground isn't a second one.

### Current

| Load | +5V, worst case |
|---|---|
| U2 SN75160B | 90 mA |
| U3 SN75161B | 110 mA |
| Module (W5500 at 100 Mbit about 130 mA, RP2350, at 3.3 V; through its regulator) | about 170 mA |
| Divider, D4 TX, D5 RX | 3 mA (D3 runs from 12 V through 2k2: 4.4 mA) |
| **Total** | **about 375 mA**, U4 rated 500 mA |

At 12 V in that is about 375 mA x 5 V / 12 V / 0.9 = 175 mA (230 mA at
9 V). A 12 V 0.5 A adapter is enough. **12 V max 0.25 A; fuse the feed 1 A** (the smallest
standard blade fuse, over 1.5 x the maximum), printed beside the tabs.

## GPIB connector

**J1 is an L-com CIB24SRA**: a 24-pin IEEE-488 receptacle, right-angle,
board-mount, on the board edge. It takes metric M3.5 screwlocks, as IEEE-488
specifies. A standard GPIB cable goes from it to the 3458A, so the cable,
shield and plug are all bought parts. Footprint, from L-com's drawing: two
rows 4.3 mm apart, 2.16 mm pitch, 0.81 mm pin holes, and two 3.18 mm
mounting holes 46.8 mm apart for its bracket, fixed with 4-40 screws.

| J1 | Signal | From | J1 | Signal | From |
|---|---|---|---|---|---|
| 1 | DIO1 | U2 B1 (2) | 13 | DIO5 | U2 B5 (6) |
| 2 | DIO2 | U2 B2 (3) | 14 | DIO6 | U2 B6 (7) |
| 3 | DIO3 | U2 B3 (4) | 15 | DIO7 | U2 B7 (8) |
| 4 | DIO4 | U2 B4 (5) | 16 | DIO8 | U2 B8 (9) |
| 5 | EOI | U3 7 | 17 | REN | U3 2 |
| 6 | DAV | U3 6 | 18 | GND (DAV return) | GND |
| 7 | NRFD | U3 5 | 19 | GND (NRFD) | GND |
| 8 | NDAC | U3 4 | 20 | GND (NDAC) | GND |
| 9 | IFC | U3 3 | 21 | GND (IFC) | GND |
| 10 | SRQ | U3 9 | 22 | GND (SRQ) | GND |
| 11 | ATN | U3 8 | 23 | GND (ATN) | GND |
| 12 | Shield | 1M + 10n to GND, JP1 | 24 | Logic GND | GND |

All bus lines are active low. U2 and U3 stand in a column below J1, bus
pins toward J1's side of the board; U3's bus tracks are 40-65 mm long,
which is nothing next to the cable's 1-2 m. J1 gets the series'
finger room (BOARD_SERIES.md 4a) around the plug for its two thumbscrews.

**The cable.** Any standard GPIB cable, 1-2 m (IEEE-488 allows 2 m per
device). The cable twists each handshake line with its own ground return
(contacts 18-23), which matters most for DAV: crosstalk there reads as an
extra byte. Wire colours aren't standardised, but with a bought cable that
doesn't matter.

**Shield.** J1's contact 12 and its metal shell go to GND through 1M || 10n,
so the cable's shield is tied at the meter for DC and at both ends for RF.
JP1 (2-pin jumper) shorts it straight to GND. In a metal box, J1's
screwlocks bond the shell to the panel, so the chassis is reached that way.

## Indicators

```
R = (3.3 V - 2.0 V) / 1k = 1.3 mA (GPIO LEDs)
R = (12 V - 0.4 V - 2.0 V) / 2k2 = 4.4 mA (12V); 5.5 mA, 0.07 W at 14.4 V
```

- **D3 12V** on VIN (after D1), beside the tabs: on when 12 V is connected
  the right way round; the series' 2k2 (as D90 / R90). If D3 is on but the transceivers have no 5 V
  (U4 failed), the firmware sees it on GP28 and flashes TX and RX.
- **D4 TX** on GP26: a byte went out on GPIB (a command or data to the
  meter). **D5 RX** on GP27: a byte came in from the meter. The firmware
  stretches each burst to at least 50 ms so single bytes show.
- **Errors** (a GPIB timeout, the meter not answering, +5V missing): TX and
  RX flash together, and `SYST:ERR?` and the USB console say which.
- **STATUS** is the module's own LED (LD2 on GP25):
  slow blink idle, on while a client is connected. It's only visible with the
  lid off.

No SRQ LED: SRQ reads over SCPI (the status byte).

## Protection

The series rule (BOARD_SERIES.md 3b) still applies: every connection has a
known protection.

| Connection | Protection | Results |
|---|---|---|
| J1 GPIB | SN75160B / 161B bus side: 48 mA drivers, built-in terminations, no load when unpowered | Bridge off, meter on (N1): the bus is untouched. A line shorted to GND (N4): the bus just reads true. PE is tied low, so the drivers are open-collector: a driver's high is only its termination, a few mA (3-state would put 25-125 mA into the short, TI's short-circuit current). The connector is keyed, so pins can't swap (N3) Static: no TVS parts (decided 2026-12-10). TI gives the SN75160B / 161B no ESD rating. The contacts are recessed in J1's shell, and a plug's shell touches it first, so a discharge mostly lands on the shell, which goes to GND through C7 10n (100 V) or JP1. A direct hit on a bare pin could kill a transceiver: both are socketed. If one ever dies that way, add low-capacitance TVS arrays (about 1 pF per line; not through-hole TVS diodes, whose hundreds of pF break GPIB's 50 pF per device) at J1 |
| J5 / J50 12 V tabs | D1 1N5822 | Reversed wires (N2): D1 blocks it, nothing runs. Over 14 V: plug-in ringing can pass U4's 28 V rating ("9-14V" on the silk) |
| USB-C | the module's own | As a Pico 2 |
| RJ45 | the module's magnetics | As the module |
| Transceiver to GPIO | RN1 / RN2 470R | Under 6 mA per line in any fight or with 3V3 down |

A module pulled out of its socket while 12 V is on leaves RN3's pull-ups
unpowered, so U3 can assert ATN, IFC and REN on the bus: the meter goes to
remote and waits. Harmless; don't swap the module with the bus powered.

## Firmware

Firmware 1.0, C on the Pico SDK, in `firmware/`, with the W5500 part of
WIZnet's ioLibrary (`firmware/ioLibrary/`, MIT). `bash tools/build_firmware.sh
gpib1` builds `firmware/build/gpib1.uf2`; `bash lib/firmware/hosttest/run_tests.sh
gpib1` runs the host tests. Bench steps: [TESTING.md](TESTING.md).

| File | What |
|---|---|
| `gpib.c` | IEEE-488 controller, bit-banged: handshakes, find listeners, SDC, GET, GTL, serial poll |
| `bridge.c` | Finds and identifies the instrument, passthrough, the `!` commands, error queue, line assembly (telnet IAC) |
| `t3458.c` | SCPI DMM commands to 3458A commands (table below) |
| `settings.c` | Static IP, instrument address and mode, timeout, `*IDN?` text; CRC, console commands |
| `main.c` | Pins (`gpib_hal.h`), W5500 and the two TCP servers, USB console, flash, LEDs, +5V sense, watchdog |

Everything but `main.c` is plain C with no hardware calls; the host test
drives it through `gpib_hal.h` over a wire-level simulated bus.

- **One instrument per bridge.** The bridge looks for it with the IEEE-488.2
  "find listeners" sequence: for each address 1-30 it sends UNL and that
  listen address under ATN, releases ATN, and watches NDAC for 1.5 ms. An
  addressed listener keeps holding NDAC; everyone else lets go. No data
  reaches the instrument, so its settings don't change. TE stays high
  through it, which is what makes NDAC readable (in U3 NDAC receives only
  while TE is high). The lowest address found is used; a fixed address
  (`addr` on the console) picks one instead. It runs at start-up, every 5 s
  while nothing is found, and whenever the instrument stops answering
  (switched off, cable out), so nothing needs setting on the instrument.
- **What it is:** `*IDN?` with a 1 s timeout. An answer means SCPI (an
  answer with "3458" means a 3458A). No answer: device clear, then the old HP
  `ID?`; "HP3458A" means a 3458A, anything else (or nothing, as the 8904A)
  is a plain HP-IB instrument. `mode` on the console skips the asking.
- **SCPI and HP-IB instruments** (34465A, 33220A, 8904A ...) get each line as
  it is, with LF and EOI. When the line has a `?` outside quotes the bridge
  reads the reply and sends it back. SCPI replies are read to EOI, so binary
  blocks with LF inside come through whole; HP-IB replies end at LF or EOI
  and their CR LF becomes LF. `!READ` reads a reply without sending.
- **3458A:** the SCPI DMM commands below are translated. The meter is left
  free-running until the first command; then the bridge sends `END ALWAYS`,
  `OFORMAT ASCII`, `TARM HOLD`, `TRIG AUTO`, `NRDGS 1,AUTO`, `MEM OFF` and
  asks `FUNC?`. `!LOC` sends `TARM AUTO` and go-to-local, so the front panel
  runs again. `!RAW <cmd>` sends a 3458A command untranslated. The meter's
  side was written from memory of its manual, not checked against it:
  `FUNC?`'s function numbers, `ERRSTR?`'s format, what `RMEM` sends and how
  `TARM SGL` behaves with `TRIG HOLD` and GET are the first things to check
  on the real meter (TESTING.md).
- **Bridge commands** start with `!`, which no SCPI command does: `!HELP`,
  `!IDN?`, `!DEV?` (address, kind, its `*IDN?`), `!FIND`, `!READ`, `!RAW`,
  `!CLR` (selected device clear), `!TRG` (GET), `!LOC`, `!IFC`, `!STB?`
  (serial poll), `!SRQ?`, `!TMO <ms>` / `!TMO?`, `!ERR?`.
- **Errors** go in a SCPI-style queue: -241 no instrument, -240 not
  answering or no 5 V, -365 timeout, -113 unknown command, -224 bad
  parameter. A query that fails sends nothing back. `!ERR?` reads the queue
  (the 3458A's `SYST:ERR?` reads it before the meter's own); on telnet and
  the console each error is also printed as `!ERR ...` when it happens.
- **Network:** static IP only (`ip`, `mask`, `gw` on the console; default
  192.168.1.200/24). TCP **5025** raw (one command per line, replies end in
  LF) for the test code; **5024** the same with a `SCPI> ` prompt and
  CR LF, for a person on telnet / PuTTY. One client on each port. The MAC
  is 02:xx from the RP2350's unique id.
- **Timeouts:** `timeout` (default 10 s) is per byte on the bus, so a slow
  reading (NPLC 1000 is over 20 s) needs it raised; `!TMO` changes it until
  restart. Readings are passed on as they arrive, not buffered whole.
- **USB console** (115200, any terminal): `help`, `status`, `show`, the
  settings, `save` (flash, then applied), `find`, and `> <command>` to talk
  to the instrument without the network.
- **LEDs:** STATUS on = instrument found, slow blink = none, fast blink = no
  Ethernet link. TX / RX flash on bus traffic; with no +5V (GP28 under
  4.5 V) they take turns and the bridge drives nothing into the
  transceivers.
- **One core, bit-banged.** The bus waits feed the watchdog (3 s), but the
  sockets aren't served during a long read. PIO or core 1 for the GPIB side
  only if the bench shows a need.

## SCPI command set

For a 3458A (other instruments get their lines as they are). The test code
mixes DVM and other instrument drivers, so the bridge takes the
common SCPI DMM commands that the 34401A and 34461A share, long and short
forms (`VOLT`, `VOLTage`), case-insensitive, `;` between commands and `:` to
start again from the root. Anything else answers `-113,"Undefined header"` in
`SYST:ERR?`. `!RAW` covers what's missing. The 3458A side still has to be
checked against its manual and the meter.

| SCPI | 3458A |
|---|---|
| `*IDN?` | `ID?` and `REV?`, answered as `HEWLETT-PACKARD,3458A,0,<rev>` (the reply is a setting) |
| `*RST` | `PRESET NORM`, then the bridge's defaults: `END ALWAYS`, `TARM HOLD`, `TRIG AUTO`, `NRDGS 1` |
| `*CLS` | `CSB`, and the bridge clears its own error queue |
| `*OPC?`, `*WAI` | answered by the bridge once the previous command is done |
| `*ESR?`, `*ESE`, `*SRE`, `*STB?` | the bridge's own status registers; `*STB?` folds in `STB?` from the meter |
| `*TRG` | GPIB Group Execute Trigger |
| `SYST:ERR?` | the bridge's queue first, then `ERRSTR?` from the meter as `+<n>,"<text>"` |
| `CONF:VOLT:DC [range[,res]]` | `DCV range,res` (the resolution as a percentage of the range) |
| `CONF:VOLT:AC`, `CONF:CURR:DC`, `CONF:CURR:AC` | `ACV`, `DCI`, `ACI` |
| `CONF:RES`, `CONF:FRES` | `OHM` (2-wire), `OHMF` (4-wire) |
| `CONF:FREQ`, `CONF:PER` | `FREQ`, `PER` |
| `MEAS:<function>? [range[,res]]` | `CONF` as above, then `READ?` |
| `[SENS:]FUNC "<function>"` | the function command, keeping the range |
| `<function>:RANG <r>`, `:RANG:AUTO ON/OFF` | `RANGE r`, `ARANGE ON/OFF` |
| `<function>:NPLC <n>` | `NPLC n` |
| `ZERO:AUTO ON/OFF/ONCE` | `AZERO ON/OFF/ONCE` |
| `TRIG:SOUR IMM/BUS/EXT` | the trigger the bridge sends on `INIT` / `READ?`: `TARM SGL`; `*TRG` waits for GET; `TRIG EXT` |
| `SAMP:COUN <n>` | `NRDGS n,AUTO` |
| `READ?` | `TARM SGL`, then read the readings |
| `INIT`, `FETC?` | `MEM FIFO` + `TARM SGL`, then read them from reading memory |
| `ABOR` | GPIB Selected Device Clear, then `TARM HOLD` |

Functions the 3458A doesn't have (`TEMP`, `CAP`, `DIOD`, `CONT`) answer
`-241,"Hardware missing"`. `!RAW <cmd>` sends a 3458A command as it is, and
reads a reply if the command ends in `?`.

## Open items

1. Enclosure. As laid out, J1 and the module's RJ45 face the top edge (the
   rear panel), the 12 V tabs the right edge and the module's USB-C the
   bottom.
2. J1's footprint is from L-com's drawing (rev H). The face view numbers
   the contacts (1 top right looking in, 12 top left, 13 bottom right) and
   shows the PCB pins leaving the bottom, so the top row (1-12) is the one
   farther from the board. The drawing's top view (looking down on the
   back) shows the upper contacts running straight back and turning down
   at the rear row, with the lower ones turning down under them at the
   front row: so 1-12 are the rear row of pins. The footprint follows
   that: 1-12 on the rear row, 13-24 on the front, 1 and
   13 at the left looking down on the board (independent review agrees).
   Supporting evidence (2026-12-10): xyphro's UsbGpib, built and working,
   uses the male right-angle plug (Eagle con-amp-champ 24HP_MALE, and the
   Norcomp 112-024-113R001 in its KiCad version); pad 1 = DIO1 and pad 13
   = DIO5, with 1-12 on the row farther from the face and pin 1 at the
   right seen from above. The female mirrors left and right only, which
   gives this footprint exactly; a public CIB24SRA KiCad footprint
   (Alba0404/gpib-kicad-library, unbuilt) agrees too. Settled (about
   99 %); the meter check on the first part (`J1_pin_check.pdf`) is an
   optional sanity check, not a reason to hold the gerbers.
3. The module's outline (80 mm long, pin 1 4.37 mm from the USB end) is
   from the Pico's and CNX Software's figures; WIZnet's drawing is an image
   only. Check against a real module: it sets where the RJ45 meets the
   top edge.
4. Rear panel: the RJ45 stands about 5 mm past the top edge and J1's shell
   about 8.5 mm, so the panel needs two cut-out depths. The RJ45 plug and
   J1's left thumbscrew are about 7 mm apart. The module's USB-C is about
   19.5 mm in from the bottom edge (a short reach for a cable, set-up
   only).
5. Bring-up checks: VSYS with 12 V in and no USB (U4 5 V - 3 % less the
   1N5819, about 4.45 V worst case; the module's buck-boost runs from
   less, but measure it); and with USB alone, whether RN3's 3.3 V back-feeds
   the unpowered +5V rail through U3's inputs (GP28 reads it; a few hundred
   mV is harmless).
