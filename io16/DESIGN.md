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
 J6/J7 RS485 <── U4 RS485 module <── GP27 TX, GP28 RX, GP16 DE
 J5 12 V ──> D80 ──> V+ (bank pins 1,3) and D81 -> U5 R-78E -> D82 -> VSYS        USB ──> Pico
```

## Circuits

| Block | Parts | How it works |
|---|---|---|
| Inputs 1-7 | R11-R17 47k, D11-D17 3V3 Zener, C11-C17 100n, R21-R27 2k2 + D21-D27 LED | Shared IN bank, [DESIGN.md section 5](../DESIGN.md). On at about 3.9 V, 24 V tolerant, LED lit by the input itself |
| Outputs 1-8 | U2 ULN2803A, R1-R8 2k2 + D1-D8 LED | Shared OUT-SINK bank, [section 6](../DESIGN.md). Up to about 300 mA per channel from 3.3 V drive; about 1 A per bank |
| Outputs 9-16 | U3 ULN2803A, R31-R38 2k2 + D31-D38 LED | Same as outputs 1-8 |
| RS485 | U4 (socket for the RS485 module), J6, J7 | Shared, [section 4](../DESIGN.md) |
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
| 16 output LEDs at 4.5 mA (only while their output is on) | 0.07 A |
| Pico + RS485 (through U5) | 0.06-0.1 A |
| **Total** | **about 2.2 A, so a 4 A fuse** (1.5 x, the series rule) |

The board copper carries V+ on 1 mm tracks plus a solid ground pour on both
layers; the bank current really flows in the ribbon wires.

## Firmware behaviour

- **Inputs** are sampled every 1 ms and debounced (20 ms default, `D`
  command / holding register 2). Changes are pushed over USB as `I hh`.
- **Outputs** follow `O`/`S` (USB) or coils / holding register 0 (Modbus).
  The comms watchdog (`W`, holding register 1) turns them all off if the PC
  or master goes quiet.
- **Modbus map:** coils 0-15 = OUT1-16, discrete inputs 0-6 = IN1-7, input
  register 0 = inputs as bits, plus the shared registers at 100+. The full
  table is in the [README](README.md).
