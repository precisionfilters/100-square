"""Shared placement + router for the rv_level_pcb series boards.

exec'd by each board's build_*.py after it has defined: board, LIB, HERE, W,
H, P, mm and PARTS = [(ref, (lib, footprint), value, (x, y), rot, {pad: net})].
It creates the nets and footprints (fps), collects copper shapes, and defines
route_net(netname, only=None).  The board then sets PAD_FIRST, WID and its
routing order, routes, and execs pcb_finish.py.

Grid maze router: 0.254 mm grid, A* over two layers with bend and via costs,
signed-distance clearance masks, per-net widths with automatic necking
(w0 -> 0.5 -> 0.3 mm), SMD pads on their own layer, footprint keep-outs.
"""
netnames = []
for p in PARTS:
    for nn in p[5].values():
        if nn not in netnames:
            netnames.append(nn)
net = {}
for n in netnames:
    ni = pcbnew.NETINFO_ITEM(board, n)
    board.Add(ni)
    net[n] = ni

# Parts listed in BOTTOM_SIDE (set by the board script) go on the bottom:
# placed, flipped left-right, then rotated, so their pads are read below as
# B.Cu pads at their real positions.
_bottom = set(globals().get("BOTTOM_SIDE", ()))
fps = {}
for ref, (lib, name), val, (x, y), rot, pads in PARTS:
    fp = pcbnew.FootprintLoad(os.path.join(LIB, lib + ".pretty"), name)
    fp.SetReference(ref)
    fp.SetValue(val)
    fp.SetPosition(P(x, y))
    if ref in _bottom:
        board.Add(fp)          # KiCad 10's Flip needs the footprint on a board
        fp.Flip(fp.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
    fp.SetOrientationDegrees(rot)
    for pad in fp.Pads():
        nn = pads.get(pad.GetNumber())
        if nn:
            pad.SetNet(net[nn])
    fp.Value().SetVisible(False)
    if ref not in _bottom:
        board.Add(fp)
    fps[ref] = fp

# PAD_DRILL (set by the board script): {ref: drill mm} re-drills a part's
# through-hole pads, e.g. a DIP-8 pattern taking square 0.64 mm header pins.
for ref, d in globals().get("PAD_DRILL", {}).items():
    for pad in fps[ref].Pads():
        pad.SetDrillSize(pcbnew.VECTOR2I(pcbnew.FromMM(d), pcbnew.FromMM(d)))

# Ground pads tie solid into the pour: with this many tracks around, thermal
# spokes keep landing on isolated scraps of copper (DRC "starved thermal").
for fp in fps.values():
    for pad in fp.Pads():
        if pad.GetNetname() == "GND":
            pad.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)

# ---------------------------------------------------------------- router
G = 0.254                     # grid pitch, mm
CLR = 0.2                     # copper clearance rule
MARGIN = 0.06                 # grid safety margin
EDGE_CLR = 0.5
VIA_D, VIA_DRILL = 0.8, 0.4
NX, NY = int(round(W / G)) + 1, int(round(H / G)) + 1
XS = np.arange(NX) * G
YS = np.arange(NY) * G
LAYERS = (pcbnew.F_Cu, pcbnew.B_Cu)
LAYER_COST = (1.0, 1.6)       # keep the bottom mostly ground plane
VIA_COST = 24.0
WID = {"+12V_IN": 1.0, "+12V": 1.0, "VDD": 0.5, "GND": 1.0}
for n in range(1, 5):
    WID[f"OUT{n}"] = 0.6


def width_of(n):
    # the 12 V input (tab -> reverse-polarity diode) carries the board's whole
    # current, whatever the board's own WID table says
    return WID.get(n, 1.5 if n == "+12V_IN" else 0.4)


# copper shapes: (kind, layers, net, params, extra_clearance)
#   kind 'c' circle: (x, y, r);  'r' rect: (x, y, hx, hy);  's' segment: (x1, y1, x2, y2, halfw)
shapes = []
pad_info = {}   # netname -> list of (ref, num, x, y, kind, params)
for ref, fp in fps.items():
    for pad in fp.Pads():
        pos = pad.GetPosition()
        x, y = pcbnew.ToMM(pos.x), pcbnew.ToMM(pos.y)
        bb = pad.GetBoundingBox()
        hx = pcbnew.ToMM(bb.GetWidth()) / 2
        hy = pcbnew.ToMM(bb.GetHeight()) / 2
        nn = pad.GetNetname() or None
        is_hole = pad.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH
        shp = pad.GetShape(pcbnew.F_Cu)
        if shp == pcbnew.PAD_SHAPE_CIRCLE or (shp == pcbnew.PAD_SHAPE_OVAL and abs(hx - hy) < 0.1):
            kind, prm = "c", (x, y, max(hx, hy))
        else:
            kind, prm = "r", (x, y, hx, hy)
        if pad.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH):
            play = (0, 1)
        else:                                  # surface-mount: one copper layer only
            play = (0,) if pad.IsOnLayer(pcbnew.F_Cu) else (1,)
        shapes.append((kind, play, nn, prm, 0.1 if is_hole else 0.0))
        if nn:
            pad_info.setdefault(nn, []).append((ref, pad.GetNumber(), x, y, kind, prm, play))


def dist_field(kind, prm, i0, i1, j0, j1):
    gx = XS[i0:i1][None, :]
    gy = YS[j0:j1][:, None]
    if kind == "c":
        x, y, r = prm
        return np.hypot(gx - x, gy - y) - r
    if kind == "r":
        x, y, hx, hy = prm
        qx = np.abs(gx - x) - hx
        qy = np.abs(gy - y) - hy
        # signed distance: positive outside the rectangle, negative inside
        return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0)
    x1, y1, x2, y2, hw = prm
    vx, vy = x2 - x1, y2 - y1
    L2 = vx * vx + vy * vy
    if L2 == 0:
        t = 0.0
    else:
        t = np.clip(((gx - x1) * vx + (gy - y1) * vy) / L2, 0, 1)
    return np.hypot(gx - (x1 + t * vx), gy - (y1 + t * vy)) - hw


def shape_bbox(kind, prm):
    if kind == "c":
        x, y, r = prm
        return x - r, y - r, x + r, y + r
    if kind == "r":
        x, y, hx, hy = prm
        return x - hx, y - hy, x + hx, y + hy
    x1, y1, x2, y2, hw = prm
    return min(x1, x2) - hw, min(y1, y2) - hw, max(x1, x2) + hw, max(y1, y2) + hw


def rasterize(mask, kind, prm, infl, val=True):
    x0, y0, x1, y1 = shape_bbox(kind, prm)
    i0 = max(int(math.floor((x0 - infl) / G)), 0)
    i1 = min(int(math.ceil((x1 + infl) / G)) + 1, NX)
    j0 = max(int(math.floor((y0 - infl) / G)), 0)
    j1 = min(int(math.ceil((y1 + infl) / G)) + 1, NY)
    if i0 >= i1 or j0 >= j1:
        return
    d = dist_field(kind, prm, i0, i1, j0, j1)
    mask[j0:j1, i0:i1] |= d < infl


def build_masks(netname, w):
    """Per-layer 'track centre may not go here' and 'via may not go here' masks."""
    blk = [np.zeros((NY, NX), bool), np.zeros((NY, NX), bool)]
    vblk = np.zeros((NY, NX), bool)
    for kind, lays, nn, prm, extra in shapes:
        if nn == netname:
            # no via on top of a pad or via of the same net (drilled holes would
            # collide; via-in-pad on SMD pads wicks solder)
            if kind in ("c", "r"):
                rasterize(vblk, kind, prm, VIA_D / 2 + 0.3)
            continue
        for L in lays:
            rasterize(blk[L], kind, prm, w / 2 + CLR + MARGIN + extra)
        rasterize(vblk, kind, prm, VIA_D / 2 + CLR + MARGIN + extra + 0.05)
    # board edge, by true distance (the grid can overshoot the far edge slightly)
    e = w / 2 + EDGE_CLR + MARGIN
    ve = VIA_D / 2 + EDGE_CLR + MARGIN
    for m, d in ((blk[0], e), (blk[1], e), (vblk, ve)):
        m[YS < d, :] = True
        m[YS > H - d, :] = True
        m[:, XS < d] = True
        m[:, XS > W - d] = True
    # areas a board keeps some nets out of: NET_KEEPOUT = [(nets, (x0, y0, x1, y1)), ...]
    # (gpib1: no GPIB track near the switching regulator)
    for nets, (x0, y0, x1, y1) in globals().get("NET_KEEPOUT", ()):
        if netname in nets:
            sel = np.ix_((YS >= y0) & (YS <= y1), (XS >= x0) & (XS <= x1))
            blk[0][sel] = True
            blk[1][sel] = True
    vblk |= blk[0] | blk[1]
    return blk, vblk


def pad_cells(prm_kind, prm):
    """Grid cells whose centre lies inside the pad copper."""
    kind, p = prm_kind, prm
    x0, y0, x1, y1 = shape_bbox(kind, p)
    i0, i1 = int(math.floor(x0 / G)), int(math.ceil(x1 / G)) + 1
    j0, j1 = int(math.floor(y0 / G)), int(math.ceil(y1 / G)) + 1
    d = dist_field(kind, p, i0, i1, j0, j1)
    jj, ii = np.nonzero(d < -0.05)
    cells = [(j + j0, i + i0) for j, i in zip(jj, ii)]
    if not cells:          # narrow SMD pad between grid lines: use the nearest cell
        cells = [(int(round(p[1] / G)), int(round(p[0] / G)))]
    return cells


DIRS = [(1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1), (0, -1), (1, -1)]
STEP = [1.0, math.sqrt(2)] * 4
BEND = {0: 0.0, 1: 1.5, 2: 4.0, 3: 30.0, 4: 1e9}


def astar(sources, targets, blk, vblk, anchors):
    """sources/targets: sets of (L, j, i). Returns list of nodes or None."""
    bl = [blk[0].ravel().tolist(), blk[1].ravel().tolist()]
    vb = vblk.ravel().tolist()
    # heuristic: euclidean (cells) to nearest anchor
    ay = np.array([a[0] for a in anchors], float)
    ax = np.array([a[1] for a in anchors], float)
    jj, ii = np.mgrid[0:NY, 0:NX]
    h = np.full((NY, NX), np.inf)
    for k in range(0, len(ax), 64):
        dd = np.hypot(jj[..., None] - ay[None, None, k:k + 64],
                      ii[..., None] - ax[None, None, k:k + 64]).min(axis=2)
        h = np.minimum(h, dd)
    hl = h.ravel().tolist()
    gbest = {}
    parent = {}
    dirof = {}
    pq = []
    for (L, j, i) in sources:
        k = (L, j, i)
        gbest[k] = 0.0
        parent[k] = None
        dirof[k] = -1
        heapq.heappush(pq, (hl[j * NX + i], 0.0, k))
    while pq:
        f, g, k = heapq.heappop(pq)
        if g > gbest.get(k, 1e18):
            continue
        if k in targets:
            path = []
            while k is not None:
                path.append(k)
                k = parent[k]
            return path[::-1]
        L, j, i = k
        d0 = dirof[k]
        lc = LAYER_COST[L]
        row = bl[L]
        for d, (di, dj) in enumerate(DIRS):
            ni, nj = i + di, j + dj
            if ni < 0 or nj < 0 or ni >= NX or nj >= NY:
                continue
            if row[nj * NX + ni]:
                continue
            if di and dj and (row[j * NX + ni] or row[nj * NX + i]):
                continue
            bp = 0.0
            if d0 >= 0:
                t = abs(d - d0) % 8
                bp = BEND[min(t, 8 - t)]
            ng = g + STEP[d] * lc + bp
            nk = (L, nj, ni)
            if ng < gbest.get(nk, 1e18):
                gbest[nk] = ng
                parent[nk] = k
                dirof[nk] = d
                heapq.heappush(pq, (ng + hl[nj * NX + ni], ng, nk))
        # via
        if not vb[j * NX + i]:
            nk = (1 - L, j, i)
            ng = g + VIA_COST
            if ng < gbest.get(nk, 1e18):
                gbest[nk] = ng
                parent[nk] = k
                dirof[nk] = -1
                heapq.heappush(pq, (ng + hl[j * NX + i], ng, nk))
    return None


def add_track(netname, a, b, layer_idx, w):
    t = pcbnew.PCB_TRACK(board)
    t.SetStart(P(*a))
    t.SetEnd(P(*b))
    t.SetWidth(mm(w))
    t.SetLayer(LAYERS[layer_idx])
    t.SetNet(net[netname])
    board.Add(t)
    shapes.append(("s", (layer_idx,), netname, (a[0], a[1], b[0], b[1], w / 2), 0.0))


def add_via(netname, x, y):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(P(x, y))
    v.SetViaType(pcbnew.VIATYPE_THROUGH)
    v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu)
    v.SetDrill(mm(VIA_DRILL))
    try:
        v.SetWidth(mm(VIA_D))
    except TypeError:
        v.SetWidth(pcbnew.F_Cu, mm(VIA_D))
    v.SetNet(net[netname])
    board.Add(v)
    shapes.append(("c", (0, 1), netname, (x, y, VIA_D / 2), 0.0))
    return v


def emit_path(netname, path, w, start_pad, end_pad):
    """Turn a node path into merged track segments and vias."""
    def xy(n):
        return (n[2] * G, n[1] * G)
    pts = [path[0]]
    for a, b, c in zip(path, path[1:], path[2:]):
        if a[0] != b[0] or b[0] != c[0]:
            pts.append(b)
            continue
        if (b[1] - a[1], b[2] - a[2]) != (c[1] - b[1], c[2] - b[2]):
            pts.append(b)
    if len(path) > 1:
        pts.append(path[-1])
    for a, b in zip(pts, pts[1:]):
        if a[0] != b[0]:
            add_via(netname, *xy(a))
        elif (a[1], a[2]) != (b[1], b[2]):
            add_track(netname, xy(a), xy(b), a[0], w)
    # stubs to pad centres so the track lands squarely on the pad
    for pad, node in ((start_pad, path[0]), (end_pad, path[-1])):
        if pad is not None:
            px, py = pad
            nx_, ny_ = xy(node)
            if abs(px - nx_) > 1e-6 or abs(py - ny_) > 1e-6:
                add_track(netname, (nx_, ny_), (px, py), node[0], w)


failures = []


def route_net(netname, only=None):
    pads = pad_info.get(netname, [])
    if only:                                   # route just this subset of the net's pads
        pads = [p for p in pads if (p[0], p[1]) in only]
    if len(pads) < 2:
        return
    # connect these pads first, in this order (e.g. the load-current ground path)
    first = PAD_FIRST.get(netname, [])
    pads = sorted(pads, key=lambda p: first.index((p[0], p[1])) if (p[0], p[1]) in first else len(first))
    w0 = width_of(netname)
    # fall back to narrower tracks where a wide one can't squeeze between
    # header pins (2.54 mm pitch, 1.7 mm pads leave room for 0.3 mm)
    widths = [w0] + [w for w in (0.5, 0.3) if w < w0]
    masks = {}

    def get_masks(w):
        if w not in masks:
            masks[w] = build_masks(netname, w)
        return masks[w]

    cells_of = [pad_cells(p[4], p[5]) for p in pads]
    play_of = [p[6] for p in pads]
    order = [0]
    remaining = list(range(1, len(pads)))
    tree = set()
    cell_pad = {}

    def add_pad_to_tree(k):
        for (j, i) in cells_of[k]:
            for L in play_of[k]:
                tree.add((L, j, i))
                cell_pad[(L, j, i)] = (pads[k][2], pads[k][3])
    add_pad_to_tree(0)
    while remaining:
        tx = [pads[k][2] for k in order]
        ty = [pads[k][3] for k in order]
        listed = [r for r in remaining if (pads[r][0], pads[r][1]) in first]
        if listed:
            best = min(listed, key=lambda r: first.index((pads[r][0], pads[r][1])))
        else:
            best = min(remaining, key=lambda r: min(math.hypot(pads[r][2] - a, pads[r][3] - b)
                                                     for a, b in zip(tx, ty)))
        remaining.remove(best)
        path = None
        for w in widths:
            blk, vblk = get_masks(w)
            src = {(L, j, i) for (j, i) in cells_of[best] for L in play_of[best] if not blk[L][j, i]}
            if not src:
                continue
            anchors = [(j, i) for (L, j, i) in tree]
            if len(anchors) > 600:
                anchors = anchors[:: len(anchors) // 600 + 1]
            path = astar(src, tree, blk, vblk, anchors)
            if path is not None:
                break
        if path is None:
            failures.append((netname, pads[best][0] + "." + pads[best][1]))
            continue
        if w != w0:
            print("   ", netname, pads[best][0] + "." + pads[best][1], "necked to", w)
        emit_path(netname, path, w, (pads[best][2], pads[best][3]), cell_pad.get(path[-1]))
        for n in path:
            tree.add(n)
        for a, b in zip(path, path[1:]):
            if a[0] != b[0]:
                tree.add((0, a[1], a[2]))
                tree.add((1, a[1], a[2]))
        order.append(best)
        add_pad_to_tree(best)



# Footprint keep-out (rule) areas, e.g. under the Pico's USB connector and
# debug pads: treat their bounding boxes as copper of no net so the router
# stays out of them.
for fp in fps.values():
    for z in fp.Zones():
        if not (z.GetIsRuleArea() and z.GetDoNotAllowTracks()):
            continue
        bb = z.GetBoundingBox()
        cx, cy = pcbnew.ToMM(bb.GetCenter().x), pcbnew.ToMM(bb.GetCenter().y)
        hx, hy = pcbnew.ToMM(bb.GetWidth()) / 2, pcbnew.ToMM(bb.GetHeight()) / 2
        lays = tuple(i for i, L in enumerate(LAYERS) if z.IsOnLayer(L))
        if lays:
            shapes.append(("r", lays, "__keepout__", (cx, cy, hx, hy), 0.0))
            print("keep-out", fp.GetReference(), round(cx, 2), round(cy, 2), lays)
