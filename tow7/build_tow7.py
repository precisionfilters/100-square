"""TOW7 v2: 7-way trailer light pass-through on 1/4" quick-connect tabs.

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_tow7.py

Same circuit as the Trailer Light Interface Rev J (archive/trailer_light_revJ),
on the series 99.5 x 99.5 mm outline, with every wire on a vertical 6.35 mm
(0.250") male quick-connect tab (Keystone 1287-ST) instead of WAGO blocks:

  J1-J7    IN from the 7-way pigtail, Jn = SAE J2863 cavity n:
           1 GND  2 BRAKE  3 TAIL  4 +12V AUX  5 LEFT  6 RIGHT  7 REV
  J11-J17  OUT to the trailer lights, J1n straight below Jn (same line)
  J21      +12V AUX through F1 (20 A)
  J22      TAIL through F2 (10 A)
  J23      REV through F3 (10 A)
  J24      BRAKE again, at the bottom of the BRAKE column: the breakaway
           switch's output (trailer battery -> switch -> brake magnets)
  J31, J32 extra GND (J32 under the LEFT column)
  F1-F3    ATO/ATC blade sockets for Type I auto-reset breakers
  LED1-6   line indicators: line -> 2k2 -> 1N4148 -> LED -> GND, each
           standing above its own IN tab
  D7       1N5408 from GND to BRAKE (cathode on BRAKE), lying across the
           BRAKE lane's left edge below the OUT tab: carries the brake
           magnets' current when the 7-way plug is pulled while braking, so
           their kickback can't reach the LED

Layout: one column per line, 11 mm apart. From the top: LED, IN tab, OUT
tab, and for TAIL / +12V AUX / REV the breaker and the fused tab below. The
wires leave the tabs straight up, so the board needs no wire room. Each line
is a 9 mm copper lane on both layers (1 oz copper is enough for 20 A).

Finger room (../lib/check_connector_room.py): the tabs lie with the blade
across the column (rotation 90), so a receptacle is pinched from above and
below. Each row keeps 6 mm clear above and below its receptacles (8.5 x
6.5 mm): the LED stacks end above the IN row's grip zone, the IN and OUT rows
are 15.5 mm apart, and the breakers sit between the OUT row's and the fused
row's grip zones. Side by side, neighbouring receptacles are 2.5 mm apart.
"""
import os

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "tow7.kicad_pcb")
KLIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                    "share", "kicad", "footprints")
SERIES = os.path.join(HERE, "..", "lib", "rv_series.pretty")

W, H = 99.5, 99.5
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()
board.SetCopperLayerCount(2)
ds = board.GetDesignSettings()
nc = ds.m_NetSettings.GetDefaultNetclass()
nc.SetClearance(mm(0.3))
nc.SetTrackWidth(mm(0.5))
nc.SetViaDiameter(mm(1.4))
nc.SetViaDrill(mm(0.8))
ds.m_MinClearance = mm(0.2)
ds.m_TrackMinWidth = mm(0.25)

# ---------------------------------------------------------------- geometry
SIG = ["GND", "BRAKE", "TAIL", "AUX", "LEFT", "RIGHT", "REV"]   # cavity 1-7
X = [7.5 + 11.0 * i for i in range(7)]         # column (lane) centres
LW = 4.5                                       # lane half width: 9 mm, 2 mm gaps
# Tabs at rotation 90: legs at x -/+ 2.54, receptacle 8.5 (x) by 6.5 (y), and
# 6 mm of grip zone above and below it, so nothing else within y +/- 9.25.
TROT = 90
YA, YB = 29.0, 44.5                            # IN row, OUT row (tab centres)
LANE_TOP = YA - 3.6
LANE_BOT = YB + 3.6                            # lanes that stop below the OUT tabs
YR = 17.5                                      # LED stacks: R pad 1 (line side)
YDK = round(YR - 7.6, 3)                                # diode cathode pad
YLK = round(YDK - 5.8, 3)                               # LED cathode pad (top)
FY = 58.5                                      # breaker pin 1 (top) pads
YD7 = 65.0                                     # D7 pads (K in the BRAKE lane, A on GND to its left)
XD7 = 7.5 + 11.0 - 2.0                         # D7 cathode pad x (BRAKE column - 2)
YF = 85.5                                      # fused / extra tabs
FUSED = {2: ("F2", "ATO 10A", "TAIL_F", "J22"), 3: ("F1", "ATO 20A", "AUX_F", "J21"),
         6: ("F3", "ATO 10A", "REV_F", "J23")}
# F2 and F1 sit in neighbouring columns: move each 1.5 mm away from the other
# (pads still inside the lane) so there's room to pull the breakers.
FSHIFT = {2: -1.5, 3: 1.5, 6: 0.0}
LED_COLOUR = {1: "blue", 2: "green", 3: "red", 4: "amber", 5: "amber", 6: "white"}
LED_NUM = {1: 1, 2: 2, 3: 3, 4: 4, 5: 5, 6: 6}  # LEDn sits on cavity n+1

# ---------------------------------------------------------------- parts
TAB = (SERIES, "rv_series", "Keystone_1287-ST_QuickFit_6.35mm_Vertical")
ATO = (os.path.join(KLIB, "Fuse.pretty"), "Fuse", "FuseHolder_Blade_ATO_Littelfuse_FLR_178.6165")
RV = (os.path.join(KLIB, "Resistor_THT.pretty"), "Resistor_THT",
      "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
DV = (os.path.join(KLIB, "Diode_THT.pretty"), "Diode_THT", "D_DO-35_SOD27_P2.54mm_Vertical_CathodeUp")
D201V = (os.path.join(KLIB, "Diode_THT.pretty"), "Diode_THT", "D_DO-201AD_P5.08mm_Vertical_AnodeUp")
LED5 = (os.path.join(KLIB, "LED_THT.pretty"), "LED_THT", "LED_D5.0mm")
HOLE = (os.path.join(KLIB, "MountingHole.pretty"), "MountingHole", "MountingHole_3.2mm_M3")

PARTS = [
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (95.5, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, 95.5), 0, {}),
    ("H4", HOLE, "M3", (95.5, 95.5), 0, {}),
    ("J31", TAB, "EXTRA GND", (X[0], YF), TROT, {"1": "GND"}),
    ("J32", TAB, "EXTRA GND", (X[4], YF), TROT, {"1": "GND"}),       # GND pour under the LEFT column
    # breakaway switch output: the BRAKE lane runs on down to it
    ("J24", TAB, "BREAKAWAY", (X[1], YF), TROT, {"1": "BRAKE"}),
    # brake magnet freewheel: K (body) in the BRAKE lane, A to the left on the GND pour
    ("D7", D201V, "1N5408", (XD7, YD7), 180, {"1": "BRAKE", "2": "GND"}),
]
for i, s in enumerate(SIG):
    PARTS += [
        (f"J{i + 1}", TAB, f"IN {s}", (X[i], YA), TROT, {"1": s}),
        (f"J{i + 11}", TAB, f"OUT {s}", (X[i], YB), TROT, {"1": s}),
    ]
for i, (ref, val, fnet, jref) in FUSED.items():
    # rotated 270: pin 1 pads at the top (y FY .. FY+3.5), pin 2 below; pads at x and x-2.5
    PARTS += [
        (ref, ATO, val, (X[i] + 1.25 + FSHIFT[i], FY), 270, {"1": SIG[i], "2": fnet}),
        (jref, TAB, "FUSED", (X[i], YF), TROT, {"1": fnet}),
    ]
for i in range(1, 7):
    n = LED_NUM[i]
    PARTS += [
        (f"R{n}", RV, "2k2", (X[i], YR), 90, {"1": SIG[i], "2": f"RD{n}"}),
        (f"D{n}", DV, "1N4148", (X[i], YDK), 270, {"1": f"DL{n}", "2": f"RD{n}"}),
        (f"LED{n}", LED5, f"LED {LED_COLOUR[i]}", (X[i], YLK), 270, {"1": "GND", "2": f"DL{n}"}),
    ]

net = {}


def get_net(name):
    if name not in net:
        ni = pcbnew.NETINFO_ITEM(board, name)
        board.Add(ni)
        net[name] = ni
    return net[name]


HEAVY = ("J", "F")
fps = {}
for ref, (lib, nick, name), val, (x, y), rot, pins in PARTS:
    fp = pcbnew.FootprintLoad(lib, name)
    assert fp is not None, name
    fp.SetFPID(pcbnew.LIB_ID(nick, name))
    fp.SetReference(ref)
    fp.SetValue(val)
    board.Add(fp)
    fp.SetPosition(P(x, y))
    fp.SetOrientationDegrees(rot)
    if ref.startswith("D"):            # the diode's "K" marker would sit on the LED outline
        for g in fp.GraphicalItems():
            if isinstance(g, pcbnew.PCB_TEXT) and g.GetText() == "K":
                g.SetLayer(pcbnew.F_Fab)
    for p in fp.Pads():
        if p.GetNumber() in pins:
            p.SetNet(get_net(pins[p.GetNumber()]))
        if ref.startswith(HEAVY):
            p.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
    fps[ref] = fp


def pads(ref, num):
    return sorted((round(pcbnew.ToMM(p.GetPosition().x), 3), round(pcbnew.ToMM(p.GetPosition().y), 3))
                  for p in fps[ref].Pads() if p.GetNumber() == num)


# the zones and tracks below assume these pad spots
for i, (ref, *_r) in FUSED.items():
    xl, xr = round(X[i] - 1.25 + FSHIFT[i], 3), round(X[i] + 1.25 + FSHIFT[i], 3)
    assert pads(ref, "1") == [(xl, FY), (xl, FY + 3.5), (xr, FY), (xr, FY + 3.5)], pads(ref, "1")
    assert pads(ref, "2")[0] == (xl, round(FY + 9.3, 3)), pads(ref, "2")
    assert X[i] - LW < xl - 1.1 and xr + 1.1 < X[i] + LW, ref       # pads inside the lane
assert pads("D7", "1") == [(XD7, YD7)] and pads("D7", "2") == [(round(XD7 - 5.08, 3), YD7)], (pads("D7", "1"), pads("D7", "2"))
assert X[1] - LW + 0.5 + 1.6 <= XD7 and XD7 - 5.08 + 1.6 + 0.5 <= X[1] - LW, "D7 pads vs the lane edge"
assert pads("J1", "1") == [(round(X[0] - 2.54, 3), YA), (round(X[0] + 2.54, 3), YA)], pads("J1", "1")
assert pads("R1", "1") == [(X[1], YR)] and pads("R1", "2") == [(X[1], round(YR - 2.54, 3))], (pads("R1", "1"), pads("R1", "2"))
assert pads("D1", "1") == [(X[1], YDK)] and pads("D1", "2") == [(X[1], round(YDK + 2.54, 3))], (pads("D1", "1"), pads("D1", "2"))
assert pads("LED1", "1") == [(X[1], YLK)] and pads("LED1", "2") == [(X[1], round(YLK + 2.54, 3))], (pads("LED1", "1"), pads("LED1", "2"))

# ---------------------------------------------------------------- copper
F, B = pcbnew.F_Cu, pcbnew.B_Cu
BOTH = (F, B)


def track(pts, name, layer=F, width=0.5):
    for a, b in zip(pts, pts[1:]):
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(P(*a))
        t.SetEnd(P(*b))
        t.SetWidth(mm(width))
        t.SetLayer(layer)
        t.SetNet(get_net(name))
        board.Add(t)


def zone(pts, name, layers, priority=1, thermal=False, clearance=0.5):
    for layer in layers:
        z = pcbnew.ZONE(board)
        z.SetLayer(layer)
        z.SetNet(get_net(name))
        ol = z.Outline()
        ol.NewOutline()
        for x, y in pts:
            ol.Append(mm(x), mm(y))
        z.SetLocalClearance(mm(clearance))
        z.SetMinThickness(mm(0.3))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL if thermal else pcbnew.ZONE_CONNECTION_FULL)
        z.SetThermalReliefGap(mm(0.5))
        z.SetThermalReliefSpokeWidth(mm(0.6))
        # the GND pour drops stray islands; the drawn shapes keep their copper
        z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS if priority == 0
                               else pcbnew.ISLAND_REMOVAL_MODE_NEVER)
        z.SetAssignedPriority(priority)
        board.Add(z)


def rect(x1, y1, x2, y2):
    return [(x1, y1), (x2, y1), (x2, y2), (x1, y2)]


for i, s in enumerate(SIG):
    bottom = FY + 4.9 if i in FUSED else YF + 3.6 if s == "BRAKE" else LANE_BOT   # fused lines run on to pin 1, BRAKE to J24
    zone(rect(X[i] - LW, LANE_TOP, X[i] + LW, bottom), s, BOTH)
    if i in FUSED:                                          # pin 2 -> fused tab
        zone(rect(X[i] - LW, FY + 7.6, X[i] + LW, YF + 3.6), FUSED[i][2], BOTH)

# GND everywhere else, both layers (lowest priority)
zone(rect(0.3, 0.3, W - 0.3, H - 0.3), "GND", BOTH, priority=0, thermal=True)

# LED stacks: lane -> R pad 1; R pad 2 -> diode anode; diode cathode -> LED anode
for i in range(1, 7):
    n = LED_NUM[i]
    track([(X[i], LANE_TOP + 0.4), (X[i], YR)], SIG[i])
    track([(X[i], YR - 2.54), (X[i], YDK + 2.54)], f"RD{n}")
    track([(X[i], YDK), (X[i], YLK + 2.54)], f"DL{n}")

# ---------------------------------------------------------------- outline
edge = pcbnew.PCB_SHAPE(board)
edge.SetShape(pcbnew.SHAPE_T_RECT)
edge.SetStart(P(0, 0))
edge.SetEnd(P(W, H))
edge.SetLayer(pcbnew.Edge_Cuts)
edge.SetWidth(mm(0.1))
board.Add(edge)

# ---------------------------------------------------------------- silkscreen


def silk(text, x, y, size=1.0, rot=0, layer=pcbnew.F_SilkS, bold=False, just=None):
    t = pcbnew.PCB_TEXT(board)
    t.SetText(text)
    t.SetPosition(P(x, y))
    t.SetLayer(layer)
    t.SetTextSize(P(size, size))
    t.SetTextThickness(mm(size * (0.2 if bold else 0.15)))
    t.SetTextAngleDegrees(rot)
    if just == "left":
        t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_LEFT)
    elif just == "right":
        t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_RIGHT)
    if layer == pcbnew.B_SilkS:
        t.SetMirrored(True)
    board.Add(t)
    return t


exec(open(os.path.join(HERE, "silk_tow7.py")).read())

pcbnew.ZONE_FILLER(board).Fill(board.Zones())
board.Save(OUT)
print("saved", OUT)
print("FAILURES: none")
