# TILT6 design

Six LEDs and six resistors on a bank header: a load board for fresh2's
OUT-SINK bank. Everything clever is in fresh2 (`../fresh2/DESIGN.md`,
"Level LEDs"); this file covers the panel.

```
J1 pin 1, 3 (V+) ─┬─[910R R1]─ D1 red ─> J1 pin 5  (OUT1)
                  ├─[820R R2]─ D2 green ─> pin 7   (OUT2)
                  ├─[910R R3]─ D3 red ─> pin 9     (OUT3)
                  ├─[910R R4]─ D4 red ─> pin 11    (OUT4)
                  ├─[820R R5]─ D5 green ─> pin 13  (OUT5)
                  └─[910R R6]─ D6 red ─> pin 15    (OUT6)
pins 17, 19 and the even pins: not connected
```

**Why a cross.** It reads like a bubble level and needs no reading: the
lit red points at the low side, both greens in the middle = level. A row
per axis would need its labels read. The arms are 29 mm from the centre so
the four reds are clearly apart from 5 m away; the greens sit 14 mm apart
in the middle, one per axis, labelled WIDTH and LENGTH.

**10 mm diffused LEDs.** A 10 mm diffused LED at 10 mA is easy to see in
daylight across a campsite from any angle; water-clear parts are brighter
head-on but nearly invisible from the side, where you stand at a
stabiliser jack.

**Resistors.** R = (V+ - Vf - 0.9 V) / 10 mA, 0.9 V being the ULN2803A's
drop at 10 mA; V+ is fresh2's 12 V less its D80 (about 0.4 V):

| | Vf | R | at 12.0 V in | at 14.4 V (charging) |
|---|---|---|---|---|
| red | 2.0 V | 910R | 9.6 mA | 12.2 mA |
| green (standard, 565 nm) | 2.1 V | 820R | 10.5 mA | 13.4 mA |
| green (InGaN, 525 nm) | 3.0 V | 820R | 9.4 mA | 12.3 mA |

At most two LEDs are on at once in level mode (one per axis; the greens
count). Brighter: 680R gives about 16 mA at 14.4 V, inside a 10 mm LED's
rating and the ULN2803A's, with 0.18 W in the resistor (still inside 1/4 W;
lower values need 1/2 W parts). fresh2's brightness setting (PWM) dims them
for night. The resistors run at up to 0.15 W (green, 14.4 V).

**No GND.** The board has no GND net and no copper pours: the even pins of
the series bank are left open (README "Connector").
