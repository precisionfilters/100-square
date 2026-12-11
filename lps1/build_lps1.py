"""LPS1: linear 12 V / 9 V / 5 V supply, 3 A, three fused outputs (see DESIGN.md).

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_lps1.py

Made for a CNC machine's 12 V loads: a mains transformer (off the board, a
100-120 VA toroid) isolates the supply, so the 0 V is bonded to earth at one
point only (JP5) and nothing switches. No mains on the board: the IEC inlet,
switch, primary fuse and transformer are on the chassis, and the board takes
the secondary's AC on two tabs.

  J1 / J2 AC IN    transformer secondary (15 V AC for 12 V out, 12 V AC for
                   9 V, 9 V AC for 5 V)
  D1-D4            bridge, SB560 Schottkys (5 A, 150 A surge; low drop, no
                   heatsink)
  C1 / C2          2 x 10,000 uF 35 V snap-in: VRAW
  F1               main fuse (ATO 5 A) VRAW -> VREG; the crowbar blows it
  U1               LM338T, top edge, its tab (= OUT) 1 mm over the edge to bolt
                   to a heatsink of 0.7 C/W or better through a mica pad
  R11-R14          120R / 360R + 390R + 270R: 12 V; JP1 (9V) shorts R14,
                   JP3 (5V) shorts R13 + R14. No shunt: 12 V, never more
  crowbar          TL431 (U2) on R31-R34 (2.67k + 3.40k + 3.01k / 2.00k:
                   13.8 V; JP2 (9V) 10.5 V; JP4 (5V) 6.25 V) -> BC327 (Q1)
                   -> BT152 SCR (Q2) across U1's input (VREG): if OUT runs
                   high, F1 blows from the reservoir and D6 pulls OUT down
  F2-F4            output fuses (ATO, sized per load), J4-J9 out tabs
  JP5              0 V to EARTH (J3): fit once per system
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.environ.get("PCB_OUT") or os.path.join(HERE, "lps1.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")
SERIES = os.path.join(HERE, "..", "lib", "rv_series")

W, H = 99.5, 99.5
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

# ---------------------------------------------------------------- footprints
TAB = (SERIES, "Keystone_1287-ST_QuickFit_6.35mm_Vertical")
ATO = ("Fuse", "FuseHolder_Blade_ATO_Littelfuse_FLR_178.6165")
TO220 = ("Package_TO_SOT_THT", "TO-220-3_Vertical")
TO92 = ("Package_TO_SOT_THT", "TO-92_Inline_Wide")
D201 = ("Diode_THT", "D_DO-201AD_P5.08mm_Vertical_AnodeUp")
D41 = ("Diode_THT", "D_DO-41_SOD81_P2.54mm_Vertical_AnodeUp")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
CSNAP = ("Capacitor_THT", "CP_Radial_D25.0mm_P10.00mm_SnapIn")
CP8 = ("Capacitor_THT", "CP_Radial_D8.0mm_P3.50mm")
CD6 = ("Capacitor_THT", "C_Disc_D6.0mm_W4.4mm_P5.00mm")   # 10u 50 V X7R radial MLCC (no electrolytics)
CD = ("Capacitor_THT", "C_Disc_D5.0mm_W2.5mm_P2.50mm")
LED3 = ("LED_THT", "LED_D3.0mm")
HDR2 = ("Connector_PinHeader_2.54mm", "PinHeader_1x02_P2.54mm_Vertical")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")

PARTS = [
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (95.5, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, 95.5), 0, {}),
    ("H4", HOLE, "M3", (95.5, 95.5), 0, {}),
    # AC in and EARTH: left edge, blades along Y
    ("J1", TAB, "AC IN", (5.5, 20.0), 0, {"1": "AC1"}),
    ("J2", TAB, "AC IN", (5.5, 34.0), 0, {"1": "AC2"}),
    ("J3", TAB, "EARTH", (5.5, 58.0), 0, {"1": "EARTH"}),
    # outputs: right edge, each + above its 0 V
    ("J4", TAB, "OUT1 +", (94.0, 20.0), 0, {"1": "O1"}),
    ("J5", TAB, "OUT1 0V", (94.0, 32.0), 0, {"1": "GND"}),
    ("J6", TAB, "OUT2 +", (94.0, 44.0), 0, {"1": "O2"}),
    ("J7", TAB, "OUT2 0V", (94.0, 56.0), 0, {"1": "GND"}),
    ("J8", TAB, "OUT3 +", (94.0, 68.0), 0, {"1": "O3"}),
    ("J9", TAB, "OUT3 0V", (94.0, 80.0), 0, {"1": "GND"}),
    # bridge (pad 1 = cathode): D1 / D3 on AC1, D2 / D4 on AC2
    ("D1", D201, "SB560", (18.0, 16.0), 0, {"1": "VRAW", "2": "AC1"}),
    ("D3", D201, "SB560", (18.0, 23.5), 0, {"1": "AC1", "2": "GND"}),
    ("D2", D201, "SB560", (18.0, 31.0), 0, {"1": "VRAW", "2": "AC2"}),
    ("D4", D201, "SB560", (18.0, 38.5), 0, {"1": "AC2", "2": "GND"}),
    # reservoir: two snap-ins along the bottom, and their bleeder
    ("C1", CSNAP, "10000u 35V", (22.0, 79.0), 0, {"1": "VRAW", "2": "GND"}),
    ("C2", CSNAP, "10000u 35V", (50.0, 79.0), 0, {"1": "VRAW", "2": "GND"}),
    ("R43", RV, "4k7", (28.0, 61.0), 0, {"1": "VRAW", "2": "GND"}),
    # main fuse; the red LED across it lights when it has blown
    ("F1", ATO, "5A", (27.5, 7.0), 0, {"1": "VRAW", "2": "VREG"}),
    ("R42", RV, "4k7", (27.0, 15.0), 0, {"1": "VRAW", "2": "FLED"}),
    ("D8", LED3, "red FUSE", (33.0, 15.0), 0, {"1": "VREG", "2": "FLED"}),
    # OUT LED
    ("R41", RV, "1k5", (38.5, 15.0), 0, {"1": "OUT", "2": "OLED"}),
    ("D7", LED3, "green OUT", (44.0, 15.0), 0, {"1": "GND", "2": "OLED"}),
    # regulator at the top edge, tab (= OUT) toward the edge
    ("U1", TO220, "LM338T", (50.0, 2.2), 0, {"1": "ADJ", "2": "OUT", "3": "VREG"}),
    ("C12", CD, "100n", (59.5, 3.8), 0, {"1": "VREG", "2": "GND"}),
    ("R11", RV, "120", (52.54, 8.5), 180, {"1": "OUT", "2": "ADJ"}),
    ("D6", D201, "1N5401", (57.0, 8.5), 0, {"1": "VREG", "2": "OUT"}),   # OUT above IN: protects U1; 200 A surge
    ("D5", D41, "1N4001", (52.0, 13.2), 0, {"1": "OUT", "2": "ADJ"}),    # discharges C11 into OUT
    ("C11", CD6, "10u", (57.1, 13.9), 0, {"1": "ADJ", "2": "GND"}),
    ("C13", CP8, "470u 25V", (66.6, 9.5), 0, {"1": "OUT", "2": "GND"}),
    ("C14", CD, "100n", (64.0, 18.5), 0, {"1": "OUT", "2": "GND"}),
    # voltage select: R12-R14, JP3 / JP1 (regulator) beside JP4 / JP2 (crowbar)
    ("R12", RV, "360", (43.0, 21.0), 0, {"1": "ADJ", "2": "RA"}),
    ("R13", RV, "390", (43.0, 25.0), 0, {"1": "RA", "2": "RB"}),
    ("R14", RV, "270", (43.0, 29.0), 0, {"1": "RB", "2": "GND"}),
    ("JP3", HDR2, "5V", (51.5, 21.0), 0, {"1": "RA", "2": "GND"}),
    ("JP1", HDR2, "9V", (51.5, 29.0), 0, {"1": "RB", "2": "GND"}),
    ("JP4", HDR2, "5V", (57.0, 21.0), 0, {"1": "OUT", "2": "CB2"}),
    ("JP2", HDR2, "9V", (57.0, 29.0), 0, {"1": "OUT", "2": "CB1"}),
    # crowbar: R31-R34 to the TL431, Q1 drives the SCR's gate
    ("R31", RV, "2k67", (43.0, 35.0), 0, {"1": "OUT", "2": "CB1"}),
    ("R32", RV, "3k40", (43.0, 39.0), 0, {"1": "CB1", "2": "CB2"}),
    ("R33", RV, "3k01", (43.0, 43.0), 0, {"1": "CB2", "2": "CREF"}),
    ("R34", RV, "2k00", (51.0, 43.0), 0, {"1": "CREF", "2": "GND"}),
    ("C31", CD, "100n", (51.0, 39.0), 0, {"1": "CREF", "2": "GND"}),
    ("U2", TO92, "TL431", (51.0, 48.0), 0, {"1": "CREF", "2": "GND", "3": "CRK"}),
    ("R36", RV, "1k", (43.0, 47.0), 0, {"1": "CRK", "2": "CRB"}),
    ("R35", RV, "10k", (43.0, 51.0), 0, {"1": "OUT", "2": "CRB"}),
    ("Q1", TO92, "BC327", (51.0, 55.0), 0, {"1": "CRC", "2": "CRB", "3": "OUT"}),
    ("R37", RV, "100", (59.0, 53.0), 0, {"1": "CRC", "2": "CRG"}),
    ("R38", RV, "1k", (59.0, 57.0), 0, {"1": "CRG", "2": "GND"}),
    ("Q2", TO220, "BT152-600R", (65.0, 31.0), 0, {"1": "GND", "2": "VREG", "3": "CRG"}),   # across U1's input
    ("D9", D201, "1N5822", (64.0, 38.0), 0, {"1": "OUT", "2": "GND"}),  # a load dragging OUT below 0 V
    # output fuses, standing, beside their tabs (pad 1 = OUT at the top)
    ("F2", ATO, "OUT1", (82.0, 10.0), 270, {"1": "OUT", "2": "O1"}),
    ("F3", ATO, "OUT2", (82.0, 33.0), 270, {"1": "OUT", "2": "O2"}),
    ("F4", ATO, "OUT3", (82.0, 56.0), 270, {"1": "OUT", "2": "O3"}),
    # 0 V to earth, once per system
    ("JP5", HDR2, "0V-EARTH", (10.0, 70.0), 0, {"1": "EARTH", "2": "GND"}),
]

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

if os.environ.get("PLACE_ONLY"):
    cy = {}
    for ref, fp in fps.items():
        c = fp.GetCourtyard(pcbnew.F_CrtYd)
        if c.OutlineCount():
            b = c.BBox()
            cy[ref] = [pcbnew.ToMM(v) for v in (b.GetLeft(), b.GetTop(), b.GetRight(), b.GetBottom())]
    refs = sorted(cy)
    for i, a in enumerate(refs):
        A = cy[a]
        if a != "U1" and (A[0] < 0.5 or A[1] < 0.3 or A[2] > W - 0.5 or A[3] > H - 0.5):   # U1's tab overhangs on purpose
            print("OFF BOARD", a, [round(v, 2) for v in A])
        for b in refs[i + 1:]:
            B = cy[b]
            if A[0] < B[2] and B[0] < A[2] and A[1] < B[3] and B[1] < A[3]:
                print("OVERLAP", a, b, round(min(A[2], B[2]) - max(A[0], B[0]), 2), round(min(A[3], B[3]) - max(A[1], B[1]), 2))
    board.Save(OUT)
    raise SystemExit(0)

# The power nets go in two passes: wide between the pads that carry the load
# current (about 5 A RMS on the AC side and into the reservoir, 3 A DC after),
# then 0.5 mm from one of those pads ("anchor") to the small parts on the
# same net, so no wide track has to squeeze up to a resistor or LED pad.
HEAVY = {
    "AC1": (2.5, [("J1", "1"), ("D1", "2"), ("D3", "1")], None),
    "AC2": (2.5, [("J2", "1"), ("D2", "2"), ("D4", "1")], None),
    "VRAW": (2.5, [("D1", "1"), ("D2", "1"), ("C1", "1"), ("C2", "1"), ("F1", "1")], ("C1", "1")),
    "VREG": (2.0, [("F1", "2"), ("U1", "3"), ("Q2", "2"), ("D6", "1")], ("U1", "3")),
    "OUT": (2.0, [("U1", "2"), ("F2", "1"), ("F3", "1"), ("F4", "1"), ("D9", "1"), ("C13", "1"), ("D6", "2")],
            ("U1", "2")),                  # R11 first from the anchor: it sets the output
    "O1": (2.0, [("F2", "2"), ("J4", "1")], None),
    "O2": (2.0, [("F3", "2"), ("J6", "1")], None),
    "O3": (2.0, [("F4", "2"), ("J8", "1")], None),
    "GND": (2.5, [("D3", "2"), ("D4", "2"), ("C1", "2"), ("C2", "2"), ("J5", "1"), ("J7", "1"), ("J9", "1"),
                  ("D9", "2")], ("C2", "2")),       # Q2's cathode: the pour (a fault pulse only)
}
FIRST_LIGHT = {"OUT": [("U1", "2"), ("R11", "1")]}
WID = {"EARTH": 1.0}
LAYER_COST = (1.0, 1.3)


def heavy(nn):
    w, pads, _ = HEAVY[nn]
    WID[nn] = w
    PAD_FIRST[nn] = pads
    route_net(nn, only=set(pads))
    print("routed", nn, "wide")


def light(nn):
    w, pads, anchor = HEAVY[nn]
    rest = {(p[0], p[1]) for p in pad_info.get(nn, [])} - set(pads)
    if anchor is None or not rest:
        return
    WID[nn] = 0.5
    PAD_FIRST[nn] = FIRST_LIGHT.get(nn, [anchor])
    route_net(nn, only=rest | {anchor})
    print("routed", nn, "light")


PAD_FIRST = {}
SIGNALS = ["ADJ", "RA", "RB", "CB1", "CB2", "CREF", "CRK", "CRB", "CRC", "CRG", "FLED", "OLED", "EARTH"]
assert set(SIGNALS) | set(HEAVY) >= set(pad_info), set(pad_info) - set(SIGNALS) - set(HEAVY)
for nn in ["AC1", "AC2", "VRAW", "VREG", "OUT", "O1", "O2", "O3", "GND"]:
    heavy(nn)
for nn in ["VRAW", "VREG", "OUT"]:
    light(nn)
for nn in SIGNALS:
    route_net(nn)
    print("routed", nn)
light("GND")

# heavy pads tie solid into the pours
for ref in ("J1", "J2", "J4", "J5", "J6", "J7", "J8", "J9", "C1", "C2", "F1", "F2", "F3", "F4",
            "D1", "D2", "D3", "D4", "Q2"):
    for pad in fps[ref].Pads():
        pad.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)

# ---------------------------------------------------------------- finish
# no stitching vias through the silkscreen notes (front voltage table; back
# parts list and the two blocks of math under C1 / C2)
STITCH_KEEPOUT = [(24.5, 43.0, 37.5, 52.5), (28.0, 20.3, 37.0, 36.8),
                  (26.5, 62.9, 55.5, 76.4), (26.5, 81.6, 55.5, 90.5)]
SILK_FILE = "silk_lps1.py"
SPLIT_T_JUNCTIONS = True   # a wide OUT track ends part-way along another by C13
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
