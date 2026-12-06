# IO16 design

16 sinking outputs and 7 voltage inputs around a Raspberry Pi Pico, reachable
over USB and RS485 (Modbus RTU). Most of the board is built from the series'
shared circuits; this file says which, and covers what is specific to IO16.
Shared theory: [../DESIGN.md](../DESIGN.md).

## Block diagram

```
            J2 IN1-7 ──> 7 x input conditioning ──> Pico GP26,22,21,20,19,18,17
                                                     │
 J1 OUT1-8  <── U2 ULN2803A <── GP15..GP8 ───────────┤
 J3 OUT9-16 <── U3 ULN2803A <── GP0..GP7  ───────────┤
                                                     │
 J6/J7 bus (1 A, 2 B, 3 GND) <── U4 RS485 module <── GP27 TX, GP28 RX, GP16 DE
 J6/J7 pin 4 (+12 V): J6 <──> J7 only, not used on this board
 J6/J7 pin 3 (bus GND): J6 <──> J7, board GND ── F81 PTC ── pin 3
 J5 12 V ──> D80 ──> V+ (bank pins 1,3) and D81 -> U5 R-78E -> D82 -> VSYS        USB ──> Pico
 V+ ──> R90 2k2 ──> D90 PWR (optional)
```

## Circuits

| Block | Parts | How it works |
|---|---|---|
| Inputs 1-7 | R11-R17 47k, D11-D17 3V3 Zener, C11-C17 100n, R21-R27 10k to GND | Shared IN bank, [DESIGN.md section 5](../DESIGN.md). On at about 3.9 V, 24 V tolerant. R21-R27 load each input (1.2 mA at 12 V, 2.4 mA at 24 V) so a leaky or floating wire reads low. No input LEDs: the state is read over USB (`I?`) or Modbus |
| Outputs 1-8 | U2 ULN2803A | Shared OUT-SINK bank, [section 6](../DESIGN.md). Up to about 300 mA per channel from 3.3 V drive; about 1 A per bank. No output LEDs: read back with `O?` / Modbus, or a meter on the header pin |
| Outputs 9-16 | U3 ULN2803A | Same as outputs 1-8 |
| RS485 | U4 (socket for the RS485 module), J6, J7 (4-pin bus, pin 4 passed through) | Shared, [section 4](../DESIGN.md) |
| Power LED | D90 3 mm, R90 2k2 from V+ (optional fit) | About 4.4 mA, on when 12 V reaches the board, not from USB alone |
| 5 V supply | D81, U5 R-78E5.0-0.5, C81, C82, D82 | Shared, [section 3](../DESIGN.md) |

### Why IN8 is gone

The RS485 transceiver needs a direction pin and GP16 was the last free one, so v2 traded
input 8 for RS485. J2 pin 19 is left unconnected rather than grounded: a
sensor wired to "IN8" by mistake sees an open circuit instead of a short.

### Channel order and pins

The output channels run in order down each header because the ULN2803A is
rotated so each channel's input and output pins share a row. Firmware maps:

| Channel | Pico GPIO | Driver |
|---|---|---|
| OUT1-OUT8 | GP15, GP14 ... GP8 | U2 |
| OUT9-OUT16 | GP0, GP1 ... GP7 | U3 |
| IN1-IN7 | GP26, GP22, GP21, GP20, GP19, GP18, GP17 | - |
| RS485 | GP27 TX, GP28 RX, GP16 DE | U4 |

## 12 V current budget

| Load | Current |
|---|---|
| Two output banks at their 1 A limit | 2.0 A |
| Pico + RS485 (through U5), power LED (4.4 mA, if fitted) | 0.06-0.1 A |
| **Total** | **about 2.2 A, so a 4 A fuse** (1.5 x, the series rule) |

The board copper carries V+ on 1 mm tracks plus a solid ground pour on both
layers; the bank current really flows in the ribbon wires.

**Why the tabs stay.** The bus connector's pin 4 can carry 3 A for a whole
chain; io16 alone may draw 2.2 A, so it keeps J5 / J50 and only passes pin 4
from J6 to J7 (`BUS_POWER = "thru"` in `../lib/pico_rs485_block.py`). Its
GND is still joined to the bus's pin 3, so make the J50 wire the heavier,
shorter one: the bank return current then mostly stays off the bus cable's
22 AWG GND wire.

## Firmware behaviour

- **Inputs** are sampled every 1 ms and debounced (20 ms default, `D`
  command / holding register 2). Changes are pushed over USB as `I hh`.
- **Outputs** follow `O`/`S` (USB) or coils / holding register 0 (Modbus).
  The comms watchdog (`W`, holding register 1) turns them all off if the PC
  or master goes quiet.
- **Modbus map:** coils 0-15 = OUT1-16, discrete inputs 0-6 = IN1-7, input
  register 0 = inputs as bits, plus the shared registers at 100+. The full
  table is in the [README](README.md).
