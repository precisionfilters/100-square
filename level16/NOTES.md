# level16: planning notes

**Built 2026-12-07 as this folder's board** (README.md), after a detour: the
16 probe channels (two banks, one common drive) were first laid out on
tank5 (2026-12-06, `../archive/tank5/`) beside two pressure inputs, then
split out when tank5 was retired, replacing level8. These notes are the
background; where they differ from README.md, README.md is current.

Notes from 2026-12-06, before any layout. The aim is to replace the RV's
old tank monitor (4 tanks x 3 levels, DC probes) completely: the old panel
and its wiring come out, and only the probe screws in the tanks are reused.

## The idea

level8's circuit twice over, on a new board:

- **16 channels in two standard PROBE banks** (J1, J2: 8 probes each, pins
  1 / 3 the common). Two banks are needed for anything over 8 probes, and
  two of each part (analog switch, resistor arrays) already gives 16, so 16
  costs only 4 more 100n caps and 4 LEDs than 12.
- **Two tanks per bank:** J1 tanks 1-2, J2 tanks 3-4, up to 4 probes each.
  4 tanks x 3 levels uses 12 channels and leaves one spare per tank.
- **Second 74HC4051** into ADC2 (GP28), sharing the select lines GP13-15.
- **One common drive** (GP27 -> 1k -> 1u) feeds every tank's common, as on
  level8. Load with 16 wet probes is about 6k: fine. Tanks don't cross-talk:
  a probe reads wet only when liquid touches it.
- **Pins:** 16 LEDs + 3 select + 3 RS485 + 2 ADC + 1 drive = 25 of the
  Pico's 26. Per-tank LEDs instead would free pins.
- **Space:** level8's lower half is nearly empty; the second bank can go on
  the bottom edge (as tc4 does).

## Wiring (decided)

- **Isolated common, not chassis ground.** Each tank's bottom screw gets its
  own wire back to the bank's common pins. With the old system gone there
  is no reason to use the grounded-common scheme (driven probes, common on
  chassis), and it keeps the inverter / charger / pump currents out of the
  measurement. No mode jumper.
- 4-core cable per tank (common + 3 levels), 22 AWG is plenty.
- With the old wiring removed, each bottom screw must read open to chassis
  (plastic tanks: remove any ground strap).
- Old screws may be corroded from years of DC: replace with 316 stainless
  and new seals if they look bad. On AC they won't corrode again.

## Firmware differences from level8

- Probes grouped into tanks (configurable: which probes belong to which
  tank). The probe-order check runs per tank, not across all 16.
- Level reported per tank (empty, 1/3, 2/3, full).
- New board type and register map (16 thresholds don't fit level8's).
- Known limit, same as the old DC panel: a broken common wire makes that
  tank read empty.

## Open

- **Likely merged with the fresh-water pressure board** (`../fresh1/NOTES.md`,
  2026-12-06): one board for every tank, LED bar graphs instead of discrete
  LEDs. Probe channel count (8 or 16) depends on the other tanks.

- The fresh tank may go to a pressure sensor instead (separate board being
  explored first); then level16 needs only grey and black, and level8 might
  already do (2 tanks x 3-4 probes, firmware tank grouping added).
- One of the old panel's four gauges may be propane (a resistive sender,
  not probes): check.
- A pressure input on a spare analog-switch channel was discussed; only if
  the fresh tank stays on this board.
