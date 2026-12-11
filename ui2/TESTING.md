# UI2 power-up and test

Do the common steps in [../TESTING.md](../TESTING.md) first (C1-C3). The
hardware checks below need no firmware; flash `ui2.uf2` for the firmware
tests at the end. The desktop program `../tools/square_test` (ui2 tab and
its Self test) covers the RS485 side. Circuits:
[DESIGN.md](DESIGN.md).

## Power

- [ ] 12 V, limit 300 mA, no LCD connected: idle current about 15 mA
      (with firmware running; about 4.4 mA more with D90 fitted), never
      above 60 mA.
- [ ] With the LCD connected and the backlight off: about 15-20 mA. Note the
      figure in the record.
- [ ] +5 V on J11 pin 2 and pin 15, and on U6 pin 20: 4.9-5.1 V (from the
      R-78E switcher).
- [ ] VSYS 4.6-4.8 V, 3V3 3.25-3.35 V.
- [ ] Bus pass-through, power off: J6 pin 4 to J7 pin 4 0 ohm; J6 pin 4 to
      V+ (D80's cathode) and to GND: open (pin 4 isn't used on this board).
- [ ] Bus GND, power off: J6 pin 3 to J7 pin 3 0 ohm; J6 pin 3 to GND (J50)
      through F81: about 0.5-1.3 ohm with the meter leads nulled. 0 ohm means
      F81 is bridged, open means it's missing or not soldered.
- [ ] D90 PWR (if fitted) lights with 12 V on the tabs, and stays off with
      USB only.

## Level buffer U6 (74AHCT541)

- [ ] With firmware running and no LCD connected, U6 pins 1, 8, 9, 10 and 19
      read 0 V. Pico GP2-GP7 (U6 pins 2-7) swing 0 / 3.3 V; the matching
      outputs (U6 pins 18-13, J11 pins 14, 13, 12, 11, 6, 4) swing 0 / 5 V
      (a meter shows an average; a scope shows clean 5 V pulses on E,
      J11 pin 6).
- [ ] USB only (12 V off): +5 V and U6 pin 20 stay below 0.5 V while the Pico
      runs. More than that means the Pico is feeding the 5 V rail through U6:
      check that it is an AHCT part, not HCT.

## Displays (no firmware needed)

Power off before plugging or unplugging the display.
- [ ] **Before connecting:** with the ribbon soldered to the display and
      nothing powered, beep LCD pin 1 (GND) to J11 pin 1 (square pad) and
      LCD pin 16 to J11 pin 16. The IDC socket's key goes toward the
      header's notch.
- [ ] Connect the LCD, power up with no firmware (or hold BOOTSEL). An
      uninitialised controller shows a row of solid blocks. Turn RV1 until
      the blocks are just visible against the background: that's about the
      right contrast (V0, J11 pin 3, about 0.5 V on the Newhaven).
- [ ] Backlight: briefly jumper the Pico end of R11 (the BL net) to 3V3.
      The backlight lights, and 12 V current rises by about 15-20 mA (the
      Newhaven; up to 80 mA for other modules). If it's very bright and
      draws more than 200 mA, the module has no backlight resistor: fit R21
      (see DESIGN.md).

## Buttons (no firmware needed)

- [ ] Each J2 channel pin (5-19) reads 3.3 V to GND with the button open,
      and 0 V pressed.
- [ ] At the chip: MCP23017 pins 1-7 (GPB0-GPB6) and Pico GP12 follow the
      buttons the same way (button 1 is pin 7, GPB6; button 7 is pin 1, GPB0).

## LED outputs (no firmware needed)

- [ ] With MCP23017 U3 removed: briefly jumper a ULN2803A input (U2 pins
      1-8) to 3V3. The matching J1 output sinks: a panel LED between V+
      (pin 1) and that pin lights.

## Encoders (no firmware needed)

- [ ] J8/J9 pins 1, 3 and 4 read 3.3 V with the encoder at rest between
      detents. Turning slowly toggles A and B between 0 and 3.3 V; pressing
      pulls the switch pin (4) to 0 V.

## RS485

- [ ] Common step C5.
- [ ] Panel switch: with ui2 and another board on the bus (BIAS fitted on the
      other board's RS485 module), switch ui2's 12 V off. The other board
      still answers Modbus, and the PC adapter sees no errors. Switch ui2
      back on: its display shows within about half a second.

## Firmware tests

- [ ] I2C scan finds the MCP23017 at 0x20.
- [ ] The start-up screen shows the board name, Modbus address, "fw 2.0
      LCD 20x4" and "no master yet".
- [ ] Text written over Modbus or USB (`T 2 hello`) appears on the right line.
- [ ] Display size: `R 7 1` (16x2) clears the display and redraws only lines
      1-2, columns 1-16; `R 7 0` puts the 20x4 back. If you have a 16x2
      module, try it with `R 7 1`.
- [ ] Backlight level 0-100 (holding 1, or `K 30`) dims the display.
- [ ] Each button press shows in discrete inputs 0-7 and sets its press
      latch.
- [ ] Encoder counts go up clockwise and down anticlockwise, 1 per detent,
      with no missed or doubled counts at a fast spin.
- [ ] Each LED output follows its coil.
- [ ] Backlight timeout: with no button or encoder activity, the backlight
      dims and then goes off; any touch wakes it.

## Protection

Common step C7 (12 V input, RS485, the OUT-SINK bank on J1), then:

- [ ] **N1:** board off with the display connected: the display is dark
      (it is powered by this board), nothing else is live.
- [ ] **N3, the LCD ribbon:** the IDC socket's key only enters J11 one
      way: try it the wrong way round without force (it must not go in).
- [ ] **N4, a button wire shorted to GND:** reads pressed for as long as
      it lasts; the press counter counts once. A switch pin (J8 / J9 pin 4)
      on GND: the same.
- [ ] **N3, encoder A and B swapped** (J8 pins 1 and 3): it counts the
      other way; nothing else changes.
- [ ] **N3, two buttons swapped** in J2: the other button number reads.
