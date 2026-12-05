# Mounting frame (3D printed)

Slides any 100-square board into a slotted enclosure, or screws it down to
plywood or any flat panel through holes in its guides. Every board in the
series has the same 99.5 mm outline and M3 holes 4.0 mm in from each edge
(`../BOARD_SERIES.md`), so one frame fits them all.

![the frame, and with a board on it](mount_frame.png)

## What it is

An open X braced by a square, not a plate, to keep the print cheap:
material goes only where it carries something.

- **Two diagonal bars** (6 mm wide, 4 mm tall) run between the board's four
  corner holes, each with a 2.4 mm rib along its top up to 8 mm (a
  T-section, several times stiffer than the flat bar), staying 4 mm under
  the board.
- **A square web** of 4 x 4 mm bars from stud to stud, under the board's
  hole lines, closes the X: the studs can't move relative to each other, so
  the board's holes always line up. 5 mm fillets fill the inside corners
  where the bars cross and meet the stud pads.
- **Four studs** under the board's holes: 7.5 mm across (inside the series'
  4 mm-radius keep-out round each hole), on a pad, with a 45-degree fillet at
  the foot. The board's underside sits **12 mm** above the frame's bottom
  face: room for clipped leads, tc4's underside chips, and air.
- **Two guides** (the ears) run the board's full length along its left and
  right edges, flat at the bottom of the frame. They're **1.6 mm thick**,
  like a PCB, so they fit slots made for 1.6 mm boards, and reach **16 mm
  past the board edge**, so the enclosure walls stand clear of the board. A
  45-degree lead-in at each end finds the slot.
- **Four panel-screw holes**, two in each guide, 7 mm out from the board
  edge and 8 mm in from the guide's ends (113.5 x 83.5 mm centres). The
  screws go in and out with the board fitted. In a slotted enclosure,
  leave them empty.
- Overall **131.5 x 99.5 mm**, **22.5 cm3 of resin**.

The hole pattern is square, so the board can be screwed on in any of four
turns. In an enclosure, pick the one that puts its plug-in edges (tabs,
sockets, banks you'll unplug) at the open ends, not against the walls.
Nothing in the frame stops it sliding: the enclosure's end panels or lid
hold it in place.

## Hardware

| What | Qty | Notes |
|---|---|---|
| The frame, `mount_frame.stl` | 1 | JLC3DP CBY resin, as the tow7 box. Prints flat, guides down |
| M3 x 10 thread-forming screws (pan head) | 4 | Board to frame, into 2.7 mm pilots 11 mm deep. M3 x 10 self-tappers for plastic also work |
| #8 washer-head wood screws | 4 | Panel mounting only: frame to panel, through 4.6 mm holes in the guides. 1/2" long into 1/2" plywood or thicker. A pan head with a washer, or M4 machine screws, fit the same holes |

The guides are only 1.6 mm thick where the panel screws go through, so use
washer heads (or a washer) to spread the load, and snug the screws, don't
crank them. Don't use countersunk heads: they wedge the resin apart. Snug
the board screws too: the pilots are in plastic.

## Making it

```
python make_mount_frame.py       # -> mount_frame.stl (under a second)
```

No CAD package needed. The frame is a stack of flat layers, so it's built
layer by layer from 2D outlines (`slab_mesh` in `../lib/csg3d.py`, using
shapely); the stud fillets come out as 0.25 mm steps. The script checks
that the mesh is a closed shell, which the slicer and the print quote need.
Change the dimensions at the top of the script (stud height, screw size,
bar size, and `GUIDE_T` / `GUIDE_OUT` to suit the enclosure's slots) and run
it again.
