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

No CAD package needed: the solids are made with a small BSP CSG (a port of
Evan Wallace's csg.js, MIT licence), then checked to be watertight.
"""
import math
import os
import struct
import sys
import threading

HERE = os.path.dirname(os.path.abspath(__file__))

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
# ------------------------------------------------------------------ CSG (BSP trees)
EPS = 1e-5


def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def lerp(a, b, t): return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t)


class Plane:
    __slots__ = ("n", "w")

    def __init__(self, n, w):
        self.n, self.w = n, w

    @staticmethod
    def from_points(a, b, c):
        n = cross(sub(b, a), sub(c, a))
        l = math.sqrt(dot(n, n))
        n = (n[0] / l, n[1] / l, n[2] / l)
        return Plane(n, dot(n, a))

    def flipped(self):
        return Plane((-self.n[0], -self.n[1], -self.n[2]), -self.w)

    def split(self, poly, cof, cob, front, back):
        COP, FR, BK, SP = 0, 1, 2, 3
        ptype, types = 0, []
        for v in poly.verts:
            t = dot(self.n, v) - self.w
            ty = BK if t < -EPS else (FR if t > EPS else COP)
            ptype |= ty
            types.append(ty)
        if ptype == COP:
            (cof if dot(self.n, poly.plane.n) > 0 else cob).append(poly)
        elif ptype == FR:
            front.append(poly)
        elif ptype == BK:
            back.append(poly)
        else:
            f, b = [], []
            m = len(poly.verts)
            for i in range(m):
                j = (i + 1) % m
                ti, tj = types[i], types[j]
                vi, vj = poly.verts[i], poly.verts[j]
                if ti != BK:
                    f.append(vi)
                if ti != FR:
                    b.append(vi)
                if (ti | tj) == SP:
                    t = (self.w - dot(self.n, vi)) / dot(self.n, sub(vj, vi))
                    v = lerp(vi, vj, t)
                    f.append(v)
                    b.append(v)
            if len(f) >= 3:
                front.append(Polygon(f, poly.plane))
            if len(b) >= 3:
                back.append(Polygon(b, poly.plane))


class Polygon:
    __slots__ = ("verts", "plane")

    def __init__(self, verts, plane=None):
        self.verts = verts
        self.plane = plane or Plane.from_points(verts[0], verts[1], verts[2])

    def flipped(self):
        return Polygon(self.verts[::-1], self.plane.flipped())


class Node:
    __slots__ = ("plane", "front", "back", "polys")

    def __init__(self, polys=None):
        self.plane = self.front = self.back = None
        self.polys = []
        if polys:
            self.build(polys)

    def invert(self):
        self.polys = [p.flipped() for p in self.polys]
        self.plane = self.plane.flipped()
        if self.front:
            self.front.invert()
        if self.back:
            self.back.invert()
        self.front, self.back = self.back, self.front

    def clip_polys(self, polys):
        if not self.plane:
            return list(polys)
        f, b = [], []
        for p in polys:
            self.plane.split(p, f, b, f, b)
        if self.front:
            f = self.front.clip_polys(f)
        b = self.back.clip_polys(b) if self.back else []
        return f + b

    def clip_to(self, bsp):
        self.polys = bsp.clip_polys(self.polys)
        if self.front:
            self.front.clip_to(bsp)
        if self.back:
            self.back.clip_to(bsp)

    def all_polys(self):
        out = list(self.polys)
        if self.front:
            out += self.front.all_polys()
        if self.back:
            out += self.back.all_polys()
        return out

    def build(self, polys):
        if not polys:
            return
        if not self.plane:
            self.plane = polys[0].plane
        f, b = [], []
        for p in polys:
            self.plane.split(p, self.polys, self.polys, f, b)
        if f:
            if not self.front:
                self.front = Node()
            self.front.build(f)
        if b:
            if not self.back:
                self.back = Node()
            self.back.build(b)


class Solid:
    def __init__(self, polys):
        self.polys = polys

    def __add__(self, o):
        a, b = Node(self.polys), Node(o.polys)
        a.clip_to(b); b.clip_to(a); b.invert(); b.clip_to(a); b.invert()
        a.build(b.all_polys())
        return Solid(a.all_polys())

    def __sub__(self, o):
        a, b = Node(self.polys), Node(o.polys)
        a.invert(); a.clip_to(b); b.clip_to(a); b.invert(); b.clip_to(a); b.invert()
        a.build(b.all_polys()); a.invert()
        return Solid(a.all_polys())


def box(x0, y0, z0, x1, y1, z1):
    c = [(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]   # index = 4x + 2y + z
    faces = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    return Solid([Polygon([c[i] for i in f]) for f in faces])


def prism(axis, ring, a0, a1):
    """Extrude a 2D polygon ring along 'z' (ring in x, y), 'x' (ring in y, z) or 'y' (ring in z, x), a0 to a1."""
    if sum(ring[k][0] * ring[(k + 1) % len(ring)][1] - ring[(k + 1) % len(ring)][0] * ring[k][1]
           for k in range(len(ring))) < 0:
        ring = ring[::-1]                                  # counter-clockwise, so the faces point out

    def P(u, v, a):                                        # cyclic axis swaps: rotations, orientation kept
        return {"z": (u, v, a), "x": (a, u, v), "y": (v, a, u)}[axis]
    n = len(ring)
    polys = [Polygon([P(u, v, a0) for u, v in ring[::-1]]), Polygon([P(u, v, a1) for u, v in ring])]
    for k in range(n):
        (u0, v0), (u1, v1) = ring[k], ring[(k + 1) % n]
        polys.append(Polygon([P(u0, v0, a0), P(u1, v1, a0), P(u1, v1, a1), P(u0, v0, a1)]))
    return Solid(polys)


def cone_z(cx, cy, r0, r1, z0, z1, n=24):
    """Frustum along z: radius r0 at z0, r1 at z1."""
    ring = [(math.cos(2 * math.pi * k / n), math.sin(2 * math.pi * k / n)) for k in range(n)]
    lo = [(cx + r0 * c, cy + r0 * s, z0) for c, s in ring]
    hi = [(cx + r1 * c, cy + r1 * s, z1) for c, s in ring]
    polys = [Polygon(lo[::-1]), Polygon(hi)]
    for k in range(n):
        j = (k + 1) % n
        polys.append(Polygon([lo[k], lo[j], hi[j], hi[k]]))
    return Solid(polys)


def cyl(axis, cx, cy, r, a0, a1, n=32):
    """Cylinder along axis 'z' (centre cx, cy in x, y) or 'x' (centre cx, cy in y, z), from a0 to a1."""
    ring = [(cx + r * math.cos(2 * math.pi * k / n), cy + r * math.sin(2 * math.pi * k / n)) for k in range(n)]
    return prism(axis, ring, a0, a1)


# ------------------------------------------------------------------ mesh out
def triangles(solid):
    out = []
    for p in solid.polys:
        v = p.verts
        for i in range(1, len(v) - 1):
            out.append((v[0], v[i], v[i + 1]))
    return out


def weld_and_fix(tris, q=1e-4):
    """Weld vertices, split triangles at T-junctions, drop slivers; return (verts, faces)."""
    key = {}
    verts = []

    def vid(p):
        k = (round(p[0] / q), round(p[1] / q), round(p[2] / q))
        if k not in key:
            key[k] = len(verts)
            verts.append(p)
        return key[k]

    faces = [(vid(a), vid(b), vid(c)) for a, b, c in tris]
    faces = [f for f in faces if len(set(f)) == 3]

    def area2(f):
        n = cross(sub(verts[f[1]], verts[f[0]]), sub(verts[f[2]], verts[f[0]]))
        return dot(n, n)
    faces = [f for f in faces if area2(f) > 1e-12]      # zero-area slivers the CSG can leave on a face
    for _ in range(50):
        edges = {}
        for f in faces:
            for i in range(3):
                edges[(f[i], f[(i + 1) % 3])] = edges.get((f[i], f[(i + 1) % 3]), 0) + 1
        open_e = [e for e in edges if (e[1], e[0]) not in edges]
        if not open_e:
            break
        splits = {}
        for a, b in open_e:
            pa, pb = verts[a], verts[b]
            d = sub(pb, pa)
            L2 = dot(d, d)
            on = []
            for i, pv in enumerate(verts):
                if i in (a, b):
                    continue
                t = dot(sub(pv, pa), d) / L2
                if 1e-6 < t < 1 - 1e-6:
                    e = sub(pv, lerp(pa, pb, t))
                    if dot(e, e) < 1e-6:
                        on.append((t, i))
            if on:
                splits[(a, b)] = [i for _, i in sorted(on)]      # every vertex on the edge, in order
        if not splits:
            break
        nf = []
        for f in faces:
            done = False
            for i in range(3):
                e = (f[i], f[(i + 1) % 3])
                if e in splits:
                    chain, c = [e[0]] + splits[e] + [e[1]], f[(i + 2) % 3]
                    nf += [(chain[k], chain[k + 1], c) for k in range(len(chain) - 1)]
                    done = True
                    break
            if not done:
                nf.append(f)
        faces = nf
    return verts, faces


def check(verts, faces):
    edges = {}
    for f in faces:
        for i in range(3):
            e = (f[i], f[(i + 1) % 3])
            edges[e] = edges.get(e, 0) + 1
    bad = sum(1 for e, n in edges.items() if n != 1 or edges.get((e[1], e[0])) != 1)
    vol = 0.0
    for a, b, c in faces:
        vol += dot(verts[a], cross(verts[b], verts[c])) / 6.0
    return bad, vol


def write_stl(path, name, verts, faces):
    with open(path, "wb") as fh:
        fh.write(name.encode()[:80].ljust(80, b" "))
        fh.write(struct.pack("<I", len(faces)))
        for a, b, c in faces:
            pa, pb, pc = verts[a], verts[b], verts[c]
            n = cross(sub(pb, pa), sub(pc, pa))
            l = math.sqrt(dot(n, n)) or 1.0
            fh.write(struct.pack("<12fH", n[0] / l, n[1] / l, n[2] / l, *pa, *pb, *pc, 0))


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
    sys.setrecursionlimit(100000)
    threading.stack_size(64 * 1024 * 1024)
    t = threading.Thread(target=main)
    t.start()
    t.join()
