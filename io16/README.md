# 100-square IO16 (Raspberry Pi Pico, 16 out / 7 in, RS485)

7 inputs (5-24 V) and 16 sinking outputs (2x ULN2803A), controlled over USB
or over an RS485 bus (Modbus RTU). Runs from the 12 V input on its own, or
from USB. The Pico appears as a plain USB serial port; no driver needed on
Windows.

v2 (RS485) replaced v1's two analog inputs and IN8: GP27/GP28 now carry the
RS485 data and GP16 switches the transceiver's direction.

## Files

| File | What |
|---|---|
| `io16_gerbers.zip` | Upload to JLCPCB / PCBWay (99.5 x 99.5 mm, 2 layers) |
| `io16.kicad_pcb` | Board, opens in KiCad 10 |
| `io16_schematic.pdf`, `io16.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` (so it always matches the PCB) |
| `DESIGN.md` | How each circuit works and why the values are what they are |
| `TESTING.md` | Power-up and test procedure, with expected readings |
| `build_io16.py`, `silk_io16.py` | Regenerate the board with KiCad's Python |
| `../lib/pico_rs485_block.py`, `../lib/pico_rs485_silk.py` | RS485 + 5 V section, shared with tc4 |
| `bom_io16.csv` | Parts list |
| `firmware/` | Pico firmware in C (Pico SDK); also uses `../lib/firmware/` (Modbus) |
| `io16.py` | PC-side Python module for the USB port (`pip install pyserial`) |

## Building the firmware

Easiest: install VS Code and the **Raspberry Pi Pico** extension, which
installs the Pico SDK, compiler, CMake and Ninja. Then open `firmware/` with
"Import Project", build, and you get `io16.uf2`. The build pulls the
shared Modbus code from `../lib/firmware/`, so keep the folder layout.

From a command line with the SDK already installed:

    cd firmware
    cmake -B build -G Ninja -DPICO_SDK_PATH=C:/path/to/pico-sdk
    cmake --build build

Use `-DPICO_BOARD=pico_w` for a Pico W.

To flash: hold BOOTSEL on the Pico, plug it in, and copy `io16.uf2` to the
`RPI-RP2` drive that appears. The Pico reboots running the firmware.

## Using it from Python (USB)

```python
from io16 import IoBoard

with IoBoard() as board:       # finds the COM port by itself
    board.out[1] = True        # OUT1 on
    if board.inp[2]:           # IN2 high?
        board.out[12] = True
    board.set_modbus(5)        # this board answers at Modbus address 5
```

`python io16.py` runs a quick self-test: walks the outputs and prints input changes.

## RS485 / Modbus RTU

Default **address 1, 19200 baud, 8N1**. Change both from USB (`M 5 9600`) or
over Modbus (holding registers 100/101); they are kept in flash.

| Table | Address | What |
|---|---|---|
| Coils (01, 05, 15) | 0-15 | OUT1-OUT16 |
| Discrete inputs (02) | 0-6 | IN1-IN7 (debounced) |
| Input register (04) | 0 | IN1-7 as bits |
| Holding registers (03, 06, 16) | 0 | OUT1-16 as bits |
| | 1 | comms watchdog, 0.1 s steps (0 = off): outputs off if no USB or Modbus request for that long |
| | 2 | input debounce, ms |
| | 100 | Modbus address 1-247 (saved) |
| | 101 | baud / 100: 12, 24, 48, 96, 192, 384, 576, 1152 (saved; used after the reply) |
| Input registers | 100 | firmware version (0x0201) |
| | 101, 102 | frames received for this board / frames with a bad CRC |
| | 103 | board type (1 = io16) |

Broadcast (address 0) writes are carried out without a reply. Bad requests
get the usual exception replies (01 function, 02 address, 03 value).

From a PC with a USB-RS485 adapter, e.g. with `pip install minimalmodbus`:

```python
import minimalmodbus
b = minimalmodbus.Instrument("COM7", 1)      # adapter port, board address
b.serial.baudrate = 19200
b.write_bit(0, 1, functioncode=5)            # OUT1 on
print(b.read_bits(0, 7, functioncode=2))     # IN1-7
```

**Wiring the bus:** J6 and J7 are the same bus (straight through, 4-pin
JST-XH), so boards daisy-chain: 1 = A, 2 = B, 3 = GND, 4 = +12 V (passed
through only; see "Wiring and power"). Use twisted pair for A/B, and run the
GND wire too. The transceiver and the TERM and BIAS jumpers are on the RS485
module plugged into U4 (`../rs485mod/`). Fit the **TERM** jumper (120 R
across A-B) only on the modules of the two boards at the physical ends of
the cable. Fit both **BIAS** jumpers (2k7 pull-up on A, pull-down on B,
along the header's rows) on one module per bus, on a board that is on
whenever the bus is used: it holds the idle bus at 2-3 V across A-B, so
noise between frames can't read as data. Switch off a PC adapter's own
termination.

## USB serial protocol (any language or a terminal)

Text lines, hex values, bit 0 = channel 1.

| Send | Reply | Meaning |
|---|---|---|
| `O 0005` | `OK` | set all 16 outputs (here OUT1 + OUT3) |
| `O?` | `O 0005` | read back outputs |
| `S 12 1` | `OK` | set one output (1-16) |
| `I?` | `I 3A` | read inputs IN1-7 (debounced) |
| `W 2000` | `OK` | outputs off if no command (USB or Modbus) for 2 s (0 = off, default) |
| `D 20` | `OK` | input debounce, ms (default 20) |
| `E 0` / `E 1` | `OK` | input-change events off/on (default on) |
| `M 5` / `M 5 9600` | `OK` | Modbus address (and baud), saved in flash |
| `M?` | `M 5 9600 120 0` | address, baud, good frames, bad-CRC frames |
| `P` | `OK` | ping (feeds the watchdog) |
| `V?` | `io16 2.1` | firmware version |

Sent by the board on its own: `I hh` when inputs change, `! WATCHDOG` when the
watchdog switched the outputs off.

## Changing resistors for your setup

The same notes are printed on the back of the board.

**Digital input threshold** (per channel, R11-R17, fitted 47k). The series
resistor and the Pico's internal pull-down (about 50-80k) form a divider, and
the Pico reads high above about 2.0 V at its pin:

    Von ~ 2.0 V x (R + 50k) / 50k

| R11-R17 | Input reads ON above about |
|---|---|
| 10k | 2.4 V (more current into the Pico when the board is off) |
| 47k (fitted) | 3.9 V |
| 100k | 6 V |
| 200k | 10 V |

Because the pull-down varies from chip to chip, treat these as approximate;
real thresholds run a little lower (up to ~25 % at high R values). A higher
threshold rejects noise and leakage on long 12 V runs; 100k (about 6 V) is a
good choice for 12 V switches.

**Input load** (R21-R27, fitted 10k from each input to GND): a defined low
for a leaky or floating wire, 1.2 mA at 12 V, 2.4 mA at 24 V (I = V / R).
There are no input or output LEDs: read the states over USB (`I?`, `O?`) or
Modbus, or put a meter on the header pin. Relay4 boards on the outputs show
their relays' state with their own LEDs.

**Power LED:** R90 = (12 V - 0.4 V - 2 V) / 4.4 mA = 2k2 (D90, silk "PWR",
optional fit; on when 12 V reaches the board, not from USB alone).

## Wiring and power

Every bank uses the same 20-pin (2x10, 2.54 mm) shrouded box header and the
same pinout - the series standard in `../BOARD_SERIES.md` - so one ribbon-cable
layout fits all of them. Pins 1 and 3 are bank V+ and are never ground, so a
ribbon plugged into the wrong bank can't short the load supply:

| Pins | Output banks (J1, J3) | Input bank (J2) |
|---|---|---|
| 1, 3 | V+ | not connected |
| 5, 7, 9 ... 17 | channel 1-7 | IN1-IN7 |
| 19 | channel 8 | not connected (was IN8) |
| all even pins | GND | GND |

**J5 +12 V / J50 GND** (6.35 mm tabs, top left - the series-standard spot):
+12 V goes through D80 (1N5822, reverse-polarity protection) and feeds both output banks' V+ (same as pins 1/3 of J1 and J3) and, through
D81 (1N4001) and U5 (R-78E5.0-0.5 switching regulator), the Pico (D82 1N5819 into VSYS). The board
runs from 12 V alone; USB can be plugged in at the same time.

**12 V current: 2.2 A max, fuse at 4 A** (1.5 x 2.2 A, the series rule) (two
output banks at 1 A each, and up to 0.1 A for the Pico, RS485 and the power
LED).
D80 blocks a reversed supply for the whole board, output banks included
(see Protection).

- J6 / J7 are the series' 4-pin JST-XH bus connectors, wired straight
  through: 1 = A, 2 = B, 3 = GND, 4 = +12 V. This board draws too much for
  the bus's 3 A (2.2 A max), so it keeps its 12 V tabs and **pin 4 is only
  passed from J6 to J7** for the bus-fed boards further on (level16, fresh2,
  ac2, dc3, ohm1, tach2); nothing on this board uses it.
- Make the **J50 GND wire the heavier, shorter one**, so the output banks'
  return current has a good path: 16 AWG or heavier, to the same ground
  point as the bus feed's GND. Bus pin 3 is passed straight from J6 to J7
  and joins this board's GND only through **F81** (MF-R040 PTC), so little
  load current takes the bus cable's GND; if J50 comes off, the board's return
  current goes over the bus cable's GND through F81 instead: above about
  0.8 A (MF-R040's trip) F81 trips and the board stops; below that the
  board keeps running and nothing shows it (no harm: the 22 AWG wire
  carries that), so check J50 when wiring up. The RS485 reference needs no current, so the bus keeps working.
- **Bus cable:** XHP-4 housings, SXH-001T-P0.6 crimps, 2-pair 22 AWG
  stranded, **A twisted with B** and **+12 V twisted with GND**. Don't use
  solid Cat5: it crimps poorly. A shield is optional; connect it at one end
  only. The chain's 12 V is fused once where the bus cable starts (3 A).
- Unplugging this board's bus cable cuts RS485 (and the 12 V for bus-fed
  boards) to every board beyond it.
- A mis-crimp that puts 12 V on A or B stops the bus while it lasts; the
  RS485 module v2 (THVD2410) is not harmed.

On a ribbon cable every signal wire sits next to a ground wire. J1 = OUT1-8
(left edge), J3 = OUT9-16 (bottom edge), J2 = IN1-7 (right edge), J6/J7 =
bus, RS485 + passed-through 12 V (right edge, below J2). The ground row is always the one along the board
edge; pin 1 is marked.

- **Outputs:** the load goes between V+ and OUTn. V+ is your load supply
  (also feeds the ULN2803As' flyback diodes); load supply
  negative to GND. Each output header carries V+ on two pins and GND on ten.
  Up to about 300 mA per output (the ULN2803A driven from the Pico's 3.3 V
  logic doesn't saturate reliably above that), and keep each bank of 8 to
  about 1 A total
  (ULN2803A heat, and ribbon-cable wires are only good for about 1 A each).
- **Inputs:** INn reads on above about 3.9 V, up to 24 V. Input ground = GND.
- Board GND is the PC's USB ground and the RS485 GND; nothing is isolated.

Not yet built or tested. The firmware's Modbus handling and its PIO serial
timing are tested on a PC (simulated hardware), not on a real Pico.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core: Pico, RS485 (module + socket, 4-pin JST-XH), 5 V module, 12 V tabs and diodes, inline fuse | $16 |
| 2 x ULN2803A + sockets | $2.60 |
| 3 x 20-pin box headers | $1.80 |
| 1 optional LED (power), 15 resistors, 7 zeners, 9 capacitors | $4 |
| PCB (5 for $30) | $6 |
| **Board** | **about $31** |

**Off board:** Ribbon cables for the banks, about $3 each.

## Protection

The 12 V input, RS485, USB, the OUT-SINK banks (J1, J3) and the IN bank (J2) are the series' shared circuits; their results are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits). The cases (N1 board off with its connections live, N2 12 V reversed, N3 wires swapped within a connector, N4 a driven wire shorted to GND) are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 / J3 OUT1-16 | ULN2803A, flyback diodes to V+; V+ pins behind D80 | N1-N4: nothing is harmed. **Known limit:** a shorted load, or 12 V on an output while it is on, burns the ULN2803A |
| J2 IN1-7 | 47k, 3V3 Zener, 100n | N1: 0.3 mA per input into the dead rail (plus 1.2 mA in the 10k load). N2: a reversed 14.6 V on an input passes about 1.5 mA through the 10k load, harmless. N3 / N4: wrong reading only |
| J2 pins 1, 3, 19 | not connected | anything |
| J6 / J7 +12 V (pin 4) and GND (pin 3) | Pin 4 passed J6 -> J7 only, not connected on this board; pin 3 passed J6 -> J7, joined to this board's GND through F81 (MF-R040 PTC) | N1, N2, N4: nothing on this board. J50 off: the board's return current goes through F81 and the bus GND; above about 0.8 A F81 trips and the board stops, below that it keeps running unnoticed (no harm). The bus keeps working either way. N3, a bus cable with pins 3 and 4 swapped: the chain's 12 V lands on pin 3, and F81 (to this board's GND, which J50 ties to the supply negative) trips; a hard short can blow the chain's 3 A fuse as well. Nothing else is harmed (`../DESIGN.md` section 10). The bus's 12 V is fused once at the cable's start (3 A); each bus-fed board has its own PTC and D80 |
| J6 / J7 A, B, GND | RS485 module v2 (THVD2410, SM24CANB, AC termination) | As the series (DESIGN.md section 10). A mis-crimped cable that puts 12 V on A or B stops the bus while it lasts and harms nothing (module v2 only) |
