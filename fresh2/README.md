# 100-square FRESH2 (2 pressure tanks + tilt + level LEDs, Raspberry Pi Pico)

The fresh-water half of the old tank5: **two pressure sensors** for flat
fresh-water tanks, a **tilt sensor** to correct them
for the RV not being level, a **pump input**, and an **8-channel OUT-SINK
bank** that drives a small **level panel** at the front of the trailer:
6 LEDs, red-green-red per axis, so you can level the trailer from where you
work the jacks. Read by a Raspberry Pi Pico and reported over RS485 (Modbus
RTU) or USB. 99.5 x 99.5 mm series board - see `../BOARD_SERIES.md`.

tank5's probes (holding tanks) moved to level16 (`../level16/`): 16 probes,
up to 4 tanks.
Planning notes: `../fresh1/NOTES.md` (pressure; an older plan, with an MCP3424 and a 0-5 kPa sensor: this README and DESIGN.md are current).

It runs from the series' **bus connector**: 12 V and RS485 on one 4-pin
JST-XH, daisy-chained (no 12 V tabs). See "Bus connector" below.

**Status: board layout and firmware.** The PCB passes DRC; the firmware
(1.0, below) builds with the Pico SDK and passes its host tests on simulated
hardware. Nothing has been built yet. The level panel is its own board, [`../tilt6/`](../tilt6/README.md)
(passive: 6 LEDs in a cross, 6 resistors, a 2x10 header).

## Files

| File | What |
|---|---|
| `fresh2_gerbers.zip` | Upload to JLCPCB / PCBWay (99.5 x 99.5 mm, 2 layers) |
| `fresh2.kicad_pcb` | Board, opens in KiCad 10 |
| `fresh2_schematic.pdf`, `fresh2.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` |
| `DESIGN.md` | How each circuit works and why the values are what they are |
| `TESTING.md` | Power-up and test procedure, with expected readings |
| `build_fresh2.py`, `silk_fresh2.py` | Regenerate the board with KiCad's Python |
| `../lib/pico_rs485_block.py`, `../lib/pico_rs485_silk.py` | RS485 + 5 V section, shared with the other Pico boards (`BUS_POWER = True` here) |
| `bom_fresh2.csv` | Parts list |

## Connectors

| Connector | What |
|---|---|
| J1 LEVEL LEDS (left edge, standard OUT-SINK bank) | pins 1, 3 = V+ (12 V); 5, 7 ... 19 = OUT1-8 (sinks, ULN2803A); even pins GND. io16's / bat1's pinout. To the level panel by a 20-way ribbon |
| J3 SENSOR 1, J4 SENSOR 2 (JST-XH 3-pin, bottom edge) | 1 = 5 V, 2 = signal (0.5-4.5 V), 3 = GND. For the potted Honeywell ABP sensors: "The pressure sensors" below |
| J9 PUMP (JST-XH 2-pin) | 1 = 12 V while the water pump runs, 2 = GND (optional: hold the fresh reading while pumping) |
| J6, J7 BUS (JST-XH **4-pin**, right edge) | 1 = A, 2 = B, 3 = GND, **4 = +12 V**, straight through (daisy chain). **12 V current: 0.25 A max** (the level panel included); F80 (0.50 A PTC) is this board's fuse |

**Power LED.** D90 (silk "PWR", 3 mm, optional fit) with R90 2k2 from V+,
about 4.4 mA: on when 12 V reaches the board from the bus, not from USB
alone.

## The level panel

The panel is [tilt6](../tilt6/README.md): six 10 mm LEDs in a cross, on a
20-way ribbon from J1.

| OUT | LED | Lights when |
|---|---|---|
| OUT1 | red | width axis: the **+ end is low** (steady: more than the near band, 1.00 degree; blinking at 1 Hz: between the level band and the near band, 0.30-1.00 degree) |
| OUT2 | green | width axis level (within 0.30 degree) |
| OUT3 | red | width axis: the **- end is low** (steady / blinking as OUT1) |
| OUT4-6 | red, green, red | the same for the length axis |
| OUT7, OUT8 | - | spare: set by Modbus (holding 13 bits 6, 7); **0.1 A for both together** (the board's 0.25 A less itself and the panel) |

Which physical side is "+" depends on how the board is mounted; set the
axes (holding 0 / 1) so tilt6's left red (OUT1) lights when the trailer's
left side (facing the panel) is low and its top red (OUT4) when the front
is low: `../tilt6/README.md` "Setting it up". Both greens
blinking fast (4 Hz) together: the tilt sensor isn't answering.

**How the panel is wired** (tilt6 does this). Each LED: V+ (J1 pin 1 or 3) -> resistor -> LED anode,
LED cathode -> its OUT pin. The ULN2803A sinks it. About 10 mA each:

```
R = (12 V - Vf - 0.9 V) / 10 mA      0.9 V: the ULN2803A's drop at 10 mA
red   (Vf 2.0 V): 9.1 V / 10 mA = 910 R
green (Vf 2.1-3.0 V): 820 R (11 mA for a 2.1 V green, 10 mA for a 3.0 V one)
```

tilt6 uses 10 mm diffused LEDs for daylight; brightness is set in
firmware (holding 16, PWM about 1 kHz) and the LEDs can switch themselves off
after a time (holding 17, minutes; 0 = never): that long after the pattern
last changed, so they come back on as soon as the trailer moves into another
band, or on any write to holding 12-17. A 20-way 1.27 mm ribbon with a
keyed 2x10 IDC socket at each end; the even (GND) wires between the OUT wires
keep the ribbon quiet. At 8 LEDs x 12.5 mA the ribbon carries 0.1 A: any
length up to the bus cable's is fine.

## Wiring the tanks

- **Fresh tanks (pressure).** One sensor per tank, on a line from the
  **fresh tank's own outlet or drain fitting, on the tank side of every
  valve and ahead of the pump**: never on the pump's output, a low-point
  drain line or anything city water reaches (those run at 3-4 bar and more;
  the sensor takes 2 bar). "The pressure sensors" below. Keep the cable away
  from the pump and inverter wiring.
- **Mount the board rigidly to the chassis**, flat, in any orientation that
  is fixed: the tilt sensor reads the board's angle, for the fresh tanks and
  the level panel both. Its offset is learned once with the RV parked level.
- **Holding tanks (probes)** go to level16 (`../level16/README.md`).

## The pressure sensors

**The part.** Honeywell ABP, **ABPDANT060MGAA5**: DIP package (D), single
axial barbed port (AN), liquid media (T: a silicone gel over the die, so
water on the port is fine and its internal surfaces are rated for
condensing humidity), 0-60 mbar **gauge** (060MG: 6 kPa, 0.87 psi), analog
out 10-90 % of the supply (A), 5 V (5). Not the 0-1 psi part (001PG,
68.9 mbar): that one needs the full scale (holding +1) set to 6895 Pa, or it
reads 15 % low. A full 5 in tank is about 12.45 mbar, a fifth of the range;
60 mbar is the smallest range the liquid-media option comes in. It is rated
2 bar overpressure and 3.5 bar burst (above burst the water can escape), so
it must sit only where the tank's own head reaches it (above). It reads
against the air through a vent hole, so it must be a **gauge** (G) part: an
absolute or differential one reads the weather or needs a second line.

**The ABP3**, Honeywell's successor, is a drop-in for the ABP "in most
instances" (Honeywell): **ABP3DANV060MG0A5** (DIP, axial barbed port,
liquid media with food-grade gel and diagnostics, 060MG, analog, 10-90 %,
5 V; put together from its order guide, so check the listing). It draws
4.6-5.5 mA (the ABP about 4), and its output clips at 5 % / 95 % of the
supply, which the firmware reads as no reading (below 8 %, above 92 %).
Its die is sensitive to light: keep the port's tube opaque.

**Food contact.** The ABP datasheet lists NSF-169 (food equipment), BPA
free and LFGB for its silicone-gel option, port 1 only; it also lists
separate "food grade" options to ask Honeywell about. The ABP3 lists BPA
free and LFGB. None of them is NSF-61 (drinking water): if that matters,
ask Honeywell. Use food-grade tube for the line. About $30-45 a tank with
its box, vent and fittings (not a live quote).

**Wiring: solder the cable straight to its pins.**

| fresh2 J3 / J4 | Cable | ABP pin |
|---|---|---|
| 1 (5 V) | red | 6 (Vsupply) |
| 2 (SIG) | white | 3 (Vout) |
| 3 (GND) | black | 1 (GND) |
| - | - | 2, 4, 5: not connected; leave them unsoldered |

- On the sensor's leads, as Honeywell asks: **100n from pin 6 to pin 1**
  (supply) and **1n from pin 3 to pin 1** (output). The board has 100n at
  each ADC pin too.
- The ABP is **not reverse-polarity protected**: check the finished cable
  with an ohmmeter (J3 pin 1 to sensor pin 6, and so on) before plugging
  it in. Solder each lead 4 s at most at 250 C (datasheet).
- 3-core cable, about 24 AWG, any length the bus cable runs: the sensor
  draws about 4-5 mA and the board reads its own supply at the board
  (ratiometric), so the cable's drop doesn't matter.

**Potting, and the vent.** The gauge reference is a small hole in the
**underside of the body, between the two pin rows**, and Honeywell's
drawing says "do not plug". Before potting, glue a short piece of
tube over that hole (a dab of silicone around it) and lead it out of the
potting, ending in a dry place: inside the trailer, or in the board's
box, pointing down so nothing drips in. A sealed vent makes the sensor
read against a trapped bubble, which drifts with temperature. Then pot
the sensor, its caps and the cable end in a small box or a heat-shrink
sleeve with silicone or epoxy potting compound, leaving the barbed port
and the vent tube's end free.

**Plumbing.** A tee on the tank's outlet or drain fitting (above); from it
a **wide** food-grade tube, **6 mm (1/4 in) bore or more**, opaque, to the
sensor, with only a short reducer onto the barb (about 2.5 mm). In a tube
as thin as the barb an air bubble sticks instead of rising, and every 2 cm
of trapped air reads about 200 Pa (5 gal) low and moves the zero; in a
wide tube bubbles rise. Mount the sensor a little **below** the tank's
bottom with the tube rising all the way to the tank, and **fill the line
when installing** (fill the tank, then open the line at the sensor end
until water runs out with no air, then connect the sensor), so the line
holds water, not air. The board reads the head at the sensor; set the
sensor's zero with the tank empty (`ZERO n`) so the line's own head drops
out. **Drain the line and the sensor when you winterize:** water freezing
in the port can break it. Don't blow the line out: it is on the tank side
and needs no air; never more than 2 bar on the sensor.

**Accuracy.** The ABP's total error band is +-1.5 % of full scale over
0-50 C: +-90 Pa, about +-9 mm of water, +-2.5 gal on a 34 gal tank 5 in
deep. Much of that is offset, which `ZERO n` takes out at the temperature
it is done at; what is left, mostly its change with temperature, is an
estimate of about +-1-3 gal over a season (not a bound: after a single
zero the worst case across 0-50 C is near 3 % of full scale, about 5 gal),
and outside 0-50 C the error band isn't specified. Its long-term stability
is +-0.25 % (15 Pa, about 0.4 gal) per 1000 h at 25 C: zero it again now
and then. The Pico's ADC is not the limit, but it has one known small step
near 44 mm of head (about 12 gal here): put a fill-table point near there
(DESIGN.md).

## Bus connector

One 4-pin JST-XH carries the RS485 pair, GND and 12 V, and J6 / J7 are wired
straight through, so one cable runs board to board. Pins 1-3 keep the old
3-pin bus pinout (A, B, GND); 12 V is on pin 4, next to GND only. tank5, this
board's predecessor, was the first with it. All the series'
Pico boards have it: level16, fresh2, ac2, dc3, ohm1 and tach2 run from pin 4
(each through its own PTC); io16, tc4, ui2 and bat1 draw too much for the
bus, keep their 12 V tabs and only pass pin 4 from J6 to J7.

- Fuse the 12 V **once, where the bus cable starts**: 3 A (the XH contacts'
  rating, 22 AWG), a time-delay fuse or a breaker. Each board then has its
  own PTC (F80 here), so an overload on one board trips that board, not the
  chain; a hard short right at a board can blow the chain's fuse as well.
- Add up the bus-fed boards' maximum currents on one chain: under 3 A.
- Unplugging a board's cable cuts power and RS485 to every board beyond it.
- A board that is off (F80 tripped) still passes the bus and 12 V through.
- **Cable:** 2-pair 22 AWG stranded (the largest XH crimps take; e.g.
  RS485 / instrument cable), **A twisted with B** (pins 1, 2) and **+12 V
  twisted with GND** (pins 4, 3); XHP-4 housings, SXH-001T-P0.6 crimps. The A / B twist cancels noise from the
  pump, inverter and alternator wiring and matches the 120 R terminators;
  the 12 V / GND twist keeps the power loop small. Don't use solid Cat5: it
  crimps poorly in XH. A shield is optional; connect it at one end only.
- The 12 V return shares the GND wire, which RS485 tolerates (see
  DESIGN.md). 22 AWG is about 0.05 ohm / m per wire: the whole chain's
  current drops about 0.1 V per amp per metre of cable (out and back), so a
  chain near 3 A over 5 m loses about 1.6 V.

## Pico pins

| Pico pin | Use |
|---|---|
| GP2, GP3, GP4, GP5 | SPI0 to the SCL3300 tilt sensor U7: SCK, MOSI, MISO, CS |
| GP15, GP14, GP13, GP12, GP11, GP10, GP9, GP8 | ULN2803A inputs: OUT1-8 (as io16 and bat1) |
| GP16, GP17, GP18 | RS485 DE, RX, TX |
| GP22 | pump running (J9, through 47k + 3.3 V Zener) |
| GP23 | high: the Pico's regulator in PWM mode (less ripple on the ADC's 3.3 V). Pico only: see "Pico W" below |
| GP26, GP27, GP28 | ADC0-2: SENSOR 1, SENSOR 2, S5V (the sensors' supply) |
| LED (GP25) | status (the Pico's own LED; the only other LED is D90 PWR, on V+) |

Each ADC input comes through 20k over 22k (x 22/42 = 0.524) with 100n at
the pin: 4.5 V reads 2.36 V, 5 V 2.62 V, inside the ADC's 3.3 V.

## Handling the SCL3300

- MSL3: once its bag is open, solder it within a week (168 h floor life),
  or bake it first as J-STD-033 gives for MSL3 (its body is 3.3 mm thick),
  out of the tape: cut tape won't take an oven at 125 C. Murata's assembly
  note APP 2702 has the details. An iron heats it far less than hot air.
- **No conformal coating** on or near it, **no ultrasonic** cleaning or
  welding, and no solvent wash near it: Murata forbids
  solvents that react with silicones and ionic contamination (datasheet
  Table 4 and section 7.2). Use a no-clean flux, sparingly. A part that
  has been dropped is scrap (Table 5).
- Hand-solder pads: tin one corner pad, place it (pin 1 at the chamfered
  corner of the body and the fab outline), then the rest. Its ground pins
  (1, 3, 11, 12, on the edges; it has no centre pad) are joined under the
  body by tracks.
- Zero it (`ZERO T`) at least 12 h after soldering (Murata).

## Firmware

`firmware/main.c` (Pico SDK, C; build with `firmware/CMakeLists.txt`, or
`bash ../tools/build_firmware.sh fresh2`). Board type 11. The Modbus register
map is in
[`../lib/firmware/REGISTERS.md`](../lib/firmware/REGISTERS.md#fresh2-board-type-11-firmware-10).
`python firmware/check_pins.py` checks every firmware pin, the ADC inputs
and the divider gain against `build_fresh2.py`.

- **Fresh tanks:** the Pico's ADC reads SENSOR 1, SENSOR 2 and S5V every
  1 ms and averages 1000 rounds into one reading a second (a whole number
  of 50 and 60 Hz cycles); each sensor is read as SIG / S5V, so the 5 V
  supply and the ADC's reference cancel. Head at the sensor -> depth at the tank's
  centre, corrected for pitch and roll and the sensor's position, then
  volume from a fill table of up to 10 points. Held while the RV moves (and
  10 s after), and while the pump runs if asked.
- **Tilt:** the SCL3300 is started per Murata's sequence (SW reset, mode,
  angle outputs, settle, STATUS, STATUS, WHOAMI, STATUS, then WHOAMI = C1h), then read every 20 ms;
  every frame's CRC and return status are checked, and a sensor that resets
  or reports an error (or changes mode by itself) is started again.
  Modes 3 and 4 (default 4) work within 10 degrees of an axis being
  vertical (Murata Figure 9); the firmware and this README assume Z (the
  board flat). Mounted on edge, set mode 1 and the two horizontal axes.
- **Level LEDs:** from pitch and roll after the learned zero, with about
  0.05 degree of hysteresis at each band edge so an LED doesn't flicker on
  the line. Mode (holding 12): 0 off, 1 level (default), 2 manual (holding
  13's bits drive OUT1-8 directly). OUT7 / OUT8 follow holding 13 bits 6 / 7
  in every mode. Bands: level 0.30 degree (holding 14), near 1.00 degree
  (holding 15), in 0.01 degree.
- **Status LED (GP25):** 1 Hz blink running; 5 Hz the ADC has no reading
  yet (the first second) or the SCL3300 isn't answering.

**Pico W.** It fits, but build with `PICO_BOARD=pico_w` (`firmware/CMakeLists.txt`):
on a Pico W, GP23 powers the radio and GP25 is the radio's chip select, so
that build leaves GP23 alone (no PWM mode for the regulator; the 1 s
averaging copes) and the status LED doesn't work. The default `pico` build
on a Pico W would switch its radio on. A plain Pico is the better choice.

Setting up in the RV: mount the board, park the RV level and send `ZERO T`
(this also sets the level panel's zero); drain each fresh tank and send
`ZERO 1` / `ZERO 2`; enter each sensor's position; then fill a known amount
at a time, sending `CAL n i v` at each step (n tank, i point 1-10, v volume
x 10).

USB serial commands (any terminal, lines ending in CR or LF):

| Command | Does |
|---|---|
| `W?` | Fresh tanks: volume, percent, depth, head at the sensor, ratio, status |
| `A?` | ADC: volts at S5V and SENSOR 1 / 2 (at the connectors), the mean codes, `ADC ok` / `starting` |
| `X?` | Tilt: pitch, roll, the three angles, temperature, STATUS, motion |
| `L?` | Level LEDs: mode, which OUTs are on / blinking, brightness, auto-off (the bands: `GET 14`, `GET 15`) |
| `L m` | LED mode: 0 off, 1 level indicator, 2 manual |
| `O?` / `O hh` | Manual output bits, hex (bit 0 = OUT1); OUT7 / OUT8 follow bits 6 / 7 in every mode |
| `ZERO T` | Learn the tilt zero (RV parked level) |
| `ZERO n` | Fresh tank n is empty: zero its sensor |
| `CAL n i v` | Fresh tank n: fill-table point i is volume v (0.1 units) at the depth now |
| `SAVE`, `SET a v`, `GET a`, `E 0/1`, `M a [baud]`, `M?`, `P`, `V?`, `?` | As on the other boards; with `E 1` an `L` line is also printed whenever the LED pattern changes or the LEDs time out |

The host test `../lib/firmware/hosttest/test_fresh2.c` runs the real
firmware against a simulated ADC and SCL3300, with a model tank for the
tilt correction, and checks the LED outputs. The desktop test program
`../tools/square_test` has a fresh2 tab (both tanks, tilt, the level panel,
every setting, the fill table and the zero commands) and runs its self test
on fresh2. A virtual board, the real firmware on the PC with simulated tanks,
tilt and pump, serves RS485 on 127.0.0.1:5029
(`../lib/firmware/hosttest/vboard_fresh2.c`); the self test passes all 15
checks against it.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core: Pico, RS485 (module + socket, 4-pin JST-XH), 5 V module, F80 PTC and diodes | $16 |
| SCL3300-D01 tilt sensor (order SCL3300-D01-1, cut tape; checked 2026-12-07, lead times can be long) | $39 |
| ULN2803A + socket | $1.30 |
| 20-pin box header | $0.60 |
| 3 JST-XH (J3, J4, J9), F1 PTC, D1 Zener, 1 optional LED (power), 8 resistors, 11 capacitors | $3 |
| PCB (5 for $30) | $6 |
| **Board** | **about $66** |

**Off board:** 2 Honeywell ABP pressure sensors (ABPDANT060MGAA5, potted with a vent tube), about $30-45 a tank; the level panel, [tilt6](../tilt6/README.md), about $9 with its PCB, plus a ribbon (about $3) and a clear-lid box.

## Protection

The 12 V input, RS485, USB and the OUT-SINK bank (J1) are the series' shared circuits; their results are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits). The cases (N1 board off with its connections live, N2 12 V reversed, N3 wires swapped within a connector, N4 a driven wire shorted to GND) are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 V+ (pins 1, 3) | F80 PTC 0.50 A, D80 | N4, the ribbon's V+ on GND: F80 trips, the board goes off and the rest of the chain keeps running; resets when cleared. N1: nothing live |
| J1 OUT1-8 | ULN2803A (clamp diodes to COM = V+); the panel's resistors | N4, an OUT on GND: nothing flows (a sink only). N3 / N4, V+ straight onto an OUT (a panel resistor bypassed) while that channel is on: the channel carries what its Darlington allows, well over the series' 300 mA per channel with most of 12 V across it, and can fail before F80 trips. Fit the resistors on the panel, next to their LEDs, so only a fault on the panel itself can do this; the ribbon then carries only resistor-limited current. N1: the panel is passive, nothing live |
| J3 / J4 5 V (pin 1) | F1 PTC 0.1 A from +5V | N4 (cable short): F1 trips and resets when cleared. Until it trips (F1 is only a few ohms) the short can pull the 5 V module (0.5 A) into current limit, so the Pico may restart once: to check on the bench. N1: nothing live. The sensors run only from 12 V (U5), not from USB |
| J3 / J4 signal (pin 2) | 20k into the ADC pin (22k and 100n to GND) | N3, 5 V on the signal pin: 2.62 V at the pin, inside its 3.3 V. N1, a sensor powered from elsewhere while the board is off: under 0.25 mA into the pin's diode. N4: reads 0. The ABP itself is not reverse-polarity protected: check its cable before plugging it in |
| J9 PUMP | R22 47k, D1 3.3 V Zener, C12 | As io16's inputs, but without their 10k load (GP22's pull-down instead). N1: about 0.25 mA into the dead rail. N3, reversed: D1 conducts forward (about -0.7 V at GP22, 0.25 mA through 47k): wrong reading only |
| J6 / J7 +12 V (pin 4) | F80 PTC 0.50 A, D80 1N5822 | As level16: N1, this board off (F80 tripped) with the bus live: 12 V and A / B still pass to the next board. N2 / N3, pin 4 reversed or pins 3 and 4 swapped: D80 (and D81) block it here, but a pass-through board beyond it trips its F81, and any other ground path shorts the chain's 12 V until its 3 A fuse blows (`../DESIGN.md` section 10). N4: an overload after F80 trips F80 and the rest of the chain keeps running |
| J6 / J7 A, B, GND | RS485 module v2 (THVD2410, SM24CANB, AC termination) | As the series (DESIGN.md section 10). 12 V on A or B stops the bus while it lasts and harms nothing (module v2 only on this bus) |

