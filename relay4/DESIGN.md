# RELAY4 design

Four 30 A relays switched by an OUT-SINK bank (for example IO16's J1), with
the bank's other four channels passed on to a second board. There is no
controller and no firmware: it's a load board. Shared circuits:
[../DESIGN.md](../DESIGN.md).

## One channel

```
V+ (J1 pins 1,3) ──+──────────────+───────────+
                   │              │           │
              1N4001 (K to V+)  coil 144R   [2k2]
                   │              │           │
                   +──────────────+          LED
                   │                          │
J1 channel pin ────+──────────────────────────+   (sunk to GND by the
                                                  ULN2803A on the I/O board)
```

- **Coil:** the T9A's 12 V coil (144 ohm, 83 mA) sits between bank V+ and
  the channel pin. When the I/O board's ULN2803A sinks that channel, the coil
  energises and the relay closes.
- **Flyback diode** (1N4001, cathode to V+) right across the coil. When the
  driver switches off, the coil's stored energy circulates through the diode
  instead of spiking the channel line. The ULN2803A has its own clamp too,
  but that is at the far end of a ribbon cable; the local diode keeps the
  spike off the cable.
- **LED + 2k2** across the coil lights whenever the coil is energised. It
  shows what the relay is being told, not what its contacts are doing.
- **The coil sees about 11 V** (12 V minus the ULN2803A's Darlington drop).
  The relay operates at 9 V or more, so there is margin even at 10.5 V.

## Pass-through (THRU)

J1's channels 1-4 drive this board's relays. Channels 5-8 continue to J2
(THRU) as its channels 1-4, along with V+ and GND. A second relay4 plugged
into THRU switches them. One 8-channel bank, two boards, no settings.

## Power

- **D1** (1N5822, 3 A Schottky) in series with the 12 V input (J5) protects the
  board from reversed polarity and feeds V+. V+ also goes out on J1/J2 pins 1
  and 3, so the bank, the coils and a second board share one supply: the
  ribbon joins this board's V+ to the I/O board's V+ (each behind its own
  1N5822). Normally leave this board's J5 / J50 unconnected: the I/O
  board's bank powers the coils, which are that bank's load and already in
  its 12 V maximum. If J5 is fed as well, the two feeds share the coil
  current and relay4's feed also powers the I/O board (its Pico included),
  so feed one board per ribbon group, fused for the group's total
  (`../BOARD_SERIES.md` section 3).
- **Current:**
  - per relay: 83 mA coil + 4.5 mA LED
  - this board: about 0.35 A
  - with a second board on THRU: about 0.7 A
  - **fuse 2 A** (1.5 x 0.7 A, rounded up to a blade value)
- **The ULN2803A at the far end** carries each coil's 83 mA (well inside its
  300 mA per channel), so four coils add 0.33 A to that bank's 1 A budget.

## Contacts and load wiring

- **Loads connect to the 6.35 mm quick-connect tabs** on the relay body, not
  through the PCB. The board's contact pins are soldered for mechanical
  strength only and sit 3.2 mm clear of every other copper feature: 30 A
  never flows through the PCB.
- **Ratings (TE T9A, normally-open contacts):** 20 A at 28 VDC resistive,
  30 A at 240 VAC general purpose. Motors, pumps and lamps have inrush and
  arcing: plan on much less than the resistive figure for DC motors.
- **Fuse every load circuit** for its wire size, as close to the battery as
  practical.

## Footprint

The footprint is generic for the T9A PCB family (termination codes 1 and 2).
All three contact holes are present, so SPST-NO, SPST-NC and SPDT versions
fit; single-throw relays leave one hole empty. It was drawn from the TE
datasheet in `../lib/datasheets/`.
