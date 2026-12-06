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
      the board itself). Bus-fed boards (no tabs): J6 pin 4 to pin 3.

## C2. Assembled, before any power

- [ ] Polarity:
  - diodes: band = square pad
  - LEDs: flat side and short lead = square pad
  - DIP sockets and chips: notch matches the silkscreen
  - resistor networks: dot (pin 1) = square pad
  - Pico: USB end towards the board edge
- [ ] Chips (ULN2803A, MCP23017, 74HC4051) and the RS485 module **out of their sockets**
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
- [ ] Power LED D90 (if fitted) lights on 12 V; on USB alone it stays dark.
- [ ] Bus-fed boards: 12 V into J6 pin 4 (GND on pin 3) reaches J7 pin 4,
      and V+ reads about 0.5 V below it (F80 + D80).
- [ ] Reversed supply (current-limited): almost no current, nothing
      lights. D80 blocks it for the whole board (step C7 repeats this with
      the board complete).

## C4. Firmware (Pico boards)

- [ ] Hold BOOTSEL, plug in USB: an `RPI-RP2` drive appears. Copy the
      board's `.uf2`. The Pico restarts.
- [ ] The PC sees a USB serial port with the board's name (IO16, TC4, ...).
- [ ] `V?` answers with the board name and firmware version.
- [ ] The Pico's LED blinks slowly (firmware running).
- [ ] Unplug USB, keep 12 V: the LED keeps blinking (it runs from 12 V
      alone).

Power off, fit the chips and the RS485 module, and power up again (limit 300 mA).

## C5. RS485 (Pico boards)

The TERM and BIAS jumpers are on the RS485 module, plugged into U4. Before
its first use, check a new module on its own: no bridges on U1 (SOIC-8) or
D1, and pins 5 (GND) and 8 (3V3) of the plug read open. Plug it in pin 1 to
pin 1: the module's notch (top right) must match the notch in the outline on
the main board. Turned round, it puts 3V3 on TX485 and GND on RX485. BIAS
shunts go along the rows (the two bars beside the header), not across.

Unpowered, module fitted:
- [ ] TERM is AC (R1 120 ohm in series with C2 100n), so an ohmmeter from
      A to B (J6 pins 1-2) starts low and climbs as C2 charges, TERM fitted
      or not. Check R1 across its own pads on the module: about 120 ohm.

Powered, nothing connected to J6/J7:

| Jumpers fitted | Expected A-B voltage (J6 pin 1 to pin 2) |
|---|---|
| None | About 0 V, floating |
| BIAS only | About 3.2 V |
| BIAS + TERM | The same, about 3.2 V (TERM is AC: no DC load) |
| BIAS on the bus with other boards and a PC adapter | 2-3 V, falling a little with each receiver on the bus |
| BIAS, shunts turned across the rows (wrong) | Negative: about -3 V (the bus reads 0 and nothing gets through) |

Talk to it:
- [ ] Wire the USB-RS485 adapter: A to pin 1, B to pin 2, GND to pin 3,
      nothing on pin 4 (+12 V on the 4-pin bus). Fit TERM at the board end
      of the cable and switch off the adapter's own 120 ohm if it has one.
      Fit BIAS on the board.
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
      hand). The board, U5 and the ULN2803As are warm at most; nothing
      too hot to touch.
- [ ] Note the idle 12 V current in the board's test record.

## C7. Protection (the N1-N4 cases)

These steps check the cases every board must survive (`BOARD_SERIES.md`
section 3b): **N1** board off with its connections live, **N2** 12 V
reversed, **N3** wires swapped within a connector, **N4** a driven wire
shorted to GND. The expected results are in [DESIGN.md](DESIGN.md) section
10 and in each board's README (**Protection**). Each board's `TESTING.md`
adds its own connections.

Rules for these steps:
- The bench supply's current limit stands in for the fuse: **500 mA**
  unless a step says otherwise. Hold a fault for **10 s at most**, then feel
  the board: nothing may be more than warm.
- **No laptop on USB during the N2 steps.** Its USB ground is part of the
  reversed-supply path (DESIGN.md section 10). Use the RS485 adapter or a
  second, battery-powered laptop to read the board afterwards.
- After every fault, put it right and check the board still works: `V?`
  answers, the rails of C3 are unchanged, and the channel involved reads
  normally.
- **Don't test a "known limit".** Those are the cases the README says
  damage a part (a shorted load on the output bank, 12 V on a signal pin,
  ...). They are written down so they can be avoided, not tried.

### 12 V input and 5 V supply

- [ ] **N2, the board alone:** swap the leads (J50 to +12 V, J5 to the
      supply's negative; on a bus-fed board J6 pin 3 to +12 V, pin 4 to the
      negative), limit 100 mA. Current under 1 mA; no LED lights.
      Put them right: the board starts normally.
- [ ] **USB only** (12 V off): the Pico runs and answers on USB; J5 to J50
      (bus-fed: J6 pin 4 to pin 3) reads about 0 V (D82 and D81 stop USB feeding the 12 V side); the
      output bank's V+ (pin 1) reads about 0 V, and every output stays off.
- [ ] **USB and 12 V together**, then each removed in turn: the Pico keeps
      running each time (it doesn't reset).
- [ ] (Optional) **N2 installed** (boards with 12 V tabs): two boards joined by an RS485 cable (pin
      3 = GND), nothing else connected to either. Board A on the supply
      normally; board B's J5 / J50 swapped onto the **same** supply. The
      reversed supply now flows from B's GND through the cable's GND wire
      to A's GND: the supply runs into its 500 mA limit. Hold 5 s. The XH
      cable and both boards stay cool; put B right, and both boards answer.
      (On a real system the 12 V fuse of board B blows here.)

### RS485 (Pico boards)

Two boards on the bus (or a board and the USB-RS485 adapter), the test
program polling the board under test once a second.

- [ ] **N1, this board off:** switch its 12 V off (and USB): the other
      board and the adapter keep working with no errors. With BIAS fitted on
      the board that is off, the bus loses its idle bias: move BIAS to a
      board that stays on (DESIGN.md section 10). Switch it on: it answers
      within a second.
- [ ] **N3, A and B swapped** at this board's J6: no answers from it, the
      rest of the bus keeps working; swap back: it answers again.
- [ ] **N4, A shorted to GND** (J6 pin 1 to pin 3) for 10 s: the bus stops;
      the module's transceiver stays cool. Remove the short: everything answers, and only
      the bad-CRC counters have moved. Repeat with B (pin 2 to pin 3).
- [ ] **12 V on A** (once per module design, on one board; not with a PC
      adapter on the bus): 14.6 V from a bench supply limited to 1 A onto
      J6 pin 1 (its negative to pin 3), while this board transmits
      continuously (poll it fast). Watch its 3V3 (Pico pin 36) with a meter:
      it must stay at 3.3 V. The THVD2410 current-limits and may cycle in
      thermal shutdown (warm, not too hot to touch). Remove the 12 V: the bus
      answers again. Repeat on B. If 3V3 rises, stop: the transceiver is
      feeding the bus into the Pico's 3V3, and the module needs a clamp.

### OUT-SINK bank (io16, tc4, ui2, bat1)

A 12 V lamp (or 100 ohm 2 W) as the load, wired normally between V+ (bank
pin 1) and OUT1.

- [ ] **N1:** board off (12 V and USB): the lamp is off.
- [ ] **N3, load wired from OUT1 to GND** instead of from V+: it never
      lights, output on or off; nothing gets warm. Rewire normally.
- [ ] **N3, two outputs swapped** in the ribbon / connector: the other
      lamp switches; nothing is harmed.
- [ ] **N4, the load's OUT1 wire shorted to GND** (the lamp now between V+
      and GND): the lamp lights whatever OUT1 does; the ULN2803A stays cool.
- [ ] Do **not** short OUTn to V+ or put 12 V on an output while it is on
      (the known limit: it burns the ULN2803A).

### IN bank (io16, tc4)

- [ ] **N1:** board off (12 V and USB unplugged), 12 V on all inputs at once
      (through one switch): each input draws about 1.5 mA (its 10k load), the
      Pico doesn't start (its LED stays dark, no USB port appears), and
      nothing gets warm. Power the board up with the inputs still at 12 V:
      it starts normally and reads them all on.
- [ ] **N4, an input wire shorted to GND:** reads off; nothing else changes.
- [ ] **N3, an input swapped with a GND pin** of J2: the input's feed is
      shorted. With the bench supply (limit 500 mA) as the feed, the supply
      runs into its limit; the board's GND pin and track stay cool. In use,
      the switch's own fuse blows.

## C8. After conformal coating

Once the coating has cured (see [DESIGN.md](DESIGN.md) section 9):

- [ ] Under a UV torch: coating covers both sides, with no bare patches
      between the pins of the chips and the regulator.
- [ ] The masked parts are clean: each connector plugs in with its usual
      force, the jumpers seat fully, and trimmers turn.
- [ ] Chips, jumpers and Pico refitted in their original places.
- [ ] Repeat C3: 12 V current and rails the same as before coating.
- [ ] Repeat a quick check of each channel (one input, one output, RS485).
