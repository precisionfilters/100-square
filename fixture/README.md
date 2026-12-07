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

- **Front face, along the edges:** the Pico, the box headers and the bus
  connectors come within 0.3-0.7 mm of the edge, and tc4's thermocouple
  sockets and lps1's regulator overhang it. Nothing can lie on the front
  along the edges, so the ring's top stops 0.1 mm below the board's top
  face. Parts that overhang pass over it.
- **Back face, along the edges:** no pad is closer than 1.25 mm to an edge
  (lps1, psu1, ui2; 1.75 mm or more on the rest). A **0.8 mm ledge**, 2 mm
  deep, runs under the board's edge all the way round and clears them all.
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
  no part stands taller than 25.4 mm. Check the tallest part on a board
  (relays, a Pico in its sockets) before you flip it, and raise `LEG` if
  needed.
- **Clips (`build_fixture_clip.stl`, 4 of them):** 3 mm thick and 6.5 mm
  wide. Each turns on an M3 screw in a boss under the ring, 3.75 mm along
  the edge from its corner.
  - **Swung in:** the clip covers 5 x 6.5 mm of the board's corner, inside
    the empty corner square.
  - **Swung out (90 degrees):** it lies on the ring, off the board.
  - The leg beside each clip stops it about 12 degrees past the corner.
  - Each clip is on a different side, so all four turn the same way, like
    the corners themselves.
- **Size:** 120.1 mm square, 52.4 mm tall.
- **Resin:** 43.2 cm3 for the fixture and 0.2 cm3 per clip.

## Using it

1. Swing the clips out and drop the board in, front up. It goes in any of
   the four turns.
2. Swing the clips in. They should take a firm push. If they turn too
   easily, snug their screws.
3. Fit the parts from the front. The back face sits 1" up and the corner
   pads take the pressing force.
4. To keep the parts from falling out, lay a piece of foam or card on the
   parts, hold it, and flip the whole fixture. It now stands on its other
   leg ends with the back face up and 1" of room under the parts. Solder and
   clip the leads.
5. To take the board out, swing the clips out and push the board up from
   underneath. The back is open apart from the narrow ledge.

## Hardware

| What | Qty | Notes |
|---|---|---|
| The fixture, `build_fixture.stl` | 1 | JLC3DP CBY resin, as the mount frame and the tow7 box |
| The clip, `build_fixture_clip.stl` | 4 | Same resin; order quantity 4 |
| M3 x 10 thread-forming screws (pan head) + M3 flat washers | 4 + 4 | Clip pivots, into 2.7 mm pilots (7 mm of thread). Snug them, don't crank them: the clip should turn with a firm push |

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
- `LEDGE`: a wider ledge, but keep it under 1.25 mm.
- `GAP`: a looser or tighter pocket.
