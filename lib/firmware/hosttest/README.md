# Firmware host tests and virtual boards

Everything here runs on the PC (Windows, clang from LLVM). Nothing needs the
Pico SDK.

- `run_tests.sh [board...]`: compiles each `test_<board>.c` (which includes
  the board's real `firmware/main.c`, `../modbus_rtu.c` and `sim_bus.c`)
  against `stubs/` (stand-ins for the Pico SDK headers) and runs it. A
  `<board>/` folder here, if present, holds extra stand-in headers for that
  board and is searched first.
- `build_vboards.sh`: builds `build/vboard_<board>.exe`, the real firmware
  running in real time with its RS485 port on TCP 127.0.0.1 (io16 5021,
  tc4 5022, ui2 5023, bat1 5025, ac2 5026, dc3 5027, level16 5028,
  fresh2 5029, or give a port as the first argument). `vboard_bus.c` is the real-time,
  socket-backed version of `sim_bus.c`; each `vboard_<board>.c` simulates that
  board's inputs.
- `vbus_hub.py`: puts all running virtual boards on one TCP port (5020), each
  at the address of its board type (io16 1, tc4 2, ui2 3, bat1 5,
  ac2 6, dc3 7, fresh2 11, level16 12), like one shared bus. Connect the test program to
  `127.0.0.1:5020` and scan 1-12.
- `vb_smoke.py PORT`: a quick Python check of a running virtual board.
- For the full check, run the test program's headless self test against the
  virtual boards: from `../../../tools/square_test`,
  `cargo run --release --example check_boards -- 127.0.0.1:5021 ...`.

ac2 is a two-core firmware: tests and the virtual board call its core 1
sampler (`ac_scan`) themselves, interleaved with the core 0 loop, with the
simulated clock advancing 30 us per MCP3208 conversion (`ac2/pico/multicore.h`).

dc3's three INA228s are emulated in `ina228_sim.c` (registers, conversions
at the set averaging, the over-current limit compare and the ALERT line),
shared by `test_dc3.c` and `vboard_dc3.c`.

fresh2's chips are emulated in `fresh2_sim.c`, shared by `test_fresh2.c` and
`vboard_fresh2.c`: the Pico's ADC on GP26-28 (12-bit reads with a little
dither, clipped at 3.3 V, behind the 20k / 22k dividers), the SCL3300 (32-bit off-frame SPI with CRC and return
status, SW reset, modes, STATUS flags, WHOAMI, saturation) and the PWM slices
of the LED outputs (`fresh2/hardware/pwm.h`). Its timestamps take `T_us`'s
type, 32 bit in the test and 64 bit in the virtual board, so a virtual board
keeps going past 71 minutes. The test checks the tilt correction against a
model box tank tilted in pitch and roll (as tank5's test did: it moved with
the retired board to `archive/tank5/hosttest/` on 2026-12-07), plus the
level LEDs: it watches the OUT1-8 pins over time to tell steady, 1 Hz and
4 Hz blinking apart (bands on both axes, the low-end side, hysteresis, the
sensor-fault pattern, modes, spare outputs, brightness, auto-off). Its
virtual board fills and empties the two fresh tanks at different paces,
swings AUX, runs the pump for 40 s every 3 minutes and lets the pitch and
roll wander a couple of degrees, with a 15 s "driving" vibration spell every
4 minutes so moving and the fresh tanks' hold show.

level16's test (`test_level16.c`, from tank5's probe tests and level8's)
simulates the two 74HC4051s on one set of select lines (U2 on ADC0, U3 on
ADC2, the channel tables of `build_level16.py`) with DC offset, noise, hum and
settling rubbish after each switch, and checks the channel mapping of both
banks, threshold / hysteresis, slosh delay, the grouping into 4 tanks (levels,
probe counts, per-tank faults, regrouping, unused channels skipped), drive
frequency, the register map, USB commands, flash and the Pico's LED.
`level16/pico/stdlib.h` adds the repeating timer. Its virtual board fills and
empties four tanks at different rates, with one dirty probe for a
probe-order fault.

gpib1's test (`test_gpib1.c`) is not Modbus: it includes the bridge's pure
C files (not `main.c`, which is W5500, USB and flash) and simulates the GPIB
bus at the wire level. The instruments run the IEEE-488 acceptor and source
handshakes, and the SN75160B / SN75161B directions are modelled: a pin the
transceiver drives towards the bus reads back the bridge's own level, and
asserting a pin whose transceiver is receiving fails the test. It checks
find-listeners (none, one, two), identification, passthrough and auto-read
on a 33220A-like SCPI instrument (binary blocks, slow replies, timeouts,
NRFD held, serial poll, switched off and on), an 8904A-like HP-IB one (no
ID, CR LF without EOI), the 3458A translator against a mock meter (CONF,
MEAS, READ?, ranges, NPLC, trigger sources, INIT / *TRG / FETC?, compound
lines, errors, status registers, `!LOC`), the fixed address and mode
settings, the console settings and telnet line assembly.

ipfind1's test (`test_ipfind1.c`) is not Modbus either: it includes the
frame reader (`sniff.c`) and the screens (`pages.c`), not `main.c` (W6100 / W5500,
LCD, buttons). Frames are built byte by byte to the protocols' layouts:
dhcpcd's ARP probe / announcement / requests, DHCP DISCOVER / REQUEST /
DECLINE and a server's ACK (mask, router), option 81, mDNS responses,
probes and known-answer queries with name compression (and a pointer
loop), mDNS over IPv6, LLDP, an 802.1Q tag. Every truncation and
single-byte corruption of five frame kinds and 20000 random frames are fed
in heap blocks of exactly their length, so building it with
`-fsanitize=address` catches any read past a frame. The screens are checked
character for character: waiting, main page, details, several hosts,
link-local, long names, low battery, status.

`build/` is generated and can be deleted.
