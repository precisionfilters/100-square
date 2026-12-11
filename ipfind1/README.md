# 100-square IPFIND1 (Chassis IP Finder, W6100-EVB-Pico2)

A handheld tool that finds a chassis' IP address without logging in. Plug
it into the chassis' Ethernet port with a patch cable, power-cycle or
re-plug the chassis, and it listens to what the chassis' Raspberry Pi sends
as its link comes up (ARP, DHCP, mDNS). It shows the IP, the likely
gateway, the hostname and the MAC on a 20x4 display. v1 sends nothing.

**Status:** circuit reviewed 2026-12-11; laid out 2026-12-11, DRC clean,
schematic matches the board. Firmware 0.1 written 2026-12-11: host tests
pass on synthetic frames, real SDK build clean; not yet run on hardware
([TESTING.md](TESTING.md)). Not built. Open items
(holder polarity, switch direction, heights) are in
[DESIGN.md](DESIGN.md) section 11.

## Not an RV board: exceptions to the series rules

| Series rule | IPFIND1 |
|---|---|
| 20-pin bank headers (2) | None |
| 12 V on quick-connect tabs or the bus connector (3) | None: a protected 18650 on the back, charged from the module's USB-C (MCP73831, 213 mA) |
| RS485 Modbus port (4) | None: Ethernet (on the module, listen only) and USB |
| Raspberry Pi Pico (RP2040) | WIZnet W6100-EVB-Pico2 (RP2350 + W6100 + RJ45); gpib1's W5500-EVB-Pico2 fits too (build option) |
| Through-hole parts (3a) | U2 (charger) and Q1 (P-MOSFET) are SOT-23 on hand-solder pads: no through-hole part does either job at 3 V |
| No debug-only LEDs | D2 CHG stays: with the tool off it's the only sign that it's charging |

The rest still holds: the series outline and M3 holes (1), known protection
on every connection (3b, DESIGN.md section 6), room around the connectors
(4a), resistor math on the silk, C firmware on the Pico SDK, no
electrolytics, a generated one-page schematic, and review before layout.

## Files

| File | What |
|---|---|
| `DESIGN.md` | The circuit, power, display, pins, protection, what the firmware reads, the board and open items |
| `TESTING.md` | Bench bring-up: power, display, buttons, charging, then a real chassis |
| `firmware/` | Firmware 0.1 (`bash tools/build_firmware.sh ipfind1`): `sniff.c` reads the frames, `pages.c` draws the screens, `main.c` the hardware; host test `lib/firmware/hosttest/test_ipfind1.c` |
| `bom_ipfind1.csv` | Parts list |
| `build_ipfind1.py`, `silk_ipfind1.py` | Generate `ipfind1.kicad_pcb` (`bash tools/rebuild.sh ipfind1`) |
| `../lib/rv_series.pretty/Keystone_1043P_1x18650.kicad_mod` | BT1 holder, from Keystone's mounting detail |
| `../lib/rv_series.pretty/Newhaven_NHD-0420H1Z_20x4_Socketed.kicad_mod` | DS1 on two 1x8 sockets; courtyard = sockets and standoffs, so flat parts sit under the glass |
