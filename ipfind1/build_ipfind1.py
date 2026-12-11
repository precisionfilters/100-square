"""IPFIND1: Chassis IP Finder. A handheld, battery-powered tool that listens on
a chassis' Ethernet port (W6100 in MACRAW mode) and shows the IP it finds on a
20x4 display. On the series outline but outside its usual rules (no 12 V
tabs, no RS485): see DESIGN.md.

  - U1 W6100-EVB-Pico2 (gpib1's W5500-EVB-Pico2 footprint: same outline and
    pinout) along the top edge, RJ45 standing 5 mm past the right
    edge, USB-C at x 19.5 (charging and USB serial)
  - DS1 NHD-0420H1Z-FSW-GBW-33V3 20x4 (3.3 V) on two 1x8 sockets and two M2
    standoffs, in the middle; 4-bit write-only, GP7 RS, GP6 E, GP5-2 DB4-7
  - BT1 Keystone 1043P holder on the back, a protected 18650
  - Q1 DMG2305UX: reverse-cell block; U2 MCP73831 charger from VBUS (213 mA);
    D1 1N5819 BAT -> VSYS; SW1 grounds 3V3_EN (off)
  - Q2 BC337 backlight current sink (11 mA) from VSYS, GP10
  - SW2 CAPTURE (GP14), SW3 NEXT (GP15); CHG_STAT on GP26

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_ipfind1.py
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "ipfind1.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")
RVS = os.path.join(HERE, "..", "lib", "rv_series")

W, H = 99.5, 99.5
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

MODULE = (RVS, "RaspberryPi_Pico_W5500-EVB-Pico2_THT")
LCD = (RVS, "Newhaven_NHD-0420H1Z_20x4_Socketed")
HOLDER = (RVS, "Keystone_1043P_1x18650")
SOT235 = ("Package_TO_SOT_SMD", "SOT-23-5_HandSoldering")
SOT23 = ("Package_TO_SOT_SMD", "SOT-23_Handsoldering")
TO92 = ("Package_TO_SOT_THT", "TO-92_Inline_Wide")
DO41V = ("Diode_THT", "D_DO-41_SOD81_P2.54mm_Vertical_AnodeUp")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
RH = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal")   # lies flat: under the LCD
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
CD6 = ("Capacitor_THT", "C_Disc_D6.0mm_W4.4mm_P5.00mm")   # 10u 50 V X7R radial MLCC
LED3 = ("LED_THT", "LED_D3.0mm")
TRIM = ("Potentiometer_THT", "Potentiometer_Bourns_3266Y_Vertical")
TACT = ("Button_Switch_THT", "SW_PUSH_6mm")
SLIDE = ("Button_Switch_THT", "SW_Slide_SPDT_Angled_CK_OS102011MA1Q")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")

# ---- module: Pico 2 pinout, turned 90 so the RJ45 points right -------------------------
# pin k (1-20) at (MOD_X + 2.54 (k - 1), MOD_Y); pin 41 - k straight above it,
# 17.78 mm up. The outline runs from MOD_X - 4.42 (USB-C end) to MOD_X + 80.68
# (the RJ45's face, 5 mm past the right edge).
MOD_X, MOD_Y = 23.876, 28.194
PICO_GP = {0: 1, 1: 2, 2: 4, 3: 5, 4: 6, 5: 7, 6: 9, 7: 10, 8: 11, 9: 12, 10: 14, 11: 15,
           12: 16, 13: 17, 14: 19, 15: 20, 22: 29, 26: 31, 27: 32, 28: 34}
pico = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
for g, n in ((2, "LCD_D7"), (3, "LCD_D6"), (4, "LCD_D5"), (5, "LCD_D4"), (6, "LCD_E"), (7, "LCD_RS"),
             (10, "BL"), (26, "CHG_STAT"), (14, "BTN_CAP"), (15, "BTN_NEXT")):
    pico[str(PICO_GP[g])] = n
pico.update({"36": "3V3", "37": "3V3_EN", "39": "VSYS", "40": "VBUS"})

# ---- DS1: pin 1 top left; pins 1-8 down x = LCD_X, 9-16 down x = LCD_X + 75 ------------
LCD_X, LCD_Y = 12.192, 42.164
ds1 = {"1": "GND", "2": "LCD_VDD", "3": "V0", "4": "LCD_RS", "5": "GND", "6": "LCD_E",
       "7": "GND", "8": "GND", "9": "GND", "10": "GND",
       "11": "LCD_D4", "12": "LCD_D5", "13": "LCD_D6", "14": "LCD_D7", "15": "VSYS", "16": "BL_K"}
LCD_PIN_Y = {k: LCD_Y + 2.54 * ((k - 1) % 8) for k in range(1, 17)}

# ---- BT1 on the back, along the bottom edge (body y 78.3-99.0). Nothing with a lead
# may stand over it: the top side there holds only the SMD power parts and silk.
# Turned 180 so pad 1 (+) is the left contact after the flip
BT_X, BT_Y = 49.75, 88.646
ROW_A = 73.66          # buttons, LED, caps, diode: the strip between the LCD and the holder
ROW_U1, ROW_U2 = 66.04, 62.23    # under the LCD glass (8.5 mm up): flat parts only

# ---- backlight sink, right of the display -----------------------------------------------
QX = 94.996

PARTS = [
    ("U1", MODULE, "W6100-EVB-Pico2", (MOD_X, MOD_Y), 90, pico),
    ("DS1", LCD, "NHD-0420H1Z-FSW-GBW-33V3", (LCD_X, LCD_Y), 0, ds1),
    ("BT1", HOLDER, "18650 protected", (BT_X, BT_Y), 180, {"1": "BATT+", "2": "GND"}),
    # power: reverse-cell FET and charger (SMD, over the holder), diode into VSYS, switch
    ("Q1", SOT23, "DMG2305UX", (19.05, BT_Y), 0, {"1": "Q1_G", "2": "BAT", "3": "BATT+"}),
    ("U2", SOT235, "MCP73831-2ACI/OT", (33.02, BT_Y), 0,
     {"1": "STAT", "2": "GND", "3": "BAT", "4": "VBUS", "5": "PROG"}),
    ("C2", CD6, "10u", (12.7, ROW_A), 0, {"1": "BAT", "2": "GND"}),
    ("D1", DO41V, "1N5819", (22.86, ROW_A), 0, {"1": "VSYS", "2": "BAT"}),
    ("C1", CD6, "10u", (29.21, ROW_A), 0, {"1": "VBUS", "2": "GND"}),
    ("D2", LED3, "CHG", (44.45, ROW_A), 0, {"1": "STAT", "2": "CHG_A"}),
    ("R1", RH, "10k", (17.78, ROW_U1), 0, {"1": "Q1_G", "2": "GND"}),
    ("R2", RH, "4k7", (27.94, ROW_U1), 0, {"1": "PROG", "2": "GND"}),
    ("R3", RH, "1k", (38.1, ROW_U1), 0, {"1": "VBUS", "2": "CHG_A"}),
    ("R4", RH, "22k", (38.1, ROW_U2), 0, {"1": "STAT", "2": "CHG_STAT"}),
    ("SW1", SLIDE, "POWER", (5.588, 63.5), 270, {"1": "GND", "2": "3V3_EN"}),
    # display: supply, contrast (left strip), backlight (right strip)
    ("R5", RV, "47R", (5.08, 40.64), 90, {"1": "3V3", "2": "LCD_VDD"}),
    ("C3", CD3, "100n", (2.54, 46.99), 90, {"1": "LCD_VDD", "2": "GND"}),
    ("RV1", TRIM, "10k", (5.08, 50.8), 90, {"1": "3V3", "2": "V0", "3": "GND"}),
    ("Q2", TO92, "BC337", (QX, 52.07), 90, {"1": "BL_K", "2": "BL_B", "3": "BL_E"}),
    ("R6", RV, "27R", (QX, 58.42), 90, {"1": "BL_E", "2": "GND"}),
    ("R7", RV, "4k7", (QX, 37.592), 90, {"1": "BL", "2": "BL_B"}),
    ("R8", RV, "2k2", (QX, 43.18), 90, {"1": "BL_B", "2": "GND"}),
    # buttons (pads at ROW_A - 2.54 and + 1.96); pull-ups and caps under the glass
    ("SW2", TACT, "CAPTURE", (55.88, ROW_A - 2.54), 0, {"1": "BTN_CAP", "2": "GND"}),
    ("SW3", TACT, "NEXT", (71.12, ROW_A - 2.54), 0, {"1": "BTN_NEXT", "2": "GND"}),
    ("R9", RH, "10k", (55.88, ROW_U1), 0, {"1": "3V3", "2": "BTN_CAP"}),
    ("C4", CD3, "100n", (55.88, ROW_U2), 0, {"1": "BTN_CAP", "2": "GND"}),
    ("R10", RH, "10k", (71.12, ROW_U1), 0, {"1": "3V3", "2": "BTN_NEXT"}),
    ("C5", CD3, "100n", (71.12, ROW_U2), 0, {"1": "BTN_NEXT", "2": "GND"}),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]
BOTTOM_SIDE = ["BT1"]

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# the module's GPIO pins must sit where the table above says (pin k at MOD_X + 2.54 (k - 1))
for g, k in PICO_GP.items():
    if k > 20:
        continue
    pad = [p for p in fps["U1"].Pads() if p.GetNumber() == str(k)][0]
    assert abs(pcbnew.ToMM(pad.GetPosition().x) - (MOD_X + 2.54 * (k - 1))) < 0.01, g
    assert abs(pcbnew.ToMM(pad.GetPosition().y) - MOD_Y) < 0.01, g
# and the cell's + must be the left contact after the flip
# The module footprint is gpib1's and labels itself W5500-EVB-Pico2 on the silk
_lbl = [t for t in fps["U1"].GraphicalItems()
        if isinstance(t, pcbnew.PCB_TEXT) and t.GetText() == "W5500-EVB-Pico2"]
assert len(_lbl) == 1, len(_lbl)
_lbl[0].SetText("W6100-EVB-Pico2")
_bp = {p.GetNumber(): pcbnew.ToMM(p.GetPosition().x) for p in fps["BT1"].Pads() if p.GetNumber()}
assert _bp["1"] < _bp["2"], _bp
print("BT1 holes", [(round(pcbnew.ToMM(p.GetPosition().x), 2), round(pcbnew.ToMM(p.GetPosition().y), 2))
                    for p in fps["BT1"].Pads() if not p.GetNumber()])

PAD_FIRST = {}
WID.update({"VBUS": 0.8, "BAT": 0.8, "BATT+": 0.8, "VSYS": 0.8, "GND": 1.0, "3V3": 0.5,
            "LCD_VDD": 0.4})
ROUTE_ORDER = ["BATT+", "BAT", "VBUS", "VSYS", "STAT", "PROG", "Q1_G", "CHG_A", "CHG_STAT", "3V3_EN",
               "LCD_RS", "LCD_E", "LCD_D4", "LCD_D5", "LCD_D6", "LCD_D7", "LCD_VDD", "V0",
               "BL", "BL_B", "BL_E", "BL_K", "BTN_CAP", "BTN_NEXT", "3V3", "GND"]
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)
for nn in ROUTE_ORDER:
    route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
STITCH_KEEPOUT = [(22.0, 34.5, 78.0, 44.0),     # under the back notes
                  (28.0, 82.8, 71.5, 87.0)]     # and the front ones
SILK_FILE = "silk_ipfind1.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
