# 100-square TC4 (Raspberry Pi Pico + 4 thermocouples, RS485)

The IO16 board with its second output bank swapped for four type-K
thermocouple inputs: 8 inputs (5-24 V), 8 sinking outputs (ULN2803A) and 4
thermocouples (MAX31855K), controlled over USB or over an RS485 bus (Modbus
RTU). 99.5 x 99.5 mm series board - see `../BOARD_SERIES.md`. Runs from the
12 V input on its own, or from USB; the Pico appears as a plain USB serial
port.

v2 (RS485) replaced v1's two analog inputs: GP27/GP28 now carry the RS485
data and the spare GP7 switches the transceiver's direction. The RS485 and
5 V section is the same as on the IO16 board (`../lib/pico_rs485_block.py`).

## Files

| File | What |
|---|---|
| `tc4_gerbers.zip` | Upload to JLCPCB / PCBWay (2 layers, 100 x 100 mm tier; includes the bottom paste layer for the SOIC-8s) |
| `tc4.kicad_pcb` | Board, opens in KiCad 10 |
| `tc4_schematic.pdf`, `tc4.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` (so it always matches the PCB) |
| `DESIGN.md` | How each circuit works and why the values are what they are |
| `TESTING.md` | Power-up and test procedure, with expected readings |
| `build_tc4.py`, `silk_tc4.py` | Regenerate the board with KiCad's Python |
| `bom_tc4.csv` | Parts list |
| `firmware/` | Pico firmware in C (Pico SDK) - builds `tc4.uf2`; also uses `../lib/firmware/` (Modbus) |
| `tc4.py` | PC-side Python module for the USB port (`pip install pyserial`) |
| `../lib/rv_series.pretty` | Thermocouple socket footprint (+ `make_pcc_smp_footprint.py`) |

## Thermocouples

- **Sockets:** Omega PCC-SMP-K miniature sockets, "+" marked: TC1 on the left
  edge below the OUT header, TC2-TC4 on the bottom edge (left to right). Four
  don't fit on one edge with room around each plug. Fit the mounting bracket
  that comes with each socket. Probes need a miniature (SMP) type-K plug.
- **Converter:** one MAX31855K per channel, **on the underside of the board,
  directly below its socket**, so the socket's solder joints (the cold
  junction) and the chip's own temperature sensor stay at the same
  temperature. Range -200 to +1350 C, 0.25 C steps. The firmware corrects
  the chip's straight-line type K approximation with the NIST curve, so it
  reads to about +/-2 C (-200 to +700 C) plus the probe's own tolerance.
- **Use ungrounded (insulated-junction) probes only.** The thermocouple
  pins go straight to the MAX31855 (limit 0.3 V outside its supply). A
  grounded probe on an engine block or pipe ties T- to that metal, and a few
  tenths of a volt of ground offset (starter or alternator current) is
  enough to damage the chip. A probe that only touches ground by accident
  reads as a short-to-GND fault.
- **SPI:** SPI0 - SCK GP2, SO GP0, chip selects GP1 (TC1), GP3 (TC2), GP5
  (TC3), GP6 (TC4). GP4 is spare.
- The MAX31855K is surface-mount only (SOIC-8, 1.27 mm pitch; extended
  hand-solder pads, BOARD_SERIES.md section 3a) and sits on the
  **bottom** of the board: solder the four chips first, with the board upside
  down (tack one corner, then drag-solder the rest with flux), then fit the
  through-hole parts and sockets on top. They're the only bottom-side parts.

## Using it from Python

```python
from tc4 import IoBoard

with IoBoard() as board:
    board.out[1] = True
    print(board.temps)          # [23.25, 24.0, None, 81.5]  (None = fault)
    print(board.tc_faults)      # [None, None, 'OC', None]
    print(board.cold_junction)  # each MAX31855's own temperature
    board.set_modbus(5)         # this board answers at Modbus address 5
```

## RS485 / Modbus RTU

Default **address 1, 19200 baud, 8N1**, changed from USB (`M 5 9600`) or over
Modbus (holding registers 100/101) and kept in flash. Wiring, and the
termination and bias jumpers on the RS485 module in U4, are exactly as on the
IO16 board - see `../io16/README.md`.

| Table | Address | What |
|---|---|---|
| Coils (01, 05, 15) | 0-7 | OUT1-OUT8 |
| Discrete inputs (02) | 0-7 | IN1-IN8 (debounced) |
| Input registers (04) | 0 | IN1-8 as bits |
| | 1-4 | TC1-TC4 in 0.1 deg C, signed (-32768 = fault) |
| | 5-8 | TC1-TC4 fault: 0 OK, 1 open, 2 short to GND, 4 short to VCC, 8 no reply |
| | 9-12 | cold junction of TC1-TC4 in 0.01 deg C, signed |
| Holding registers (03, 06, 16) | 0 | OUT1-8 as bits |
| | 1 | comms watchdog, 0.1 s steps (0 = off) |
| | 2 | input debounce, ms |
| | 100 / 101 | Modbus address / baud / 100 (saved) |
| Input registers | 100 / 101 / 102 | firmware version / good frames / bad-CRC frames |
| | 103 | board type (2 = tc4) |

For example, with `pip install minimalmodbus` and a USB-RS485 adapter:

```python
import minimalmodbus
b = minimalmodbus.Instrument("COM7", 1)
temps = [t / 10 for t in b.read_registers(1, 4, functioncode=4)]   # TC1-4, deg C
```

## Serial protocol

As the IO16 board (`../io16/README.md`, including `M` for the Modbus
settings), except outputs are 8 bits and there are 8 inputs, plus:

| Send | Reply | Meaning |
|---|---|---|
| `O 05` | `OK` | set the 8 outputs (here OUT1 + OUT3) |
| `T?` | `T 23.25 24.00 OC 81.50` | thermocouples TC1-TC4 in deg C, or a fault: `OC` open, `SCG` shorted to GND, `SCV` shorted to VCC, `ERR` no reply |
| `J?` | `J 24.06 24.12 24.00 24.19` | cold-junction (chip) temperature of each converter |
| `V?` | `tc4 2.2` | firmware version |

## Wiring and power

- J1 = OUT1-8 (left edge), J2 = IN1-8 (right edge): same series pinout as
  the IO16 board. J6/J7 = bus (right edge, below J2): 1 = A, 2 = B,
  3 = GND, 4 = +12 V, daisy-chained.
- **Outputs:** up to about 300 mA per channel (ULN2803A driven from 3.3 V
  logic) and about 1 A for the whole bank.
- **12 V current: 1.15 A max, fuse at 2 A** (the output bank at 1 A, and up
  to 0.1 A for the Pico, converters, RS485 and the power LED). D80 blocks a
  reversed supply for the whole board, output bank included.
- J6 / J7 are the series' 4-pin JST-XH bus connectors, wired straight
  through: 1 = A, 2 = B, 3 = GND, 4 = +12 V. This board draws too much for
  the bus's 3 A (1.15 A max), so it keeps its 12 V tabs and **pin 4 is only
  passed from J6 to J7** for the bus-fed boards further on (level16, fresh2,
  ac2, dc3, ohm1, tach2); nothing on this board uses it.
- Make the **J50 GND wire the heavier, shorter one**, so the output bank's
  return current has a good path: 16 AWG or heavier, to the same ground
  point as the bus feed's GND. Bus pin 3 is passed straight from J6 to J7
  and joins this board's GND only through **F81** (MF-R040 PTC), so little
  load current takes the bus cable's GND; if J50 comes off, F81 trips and
  the board stops instead of running its load current over the 22 AWG
  wire. The RS485 reference needs no current, so the bus keeps working.
- **Bus cable:** XHP-4 housings, SXH-001T-P0.6 crimps, 2-pair 22 AWG
  stranded, **A twisted with B** and **+12 V twisted with GND**. Don't use
  solid Cat5: it crimps poorly. A shield is optional; connect it at one end
  only. The chain's 12 V is fused once where the bus cable starts (3 A).
- Unplugging this board's bus cable cuts RS485 (and the 12 V for bus-fed
  boards) to every board beyond it.
- A mis-crimp that puts 12 V on A or B stops the bus while it lasts; the
  RS485 module v2 (THVD2410) is not harmed.
- **Inputs:** R21-R28 (10k) load each input to GND, a defined low for a
  leaky or floating wire (1.2 mA at 12 V, 2.4 mA at 24 V).
- **No input or output LEDs:** read the states over USB (`I?`, `O?`) or
  Modbus, or put a meter on the header pin. Relay4 boards on the outputs
  show their relays' state with their own LEDs.
- **Power LED:** D90 (silk "PWR", 3 mm, optional fit) with R90 2k2 from V+,
  about 4.4 mA: on when 12 V reaches the board, not from USB alone.
- Resistor math for the input threshold, the input load, the power LED and
  the RS485 bias is on the back of the board (same as the IO16 board).

Not yet built or tested. The firmware's thermocouple decoding, Modbus
handling and PIO serial timing are tested on a PC (simulated hardware), not on
a real Pico.

## Cost (estimate)

Rough parts cost for one board: typical single-quantity distributor prices (2026-12), from memory rather than live quotes, so allow 10-20 %. The whole series is in [../README.md](../README.md#cost-estimates).

| Part group | Approx. |
|---|---|
| Series core: Pico, RS485 (module + socket, 4-pin JST-XH), 5 V module, 12 V tabs and diodes, inline fuse | $16 |
| ULN2803A + socket | $1.30 |
| 4 x MAX31855KASA+ | $26 |
| 4 x Omega PCC-SMP-K sockets | $40 |
| 2 x 20-pin box headers | $1.20 |
| 1 optional LED (power), 17 resistors, 8 zeners, 18 capacitors | $3.50 |
| PCB (5 for $30) | $6 |
| **Board** | **about $94** |

**Off board:** Type-K probes with miniature plugs, about $10-15 each (up to 4). The thermocouple chips and sockets are two-thirds of the board.

## Protection

The 12 V input, RS485, USB, the OUT-SINK bank (J1) and the IN bank (J2) are the series' shared circuits; their results are in [../DESIGN.md section 10](../DESIGN.md#10-protection-of-the-shared-circuits). The cases (N1 board off with its connections live, N2 12 V reversed, N3 wires swapped within a connector, N4 a driven wire shorted to GND) are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1 OUT1-8 | ULN2803A, flyback diodes to V+ | N1-N4: nothing is harmed. **Known limit:** a shorted load, or 12 V on an output while it is on, burns the ULN2803A |
| J2 IN1-8 | 47k, 3V3 Zener, 100n | N1: 0.3 mA per input into the dead rail (plus 1.2 mA in the 10k load). N2: a reversed 14.6 V on an input passes about 1.5 mA through the 10k load, harmless. N3 / N4: wrong reading only |
| J11-J14 TC1-4 | 10n across the pair only; the MAX31855K reports open / short faults | N1: a thermocouple is a millivolt source, harmless. N2 with insulated probes: harmless. N3, T+ / T- swapped: reads wrong (backwards from the cold junction). N4, a lead touching ground: SCG fault, no reading. **Known limit:** a grounded-junction probe, or a lead on grounded metal with a ground offset over 0.3 V (or N2 installed: 14.6 V), damages the MAX31855. Use insulated-junction probes |
| J6 / J7 +12 V (pin 4) and GND (pin 3) | Pin 4 passed J6 -> J7 only, not connected on this board; pin 3 passed J6 -> J7, joined to this board's GND through F81 (MF-R040 PTC) | N1, N2, N4: nothing on this board. J50 off: F81 trips, the board stops, the bus keeps working. N3, a bus cable with pins 3 and 4 swapped: the chain's 12 V lands on pin 3, and F81 (to this board's GND, which J50 ties to the supply negative) trips; a hard short can blow the chain's 3 A fuse as well. Nothing else is harmed (`../DESIGN.md` section 10). The bus's 12 V is fused once at the cable's start (3 A); each bus-fed board has its own PTC and D80 |
| J6 / J7 A, B, GND | RS485 module v2 (THVD2410, SM24CANB, AC termination) | As the series (DESIGN.md section 10). A mis-crimped cable that puts 12 V on A or B stops the bus while it lasts and harms nothing (module v2 only) |
