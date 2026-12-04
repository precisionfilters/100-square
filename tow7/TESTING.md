# TOW7 power-up and test

This board has no electronics to power up beyond its LEDs, so the common
steps in [../TESTING.md](../TESTING.md) reduce to C1 (bare board) and C2
(assembled). Circuits: [DESIGN.md](DESIGN.md).

## Bare board

- [ ] **First board:** a 1287-ST tab drops into its holes with no force, and
      a crimped receptacle pushes on and pulls off cleanly.
- [ ] No lane is shorted to its neighbour: Jn to J(n+1) open, for n = 1-6.
- [ ] Each Jn to J1n: under 0.1 ohm (most meters read their own lead
      resistance here).

## Assembled, no breakers fitted

- [ ] Every tab upright and fully seated, solder filling both holes.
- [ ] LED and diode orientation: the cathode (flat side, short lead) is on
      the square pad.
- [ ] Bench supply at 12 V, limit 100 mA, negative to J1 (GND). Touch + to
      each of J2-J7 in turn: that line's LED lights and draws about 5 mA.
      Nothing else lights.
- [ ] Same at J12-J17: + on each lights the same LED (the lanes run both ways).
- [ ] + on J24 (breakaway): the blue BRAKE LED lights; J2 and J12 read +12 V.
- [ ] Reverse polarity: + on GND and - on a line: no LED lights, and the
      current is near zero (the 1N4148 blocks it).

## Breakers

- [ ] Fit F1-F3. + on J4: J21 reads +12 V. + on J3: J22 reads +12 V. + on J7:
      J23 reads +12 V.
- [ ] Optional: a 12 V lamp from each fused tab to J31 lights.

## On the trailer

- [ ] Check every pigtail wire with a tester before connecting: colours vary
      by brand.
- [ ] Pull-test every crimped receptacle; every receptacle fully pushed on.
- [ ] With the tow vehicle connected: tail lights on -> green LED; each turn
      signal -> its amber LED flashes; brake pedal -> blue LED (and the brake
      controller's manual lever brightens it); reverse -> white LED.
- [ ] Run the trailer lights for 30 minutes: no tab, lane, breaker socket or
      receptacle is more than warm to the touch.
- [ ] Breakaway (trailer parked, wheels chocked, tow vehicle unplugged):
      pull the breakaway pin: the blue LED lights and the brakes hold. Put
      the pin back straight away (the magnets drain the battery).

## Protection

No electronics to protect beyond the LED chains and D7; most cases end at
the vehicle's own fuses (README, Protection).

- [ ] **D7 (brake flyback):** diode test from J31 (GND, red lead) to J2
      (BRAKE): about 0.5-0.7 V forward; the other way round: open. A
      reversed D7 would short the brake line.
- [ ] **A line below GND** (the "Reverse polarity" step above): no LED, no
      current.
- [ ] **Vehicle and trailer sides swapped:** + on J12-J17 lights the same
      LEDs as on J2-J7 (the "Assembled" step): the board doesn't care.
- [ ] Don't short J21 (20 A breaker) on purpose: a Type I breaker cycles
      for as long as the short stays (the known limit).
