# UI2 design

A panel controller: two 20x4 character LCDs, 8 outputs for 12 V panel
indicators, 8 buttons and two rotary encoders, around a Raspberry Pi Pico,
reachable over RS485 (Modbus RTU) and USB. Shared circuits:
[../DESIGN.md](../DESIGN.md). The firmware (`firmware/main.c`) does what is
described here; its Modbus map is in
[../lib/firmware/REGISTERS.md](../lib/firmware/REGISTERS.md).

## Block diagram

```
 J11, J12 LCD ──< RS, D4-D7 (shared), E1, E2 ──< Pico GP8, GP2..GP5, GP7, GP6
        └── backlight K ── R21/R22 link ── Q1/Q2 BC337 ──< R11/R12 1k ──< GP10, GP11 (PWM)
 RV1, RV2 contrast trimmers ──> LCD V0

 J2 buttons ──> RN1 10k pull-ups, RN2 10k series ──> U3 MCP23017 port B (1-7), GP12 (button 8)
 J1 LEDs    <── U2 ULN2803A <── U3 MCP23017 port A
 U3 MCP23017 ── I2C1 (GP14 SDA, GP15 SCL, R1/R2 pull-ups), INTB ──> GP13

 J8, J9 encoders ──> 10k pull-up, 10k + 10n filter ──> GP0-GP2, GP3-GP5
 J6/J7 RS485 <── U4 MAX3485 <── GP18 TX, GP17 RX, GP16 DE
 J5 12 V ──> D80 ──> V+ (LED bank) and D81 -> U5 R-78E5.0-1.0 -> +5 V (LCDs) and D82 -> VSYS
```

## Character displays (HD44780)

- **4-bit bus.** Each display needs RS (register select), E (enable) and four
  data lines D4-D7. Both displays share RS and D4-D7; each has its own E. A
  display only latches data on the falling edge of its own E, so the firmware
  picks the display by pulsing that display's E. Two displays cost 7 Pico
  pins.
- **Write-only.** R/W is tied to GND, so the display never drives the bus.
  Its 5 V outputs can never reach the Pico's 3.3 V pins. The firmware waits
  fixed times instead of reading the busy flag (about 40 us per character,
  1.6 ms for clear/home).
- **3.3 V signals into a 5 V display:** the HD44780 counts anything above
  2.2 V as high (at a 4.5-5.5 V supply), so the Pico drives it directly. The
  firmware sets those pins to slow slew and low drive strength. That softens
  the edges on the ribbon, so ringing can't double-clock E.
- **Contrast:** V0 needs about 0.3-1 V on a 5 V 20x4 module; RV1/RV2
  (10k across 5 V) set it. Turn the trimmer until the characters are
  crisp with no background boxes.
- **Backlight:** LED anode (pin 15) to +5 V; cathode (pin 16) through
  R21/R22 to a BC337. The transistor's base gets 3.3 V through 1k (about
  2.6 mA), which saturates it at up to about 200 mA. A PWM output on GP10/GP11
  dims each backlight on its own. Most modules have a backlight resistor
  built in, so R21/R22 are wire links. For a module without one:
  R = (5 V - Vf) / I, e.g. (5 - 3.2) / 0.1 A = 18 ohm, 1/4 W.
- **Connectors:** J11/J12 are keyed 2x8 box headers with pin n = the LCD's
  pin n (pin 1 = GND). A 2x8 IDC socket puts ribbon conductor n on pin n,
  so the ribbon's far end solders straight into the display's 1x16 holes in
  order. The key and the soldered far end mean the cable can't go on
  reversed or one pin over (one pin over would put 5 V on the display's
  ground). J11 stands left of the Pico, J12 right of it; the display bus
  is on the Pico's left column (GP2-GP8) and the encoders on its right
  (GP19-GP22, GP26, GP27), each next to its own parts.

## Buttons and LEDs: MCP23017 I/O expander

- **One I2C chip, 16 I/O.** It sits at address 0x20 (A0-A2 grounded), on
  I2C1 at 100-400 kHz. Port A drives the ULN2803A for the 12 V LED outputs.
  Port B reads the buttons.
- **Interrupt:** INTB goes low when a button changes, so the firmware reads
  port B only when something happened and catches short presses without
  polling I2C all the time.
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

## Power

- **U5 is a 1 A switching regulator** (R-78E5.0-1.0, the 1 A version of the series module):
  two 20x4 backlights draw up to about 160 mA each. A 7805 would dissipate
  about 3 W and need a heatsink. The LCDs run from the +5 V rail, so they
  light only with 12 V present; USB alone runs the Pico.
- **12 V budget:**
  - LED bank: 1 A
  - 5 V side: about 0.45 A x 5 V / 0.85 efficiency / 12 V = 0.22 A
  - **Total about 1.25 A, so a 2 A fuse.**

### Idle draw (estimated, backlights off)

| Load | At its rail |
|---|---|
| Pico running at 125 MHz | 20-25 mA at 5 V |
| Two HD44780 controllers | 2-4 mA at 5 V |
| Two contrast trimmers (10k across 5 V) | 1 mA at 5 V |
| MCP23017, MAX3485 receiving | about 1.5 mA at 3.3 V |
| Encoder pull-ups (only with a switch resting closed) | 0-2 mA at 3.3 V |
| **Total** | about 30-35 mA at 5 V, so **about 15-20 mA from 12 V** |

Extras:
- RS485 BIAS jumpers fitted on this board: +about 1.5 mA from 12 V.
- Each backlight at full brightness: +30-80 mA from 12 V.
- Each 12 V panel indicator on the LED outputs: +10-20 mA.

Two backlights left on would cost 50-110 Ah a month, so the firmware owns
them: dim, then off after a timeout with no button or encoder activity, and
wake on any touch. A default brightness of 20-40 % is plenty indoors.

### Switching the panel off

The panel can be switched off on its 12 V feed and back on at any time:

- **Start-up:** the Pico's firmware runs within about 0.1 s and the LCDs are
  ready about 40 ms after power, so the panel shows something within half a
  second.
- **The bus keeps working:** an unpowered MAX3485 holds A and B at high
  impedance. Termination (JP1) is passive and fine either way. The **BIAS**
  resistors (JP2) hang off the 3.3 V rail, which disappears when the board is
  off, so fit BIAS on an always-on board instead.
- **Nothing essential lives on ui2:** the heater loop runs on tc4 and the
  battery alarms on bat1, so switching the panel off never stops control.
- **On power-up as a Modbus slave,** the displays show a start-up screen
  until the master next writes their text (within one polling cycle).

## Pin map

| GPIO | Use | GPIO | Use |
|---|---|---|---|
| GP0-GP2 | encoder 1 A, B, switch | GP16 | RS485 DE |
| GP3-GP5 | encoder 2 A, B, switch | GP17 | RS485 RX |
| GP6-GP9 | spare | GP18 | RS485 TX |
| GP10, GP11 | backlight 1, 2 (PWM 5A, 5B) | GP19-GP22 | LCD D7, D6, D5, D4 |
| GP12 | button 8 | GP26, GP27 | LCD E2, E1 |
| GP13 | MCP23017 INTB | GP28 | LCD RS |
| GP14, GP15 | I2C1 SDA, SCL | | |
