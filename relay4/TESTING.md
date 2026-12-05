# RELAY4 power-up and test

There is no firmware: you can test it with a 12 V supply and a jumper wire.
Do common steps C1-C2 in [../TESTING.md](../TESTING.md) first. Circuits:
[DESIGN.md](DESIGN.md).

## Power

- [ ] 12 V on J5, current limit 500 mA: idle current about 0 mA (nothing is
      on).
- [ ] V+ on J1 pins 1 and 3 (and J2 pins 1 and 3): 11.6-11.8 V (12 V minus
      the 1N5822's drop).
- [ ] Reversed supply (current-limited): no current, D1 blocks it.

## Each relay (no I/O board needed)

- [ ] Jumper J1 pin 5 (channel 1) to an even pin (GND): K1 clicks, its LED
      lights, and current rises by about 88 mA.
- [ ] Meter across K1's tabs (common to normally open): continuity while
      held, open when released. The release click is crisp.
- [ ] Repeat on pins 7, 9, 11 for K2-K4.
- [ ] All four on: about 350 mA total.

## Pass-through

- [ ] Continuity: J1 pin 13 to J2 pin 5, J1 15 to J2 7, J1 17 to J2 9,
      J1 19 to J2 11. J1 pins 1/3 to J2 pins 1/3 (V+). Even pins all GND.
- [ ] With a second relay4 on J2: jumpering J1 pin 13 to GND clicks the
      second board's K1.

## With an I/O board

- [ ] Ribbon from IO16 J1 to J1 here. Power both from one 12 V supply (feed
      it to one J5 only). `S 1 1` ... `S 4 1` on IO16 click K1-K4.
- [ ] Load test: a real load on one relay's tabs (fused for its wire)
      switches on and off with no chatter.

## Protection

relay4 has no Pico, so only the 12 V parts of common step C7 apply.

- [ ] **N2:** reversed supply at J5 / J50: no current (D1), as in "Power"
      above. With a driver board on the ribbon and only relay4 reversed,
      limit 500 mA: the supply runs into its limit through the ribbon's GND
      (in use, relay4's 12 V fuse blows); the ribbon stays cool.
- [ ] **N1:** relay4's 12 V off, the I/O board on and switching its outputs:
      the relays click, powered from the I/O board's bank V+ through the
      ribbon; J5 reads 0 V (D1 blocks); nothing gets warm.
- [ ] **N4, a channel pin held on GND for 10 minutes** at 14.6 V (the
      highest charging voltage): that relay stays on; its coil gets warm but
      not too hot to touch.
- [ ] **N4, V+ (J1 pin 1) shorted to GND**, limit 500 mA: the supply runs
      into its limit; D1 and the tracks stay cool. In use, the feeding
      board's fuse blows.
