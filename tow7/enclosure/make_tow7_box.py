"""Basic 3D-printable box for the tow7 board: base + flat lid, as STL files
for an online quote. Sized for JLC3DP CBY resin (SLA, tougher and less
brittle than 9600: 12-20 % elongation, heat deflection 72-80 C), and still
avoids sharp inside corners and thin bosses.

    python make_tow7_box.py          -> tow7_box_base.stl, tow7_box_lid.stl

Base: 237 mm left to right (twice the snug width: room for the cables between
each entry and the board), 3 mm walls and floor, 4 mm 45-degree fillets where
the walls meet the floor, the board centred on four 9 mm studs, 12 mm tall with a 3 mm 45-degree fillet at
the foot, at its M3 holes
(2.7 mm pilot holes for M3 thread-forming screws), one 25.5 mm cable entry in
the left wall and one in the right (M25 cable gland, or a PG16 / 1" grommet),
six 9 mm lid-screw posts (four corners and the middle of each long wall, so
the lid holds the long walls' top edges), and two ribbed mounting ears on each
end wall, either side of the cable entry (5.5 mm holes for M5 / #10 screws).
Lid: 3.5 mm plate with 3.4 mm clearance holes and a locating lip all round.

No CAD package needed: the solids are made with ../../lib/csg3d.py (a small
BSP CSG), then checked to be watertight.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "lib"))
from csg3d import box, check, cone_z, cyl, prism, run_big_stack, triangles, weld_and_fix, write_stl  # noqa: E402

# ------------------------------------------------------------------ dimensions (mm)
PCB = 99.5                 # series outline
PCB_HOLE = 4.0             # hole centres 4 mm in from each edge
WALL = 3.0
FLOOR = 3.0
FILLET = 4.0               # 45-degree fillet along the inside of the wall / floor joint
GAP_Y = 10.0               # board edge to the long walls (room for the middle lid posts)
OUTER_X = 237.0            # left to right (the cable-entry walls)
OUTER_Y = PCB + 2 * GAP_Y + 2 * WALL
STUD_H = 12.0              # board underside above the floor
STUD_D = 9.0
STUD_FILLET = 3.0          # 45-degree cone round the foot of each stud (the box mounts sideways:
                           # the studs then carry the board as cantilevers)
PILOT_D = 2.7              # M3 thread-forming screw in resin (or epoxy in a 4 mm brass insert: drill out)
PCB_T = 1.6
HEADROOM = 50.0            # board top to lid: receptacles on 14 mm tabs, wire bends, ATO breakers
GLAND_D = 25.5             # M25 gland clearance hole
GLAND_Z = 20.0             # entry centre above the board top
POST_R = 4.5               # lid-screw posts
POST_PILOT_DEPTH = 12.0
LID_T = 3.5
LID_HOLE_D = 3.4
LIP_W, LIP_H, LIP_CLEAR = 1.5, 4.0, 0.4
EAR_W, EAR_L, EAR_T = 22.0, 14.0, 6.0     # mounting ears on the end (cable-entry) walls
EAR_HOLE_D = 5.5
EAR_Y = 20.0               # ear centres in from the long sides (clear of the M25 gland's nut)
RIB_T, RIB_H = 3.0, 10.0   # a rib at each end of an ear (clear of the screw head)

INNER_X, INNER_Y = OUTER_X - 2 * WALL, OUTER_Y - 2 * WALL
H = FLOOR + STUD_H + PCB_T + HEADROOM        # base height (open top)
BOARD_X0 = (OUTER_X - PCB) / 2              # board centred left to right
BOARD_Y0 = WALL + GAP_Y
STUDS = [(BOARD_X0 + a, BOARD_Y0 + b) for a in (PCB_HOLE, PCB - PCB_HOLE) for b in (PCB_HOLE, PCB - PCB_HOLE)]
POST_C = WALL + POST_R - 0.5       # sunk 0.5 mm into the walls (a tangent post makes a non-manifold edge)
POSTS = ([(a, b) for a in (POST_C, OUTER_X - POST_C) for b in (POST_C, OUTER_Y - POST_C)]
         + [(OUTER_X / 2, POST_C), (OUTER_X / 2, OUTER_Y - POST_C)])
EARS = [(y, side) for y in (EAR_Y, OUTER_Y - EAR_Y) for side in (0, 1)]
BOARD_TOP = FLOOR + STUD_H + PCB_T
# ------------------------------------------------------------------ the parts
def make_base():
    s = box(0, 0, 0, OUTER_X, OUTER_Y, H) - box(WALL, WALL, FLOOR, OUTER_X - WALL, OUTER_Y - WALL, H + 1)
    # fillets: a 45-degree strip along the foot of every inside wall (sunk 0.5 mm into wall and floor)
    w0, f0, f1 = WALL - 0.5, FLOOR - 0.5, FILLET + 1.0
    tri = lambda c, d: [(c, d), (c + f1, d), (c, d + f1)]
    tri_m = lambda c, d, top: [(top - c, d), (top - c - f1, d), (top - c, d + f1)]
    s = s + prism("x", tri(w0, f0), w0, OUTER_X - w0)                          # front wall (y = 0)
    s = s + prism("x", tri_m(w0, f0, OUTER_Y), w0, OUTER_X - w0)               # back wall
    s = s + prism("y", [(z, x) for x, z in tri(w0, f0)], w0, OUTER_Y - w0)     # left wall (x = 0)
    s = s + prism("y", [(z, x) for x, z in tri_m(w0, f0, OUTER_X)], w0, OUTER_Y - w0)   # right wall
    for x, y in POSTS:
        s = s + cyl("z", x, y, POST_R, FLOOR - 0.5, H)
    for x, y in STUDS:
        s = s + cyl("z", x, y, STUD_D / 2, FLOOR - 0.5, FLOOR + STUD_H, 24)
        r, f = STUD_D / 2, STUD_FILLET          # 45 degrees: sunk 0.5 mm into the floor, ends 0.3 mm inside the stud
        s = s + cone_z(x, y, r + f + 0.5, r - 0.3, FLOOR - 0.5, FLOOR + f + 0.3)
    # mounting ears: flush with the bottom, a rib at each end
    for y, side in EARS:
        sgn = -1 if side == 0 else 1
        x_wall = 0.0 if side == 0 else OUTER_X
        x_in, x_out = x_wall - sgn * 0.5, x_wall + sgn * EAR_L
        s = s + box(min(x_in, x_out), y - EAR_W / 2, 0, max(x_in, x_out), y + EAR_W / 2, EAR_T)
        rib = [(EAR_T - 0.5, x_in), (EAR_T + RIB_H, x_in), (EAR_T - 0.5, x_out - sgn * 2.0)]   # (z, x)
        for ya in (y - EAR_W / 2, y + EAR_W / 2 - RIB_T):
            s = s + prism("y", rib, ya, ya + RIB_T)
    holes = []
    for x, y in STUDS:
        holes.append(cyl("z", x, y, PILOT_D / 2, FLOOR + 1.0, FLOOR + STUD_H + 1, 16))
    for x, y in POSTS:
        holes.append(cyl("z", x, y, PILOT_D / 2, H - POST_PILOT_DEPTH, H + 1, 16))
    for y, side in EARS:
        x = -EAR_L / 2 if side == 0 else OUTER_X + EAR_L / 2
        holes.append(cyl("z", x, y, EAR_HOLE_D / 2, -1, EAR_T + 1, 24))
    zc = BOARD_TOP + GLAND_Z
    holes.append(cyl("x", OUTER_Y / 2, zc, GLAND_D / 2, -1, WALL + 1, 48))                    # left entry
    holes.append(cyl("x", OUTER_Y / 2, zc, GLAND_D / 2, OUTER_X - WALL - 1, OUTER_X + 1, 48))  # right entry
    for h in holes:
        s = s - h
    return s


def make_lid():
    s = box(0, 0, 0, OUTER_X, OUTER_Y, LID_T)
    a0, a1 = WALL + LIP_CLEAR, WALL + LIP_CLEAR + LIP_W          # lip just inside the walls
    b0 = POST_C + POST_R + 1.0                                    # stops short of the corner posts
    m0, m1 = OUTER_X / 2 - POST_R - 1.0, OUTER_X / 2 + POST_R + 1.0   # ... and the middle posts
    z0, z1 = LID_T - 0.5, LID_T + LIP_H
    bars = [box(a0, b0, z0, a1, OUTER_Y - b0, z1),                          # left
            box(OUTER_X - a1, b0, z0, OUTER_X - a0, OUTER_Y - b0, z1)]       # right
    for xa, xb in ((b0, m0), (m1, OUTER_X - b0)):                           # front and back, two each
        bars += [box(xa, a0, z0, xb, a1, z1), box(xa, OUTER_Y - a1, z0, xb, OUTER_Y - a0, z1)]
    for bar in bars:
        s = s + bar
    for x, y in POSTS:
        s = s - cyl("z", x, y, LID_HOLE_D / 2, -1, LID_T + 1, 16)
    return s


def main():
    print(f"box outside {OUTER_X:.1f} x {OUTER_Y:.1f} x {H + LID_T:.1f} mm (base {H:.1f} + lid {LID_T:.1f}); "
          f"inside {INNER_X:.1f} x {INNER_Y:.1f}, {HEADROOM:.0f} mm above the board; "
          f"board edge to each entry wall {BOARD_X0 - WALL:.1f} mm")
    for name, fn in (("tow7_box_base", make_base), ("tow7_box_lid", make_lid)):
        verts, faces = weld_and_fix(triangles(fn()))
        bad, vol = check(verts, faces)
        write_stl(os.path.join(HERE, name + ".stl"), name, verts, faces)
        print(f"{name}.stl: {len(faces)} triangles, {'watertight' if bad == 0 else f'{bad} OPEN EDGES'}, "
              f"{vol / 1000:.1f} cm3 solid")


if __name__ == "__main__":
    run_big_stack(main)
