"""4 x T9A power relay board (series board, chains in pairs).

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_relay4.py

Series board (see ../BOARD_SERIES.md): 99.5 x 99.5 mm, standard M3 holes,
20-pin bank headers; the 12 V input tabs sit on the lower-left edge (the
relays fill the series' standard top-left spot).

  IN   (J1, left edge)  OUT-SINK bank from e.g. the IO16 board:
                        pins 1,3 = V+; 5,7,9,11 = relays K1-K4; 13-19 = ch 5-8
  THRU (J2, right edge) pins 1,3 = V+; 5,7,9,11 = IN ch 5-8 (moved down so an
                        identical second board picks them up as its K1-K4);
                        13-19 not connected
  12 V IN (J5 +12V, J50 GND: 6.35 mm tabs, lower-left edge below J1)
                        +12 V through D1 (bottom-left corner) to V+
  all even bank pins = GND

Each relay coil sits between V+ and its channel pin (the OUT-SINK bank pulls
the channel to GND). Local flyback diode and an LED across every coil.
Relay contacts are NOT connected to the board: loads go to the relay's
6.35 mm quick-connect tabs. Contact pins are soldered for strength only and
kept 3.2 mm clear of all other copper by keep-outs in the footprint.
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "relay4.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")

W, H = 99.5, 99.5          # series standard outline
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

# footprints: (library, name); an absolute library path wins in os.path.join
T9A = (os.path.join(HERE, "..", "lib", "rv_series"), "Relay_TE_T9A_PCB_Generic")
QC_TAB = (os.path.join(HERE, "..", "lib", "rv_series"), "Keystone_1287-ST_QuickFit_6.35mm_Vertical")
IDC20 = ("Connector_IDC", "IDC-Header_2x10_P2.54mm_Vertical")
D201V = ("Diode_THT", "D_DO-201AD_P5.08mm_Vertical_AnodeUp")
DO41 = ("Diode_THT", "D_DO-41_SOD81_P10.16mm_Horizontal")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
LED3 = ("LED_THT", "LED_D3.0mm")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")


def bank(first_two, chans):
    """Series bank pinout: 1,3 = supply/common (never GND), 5..19 odd = ch 1-8, evens GND.
    Channel entries of None are left unconnected."""
    pins = {str(p): "GND" for p in range(2, 21, 2)}
    if first_two:
        pins["1"] = pins["3"] = first_two
    for k in range(8):
        if k < len(chans) and chans[k]:
            pins[str(5 + 2 * k)] = chans[k]
    return pins


RLY = range(1, 5)
# relay pad 1 positions (top view); bodies 27.43 x 32.51 mm in a 2 x 2 grid
K_POS = {1: (37.08, 9.56), 2: (77.08, 9.56), 3: (37.08, 53.56), 4: (77.08, 53.56)}

PARTS = [
    # 12 V tabs on the free lower-left edge below J1, blades along Y so the
    # receptacles are pinched from the board edge and from the strip beside
    # them (6 mm each side, clear of K3); 12 mm apart, clear of J1's pull room
    # above and H3's standoff below
    ("J50", QC_TAB, "GND IN", (5.5, 71.0), 0, {"1": "GND"}),
    ("J5", QC_TAB, "+12V IN", (5.5, 83.0), 0, {"1": "+12V_IN"}),
    # reverse-polarity diode in the bottom-left corner, beside H3 and below
    # the tabs' finger room
    ("D1", D201V, "1N5822", (12.0, 93.3), 0, {"1": "V+", "2": "+12V_IN"}),
    ("J1", IDC20, "IN", (6.9, 55.73), 180,
     bank("V+", [f"CH{n}" for n in RLY] + [f"P{n}" for n in range(5, 9)])),
    ("J2", IDC20, "THRU", (92.75, 32.87), 0,
     bank("V+", [f"P{n}" for n in range(5, 9)] + [None] * 4)),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (95.5, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, 95.5), 0, {}),
    ("H4", HOLE, "M3", (95.5, 95.5), 0, {}),
]
for n in RLY:
    px, py = K_POS[n]
    yb = py + 32.0                         # component strip just below the relay
    PARTS += [
        (f"K{n}", T9A, "T9AS1D22-12", (px, py), 0, {"4": "V+", "5": f"CH{n}"}),
        (f"D{n}1", DO41, "1N4001", (px - 7.0, yb), 180, {"1": "V+", "2": f"CH{n}"}),
        (f"R{n}1", RV, "2k2", (px - 9.5, yb + 4.3), 0, {"1": "V+", "2": f"LA{n}"}),
        (f"D{n}2", LED3, "LED", (px - 15.0, yb + 4.3), 0, {"1": f"CH{n}", "2": f"LA{n}"}),
    ]

# ---------------------------------------------------------------- placement + router
# shared series code: nets, footprints and the grid maze router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# 12 V comes in on J5 through D1 and feeds V+ for the coils, the LEDs and both
# bank headers; route it first and wide.
PAD_FIRST = {"V+": [("D1", "1"), ("J1", "1"), ("J2", "1")]}
WID = {"+12V_IN": 1.0, "V+": 1.0, "GND": 1.0}
for n in range(1, 9):
    WID[f"CH{n}"] = 0.6
    WID[f"P{n}"] = 0.6

ROUTE_ORDER = ["+12V_IN", "V+"]
ROUTE_ORDER += [f"CH{n}" for n in RLY]
ROUTE_ORDER += [f"P{n}" for n in range(5, 9)]
ROUTE_ORDER += [f"LA{n}" for n in RLY]
ROUTE_ORDER += ["GND"]

_rf = os.path.join(HERE, "route_first.txt")
FIRST = os.environ.get("ROUTE_FIRST") or (open(_rf).read().strip() if os.path.exists(_rf) else "")
FIRST = [n for n in FIRST.split(",") if n and n in ROUTE_ORDER]
if FIRST:
    head = ["+12V_IN", "V+"]
    ROUTE_ORDER = head + FIRST + [n for n in ROUTE_ORDER if n not in head and n not in FIRST]
    print("route first:", ",".join(FIRST))
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)

for nn in ROUTE_ORDER:
    route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
# shared series code: stitching vias, outline, GND pours, silkscreen, save
SILK_FILE = "silk_relay4.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
