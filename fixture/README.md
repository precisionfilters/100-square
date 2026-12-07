# Build fixture (3D printed)

Holds any 100-square board while it's built: the board drops into a ring
that holds it by its edge and its corners, on legs both ways. Flip it over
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
  on both faces on every board. Under each corner is a **solid 7 mm pad**,
  so the board can be pressed hard from the front (seating a Pico or ICs in
  their sockets). Over each corner on the front is a **swing clip**, which
  holds the board when it's flipped.

## What it is

- **Ring:** 10 mm wide round a 100.1 mm pocket (0.3 mm gap to the board).
  It runs from 2 mm below the board's back face to 0.1 mm below its top
  face, so the clips always bear on the board. A 3 mm rib round the outside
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
- **Clips (`build_fixture_clip.stl`, 4 of them):** 3 mm thick and 6.5 mm
  wide. Each turns on an M3 screw in a boss under the ring, 3.75 mm along
  the edge from its corner.
  - **Swung in:** the clip covers 5 x 6.5 mm of the board's corner, inside
    the empty corner square.
  - **Swung out (90 degrees):** it lies on the ring, off the board.
  - The leg beside each clip stops it about 9 degrees past the corner.
  - **Swinging out, a clip sweeps 12.6 mm along the edge**, past the empty
    corner square. On **psu1** it hits the fuse holder F1, and on **io16**
    and **ui2** it brushes F81: on those boards fit the clips after the
    board, already pointing in, and unscrew them to take it out. (A clip that stays inside the corner is still to
    do.)
  - Each clip is on a different side, so all four turn the same way, like
    the corners themselves.
- **Size:** 120.1 mm square, 52.4 mm tall.
- **Resin:** 43.2 cm3 for the fixture and 0.2 cm3 per clip.

## Using it

1. Swing the clips out (psu1, io16, ui2: take them off) and drop the
   board in, front up. It goes in any of
   the four turns.
2. Swing the clips in. They should take a firm push. If they turn too
   easily, snug their screws.
3. Fit the parts from the front. The back face sits 1" up and the corner
   pads take the pressing force.
4. To keep the parts from falling out, lay a piece of foam or card on the
   parts, hold it, and flip the whole fixture. It now stands on its other
   leg ends with the back face up and 1" of room under the parts. Solder and
   clip the leads.
5. To take the board out, swing the clips out (on psu1, io16 and ui2:
   unscrew them, see above) and push the board up from
   underneath. The back is open apart from the narrow ledge.

## Hardware

| What | Qty | Notes |
|---|---|---|
| The fixture, `build_fixture.stl` | 1 | JLC3DP CBY resin, as the mount frame and the tow7 box |
| The clip, `build_fixture_clip.stl` | 4 | Same resin; order quantity 4 |
| M3 x 10 thread-forming screws (pan head) + M3 flat washers | 4 + 4 | Clip pivots, into 2.7 mm pilots (6.5 mm of thread). The washer goes **under the screw head**, on top of the clip: under the clip it would lift the clip off the board. Snug them, don't crank them: the clip should turn with a firm push. Swinging the clips works the screws a little each time: re-snug them now and then |

## Making it

```
python make_build_fixture.py         # -> build_fixture.stl, build_fixture_clip.stl
python make_build_fixture.py --png   # also build_fixture.png (needs matplotlib)
```

No CAD package needed. Like the mount frame (`../mount/`), both parts are
built as stacks of flat layers (`slab_mesh` in `../lib/csg3d.py`, using
shapely), and the script checks that each mesh is a closed shell. The script
also checks that a swung-in clip stays inside the empty corner square. Change
the dimensions at the top of the script and run it again. For example:

- `LEG`: a different height off the bench.
- `LEDGE`: a wider ledge, but keep `LEDGE + GAP` under 1.2 mm (the script
  warns).
- `GAP`: a looser or tighter pocket.
