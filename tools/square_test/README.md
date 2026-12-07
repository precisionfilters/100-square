# square_test

Desktop tester for the boards of the 100-square series (io16, tc4, ui2,
bat1, ac2, dc3, fresh2, level16) over **Modbus RTU** with a USB-to-RS485 adapter. Written in Rust
with egui (eframe). The register maps it uses are the contract in
[`lib/firmware/REGISTERS.md`](../../lib/firmware/REGISTERS.md); change the
firmware, that file and this program together.

## Build and run

Needs Rust 1.88 or newer (built with 1.98) and cargo.

```
cd tools/square_test
cargo build --release
target/release/square_test.exe          # Windows (no console window)
cargo run --release                     # or build + run in one go
cargo test                              # unit + integration tests, no hardware
cargo clippy --all-targets
```

No hardware at hand? Run simulated boards on this PC and connect the program to
them over TCP:

```
cargo run --example sim_bus                       # 127.0.0.1:5020: io16 1, tc4 2, ui2 3, bat1 5, ac2 6, dc3 7, fresh2 11, level16 12
cargo run --example sim_bus -- 5021 1:io16,7:bat1 # own port and boards
```

then pick **TCP**, enter `127.0.0.1:5020`, **Connect**, **Scan**. The TCP link
carries the same raw RTU bytes (address, PDU, CRC) as the serial line; it is
not Modbus/TCP. The simulated boards hold still: their readings follow
settings and commands but not time. The simulated fresh2, for example, has
fixed sensors (about 90 mm of water over sensor 1 and 30 mm over sensor 2,
pitch +1.52 deg, roll -0.38 deg), never moves, its pump is off and its LEDs
never time out; depth, volume, the status bits and the panel follow the
settings, and the tilt-zero, tank-zero and defaults commands work.

## Wiring the USB-RS485 adapter

Each Pico board has two RS485 connectors, **J6 and J7** (JST XH, 3 pin, right
edge), wired straight through so boards daisy-chain:

| JST pin | Signal | Adapter terminal |
|---|---|---|
| 1 | A (non-inverting, "D+") | A / D+ / 485+ |
| 2 | B (inverting, "D-") | B / D- / 485- |
| 3 | GND | GND (always connect it) |

- Use twisted pair for A/B. If nothing answers at all, swap A and B: adapter
  makers do not agree on the names.
- **TERM** jumper (120 R across A-B, on each board's RS485 module): fit it only on the two boards at the
  physical ends of the cable. For a short bench cable with one board, one
  terminated end is enough.
- **BIAS** jumpers (2k7 A to 3.3 V, B to GND, on the RS485 module; shunts along the rows): fit both on exactly one board (one that stays on), and switch off the adapter's own 120 R
  per bus, or none if the adapter biases the line (many do, with 10k-ish
  resistors; that is fine on a short bench bus).
- Boards with an RS485 port run from their 12 V input; the adapter does not power them.

Defaults on every board: **address 1, 19200 baud, 8N1**. A brand-new board
therefore always answers at address 1 - put new boards on the bus one at a
time and move each to its own address (board tab, "Change address / baud
rate") before adding the next.

## The window

**Connection bar (top).** Serial or TCP; serial port picker with **Refresh**;
baud rate (1200-115200; over TCP it only sets the timing); **Connect** /
**Disconnect**. Second row: response timeout (time to the first reply byte,
default 200 ms), retries after a timeout or a bad frame (exceptions are never
retried), polling on/off and period, and the **Traffic log** toggle.

**Boards (left).** Scan an address range (default 1-12, up to 247); each
address gets one read of input registers 100-103, so each silent address costs
one timeout. Found boards are listed with address, type, firmware version
(0x0201 shows as 2.1) and the board's good / bad-CRC frame counters. "Add a
board by hand" puts a board in the list without scanning.

**Tabs (centre).** *Raw registers* plus one tab per board. Only the selected
board's tab is polled (every poll period), so a busy bus stays responsive.
Values that have not been read yet show as `--` or a hollow lamp. Settings use
an edit box seeded from the board: change it, the **Write** button lights up,
click it to write (or **undo**).

Every board tab starts with a common section:
- type, firmware version, good / bad-CRC frame counters, holding 100/101
  (address and baud as the board reports them), last error;
- **Read all now** (also works with polling off);
- **Run self test** (see below) with its PASS / FAIL list;
- **Change address / baud rate**: both ask for confirmation. The board
  stores the value in flash and answers at the new address / baud rate from
  the next frame on (its reply still comes from the old one). After the board
  acknowledges, the program moves the board in its list (address) or switches
  its own port to the new rate (baud). Other boards on the bus keep their
  rate, so they stop answering until you switch back.
- **Forget this board** (list only, no bus traffic).

Board specifics:
- **io16**: 16 output buttons (green = on, click toggles with function 05),
  All on / All off (function 15), 7 input lamps, comms watchdog (seconds, 0 =
  off) and input debounce (ms, 0-10000).
- **tc4**: 8 outputs, 8 inputs, TC1-TC4 temperatures with the fault text
  (open circuit, short to GND, short to VCC, converter not answering), cold
  junctions, watchdog and debounce.
- **ui2** (firmware 2.0, one display): 8 LED buttons, button and
  encoder-switch lamps with press counters, encoder positions, status
  (MCP23017 answering, backlight idle), display size (20x4 / 16x2 / 20x2 /
  16x4, holding 7), backlight slider (written when you let go), idle timeout
  / level, encoder edges per detent (1-4), button debounce. A text editor, 4
  lines x 20 characters, monospaced: **Send** writes all 40 text registers
  with function 16, **Read** loads what the board holds (done once when the
  tab opens), **Test pattern** and **Clear**. Characters outside printable
  ASCII are sent as `?`; longer lines are cut at 20, and lines past a smaller
  display's edge get a note.
- **bat1**: voltage, current (+ = charging), power, remaining Ah, time to
  empty / full, SoC bar, NTC1/NTC2, shunt mV, hours since full; alarm and
  status lamps; for each output a coil button (manual mode), a lamp for the
  output as driven (input 10) and a mode drop-down (manual / on while alarm n /
  on while NOT alarm n); the settings grid for holding 1-17 with units and
  defaults (calibration rows 8-12 ask before writing); command buttons (zero
  current, set full, save SoC, load defaults - all but "save SoC" ask first) and
  **Set SoC**.
- **ac2**: frequency, phase of L2 against L1, neutral current, total power,
  total energy and the 12 V supply on top; a grid per leg (L1, L2) with
  present lamp, voltage (green within limits, amber under/over-voltage or
  over-current, grey absent), current, real and apparent power, power
  factor, energy and min / max voltage; the 16 status flags as lamps (green
  = leg present, amber = legs in phase, red = faults); the settings grid for
  holding 0-12 with units, ranges and defaults (CT ratings, gain and phase
  trims are calibration rows and ask before writing); **Reset energy
  counters** (asks first) and **Reset min / max voltages**.
- **dc3**: sum of the powers, readings completed and the averaging on top; a
  grid per channel (CH1-3) with the INA228 state (answering / not answering /
  not in use), voltage (amber on an under/over-voltage alarm), current (red
  when the shunt is over range), power, energy and charge forward / reverse,
  shunt mV and over-current events; the 8 status lamps per channel; the
  averages drop-down (holding 30) and a settings grid per channel (shunt
  ratings, calibration and offset are calibration rows and ask before
  writing); command buttons: zero CHn, reset CHn / all counters, load
  defaults (all ask first) and clear over-current flags.
- **fresh2**: the two fresh tanks on top (volume in the fill table's unit,
  a percent bar, depth; blue = fine, amber = held / tilted / over the top
  point, red = no reading or a fill table that isn't increasing, grey = not
  in use), pitch and roll; a grid per tank (reading OK / no reading / not in
  use, volume, percent, depth at the floor's centre, head at the sensor,
  ratio SIG / S5V with the zero, signal mV, readings) and its 8 status lamps;
  the tilt grid (pitch / roll with the axes and tilt limit, angles X / Y / Z
  before the zero with the zero, motion against its threshold, temperature,
  the SCL3300 STATUS with its set bits named, AUX mV and ratio, S5V, red
  outside 4.5-5.5 V) and the board's 8 status lamps (pump and moving from
  discrete 0 / 1). The level panel drawn as on tilt6 (D4 top, D1 / D3 left /
  right, the greens in the middle, D6 bottom; blinking outputs flash), a row
  per OUT1-8 with its role, state (on / blinking / off) and a button that
  toggles its manual bit (holding 13); LED mode, level and near bands,
  brightness and auto-off. Settings: length / width axis (+X ... -Z), SCL3300
  mode, the zero of X / Y / Z (calibration, asks first), tilt limit, motion
  threshold, still time, hold while pumping, averaging; per tank (collapsed)
  in use, sensor full scale and zero (calibration), sensor position along /
  across, fill-table points and the 10-point table (depth, volume; a
  **depth now** button writes the tank's present depth as that point's depth,
  as USB `CAL` does; a table that isn't increasing is flagged). Commands
  (holding 11, all ask first): **Learn tilt zero**, **Zero tank 1 / 2
  (empty)**, **Load default settings**.
- **level16**: the four tank levels on top (wet probes from the bottom / probes
  in the tank, red with "probe-order fault" when the tank's fault bit is set);
  one row per probe (1-16) with its tank (drop-down: none, tank 1-4, written
  at once to holding 16-31), wet / changing / fault lamps, a raw swing bar (red
  line = wet threshold, amber line = dry-again level from the hysteresis), the
  swing in counts and volts peak to peak ("not sampled" for a probe in no
  tank), and an editable threshold (1-4095). "Set all thresholds" writes
  holding 0-15 in one go. Settings: hysteresis % (1-100), slosh delay (s),
  drive frequency (100-2000 Hz), with their defaults; **Load default
  settings** (command 99 to holding 35, asks first).

**Raw registers.** Pick slave, table, start and count and **Read** (results
as unsigned, signed, hex, binary and two-character text). For coils and
holding registers: **Write single** (function 05 / 06, first value) or **Write
multiple** (15 / 16). Values: `123, 0x1F, 0b101, -5` for registers; `1 0 on
off` for coils. Slave 0 is broadcast (writes only, no reply).

**Traffic log (bottom, toggle).** Every TX / RX frame in hex with the time in
seconds since the program started and the outcome (ok, timeout, CRC error,
exception ...). Pause and Clear; the last 5000 lines are kept. The status
bar under it always shows the counters: frames sent, good replies, timeouts,
CRC errors, exceptions, bad frames (wrong address / function / length / echo),
retries.

### Self test

Per board, scripted, with a PASS / FAIL line per check:
- identity (input 100-103, board type matches), holding 100/101 sane;
- every range of the board reads (coils, discrete inputs, input and holding
  registers);
- an address past the board's items is refused with exception 02;
- a harmless setting is written with function 06, read back, and restored
  with function 16 (io16/tc4 debounce, ui2 debounce, bat1 low-SoC alarm, ac2
  open-neutral imbalance, dc3 CH1 under-voltage alarm, fresh2 still time,
  level16 slosh delay);
- where REGISTERS.md gives a range, an out-of-range value is refused with
  exception 03 (io16 debounce 10001, ui2 edges per detent 5, ac2 window 601
  cycles, dc3 averages 2048, fresh2 averaging 17, command 4 to holding 11 and
  a level band equal to the near band, level16 tank 5 for probe 1, and
  command 1 to holding 35);
- outputs: all off (15), each output on and off in turn (05) with the coils and
  holding 0 read back (for bat1 the manual outputs are also checked as driven,
  input 10), a bit pattern through holding 0 (06), then the original states
  restored (15);
- ui2: the display gets a test pattern (16), read back, original text
  restored; the size (holding 7) is 0-3, holding 2, 8 and 9 read 0;
- tc4: temperatures agree with the fault codes; bat1: command register reads 0, SoC in range; ac2: command
  register reads 0, settings within their ranges, |PF| <= 1, present flags
  agree with the voltages, total energy = E1 + E2; dc3: command register
  reads 0, settings within their ranges, averages valid, a channel not in use
  or not answering reads 0, direction bits agree with the current; level16:
  command register reads 0, settings within their ranges, each tank's level
  and probe count agree with the wet bits and holding 16-31, fault bits only
  on wet probes above a dry one and the tank fault bits matching them, a probe
  in no tank reads 0 and never wet, swings within 0-4095; fresh2: command
  register reads 0, settings within their ranges and the level band below
  the near band, pump / moving / OUT1-8 discrete inputs match input 0 and
  28, no tilt reading reads 0, the S5V bit agrees with the S5V voltage, a tank
  not in use reads 0 with status bit 7 only, a tank without a reading reads
  0, a good reading has a ratio of 0.05-0.95, status bit 6 matches the fill
  table and the volume lies within it, and the panel (input 28) matches the
  LED mode, holding 13, the bands (with their hysteresis) and the angles;
- the good-frame counter went up.

It never changes the address or baud rate, never touches bat1 calibration,
commands or the state of charge (nor ac2 calibration, energy or min / max,
nor dc3 calibration, shunt ratings or counters, nor fresh2's commands, zeros
or fill tables),
and puts back everything it changes. The outputs do switch, so disconnect
anything that must not move.

## Library use (headless tests)

`src/lib.rs` is a library the GUI uses; tests and scripts can use it directly:

```rust
use square_test::{modbus::Master, transport::{SerialTransport, TcpTransport}};
let t = SerialTransport::open("COM7", 19200)?;      // or TcpTransport::connect("127.0.0.1:5020", 19200, timeout)
let mut m = Master::new(Box::new(t));               // 200 ms timeout, 1 retry; with_timeout / with_retries
let shared = m.read_input(1, 100, 4)?;              // read_coils / read_discrete / read_holding / read_input
m.write_coil(1, 0, true)?;                          // write_register / write_coils / write_registers
let checks = square_test::selftest::run(&mut m, 1, square_test::boards::BoardType::Io16, &mut |_| {});
```

Modules: `modbus` (CRC, frames, reply validation, timing, `Master`),
`transport` (serial, TCP, in-memory), `boards` (typed decode / encode per
REGISTERS.md), `selftest`, `sim` (simulated slaves that behave like
`modbus_rtu.c`, plus `serve_tcp`), `comms` (the thread the GUI talks to over
channels).

## Notes on REGISTERS.md

Where the contract left room, this program assumes:
- bat1 output modes: `1-7 = follow alarm 0-6, plus 8 to invert` is taken
  literally, so 9 = on while alarm 0 (low SoC) is NOT present. The example in
  REGISTERS.md says 9 = "low voltage NOT present", which would be alarm 1;
  the drop-down shows the raw number next to each mode so either reading can
  be checked against the firmware. 8 ("inverted manual") is shown as undefined.
- tc4 cold junctions (input 9-12) read -32768 when the converter does not
  answer (as `tc4/firmware/main.c` does); shown as "not available".
- tc4 fault codes are treated as bits (several may be set at once).
- Firmware version: high byte major, low byte minor (0x020A shows as 2.10).
- ui2 text: bytes above 0x7E read back show as `?`.
- fresh2 fill-table entries (holding +6..+25) take any value on a write, as
  `fresh2/firmware/main.c` does (it checks the table when it uses it: volume
  0 and status bit 6); the tab flags a table that isn't increasing. The
  **depth now** button is this program's stand-in for USB `CAL n i v`, which
  Modbus doesn't have: it writes input +2 (the depth now, refused while held
  or without a reading) to the point's depth; the volume is written
  separately.

## Trying it without hardware: virtual boards

`../../lib/firmware/hosttest/build_vboards.sh` builds each board's **real
firmware** as a PC program that serves its RS485 port over TCP (io16 5021,
tc4 5022, ui2 5023, bat1 5025, ac2 5026, dc3 5027, level16 5028, fresh2 5029). Start one or more
`build/vboard_<board>.exe`, choose "TCP" in the connection bar and enter
`127.0.0.1:<port>`. The virtual boards simulate their inputs: io16/tc4 loop
each output back to the matching input, level16 fills and empties four tanks
at their own pace (probe 8 reads wet early, so the probe-order fault shows up),
fresh2 fills and drains both fresh tanks, wanders a few degrees in pitch and
roll with a short driving spell every 4 minutes (the readings hold) and runs
the pump for 40 s every 3 minutes,
bat1 cycles a battery through discharge, charge and rest, ac2 runs an RV on
50 A shore power with an air conditioner, water heater and microwave
switching on and off, dc3 feeds a 4 A load with a 9 A pulse every 20 s (CH1)
from a battery that a solar charger fills through CH2 (reverse current).
`python ../../lib/firmware/hosttest/vbus_hub.py` puts the running virtual
boards on one bus at 127.0.0.1:5020, each at its board type's address (io16
1, tc4 2, ui2 3, bat1 5, ac2 6, dc3 7, fresh2 11, level16 12).


Headless self test (no window), against virtual or real boards:

    cargo run --release --example check_boards -- 127.0.0.1:5021 127.0.0.1:5025
    cargo run --release --example check_boards -- COM5 --addr 1,2,3
