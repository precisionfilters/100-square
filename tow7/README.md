# 100-square TOW7 v2 (7-way trailer light pass-through)

A pass-through board between a 7-way RV blade pigtail from the tow vehicle and
the trailer's light harness, with an LED on every powered line and three fused
extra outputs. Every wire lands on a 6.35 mm (1/4") quick-connect tab
(Keystone 1287-ST): crimp a female receptacle on the wire and push it on.

The circuit is the Trailer Light Interface Rev J
(`../archive/trailer_light_revJ/`), on the series 99.5 x 99.5 mm outline with
the standard M3 holes. v1 of this board used WAGO 2604 lever blocks; v2
replaced them with tabs: much cheaper, smaller, and 1 oz copper is enough.

## Files

| File | What |
|---|---|
| `tow7_gerbers.zip` | Upload to JLCPCB / PCBWay: 2 layers, 1.6 mm, 1 oz copper |
| `tow7.kicad_pcb` | Board, opens in KiCad 10 |
| `tow7_schematic.pdf`, `tow7.kicad_sch` | One-page schematic, generated from the board by `../lib/make_schematic.py` (with `centre=J1`) |
| `DESIGN.md` | How the board works: current paths, copper, indicators |
| `TESTING.md` | Checks before it goes on the trailer |
| `build_tow7.py`, `silk_tow7.py` | Regenerate the board with KiCad's Python |
| `bom_tow7.csv` | Parts list, including the receptacles and wire |
| `../lib/rv_series.pretty` | The tab footprint (`../lib/make_qc_tab_footprint.py`, from `../lib/datasheets/K75p65.pdf`) |

## Tabs

One column per line. From the top of the board: the line's LED, its IN tab,
its OUT tab straight below, and for TAIL, +12V AUX and REV the breaker and the
fused tab below that. Each IN tab's label (line, RV and STD wire colours) is
above it; the OUT and fused tabs' labels are below them.

| Tab | What |
|---|---|
| **J1-J7** | IN from the 7-way pigtail: Jn = SAE J2863 cavity n (1 GND, 2 BRAKE, 3 TAIL, 4 +12V AUX, 5 LEFT, 6 RIGHT, 7 REV) |
| **J11-J17** | OUT to the trailer lights: J1n is the same line as Jn (J13 = TAIL out, and so on) |
| **J21** | +12V AUX through **F1** (20 A auto-reset breaker) |
| **J22** | TAIL through **F2** (10 A) |
| **J23** | REV through **F3** (10 A) |
| **J31, J32** | Extra GND |

Need more than one wire on an output (several lamp grounds, say)? Fan it out
off the board with a WAGO 221-413/415 lever connector on one lead.

Each tab is labelled with its line and the two common wire-colour codes.
Colours still vary by brand, so check the pigtail with a tester first.

| Cavity | Line | RV (Hopkins / Pollak style) | Standard (4-pin based, utility trailers) |
|---|---|---|---|
| 1 | Ground | White | White |
| 2 | Electric brakes | Blue | Blue |
| 3 | Tail / running | Green | Brown |
| 4 | +12V AUX | Black | Black (sometimes red) |
| 5 | Left turn / brake | Red | Yellow |
| 6 | Right turn / brake | Brown | Green |
| 7 | Reverse / aux | Yellow | Purple |

## Wiring

- **Wire:** 12 AWG **GXL or TXL** automotive wire (SAE J1128), fine-stranded.
  Not THHN: building wire's coarse strands and insulation don't like road
  vibration or oil.
- **Receptacles:** fully insulated 1/4" (6.35 mm) female quick-connects for
  12-10 AWG, crimped with a ratchet crimper. Pull-test every crimp.
- **Strain relief:** tie the harness down to the enclosure or its cable
  glands so the wires don't hang on the tabs.
- The tabs are 11 mm apart with the blades across the columns: you pinch a
  receptacle from above and below, and each row keeps 6 mm clear on both
  sides for fingers.

## Ratings

- **Per line: 20 A continuous.** The tab and a 12 AWG receptacle are good for
  this, and each line is a 9 mm copper lane on both layers (about a 10 °C
  rise at 20 A with 1 oz copper).
- **The J1-J7 -> J11-J17 pass-throughs are not fused.** They rely on the tow
  vehicle's fuses, as before. Only the extra outputs are fused on the board:
  J21 by F1 (20 A), J22 by F2 (10 A), J23 by F3 (10 A).
- **This board draws only its LEDs**, about 5 mA per lit line, so it needs no
  12 V current figure or fuse of its own.

## Series exceptions

- **No bank headers, no 12 V input tabs.** It's a wiring board, not part
  of the ribbon-cable system: power comes from the pigtail, and GND is on
  J31/J32.
- Same outline, M3 holes and 1 oz copper as every other board, so it stacks
  and fits the same enclosure.

## Before ordering

- The tab footprint was drawn from Keystone's catalogue drawing (holes 1.4 mm
  finished; the drawing gives 1.3 mm). Check one tab drops into a printed 1:1
  copy of the top layer, or into the first board, before soldering all 19.
- Check that the ATO holder you buy matches the Littelfuse 178.6165 footprint
  and is rated for at least 20 A.

Not yet built or tested.

## Protection

tow7 is copper lanes, three auto-reset breakers and indicator LEDs; the
cases are `../BOARD_SERIES.md` section 3b.

| Connection | Protection | Results |
|---|---|---|
| J1-J7 / J11-J17 lines | 9 mm lanes on both layers (about 23 A); the vehicle's fuses; LED chain 2k2 -> 1N4148 -> LED | N1: no supply of its own; the LEDs light from the lines. N2-like (vehicle and trailer sides swapped): the board is symmetric. A line taken below GND: the 1N4148 blocks it. N3, lines swapped (left / right, brake / tail): the wrong lamps; brake magnets on TAIL blow the vehicle's tail fuse. N4: the vehicle's fuse or breaker opens |
| J2 / J12 BRAKE | D7 1N5408 from GND | The 7-way plug pulled while braking: D7 carries the magnets' current (about 12 A, dying away in tens of ms). With BRAKE and GND swapped, the brake controller sees a short and shuts down |
| J21-J23 fused outputs | F1 20 A, F2 / F3 10 A Type I auto-reset breakers | N4, J22 / J23 shorted: the vehicle's fuse usually opens first. **Known limit, J21 shorted:** a Type I breaker cycles on and off for as long as the short stays, heating the lane each time; use a Type II breaker (stays open) or a plain ATO 20 A fuse where a short is likely |
| J4 / J14 +12V AUX | the vehicle's charge-line fuse | **Known limit:** the lane survives a short only behind an ATO fuse of 30 A or less; a 40 A MAXI fuse or a breaker is too slow. GND and AUX swapped puts the two batteries in series through this lane: the same requirement |
