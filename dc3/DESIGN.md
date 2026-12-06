# DC3 design

Three identical channels, each an INA228 across a 5 mR shunt in the positive
wire, on an I2C bus to the Pico. The Pico, RS485 port and 5 V supply are the
series block (`../lib/pico_rs485_block.py`).

## One channel

```
IN tab ══ 6 mm pour ══╦═ 5 mR shunt ═╦══ 6 mm pour ══ OUT tab
         |            ║              ║
  1.5KE68A K          ╟─ 100R ┬ IN+  ╟─ 100R ┬ IN-   INA228 on adapter
     A to GND         ╟─ 1k ──┼ VBUS         │        VS 3V3, 100n
                              │              │        SDA/SCL/ALERT to Pico
                    BAT46 K at each pin, A to GND
```

- **Current path.** The tab, shunt and tab are joined by 6 mm pours on both
  layers (equal to about 12 mm of 1 oz copper; about 10 °C rise at 10 A over
  these short runs). The 1287-ST tab is rated 15 A, the shunt makes 0.5 W
  at 10 A (3 W part).
- **Kelvin sense.** The sense and VBUS tracks start on the shunt's pads, on
  the side away from the pour, so the pour's own drop isn't measured. The
  shunt's leads and solder joints still add a little (about 1 % of 5 mR):
  calibrate each channel once.
- **100R in IN+ and IN-, 1k in VBUS.** The INA228's IN+ / IN- bias
  current is at most 2.5 nA (0.25 µV across 100R, against a 50 mV signal).
  VBUS has about 1 MOhm input resistance, so 1k reads 0.1 % low: the bus
  calibration takes it out. They also fuse open if a sense line shorts, and
  they are what lets the BAT46s work (below).
- **TVS 1.5KE68A**, IN to GND: 58.1 V working, just under a 16-cell
  LiFePO4's 58.4 V full charge (it still only leaks microamps there: its
  breakdown is 64.6 V minimum). The INA228's inputs draw almost no current,
  so a series resistor can't drop a surge: the TVS itself must clamp below
  the chip's 85 V. The 1.5KE68A (1500 W, about 1.3 Ohm dynamic) clamps at
  about 80 V at 6.5 A and stays under 85 V up to about 10 A; its rating is
  92 V at 16 A. (The first draft's P6KE68A reached 92 V at 6.5 A.) A
  sustained overvoltage burns the TVS short and blows the channel's fuse,
  which is what you want.
- **BAT46 from GND to each INA228 input** (IN+, IN-, VBUS, on the chip side
  of its series resistor). The INA228's inputs take 85 V but only -0.3 V. If the 12 V
  feed is reversed (bus pin 3, GND, at +12 V) while a channel's IN is held near the
  system's 0 V (a switched-off source with a load on it), the TVS conducts
  forward and holds IN 0.9-1.2 V below board GND until the bus's 12 V
  fuse (3 A, where the bus cable starts) blows; F80 is not in this path. The BAT46 takes that current through the 100R (5-8 mA; 1 mA on
  VBUS through 1k) and holds the pin at about -0.4 V, so the chip's own
  diode passes well under its 5 mA limit. With the first draft's 10R the
  BAT46 would have carried 40-200 mA and let the pin reach -0.55 to -1 V.
  Their leakage flows through the 100R: up to 15-20 µA each at 60 V and
  60 °C, so IN+ and IN- can differ by up to about 1-2 mV in the worst case
  (0.2-0.4 A at 5 mR); typically they leak alike and the difference is a
  few µV. It drifts with temperature, so the zero offset removes only part
  of it.

## INA228 settings

| Setting | Value | Why |
|---|---|---|
| ADCRANGE | 0 (+/-163.84 mV) | 5 mR: +/-32.8 A full scale, so 10 A is 30 %; also takes 50-100 mV external shunts |
| SHUNT_CAL | 4096 | 13107.2e6 x CURRENT_LSB x R with CURRENT_LSB = full scale / 2^19 is 4096 for any shunt. Only the chip's own CURRENT register uses it; the firmware scales the shunt voltage itself |
| Conversion | 1052 µs bus and shunt, 64 averages | about 7 readings a second per channel, low noise |
| Energy, charge | counted by the firmware | The chip's ENERGY register only counts one way; the firmware multiplies each reading (the average of everything since the one before) by its time and keeps forward and reverse apart |
| ALERT | over-current limit (SOVL / SUVL), latched, on single conversions | one shared line on GP22: a 1 ms peak is caught even at 64 averages, and the firmware reads the chips at once |

Resolution: 312.5 nV per shunt LSB = 62.5 µA with 5 mR; bus voltage 195.3 µV
per LSB. The Modbus registers report mA and 0.01 V; the averaging (holding
30) trades speed for noise: 64 averages give a reading every 135 ms. Accuracy: the INA228 is about 0.1 % (gain and offset); the shunt's
1 % tolerance dominates until calibrated, then its tempco (±20 ppm/°C for the
OAR3) and the copper in the leads.

## Addresses

A1 / A0 are wired on the board (GND or VS only; the SDA / SCL options need
extra hold time): CH1 0x40 (GND, GND), CH2 0x41 (GND, VS), CH3 0x44 (VS,
GND). The adapters carry only the chip.

## Own consumption

About 60 mA from 12 V: the Pico (about 25 mA at 5 V through the R-78E), the
RS485 module, and the three INA228s (0.7 mA each); the power LED D90 (silk
"PWR", optional fit, R90 2k2 from V+) adds 4.4 mA. The silkscreen says max
0.1 A. The 12 V comes from pin 4 of the 4-pin bus connectors J6 / J7 (no
tabs) through F80 (MF-R025 PTC, 0.25 A hold, 0.16 A at 60 C) and D80 1N5822
to V+: an overload on this board trips F80 and the rest of the chain keeps
running.

## Layout

One channel per edge (CH1 left, CH2 bottom, CH3 right), each with its tabs,
shunt, TVS, series resistors and adapter together. Four channels didn't fit: each one
needs about 670 mm² once the tabs have their 6 mm finger room, and four
would have filled every free part of the board.
