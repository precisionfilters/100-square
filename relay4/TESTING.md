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
