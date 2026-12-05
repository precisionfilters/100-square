# UI2 power-up and test

Do the common steps in [../TESTING.md](../TESTING.md) first (C1-C3). The
hardware checks below need no firmware; flash `ui2.uf2` for the firmware
tests at the end. The desktop program `../tools/square_test` (ui2 tab and
its Self test) covers the RS485 side. Circuits:
[DESIGN.md](DESIGN.md).

## Power

- [ ] 12 V, limit 300 mA, no LCDs connected: idle current about 15-20 mA
      (with firmware running), never above 60 mA.
- [ ] With both LCDs connected and backlights off: about 15-25 mA. Note the
      figure in the record.
- [ ] +5 V on J11/J12 pin 2 and pin 15: 4.9-5.1 V (from the R-78E switcher).
- [ ] VSYS 4.6-4.8 V, 3V3 3.25-3.35 V.

## Displays (no firmware needed)

Power off before plugging or unplugging a display.
- [ ] **Before connecting:** with the ribbon soldered to the display and
      nothing powered, beep LCD pin 1 (GND) to J11 pin 1 (square pad) and
      LCD pin 16 to J11 pin 16. The IDC socket's key goes toward the
      header's notch.
- [ ] Connect LCD1, power up. An HD44780 that hasn't been initialised shows
      a row of solid blocks. Turn RV1 until the blocks are just visible
      against the background: that's about the right contrast. Repeat with
      LCD2 and RV2.
- [ ] Backlight: briefly jumper the Pico end of R11 (the BL1 net) to 3V3.
      LCD1's backlight lights, and 12 V current rises by about 30-80 mA.
      Same for R12 and LCD2. If it's very bright and draws more than
      200 mA, the module has no backlight resistor: fit R21/R22 (see
      DESIGN.md).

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
      other board), switch ui2's 12 V off. The other board still answers
      Modbus, and the PC adapter sees no errors. Switch ui2 back on: its
      displays show within about half a second.

## Firmware tests

- [ ] I2C scan finds the MCP23017 at 0x20.
- [ ] Text written over Modbus or USB appears on the right display and line.
- [ ] Backlight level 0-100 dims each display separately.
- [ ] Each button press shows in discrete inputs 0-7 and sets its press
      latch.
- [ ] Encoder counts go up clockwise and down anticlockwise, 1 per detent,
      with no missed or doubled counts at a fast spin.
- [ ] Each LED output follows its coil.
- [ ] Backlight timeout: with no button or encoder activity, the backlights
      dim and then go off; any touch wakes them.

## Protection

Common step C7 (12 V input, RS485, the OUT-SINK bank on J1), then:

- [ ] **N1:** board off with the displays connected: the displays are dark
      (they are powered by this board), nothing else is live.
- [ ] **N3, the LCD ribbon:** the IDC socket's key only enters J11 / J12 one
      way: try it the wrong way round without force (it must not go in).
- [ ] **N4, a button wire shorted to GND:** reads pressed for as long as
      it lasts; the press counter counts once. A switch pin (J8 / J9 pin 4)
      on GND: the same.
- [ ] **N3, encoder A and B swapped** (J8 pins 1 and 3): it counts the
      other way; nothing else changes.
- [ ] **N3, two buttons swapped** in J2: the other button number reads.
