# ipfind1: Chassis IP Finder

A handheld tool that finds the IP address of a chassis (a Raspberry Pi 3B
inside) without logging in or changing its software. Plug the tool into the
chassis' Ethernet port with a patch cable, power-cycle or re-plug the
chassis, and the tool listens to what the Pi sends as its link comes up:
ARP, DHCP, mDNS. It shows the IP, the likely gateway, the hostname and the
MAC on a 20x4 display. It sends nothing in v1 (listen only).

It breaks the series' mould: battery-powered and handheld, no 12 V tabs, no
RS485. It keeps the 99.5 mm board, a WIZnet EVB-Pico2 module (the
W6100-EVB-Pico2; gpib1's W5500-EVB-Pico2 fits the same sockets and the
firmware builds for either, so the ioLibrary and the module's power path
carry over), C on the Pico SDK,
through-hole parts where there is a choice, no electrolytics, and known
protection on every connection.

Status: **circuit reviewed and laid out (2026-12-11), DRC clean; firmware
0.1 written 2026-12-11, moved to the W6100 the same day** (host-tested on
synthetic frames, real SDK builds clean for both chips; not yet run on hardware or on captures from real chassis). Parts
marked CHECK still need their datasheet, stock or a real part confirmed
(section 11). Bench bring-up: [TESTING.md](TESTING.md).

## 1. Block diagram

```
                 USB-C (module) ── VBUS ──|>|── VSYS        (BAT60A on the module)
                                    │
                                    ├── U2 MCP73831 charger ── BAT ──┐
                                    │      PROG 4k7: 213 mA          │
                                    └── R3 1k ── D2 CHG ── STAT      │
                                                                     │
 BT1 protected 18650 (+) ── Q1 P-MOSFET (reverse cell) ── BAT ───────┴──|>|── VSYS
                                                              D1 1N5819
 SW1 POWER ── module 3V3_EN to GND (off) ── the module's buck-boost off

 U1 W6100-EVB-Pico2 ── RJ45 ── patch cable ── chassis (Pi 3B, LAN9514)
   GP2-GP7 ── DS1 20x4 LCD (4-bit, write-only, 3.3 V)
   GP10    ── Q2 backlight current sink (11 mA)
   GP14, GP15 ── SW2 CAPTURE, SW3 NEXT
   GP26    ── U2 STAT (charging / done / no battery)
   GP29    ── VSYS / 3 (on the module): battery level
```

## 2. Power

- **The cell:** one **protected** 18650 (3000 mAh class, button top) in a
  through-hole Keystone 1043P holder on the back of the board. The
  protection board in the cell covers over-charge, over-discharge (about
  2.5 V) and short circuit, so the board adds none of its own. Silk: "18650,
  PROTECTED ONLY". CHECK: 1043P outline, pin spacing and the longest cell it
  takes (the Keystone datasheet; DigiKey lists it as PC pin, in stock).
- **Reverse cell (Q1):** a P-MOSFET in the cell's + line, gate to GND
  through 10k. Cell in the right way: the body diode conducts, Vgs = -Vcell
  turns it on (about 50 mOhm). Cell reversed: Q1 stays off and its body
  diode blocks, so the charger and the module never see a negative voltage.
  Part: Diodes DMG2305UX (SOT-23, -20 V, Vgs max +/-8 V, the part the Pico
  datasheet uses for VSYS); no through-hole P-MOSFET switches fully at 3 V
  (series rule 3a: SMD with hand-solder pads). CHECK status.
- **Into the module:** BAT -> D1 1N5819 -> VSYS (pin 39), as the Pico
  datasheet's battery example. The module's own BAT60A takes USB VBUS to
  VSYS, so with USB in, VSYS sits at about 4.7 V and the cell isn't drained;
  without it, VSYS = cell - 0.3 V (2.7-3.9 V), and the module's SGM62112
  buck-boost makes 3.3 V from anything above 1.8 V.
- **Charger (U2):** Microchip MCP73831-2ACI/OT (SOT-23-5, active), fed from
  VBUS (module pin 40), so the module's USB-C does both charging and the USB
  serial port: no second connector. 4.20 V, current I = 1000 V / R_PROG:
  **R_PROG 4k7 -> 213 mA** (math on the silk). Why not faster: the SOT-23
  part dissipates (5.0 - Vcell) x I, 0.3 W at 213 mA, which it handles; at
  450 mA it would fold back on its own thermal limit anyway. A flat 3000 mAh
  cell takes about 15 h (overnight). C1 on VBUS and C2 on BAT: 10u 50 V
  X7R radial (the series' TDK FG20X7R1H106KRT06; the datasheet asks for 4u7
  or more, ceramic).
- **Charge LED (D2):** VBUS -> R3 1k -> D2 -> STAT. STAT pulls low while
  charging, so D2 is lit only then. Kept although the series drops debug
  LEDs: with the tool switched off it's the only sign that it's charging.
- **Power switch (SW1):** a small slide switch that grounds the module's
  3V3_EN (pin 37): the buck-boost stops and the whole tool is off. It
  carries microamps, so any slide switch will do. The charger sits before
  it, so the tool charges while switched off. Off-state drain: the module's
  100k pull-up on 3V3_EN, about 42 uA at 4.2 V (years on one cell).
- **Battery level:** the module already has VSYS / 3 on GP29 (ADC3); no
  divider needed. GP24 says whether USB is present.

### Current (switched on, battery)

| Load | Current |
|---|---|
| Module (W6100 at 100 Mbit about 100 mA, RP2350), 3.3 V, through its buck-boost | about 145 mA from the cell |
| DS1 logic | 1.5 mA |
| DS1 backlight (from VSYS, current sink) | 11 mA |
| **Total** | **about 160 mA: about 18 h on 3000 mAh** |

Datasheet typicals at 3.3 V, W6100 (v1.0.5) against W5500 (v1.1.0): 98 /
128 mA with a 100 Mbit link, 112 / 75 mA at 10 Mbit, 50 / 65 mA with no
link. So the W6100 isn't worth forcing to 10 Mbit; it's best left to
auto-negotiate. With a W5500-EVB-Pico2 fitted instead: about 190 mA, about
15 h.

## 3. Display (DS1)

- **Part:** Newhaven **NHD-0420H1Z-FSW-GBW-33V3**: 20x4, ST7066U (the same
  controller and driver as ui2), 3.3 V logic, white edge backlight at 3.0 V,
  transflective, -20 to +70 C. Active, in stock at DigiKey (16-week factory
  lead). Outline 79 x 36 x 13 mm; viewing area 60 x 28 mm; characters 2.35 x
  5.15 mm (ui2's NHD-0420DZ: 2.95 x 4.75 mm, so about the same height).
- **Mounting, straight on the board:** its pins are two 1x8 columns, pins 1-8
  down the left end and 9-16 down the right end, 2.54 mm pitch, 75 mm apart.
  Two 1x8 female headers on the board take them (so the display unplugs),
  and its two 2 mm holes (diagonal corners) get M2 standoffs.
- **Supply:** VDD from 3V3 through R5 47R (see the protection table: it
  makes a display plugged in turned round harmless), 100n at the pins.
- **3.3 V, so no level buffer:** VIH is 2.2 V, the Pico's 3.3 V drives it
  directly (ui2's 74AHCT541 was only for a 5 V display).
- **4-bit, write-only:** RS, E, DB4-DB7 on GP7, GP6, GP5-GP2 (ui2's mapping,
  so its driver ports over); R/W and DB0-DB3 to GND.
- **Contrast:** V0 about 0 V at 3.3 V. RV1 10k trimmer, 3V3 to GND, wiper to
  V0, set near the GND end (adjusts for temperature).
- **Backlight current sink (Q2):** the LED's forward voltage is 2.7-3.3 V,
  too wide a spread for a resistor from 3.3 V (0 to 20 mA). So: LED+ to
  VSYS, LED- to Q2 BC337's collector, emitter to GND through R6 27R, base
  from GP10 through an R7 4k7 / R8 2k2 divider (about 0.95 V). That holds the
  current at about (0.95 - 0.65) / 27 = 11 mA (spec 10 typical, 15 max)
  whatever the LED's voltage, while VSYS is above about 3.6 V; below that
  (an almost flat cell) it dims, which is a fair low-battery hint. GP10 low,
  or the tool off: no current. Math on the silk.

## 4. Buttons

- **SW2 CAPTURE:** clear and listen again (re-plug the chassis after it).
- **SW3 NEXT:** step through the result pages (hostname in full, LLDP,
  everything seen).
- Both: Omron B3F-1000 class 6 x 6 mm tactile, through-hole, to GND, 10k
  pull-ups to 3V3 (external, not the RP2350's internal pulls), 100n to GND.
- The module's BOOTSEL button stays reachable for firmware updates over USB.

## 5. Pins

| GPIO | Net | To | Dir |
|---|---|---|---|
| GP2-GP5 | LCD_D7-D4 | DS1 DB7-DB4 (pins 14-11) | out |
| GP6 | LCD_E | DS1 E (pin 6) | out |
| GP7 | LCD_RS | DS1 RS (pin 4) | out |
| GP10 | BL | Q2 base divider (backlight) | out (PWM to dim) |
| GP14 | BTN_CAP | SW2, 10k to 3V3 | in |
| GP15 | BTN_NEXT | SW3, 10k to 3V3 | in |
| GP26 | CHG_STAT | U2 STAT through 22k | ADC0, read with the pull-up then the pull-down: under 1.8 V with the pull-up = charging; over 3.1 V with the pull-down = charged (STAT drives 5 V); between = no cell (D2 leaks into the pin) |
| GP16-21 | W6100 (or W5500) | on the module | - |
| GP24 / GP29 | VBUS sense / VSYS / 3 | on the module | in |
| GP25 | module LED | on the module | out (frame seen) |

Free: GP0, GP1 (a UART for debugging), GP8, GP9, GP11-13, GP22, GP27, GP28.

## 6. Protection (series rule 3b)

| Connection | Protection | Results |
|---|---|---|
| RJ45 (to the chassis) | The module's magnetics (isolated) | Any Ethernet device or switch port: nothing is harmed. Standard PoE (802.3af/at): a PoE switch only powers a port after detecting a 25k signature, which the tool doesn't have, so it never powers it. Passive PoE injectors (always-on 24 / 48 V): not protected, keep it off them |
| USB-C (module) | The module's BAT60A to VSYS; U2 rated 6 V | A charger or laptop: charges and runs |
| BT1 cell | Q1 against a reversed cell; the cell's own protection against shorts and over-discharge | Reversed: nothing runs, nothing is harmed. An unprotected cell: works, but nothing stops it running flat below 2.5 V (silk: protected only; the firmware warns at 3.3 V) |
| DS1 header | R5 47R in series with DS1 VDD | The display fits turned 180 deg too (diagonal holes, the two columns at the same height): pin k lands where pin 17 - k belongs. Then its backlight (pins 15 / 16) sits across 3V3 through R5: (3.3 - 2.7) / 47 = 13 mA at most, inside its 15 mA; its VDD sits on VSYS (4.7 V at most, the ST7066U is rated 7 V) with Q2 in its ground; the data lines meet outputs or GND through nothing worse than a 3.3 V pin. Nothing is harmed; the text is upside down. Normal use: R5 drops 70 mV of the 1.5 mA logic current |

## 7. What the firmware reads (listen only, v1)

The W6100 (or W5500) in MACRAW mode on socket 0, MAC filter and multicast
blocking off, its own IPv4 (and IPv6) addresses left at zero, so it never
answers anything on the link. On the W6100 the firmware also blocks its
automatic ping replies, TCP resets, unreachables and ICMPv6 (NET4MR, NET6MR,
ICMP6BLKR). The chip is a build option (`IPFIND_CHIP`, TESTING.md). No
TCP/IP stack. One frame parser in plain C, shared with a PC tool on
libpcap / Npcap later, and host-tested on recorded frames.

| Source | Gives | Shown as |
|---|---|---|
| ARP, sender IP not 0.0.0.0 | the chassis IP (the Pi keeps ARPing for its gateway / DNS, about every second, because nothing answers) | IP (exact) |
| ARP probe (sender 0.0.0.0, RFC 5227) | the IP it is about to take | IP (claiming) |
| The IP it ARPs for | usually its gateway | GW (likely) |
| DHCP DISCOVER / REQUEST, options 50, 12, 53 | last lease, hostname | "DHCP, last lease" (may change) |
| A 169.254.x.x probe | dhcpcd's link-local fallback when no DHCP server answers (on by default) | LINK-LOCAL, not the chassis' address |
| mDNS (224.0.0.251:5353) A / PTR | hostname.local and its IPv4 | hostname |
| LLDP / CDP (optional) | management address, for non-Pi devices | page 2 |
| Source MAC | always; b8:27:eb = Raspberry Pi | MAC |

Frames are taken only from the one other MAC on the link (the chassis), with
802.1Q tags skipped. Not on the wire at all: the netmask (bounded only, by
the IP and the gateway). An active probe could find it later (v2: ping from
fake source IPs and watch whether the Pi ARPs for the source or the
gateway), which needs transmit.

### Firmware 0.1 (`firmware/`)

- `sniff.c` reads each frame and credits it to its source MAC (up to 8
  hosts). Each host keeps one address per source, shown by this tag:
  ARP (an ARP it sent: in use now), ACK (a DHCP server's ACK to it), PKT
  (the source of its IPv4 packets), MDNS (its own mDNS A record), LLDP,
  PROB (an ARP probe: the address it is about to take), LEAS (DHCP option
  50: the last lease it remembers, may change). The main page shows the
  first it has, in that order; LL instead when it is 169.254.x.x.
- Gateway: the router from a DHCP ACK if a server answered (on a switch),
  else the address it ARPs for most, shown with "?".
- Name: DHCP option 12 (or 81), else its mDNS name, else LLDP's.
- The primary host is a Raspberry Pi (by MAC prefix) with an address, then
  any host with one.
- `pages.c`: main page (IP + tag, GW, name, MAC + "Pi"), details pages
  (each address with its tag, MASK, GW, ASKS = what it ARPs for, NAME in
  full, VLAN, frames and age), the same for any other host, then a status
  page. NEXT steps through them; held 1 s it turns the backlight off / on.
  CAPTURE clears everything. So does the link coming back after being down
  1 s or more (a re-plug or a chassis reboot), so an old chassis' address
  never stays on the screen.
- Low battery (cell under 3.3 V, from VSYS + 0.3 V): the MAC line blinks
  the voltage.
- USB serial: `status` (link, VSYS, USB, the raw CHG_STAT readings),
  `hosts` (everything heard), `clear`, `dump` (every frame as a hex dump
  that `text2pcap` turns into a capture for Wireshark: a way to
  collect test vectors with the tool itself).

**Cable:** the W6100 has auto-MDIX when it auto-negotiates (its default),
and so does the Pi 3B's LAN9514: a straight patch cable works. (The W5500
has none; with that module, keep a crossover adapter for old 10/100 gear
that has none either.)

## 8. Board (as laid out)

99.5 x 99.5 mm, the series' four M3 corner holes, two layers, GND poured on
both. Generated by `build_ipfind1.py` (`bash tools/rebuild.sh ipfind1`).

- **Top edge: U1** on two 1x20 sockets, turned so its USB-C faces left (x
  19.5: the plug and a thumb come in over the empty top-left corner) and its
  RJ45 stands 5 mm past the right edge (the case opening; a patch cable
  plugs straight in).
- **Middle: DS1** on two 1x8 sockets (x 12.2 and 87.2) and two M2 standoffs.
  Its footprint's courtyard is only the sockets and standoffs: the glass
  sits about 8.5 mm up, so flat parts sit under it. Those are R1-R4, R9,
  R10 (lying flat) and C4, C5 (3 mm discs). Nothing to adjust or see goes
  there.
- **Left strip:** R5, C3 (DS1 VDD), RV1 CONTRAST, SW1 POWER (right-angle,
  lever out of the left edge).
- **Right strip:** the backlight sink, Q2 and R6-R8.
- **The row below DS1:** C2, D1, C1, D2 CHG, SW2 CAPTURE, SW3 NEXT.
- **Back, along the bottom edge: BT1**, the 1043P holder (body y 78.3-99.0).
  Nothing with a lead stands over it: on the top side that strip holds only
  Q1 and U2 (SOT-23, hand-solder pads), the + contact's joint and the silk
  notes. Seen from the front, + is the left contact.

ERC: the one error is the series' known Pico-symbol GND / AGND quirk (as on
gpib1), and the four warnings are DS1 DB0-DB3 tied to GND (4-bit mode, on
purpose).

## 9. Before building: check on real chassis

First, the firmware runs on a bare W6100-EVB-Pico2 with nothing else
fitted: results on the USB serial port (TESTING.md section 0). That tries
the whole listening side on real chassis before any board is ordered.

Before the firmware: a laptop with Wireshark straight into a few real
chassis (static and DHCP; dhcpcd and NetworkManager images), re-plug, 30 s
captures, filter `arp || dhcp || mdns`. Saved as .pcapng, those captures
also become the parser's host-test vectors. Things to look for: how soon
the first ARP with a real sender IP comes, what a NetworkManager static
image sends, and what a DHCP image with no stored lease sends (169.254
probes expected).

## 10. Parts

Full list with order numbers: [bom_ipfind1.csv](bom_ipfind1.csv).

| Ref | Part | Note |
|---|---|---|
| U1 | WIZnet W6100-EVB-Pico2 | in 2 x 1x20 sockets, as gpib1 (its W5500-EVB-Pico2 fits too) |
| U2 | Microchip MCP73831-2ACI/OT | SOT-23-5, hand-solder pads |
| Q1 | Diodes DMG2305UX | SOT-23, hand-solder pads; CHECK status |
| Q2 | BC337-25 | TO-92 (series part) |
| D1 | 1N5819 | series part |
| D2 | 3 mm red LED | CHG |
| DS1 | Newhaven NHD-0420H1Z-FSW-GBW-33V3 | + 2 x 1x8 female headers, 2 x M2 standoffs |
| BT1 | Keystone 1043P holder + a protected 18650 | CHECK which contact is + |
| SW1 | C&K OS102011MA1QN1 slide switch, right angle | microamps only |
| SW2, SW3 | Omron B3F-1000 | 6 x 6 mm |
| RV1 | Bourns 3266Y 10k trimmer | contrast |
| R1, R9, R10 | 10k | Q1 gate; button pull-ups |
| R2 | 4k7 | PROG: 213 mA |
| R3 | 1k | D2 |
| R4 | 22k | STAT to GP26 |
| R5 | 47R | DS1 VDD |
| R6 | 27R | backlight R_E |
| R7, R8 | 4k7, 2k2 | Q2 base divider |
| C1, C2 | 10u 50 V X7R radial (TDK FG20X7R1H106KRT06) | VBUS, BAT |
| C3, C4, C5 | 100n | DS1 VDD; buttons |

## 11. Open items

1. Keystone 1043P: the footprint follows its catalogue mounting detail
   (contacts 71.6 mm apart, snap posts 55.2 x 16.0 mm diagonal, the nub at
   one end), but the drawing doesn't say which contact is +. The footprint
   puts + at the nub end. CHECK on a real holder before ordering boards.
   Q1 makes a wrong guess harmless (nothing powers up), not right.
2. DMG2305UX status (or another SOT-23 P-MOSFET, Vgs(th) under 1 V, a few
   tens of mOhm at -2.5 V).
3. The Wireshark captures (section 9).
4. The case.
5. SW1: which lever position connects pins 1-2 (off). The silk says only
   POWER; mark OFF / ON once checked on a real switch.
6. Heights: 3 mm disc caps C4, C5 under DS1 (the gap is about 8.5 mm);
   the M2 standoffs must match the socket height; the tactile buttons sit
   below the display's face, so the case needs button caps (or taller
   B3F-1005 plungers).
7. GP26 is an ADC pin, and the RP2350's ADC pins aren't 5 V tolerant,
   but U2's STAT drives VBUS (5 V) once charging is done. R4 22k limits
   the current into the pin's protection diode to about 70 uA. With the
   tool switched off, the same current back-feeds the unpowered RP2350.
   That's probably harmless at this level, but confirm against the RP2350
   datasheet; a v2 could clamp it (e.g. a BAT54 to 3V3, or a divider).
8. The module outline: the footprint is gpib1's W5500-EVB-Pico2. WIZnet
   gives the W6100-EVB-Pico2 the same Pico 2 form factor and pinout, but
   its drawings are images only. CHECK the RJ45 position (it stands 5 mm
   past the right edge) on a real module, or in WIZnet's STEP file
   W6100-EVB-Pico2_V100.step, before ordering boards.
9. The W6100's MACRAW length header: its datasheet reads as if the length
   counts the frame only (the W5500's counts its own 2 bytes too), but
   doesn't say so outright. The firmware measures it (`status`: "measured",
   resyncs staying at 0). CHECK on the bare module (TESTING.md section 0).
