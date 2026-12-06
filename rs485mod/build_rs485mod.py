"""RS485 plug-in module: the whole RS485 circuit of a Pico board on a small
board that plugs into the main board's U4: two 1x4 female headers on the
DIP-8 pattern.

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_rs485mod.py

Why: a DIP transceiver (MAX3485CPA+) costs about $6.50-9; a surface-mount
SP3485EN is under $1. On a module the cheap chip stays socketed (a
transceiver killed by a wiring fault is swapped in seconds), and the module
carries an SM712 TVS on the bus lines.

Plugs into the series RS485 socket (U4, standard 8-pin transceiver pinout):
    1 RO -> RX485   2 RE# -> DE485   3 DE -> DE485   4 DI <- TX485
    5 GND           6 A               7 B             8 3V3
Underneath: two 1x4 pieces of standard square-pin male header (0.64 mm) on
the DIP-8 pattern, in 1.0 mm holes.

On the module (everything the main board's RS485 block has, plus the TVS):
    U1  SP3485EN (3.3 V, SOIC-8), the standard transceiver pinout
    D1  SM712 (SOT-23): stand-off -7 / +12 V, the RS485 common-mode range, so
        it stays off in normal use; it conducts from about 13.3 V / -7.5 V
    C1  100n decoupling, right under U1 between its pins 5 (GND) and 8 (3V3)
    R5  10k RO pull-up, R4 10k DE pull-down (receive while the Pico boots)
    JP1 TERM: R1 120R across A-B (the two ends of the bus)
    JP2 BIAS: R2 330R A -> 3V3, R3 330R B -> GND, 1 % (one node per bus).
        Shunts go along the rows (pins 1-2 and 3-4; the silkscreen line
        between the rows marks them). 3V3 and GND are on the diagonal, so a
        shunt turned 90 degrees can't short them, but it reverses the bias.
        Vab = 3.3 V x 60R / (2 x 330R + 60R) = 0.27 V (0.26 V with ten
        receivers on the bus), above the SP3485's 0.2 V threshold

Size: 23.4 x 16.2 mm, with a 5.0 x 1.0 mm notch out of the top-right corner.
The plug's pin 1 sits 1.4 mm in from the top-left corner, so on the main
board the module covers U4 pin 1 + (-1.4 .. 22.0, -1.4 .. 14.8) mm, less
the notch (x 17.0 .. 22.0, y -1.4 .. -0.4). U4's courtyard on the main
boards is that outline, so DRC keeps every other part out from under it;
tc4's D28 sits in the notch.

Every part is on top (one side to solder, and one side for an assembler
if the module is ever built that way); surface-mount parts on hand-solder
pads (series rule). R4 and R5 sit between the plug's two pin rows. The
jumper headers are through-hole: trim their tails flush underneath, where
the module sits over the main board.
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "rs485mod.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")

W, H = 23.4, 16.2
NOTCH_X, NOTCH_Y = 18.4, 1.0          # top-right corner cut-out: x > NOTCH_X, y < NOTCH_Y
OUTLINE = [(0, 0), (NOTCH_X, 0), (NOTCH_X, NOTCH_Y), (W, NOTCH_Y), (W, H), (0, H)]
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

RVS = os.path.join(HERE, "..", "lib", "rv_series")
DIP8 = ("Package_DIP", "DIP-8_W7.62mm")
SOIC8 = (RVS, "SOIC-8_3.9x4.9mm_P1.27mm_HandSolder")
SOT23 = ("Package_TO_SOT_SMD", "SOT-23_Handsoldering")
R0805 = ("Resistor_SMD", "R_0805_2012Metric_Pad1.20x1.40mm_HandSolder")
C0805 = ("Capacitor_SMD", "C_0805_2012Metric_Pad1.18x1.45mm_HandSolder")
PH12 = ("Connector_PinHeader_2.54mm", "PinHeader_1x02_P2.54mm_Vertical")
PH22 = ("Connector_PinHeader_2.54mm", "PinHeader_2x02_P2.54mm_Vertical")

PIN1 = (1.4, 1.4)                     # the plug's pin 1 (= the socket's pin 1)
XCVR = {"1": "RX485", "2": "DE485", "3": "DE485", "4": "TX485",
        "5": "GND", "6": "RS_A", "7": "RS_B", "8": "3V3"}

PARTS = [
    ("J1", DIP8, "PLUG", PIN1, 0, dict(XCVR)),
    ("U1", SOIC8, "SP3485EN", (12.9, 5.2), 270, dict(XCVR)),     # A, B along its lower edge
    # BIAS jumper and its resistors in a column on the right; U1 and R2 / R3
    # stay 1.5 mm clear of JP2 (room for tweezers on the shunts)
    ("JP2", PH22, "BIAS", (19.0, 3.0), 0, {"1": "BIAS_A", "2": "3V3", "3": "GND", "4": "BIAS_B"}),
    ("R2", R0805, "330", (18.6, 10.8), 90, {"1": "BIAS_A", "2": "RS_A"}),
    ("R3", R0805, "330", (20.8, 10.8), 90, {"1": "BIAS_B", "2": "RS_B"}),
    # TERM jumper and its resistor, and the TVS, along the bottom edge
    ("JP1", PH12, "TERM", (2.2, 13.6), 90, {"1": "TERM_T", "2": "RS_B"}),
    ("R1", R0805, "120", (9.3, 13.4), 90, {"1": "TERM_T", "2": "RS_A"}),
    ("D1", SOT23, "SM712", (14.2, 13.9), 0, {"1": "RS_A", "2": "RS_B", "3": "GND"}),
    # decoupling right under U1, 3V3 pad by pin 8, GND pad by pin 5
    ("C1", C0805, "100n", (12.9, 10.9), 180, {"1": "3V3", "2": "GND"}),
    # on top between the plug's two pin rows (nothing else there: the pins
    # point down), next to the pins they join: R5 RO (1) - 3V3 (8),
    # R4 DE (2, 3) - GND (5)
    ("R5", R0805, "10k", (5.2, 2.0), 180, {"1": "3V3", "2": "RX485"}),
    ("R4", R0805, "10k", (5.2, 6.6), 0, {"1": "DE485", "2": "GND"}),
]
BOTTOM_SIDE = set()
PAD_DRILL = {"J1": 1.0}                # square 0.64 mm header pins

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# A board this small needs a finer grid and tighter rules than the series'
# 100 mm boards (0.254 mm grid, 0.2 mm clearance, 0.8 / 0.4 mm vias). These
# are still well inside JLCPCB's standard process (0.127 mm track and gap,
# 0.3 mm drill).
G, CLR = 0.127, 0.15
VIA_D, VIA_DRILL = 0.6, 0.3
NX, NY = int(round(W / G)) + 1, int(round(H / G)) + 1
XS = np.arange(NX) * G
YS = np.arange(NY) * G
# the notch is outside the board: keep copper out of it (and its edge margin)
_nx0 = NOTCH_X - EDGE_CLR
shapes.append(("r", (0, 1), "__keepout__",
               ((_nx0 + W) / 2 + 1, (NOTCH_Y + EDGE_CLR) / 2 - 1, (W - _nx0) / 2 + 1, (NOTCH_Y + EDGE_CLR) / 2 + 1), 0.0))

WID = {n: 0.25 for n in ("RX485", "TX485", "DE485", "TERM_T", "BIAS_A", "BIAS_B")}
WID.update({"GND": 0.3, "3V3": 0.3, "RS_A": 0.3, "RS_B": 0.3})
PAD_FIRST = {"GND": [("U1", "5"), ("C1", "2"), ("J1", "5"), ("R4", "2")],
             "3V3": [("U1", "8"), ("C1", "1"), ("J1", "8"), ("R5", "1")]}
ROUTE_ORDER = ["TX485", "DE485", "RX485", "3V3", "GND", "RS_A", "RS_B", "TERM_T",
               "BIAS_A", "BIAS_B"]
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)
for nn in ROUTE_ORDER:
    route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
_ins = 0.3
GROUND_POURS = {"GND": [[(_ins, _ins), (NOTCH_X - _ins, _ins), (NOTCH_X - _ins, NOTCH_Y + _ins),
                         (W - _ins, NOTCH_Y + _ins), (W - _ins, H - _ins), (_ins, H - _ins)]]}
SILK_FILE = "silk_rs485mod.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())

# pcb_finish draws a plain W x H rectangle: replace it with the notched outline
for d in list(board.GetDrawings()):
    if d.GetLayer() == pcbnew.Edge_Cuts:
        board.Remove(d)
for (x0, y0), (x1, y1) in zip(OUTLINE, OUTLINE[1:] + OUTLINE[:1]):
    seg = pcbnew.PCB_SHAPE(board)
    seg.SetShape(pcbnew.SHAPE_T_SEGMENT)
    seg.SetStart(P(x0, y0))
    seg.SetEnd(P(x1, y1))
    seg.SetLayer(pcbnew.Edge_Cuts)
    seg.SetWidth(mm(0.1))
    board.Add(seg)
pcbnew.ZONE_FILLER(board).Fill(board.Zones())
board.Save(OUT)
print("outline: notched,", len(OUTLINE), "sides")
