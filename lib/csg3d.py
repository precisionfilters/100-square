"""Small constructive-solid-geometry kit for the series' 3D-printed parts.

A BSP-tree CSG (a port of Evan Wallace's csg.js, MIT licence), solid
primitives (box, prism, cone_z, cyl), and the mesh output: triangles(),
weld_and_fix() (weld, split T-junctions, drop slivers), check() (open edges
and volume) and write_stl() (binary STL). No CAD package needed.

Deep BSP trees recurse a lot: run the part builder in a thread with a big
stack (see run_big_stack).
"""
import math
import struct
import sys
import threading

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


def run_big_stack(fn):
    """Run fn() in a thread with a 64 MB stack and a high recursion limit."""
    sys.setrecursionlimit(100000)
    threading.stack_size(64 * 1024 * 1024)
    t = threading.Thread(target=fn)
    t.start()
    t.join()


# ------------------------------------------------------------------ stacked 2D slabs (needs shapely)
def slab_mesh(zs, section):
    """Mesh a part made of flat layers, without CSG: zs is a sorted list of
    heights, section(z) the part's 2D cross-section (a shapely geometry) at
    height z, constant between neighbouring heights. Returns triangles for
    weld_and_fix(). Fast and exact for 2.5D parts (frames, plates, studs);
    a taper becomes small steps."""
    from shapely import constrained_delaunay_triangles
    from shapely.geometry import Polygon as SPoly, MultiPolygon
    from shapely.geometry.polygon import orient

    def polys(g):
        if g.is_empty:
            return []
        if isinstance(g, SPoly):
            return [g]
        if isinstance(g, MultiPolygon):
            return list(g.geoms)
        return [p for p in getattr(g, "geoms", []) if isinstance(p, SPoly)]

    def flat(g, z, up):
        out = []
        for p in polys(g):
            for t in polys(constrained_delaunay_triangles(p)):
                a, b, c = list(orient(t, 1.0).exterior.coords)[:3]
                tri = ((a[0], a[1], z), (b[0], b[1], z), (c[0], c[1], z))
                out.append(tri if up else (tri[0], tri[2], tri[1]))
        return out

    from shapely.geometry import GeometryCollection
    empty = GeometryCollection()
    layers = [section((z0 + z1) / 2) for z0, z1 in zip(zs, zs[1:])]
    tris = []
    for (z0, z1), g in zip(zip(zs, zs[1:]), layers):          # side walls
        for p in polys(g):
            p = orient(p, 1.0)                                 # outside CCW, holes CW: outward is to the right
            for ring in [p.exterior] + list(p.interiors):
                c = list(ring.coords)
                for (ax, ay), (bx, by) in zip(c, c[1:]):
                    a0, b0, b1, a1 = (ax, ay, z0), (bx, by, z0), (bx, by, z1), (ax, ay, z1)
                    tris += [(a0, b0, b1), (a0, b1, a1)]
    for k, z in enumerate(zs):                                  # floors, ledges and tops
        below = layers[k - 1] if k > 0 else empty
        above = layers[k] if k < len(layers) else empty
        tris += flat(below.difference(above), z, True)
        tris += flat(above.difference(below), z, False)
    return tris
