"""3D-printable build fixture for any 100-square board: holds the board by
its edge and its four corners, on legs both ways, so it can be flipped and
stands with either face 1" (25.4 mm) off the bench, both faces open.

    python make_build_fixture.py         -> build_fixture.stl
    python make_build_fixture.py --png   -> also build_fixture.png (needs matplotlib)

What the series allows (measured on every board's layout, 2026-12-07):

- Front face: parts come right up to the board edge (ohm1's banana sockets
  0.01 mm, the Pico 0.34 mm, box headers 0.54-0.69 mm), and tc4's
  thermocouple sockets (and lps1's regulator) overhang it. So nothing may
  lie on the front face along the edges, and the fixture's wall stops
  0.1 mm below the board's top face.
- Back face: no pad within 1.20 mm of an edge (lps1 1.20, psu1 1.25, ui2
  1.36, ohm1 1.70; 2.15 mm or more on the rest). A 0.8 mm ledge under the
  board's edge, 2 mm deep, clears them all, even with the board pushed
  across the 0.3 mm gap (LEDGE + GAP must stay under 1.2 mm).
- Corners: an 8.4 mm square at each corner (round the M3 hole) is empty on
  both faces on every board. The fixture puts a solid pad under each
  corner, and the board is screwed down through its own M3 holes into
  them.
- Screw heads on the front: the nearest part to any corner hole's centre
  is 4.42 mm away (io16 / ui2 F81; psu1 F1 4.61, relay4 D1 5.16, the rest
  5.7 mm or more), so a pan head (2.8 mm radius) clears every board. Only
  GND stitching vias (flat copper) sit under the head.
- Corner pads on the back: the nearest back pad is 1.62 mm from the 7.5 mm
  pads (io16 / ui2 F81; ohm1 2.43, psu1 2.50, bat1 / tc4 2.57, the rest
  2.9 mm or more).

Parts:

- A square ring round the board, 10 mm wide: 0.3 mm gap to the board's edge,
  top 0.1 mm below the board's top face, 2 mm below its back face, with the
  0.8 mm ledge and a 3 mm rib round the outside down to 6 mm below the back
  face for stiffness (it stays 7 mm out from the board, clear of the iron).
- A 7.5 mm pad under each corner, down to 9 mm below the back face, with a
  2.7 mm pilot right through it under the board's M3 hole: M3 x 10
  thread-forming screws, 8.4 mm of thread after the board. The pilot is
  open at the bottom, so resin drains out of it and a screw can't bottom.
- Four legs, 10 x 10 mm, at the ring's corners: from 25.4 mm below the back
  face to 25.4 mm above the front face, so either face is 1" up.

Built as stacks of flat layers (../lib/csg3d.py slab_mesh, shapely for the
2D outlines); the mesh is checked to be a closed shell.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "lib"))
from csg3d import check, slab_mesh, weld_and_fix, write_stl  # noqa: E402
from shapely.affinity import rotate  # noqa: E402
from shapely.geometry import Point, box  # noqa: E402
from shapely.ops import unary_union  # noqa: E402

# ------------------------------------------------------------------ dimensions (mm)
PCB = 99.5                 # series outline
PCB_T = 1.6                # board thickness; z = 0 is the board's back face
HOLE_IN = 4.0              # M3 hole centres this far in from each edge
GAP = 0.3                  # board edge to the ring's inside wall
RING_W = 10.0              # ring width outside the pocket
RING_TOP = PCB_T - 0.1     # 0.1 mm below the board's top face: parts that overhang the edge pass over it
RING_BOT = -2.0            # ring and ledge underside (below the back face)
LEDGE = 0.8                # ledge under the board's edge (back pads are >= 1.20 mm in; LEDGE + GAP < 1.2)
CORNER_PAD = 7.5           # solid pad under each corner (8.4 mm corner square is free)
PAD_BOT = -9.0             # corner pads reach this far down: holds 8.4 mm of an M3 x 10's thread
PILOT_D = 2.7              # M3 thread-forming pilot, right through the pad
HEAD_R = 2.8               # M3 pan head (for the clearance check and the picture)
RIB_W, RIB_BOT = 3.0, -6.0 # stiffening rib round the outside
LEG = 25.4                 # each face this far off the bench
CHAMFER, STEP = 1.0, 0.25  # leg-end chamfer

HALF = PCB / 2                       # 49.75
HOLE = HALF - HOLE_IN                # 45.75: hole centre, from the board centre
POCKET = HALF + GAP                  # 50.05: ring inside wall
OUTER = POCKET + RING_W              # 60.05
Z_BOT, Z_TOP = -LEG, PCB_T + LEG
NEAREST_FRONT_PART = 4.42            # measured: nearest front courtyard to a hole centre (io16 / ui2 F81)


def circle(x, y, r, n=48):
    return Point(x, y).buffer(r, quad_segs=n // 4)


def square_ring(inner, outer):
    return box(-outer, -outer, outer, outer).difference(box(-inner, -inner, inner, inner))


def four(g):
    """g and its turns by 90, 180, 270 degrees about the board centre."""
    return unary_union([rotate(g, 90 * k, origin=(0, 0)) for k in range(4)])


HOLES = [(sx * HOLE, sy * HOLE) for sx in (-1, 1) for sy in (-1, 1)]
LEGS = four(box(POCKET, POCKET, OUTER, OUTER))
RING = square_ring(POCKET, OUTER)
LEDGE_RING = square_ring(HALF - LEDGE, POCKET)
PADS = four(box(HALF - CORNER_PAD, HALF - CORNER_PAD, POCKET, POCKET))
PADS_LOW = four(box(HALF - CORNER_PAD, HALF - CORNER_PAD, OUTER, OUTER))   # under the ring: joins pad, rib and leg
RIB = square_ring(OUTER - RIB_W, OUTER)
PILOTS = unary_union([circle(x, y, PILOT_D / 2, 24) for x, y in HOLES])


def legs_at(z):
    """Leg squares, chamfered in steps at both ends."""
    d = max(0.0, CHAMFER - (z - Z_BOT), CHAMFER - (Z_TOP - z))
    if d <= 0:
        return LEGS
    return four(box(POCKET + d, POCKET + d, OUTER - d, OUTER - d))


def section(z):
    g = [legs_at(z)]
    if PAD_BOT < z < RIB_BOT:
        g += [PADS_LOW]
    elif RIB_BOT < z < RING_BOT:
        g += [RIB, PADS_LOW]
    elif RING_BOT < z < 0:
        g += [RING, LEDGE_RING, PADS]
    elif 0 < z < RING_TOP:
        g += [RING]
    g = unary_union(g)
    return g.difference(PILOTS) if PAD_BOT < z < 0 else g


def build(name, zs, sect):
    verts, faces = weld_and_fix(slab_mesh(zs, sect))
    bad, vol = check(verts, faces)
    write_stl(os.path.join(HERE, name + ".stl"), name, verts, faces)
    print(f"{name}.stl: {len(faces)} triangles, {'closed shell' if bad == 0 else f'{bad} OPEN EDGES'}, "
          f"{vol / 1000:.1f} cm3")
    return bad, verts, faces


def render(fix):
    """Left: the fixture in 3D with a board (ghost) and the screw heads.
    Right: one corner from above, to scale."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from mpl_toolkits.mplot3d.art3d import Poly3DCollection

    def board():
        h, t = HALF, PCB_T
        c = [(-h, -h), (h, -h), (h, h), (-h, h)]
        quads = [[(x, y, 0) for x, y in c], [(x, y, t) for x, y in c]]
        quads += [[(c[i][0], c[i][1], 0), (c[i - 1][0], c[i - 1][1], 0),
                   (c[i - 1][0], c[i - 1][1], t), (c[i][0], c[i][1], t)] for i in range(4)]
        return quads

    def head(x, y):
        """A pan head as a short prism on the board's top face."""
        ring = list(circle(x, y, HEAD_R, 24).exterior.coords)[:-1]
        z0, z1 = PCB_T, PCB_T + 2.0
        quads = [[(px, py, z1) for px, py in ring]]
        quads += [[(*ring[i], z0), (*ring[i - 1], z0), (*ring[i - 1], z1), (*ring[i], z1)] for i in range(len(ring))]
        return quads

    fig = plt.figure(figsize=(13, 6.2))
    ax = fig.add_subplot(1, 2, 1, projection="3d")
    fv, ff = fix
    ax.add_collection3d(Poly3DCollection([[fv[i] for i in f] for f in ff], facecolors="#7a9cc6",
                                         linewidths=0, shade=True))
    ax.add_collection3d(Poly3DCollection(board(), facecolors=(0.2, 0.6, 0.3, 0.35),
                                         edgecolors=(0.1, 0.35, 0.15, 0.8), linewidth=0.6))
    for x, y in HOLES:
        ax.add_collection3d(Poly3DCollection(head(x, y), facecolors="#b0b0b0", linewidths=0, shade=True))
    r = OUTER + 2
    ax.set_xlim(-r, r)
    ax.set_ylim(-r, r)
    ax.set_zlim(-LEG, -LEG + 2 * r)
    ax.set_box_aspect((1, 1, 1))
    ax.view_init(elev=26, azim=-58)
    ax.set_axis_off()
    ax.set_title(f'fixture, board (green) and M3 screws: {2 * OUTER:.0f} mm square, {Z_TOP - Z_BOT:.1f} mm tall')

    ax = fig.add_subplot(1, 2, 2)

    def fill(g, **kw):
        for p in getattr(g, "geoms", [g]):
            x, y = p.exterior.xy
            ax.fill(x, y, **kw)

    def line(g, **kw):
        for p in getattr(g, "geoms", [g]):
            x, y = p.exterior.xy
            ax.plot(x, y, **kw)
    lo = HALF - 16
    win = box(lo, lo, OUTER + 1, OUTER + 1)
    fill(RING.intersection(win), color="#7a9cc6", label="ring (top 0.1 mm below the board's top)")
    fill(LEGS.intersection(win), color="#3c5f8c", label="leg")
    fill(box(-HALF, -HALF, HALF, HALF).intersection(win), color=(0.2, 0.6, 0.3, 0.35), label="board")
    line(PADS.intersection(win), color="#22406b", ls=":", lw=1.5, label="corner pad under the board")
    line(box(HALF - 8.4, HALF - 8.4, HALF, HALF), color="k", ls="--", lw=1, label="8.4 mm square free on every board")
    fill(circle(HOLE, HOLE, HEAD_R), color="#909090", alpha=0.8, label="M3 pan head")
    line(circle(HOLE, HOLE, NEAREST_FRONT_PART), color="#c03030", ls="-.", lw=1,
         label=f"nearest front part, any board ({NEAREST_FRONT_PART} mm)")
    ax.plot(HOLE, HOLE, "k+", ms=10)
    ax.set_xlim(lo, OUTER + 1)
    ax.set_ylim(lo, OUTER + 1)
    ax.set_aspect("equal")
    ax.set_xlabel("mm from the board centre")
    ax.legend(loc="lower left", fontsize=8)
    ax.set_title("one corner from above (the other three are the same, turned)")
    plt.tight_layout()
    plt.savefig(os.path.join(HERE, "build_fixture.png"), dpi=90)
    print("build_fixture.png")


def main():
    zs = sorted({Z_BOT, Z_TOP, PAD_BOT, RIB_BOT, RING_BOT, 0.0, RING_TOP}
                | {Z_BOT + STEP * k for k in range(round(CHAMFER / STEP) + 1)}
                | {Z_TOP - STEP * k for k in range(round(CHAMFER / STEP) + 1)})
    print(f"fixture {2 * OUTER:.1f} mm square, {Z_TOP - Z_BOT:.1f} mm tall; pocket {2 * POCKET:.2f} mm; "
          f"faces {LEG:.1f} mm off the bench either way")
    bad, fv, ff = build("build_fixture", zs, section)
    wall = HOLE - (HALF - CORNER_PAD) - PILOT_D / 2
    print(f"screws at +-{HOLE:.2f} mm: {-PAD_BOT:.1f} mm of pad under the board, pilot wall {wall:.2f} mm "
          f"(inner sides); head {HEAD_R} mm radius vs nearest front part {NEAREST_FRONT_PART} mm; "
          f"leg wall {POCKET - HOLE:.2f} mm from the screw axis")
    if CORNER_PAD > 8.4:
        print(f"CORNER_PAD = {CORNER_PAD} mm: bigger than the 8.4 mm corner square that is free on every board")
    if LEDGE + GAP >= 1.2:
        print(f"LEDGE + GAP = {LEDGE + GAP:.2f} mm: the ledge can reach a back pad (closest 1.20 mm in)")
    if "--png" in sys.argv:
        render((fv, ff))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
