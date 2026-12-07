"""3D-printable build fixture for any 100-square board: holds the board by
its edge and its four corners, on legs both ways, so it can be flipped and
stands with either face 1" (25.4 mm) off the bench, both faces open.

    python make_build_fixture.py         -> build_fixture.stl, build_fixture_clip.stl
    python make_build_fixture.py --png   -> also build_fixture.png (needs matplotlib)

What the series allows (measured on every board's layout, 2026-12-07):

- Front face: parts come right up to the board edge (ohm1's banana sockets
  0.01 mm, the Pico 0.34 mm, box headers 0.54-0.69 mm), and tc4's
  thermocouple sockets (and lps1's regulator) overhang it. So nothing may lie on the front face along the edges, and
  the fixture's wall stops 0.1 mm below the board's top face.
- Back face: no pad within 1.20 mm of an edge (lps1 1.20, psu1 1.25, ui2
  1.36, ohm1 1.70; 2.15 mm or more on the rest). A 0.8 mm ledge under the
  board's edge, 2 mm deep, clears them all, even with the board pushed
  across the 0.3 mm gap (LEDGE + GAP must stay under 1.2 mm).
- Corners: an 8.4 mm square at each corner (round the M3 hole) is empty on
  both faces on every board. The fixture uses it: a solid pad under each
  corner (the board is pressed against them when parts go in), and a swing
  clip over each corner on the front (it holds the board when flipped).

Parts:

- A square ring round the board, 10 mm wide: 0.3 mm gap to the board's edge,
  top 0.1 mm below the board's top face (so the clips always bear on the
  board), 2 mm below its back face, with the 0.8 mm ledge, the corner pads,
  and a 3 mm rib round the outside down to 6 mm below the back face for
  stiffness (it stays 7 mm out from the board, clear of the iron).
- Four legs, 10 x 10 mm, at the ring's corners: from 25.4 mm below the back
  face to 25.4 mm above the front face, so either face is 1" up.
- Four clips (build_fixture_clip.stl, print 4), each on an M3 x 10
  thread-forming screw in a boss under the ring beside a corner. Swung in,
  a clip covers 5 x 6.5 mm of the board's corner; swung 90 degrees out it
  lies on the ring, off the board. The leg next to it stops it about 9
  degrees past the corner. **Swinging out, the clip sweeps 12.6 mm along
  the edge**, past the free corner square: on psu1 it hits F1 and on io16
  and ui2 it brushes F81, so on those boards fit the clips after the board,
  already pointing in, and unscrew them to take it out. (A clip that stays in the corner is still to do.)

Built as stacks of flat layers (../lib/csg3d.py slab_mesh, shapely for the
2D outlines); each mesh is checked to be a closed shell.
"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "lib"))
from csg3d import check, slab_mesh, weld_and_fix, write_stl  # noqa: E402
from shapely.affinity import rotate, translate  # noqa: E402
from shapely.geometry import Point, box  # noqa: E402
from shapely.ops import unary_union  # noqa: E402

# ------------------------------------------------------------------ dimensions (mm)
PCB = 99.5                 # series outline
PCB_T = 1.6                # board thickness; z = 0 is the board's back face
GAP = 0.3                  # board edge to the ring's inside wall
RING_W = 10.0              # ring width outside the pocket
RING_TOP = PCB_T - 0.1     # 0.1 mm below the board's top face: clips bear on the board
RING_BOT = -2.0            # ring and ledge underside (below the back face)
LEDGE = 0.8                # ledge under the board's edge (back pads are >= 1.20 mm in; LEDGE + GAP < 1.2)
CORNER_PAD = 7.0           # solid support under each corner (8.4 mm corner square is free)
RIB_W, RIB_BOT = 3.0, -6.0 # stiffening rib round the outside
LEG = 25.4                 # each face this far off the bench
LEG_W = RING_W             # legs are the ring's corner squares
CHAMFER, STEP = 1.0, 0.25  # leg-end chamfer
# clips
CLIP_T = 3.0               # clip thickness
CLIP_W = 6.5               # clip width
CLIP_REACH = 5.0           # how far the clip reaches in from the board edge
CLIP_BOSS_R = 3.5          # round end at the pivot
CLIP_HOLE_D = 3.4          # M3 clearance
PIVOT_FROM_CORNER = 3.75   # pivot this far along the edge from the board's corner
BOSS_R = 4.0               # boss under the ring at each pivot
PILOT_D = 2.7              # M3 thread-forming pilot

HALF = PCB / 2                       # 49.75
POCKET = HALF + GAP                  # 50.05: ring inside wall
OUTER = POCKET + RING_W              # 60.05
PIVOT = (POCKET + RING_W / 2, HALF - PIVOT_FROM_CORNER)   # on the right-hand ring, below the top-right corner
CLIP_LEN = PIVOT[0] - (HALF - CLIP_REACH)                 # pivot to tip
Z_BOT, Z_TOP = -LEG, PCB_T + LEG


def circle(x, y, r, n=48):
    return Point(x, y).buffer(r, quad_segs=n // 4)


def square_ring(inner, outer):
    return box(-outer, -outer, outer, outer).difference(box(-inner, -inner, inner, inner))


def four(g):
    """g and its turns by 90, 180, 270 degrees about the board centre."""
    return unary_union([rotate(g, 90 * k, origin=(0, 0)) for k in range(4)])


PIVOTS = [rotate(Point(*PIVOT), 90 * k, origin=(0, 0)).coords[0] for k in range(4)]
LEGS = four(box(POCKET, POCKET, OUTER, OUTER))
RING = square_ring(POCKET, OUTER)
LEDGE_RING = square_ring(HALF - LEDGE, POCKET)
PADS = four(box(HALF - CORNER_PAD, HALF - CORNER_PAD, POCKET, POCKET))
PADS_LOW = four(box(HALF - CORNER_PAD, HALF - CORNER_PAD, OUTER, OUTER))   # under the ring: joins pad, boss, rib and leg
RIB = square_ring(OUTER - RIB_W, OUTER)
BOSSES = unary_union([circle(x, y, BOSS_R) for x, y in PIVOTS])
PILOTS = unary_union([circle(x, y, PILOT_D / 2, 24) for x, y in PIVOTS])


def legs_at(z):
    """Leg squares, chamfered in steps at both ends."""
    d = max(0.0, CHAMFER - (z - Z_BOT), CHAMFER - (Z_TOP - z))
    if d <= 0:
        return LEGS
    return four(box(POCKET + d, POCKET + d, OUTER - d, OUTER - d))


def section(z):
    g = [legs_at(z)]
    if RIB_BOT < z < RING_BOT:
        g += [RIB, BOSSES, PADS_LOW]
    elif RING_BOT < z < 0:
        g += [RING, LEDGE_RING, PADS, BOSSES]
    elif 0 < z < RING_TOP:
        g += [RING]
    g = unary_union(g)
    return g.difference(PILOTS) if RIB_BOT < z < RING_TOP else g


def clip_outline():
    """The clip in its own frame: pivot at the origin, reaching along -x."""
    tip = CLIP_LEN - CLIP_W / 2
    body = unary_union([circle(0, 0, CLIP_BOSS_R), box(-tip, -CLIP_W / 2, 0, CLIP_W / 2),
                        circle(-tip, 0, CLIP_W / 2)])
    return body.difference(circle(0, 0, CLIP_HOLE_D / 2, 24))


def build(name, zs, sect):
    verts, faces = weld_and_fix(slab_mesh(zs, sect))
    bad, vol = check(verts, faces)
    write_stl(os.path.join(HERE, name + ".stl"), name, verts, faces)
    print(f"{name}.stl: {len(faces)} triangles, {'closed shell' if bad == 0 else f'{bad} OPEN EDGES'}, "
          f"{vol / 1000:.1f} cm3")
    return bad, verts, faces


def render(fix, clip):
    """Left: the fixture in 3D with a board (ghost) and the clips swung in.
    Right: one corner from above, to scale."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from mpl_toolkits.mplot3d.art3d import Poly3DCollection

    def tris(verts, faces, tf):
        return [[tf(verts[i]) for i in f] for f in faces]

    def clip_tf(k):
        a = math.radians(90 * k)
        px, py = PIVOTS[k]
        return lambda v: (v[0] * math.cos(a) - v[1] * math.sin(a) + px,
                          v[0] * math.sin(a) + v[1] * math.cos(a) + py, v[2] + PCB_T)

    def board():
        h, t = HALF, PCB_T
        c = [(-h, -h), (h, -h), (h, h), (-h, h)]
        quads = [[(x, y, 0) for x, y in c], [(x, y, t) for x, y in c]]
        quads += [[(c[i][0], c[i][1], 0), (c[i - 1][0], c[i - 1][1], 0),
                   (c[i - 1][0], c[i - 1][1], t), (c[i][0], c[i][1], t)] for i in range(4)]
        return quads

    fig = plt.figure(figsize=(13, 6.2))
    ax = fig.add_subplot(1, 2, 1, projection="3d")
    fv, ff = fix
    ax.add_collection3d(Poly3DCollection(tris(fv, ff, lambda v: v), facecolors="#7a9cc6", linewidths=0, shade=True))
    cv, cf = clip
    for k in range(4):
        ax.add_collection3d(Poly3DCollection(tris(cv, cf, clip_tf(k)), facecolors="#e0a040", linewidths=0, shade=True))
    ax.add_collection3d(Poly3DCollection(board(), facecolors=(0.2, 0.6, 0.3, 0.35),
                                         edgecolors=(0.1, 0.35, 0.15, 0.8), linewidth=0.6))
    r = OUTER + 2
    ax.set_xlim(-r, r)
    ax.set_ylim(-r, r)
    ax.set_zlim(-LEG, -LEG + 2 * r)
    ax.set_box_aspect((1, 1, 1))
    ax.view_init(elev=26, azim=-58)
    ax.set_axis_off()
    ax.set_title(f'fixture, board (green) and clips (orange): {2 * OUTER:.0f} mm square, {Z_TOP - Z_BOT:.1f} mm tall')

    ax = fig.add_subplot(1, 2, 2)
    def fill(g, **kw):
        for p in getattr(g, "geoms", [g]):
            x, y = p.exterior.xy
            ax.fill(x, y, **kw)
    def line(g, **kw):
        for p in getattr(g, "geoms", [g]):
            x, y = p.exterior.xy
            ax.plot(x, y, **kw)
    win = box(HALF - 16, HALF - 16, OUTER + 1, OUTER + 1)
    fill(RING.intersection(win), color="#7a9cc6", label="ring (top 0.1 mm below the board's top)")
    fill(LEGS.intersection(win), color="#3c5f8c", label="leg")
    fill(box(-HALF, -HALF, HALF, HALF).intersection(win), color=(0.2, 0.6, 0.3, 0.35), label="board")
    line(PADS.intersection(win), color="#22406b", ls=":", lw=1.5, label="corner pad under the board")
    line(box(HALF - 8.4, HALF - 8.4, HALF, HALF), color="k", ls="--", lw=1, label="8.4 mm square free on every board")
    ax.add_patch(plt.Circle((HALF - 4, HALF - 4), 1.6, fill=False, color="k", lw=1))
    co = clip_outline()
    fill(translate(co, *PIVOT), color="#e0a040", alpha=0.9, label="clip swung in")
    line(translate(rotate(co, 90, origin=(0, 0)), *PIVOT), color="#b07010", ls="--", lw=1.2, label="clip swung out")
    ax.plot(*PIVOT, "k+", ms=10)
    ax.set_xlim(HALF - 16, OUTER + 1)
    ax.set_ylim(HALF - 16, OUTER + 1)
    ax.set_aspect("equal")
    ax.set_xlabel("mm from the board centre")
    ax.legend(loc="lower left", fontsize=8)
    ax.set_title("one corner from above (the other three are the same, turned)")
    plt.tight_layout()
    plt.savefig(os.path.join(HERE, "build_fixture.png"), dpi=90)
    print("build_fixture.png")


def main():
    zs = sorted({Z_BOT, Z_TOP, RIB_BOT, RING_BOT, 0.0, RING_TOP}
                | {Z_BOT + STEP * k for k in range(round(CHAMFER / STEP) + 1)}
                | {Z_TOP - STEP * k for k in range(round(CHAMFER / STEP) + 1)})
    print(f"fixture {2 * OUTER:.1f} mm square, {Z_TOP - Z_BOT:.1f} mm tall; pocket {2 * POCKET:.2f} mm; "
          f"faces {LEG:.1f} mm off the bench either way; clip pivots {PIVOT_FROM_CORNER:.2f} mm from each "
          f"corner, clip {CLIP_LEN:.2f} mm pivot to tip, covers {CLIP_REACH:.1f} x {CLIP_W:.1f} mm of the board")
    bad1, fv, ff = build("build_fixture", zs, section)
    co = clip_outline()
    bad2, cv, cf = build("build_fixture_clip", [0.0, CLIP_T], lambda z: co)
    # the clip swung in must stay inside the corner square that is free on every board (8.4 mm)
    swung_in = translate(co, *PIVOT).intersection(box(-HALF, -HALF, HALF, HALF))
    x0, y0, x1, y1 = swung_in.bounds
    print(f"clip on the board: {HALF - x0:.2f} x {HALF - y0:.2f} mm from the corner (free: 8.4); "
          f"clear of the leg by {POCKET - translate(co, *PIVOT).bounds[3]:.2f} mm")
    # swinging out (90 degrees, away from the leg) the clip sweeps further along the edge
    sweep = unary_union([translate(rotate(co, a, origin=(0, 0)), *PIVOT) for a in range(0, 91, 2)])
    sx0, sy0, _, _ = sweep.intersection(box(-HALF, -HALF, HALF, HALF)).bounds
    print(f"clip swinging out sweeps {HALF - sx0:.2f} mm in x {HALF - sy0:.2f} mm along the edge"
          f"{' (past the free 8.4 mm corner: see the README)' if HALF - sy0 > 8.4 else ''}")
    if LEDGE + GAP >= 1.2:
        print(f"LEDGE + GAP = {LEDGE + GAP:.2f} mm: the ledge can reach a back pad (closest 1.20 mm in)")
    if "--png" in sys.argv:
        render((fv, ff), (cv, cf))
    sys.exit(1 if bad1 or bad2 else 0)


if __name__ == "__main__":
    main()
