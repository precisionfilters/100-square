"""3D-printable mounting frame for any 100-square board: slides into a
slotted enclosure, or screws down to plywood (or any flat panel) through
holes in its guides. Every board in the series has the same 99.5 mm outline
and M3 holes at 4.0 mm from each edge, so one frame fits all.

    python make_mount_frame.py       -> mount_frame.stl

Made only where it is needed, to keep the print cheap:

- Two straight bars (an X), 6 mm wide and 4 mm tall, run diagonally between
  the board's four corner holes, each with a 2.4 mm rib along its top to
  8 mm (a T-section, several times stiffer than the flat bar; 4 mm under
  the board).
- A square of 4 x 4 mm bars from stud to stud, under the board's hole lines,
  closes the X: the studs can't move relative to each other, so the board's
  holes always line up.
- 5 mm in-plane fillets where the bars cross and meet the stud pads: no sharp
  inside corners to start a crack.
- Studs: 7.5 mm (inside the series' 4 mm-radius keep-out round each hole),
  8 mm tall on a 6 mm-radius pad, with a 1.5 mm 45-degree fillet at the foot.
  The board's underside sits 12 mm above the frame's bottom face: room for
  clipped leads, tc4's underside chips, and air.
- Two flat guides (the ears) run the board's full length along its left and
  right edges, at the bottom of the frame. They're 1.6 mm thick, like a PCB,
  so they fit slots made for 1.6 mm boards, and reach 16 mm past the board
  edge, so the enclosure walls stand clear of it; a 45-degree lead-in at
  each end finds the slot. Set GUIDE_T and GUIDE_OUT to suit the enclosure.
- Two panel-screw holes in each guide, 7 mm out from the board edge, so the
  screws go in and out with the board fitted. The guide is thin: use
  washer-head screws (or a washer) and snug them, don't crank them.
- Board screws: M3 x 10 thread-forming into 2.7 mm pilots (11 mm deep).
- The hole pattern is square, so the board can go on in any of four turns:
  pick the one that puts its plug-in edges at the enclosure's open ends.
- Sized for JLC3DP CBY resin, like the tow7 box. Prints flat, guides down.

Built as a stack of flat layers (../lib/csg3d.py slab_mesh, with shapely for
the 2D outlines): fast and exact for a flat part; the stud fillets become
0.25 mm steps. The mesh is checked to be a closed shell, which the slicer and
the print quote need.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "lib"))
from csg3d import check, slab_mesh, weld_and_fix, write_stl  # noqa: E402
from shapely.affinity import scale  # noqa: E402
from shapely.geometry import LineString, Point, Polygon  # noqa: E402
from shapely.ops import unary_union  # noqa: E402

# ------------------------------------------------------------------ dimensions (mm)
PCB = 99.5                 # series outline
HOLE = PCB / 2 - 4.0       # hole centres from the board centre (45.75): 4.0 mm in from each edge
BAR_W, BAR_H = 6.0, 4.0    # the two diagonal bars
STUD_D, STUD_H = 7.5, 8.0  # above the bar top
STUD_FILLET = 1.5
FILLET_STEP = 0.25
PAD_R = 6.0                # bar widened under each stud
PILOT_D, PILOT_DEPTH = 2.7, 11.0
RIB_W, RIB_TOP = 2.4, 8.0  # web along the top of each diagonal bar (4 mm under the board)
JOINT_FILLET = 5.0         # in-plane fillet radius at the bar crossing and the pads
SQUARE_W = 4.0             # stud-to-stud bars under the board's hole lines (BAR_H tall)
GUIDE_T = 1.6              # guides: as thick as a PCB, for slots made for 1.6 mm boards
GUIDE_OUT = 16.0           # guide edge past the board edge (the enclosure's slots take part of it)
GUIDE_LEAD = 2.0           # 45-degree lead-in at each end of a guide
SCREW_HOLE_D = 4.6         # #8 wood screw or M4
SCREW_X_OUT = 7.0          # panel-screw centre past the board edge
SCREW_Y_IN = 8.0           # panel-screw centre in from the guide's end

STUDS = [(sx * HOLE, sy * HOLE) for sx in (-1, 1) for sy in (-1, 1)]
SCREW_X, SCREW_Y = PCB / 2 + SCREW_X_OUT, PCB / 2 - SCREW_Y_IN
SCREWS = [(sx * SCREW_X, sy * SCREW_Y) for sx in (-1, 1) for sy in (-1, 1)]
BOARD_UNDERSIDE = BAR_H + STUD_H


def circle(x, y, r, n=48):
    return Point(x, y).buffer(r, quad_segs=n // 4)


ARMS = [((-HOLE, -HOLE), (HOLE, HOLE)), ((-HOLE, HOLE), (HOLE, -HOLE))]   # stud to stud


def square_web():
    sq = LineString([(-HOLE, -HOLE), (HOLE, -HOLE), (HOLE, HOLE), (-HOLE, HOLE), (-HOLE, -HOLE)])
    return sq.buffer(SQUARE_W / 2, cap_style="flat", join_style="mitre")


def guides():
    """Two flat tongues along the left and right edges, full board length, at
    the bottom of the frame: they slide in the enclosure's slots."""
    x0, x1, y1, c = HOLE - SQUARE_W / 2, PCB / 2 + GUIDE_OUT, PCB / 2, GUIDE_LEAD
    right = Polygon([(x0, -y1), (x1 - c, -y1), (x1, -y1 + c), (x1, y1 - c), (x1 - c, y1), (x0, y1)])
    return unary_union([right, scale(right, -1, 1, origin=(0, 0))])


BASE = unary_union([LineString(a).buffer(BAR_W / 2, cap_style="flat") for a in ARMS]
                   + [square_web()] + [circle(x, y, PAD_R) for x, y in STUDS])
BASE = BASE.buffer(JOINT_FILLET, quad_segs=8).buffer(-JOINT_FILLET, quad_segs=8)   # fill the inside corners
GUIDES = guides()
RIBS = unary_union([LineString(a).buffer(RIB_W / 2, cap_style="flat") for a in ARMS])
SCREW_HOLES = unary_union([circle(x, y, SCREW_HOLE_D / 2, 32) for x, y in SCREWS])
PILOTS = unary_union([circle(x, y, PILOT_D / 2, 24) for x, y in STUDS])
PILOT_Z0 = BOARD_UNDERSIDE - PILOT_DEPTH
ZS = sorted({0.0, GUIDE_T, PILOT_Z0, BAR_H, RIB_TOP, BOARD_UNDERSIDE}
            | {BAR_H + FILLET_STEP * k for k in range(round(STUD_FILLET / FILLET_STEP) + 1)})


def section(z):
    """The frame's cross-section at height z."""
    if z < BAR_H:
        g = BASE.union(GUIDES) if z < GUIDE_T else BASE
    else:
        r = STUD_D / 2 + max(0.0, STUD_FILLET - (z - BAR_H))      # 45-degree fillet, in steps
        g = unary_union([circle(x, y, r) for x, y in STUDS] + ([RIBS] if z < RIB_TOP else []))
    g = g.difference(SCREW_HOLES)
    return g.difference(PILOTS) if z > PILOT_Z0 else g


def main():
    width = PCB + 2 * GUIDE_OUT
    print(f"frame {width:.1f} mm across the guides, {PCB:.1f} mm long; guides {GUIDE_T:.1f} mm thick, "
          f"{GUIDE_OUT:.1f} mm past each board edge; board underside {BOARD_UNDERSIDE:.1f} mm above the "
          f"frame's bottom face; panel screws on {2 * SCREW_X:.1f} x {2 * SCREW_Y:.1f} mm centres")
    verts, faces = weld_and_fix(slab_mesh(ZS, section))
    bad, vol = check(verts, faces)
    write_stl(os.path.join(HERE, "mount_frame.stl"), "mount_frame", verts, faces)
    print(f"mount_frame.stl: {len(faces)} triangles, {'closed shell' if bad == 0 else f'{bad} OPEN EDGES'}, "
          f"{vol / 1000:.1f} cm3")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
