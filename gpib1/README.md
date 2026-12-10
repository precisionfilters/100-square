# 100-square GPIB1 (3458A GPIB-to-Ethernet SCPI bridge, W5500-EVB-Pico2)

Makes a Keysight / HP 3458A, which speaks only GPIB and its own command set,
look like a SCPI DMM on the network: the test code opens a raw TCP socket on
port 5025 and sends SCPI text. No VISA. The bridge translates to 3458A
commands and drives the GPIB bus as its only controller.

**v1 is a functional prototype:** if the bridge works out, the design will
change, so v1 aims to work, not to be final (no ESD parts, for example).

**Status:** laid out, DRC clean, independent review done 2026-12-10 and its
fixes in ([DESIGN.md](DESIGN.md); protection table in its "Protection" section);
the 5 V regulator moved away from the GPIB tracks 2026-12-10. Firmware 1.0
written 2026-12-10: host tests pass (simulated bus with a SCPI instrument, an
HP-IB one and a 3458A), real SDK build clean; not yet run on hardware
([TESTING.md](TESTING.md)). Not built.

## Not an RV board: exceptions to the series rules

GPIB1 is lab equipment, so these BOARD_SERIES.md rules don't apply:

| Series rule | GPIB1 |
|---|---|
| 20-pin bank headers (2) | None: a board-mount IEEE-488 receptacle on the edge, for a standard GPIB cable |
| 12 V on quick-connect tabs or the bus connector (3) | Tabs as the series (right edge, not top left); no bus connector. 9-14 V, max 0.25 A, fuse 1 A. USB for setup |
| RS485 Modbus port (4) | None: Ethernet (on the module) and USB |
| Raspberry Pi Pico (RP2040) | WIZnet W5500-EVB-Pico2 (RP2350 + W5500 + RJ45) |

The rest still holds: the series outline and M3 holes (1), through-hole parts (3a), known protection on every
connection (3b), room around the connectors (4a), resistor math on the silk,
C firmware on the Pico SDK, parts that are current, a generated one-page
schematic, and review before layout.

## Files

| File | What |
|---|---|
| `DESIGN.md` | The circuit, pins, power, protection, firmware and the SCPI command set |
| `TESTING.md` | Bench bring-up: power, the bus with a 34465A / 33220A / 8904A, then the 3458A |
| `firmware/` | Firmware 1.0 (`bash tools/build_firmware.sh gpib1`); host test `lib/firmware/hosttest/test_gpib1.c` |
| `bom_gpib1.csv` | Parts list (checked 2026-12-10) |
| `build_gpib1.py`, `silk_gpib1.py` | Generate `gpib1.kicad_pcb` (`bash tools/rebuild.sh gpib1`) |
| `../lib/make_gpib1_footprints.py` | J1 (CIB24SRA) and the W5500-EVB-Pico2 footprints |
| `J1_pin_check.pdf` (`make_j1_check_pdf.py`) | Bench check of J1's contact-to-pin mapping, before the gerbers go out |
