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
  tc4 5022, ui2 5023, level8 5024, bat1 5025, ac2 5026, dc3 5027, or give a port as
  the first argument). `vboard_bus.c` is the real-time, socket-backed version of
  `sim_bus.c`; each `vboard_<board>.c` simulates that board's inputs.
- `vbus_hub.py`: puts all running virtual boards on one TCP port (5020) at
  addresses 1-7 (io16, tc4, ui2, level8, bat1, ac2, dc3), like one shared bus.
  Connect the test program to `127.0.0.1:5020` and scan 1-7.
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

tank5's test (`test_tank5.c`, no virtual board yet) emulates the MCP3424
(one-shot 18-bit conversions of 266.7 ms, power-on config) and the SCL3300
(32-bit off-frame SPI with CRC and return status, SW reset, modes, STATUS
flags, WHOAMI, saturation), and checks the tilt correction against a model
box tank tilted in pitch and roll.

`build/` is generated and can be deleted.
