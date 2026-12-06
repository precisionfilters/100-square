# TC4 design

Four type-K thermocouple inputs, 8 sinking outputs and 8 voltage inputs around
a Raspberry Pi Pico, reachable over USB and RS485 (Modbus RTU). The I/O,
RS485 and power circuits are the series' shared ones
([../DESIGN.md](../DESIGN.md)); this file covers the thermocouples.

## Block diagram

```
 J11-J14 TC sockets ──> 10n ──> U11-U14 MAX31855K ──SPI0──> Pico GP2 SCK, GP0 SO
                                                            GP1, GP3, GP5, GP6 chip selects
 J2 IN1-8  ──> 8 x input conditioning ──> GP26, 22, 21, 20, 19, 18, 17, 16
 J1 OUT1-8 <── U2 ULN2803A <── GP15..GP8
 J6/J7 bus (1 A, 2 B, 3 GND) <── U4 RS485 module <── GP27 TX, GP28 RX, GP7 DE
 J6/J7 pin 4 (+12 V): J6 <──> J7 only, not used on this board
 J6/J7 pin 3 (bus GND): J6 <──> J7, board GND ── F81 PTC ── pin 3
 J5 12 V ──> D80 ──> V+ and D81 -> U5 R-78E -> D82 -> VSYS                   USB ──> Pico
 V+ ──> R90 2k2 ──> D90 PWR (optional)
```

## How a thermocouple works

A thermocouple is two different metals (type K: chromel and alumel) joined at
the tip. A temperature difference along the wires makes a small voltage, about
**41 uV per degree C** for type K (the Seebeck effect). The voltage depends
on the difference between the **hot junction** (the tip) and the **cold
junction**, where the thermocouple wires meet the copper of the board, at the
socket pins.

So two measurements are needed:
1. the tiny thermocouple voltage (microvolts), and
2. the temperature of the cold junction.

The **MAX31855K** does both. It amplifies and digitises the thermocouple
voltage (14 bits, 0.25 C steps), measures its own die temperature (12 bits,
0.0625 C) as the cold-junction temperature, adds the two, and sends the
result over SPI. It assumes the type-K curve is a straight line (41.276
uV/C), which the real curve isn't: on its own the chip reads 3 C low at
250 C, 6.5 C high at 700 C and 58 C high at -200 C.

**The firmware (2.2) linearises it.** From the chip's reading and its cold
junction it recovers the junction voltage, adds the cold junction's own
voltage from the NIST ITS-90 type K table, and inverts the NIST curve
(`tc_centi()` in `firmware/main.c`; good to 0.05 C against the table). What
is left is the chip's own +/-2 C (-200 to +700 C, +/-3 C to +1350 C), the
probe's tolerance (+/-2.2 C or 0.75 % for standard type K) and any
difference between the socket's and the chip's temperature.

### Layout choices that matter

- **Each chip sits on the underside, directly below its socket**, so the
  socket's solder joints (the real cold junction) and the chip's sensor are
  millimetres apart, joined by the same copper, and stay at the same
  temperature. Any difference between them appears directly as a reading
  error. It also frees the top of the board around the sockets.
  That's why each channel has its own converter, instead of one converter
  multiplexed across all four.
- **The thermocouple wires land straight on the board** in an Omega PCC-SMP
  socket (type-K alloy contacts). A thermocouple can't go through the 20-pin
  ribbon: every extra junction of different metals would add an uncompensated
  error.
- **10 nF across T+ and T-** (C51-C54), as the datasheet recommends, filters
  noise picked up by long probe leads.
- **Ungrounded probes only.** The MAX31855 biases T- internally and checks it
  for shorts. A probe whose junction touches a grounded pipe or engine block
  reads as a "short to GND" fault. Worse, T+ and T- go straight to the chip
  (limit 0.3 V outside its supply, no series resistor), so a ground offset
  between that metal and the board's GND (a few tenths of a volt under
  starter or alternator current) can damage it. Use insulated-junction
  probes.

### Fault detection

Every reading carries three fault flags from the chip, reported by the
firmware as:

| Code | Meaning |
|---|---|
| OC (1) | Open circuit: probe unplugged or broken |
| SCG (2) | Thermocouple shorted to ground |
| SCV (4) | Thermocouple shorted to the 3.3 V supply |
| ERR (8) | Firmware code: the chip didn't answer (all zeros or all ones on SPI) |

## SPI bus

All four converters share SCK (GP2) and SO (GP0, the Pico's MISO). Each has
its own chip select (GP1, GP3, GP5, GP6), held high when idle. The MAX31855 is
read-only (no MOSI). The firmware reads at 1 MHz (the chip allows 5 MHz); a
conversion takes about 100 ms, and a read returns the latest one.

## The rest of the board

| Block | Parts | Notes |
|---|---|---|
| Inputs 1-8 | R11-R18, D11-D18, C11-C18, R21-R28 10k to GND | Shared IN bank, [../DESIGN.md section 5](../DESIGN.md). R21-R28 load each input (1.2 mA at 12 V) so a leaky or floating wire reads low; no input LEDs |
| Outputs 1-8 | U2 ULN2803A | Shared OUT-SINK bank, [section 6](../DESIGN.md); no output LEDs (read back with `O?` / Modbus) |
| RS485 | U4 (socket for the RS485 module), J6, J7 (4-pin bus, pin 4 passed through only) | [section 4](../DESIGN.md); DE on the spare GP7, so all 8 inputs stay |
| Power LED | D90 3 mm, R90 2k2 from V+ (optional fit) | About 4.4 mA, on when 12 V reaches the board, not from USB alone |
| 5 V supply | D81, U5, C81, C82, D82 | [section 3](../DESIGN.md) |
| Decoupling | C61-C64 100n | One at each MAX31855 |

## 12 V current budget

| Load | Current |
|---|---|
| Output bank at its 1 A limit | 1.0 A |
| Pico, 4 x MAX31855 (1.5 mA each), RS485 (through U5), power LED (4.4 mA, if fitted) | 0.1 A |
| **Total** | **about 1.15 A, so a 2 A fuse** |

**Why the tabs stay.** The bus's pin 4 carries 3 A for a whole chain; tc4
may draw 1.15 A, so it keeps J5 / J50 and only passes pin 4 from J6 to J7.
Pin 3 (the bus GND) is passed through too and joins tc4's GND only through
F81 (MF-R040 PTC): the bank's return current takes the J50 wire (make it
the heavier, shorter one), and if J50 comes off, F81 trips instead of
loading the bus cable's 22 AWG GND wire.

## Firmware behaviour

- `T?` returns all four temperatures (or their fault codes); `J?` returns each
  chip's cold-junction temperature.
- Modbus input registers:
  - 1-4: temperatures in 0.1 C, signed; -32768 = fault
  - 5-8: fault codes
  - 9-12: cold junctions in 0.01 C
- Everything else (inputs, outputs, watchdog, RS485) is as on IO16.
