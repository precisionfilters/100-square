# TANK5 design

16 conductive probes, 2 pressure sensors (+ a spare input) and a tilt sensor
around a Raspberry Pi Pico, reporting over RS485 (Modbus RTU) and USB. RS485
and the 5 V supply are the series' shared circuits ([../DESIGN.md](../DESIGN.md));
the probe circuit is level8's ([../level8/DESIGN.md](../level8/DESIGN.md)),
twice. This file covers what is new.

## Block diagram

```
GP27 ─[1k R3]─||─ COM ──> J1 pins 1,3 and J2 pins 1,3 (every tank's bottom screw)
               1u C3
probe 1-8  ─> J1 ─||─ PN ─[10k RN2]─ U2 74HC4051 ─ GP26 (ADC0)
probe 9-16 ─> J2 ─||─ PN ─[10k RN4]─ U3 74HC4051 ─ GP28 (ADC2)
                100n  └[100k RN1 / RN3]─ VMID 1.65 V (R1/R2 10k, C1 100u)
                                      S0-S2: GP13-GP15, both switches

+5V ─[F1 PTC 0.1 A]─ S5V ─> J3 / J4 / J8 pin 1 (sensor supply)
SENSOR 1 ─[20k]─┬─ U6 CH3+        S5V ─[20k]─┬─ U6 CH1+ (ratiometric reference)
               [10k] GND                    [10k] GND
SENSOR 2 ─> CH4+, AUX ─> CH2+, the same; U6 MCP3424 ── I2C0 GP20/GP21 (0x68)

U7 SCL3300 ── SPI0 GP2-GP5
J9 PUMP 12 V ─[47k R22]─┬─ GP22
                   3V3 Zener D1 + 100n C12

J6/J7 pin 4 +12V_BUS ─[F80 PTC 0.40 A]─ D80 1N5822 ─ V+ ─ D81 ─ U5 5 V ─ Pico
                                               V+ ─[2k2 R90]─ D90 PWR (optional)
```

## Probes: level8 twice

Each bank is level8's circuit (100n DC block, 100k to VMID, 10k into a
74HC4051); the second bank adds U3 on ADC2 (GP28) and shares the select lines,
so a reading picks the same channel on both switches and converts each.

**One common drive for both banks.** GP27 -> 1k -> 1u feeds pins 1 / 3 of
both headers. With all 16 probes wet in low-resistance water, each probe
node loads the drive through about 100k: 16 in parallel is about 6k, so the
drive at the commons drops by 1k / 7k, about 14 %. The firmware's thresholds
sit far below the wet swing, so this changes nothing. **VMID** carries
twice level8's load, so C1 is 100u (level8 47u).

**Tanks share a bank's common without cross-talk.** A probe reads wet only
when liquid joins it to a common screw; two tanks' liquids never touch. A
tank's common is its bottom screw on its own wire (isolated common: nothing
on chassis), so the inverter, charger and pump currents stay out.

**U2's channel order** differs from level8's: U2 lies on its side under RN2
with pins 9-16 toward it, and the order (probes 1-8 = Y5 Y3 Y7 Y0 Y1 Y6 Y2
Y4) lets the eight runs come straight down. U3 keeps level8's order. The
firmware keeps one table per switch.

## Pressure inputs

**The signal.** A 0.5-4.5 V ratiometric sensor on 5 V. A 34 gal tank 5 in
deep is 1.24 kPa full; 1 gal is about 35 Pa. On a 0-5 kPa sensor (0.8 mV / Pa)
a full tank is about 1 V above the 0.5 V zero.

**Divider by 3.** 20k over 10k scales 4.5 V to 1.5 V, inside the MCP3424's
+-2.048 V range with room for a sensor that overshoots; 5 V by mistake on a
signal pin is 1.67 V. The 6.7k source impedance against the MCP3424's input
(about 2.25 M at gain 1) is a 0.3 % gain error, the same on every channel.

**MCP3424.** 18 bits over +-2.048 V is 15.6 uV per count: 0.06 Pa at the
sensor through the divider, about 600 counts per gallon. Each conversion takes
267 ms (3.75 per second) and integrates over it, which also rejects mains
and pump noise; no input capacitors. The inputs are single-ended (CHn-
to GND). Sensor drift, not the ADC, sets the accuracy.

**Ratiometric.** CH1 reads the sensors' own supply S5V through the same
divider. The level is SIG / S5V, so the R-78E's output tolerance, F1's
resistance (a few ohms, a few mV at the sensors' current) and the divider's
common gain error all cancel. The 1 % resistors' mismatch between two
channels (up to about 1.3 %) is a fixed gain error that the fill-table
calibration removes.

**F1** (MF-R010, 0.1 A hold) feeds S5V from the Pico's 5 V: two sensors take
about 10-20 mA. A shorted sensor cable trips it instead of dragging down the
5 V that runs the Pico.

**AUX** is the same input on CH2: a third pressure sensor, a 0-5 V
temperature sensor, or a resistive sender (propane) with R32 fitted as its
pull-up from S5V (not fitted for a voltage-output sensor).

## Tilt: SCL3300

A tank 5 in deep and 4 ft long: 1 degree of tilt along it is 0.84 in from end
to end, about 6 gal at one end. The sensor reads depth at one point, so the
firmware needs the RV's tilt to turn depth there into gallons.

The SCL3300-D01 is a 3-axis inclinometer with 0.0055 degree resolution in its
inclination modes. Its offset changes by up to +-0.57 degree over its full
-40 to +125 C range (datasheet); over an RV's real range it is much less, and
the learned zero (parked level) takes out the rest at that temperature. A
sensor 2 ft from the tank's centre sees 0.1 in per 0.25 degree of error,
about 0.7 gal. It also shows driving (vibration): the firmware holds the
reading.

Layout per its datasheet: 100n on VDD, DVIO, A_EXTC and D_EXTC beside the
pins, the four ground pads joined under the body to a solid ground (vias to
the bottom pour), no signal tracks under it on the top layer. MSL3; no
conformal coating.

## Pump input

The same input as io16's IN bank: 12 V -> 47k -> 3.3 V Zener + 100n -> GP22
(about 0.2 mA). Optional: if the sensor ever has to sit on the pump line, the
firmware reads the tank only with the pump off.

## Bus connector: 12 V and RS485 on one JST-XH

J6 and J7 are 4-pin JST-XH, wired straight through: 1 A, 2 B, 3 GND,
4 +12 V. `../lib/pico_rs485_block.py` builds this with `BUS_POWER = True`.
tank5 was the first board with it; it is now the series standard on every
Pico board (the high-current ones keep their tabs and only pass pin 4 on).

- **Why 4 pins, not 5.** Two 5-pin housings with the series' 3 mm finger room
  need 35 mm of edge; between the IN header's 4 mm pull room and the corner
  standoff there is 34. Two 4-pin housings fit with 1 mm to spare.
- **Pin order.** A, B, GND as on the old 3-pin bus, so pins 1-3 mean the same;
  12 V on pin 4, next to GND only: a wire one slot over swaps GND with B
  (bus doesn't work) or gives a reversed supply. D80 blocks that on a board
  with no other ground; a pass-through board beyond the swap trips its
  F81, and any other ground path (a grounded sensor, a laptop on USB) shorts
  the chain's 12 V until its 3 A fuse blows (`../DESIGN.md` section 10).
- **Per-board PTC.** The chain is fused once at its start (3 A, the XH
  contacts' rating), too big to protect a board. F80 (MF-R040, 0.40 A hold,
  0.25 A at 60 C: 1.25 x this board's 0.15 A even in a hot bay) trips on an
  overload here and leaves the rest of the chain running (a hard short can
  blow the chain's fuse too; use a time-delay one). D80 stays as on the tab boards.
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

Pico about 25 mA at 5 V, the two muxes and U6 under 1 mA, U7 about 1.2 mA,
two sensors 10-20 mA, the RS485 module up to 30 mA transmitting into a
terminated bus: about 80 mA at 5 V, 40-50 mA at 12 V through the R-78E.
The power LED, if fitted, adds 4.4 mA at 12 V ((12 - 0.4 - 2 V) / 2k2).
**Max 0.15 A** allows a USB-less start-up surge and margin; F80 0.40 A (0.25 A at 60 C).
