# TILT6 test

No firmware on this board. Do common steps C1-C2 in [../TESTING.md](../TESTING.md)
first. Circuits: [DESIGN.md](DESIGN.md).

## Before power

- [ ] Each LED the right way round: the flat side / short lead (cathode)
      in the **square pad**. Red at D1, D3, D4, D6; green at D2, D5.
- [ ] Ohmmeter: J1 pin 1 to pin 3: 0 ohm. Every even pin and pins 17, 19
      open to everything.

## On the bench (12 V supply, no fresh2)

- [ ] 12 V + on J1 pin 1, current limit 50 mA. Touch the supply's - lead
      to pin 5: D1 lights, about 11 mA ((12 V - 2.0 V) / 910R: no ULN2803A
      drop on the bench). Then pins 7, 9, 11, 13, 15:
      D2-D6, each the colour and arm in README "The LEDs".
- [ ] The - lead on an even pin, or on 17 / 19: nothing lights.

## On fresh2

- [ ] Ribbon from fresh2 J1 to tilt6 J1. fresh2 `L 2`, `O 3F`: all six on;
      `O 0`: all off; `L 1`: level mode.
- [ ] Setting up the sides: README "Setting it up". With fresh2's board
      tilted by hand on the bench, each red lights on the side you lowered.
- [ ] `SET 16 20`: all lit LEDs dim, no visible flicker. `SET 16 100`.
