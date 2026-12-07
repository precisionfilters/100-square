# Build fixture (3D printed)

Holds any 100-square board while it's built: the board drops into a ring
that holds it by its edge, and four M3 screws through its own corner holes
hold it down onto solid corner pads. The ring stands on legs both ways. Flip it over
and it stands either way up with the board's face **1" (25.4 mm) off the
bench**. Both faces stay open from edge to edge apart from the four
corners. Every board in the series has the same 99.5 mm outline
(`../BOARD_SERIES.md`), so one fixture fits them all.

![the fixture with a board, and one corner from above](build_fixture.png)

## Why it holds the board where it does

Measured on every board's layout (2026-12-07):

- **Front face, along the edges:** parts come right up to the edge
  (ohm1's banana sockets 0.01 mm, the Pico 0.34 mm, the box headers
  0.54-0.69 mm), and tc4's thermocouple sockets and lps1's regulator
  overhang it. Nothing can lie on the front
  along the edges, so the ring's top stops 0.1 mm below the board's top
  face. Parts that overhang pass over it.
- **Back face, along the edges:** no pad is closer than 1.20 mm to an edge
  (lps1 1.20, psu1 1.25, ui2 1.36, ohm1 1.70; 2.15 mm or more on the rest).
  A **0.8 mm ledge**, 2 mm deep, runs under the board's edge all the way
  round and clears them all, even with the board pushed across the 0.3 mm
  gap. Flipped, that ledge is a 2 mm wall about 0.5 mm from those closest
  pads (lps1 U1, psu1 Q11, ui2 D81 / D82): angle the iron away from it.
- **Corners:** an 8.4 mm square at each corner, round the M3 hole, is empty
  on both faces on every board. Under each corner is a **solid 7.5 mm pad**,
  so the board can be pressed hard from the front (seating a Pico or ICs in
  their sockets), and the board is **screwed down into the pads** through
  its own M3 holes, so it stays put when flipped.
- **Screw heads (front):** the nearest part to any corner hole's centre is
  4.42 mm away (io16 and ui2 F81; psu1 F1 4.61 mm, relay4 D1 5.16 mm, the
  rest 5.7 mm or more). An M3 pan head is 2.8 mm in radius, so it clears
  every board by 1.6 mm or more, even with a 7 mm washer (3.5 mm radius).
  Only GND stitching vias (flat copper, 2.6-3.0 mm from the hole) sit under
  the head.
- **Corner pads (back):** the nearest back pad is 1.62 mm from the 7.5 mm
  pad (io16 and ui2 F81; ohm1 2.43 mm, psu1 2.50 mm, bat1 and tc4 2.57 mm,
  the rest 2.9 mm or more), so leads poking through miss it. On io16 and ui2, angle the iron
  away from the pad when soldering F81.

## What it is

- **Ring:** 10 mm wide round a 100.1 mm pocket (0.3 mm gap to the board).
  It runs from 2 mm below the board's back face to 0.1 mm below its top
  face, so parts that overhang the edge pass over it. A 3 mm rib round the outside
  goes down to 6 mm below the back face for stiffness. It stays 7 mm out
  from the board, out of the soldering iron's way.
- **Legs:** four, 10 x 10 mm, at the ring's corners. They reach from 25.4 mm
  below the back face to 25.4 mm above the front face, with 1 mm chamfered
  feet. A flipped board stands on the legs, not on its parts, as long as
  no part stands taller than 25.4 mm. Measured from the 3D models, every
  board's parts are 17 mm or less except:

  | Board | Tallest part | Height | Leg needed |
  |---|---|---|---|
  | relay4 | T9A relays, with their quick-connect tabs | 33.9 mm | `LEG = 36` |
  | lps1 | C1 / C2 snap-in capacitors | 45-50 mm (`../lps1/README.md`) | `LEG = 52` |
  | dc3 | OAR3 shunts | 25.4 mm (from the model) | `LEG = 27` |
  | psu1 | TO-220 on its heatsink | about 25 mm (no model) | `LEG = 27` |

  Not checked (no 3D model): fuse holders with a fuse fitted (lps1, psu1,
  tow7), ohm1's banana sockets and buzzer, the 1287-ST tabs. Print a
  longer-legged copy for those boards, or check before flipping.
- **Corner pads:** 7.5 mm square, from the board's back face down to
  9 mm below it, joined to the ring and the legs. Each has a 2.7 mm pilot
  right through it under the board's hole: an M3 x 10 thread-forming screw
  gets 8.4 mm of thread after the 1.6 mm board. The pilot is open at the
  bottom, so resin drains out of it and the screw can't bottom out.
- **Screwdriver room:** each screw is 4.3 mm from the legs' inside faces,
  and the legs stand 25.4 mm above the board. Any ordinary driver goes
  straight down between them; a stubby one with a fat handle won't reach.
- **Size:** 120.1 mm square, 52.4 mm tall.
- **Resin:** 46.0 cm3.

## Using it

1. Drop the board in, front up. It goes in any of the four turns.
2. Screw it down at the four corners. Snug the screws, don't crank them:
   they're forming threads in resin.
3. Fit the parts from the front. The back face sits 1" up and the corner
   pads take the pressing force.
4. To keep the parts from falling out, lay a piece of foam or card on the
   parts, hold it, and flip the whole fixture. It now stands on its other
   leg ends with the back face up and 1" of room under the parts. Solder and
   clip the leads.
5. To take the board out, take out the four screws and push the board up
   from underneath. The back is open apart from the narrow ledge and the
   corner pads.

## Hardware

| What | Qty | Notes |
|---|---|---|
| The fixture, `build_fixture.stl` | 1 | JLC3DP CBY resin, as the mount frame and the tow7 box |
| M3 x 10 thread-forming screws (pan head) | 4 | Board to the corner pads, into 2.7 mm pilots (8.4 mm of thread). The same screws as the mount frame. Each board in and out works the threads a little: if one stops gripping, an M3 x 12 bites fresh plastic |

## Making it

```
python make_build_fixture.py         # -> build_fixture.stl
python make_build_fixture.py --png   # also build_fixture.png (needs matplotlib)
```

No CAD package needed. Like the mount frame (`../mount/`), it's built as
a stack of flat layers (`slab_mesh` in `../lib/csg3d.py`, using
shapely), and the script checks that the mesh is a closed shell. It also
prints the screw clearances (head to the nearest part, pilot wall). Change
the dimensions at the top of the script and run it again. For example:

- `LEG`: a different height off the bench.
- `LEDGE`: a wider ledge, but keep `LEDGE + GAP` under 1.2 mm (the script
  warns).
- `GAP`: a looser or tighter pocket.
- `CORNER_PAD`: keep it within the 8.4 mm corner square (the script warns).
