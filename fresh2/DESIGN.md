# FRESH2 design

2 pressure sensors, a tilt sensor and an 8-channel
OUT-SINK bank for a front level panel, around a Raspberry Pi Pico, reporting
over RS485 (Modbus RTU) and USB. It is tank5 without the probes (those moved
to level16) and with a level-LED driver in their place. RS485, the 5 V supply
and the OUT-SINK bank are the series' shared circuits
([../DESIGN.md](../DESIGN.md) sections 3, 4 and 6). This file covers the rest.

## Block diagram

```
+5V ─[F1 PTC 0.1 A]─ S5V ─> J3 / J4 pin 1 (sensor supply)
SENSOR 1 ─[20k]─┬─ GP26 ADC0      S5V ─[20k]─┬─ GP28 ADC2 (ratiometric reference)
         [22k]+[100n] GND             [22k]+[100n] GND
SENSOR 2 ─> GP27 ADC1, the same       GP23 high: the Pico's regulator in PWM mode

U7 SCL3300 ── SPI0 GP2-GP5
J9 PUMP 12 V ─[47k R22]─┬─ GP22
                   3V3 Zener D1 + 100n C12

GP15..GP8 ─> U2 ULN2803A in 1-8 ─ out 18..11 ─> J1 OUT1-8 (pins 5-19)
                     COM (10) ─ V+ ─> J1 pins 1, 3
panel: V+ ─[910R / 820R]─ LED ─> OUTn

J6/J7 pin 4 +12V_BUS ─[F80 PTC 0.50 A]─ D80 1N5822 ─ V+ ─ D81 ─ U5 5 V ─ Pico
                                               V+ ─[2k2 R90]─ D90 PWR (optional)
```

## Pressure inputs

**The sensor.** A Honeywell ABP, 0-60 mbar gauge (6 kPa), liquid media,
analog 10-90 % of its 5 V supply (ABPDANT060MGAA5), off the board on a
line from the tank and potted on its leads with a vent tube
(README "The pressure sensors"). A 34 gal tank 5 in deep is 1.24 kPa
full; 1 gal is about 36.6 Pa. At 0.67 mV / Pa a full tank is about 0.83 V
above the 0.5 V zero. The firmware's default full scale is 6000 Pa. A
sensor reads as missing (no reading) below 0.08 or above 0.92 of S5V: a
tank uses 0.1-0.3, and an ABP3 clips at 0.05 / 0.95, an ABP at 0.025 /
0.975, so a failed sensor pinned at its clip never passes as a level.

**Divider 20k over 22k** (x 22/42 = 0.524) scales 4.5 V to 2.36 V and S5V
(up to 5.25 V) to 2.75 V, inside the ADC's 3.3 V; 5 V by mistake on a
signal pin is 2.62 V. The 10.5k source and the 100n at each ADC pin
(1 ms) hold the pin steady while the ADC's small sampling capacitor
connects, and filter what the cable picks up.

**The Pico's ADC.** 12 bits over 3.3 V is 0.81 mV a count: about 2.3 Pa at
the sensor through the divider, 16 counts per gallon, and in practice
about 9 effective bits. The firmware reads the three inputs back to back
every 1 ms and averages 1000 rounds into one reading a second, a whole
number of 50 and 60 Hz cycles, so mains hum averages out and the noise
dithers the mean to well under a count. A stall in the main loop of more
than 2 ms (a 45 ms flash erase while saving settings) drops rounds rather
than bunching them, so a reading then takes a little over 1 s.

The RP2040's ADC has known steps in its transfer curve (DNL spikes at
codes 512, 1536, 2560 and 3584, in its datasheet's ADC section). Only
the first falls in a tank's range: code 512 is 0.79 V at the connector,
about 44 mm of head (about 12 gal on a 34 gal tank 5 in deep), where the
reading can jump by a few mm. It is a fixed error at that level: a
fill-table point near it absorbs it. The ADC's own offset (a few counts)
does not cancel in the ratio, but `ZERO n` takes it out with the sensor's.
GP23 high puts the Pico's regulator in PWM mode, for less ripple on the
3.3 V (on a Pico; a Pico W's GP23 powers its radio, so its `pico_w` build
leaves this out and relies on the averaging). The sensor
(+-1.5 % total error band), not the ADC, sets the accuracy: about
+-1-3 gal after `ZERO n` (README).

**Ratiometric.** GP28 reads the sensors' own supply S5V through the same
divider, and the level is SIG / S5V, so the R-78E's output tolerance, F1's
resistance (2.5-4.5 ohms cold, up to about 7.5 after a trip: 20-60 mV at
the two ABPs' 8 mA, two ABP3s' up to 11 mA), the ADC's reference (the Pico's 3.3 V) and the
dividers' common gain all cancel. The 1 % resistors' mismatch between the
SIG and S5V dividers (up to about 1.9 % worst case, 0.95 % per divider) is
a fixed gain error that the fill-table calibration removes.

**F1** (MF-R010, 0.1 A hold) feeds S5V from U5's 5 V (the R-78E's output, ahead of D82, so the sensors run only with 12 V on, not from USB): two sensors take
about 8-11 mA (any 0.5-4.5 V sensors up to about 40 mA each fit). A shorted
sensor cable trips it instead of dragging down the 5 V that runs the Pico.

## Tilt: SCL3300

A tank 5 in deep and 4 ft long: 1 degree of tilt along it is 0.84 in from end
to end, about 6 gal at one end. The sensor reads depth at one point, so the
firmware needs the RV's tilt to turn depth there into gallons.

The SCL3300-D01 is a 3-axis inclinometer whose angle outputs have 0.0055
degree resolution (182 LSB per degree, in every mode). Its X / Y offset
changes by up to +-0.57 degree over its full -40 to +125 C range (Z +-0.86,
which matters for a board on edge); over an RV's real range it is much
less, and the learned zero (parked level) takes out the rest at that
temperature. Over its life the offset can drift up to +-0.46 degree (X, Z)
or +-0.69 (Y) (datasheet): learn the zero again now and then. A
sensor 2 ft from the tank's centre sees 0.1 in per 0.25 degree of error,
about 0.7 gal. It also shows driving (vibration): the firmware holds the
reading.

Layout, as Murata asks: the four ground pins (1, 3, 11, 12) joined under
the body to a solid ground (a via to the bottom pour), and **nothing else
under the body on either layer** (a keep-out in `build_fresh2.py`), so the
bottom under it is unbroken ground. U7 is turned 180 degrees so its four
SPI pins face up toward the Pico and the 100n caps sit right beside their
pins: C14 on VDD (pin 4) and C13 on A_EXTC (2) to its right, C16 on DVIO
(9) and C15 on D_EXTC (10) to its left. MSL3; no conformal coating.

The same sensor drives the level panel: the trailer's pitch and roll after
the learned zero (parked level, `ZERO T`), so the panel and the tank
correction always agree.

## Level LEDs

**Why LEDs on an OUT-SINK bank.** The panel sits at the front of the
trailer, metres from the board; a ribbon and a passive panel (LEDs and
resistors only) keep everything that can fail in one place, on a board that
already has the tilt sensor. The series' standard OUT-SINK bank (J1, the
ULN2803A) needs no new circuit, and its two spare channels (OUT7, OUT8) are
free for anything else that wants a 12 V sink, **0.1 A for both together**:
the board's 0.25 A maximum less about 50 mA for the board and up to 80 mA
for the panel.

**Six LEDs, red-green-red per axis.** Each axis reads in three bands:

| Tilt on that axis | LEDs |
|---|---|
| within the level band (holding 14, default 0.30 degree) | green |
| level band to near band (holding 15, default 1.00 degree), + end low | OUT1 / OUT4 red, blinking 1 Hz |
| beyond the near band, + end low | OUT1 / OUT4 red, steady |
| the same, - end low | OUT3 / OUT6 red |

A trailer's jack moves a few tenths of a degree a turn, so 0.3 degree is
"level enough" for a fridge and a door that swings; the bands are settings.
About 0.05 degree of hysteresis at each edge stops an LED flickering when
the angle sits on a line (the SCL3300's own noise in mode 4 is far below
that, but the trailer rocks as someone walks inside). The axis codes
(holding 0 / 1) map the sensor's axes to width and length and their signs,
so the board can be mounted any way round.

**Current and resistors.** About 10 mA per LED: bright enough in a bezel in
daylight with high-brightness parts, and 8 x 12.5 mA = 0.1 A even with all
eight channels on. R = (12 V - Vf - 0.9 V) / 10 mA, 0.9 V being the
ULN2803A's drop at 10 mA: 910R for red (Vf 2.0 V), 820R for green (10-11 mA
for Vf 2.1-3.0 V). At 14.4 V (charging) red rises to about 12.6 mA: fine.
The resistors go on the panel, next to their LEDs, so the ribbon carries
only limited current (a ULN2803A channel has no current limit:
../DESIGN.md section 10).

**Brightness and auto-off.** The firmware PWMs the lit channels at about
1 kHz (holding 16, percent): no visible flicker, and the ULN2803A switches
that fast with no trouble. Auto-off (holding 17, minutes, 0 = never) turns
the panel off that long after the pattern last changed: it comes back on as
soon as the trailer moves into another band (someone working a jack), or on
any write to holding 12-17.

**Sensor fault.** If the SCL3300 isn't answering, both greens blink together
at 4 Hz and the reds stay off, so a dead sensor never looks like "level".

## Pump input

The same input as io16's IN bank: 12 V -> 47k -> 3.3 V Zener + 100n -> GP22
(about 0.2 mA). Optional: if the sensor ever has to sit on the pump line, the
firmware reads the tank only with the pump off.

## Bus connector: 12 V and RS485 on one JST-XH

J6 and J7 are 4-pin JST-XH, wired straight through: 1 A, 2 B, 3 GND,
4 +12 V. `../lib/pico_rs485_block.py` builds this with `BUS_POWER = True`.
tank5, this board's predecessor, was the first board with it; it is now the
series standard on every Pico board (the high-current ones keep their tabs and only pass pin 4 on).

- **Why 4 pins, not 5** (decided on tank5). Two 5-pin housings with the series' 3 mm finger room
  need 35 mm of edge; between the IN header's 4 mm pull room and the corner
  standoff there is 34. Two 4-pin housings fit with 1 mm to spare.
- **Pin order.** A, B, GND as on the old 3-pin bus, so pins 1-3 mean the same;
  12 V on pin 4, next to GND only: a wire one slot over swaps GND with B
  (bus doesn't work) or gives a reversed supply. D80 blocks that on a board
  with no other ground; a pass-through board beyond the swap trips its
  F81, and any other ground path (a grounded sensor, a laptop on USB) shorts
  the chain's 12 V until its 3 A fuse blows (`../DESIGN.md` section 10).
- **Per-board PTC.** The chain is fused once at its start (3 A, the XH
  contacts' rating), too big to protect a board. F80 (MF-R050, 0.50 A hold,
  0.33 A at 60 C: 1.3 x this board's 0.25 A even in a hot bay) trips on an
  overload here and leaves the rest of the chain running (a hard short can
  blow the chain's fuse too; use a time-delay one). D80 stays as on the tab
  boards. tank5 had an MF-R040 for 0.15 A; the level panel adds 0.1 A.
- **The 12 V pass-through** is a 1.5 mm trace between J6 and J7 pin 4: about
  3 A for a 10 C rise on 1 oz copper, the most the XH contacts carry.
- **Shared ground.** The boards' 12 V return now shares the GND wire with
  the RS485 reference. RS485 is differential; the THVD2410 works with the two
  boards' grounds +-25 V apart. 22 AWG is about 0.05 ohm / m: 1 A over
  5 m is 0.27 V, and even 3 A over 10 m is 1.6 V. Heavy loads (pump,
  inverter) must not return through the bus cable; they have their own
  wiring.
- **12 V on A or B.** 12 V in the same housing makes a mis-crimped cable
  that puts 12 V on A or B a real case. RS485 module v2 (2026-12-06) takes
  it: THVD2410 (+-70 V), SM24CANB (off below 26.7 V), AC termination and
  2k7 bias. The bus stops while the fault lasts; nothing is harmed
  (../DESIGN.md section 10). A v1 module (SP3485, SM712) would lose its TVS
  and bias resistors: only v2 modules on a bus-powered chain.

## Current

Pico about 25 mA at 5 V, U7 about 1.2 mA, two ABP sensors about 8 mA, the RS485 module up to 30 mA transmitting into a terminated bus:
about 80 mA at 5 V, 40-50 mA at 12 V through the R-78E. The power LED, if
fitted, adds 4.4 mA at 12 V. The level panel adds up to 0.1 A at 12 V
(eight channels at 12.5 mA; in use at most two LEDs are lit).
**Max 0.25 A** allows a USB-less start-up surge and margin; F80 0.50 A
(0.33 A at 60 C).
