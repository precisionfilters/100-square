"""PSU1: 15 A backup-power board for the 12 V system (see DESIGN.md).

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_psu1.py

An off-board Mean Well LRS-200-15 feeds VM (J1 / J2). Q1 + Q2 (back to back,
common source S_A) pass it to OUT; Q3 (battery cut-off) and Q4 (run on
battery), back to back on S_B, connect the battery (J3 / J4). OUT goes
through F1 (ATO socket, 15 A auto-reset breaker) to OUTF (J5 / J6). Two
LM339s make the logic; a charge pump (U2D, Q9, Q10) gives VPUMP for the
N-FET gates; Q5 is the 13.8 V float charger.

Layout:
  - power row at y = 84: Q1 Q2 | Q3 Q4 with clip-on heatsinks. Each MOSFET's
    drain is reached from its heatsink side, its source from the outer pin,
    so the pairs sit as a "Z": VM comes down a column onto Q1, S_A is a
    column between Q1 and Q2, OUT is a strip along the bottom fed from below
    Q2 and Q4, BAT comes down a column onto Q3, S_B is a column between Q3
    and Q4. All of these are copper zones on both layers ("lanes"), drawn
    here, not routed.
  - J1 VIN+ in the VM column, J3 BAT+ in the BAT column, OUT+ (J5 J6) and
    all four GND tabs (J2 VIN-, J4 BAT-, J7 J8 OUT-) on the right edge, the
    GND tabs in their own GND lane, so the 15 A return never runs through
    the signal area's pour.
  - every gate pad faces a free corridor up to the control area (the top
    60 mm), where the router does the rest.
  - top: LED row; middle: U1, U2 and the reference; lower: pump, drivers,
    charger; the output capacitor and TVS sit beside Q4.
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.environ.get("PCB_OUT") or os.path.join(HERE, "psu1.kicad_pcb")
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
FET = (SERIES, "TO-220-3_Vertical_Heatsink_Aavid_576802B")
TO220 = ("Package_TO_SOT_THT", "TO-220-3_Vertical")
TO92 = ("Package_TO_SOT_THT", "TO-92_Inline_Wide")
ATO = ("Fuse", "FuseHolder_Blade_ATO_Littelfuse_FLR_178.6165")
DIP14 = ("Package_DIP", "DIP-14_W7.62mm_Socket")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
R5W = ("Resistor_THT", "R_Axial_DIN0617_L17.0mm_D6.0mm_P5.08mm_Vertical")
D35 = ("Diode_THT", "D_DO-35_SOD27_P2.54mm_Vertical_CathodeUp")
D41 = ("Diode_THT", "D_DO-41_SOD81_P2.54mm_Vertical_AnodeUp")
D15 = ("Diode_THT", "D_DO-15_P3.81mm_Vertical_AnodeUp")
D201 = ("Diode_THT", "D_DO-201AD_P5.08mm_Vertical_AnodeUp")
LED3 = ("LED_THT", "LED_D3.0mm")
CD = ("Capacitor_THT", "C_Disc_D5.0mm_W2.5mm_P2.50mm")
CD6 = ("Capacitor_THT", "C_Disc_D6.0mm_W4.4mm_P5.00mm")   # 10u 50 V X7R radial MLCC (no electrolytics)
CP10 = ("Capacitor_THT", "CP_Radial_D10.0mm_P5.00mm")
PTC = ("Capacitor_THT", "C_Disc_D11.0mm_W5.0mm_P5.00mm")      # MF-R110: 8.9 x 3.0 mm, 5.1 mm leads
HDR2 = ("Connector_PinHeader_2.54mm", "PinHeader_1x02_P2.54mm_Vertical")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")

# ---------------------------------------------------------------- power row
Y0 = 84.0
QX = {"Q1": 24.0, "Q2": 40.0, "Q3": 56.0, "Q4": 72.0}
PARTS = [
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (95.5, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, 95.5), 0, {}),
    ("H4", HOLE, "M3", (95.5, 95.5), 0, {}),
    # rot 270: G left, S right, heatsink pin (drain) above; rot 90: the mirror
    ("Q1", FET, "IRFB7440", (QX["Q1"], Y0), 270, {"1": "G_A", "2": "VM", "3": "S_A"}),
    ("Q2", FET, "IRFB7440", (QX["Q2"], Y0), 90, {"1": "G_A", "2": "OUT", "3": "S_A"}),
    ("Q3", FET, "IRFB7440", (QX["Q3"], Y0), 270, {"1": "G_3", "2": "BAT", "3": "S_B"}),
    ("Q4", FET, "IRFB7440", (QX["Q4"], Y0), 90, {"1": "G_4", "2": "OUT", "3": "S_B"}),
    ("F1", ATO, "15A breaker", (74.0, 92.0), 0, {"1": "OUT", "2": "OUTF"}),
    # tabs: blade along Y (rot 0), grips left and right
    ("J1", TAB, "VIN+", (21.45, 72.0), 0, {"1": "VM"}),
    ("J3", TAB, "BAT+", (53.7, 69.0), 0, {"1": "BAT"}),
    ("J5", TAB, "OUT+", (94.0, 62.0), 0, {"1": "OUTF"}),
    ("J6", TAB, "OUT+", (94.0, 74.0), 0, {"1": "OUTF"}),
    ("J2", TAB, "VIN-", (94.0, 14.0), 0, {"1": "GND"}),
    ("J4", TAB, "BAT-", (94.0, 26.0), 0, {"1": "GND"}),
    ("J7", TAB, "OUT-", (94.0, 38.0), 0, {"1": "GND"}),
    ("J8", TAB, "OUT-", (94.0, 50.0), 0, {"1": "GND"}),
]


def R(ref, val, x, y, n1, n2, rot=90):
    """Upright resistor; rot 90 puts pad 2 2.54 mm above pad 1."""
    PARTS.append((ref, RV, val, (x, y), rot, {"1": n1, "2": n2}))


def D(ref, val, x, y, k, a, rot=90, fp=D35):
    PARTS.append((ref, fp, val, (x, y), rot, {"1": k, "2": a}))


def C(ref, val, x, y, n1, n2, rot=0, fp=CD):
    PARTS.append((ref, fp, val, (x, y), rot, {"1": n1, "2": n2}))


def T(ref, val, x, y, c, b, e, rot=0):
    """TO-92 transistor, pins 1 C, 2 B, 3 E (BC327 / BC337)."""
    PARTS.append((ref, TO92, val, (x, y), rot, {"1": c, "2": b, "3": e}))


def TL431(ref, x, y, ref_n, cath, rot=0):
    """TI TL431 LP (TO-92): 1 REF, 2 ANODE, 3 CATHODE."""
    PARTS.append((ref, TO92, "TL431", (x, y), rot, {"1": ref_n, "2": "GND", "3": cath}))


def LED(ref, val, x, y, a, k, rot=0):
    PARTS.append((ref, LED3, val, (x, y), rot, {"1": k, "2": a}))


# ---------------------------------------------------------------- row A: LEDs
LY = 8.5
LEDX = [12.0, 22.0, 32.0, 42.0, 52.0, 62.0, 72.0]
LED("LED1", "green", LEDX[0], LY, "ACL2", "GND")          # AC
LED("LED2", "green", LEDX[1], LY, "OUTL", "GND")          # OUT
LED("LED3", "yellow", LEDX[2], LY, "OBL2", "DRV4")        # ON BAT
LED("LED4", "yellow", LEDX[3], LY, "CHGA", "GND")         # CHG
LED("LED5", "red", LEDX[4], LY, "BOL2", "BATOFF")         # BAT OFF
LED("LED6", "red", LEDX[5], LY, "GND", "BRL1")            # BAT REV (lights with BAT+ below GND)
LED("LED7", "red", LEDX[6], LY, "FUL", "OUTF")            # FUSE (across F1)
# ---------------------------------------------------------------- row B: the LEDs' resistors / diodes
RL = 19.0
D("D28", "1N4148", LEDX[0], RL, "ACL1", "VM")
R("R92", "4k7", LEDX[0] + 3.3, RL, "ACL1", "ACL2")
R("R93", "4k7", LEDX[1] + 1.5, RL, "OUTF", "OUTL")
D("D29", "1N4148", LEDX[2], RL, "OBL1", "VCTL")
R("R94", "4k7", LEDX[2] + 3.3, RL, "OBL1", "OBL2")
R("R59", "4k7", LEDX[3] + 1.5, RL, "CSC", "CHGA")
D("D30", "1N4148", LEDX[4], RL, "BOL1", "VM")
R("R95", "4k7", LEDX[4] + 3.3, RL, "BOL1", "BOL2")
D("D31", "1N4148", LEDX[5], RL, "BRL2", "BRL1")
R("R96", "4k7", LEDX[5] + 3.3, RL, "BAT", "BRL2")
R("R97", "4k7", LEDX[6] + 1.5, RL, "OUT", "FUL")

# ---------------------------------------------------------------- row C: U1, U2, reference, pump
# DIP-14 at rot 90: pins 1-7 along the bottom (left to right), 14..8 along the top
UY = 33.0
U1X, U2X = 5.0, 28.0
PARTS += [
    ("U1", DIP14, "LM339N", (U1X, UY), 90,
     {"1": "BATOK", "2": "ACOK", "3": "VCTL", "4": "REF", "5": "VMT", "6": "REF", "7": "BATT",
      "8": "ACD", "9": "REF", "10": "BATOK", "11": "REF", "12": "GND", "13": "DRV3", "14": "DRVA"}),
    ("U2", DIP14, "LM339N", (U2X, UY), 90,
     {"1": "DRV4", "2": "NACOK", "3": "VCTL", "4": "ACOK", "5": "REF", "6": "EN", "7": "REF",
      "8": "REF", "9": "BATOK", "10": "OSCN", "11": "OSCP", "12": "GND", "13": "OSC", "14": "BATOFF"}),
]
C("C13", "100n", 23.7, 30.5, "VCTL", "GND", rot=90)
C("C16", "100n", 46.7, 30.5, "VCTL", "GND", rot=90)
# reference and VCTL
D("D21", "1N4148", 50.5, 27.5, "VCTL", "VM")
D("D22", "1N4148", 53.8, 27.5, "VCTL", "BAT")
R("R60", "2k2", 57.1, 27.5, "VREF", "VCTL")
R("R61", "10k", 60.4, 27.5, "REF", "VREF")
C("C12", "100n", 63.5, 27.5, "VCTL", "GND", rot=90)
R("R62", "10k", 50.5, 35.5, "REF", "GND")
TL431("U3", 53.5, 34.5, "REF", "VREF")
C("C11", "10u", 62.0, 36.6, "VCTL", "GND", rot=0, fp=CD6)
# charge pump
T("Q9", "BC337", 67.5, 25.5, "VCTL", "OSC", "PMP")
T("Q10", "BC327", 67.5, 32.0, "GND", "OSC", "PMP")
C("C3", "1u 50V", 75.5, 27.5, "PMP", "PX", rot=90)
D("D11", "1N4148", 78.8, 27.5, "PX", "VCTL")
D("D12", "1N4148", 82.1, 27.5, "PV1", "PX")
R("R79", "2k2", 82.1, 34.5, "VPUMP", "PV1")
C("C4", "10u", 74.4, 36.6, "VPUMP", "GND", rot=0, fp=CD6)

# ---------------------------------------------------------------- row D: dividers, logic, oscillator
RY = 45.0
_row = [("R63", "46k4", "VMT", "VM"), ("R64", "10k", "VMT", "GND"), ("R65", "1M", "VMT", "ACOK"),
        ("R66", "10k", "ACOK", "VREF"), ("D23", "BAT46", "VMT", "GND"), ("R67", "100k", "BATT", "BAT"),
        ("R68", "25k5", "BATT", "GND"), ("R69", "340k", "BATT", "BATOK"), ("R70", "10k", "BATOK", "VREF"),
        ("D24", "BAT46", "BATT", "GND"), ("R71", "100k", "ACD", "ACOK"), ("C14", "220n", "ACD", "GND"),
        ("D25", "1N4148", "ACOK", "ACD"), ("R72", "47k", "NACOK", "VREF"), ("R73", "47k", "EN", "VREF"),
        ("D26", "1N4148", "NACOK", "EN"), ("D27", "1N4148", "BATOK", "EN"),
        # C17 slows EN rising (47k x 100n: about 3.3 ms to REF) so Q4 turns on
        # only after the AC switch's gates (100k discharge, about 1.5 ms) are
        # off. EN still falls at once through D26 / D27, so Q4 turns off fast
        ("C17", "100n", "EN", "GND"), ("R74", "100k", "OSCP", "VCTL"),
        ("R75", "100k", "OSCP", "GND"), ("R76", "100k", "OSCP", "OSC"), ("R77", "10k", "OSC", "VCTL"),
        ("R78", "100k", "OSCN", "OSC"), ("C15", "1n", "OSCN", "GND")]
for _k, (_r, _v, _a, _b) in enumerate(_row):
    _x = 4.5 + 3.3 * _k
    if _r.startswith("R"):
        R(_r, _v, _x, RY, _a, _b)
    elif _r.startswith("C"):
        C(_r, _v, _x, RY, _a, _b, rot=90)
    else:
        D(_r, _v, _x, RY, _a, _b)

# ---------------------------------------------------------------- row E: charger control, gate drivers
E1, E2 = 51.5, 57.3            # pad-1 rows (TO-92s sit 0.5 / 0.4 higher)
# E1: Q11 and its resistors, JP1, the three PNP drivers and their base resistors
T("Q11", "BC327", 2.0, E1 - 0.5, "CHG_G", "CHB", "CH2")
R("R50", "100k", 10.5, E1, "CHG_G", "CH2")
R("R51", "10k", 13.8, E1, "CHG_G", "CHJ")
R("R52", "1k", 17.1, E1, "CHB", "CH2")
PARTS.append(("JP1", HDR2, "CHARGE", (4.0, 11.5), 0, {"1": "CHJ", "2": "GND"}))
T("Q6", "BC327", 28.0, E1 - 0.5, "PCA", "PBA", "VPUMP")
R("R80", "220k", 36.0, E1, "PBA", "VPUMP")
R("R81", "100k", 39.3, E1, "PBA", "DRVA")
T("Q7", "BC327", 42.5, E1 - 0.5, "PC3", "PB3", "VPUMP")
R("R84", "220k", 50.5, E1, "PB3", "VPUMP")
R("R85", "100k", 53.8, E1, "PB3", "DRV3")
T("Q8", "BC327", 57.0, E1 - 0.5, "PC4", "PB4", "VPUMP")
R("R88", "220k", 65.0, E1, "PB4", "VPUMP")
R("R89", "100k", 68.3, E1, "PB4", "DRV4")
R("R86", "10k", 71.6, E1, "G_3", "PC3")
R("R90", "10k", 74.9, E1, "G_4", "PC4")
D("D13", "1N4751A", 81.0, E1, "VPUMP", "GND", fp=D41)
# E2: TL431 and the charger dividers; gate networks just above S_A and S_B
# 22k6 / 4k99: low enough that the TL431's 2-4 uA REF current adds only
# 0.05-0.09 V (453k / 100k added 0.9-1.8 V); D32 keeps REF from being
# pulled below its -0.05 mA limit when the battery is reversed
R("R54", "22k6", 2.1, E2, "TREF", "BAT")
R("R55", "4k99", 5.25, E2, "TREF", "GND")
C("C10", "100n", 8.4, E2 + 0.3, "TREF", "GND", rot=90)
TL431("U4", 11.0, E2 - 0.4, "TREF", "TLK")
R("R53", "2k2", 18.7, E2, "TLK", "CHB")
R("R56", "4k7", 22.0, E2, "LKC", "CHB")
R("R82", "10k", 28.0, E2, "G_A", "PCA")
R("R83", "100k", 31.3, E2, "S_A", "G_A")
D("D14", "1N4744A", 34.6, E2, "G_A", "S_A", fp=D41)
PARTS.append(("D2", D201, "1N5822", (39.5, E2), 0, {"1": "BAT", "2": "CH3"}))
R("R87", "100k", 59.0, E2, "S_B", "G_3")
D("D15", "1N4744A", 62.3, E2, "G_3", "S_B", fp=D41)
R("R91", "100k", 65.6, E2, "S_B", "G_4")
D("D16", "1N4744A", 68.9, E2, "G_4", "S_B", fp=D41)

# ---------------------------------------------------------------- charger power parts: the pocket left of VM
PARTS += [
    ("F2", PTC, "MF-R110", (4.0, 67.3), 90, {"1": "VM", "2": "CH1"}),
    ("R1", R5W, "5R6 5W", (4.0, 80.5), 90, {"1": "CH1", "2": "CH2"}),
    ("Q5", TO220, "IRF4905", (4.0, 88.5), 0, {"1": "CHG_G", "2": "CH3", "3": "CH2"}),
]
R("R58", "1k", 9.3, 64.0, "CSB", "CH2")
T("Q13", "BC327", 10.0, 72.0, "CSC", "CSB", "CH1", rot=90)
T("Q12", "BC337", 10.1, 80.0, "LKC", "LKB", "LKE", rot=90)
# R98 / R57 hold Q12's base at about 11.25 V while AC is on, so Q12 also
# locks the charger off below about 10 V of battery (a flat or shorted
# battery would overload R1); its trickle (about 1 mA) wakes a sleeping BMS
R("R57", "33k", 14.2, 93.0, "LKB", "GND")
R("R98", "10k7", 14.2, 87.0, "LKB", "CH1")

# ---------------------------------------------------------------- corridor between S_A and BAT; right of S_B
D("D5", "P6KE20CA", 40.6, 67.0, "BAT", "GND", fp=D15)
D("D20", "1N4148", 40.6, 73.5, "BAT", "LKE")
D("D32", "BAT46", 15.6, 64.0, "TREF", "GND")
D("D6", "P6KE20A", 72.8, 61.0, "OUT", "GND", rot=0, fp=D15)
C("C1", "470u 25V", 75.4, 71.0, "OUT", "GND", rot=90, fp=("Capacitor_THT", "CP_Radial_D8.0mm_P3.50mm"))

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# ---------------------------------------------------------------- power lanes
# Each lane is a zone on both layers. For the router: the lane is copper of
# its net (other nets keep clear), the pads inside it are left to the zone
# fill, and the lane's edge toward the signal area becomes one "pad" that the
# net's small-signal connections route to.
def rect(x1, y1, x2, y2):
    return [(x1, y1), (x2, y1), (x2, y2), (x1, y2)]


LANES = {
    "VM": [rect(17.6, 64.0, 25.9, 82.4), rect(22.95, 82.0, 25.05, 83.6)],
    "S_A": [rect(26.4, 62.5, 37.6, 88.9)],
    "BAT": [rect(49.5, 64.0, 57.9, 82.4), rect(54.95, 82.0, 57.05, 83.6)],
    "S_B": [rect(58.4, 58.6, 69.6, 88.9)],
    "OUT": [rect(38.95, 84.4, 41.05, 89.6), rect(70.95, 84.4, 73.05, 89.6), rect(38.1, 89.4, 80.0, 97.0),
            rect(38.1, 85.6, 41.9, 89.6), rect(70.1, 85.6, 73.9, 89.6)],   # drain necks, wider below the pins
    "OUTF": [[(80.5, 57.5), (97.2, 57.5), (97.2, 89.5), (91.6, 89.5), (91.6, 97.2), (80.5, 97.2)]],
    "GND": [rect(86.5, 9.0, 97.2, 55.5)],
}
# the same lanes as one outline per net, for the copper zones (overlapping
# same-net zones are a DRC error)
LANE_ZONES = {
    "VM": [[(17.6, 64.0), (25.9, 64.0), (25.9, 82.4), (25.05, 82.4), (25.05, 83.6),
            (22.95, 83.6), (22.95, 82.4), (17.6, 82.4)]],
    "S_A": LANES["S_A"],
    "BAT": [[(49.5, 64.0), (57.9, 64.0), (57.9, 82.4), (57.05, 82.4), (57.05, 83.6),
             (54.95, 83.6), (54.95, 82.4), (49.5, 82.4)]],
    "S_B": LANES["S_B"],
    "OUT": [[(38.1, 89.4), (38.1, 85.6), (38.95, 85.6), (38.95, 84.4), (41.05, 84.4), (41.05, 85.6),
             (41.9, 85.6), (41.9, 89.4), (70.1, 89.4), (70.1, 85.6), (70.95, 85.6), (70.95, 84.4),
             (73.05, 84.4), (73.05, 85.6), (73.9, 85.6), (73.9, 89.4), (80.0, 89.4),
             (80.0, 97.0), (38.1, 97.0)]],
    "OUTF": LANES["OUTF"],
    "GND": LANES["GND"],
}
# the strip of each lane that signal tracks connect to
ENTRY = {
    "VM": (17.6, 64.0, 25.9, 64.8),
    "S_A": (26.4, 62.5, 37.6, 63.3),
    "BAT": (49.5, 64.0, 57.9, 64.8),
    "S_B": (58.4, 58.6, 69.6, 59.4),
    "OUT": (74.5, 89.4, 79.5, 90.2),
    "OUTF": (80.5, 58.0, 81.3, 88.0),
    "GND": (86.5, 9.0, 87.3, 55.5),
}


def _inside(poly, x, y):
    xs = [p[0] for p in poly]
    ys = [p[1] for p in poly]
    if len(poly) == 4:
        return min(xs) <= x <= max(xs) and min(ys) <= y <= max(ys)
    c = False                                     # ray casting
    for (x1, y1), (x2, y2) in zip(poly, poly[1:] + poly[:1]):
        if (y1 > y) != (y2 > y) and x < x1 + (y - y1) * (x2 - x1) / (y2 - y1):
            c = not c
    return c


def _grow(poly, d):
    if len(poly) != 4:
        return poly
    xs = [p[0] for p in poly]
    ys = [p[1] for p in poly]
    return rect(min(xs) - d, min(ys) - d, max(xs) + d, max(ys) + d)


for nn, polys in LANES.items():
    for poly in polys:
        xs = [p[0] for p in poly]
        ys = [p[1] for p in poly]
        if len(poly) == 4:
            shapes.append(("r", (0, 1), nn, ((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2,
                                             (max(xs) - min(xs)) / 2, (max(ys) - min(ys)) / 2), 0.0))
        else:                                       # polygon: cover it with its bounding pieces
            for a, b in zip(poly, poly[1:] + poly[:1]):
                pass
    # pads inside the lane are joined by the fill
    pad_info[nn] = [p for p in pad_info.get(nn, [])
                    if not any(_inside(_grow(poly, 1.0), p[2], p[3]) for poly in polys)]
    x1, y1, x2, y2 = ENTRY[nn]
    pad_info[nn].append(("LANE", nn, (x1 + x2) / 2, (y1 + y2) / 2, "r",
                         ((x1 + x2) / 2, (y1 + y2) / 2, (x2 - x1) / 2, (y2 - y1) / 2), (0, 1)))
# OUTF is an L: two rectangles for the router
shapes.append(("r", (0, 1), "OUTF", ((80.5 + 97.2) / 2, (57.5 + 89.5) / 2, (97.2 - 80.5) / 2, (89.5 - 57.5) / 2), 0.0))
shapes.append(("r", (0, 1), "OUTF", ((80.5 + 91.6) / 2, (89.5 + 97.2) / 2, (91.6 - 80.5) / 2, (97.2 - 89.5) / 2), 0.0))

if os.environ.get("PLACE_ONLY"):
    # quick placement check: courtyard overlaps, parts off the board, other
    # nets' pads in a lane; saves the unrouted board for check_connector_room
    cy = {}
    for ref, fp in fps.items():
        c = fp.GetCourtyard(pcbnew.F_CrtYd)
        if c.OutlineCount():
            b = c.BBox()
            cy[ref] = [pcbnew.ToMM(v) for v in (b.GetLeft(), b.GetTop(), b.GetRight(), b.GetBottom())]
    refs = sorted(cy)
    for i, a in enumerate(refs):
        A = cy[a]
        if A[0] < 0.5 or A[1] < 0.5 or A[2] > W - 0.5 or A[3] > H - 0.5:
            print("OFF BOARD", a, [round(v, 2) for v in A])
        for b in refs[i + 1:]:
            B = cy[b]
            if A[0] < B[2] and B[0] < A[2] and A[1] < B[3] and B[1] < A[3]:
                print("OVERLAP", a, b, round(min(A[2], B[2]) - max(A[0], B[0]), 2), round(min(A[3], B[3]) - max(A[1], B[1]), 2))
    for ref, fp in fps.items():
        for pad in fp.Pads():
            x, y = pcbnew.ToMM(pad.GetPosition().x), pcbnew.ToMM(pad.GetPosition().y)
            for nn, polys in LANES.items():
                if pad.GetNetname() != nn and any(_inside(rect(min(p[0] for p in q) - 1.0, min(p[1] for p in q) - 1.0,
                                                               max(p[0] for p in q) + 1.0, max(p[1] for p in q) + 1.0), x, y)
                                                  for q in polys) and ref not in ("Q1", "Q2", "Q3", "Q4", "F1"):
                    print("IN LANE", nn, ref, pad.GetNumber(), pad.GetNetname(), round(x, 2), round(y, 2))
    for nn, polys in LANES.items():
        for poly in polys:
            s = pcbnew.PCB_SHAPE(board)
            s.SetShape(pcbnew.SHAPE_T_POLY)
            s.SetPolyPoints([P(x, y) for x, y in poly])
            s.SetFilled(True)
            s.SetLayer(pcbnew.Dwgs_User)
            board.Add(s)
    board.Save(OUT)
    raise SystemExit(0)

PAD_FIRST = {n: [("LANE", n)] for n in LANES}
# both layers carry a ground pour here, so the bottom is no worse than the top
LAYER_COST = (1.0, float(os.environ.get("RC_LAYER_B", 1.2)))
VIA_COST = float(os.environ.get("RC_VIA", 8.0))
WID = {"VM": 0.8, "BAT": 0.8, "OUT": 0.8, "OUTF": 0.5, "GND": 0.8,
       "CH1": 1.2, "CH2": 1.2, "CH3": 1.2, "VCTL": 0.6, "VPUMP": 0.5}

ROUTE_ORDER = ["CH1", "CH2", "CH3", "BAT", "VM", "OUT", "OUTF", "S_A", "S_B",
               "G_A", "G_3", "G_4", "VCTL", "VREF", "REF", "VPUMP", "OSC", "PMP", "PX", "PV1",
               "ACOK", "BATOK", "VMT", "BATT", "ACD", "DRVA", "DRV3", "DRV4", "NACOK", "EN",
               "BATOFF", "OSCP", "OSCN", "PBA", "PCA", "PB3", "PC3", "PB4", "PC4",
               "CHG_G", "CHJ", "CHB", "TLK", "TREF", "LKC", "LKB", "LKE", "CSB", "CSC",
               "ACL1", "ACL2", "OUTL", "OBL1", "OBL2", "CHGA", "BOL1", "BOL2", "BRL1", "BRL2", "FUL",
               "GND"]
_rf = os.path.join(HERE, "route_first.txt")
FIRST = os.environ.get("ROUTE_FIRST") or (open(_rf).read().strip() if os.path.exists(_rf) else "")
FIRST = [n for n in FIRST.split(",") if n and n in ROUTE_ORDER]
if FIRST:
    _power = ROUTE_ORDER[:ROUTE_ORDER.index("S_B") + 1]          # the power nets still go first
    ROUTE_ORDER = _power + [n for n in FIRST if n not in _power] +         [n for n in ROUTE_ORDER if n not in FIRST and n not in _power]
    print("route first:", ",".join(FIRST))
if os.environ.get("ROUTE_SEED"):                  # for trying orders: shuffle the nets after FIRST
    import random
    _k = ROUTE_ORDER.index("S_B") + 1 + len(FIRST)
    _rest = [n for n in ROUTE_ORDER[_k:] if n != "GND"]
    random.Random(int(os.environ["ROUTE_SEED"])).shuffle(_rest)
    ROUTE_ORDER = ROUTE_ORDER[:_k] + _rest + ["GND"]
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)

for nn in ROUTE_ORDER:
    route_net(nn)
    print("routed", nn)

# the router's "lane" pad has no copper of its own: drop the stub it drew to
# the strip's centre if that stub runs outside the lane (it never should)

# ---------------------------------------------------------------- lane zones
F_, B_ = pcbnew.F_Cu, pcbnew.B_Cu
for nn, polys in LANE_ZONES.items():
    for poly in polys:
        for layer in (F_, B_):
            z = pcbnew.ZONE(board)
            z.SetLayer(layer)
            z.SetNet(net[nn])
            ol = z.Outline()
            ol.NewOutline()
            for x, y in poly:
                ol.Append(mm(x), mm(y))
            z.SetLocalClearance(mm(0.5))
            z.SetMinThickness(mm(0.3))
            z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
            z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_NEVER)
            z.SetAssignedPriority(1)
            board.Add(z)

# bare copper (no solder mask) on the lane stretches clear of heatsinks and
# parts, so a 12 AWG wire can be soldered along them if ever wanted
# (kept 0.6 mm off the tabs' silk outlines)
BARE = [rect(18.2, 64.6, 20.25, 77.0), rect(22.65, 64.6, 25.3, 77.0),      # VM column, either side of J1
        rect(20.25, 64.6, 22.65, 67.15),
        rect(50.1, 64.6, 52.5, 77.0), rect(54.9, 64.6, 57.3, 77.0),        # BAT column, either side of J3
        rect(52.5, 73.85, 54.9, 77.0),
        rect(27.0, 63.9, 37.0, 73.0),        # S_A
        rect(59.0, 60.0, 69.0, 73.0),        # S_B
        rect(81.1, 80.5, 96.6, 88.9),        # OUTF below J6
        rect(38.7, 93.6, 47.9, 96.4),        # OUT strip, left end
        rect(87.1, 9.6, 92.8, 54.9)]         # GND lane, beside the tabs
for poly in BARE:
    for layer in (pcbnew.F_Mask,):
        s = pcbnew.PCB_SHAPE(board)
        s.SetShape(pcbnew.SHAPE_T_POLY)
        s.SetPolyPoints([P(x, y) for x, y in poly])
        s.SetFilled(True)
        s.SetWidth(0)
        s.SetLayer(layer)
        board.Add(s)

# heavy pads tie solid into their lanes
for ref in ("Q1", "Q2", "Q3", "Q4", "F1", "J1", "J2", "J3", "J4", "J5", "J6", "J7", "J8"):
    for pad in fps[ref].Pads():
        pad.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)

# ---------------------------------------------------------------- finish
SILK_FILE = "silk_psu1.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
