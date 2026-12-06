"""TACH2: two tach / pulse inputs with signal conditioning and a pulse output
per channel, built around a Raspberry Pi Pico (RP2040). See DESIGN.md.

Per channel n (CH1 upper left, CH2 lower left, laid out as mirror images
about y = MIRROR_Y so both comparator inputs end up next to U2):
  - Jn (JST-XH 4): 1 = PWR, 2 = SIG+, 3 = SIG-, 4 = GND
  - SIG+ / SIG- -> 100k -> P / N; P 22k to VB (1.65 V), N 22k to VTn (the
    threshold); BAT46 clamps from P and N to GND and to +5 V
  - P and N each carry 100k + 150k to GND: P's is the ADC tap (GP26 / GP27),
    N's is a dummy that keeps the two sides' dividers identical, so the
    threshold stays 4.55 x (VT - VB) at the input
  - Sn DIP switch (6): SE, PU12 (2k2 to V+), PU5 (4k7 to +5 V), F20k (220p
    P-N), F2k (2n2 P-N), HYST+ (470k output -> P, beside the fixed 4.7M)
  - U2 LM2903 (one half per channel), output 4k7 to 3V3 -> Pico
  - sensor power: JP3 / JP4 pick V+ or +5 V, through an MF-R010 PTC
  - pulse LED from a Pico pin through 1k
Shared:
  - U3 MCP6024: VT1, VT2 (Pico PWM -> 2 x 10k / 100n -> follower) and VB
    (10k / 10k of 3V3 -> follower); the fourth amplifier is a spare follower
  - J3 (JST-XH 3, right edge): 1 = OUT1, 2 = OUT2, 3 = GND. Per output: BC337
    (1k base from a Pico pin), MF-R010 PTC in the collector, and JP5 / JP6
    OUT PU (2k2 to V+)
  - V+ through 47k / 10k + 100n -> GP28
  - RS485 (Modbus RTU) and the 5 V supply: shared block ../lib/pico_rs485_block.py

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_tach2.py
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "tach2.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")

W, H = 99.5, 99.5
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

PICO = ("Module", "RaspberryPi_Pico_Common_THT")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
DV = ("Diode_THT", "D_DO-35_SOD27_P2.54mm_Vertical_AnodeUp")       # BAT46: pad 1 = K
LED3 = ("LED_THT", "LED_D3.0mm")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")
JST4 = ("Connector_JST", "JST_XH_B4B-XH-A_1x04_P2.50mm_Vertical")
JST3B = ("Connector_JST", "JST_XH_B3B-XH-A_1x03_P2.50mm_Vertical")
DIP6SW = ("Button_Switch_THT", "SW_DIP_SPSTx06_Slide_9.78x17.42mm_W7.62mm_P2.54mm")
DIP8 = ("Package_DIP", "DIP-8_W7.62mm")
DIP14 = ("Package_DIP", "DIP-14_W7.62mm")
PTC = ("Capacitor_THT", "C_Disc_D7.5mm_W4.4mm_P5.00mm")    # MF-R010: 7.4 x 3.1 mm, leads 5.1 mm
TO92 = ("Package_TO_SOT_THT", "TO-92_Inline_Wide")          # BC337: 1 C, 2 B, 3 E
PH12 = ("Connector_PinHeader_2.54mm", "PinHeader_1x02_P2.54mm_Vertical")
PH13 = ("Connector_PinHeader_2.54mm", "PinHeader_1x03_P2.54mm_Vertical")

# ---- Pico pin map -----------------------------------------------------------
# left column (pin n at y = 3.5 + 2.54 (n - 1)), right column (pin n at
# y = 3.5 + 2.54 (40 - n))
pico_nets = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
pico_nets.update({
    "14": "LD1", "15": "LD2",                        # GP10, GP11: pulse LEDs
    "17": "CMP1", "20": "CMP2",                      # GP13 = PWM 6B, GP15 = PWM 7B (edge count) + PIO
    "21": "DE485", "22": "RX485", "24": "TX485",     # GP16, GP17, GP18
    "25": "DRV1", "26": "DRV2",                      # GP19, GP20: BC337 bases
    "27": "PWM1", "29": "PWM2",                      # GP21 = PWM 2B, GP22 = PWM 3A: VT1, VT2
    "31": "ADC1", "32": "ADC2", "34": "VSN",         # GP26-28 = ADC0-2
    "36": "3V3", "39": "VSYS",
})

# ---- one channel -------------------------------------------------------------
# CH1 coordinates; CH2 is its mirror image about MIRROR_Y (vertical 2-pad parts
# turn round so pad 1 keeps the same place in the column).
MIRROR_Y = 56.6
GX = (23.5, 28.0, 32.5)                    # front-end columns (vertical parts)
GY = (22.8, 28.6, 34.4, 40.2, 46.0, 51.8)  # CH1 rows: pad 1 here, pad 2 2.54 mm below
S_X, S1_Y, S2_Y = 12.7, 25.0, 75.49        # DIP switch pin 1 (not mirrored: rot 0 for both)


def chan(n):
    c = str(n)
    SP, SN, PN, NN = f"SIGP{c}", f"SIGN{c}", f"P{c}", f"N{c}"
    parts = [
        # (ref, fp, value, (x, y), rot, pads) in CH1 coordinates; rot 270 = pad 2 below
        (f"R{c}11", RV, "2k2", (GX[0], GY[0]), 270, {"1": f"PUA{c}", "2": "V+"}),
        (f"R{c}12", RV, "4k7", (GX[0], GY[1]), 270, {"1": f"PUB{c}", "2": "+5V"}),
        (f"C{c}01", CD3, "220p", (GX[0], GY[2]), 270, {"1": f"FA{c}", "2": NN}),
        (f"C{c}02", CD3, "2n2", (GX[0], GY[3]), 270, {"1": f"FB{c}", "2": NN}),
        (f"R{c}10", RV, "470k", (GX[0], GY[4]), 270, {"1": f"HY{c}", "2": f"CMP{c}"}),
        (f"R{c}09", RV, "4.7M", (GX[0], GY[5]), 270, {"1": PN, "2": f"CMP{c}"}),
        (f"R{c}01", RV, "100k", (GX[1], GY[0]), 270, {"1": SP, "2": PN}),
        (f"D{c}01", DV, "BAT46", (GX[1], GY[1]), 270, {"1": PN, "2": "GND"}),
        (f"D{c}02", DV, "BAT46", (GX[1], GY[2]), 270, {"1": "+5V", "2": PN}),
        (f"R{c}03", RV, "22k", (GX[1], GY[3]), 270, {"1": PN, "2": "VB"}),
        (f"R{c}05", RV, "100k", (GX[1], GY[4]), 270, {"1": PN, "2": f"ADC{c}"}),
        (f"R{c}06", RV, "150k", (GX[1], GY[5]), 270, {"1": f"ADC{c}", "2": "GND"}),
        (f"R{c}02", RV, "100k", (GX[2], GY[0]), 270, {"1": SN, "2": NN}),
        (f"D{c}03", DV, "BAT46", (GX[2], GY[1]), 270, {"1": NN, "2": "GND"}),
        (f"D{c}04", DV, "BAT46", (GX[2], GY[2]), 270, {"1": "+5V", "2": NN}),
        (f"R{c}04", RV, "22k", (GX[2], GY[3]), 270, {"1": NN, "2": f"VT{c}"}),
        (f"R{c}07", RV, "100k", (GX[2], GY[4]), 270, {"1": NN, "2": f"ND{c}"}),
        (f"R{c}08", RV, "150k", (GX[2], GY[5]), 270, {"1": f"ND{c}", "2": "GND"}),
        # comparator pull-up, pulse LED and its resistor: under the DIP switch
        (f"R{c}13", RV, "4k7", (19.5, 44.5), 270, {"1": "3V3", "2": f"CMP{c}"}),
        (f"D{c}05", LED3, "LED", (12.8, 44.2), 0, {"1": "GND", "2": f"LA{c}"}),
        (f"R{c}14", RV, "1k", (13.1, 50.2), 0, {"1": f"LA{c}", "2": f"LD{c}"}),
        # sensor power: JP picks V+ (pin 1) or +5 V (pin 3); PTC to Jn pin 1
        (f"JP{n + 2}", PH13, "PWR", (3.0, 45.6), 0, {"1": "V+", "2": f"SPW{c}", "3": "+5V"}),
        (f"F{c}", PTC, "MF-R010", (8.9, 52.6), 90, {"1": f"SPW{c}", "2": f"PWR{c}"}),
    ]
    if n == 1:
        parts += [
            ("J1", JST4, "CH1", (4.0, 37.0), 90, {"1": "PWR1", "2": SP, "3": SN, "4": "GND"}),
            ("S1", DIP6SW, "SW DIP-6", (S_X, S1_Y), 0, {}),
        ]
        return parts
    out = []
    for ref, fp, val, (x, y), rot, pads in parts:
        y2 = 2 * MIRROR_Y - y
        if fp in (RV, CD3, DV, PTC):
            rot = {270: 90, 90: 270}.get(rot, rot)
        elif fp == PH13:
            rot = 180
        out.append((ref, fp, val, (x, round(y2, 3)), rot, pads))
    out += [
        ("J2", JST4, "CH2", (5.0, round(2 * MIRROR_Y - 37.0, 3)), 270,
         {"1": "PWR2", "2": SP, "3": SN, "4": "GND"}),
        ("S2", DIP6SW, "SW DIP-6", (S_X, S2_Y), 0, {}),
    ]
    return out


def dip_pads(c):
    # position k joins pin k (left column, SIG / P side) and pin 13 - k
    return {"1": f"SIGN{c}", "12": "GND",          # 1 SE: SIG- to GND
            "2": f"SIGP{c}", "11": f"PUA{c}",      # 2 PU12
            "3": f"SIGP{c}", "10": f"PUB{c}",      # 3 PU5
            "4": f"P{c}", "9": f"FA{c}",           # 4 F20k
            "5": f"P{c}", "8": f"FB{c}",           # 5 F2k
            "6": f"P{c}", "7": f"HY{c}"}           # 6 HYST+


PARTS = [("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets)]
for _n in (1, 2):
    for _p in chan(_n):
        if _p[0].startswith("S"):
            _p = _p[:5] + (dip_pads(str(_n)),)
        PARTS.append(_p)

# U2 LM2903 between the two channels, under the Pico, turned so both
# channels' inputs face them: top row 1 OUT1, 2 IN1-, 3 IN1+, 4 GND (right to
# left), bottom row 8 VCC, 7 OUT2, 6 IN2-, 5 IN2+
U2_X, U2_Y = 47.0, 55.6
U3_X, U3_Y = 42.0, 70.0                    # MCP6024 pin 1
LC, RC = 38.0, 52.5                        # resistor / cap columns beside U3
RROW = (67.5, 73.3, 79.1, 84.9, 90.7)
PARTS += [
    ("U2", DIP8, "LM2903P", (U2_X, U2_Y), 270,
     {"1": "CMP1", "2": "N1", "3": "P1", "4": "GND",
      "5": "P2", "6": "N2", "7": "CMP2", "8": "+5V"}),
    ("C6", CD3, "100n", (50.0, 59.0), 270, {"1": "+5V", "2": "GND"}),
    ("U3", DIP14, "MCP6024", (U3_X, U3_Y), 0,
     {"1": "VT1", "2": "VT1", "3": "VT1F", "4": "3V3",
      "5": "VT2F", "6": "VT2", "7": "VT2",
      "8": "VB", "9": "VB", "10": "VBD", "11": "GND",
      "12": "VB", "13": "SPD", "14": "SPD"}),
    # threshold filters: PWM -> 10k -> 100n -> 10k -> 100n -> follower
    ("R1", RV, "10k", (LC, RROW[0]), 270, {"1": "PWM1", "2": "VT1A"}),
    ("C1", CD3, "100n", (LC, RROW[1]), 270, {"1": "VT1A", "2": "GND"}),
    ("R2", RV, "10k", (LC, RROW[2]), 270, {"1": "VT1A", "2": "VT1F"}),
    ("C2", CD3, "100n", (LC, RROW[3]), 270, {"1": "VT1F", "2": "GND"}),
    ("R3", RV, "10k", (RC, RROW[0]), 270, {"1": "PWM2", "2": "VT2A"}),
    ("C3", CD3, "100n", (RC, RROW[1]), 270, {"1": "VT2A", "2": "GND"}),
    ("R4", RV, "10k", (RC, RROW[2]), 270, {"1": "VT2A", "2": "VT2F"}),
    ("C4", CD3, "100n", (RC, RROW[3]), 270, {"1": "VT2F", "2": "GND"}),
    ("C5", CD3, "100n", (RC, RROW[4]), 270, {"1": "3V3", "2": "GND"}),
    # VB: half of 3V3
    ("R5", RV, "10k", (42.0, 92.5), 0, {"1": "3V3", "2": "VBD"}),
    ("R6", RV, "10k", (LC, RROW[4]), 270, {"1": "VBD", "2": "GND"}),
]

# ---- pulse outputs and V+ sense (right side, under the 5 V supply) ----------
J3_X, J3_Y = 95.5, 22.0
PARTS += [
    ("J3", JST3B, "OUT", (J3_X, J3_Y), 270, {"1": "OUT1", "2": "OUT2", "3": "GND"}),
    ("F3", PTC, "MF-R010", (80.0, 20.0), 0, {"1": "COL1", "2": "OUT1"}),
    ("F4", PTC, "MF-R010", (80.0, 27.0), 0, {"1": "COL2", "2": "OUT2"}),
    ("Q1", TO92, "BC337", (69.0, 20.5), 0, {"1": "COL1", "2": "BAS1", "3": "GND"}),
    ("Q2", TO92, "BC337", (69.0, 27.5), 0, {"1": "COL2", "2": "BAS2", "3": "GND"}),
    ("R7", RV, "1k", (62.0, 19.5), 270, {"1": "DRV1", "2": "BAS1"}),
    ("R8", RV, "1k", (62.0, 26.5), 270, {"1": "DRV2", "2": "BAS2"}),
    # OUT PU: a jumper puts 2k2 from V+ on the output (a 0 / 12 V square wave)
    ("JP5", PH12, "OUT1 PU", (81.0, 35.0), 90, {"1": "OUT1", "2": "OPU1"}),
    ("JP6", PH12, "OUT2 PU", (81.0, 41.0), 90, {"1": "OUT2", "2": "OPU2"}),
    ("R9", RV, "2k2", (71.0, 35.0), 0, {"1": "V+", "2": "OPU1"}),
    ("R10", RV, "2k2", (71.0, 41.0), 0, {"1": "V+", "2": "OPU2"}),
    # V+ for status: 47k / 10k -> GP28 (0-18.8 V)
    ("R11", RV, "47k", (62.0, 33.0), 270, {"1": "V+", "2": "VSN"}),
    ("R12", RV, "10k", (62.0, 39.0), 270, {"1": "VSN", "2": "GND"}),
    ("C7", CD3, "100n", (62.0, 45.0), 270, {"1": "VSN", "2": "GND"}),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]

# RS485 module socket, bus connectors, 12 V input and the 5 V supply (shared block)
# 4-pin bus connectors (12 V + RS485, series 2026-12-06): 12 V from pin 4
# through F80 (PTC) and D80; no 12 V tabs
BUS_POWER = True
BUS_PTC = "MF-R050"
BUS_MAX = "0.25"            # A from 12 V, printed on the back
BUS_POWER_POS = {"F80": (78.972, 92.0, 90), "D80": (85.272, 92.0, 90)}   # bottom right, by J7
PWR_LED_AT = (70.0, 88.0)        # power LED (optional fit)
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

PAD_FIRST = {}
WID = {"V+": 0.8, "GND": 1.0, "+5V": 0.6, "3V3": 0.5}
for c in "12":
    for nn in (f"PWR{c}", f"SPW{c}", f"OUT{c}", f"COL{c}"):
        WID[nn] = 0.6

ROUTE_ORDER = []
for c in "12":
    # the sensitive comparator nodes first: short and direct
    ROUTE_ORDER += [f"P{c}", f"N{c}", f"FA{c}", f"FB{c}", f"HY{c}", f"SIGP{c}", f"SIGN{c}",
                    f"PUA{c}", f"PUB{c}", f"ND{c}", f"CMP{c}"]
ROUTE_ORDER += ["VT1F", "VT2F", "VT1A", "VT2A", "VBD", "SPD", "PWM1", "PWM2", "VT1", "VT2", "VB"]
for c in "12":
    ROUTE_ORDER += [f"ADC{c}", f"LA{c}", f"LD{c}", f"SPW{c}", f"PWR{c}",
                    f"COL{c}", f"BAS{c}", f"DRV{c}", f"OPU{c}", f"OUT{c}"]
ROUTE_ORDER += ["VSN"]
ROUTE_ORDER += RS485_LOCAL_NETS
ROUTE_ORDER += ["+5V", "V+"]
ROUTE_ORDER += RS485_LONG_NETS + ["GND@pico", "3V3", "GND"]
ROUTE_ORDER = list(dict.fromkeys(ROUTE_ORDER))
assert set(ROUTE_ORDER) | {"GND@pico"} >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)

PICO_GND = [("U1", str(p)) for p in (3, 8, 13, 18, 23, 28, 33, 38)]
# the bus 12 V first: wide, along the right edge
WID["+12V_BUS"] = 1.5
ROUTE_ORDER = ["+12V_BUS", "PWRLED"] + [n for n in ROUTE_ORDER if n not in ("+12V_BUS", "PWRLED")]
for nn in ROUTE_ORDER:
    if nn == "GND@pico":
        route_net("GND", only=PICO_GND)
    elif nn in pad_info:
        route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
SILK_FILE = "silk_tach2.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
