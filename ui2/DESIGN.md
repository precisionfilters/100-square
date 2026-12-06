# UI2 design

A panel controller: one character LCD (20x4, or 16x2 / 20x2 / 16x4), 8 outputs for 12 V panel
indicators, 8 buttons and two rotary encoders, around a Raspberry Pi Pico,
reachable over RS485 (Modbus RTU) and USB. Shared circuits:
[../DESIGN.md](../DESIGN.md). The firmware (`firmware/main.c`) does what is
described here; its Modbus map is in
[../lib/firmware/REGISTERS.md](../lib/firmware/REGISTERS.md).

## Block diagram

```
 J11 LCD ──< RS, E, D4-D7 (5 V) ──< U6 74AHCT541 ──< RS, E, D4-D7 (3.3 V) ──< Pico GP7, GP6, GP5..GP2
        └── backlight K ── R21 link ── Q1 BC337 ──< R11 1k ──< GP10 (PWM)
 RV1 contrast trimmer ──> LCD V0

 J2 buttons ──> RN1 10k pull-ups, RN2 10k series ──> U3 MCP23017 port B (1-7), GP12 (button 8)
 J1 LEDs    <── U2 ULN2803A <── U3 MCP23017 port A
 U3 MCP23017 ── I2C1 (GP14 SDA, GP15 SCL, R1/R2 pull-ups), INTB ──> GP13

 J8, J9 encoders ──> 10k pull-up, 10k + 10n filter ──> GP27, GP26, GP22 / GP21, GP20, GP19
 J6/J7 bus (1 A, 2 B, 3 GND) <── U4 RS485 module <── GP18 TX, GP17 RX, GP16 DE
 J6/J7 pin 4 (+12 V): J6 <──> J7 only, not used on this board
 J6/J7 pin 3 (bus GND): J6 <──> J7, board GND ── F81 PTC ── pin 3
 J5 12 V ──> D80 ──> V+ (LED bank) and D81 -> U5 R-78E5.0-0.5 -> +5 V (LCD, U6) and D82 -> VSYS
 V+ ──> R90 2k2 ──> D90 PWR (optional)
```

## Character display (HD44780 compatible)

- **The part:** Newhaven NHD-0420DZ-FSW-FBW, 20x4, 5 V, with a Sitronix
  ST7066U controller and a white side backlight (its current resistor is on
  the module; about 30-40 mA). V0 for contrast is about 0.5 V.
- **One display, not two (v2).** v1 drove two displays straight off the
  Pico. That left no room for a level buffer and made a busy board, so v2
  has one display and a buffer.
- **4-bit bus.** The display needs RS (register select), E (enable) and four
  data lines D4-D7: 6 Pico pins (GP2-GP7). It latches on the falling edge of
  E. D0-D3 are left open (the controller has pull-ups on them).
- **Write-only.** R/W is tied to GND, so the display never drives the bus.
  The firmware waits fixed times instead of reading the busy flag (60 us per
  character, 2.5 ms for clear), and never waits in a loop: one byte goes out
  per main-loop pass when the display is ready.
- **Why a level buffer (U6, 74AHCT541):** the original HD44780U (and
  SPLC780D) count anything above 2.2 V as high at a 5 V supply, so a 3.3 V
  Pico can drive them directly. The ST7066U in the Newhaven module (and many
  clones) wants **0.7 x VDD = 3.5 V**, above the Pico's 3.3 V, so a direct
  drive works on the bench only by luck. U6 runs from +5 V and has TTL
  inputs (high above 2.0 V): it takes the Pico's 3.3 V and drives full 5 V
  levels on the ribbon, so any 5 V HD44780-type module works.
- **Why AHCT, not HCT:** on USB alone the Pico runs while +5 V is off. AHCT
  inputs have no clamp diode to VCC (input current under 1 uA at 0-5.5 V
  whatever VCC is), so 3.3 V into an unpowered U6 goes nowhere. An HCT part
  would feed the Pico's 3.3 V through its input clamps into the dead 5 V
  rail and the display.
- **U6 wiring:** OE1 and OE2 (pins 1, 19) to GND, always enabled. A1-A6
  (pins 2-7) take D7, D6, D5, D4, E, RS from the Pico; Y1-Y6 (pins 18-13)
  drive the header. A7, A8 (pins 8, 9) are tied to GND. C2 (100 nF)
  decouples it. Its 5-10 ns delay is nothing next to the firmware's 1 us
  set-up and E times. The 74AHCT541 is non-inverting, so the firmware drives
  the display as if it were wired directly.
- **Edges:** the firmware still sets the Pico pins to slow slew and low drive
  strength (they only drive U6's inputs over a few centimetres now). U6 has
  fast edges, but the ribbon is under 30 cm and E is the only clock line.
- **Contrast:** V0 needs about 0.3-1 V on a 5 V module (about 0.5 V on the
  Newhaven); RV1 (10k across 5 V) sets it. Turn the trimmer until the
  characters are crisp with no background boxes.
- **Backlight:** LED anode (pin 15) to +5 V; cathode (pin 16) through R21 to
  a BC337 (Q1). The transistor's base gets 3.3 V through 1k (about 2.6 mA),
  which saturates it at up to about 200 mA. A PWM output on GP10 dims it.
  Most modules (the Newhaven included) have a backlight resistor built in,
  so R21 is a wire link. For a module without one: R = (5 V - Vf) / I, e.g.
  (5 - 3.2) / 0.1 A = 18 ohm, 1/4 W.
- **Sizes:** 16x2, 20x2 and 16x4 modules use the same 16 pins and
  controller; only the line start addresses and the width differ (a 4-line
  module continues lines 1-2 into 3-4 at +20 on 20-column glass and +16 on
  16-column glass). Holding 7 picks the size; the firmware draws only the
  visible part of the 4 x 20 text registers.
- **Connector:** J11 is a keyed 2x8 box header with pin n = the LCD's pin n
  (pin 1 = GND). A 2x8 IDC socket puts ribbon conductor n on pin n, so the
  ribbon's far end solders straight into the display's 1x16 holes in order.
  The key and the soldered far end mean the cable can't go on reversed or
  one pin over (one pin over would put 5 V on the display's ground). J11
  stands right of the Pico, turned so its GND / V0 / +5 V row faces away
  from the Pico; U6 stands left of the Pico in line with GP2-GP7, and its
  outputs run under the Pico to J11.

## Buttons and LEDs: MCP23017 I/O expander

- **One I2C chip, 16 I/O.** It sits at address 0x20 (A0-A2 grounded), on
  I2C1 at 100-400 kHz. Port A drives the ULN2803A for the 12 V LED outputs.
  Port B reads the buttons.
- **Interrupt:** INTB (low when a button changes) is wired to GP13, but the
  firmware doesn't need it: it reads port B every 2 ms (one 400 kHz I2C read,
  about 70 us), which is far quicker than any press and keeps working if the
  chip resets and loses its interrupt setup.
- **GPB7 quirk:** current MCP23017 silicon makes GPA7 and GPB7 output-only.
  So buttons 1-7 use GPB0-GPB6, and button 8 goes straight to GP12.
- **Reversed order (routing):** LED1 is on GPA7 (LED8 on GPA0) and button 1
  on GPB6 (button 7 on GPB0). The firmware reverses the bits at the chip, so
  coil / bit 0 is still LED1 and button 1 everywhere else.
- **Button inputs (IN-SW bank):** each button switches its channel pin to the
  GND pin beside it. RN1 (10k to 3.3 V) pulls the line up and RN2 (10k)
  stands between the wire and the chip, limiting current from static or a
  wiring mistake. Pressed = low. The firmware debounces and latches presses
  ("pressed since last read"), so a quick press between Modbus polls isn't
  lost.
- **LED outputs:** the standard OUT-SINK bank (V+ = 12 V); 12 V panel
  indicators with built-in resistors wire between V+ and LEDn. A relay board
  also plugs in here.

## Rotary encoders

- **Quadrature.** An encoder has two switches (A and B) that open and close
  90 degrees apart as it turns. The order of the edges gives the direction.
  A typical 24-detent encoder gives 4 edges per detent.
- **Bourns' recommended filter**, per line: 10k pull-up to 3.3 V at the
  connector, 10k in series, 10 nF to GND at the Pico pin, so about 0.1 ms.
  Contact bounce is removed in hardware, so even a cheap encoder counts
  cleanly. The push switch gets the same filter.
- **Firmware:** pin-change interrupts drive a quadrature state machine,
  which ignores invalid transitions. Counts are kept as a signed position,
  and the counts per detent are a setting.
- **Connectors:** J8 / J9 on the right edge, pin 1 at (95.5, 20.0) and
  (95.5, 39.7) (were y 22.0 and 42.0), moved up to leave room for the 4-pin
  bus connectors below them.

## Power

- **U5 is the series 0.5 A switching regulator** (R-78E5.0-0.5). The
  5 V load is the Pico (25 mA), the display logic (2 mA), U6 (under 1 mA)
  and one backlight: 30-40 mA for the Newhaven, up to about 160 mA for a
  hungry generic 20x4. So about 0.2 A worst case. (v1 needed the 1 A version
  for two backlights.) The LCD and U6 run from the +5 V rail, so they light
  only with 12 V present; USB alone runs the Pico.
- **12 V budget:**
  - LED bank: 1 A
  - 5 V side: about 0.25 A x 5 V / 0.85 efficiency / 12 V = 0.12 A
  - **Total about 1.15 A, so a 2 A fuse** (1.5 x 1.15 A, rounded up to a
    blade value).
- **12 V from the tabs, not the bus.** The bus's pin 4 carries 3 A for a
  whole chain, too little for ui2's 1.15 A next to the other boards, so ui2
  keeps J5 / J50 and only passes pin 4 from J6 to J7. Pin 3 (the bus GND)
  is passed through too and joins ui2's GND only through F81 (MF-R040 PTC):
  the LED bank's return current takes the J50 wire (make it the heavier,
  shorter one), and if J50 comes off, F81 trips instead of loading the bus
  cable's 22 AWG GND wire.

### Idle draw (estimated, backlight off)

| Load | At its rail |
|---|---|
| Pico running at 125 MHz | 20-25 mA at 5 V |
| LCD controller | 1-2 mA at 5 V |
| Contrast trimmer (10k across 5 V) | 0.5 mA at 5 V |
| 74AHCT541 (static) | under 0.05 mA at 5 V |
| MCP23017, RS485 module receiving | about 1.5 mA at 3.3 V |
| Encoder pull-ups (only with a switch resting closed) | 0-2 mA at 3.3 V |
| **Total** | about 25-30 mA at 5 V, so **about 15 mA from 12 V** |

Extras:
- RS485 BIAS jumpers fitted on this board's module: +about 1.5 mA from 12 V.
- The power LED D90 (optional fit): +4.4 mA from 12 V.
- The backlight at full brightness: +15-20 mA from 12 V for the Newhaven,
  up to about 80 mA for a generic 20x4.
- Each 12 V panel indicator on the LED outputs: +10-20 mA.

A backlight left on would cost 11-55 Ah a month, so the firmware owns it:
dim, then off after a timeout with no button or encoder activity, and wake
on any touch. A default brightness of 20-40 % is plenty indoors.

### Switching the panel off

The panel can be switched off on its 12 V feed and back on at any time:

- **Start-up:** the Pico's firmware runs within about 0.1 s and the LCD is
  ready about 40 ms after power, so the panel shows something within half a
  second.
- **The bus keeps working:** an unpowered transceiver (on the RS485 module
  in U4) holds A and B at high impedance. Termination (the module's TERM
  jumper) is passive and fine either way. The **BIAS** resistors (the
  module's BIAS jumpers) hang off the 3.3 V rail, which disappears when the
  board is off, so fit BIAS on an always-on board's module instead.
- **Nothing essential lives on ui2:** the heater loop runs on tc4 and the
  battery alarms on bat1, so switching the panel off never stops control.
- **On power-up as a Modbus slave,** the display shows a start-up screen
  until the master next writes its text (within one polling cycle).

## Pin map

Matches `build_ui2.py` and `firmware/main.c`. The display bus is on the
Pico's left column in the order the header wants it, so the tracks through
U6 never cross.

| GPIO | Use | GPIO | Use |
|---|---|---|---|
| GP0, GP1 | spare | GP16 | RS485 DE |
| GP2-GP5 | LCD D7, D6, D5, D4 (via U6) | GP17 | RS485 RX |
| GP6 | LCD E (via U6) | GP18 | RS485 TX |
| GP7 | LCD RS (via U6) | GP19, GP20, GP21 | encoder 2 switch, B, A |
| GP8, GP9 | spare | GP22 | encoder 1 switch |
| GP10 | backlight (PWM 5A) | GP26, GP27 | encoder 1 B, A |
| GP11 | spare | GP28 | spare |
| GP12 | button 8 | | |
| GP13 | MCP23017 INTB (unused: port B is polled every 2 ms) | | |
| GP14, GP15 | I2C1 SDA, SCL | | |
