"""DC3: three-channel DC power monitor (0-60 V, +/-10 A per channel on the
board, any current with an external shunt), built around a Raspberry Pi Pico.

Each channel (identical):
  - IN and OUT: Keystone 1287-ST quick-connect tabs (as the 12 V input),
    joined by a 5 mOhm 3 W through-hole shunt (TT OAR3-R005FI or Ohmite
    13FR005E, 15.24 mm lead pitch); IN -> tab -> shunt -> tab -> OUT on 6 mm
    pours on both layers
  - INA228 (85 V, 20-bit, I2C) on an MSOP-10 -> DIP-10 adapter in a socket;
    IN+ / IN- / VBUS through 100R, 100R, 1k, tracked from the shunt pads (Kelvin);
    VBUS = the IN side; 100n on VS
  - 1.5KE68A TVS (upright DO-201AD) from IN to GND
  - BAT46 (100 V Schottky) from GND to the chip side of each series resistor: holds the
    INA228 pins above -0.3 V if the TVS conducts forward (12 V feed reversed
    with a channel near 0 V)
  - address straps on the board: CH1 0x40, CH2 0x41, CH3 0x44
External shunt (any size, 50-100 mV): leave the onboard shunt out and wire
the shunt's two sense terminals to IN and OUT.

  - I2C0 on GP20 (SDA) / GP21 (SCL), 4k7 pull-ups; ALERT (all three, open
    drain) on GP22 with a 10k pull-up
  - RS485 (Modbus RTU) and 5 V supply: shared block ../lib/pico_rs485_block.py

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_dc3.py
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "dc3.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")
RVLIB = os.path.join(HERE, "..", "lib", "rv_series")

W, H = 99.5, 99.5
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

PICO = ("Module", "RaspberryPi_Pico_Common_THT")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")
SHUNT = ("Resistor_THT", "R_Bare_Metal_Element_L16.3mm_W4.8mm_P15.30mm")   # 3 W, fits 15.24 mm leads
DO201V = ("Diode_THT", "D_DO-201AD_P5.08mm_Vertical_AnodeUp")   # 1.5KE TVS, pad 1 K (body)
DO35V = ("Diode_THT", "D_DO-35_SOD27_P2.54mm_Vertical_AnodeUp")    # pad 1 K (body), pad 2 A
INA = (RVLIB, "INA228_MSOP10-DIP10_Adapter_W7.62mm_Socket")
QC = (RVLIB, "Keystone_1287-ST_QuickFit_6.35mm_Vertical")

# ---- Pico pin map -----------------------------------------------------------
pico_nets = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
pico_nets.update({
    "21": "DE485", "22": "RX485", "24": "TX485",     # GP16, GP17, GP18
    "26": "SDA", "27": "SCL",                        # GP20, GP21 = I2C0 (as bat1)
    "29": "ALERT",                                   # GP22
    "36": "3V3", "39": "VSYS",
})


def ina(n, a1, a0):
    """INA228 pads (chip pin = DIP pin): 1 A1, 2 A0, 3 ALERT, 4 SDA, 5 SCL,
    6 VS, 7 GND, 8 VBUS, 9 IN-, 10 IN+."""
    return {"1": a1, "2": a0, "3": "ALERT", "4": "SDA", "5": "SCL", "6": "3V3", "7": "GND",
            "8": f"CH{n}_VBUS", "9": f"CH{n}_INN", "10": f"CH{n}_INP"}


def sense_r(n, ref_p, ref_n, ref_v, pos_p, pos_n, pos_v, rot):
    """100R in IN+ / IN-, 1k in VBUS (pad 1 on the shunt side): enough that the
    BAT46s, not the chip's own diodes, take a reversed-feed current."""
    parts = [
        (ref_p, RV, "100", pos_p, rot, {"1": f"CH{n}_IN", "2": f"CH{n}_INP"}),
        (ref_n, RV, "100", pos_n, rot, {"1": f"CH{n}_OUT", "2": f"CH{n}_INN"}),
        (ref_v, RV, "1k", pos_v, rot, {"1": f"CH{n}_IN", "2": f"CH{n}_VBUS"}),
    ]
    # a BAT46 beside each series resistor's chip-side pad: K to the pin's net, A to GND
    for ref, (x, y), sig in ((ref_p, pos_p, "INP"), (ref_n, pos_n, "INN"), (ref_v, pos_v, "VBUS")):
        dref = "D" + ref[1:]
        if rot == 0:      # row: diode above, K over the resistor's pad 2, A over its pad 1
            parts.append((dref, DO35V, "BAT46", (x + 2.54, y - 2.9), 180, {"1": f"CH{n}_{sig}", "2": "GND"}))
        else:             # column (rot 90, pad 2 above pad 1): diode to the left
            parts.append((dref, DO35V, "BAT46", (x - 2.8, y - 2.54), 270, {"1": f"CH{n}_{sig}", "2": "GND"}))
    return parts


TAB_X = 6.5        # CH1 tabs, left edge, blades along X
TAB_Y = 91.5       # CH2 tabs, bottom edge, blades along Y
TAB_R = 93.0       # CH3 tabs, right edge, blades along X

PARTS = [
    ("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets),
    # 12 V input (J5 +12V, J50 GND tabs, D80 reverse-polarity diode): ../lib/pico_rs485_block.py

    # ---------------- CH1: left edge (IN below, OUT above) ----------------
    ("J1", QC, "CH1 IN", (TAB_X, 50.0), 90, {"1": "CH1_IN"}),
    ("J2", QC, "CH1 OUT", (TAB_X, 34.0), 90, {"1": "CH1_OUT"}),
    ("R1", SHUNT, "5m 3W", (15.5, 34.7), 270, {"1": "CH1_OUT", "2": "CH1_IN"}),
    ("U2", INA, "INA228", (32.5, 47.0), 180, ina(1, "GND", "GND")),
    ("C1", CD3, "100n", (23.0, 30.3), 0, {"1": "3V3", "2": "GND"}),
    ("D1", DO201V, "1.5KE68A", (16.0, 62.5), 0, {"1": "CH1_IN", "2": "GND"}),
] + sense_r(1, "R11", "R12", "R13", (20.0, 55.5), (25.5, 55.5), (31.0, 55.5), 0) + [

    # ---------------- CH2: bottom edge (OUT left, IN right) ----------------
    ("J3", QC, "CH2 IN", (42.3, TAB_Y), 0, {"1": "CH2_IN"}),
    ("J4", QC, "CH2 OUT", (27.0, TAB_Y), 0, {"1": "CH2_OUT"}),
    ("R2", SHUNT, "5m 3W", (27.0, 80.0), 0, {"1": "CH2_OUT", "2": "CH2_IN"}),
    ("U3", INA, "INA228", (42.0, 60.0), 270, ina(2, "GND", "3V3")),
    ("C2", CD3, "100n", (24.0, 70.0), 90, {"1": "3V3", "2": "GND"}),
    ("D2", DO201V, "1.5KE68A", (49.0, 81.0), 90, {"1": "CH2_IN", "2": "GND"}),
] + sense_r(2, "R21", "R22", "R23", (40.5, 75.0), (35.0, 75.0), (29.5, 75.0), 0) + [

    # ---------------- CH3: right edge (IN above, OUT below) ----------------
    ("J8", QC, "CH3 IN", (TAB_R, 28.0), 90, {"1": "CH3_IN"}),
    ("J9", QC, "CH3 OUT", (TAB_R, 44.0), 90, {"1": "CH3_OUT"}),
    ("R3", SHUNT, "5m 3W", (82.5, 28.7), 270, {"1": "CH3_IN", "2": "CH3_OUT"}),
    ("U6", INA, "INA228", (62.3, 32.0), 0, ina(3, "3V3", "GND")),
    ("C3", CD3, "100n", (74.0, 48.8), 0, {"1": "3V3", "2": "GND"}),
    ("D3", DO201V, "1.5KE68A", (84.0, 22.5), 180, {"1": "CH3_IN", "2": "GND"}),
] + sense_r(3, "R31", "R32", "R33", (77.2, 33.5), (77.2, 39.5), (77.2, 45.5), 90) + [

    # ---------------- I2C and ALERT pull-ups, under CH3 ----------------
    ("R4", RV, "4k7", (61.0, 52.5), 0, {"1": "3V3", "2": "SDA"}),
    ("R5", RV, "4k7", (66.5, 52.5), 0, {"1": "3V3", "2": "SCL"}),
    ("R6", RV, "10k", (72.0, 52.5), 0, {"1": "3V3", "2": "ALERT"}),

    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]

# Current paths: tab -> shunt pad on 6 mm pours, top and bottom, one per net.
# (x0, y0, x1, y1); they cover both tab legs and the shunt pad.
POURS = {
    "CH1_IN": (1.5, 47.0, 17.5, 53.0),
    "CH1_OUT": (1.5, 31.5, 17.5, 37.7),
    "CH2_OUT": (24.0, 78.0, 30.0, 96.5),
    "CH2_IN": (39.3, 78.0, 45.3, 96.5),
    "CH3_IN": (80.5, 25.5, 97.5, 31.2),
    "CH3_OUT": (80.5, 41.0, 97.5, 47.0),
}
# Shunt pads: the sense tracks (and the TVS) start here (Kelvin connection).
SHUNT_PAD = {"CH1_IN": ("R1", "2"), "CH1_OUT": ("R1", "1"), "CH2_IN": ("R2", "2"), "CH2_OUT": ("R2", "1"),
             "CH3_IN": ("R3", "1"), "CH3_OUT": ("R3", "2")}

# RS485 module socket, bus connectors and the 5 V supply (shared block)
# 4-pin bus connectors (12 V + RS485, series 2026-12-06): 12 V from pin 4
# through F80 (PTC) and D80; no 12 V tabs
BUS_POWER = True
BUS_PTC = "MF-R025"
BUS_MAX = "0.1"            # A from 12 V, printed on the back
BUS_POWER_POS = {"F80": (78.972, 92.0, 90), "D80": (85.272, 92.0, 90)}   # bottom right, by J7
PWR_LED_AT = (70.0, 88.0)        # power LED (optional fit)
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# the pours are copper the router must keep clear of (other nets)
for nn, (x0, y0, x1, y1) in POURS.items():
    shapes.append(("r", (0, 1), nn, ((x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2, (y1 - y0) / 2), 0.0))

WID = {"V+": 1.0, "GND": 1.0, "3V3": 0.6}
for n in (1, 2, 3):
    WID[f"CH{n}_IN"] = 1.0          # the TVS link; the sense tracks share the net
    WID[f"CH{n}_OUT"] = 0.6
PAD_FIRST = {}

ROUTE_ORDER = []
for n in (1, 2, 3):
    ROUTE_ORDER += [f"CH{n}_INP", f"CH{n}_INN", f"CH{n}_VBUS", f"CH{n}_IN", f"CH{n}_OUT"]
ROUTE_ORDER += ["SDA", "SCL", "ALERT"]
ROUTE_ORDER += RS485_LOCAL_NETS
ROUTE_ORDER += ["V+"]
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
    elif nn in SHUNT_PAD:
        # the pour joins the tabs to the shunt; route only what leaves the
        # shunt pad (sense resistors, TVS), starting from the pad itself
        pads = [SHUNT_PAD[nn]] + [(p[0], p[1]) for p in pad_info[nn]
                                  if p[0][0] in "RD" and (p[0], p[1]) != SHUNT_PAD[nn]]
        PAD_FIRST[nn] = pads
        route_net(nn, only=pads)
    else:
        route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- current pours
for nn, (x0, y0, x1, y1) in POURS.items():
    for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
        z = pcbnew.ZONE(board)
        z.SetLayer(layer)
        z.SetNet(net[nn])
        ol = z.Outline()
        ol.NewOutline()
        for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
            ol.Append(mm(x), mm(y))
        z.SetAssignedPriority(2)
        z.SetLocalClearance(mm(0.4))
        z.SetMinThickness(mm(0.3))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
        z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
        board.Add(z)

# ---------------------------------------------------------------- finish
SILK_FILE = "silk_dc3.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
