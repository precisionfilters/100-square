# TOW7 design

How the trailer light board works and why it's laid out the way it is. The
circuit is unchanged from the Trailer Light Interface Rev J
(`../archive/trailer_light_revJ/`); v2 puts every wire on a quick-connect tab.

```
 Jn IN tab ──── 9 mm lane, both layers ──── J1n OUT tab      (n = 1-7, not fused)
     │
     └── 2k2 ── 1N4148 ──► LED ── GND                         (lines 2-7)

 J4 +12V AUX ── F1 20 A ── J21      J3 TAIL ── F2 10 A ── J22      J7 REV ── F3 10 A ── J23
 J2 BRAKE ── lane ── J12, D7 ── J24 (breakaway switch output)
 GND (J1, J11) ── pour ── J31, J32
```

## 1. Why quick-connect tabs

- **Cost and space.** A Keystone 1287-ST tab costs a fraction of a lever
  block pole and takes 3.7 x 8.5 mm of board.
- **No wire room.** The wire leaves the tab straight up, so the board needs
  no clear area in front of each terminal. v1 lost most of the board to it.
- **Vibration.** A crimped receptacle on a tab is how vehicles connect high
  current; soldering 12 AWG wire straight to the board would need careful
  strain relief instead.
- **One terminal size for the series.** relay4's relays use the same 6.35 mm
  tabs, so one crimper and one receptacle type cover both boards.

The tab has two legs 5.08 mm apart in line with the blade; the 1287-ST's lanced
foot keeps it upright while soldering (Keystone catalogue page in
`../lib/datasheets/K75p65.pdf`). Holes are 1.4 mm finished, a little over the
catalogue's 1.3 mm, because the leg's diagonal is about 1.4 mm. Pads are
2.8 mm.

## 2. Lanes

Each line has its own column, 11 mm apart. The IN tab and OUT tab sit in the
column 15.5 mm apart, joined by a 9 mm copper lane on both layers (2 mm gaps
between lanes).

**Finger room.** The tabs lie with the blade across the column, so you pinch
a receptacle (8.5 mm along the blade, 6.5 mm across) from above and below.
Every row keeps 6 mm of free board above and below its receptacles, and
neighbours in a row are 2.5 mm apart:

| Rows (tab centres) | What's in the gaps |
|---|---|
| LEDs, y 2-19 | end above the IN row's grip zone |
| IN y 29, OUT y 44.5 | the IN and OUT grip zones share the 9 mm between them |
| breakers and D7, y 54-75 | between the OUT row's and the bottom row's grip zones |
| fused / breakaway / extra GND, y 85.5 | grip zone below runs to y 95 |

F1 and F2 (neighbouring columns) are each moved 1.5 mm away from the other,
pads still inside their lanes, leaving 7 mm between their bodies to pull a
breaker. `../lib/check_connector_room.py tow7` checks the tabs: 0 problems.

**Current:** by the IPC-2221 chart, two 9 mm layers of 1 oz copper carry 20 A
with about a 10 °C rise, so 1 oz (the series standard) is enough. The
limit is the tab: Keystone rates the 1287-ST at **15 A**, so each line is
rated 15 A continuous. v1 needed
2 oz because its 5 mm pole pitch left only 4 mm lanes.

## 3. Fused outputs

TAIL, +12V AUX and REV carry on down their own columns: the lane runs past
the OUT tab to the breaker's input, and a second 9 mm lane runs from the
breaker's output to the fused tab. Nothing crosses anything, so every
high-current path is a full 9 mm wide on both layers. A check script confirmed
each one is carried by zone copper in one piece.

| Output | From | Breaker |
|---|---|---|
| J21 | +12V AUX (cavity 4) | F1, 20 A |
| J22 | TAIL (cavity 3) | F2, 10 A |
| J23 | REV (cavity 7) | F3, 10 A |

**Breakers:** ATO/ATC blade sockets (Littelfuse 178.6165 footprint) stand
upright in their column and take any blade. Type I auto-reset breakers trip
on overload and reset once they cool, so a shorted lamp doesn't leave the
output dead. An ordinary blade fuse fits too.

## 4. Ground

GND (cavity 1) is J1 -> J11 like any other line. The GND pour fills every
spare area on both layers, joining it to the extra GND tabs J31/J32 and to
every LED's cathode.

## 5. Line indicators

Each powered line has its own indicator, standing just above its IN tab:
line -> 2k2 -> 1N4148 -> LED -> GND.

    I = (13.8 V - 0.7 V - 2 V) / 2k2 = 5 mA     (LED lit, 13.8 V charging)
    I = (24 V - 0.7 V - 2 V) / 2k2 = 9.7 mA     (24 V jump start: still under 20 mA)

- **The 1N4148** blocks reverse voltage (a reversed or negative line),
  which would otherwise exceed an LED's 5 V reverse rating.
- **D7, 1N5408 from GND to BRAKE.** Brake magnets are large inductors (four
  magnets carry about 12 A). Brake controllers have their own freewheel
  diode, but if the 7-way plug is pulled while braking, the controller is
  gone and the magnets' current has to go somewhere: without D7 it would
  drive BRAKE hundreds of volts negative, past the 1N4148's 100 V, into the
  LED. D7 (3 A, 200 A surge) carries it for the few tens of milliseconds it
  takes to die away, and holds BRAKE at about -1 V. **Known limit:** most
  brake controllers drive the magnets with PWM, and in each off-time the
  magnets' current freewheels through whichever diode is closest. D7 sits
  at the magnets, so it carries much of that current while the brakes are
  on: on average I x D x (1 - D), about 3 A for two axles at half braking
  and up to 5 A for three, around the 1N5408's 3 A rating. It is fine for
  normal stops; on long downgrades with the brakes held, a 6 A diode
  (6A10) in the same holes runs cooler (DO-201AD-size body, check the
  leads fit the 1.4 mm holes). It lies across the BRAKE lane's left
  edge (cathode in the lane, anode on the GND pour), so the lane can run
  on down to J24.
- **J24, the breakaway switch's output.** The BRAKE lane runs on past D7
  to a third BRAKE tab at the bottom of its column, where the extra GND J32
  used to be (J32 moved under the LEFT column). The breakaway battery drives
  the magnets through it (12-20 A while the switch is pulled, past the
  tab's 15 A rating for a three-axle trailer, but only until the
  breakaway battery runs down or the pin is reset); D7 is
  reverse-biased then and the BRAKE LED lights.
- **Colours:** brake blue, tail green, +12V AUX red, turns amber, reverse
  white.
- **GND has no LED:** any lit LED proves the ground connection.
- **The brake LED glows dimmer or brighter** with the brake controller's PWM
  output.
