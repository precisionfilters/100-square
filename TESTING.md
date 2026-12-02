# 100-square power-up and testing: common steps

Every board goes through these steps first, then its own `TESTING.md`. Tick
the results into [CHECKLIST.md](CHECKLIST.md) (items 24-27). The circuits
being checked are explained in [DESIGN.md](DESIGN.md).

## Tools

- **Bench supply** set to 12.0 V with an adjustable current limit. A 12 V
  battery behind a 1 A fuse works for later steps, but not for first
  power-up.
- **Multimeter.**
- **USB cable and a PC** with a serial terminal (PuTTY, or Python with
  `pyserial` and the board's `.py` module).
- **For RS485 tests:**
  - a USB-RS485 adapter (any FTDI or CH340 type with A/B/GND)
  - Modbus software: `pip install minimalmodbus`, or `mbpoll`
- **A 3-wire JST-XH cable** (A, B, GND).
- **A 20-way ribbon with a breakout,** or plain jumper wires onto the header
  pins.
- **Test loads:** a 12 V lamp, or a 100 ohm 2 W resistor (120 mA), plus a 1k
  resistor.

## C1. Bare board

- [ ] No visible damage, scratches across tracks, or missing drill holes.
- [ ] Resistance from J5 (+12 V tab) to J50 (GND tab) is open (no short in
      the board itself).

## C2. Assembled, before any power

- [ ] Polarity:
  - diodes: band = square pad
  - LEDs: flat side and short lead = square pad
  - DIP sockets and chips: notch matches the silkscreen
  - resistor networks: dot (pin 1) = square pad
  - Pico: USB end towards the board edge
- [ ] Chips (ULN2803A, SP3485, MCP23017, 74HC4051) **out of their sockets**
      for the first power-up. If the Pico is on headers, leave it out too.
- [ ] No solder bridges, especially on 2.54 mm headers and any SOIC chips.
- [ ] Resistance, 12 V + to GND: above 1 kohm. Anything under 100 ohm is a
      short: find it before powering.
- [ ] Resistance, 3V3 (Pico pin 36) to GND and VSYS (pin 39) to GND: above
      100 ohm (capacitors charging make the reading creep up; that's fine).

## C3. First power, current-limited

Bench supply: 12.0 V, **current limit 100 mA**, chips out.

- [ ] Current with no Pico: under 15 mA. With the Pico fitted: under 40 mA.
      If the supply hits its limit, switch off and look for the short.
- [ ] Pico boards: the regulator output (U5 pin 3, or C82) reads 4.9-5.1 V.
- [ ] Pico boards: VSYS (Pico pin 39) reads 4.6-4.8 V (5 V minus the
      Schottky drop).
- [ ] Pico boards: 3V3 (Pico pin 36) reads 3.25-3.35 V.
- [ ] Reversed supply (optional, still current-limited): almost no current.
      The diodes block it. On the Pico boards, the output-bank LEDs may glow
      through the ULN2803A's diodes; that path isn't protected (see
      DESIGN.md section 2).

## C4. Firmware (Pico boards)

- [ ] Hold BOOTSEL, plug in USB: an `RPI-RP2` drive appears. Copy the
      board's `.uf2`. The Pico restarts.
- [ ] The PC sees a USB serial port with the board's name (IO16, TC4, ...).
- [ ] `V?` answers with the board name and firmware version.
- [ ] The Pico's LED blinks slowly (firmware running).
- [ ] Unplug USB, keep 12 V: the LED keeps blinking (it runs from 12 V
      alone).

Power off, fit the chips, and power up again (limit 300 mA).

## C5. RS485 (Pico boards)

Unpowered:
- [ ] TERM jumper fitted: A to B (J6 pins 1-2) reads about 120 ohm.
      Removed: several kohm or more.

Powered, nothing connected to J6/J7:

| Jumpers fitted | Expected A-B voltage (J6 pin 1 to pin 2) |
|---|---|
| None | About 0 V, floating |
| BIAS only | About 3.2 V |
| BIAS + TERM | About 0.44 V |
| BIAS + TERM, plus the far end terminated | About 0.24 V |

Talk to it:
- [ ] Wire the USB-RS485 adapter: A to pin 1, B to pin 2, GND to pin 3. Fit
      TERM at the board end of the cable. Fit BIAS on the board, unless the
      adapter has its own bias.
- [ ] Read the firmware version, at default address 1 and 19200 baud:

```python
import minimalmodbus
b = minimalmodbus.Instrument("COM7", 1)       # the adapter's COM port
b.serial.baudrate = 19200
print(hex(b.read_register(100, functioncode=4)))   # expect 0x200
```

- [ ] USB `M?` shows the good-frame counter rising and bad-CRC frames at 0.
- [ ] Change the address (`M 5` over USB), power-cycle, and confirm it
      answers at 5. Set it back if needed.
- [ ] Daisy-chain test (when you have two boards): two boards on one cable,
      each at its own address. TERM on the far board only, BIAS on one board.
      Both answer.

## C6. Bench soak

- [ ] One hour powered from 12 V, outputs cycling (from a script or by
      hand). The board, the 7805 and the ULN2803As are warm at most; nothing
      too hot to touch.
- [ ] Note the idle 12 V current in the board's test record.

## C7. After conformal coating

Once the coating has cured (see [DESIGN.md](DESIGN.md) section 9):

- [ ] Under a UV torch: coating covers both sides, with no bare patches
      between the pins of the chips and the regulator.
- [ ] The masked parts are clean: each connector plugs in with its usual
      force, the jumpers seat fully, and trimmers turn.
- [ ] Chips, jumpers and Pico refitted in their original places.
- [ ] Repeat C3: 12 V current and rails the same as before coating.
- [ ] Repeat a quick check of each channel (one input, one output, RS485).
