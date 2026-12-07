# fresh1: planning notes

**Designed as part of tank5 (2026-12-06; `../archive/tank5/`), now `../fresh2/` (2026-12-07):** 3 probe tanks + 2 pressure
tanks on one board, no LEDs, SCL3300 tilt sensor on the board instead of an
accelerometer module, MCP3424 for the sensors. These notes are the
background.

A pressure-based level board for the RV's fresh-water tank, explored
2026-12-06 before level16 (`../level16/NOTES.md`). Working name only.

## The tank (from memory, to measure)

About 34 gal, roughly 5" deep x 4' x 3' (5 x 48 x 36 in = 37 gal outside).

- Full = 5" of water = **1.24 kPa (0.18 psi)** at the bottom.
- 1 gal = about 0.14" (3.5 mm) of depth = about **35 Pa**.
- **Tilt dominates:** 1 degree along the 4' length is 0.84" end to end
  (about 6 gal worth at one end); 1 degree across the 3' width is 0.63".

## Decisions so far

- **Pressure at the bottom of the tank**, not an air tube or a submersible.
- **Mount it on a bottom fitting away from the pump**, e.g. teed in before
  the low-point drain valve, rather than on the pump's suction line: the
  tank side of a separate fitting sees only the water's depth, never the
  pump's suction (a pump running the tank dry can pull a deep vacuum on its
  inlet, more than a low-range sensor's overload). Pump outlet only if no
  other fitting exists; then read only with the pump off.
- **Sensor:** 316L stainless industrial transmitter, lowest range that
  survives handling: 0-5 kPa (or 0-2.5 kPa) better than 0-10 kPa; check the
  overload rating and (if on the pump line) vacuum rating. 0.5-4.5 V
  ratiometric on 5 V preferred (short cable: the board sits near the tank);
  4-20 mA footprint as a fallback. No potable approval found so far.
- **Accelerometer on the board** (e.g. LIS3DH) for tilt correction: needed,
  not optional, on a tank this flat. Board mounted rigidly to the chassis;
  level offset learned once with the RV level. Also detects driving (hold
  the reading).

## Decided 2026-12-06

- **Sensor output: 0.5-4.5 V (voltage), not 4-20 mA.** Simpler (5 V from
  the board, no loop supply). The signal wire carries no current, so its
  length adds no error; only the few mA of sensor supply current drop in
  the ground wire (about 1 mV on a 5 m 22 AWG run, about 1 Pa: negligible,
  and constant, so the zero takes it out). Keep the cable short and away
  from the pump and inverter wiring; the firmware averages anyway.
- **One board with the probe tanks** (fresh by pressure, grey / black by
  probes; see `../level16/NOTES.md`): one Pico, one RS485 node, one 12 V
  feed. 8 or 16 probe channels depends on what the other tanks are.
- **LEDs: through-hole LED bar graphs** (10 segments in a DIP-20, about
  25 x 10 mm) instead of discrete 3 mm LEDs, with a bussed SIP resistor
  network on the cathode side (each LED its own resistor, the common to
  GND). Group segments per tank on the silkscreen.

## Target (2026-12-06)

One board for **3 holding tanks (grey / black) on probes + 2 fresh tanks on
pressure**. Sketch:

- Probes: two standard PROBE banks (16 channels, level8's circuit twice):
  J1 tanks 1-2 (up to 4 probes each), J2 tank 3 (up to 8). Two 74HC4051
  into ADC0 / ADC2, one common drive moved off GP27.
- Pressure: two 3-pin sensor connectors (5 V, signal, GND) into an
  MCP3424 (4-channel 18-bit I2C ADC, SOIC-14, same family as bat1's
  MCP3421, so the driver carries over): channels P1, P2, the 5 V supply
  (ratiometric correction), one spare (propane sender or temperature).
- Tilt: one accelerometer for both fresh tanks (each with its own sensor
  position). Accelerometers are LGA / QFN only, so a small breakout module
  on a 2.54 mm header (e.g. a LIS3DH board), like the Pico.
- LEDs: bar graphs, about 14 segments (one per probe in use + one per
  fresh tank), straight off GPIOs, or an MCP23017 on the I2C bus if pins
  run short.
- Pins: RS485 3, select 3, mux ADC 2, drive 1, I2C 2 = 11; about 14 LEDs;
  1 spare (pump-running input).

## Board sketch (first version, before the target above)

Pico, RS485 module, 5 V supply (series standard); sensor connector (5 V,
signal, GND) with a divider into a Pico ADC pin and a 5 V monitor on
another; optional 150R for 4-20 mA; accelerometer (I2C); optional
pump-running input; optional output bank for a low-water lamp / relay.

ADC: a 0-5 kPa, 0.5-4.5 V sensor gives about 1 V for a full tank, about
800 Pico ADC counts, about 23 counts per gallon. Sensor drift, not the ADC,
limits accuracy; an ADS1220 (as on ohm1) only if needed.

## Firmware sketch

- Calibration table filled a known amount at a time (depth vs gallons).
- Tilt correction from the accelerometer and the sensor's position in the
  tank; warning when too far off level to trust.
- Hold while driving or while the pump runs (if on the pump line).
- Re-zero on command when drained.
- Modbus: gallons, percent, depth, tilt, status.

## Still to find out

- The tank's real dimensions and where its fittings are (outlet, drain:
  end, corner or middle; bottom or side).
- Whether there is a low-point drain fitting that a sensor can tee into.
- Where the pump sits.
- Expected accuracy: about +-1-2 gal parked within a degree or two, with
  tilt correction; to confirm on the bench.
