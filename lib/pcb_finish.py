"""Shared finishing steps for the rv_level_pcb series boards, exec'd at the
end of each build_*.py after routing (needs SILK_FILE = the board's silk
script): drop dangling stubs, GND stitching vias, board outline, GND pours on
both layers, silkscreen, zone fill (dropping stitching vias that missed the
fill), save, and the router's failure list.

A board with more than one ground (ohm1's isolated side) sets GROUND_POURS =
{net: [outline, ...]} (each outline a list of (x, y) points) before exec'ing
this file; each net is poured inside its own outlines and stitched where its
own routing masks allow. The default is GND over the whole board.
"""
# Drop short stubs with a loose end (a path that ended right on its own
# start can leave a 1-cell track touching nothing).
def _covered(pt, me):
    netc = me.GetNetCode()
    for t in board.GetTracks():
        if t is me or t.GetNetCode() != netc:
            continue
        if t.GetClass() == "PCB_VIA":
            if (t.GetPosition() - pt).EuclideanNorm() <= t.GetWidth(pcbnew.F_Cu) // 2:
                return True
        elif t.GetLayer() == me.GetLayer() and t.HitTest(pt, 0):
            return True
    for fp in fps.values():
        for pad in fp.Pads():
            if pad.GetNetCode() == netc and pad.HitTest(pt):
                return True
    return False


stubs = 0
for t in list(board.GetTracks()):
    if t.GetClass() == "PCB_TRACK" and t.GetLength() <= mm(0.3):
        if not (_covered(t.GetStart(), t) and _covered(t.GetEnd(), t)):
            board.Remove(t)
            stubs += 1
print("removed stubs:", stubs)

# SPLIT_T_JUNCTIONS (optional, default off): where a track ends part-way along
# another track of its net on the same layer, KiCad's DRC calls the end
# dangling. Split the other track at that point; the copper is unchanged.
if globals().get("SPLIT_T_JUNCTIONS"):
    _splits = 0
    _tr = [t for t in board.GetTracks() if t.GetClass() == "PCB_TRACK"]
    for t in _tr:
        for pt in (t.GetStart(), t.GetEnd()):
            for u in list(board.GetTracks()):
                if u is t or u.GetClass() != "PCB_TRACK" or u.GetNetCode() != t.GetNetCode() or u.GetLayer() != t.GetLayer():
                    continue
                a, e = u.GetStart(), u.GetEnd()
                if min((pt - a).EuclideanNorm(), (pt - e).EuclideanNorm()) <= mm(0.005):
                    continue
                ax, ay, ex, ey, px, py = (float(v) for v in (a.x, a.y, e.x, e.y, pt.x, pt.y))
                L2 = (ex - ax) ** 2 + (ey - ay) ** 2
                if L2 == 0:
                    continue
                k = ((px - ax) * (ex - ax) + (py - ay) * (ey - ay)) / L2
                if not 0 < k < 1:
                    continue
                if math.hypot(ax + k * (ex - ax) - px, ay + k * (ey - ay) - py) > mm(0.02):
                    continue
                v = pcbnew.PCB_TRACK(board)
                v.SetLayer(u.GetLayer())
                v.SetWidth(u.GetWidth())
                v.SetNet(u.GetNet())
                v.SetStart(pt)
                v.SetEnd(e)
                board.Add(v)
                u.SetEnd(pt)
                _splits += 1
                break
    print("T-junctions split:", _splits)

# ---------------------------------------------------------------- GND stitching
# A GND via wherever there is room on a 4 mm grid, so the top and bottom pours
# tie together and no scrap of pour is left as an island.
_FULL = [(0.3, 0.3), (W - 0.3, 0.3), (W - 0.3, H - 0.3), (0.3, H - 0.3)]
GROUND_POURS = globals().get("GROUND_POURS", {"GND": [_FULL]})
# optional: rectangles (x1, y1, x2, y2) kept free of stitching vias, e.g.
# under blocks of silkscreen notes so the text stays readable
STITCH_KEEPOUT = globals().get("STITCH_KEEPOUT", [])
n_stitch = 0
STITCH = []
for _pn in GROUND_POURS:
    blk_g, vblk_g = build_masks(_pn, 0.6)
    for yy in np.arange(6.0, H - 5.0, 4.0):
        for xx in np.arange(6.0, W - 5.0, 4.0):
            i, j = int(round(xx / G)), int(round(yy / G))
            if vblk_g[j, i]:
                continue
            if any(x1 - 0.6 <= xx <= x2 + 0.6 and y1 - 0.6 <= yy <= y2 + 0.6 for x1, y1, x2, y2 in STITCH_KEEPOUT):
                continue
            STITCH.append(add_via(_pn, i * G, j * G))
            n_stitch += 1
            rasterize(vblk_g, "c", (i * G, j * G, VIA_D / 2), VIA_D / 2 + 1.0)
print("stitching vias:", n_stitch)

# ---------------------------------------------------------------- outline
edge = pcbnew.PCB_SHAPE(board)
edge.SetShape(pcbnew.SHAPE_T_RECT)
edge.SetStart(P(0, 0))
edge.SetEnd(P(W, H))
edge.SetLayer(pcbnew.Edge_Cuts)
edge.SetWidth(mm(0.1))
board.Add(edge)

# ---------------------------------------------------------------- GND pours
def _pour(netname, pts, layer):
    z = pcbnew.ZONE(board)
    z.SetLayer(layer)
    z.SetNet(net[netname])
    ol = z.Outline()
    ol.NewOutline()
    for x, y in pts:
        ol.Append(mm(x), mm(y))
    z.SetLocalClearance(mm(0.4))
    z.SetMinThickness(mm(0.3))
    z.SetThermalReliefGap(mm(0.5))
    z.SetThermalReliefSpokeWidth(mm(0.6))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    board.Add(z)


for _pn, _outlines in GROUND_POURS.items():
    for _pts in _outlines:
        for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
            _pour(_pn, _pts, layer)

# ---------------------------------------------------------------- silkscreen


def silk(text, x, y, size=1.0, rot=0, layer=pcbnew.F_SilkS):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(text)
    t.SetPosition(P(x, y))
    t.SetLayer(layer)
    t.SetTextSize(P(size, size))
    t.SetTextThickness(mm(0.15 if size >= 1 else 0.12))
    t.SetTextAngleDegrees(rot)
    if layer == pcbnew.B_SilkS:
        t.SetMirrored(True)            # reads correctly when the board is flipped
    board.Add(t)
    return t


exec(open(os.path.join(HERE, SILK_FILE)).read())

pcbnew.ZONE_FILLER(board).Fill(board.Zones())
# drop stitching vias that didn't land in the GND fill on both layers (DRC
# would flag them as dangling), then refill
gnd_zones = [z for z in board.Zones() if not z.GetIsRuleArea() and z.GetNetname() in GROUND_POURS]
dropped = 0
for v in STITCH:
    pos = v.GetPosition()
    if not all(any(z.GetLayer() == L and z.GetNetname() == v.GetNetname() and z.HitTestFilledArea(L, pos)
                   for z in gnd_zones)
               for L in (pcbnew.F_Cu, pcbnew.B_Cu)):
        board.Remove(v)
        dropped += 1
if dropped:
    print("dropped stitching vias:", dropped)
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
board.Save(OUT)
print("saved", OUT)
print("FAILURES:", failures if failures else "none")
