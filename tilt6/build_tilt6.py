"""TILT6: the trailer level panel for fresh2 (series board, no microcontroller).

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_tilt6.py

Series board (see ../BOARD_SERIES.md): 99.5 x 99.5 mm, standard M3 holes,
one 20-pin bank header. Six 10 mm LEDs in a cross, read like a bubble level:
the two greens in the middle light when the trailer is level, and a red
on an arm lights on the side that is low (blinking: nearly level).

  J1 (left edge, the standard bank spot): a load board on fresh2's OUT-SINK
     bank J1 (LEVEL LEDS), by a 20-way ribbon
       1, 3   V+ (12 V from fresh2)
       5      OUT1  D1 red    width, left low      (left arm)
       7      OUT2  D2 green  width level          (centre, left)
       9      OUT3  D3 red    width, right low     (right arm)
       11     OUT4  D4 red    length, front low    (top arm)
       13     OUT5  D5 green  length level         (centre, right)
       15     OUT6  D6 red    length, rear low     (bottom arm)
       17, 19 OUT7, OUT8: not connected (fresh2's spares)
       even   not connected: the LEDs need only V+ and their OUT pin, so a
              ribbon with one socket crimped backwards (pin n to pin 21-n)
              meets only open pins here and every LED stays off, instead
              of tying fresh2's V+ to its outputs

Each LED: V+ -> R -> anode, cathode -> OUTn (fresh2's ULN2803A sinks it).
R = (12 V - Vf - 0.9 V) / 10 mA: 910R red (Vf 2.0 V), 820R green (2.1-3.0 V).
fresh2's axis codes (its holding 0 / 1) decide which red is which: set them
so the left arm lights when the trailer's left side (as you face the
panel) is low and the top arm when the front is low.

No copper pours: the board has no GND net.
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.environ.get("PCB_OUT") or os.path.join(HERE, "tilt6.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")

W, H = 99.5, 99.5          # series standard outline
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

IDC20 = ("Connector_IDC", "IDC-Header_2x10_P2.54mm_Vertical")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
LED10 = ("LED_THT", "LED_D10.0mm")          # pad 1 (K) at the origin, body centre at +1.27 mm x
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")

# the cross: centre and arm length (LED body centres)
CX, CY, ARM = 56.0, 50.0, 29.0
LEDS = {   # n: (body centre, colour, value, label)
    1: ((CX - ARM, CY), "red", "910R"),
    2: ((CX - 7.0, CY), "green", "820R"),
    3: ((CX + ARM, CY), "red", "910R"),
    4: ((CX, CY - ARM), "red", "910R"),
    5: ((CX + 7.0, CY), "green", "820R"),
    6: ((CX, CY + ARM), "red", "910R"),
}
# each resistor's pad 1 (V+), next to its LED: under the row's LEDs, right of the column's
R_POS = {1: (CX - ARM - 1.27, CY + 9.0), 3: (CX + ARM - 1.27, CY + 9.0),
         2: (CX - 7.0 - 1.27, CY + 11.0), 5: (CX + 7.0 - 1.27, CY + 11.0),
         4: (CX + 8.0, CY - ARM), 6: (CX + 8.0, CY + ARM)}

j1 = {"1": "V+", "3": "V+"}
for n in LEDS:
    j1[str(2 * n + 3)] = f"OUT{n}"

PARTS = [
    ("J1", IDC20, "LEVEL LEDS", (6.9, 54.53), 180, j1),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (95.5, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, 95.5), 0, {}),
    ("H4", HOLE, "M3", (95.5, 95.5), 0, {}),
]
for n, ((x, y), colour, rval) in LEDS.items():
    PARTS += [
        (f"D{n}", LED10, f"10 mm LED, {colour}", (x - 1.27, y), 0, {"1": f"OUT{n}", "2": f"LA{n}"}),
        (f"R{n}", RV, rval, R_POS[n], 0, {"1": "V+", "2": f"LA{n}"}),
    ]

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

PAD_FIRST = {"V+": [("J1", "1"), ("J1", "3")]}
WID = {"V+": 0.6}
for n in LEDS:
    WID[f"OUT{n}"] = 0.5
    WID[f"LA{n}"] = 0.4

ROUTE_ORDER = ["V+"] + [f"OUT{n}" for n in LEDS] + [f"LA{n}" for n in LEDS]
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)
for nn in ROUTE_ORDER:
    route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
GROUND_POURS = {}          # no GND net on this board
SILK_FILE = "silk_tilt6.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
