"""fresh2: RV fresh-water tanks and trailer level for the 100-square series:
two fresh tanks on pressure sensors, corrected for tilt by an SCL3300, and an
OUT-SINK bank that drives a passive 6-LED level panel at the front of the
trailer. Split from tank5 (2026-12-07): the holding tanks' probes went to
level16, this board kept the pressure, tilt and pump parts.

  - J3 / J4 SENSOR 1 / 2 (JST XH 3-pin: 5 V, signal, GND): 0.5-4.5 V
    pressure sensors on the fresh tanks' bottom fittings. J8 AUX: the same,
    with a pull-up footprint (R32, not fitted) for a resistive sender.
    Each signal is divided by 3 (20k over 10k) into U6, an MCP3424 (4-channel
    18-bit I2C ADC, I2C0 GP20/GP21); its 4th channel reads the sensor supply
    (S5V) the same way, so ratiometric sensors cancel the supply. F1 (PTC,
    0.1 A) feeds the sensors from +5V.
  - U7 SCL3300 inclinometer (SPI0 GP2-5): pitch and roll, for the tanks and
    for the level LEDs.
  - J1 LEVEL LEDS (standard OUT-SINK bank, left edge): U2 ULN2803A from
    GP15..GP8 (as io16 / bat1); bank V+ is the board's V+ (after F80 / D80).
    OUT1-3 width axis (+ end low, level, - end low), OUT4-6 length axis,
    OUT7-8 spare. The panel is LEDs and resistors only.
  - J9 PUMP (JST XH 2-pin): 12 V while the water pump runs (47k + 3V3 Zener
    -> GP22).
  - RS485 (Modbus RTU) and 5 V supply: shared block ../lib/pico_rs485_block.py

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\Programs\KiCad\10.0\bin\python.exe" build_fresh2.py
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.environ.get("PCB_OUT") or os.path.join(HERE, "fresh2.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")

W, H = 99.5, 99.5
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

RVS = os.path.join(HERE, "..", "lib", "rv_series")
PICO = ("Module", "RaspberryPi_Pico_Common_THT")
IDC20 = ("Connector_IDC", "IDC-Header_2x10_P2.54mm_Vertical")   # 2x10 box header
DIP18 = ("Package_DIP", "DIP-18_W7.62mm_Socket")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
CD5 = ("Capacitor_THT", "C_Disc_D5.0mm_W2.5mm_P5.00mm")       # PTC fuse F1 (5.1 mm leads)
CP5 = ("Capacitor_THT", "CP_Radial_D5.0mm_P2.00mm")
ZV = ("Diode_THT", "D_DO-35_SOD27_P2.54mm_Vertical_AnodeUp")
JST2 = ("Connector_JST", "JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical")
JST3 = ("Connector_JST", "JST_XH_B3B-XH-A_1x03_P2.50mm_Vertical")
SOIC14 = (RVS, "SOIC-14_3.9x8.7mm_P1.27mm_HandSolder")
SCL = (RVS, "Murata_SCL3300_DFL-12_8.6x7.6mm_P1.0mm_HandSolder")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")

# ---- Pico pin map -----------------------------------------------------------
# left column: SPI0 to the SCL3300 (GP2 SCK, GP3 MOSI, GP4 MISO, GP5 CS), the
# OUT-SINK drives GP15..GP8 (channel 1-8, as io16 / bat1)
PICO_LEFT = {4: "SCK", 5: "MOSI", 6: "MISO", 7: "CSB"}
PICO_OUT = {1: 20, 2: 19, 3: 17, 4: 16, 5: 15, 6: 14, 7: 12, 8: 11}
for n, p in PICO_OUT.items():
    PICO_LEFT[p] = f"DRV{n}"
# right column: RS485 (GP16-18), I2C0 to the MCP3424 (GP20 SDA, GP21 SCL),
# pump input (GP22)
PICO_RIGHT = {21: "DE485", 22: "RX485", 24: "TX485", 26: "SDA", 27: "SCL", 29: "PUMP"}
pico_nets = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
for p, nn in list(PICO_LEFT.items()) + list(PICO_RIGHT.items()):
    pico_nets[str(p)] = nn
pico_nets["36"] = "3V3"
pico_nets["39"] = "VSYS"

# ---- J1 LEVEL LEDS: standard OUT-SINK bank, left edge (io16's / bat1's spot) --
# ULN2803A rotated 180, as on bat1: channel c = input pin c, output pin 19-c
uln = {"9": "GND", "10": "V+"}
for n in range(1, 9):
    uln[str(n)] = f"DRV{n}"
    uln[str(19 - n)] = f"OUT{n}"
j1 = {str(p): "GND" for p in range(2, 21, 2)}
j1["1"] = j1["3"] = "V+"
for n in range(1, 9):
    j1[str(2 * n + 3)] = f"OUT{n}"

# ---- pressure sensors, AUX, pump: bottom edge --------------------------------
SENS_Y = 93.0                                   # XH pin row
SENS_X = {"J3": 20.0, "J4": 34.0, "J8": 48.0}   # pin 1 of each: 14 mm apart, 3 mm finger room
PUMP_X = 62.0

PARTS = [
    ("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets),
    # 12 V input: pin 4 of the bus connectors J6 / J7 (BUS_POWER, below)
    # -> F80 PTC -> D80 1N5822: ../lib/pico_rs485_block.py
    ("J1", IDC20, "LEVEL LEDS", (6.9, 54.53), 180, j1),
    ("U2", DIP18, "ULN2803A", (33.5, 52.0), 180, uln),
    # pressure / AUX front end, along the bottom edge: each input divided by
    # 3 (20k over 10k, one column per channel above its connector) into U6,
    # an MCP3424 on 3.3 V. No input caps: the 20k and the MCP3424's 267 ms
    # integration filter it.
    # U6 turned 180: SDA / SCL (7, 8) on top toward the Pico, the inputs
    # toward the dividers: SENSOR 1 / 2 on CH3 / CH4 (left side), AUX / 5 V on
    # CH2 / CH1 (round the bottom to the right side)
    ("U6", SOIC14, "MCP3424", (48.26, 66.04), 180,          # centre on the 0.254 mm grid
     {"1": "AD4", "2": "GND", "3": "AD3", "4": "GND", "5": "GND", "6": "3V3",
      "7": "SDA", "8": "SCL", "9": "GND", "10": "GND",
      "11": "AD1", "12": "GND", "13": "AD2", "14": "GND"}),
    ("C6", CD3, "100n", (54.0, 64.6), 90, {"1": "3V3", "2": "GND"}),
    ("R20", RV, "4k7", (57.4, 64.0), 90, {"1": "3V3", "2": "SDA"}),
    ("R21", RV, "4k7", (57.4, 70.5), 90, {"1": "3V3", "2": "SCL"}),
    # sensor supply: +5V -> F1 (PTC 0.1 A hold) -> S5V on J3 / J4 / J8 pin 1
    ("F1", CD5, "MF-R010", (63.5, 79.0), 0, {"1": "+5V", "2": "S5V"}),
    ("C11", CD3, "100n", (72.5, 79.0), 0, {"1": "S5V", "2": "GND"}),
    ("J3", JST3, "SENSOR 1", (SENS_X["J3"], SENS_Y), 0, {"1": "S5V", "2": "SIG1", "3": "GND"}),
    ("J4", JST3, "SENSOR 2", (SENS_X["J4"], SENS_Y), 0, {"1": "S5V", "2": "SIG2", "3": "GND"}),
    ("J8", JST3, "AUX", (SENS_X["J8"], SENS_Y), 0, {"1": "S5V", "2": "SIG3", "3": "GND"}),
    # resistive sender on AUX (e.g. propane): fit a pull-up here (not fitted)
    ("R32", RV, "DNP", (56.5, 85.0), 0, {"1": "S5V", "2": "SIG3"}),
    # pump-running input: 12 V -> 47k -> 3V3 Zener + 100n -> GP22 (as io16's IN)
    ("J9", JST2, "PUMP", (PUMP_X, SENS_Y), 0, {"1": "PUMP_IN", "2": "GND"}),
    ("D1", ZV, "3V3", (63.5, 85.0), 0, {"1": "PUMP", "2": "GND"}),
    ("R22", RV, "47k", (69.0, 85.0), 0, {"1": "PUMP", "2": "PUMP_IN"}),
    ("C12", CD3, "100n", (74.5, 82.5), 0, {"1": "PUMP", "2": "GND"}),   # up, clear of F80
    # SCL3300 inclinometer, top left: 3.3 V, SPI0. Turned 180 degrees so its
    # four SPI pins (top of each row) face up toward the Pico's GP2-GP5 and
    # leave the lower pins for the caps: Murata wants the 100n right at the
    # pins and nothing but ground under the body (a keep-out, below). Right
    # row (pins 6..1, top down): C14 on VDD (4), C13 on A_EXTC (2); left row
    # (7..12): C16 on DVIO (9), C15 on D_EXTC (10). Each cap's pin 1 sits
    # level with its pin's fan-out, ground pad outward.
    ("U7", SCL, "SCL3300-D01", (24.5, 25.0), 180,
     {"1": "GND", "2": "AEXTC", "3": "GND", "4": "3V3", "5": "CSB", "6": "MISO",
      "7": "MOSI", "8": "SCK", "9": "3V3", "10": "DEXTC", "11": "GND", "12": "GND"}),
    ("C14", CD3, "100n", (31.75, 25.4), 0, {"1": "3V3", "2": "GND"}),
    ("C13", CD3, "100n", (31.75, 28.2), 0, {"1": "AEXTC", "2": "GND"}),
    ("C16", CD3, "100n", (17.25, 25.4), 180, {"1": "3V3", "2": "GND"}),
    ("C15", CD3, "100n", (17.25, 28.2), 180, {"1": "DEXTC", "2": "GND"}),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]
# sensor dividers: one column per MCP3424 channel, SIG -> 20k -> ADn -> 10k
# -> GND, pins along y (signal at the bottom, by the connectors)
DIV_X = {1: 23.0, 2: 28.5, 3: 34.0, 4: 39.5}
DIV_SIG = {1: "SIG1", 2: "SIG2", 3: "SIG3", 4: "S5V"}
for k, x in DIV_X.items():
    PARTS += [
        (f"R{39 + 2 * k}", RV, "20k", (x, 85.5), 90, {"1": DIV_SIG[k], "2": f"AD{k}"}),
        (f"R{40 + 2 * k}", RV, "10k", (x, 80.1), 90, {"1": f"AD{k}", "2": "GND"}),
    ]
# RS485 module socket, bus connectors and the 5 V supply (shared block)
# bus-powered: 12 V + RS485 on one 4-pin JST-XH, daisy-chained; no 12 V tabs.
# 0.25 A maximum: the board (about 0.15 A) plus the LED panel with all eight
# channels on (8 x 12.5 mA at 14.4 V). F80 MF-R050: 0.33 A hold at 60 C.
BUS_POWER = True
BUS_PTC = "MF-R050"
BUS_MAX = "0.25"            # A from 12 V, printed on the back
BUS_POWER_POS = {"F80": (78.972, 92.0, 90), "D80": (85.272, 92.0, 90)}   # as tach2 (MF-R050)
PWR_LED_AT = (64.0, 44.0)        # power LED (optional fit), in the space the probes left
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# LED current returns through J1's GND pin to the ULN2803A's GND pin (bat1)
PAD_FIRST = {"GND": [("J1", "20"), ("U2", "9")]}
WID = {"+12V_BUS": 1.5, "+12V_IN": 0.8, "V+": 0.8, "GND": 1.0, "+5V": 0.8}
for n in range(1, 9):
    WID[f"OUT{n}"] = 0.5

# ---------------------------------------------------------------- fan-out
# The SCL3300's 1.0 mm pitch doesn't fit the router's 0.254 mm grid (as
# ohm1's ADS1220): each signal pin gets a 0.25 mm stub straight out past its
# pad tip to a grid point, and the router starts there (ohm1's fanout()).
FAN_W = 0.25


def fanout(ref, depth=0.4, run=0.7, pitch=4 * G, row_pitch=1.0, skip=()):
    c = fps[ref].GetPosition()
    cx, cy = pcbnew.ToMM(c.x), pcbnew.ToMM(c.y)
    snap = lambda v: round(v / G) * G
    for nn, lst in pad_info.items():
        for k, p in enumerate(lst):
            if p[0] != ref or p[1] in skip:
                continue
            _, num, x, y, kind, prm, play = p
            hx, hy = prm[2], prm[3]
            if hy > hx:      # pad long in Y: row along X, out along +-Y
                s_ = 1 if y > cy else -1
                ex, ey = snap(cx + (x - cx) * pitch / row_pitch), snap(y + s_ * (hy + depth + run))
                pts = [(x, y), (x, y + s_ * (hy + depth)), (ex, ey)]
            else:
                s_ = 1 if x > cx else -1
                ex, ey = snap(x + s_ * (hx + depth + run)), snap(cy + (y - cy) * pitch / row_pitch)
                pts = [(x, y), (x + s_ * (hx + depth), y), (ex, ey)]
            for a_, b_ in zip(pts, pts[1:]):
                add_track(nn, a_, b_, 0, FAN_W)
            lst[k] = (ref, num, ex, ey, "c", (ex, ey, 0.13), (0,))
            shapes.append(("c", (0,), nn, (ex, ey, FAN_W / 2), 0.0))


def ground_spine(ref, pins, vias):
    """Join a chip's ground pins under its body: each pad's inner end to a
    bar down the middle, with vias to the bottom ground pour. Inner pins
    boxed in by signal pins need no route of their own."""
    c = fps[ref].GetPosition()
    cx, cy = pcbnew.ToMM(c.x), pcbnew.ToMM(c.y)
    pads = {p.GetNumber(): p for p in fps[ref].Pads()}
    ys = []
    for num in pins:
        pd = pads[num]
        x, y = pcbnew.ToMM(pd.GetPosition().x), pcbnew.ToMM(pd.GetPosition().y)
        inner = x - (1 if x > cx else -1) * pcbnew.ToMM(pd.GetSize(pcbnew.F_Cu).x) / 2
        add_track("GND", (x, y), (inner, y), 0, 0.3)
        add_track("GND", (inner, y), (cx, y), 0, 0.3)
        ys.append(y)
    add_track("GND", (cx, min(ys)), (cx, max(ys)), 0, 0.3)
    for dy in vias:
        add_via("GND", cx, cy + dy)
    pad_info["GND"] = [q for q in pad_info["GND"] if not (q[0] == ref and q[1] in pins)]


fanout("U7", skip=("1", "3", "11", "12"))
ground_spine("U7", ("1", "3", "11", "12"), (1.5,))
# nothing but U7's own ground under its body, on either layer (Murata's
# layout rule; the bottom stays solid ground pour): a keep-out over the
# 7.0 x 8.6 mm body (8.6 mm along the pin rows, here along Y), widened in X
# to the pads' outer ends and 0.1 mm past the body's ends in Y
U7_BODY = (24.5, 25.0, 4.3, 4.4)
shapes.append(("r", (0, 1), "__keepout__", U7_BODY, 0.0))
ground_spine("U6", ("2", "4", "5", "9", "10", "12", "14"), (-1.905, 1.905))

# the bottom-edge sensor front end and the SCL3300 first: short, local nets
# that the long mux / select runs would otherwise wander through
ROUTE_ORDER = ["AD2", "AD4", "AD1", "AD3", "SIG1", "SIG2", "SIG3", "S5V", "SDA", "SCL"]
ROUTE_ORDER += ["3V3@u7", "AEXTC", "DEXTC", "CSB", "MISO", "MOSI", "SCK"]
ROUTE_ORDER += [f"OUT{n}" for n in range(1, 9)] + [f"DRV{n}" for n in range(1, 9)]
ROUTE_ORDER += ["DE485", "RX485", "TX485"]           # the Pico -> RS485 module gap
ROUTE_ORDER += RS485_LOCAL_NETS + RS485_LONG_NETS
ROUTE_ORDER += ["PUMP_IN", "PUMP"]
ROUTE_ORDER += ["+5V", "V+", "3V3", "GND"]
ROUTE_ORDER = list(dict.fromkeys(ROUTE_ORDER))
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)

for nn in ROUTE_ORDER:
    if nn == "3V3@u7":
        route_net("3V3", only=[("U7", "4"), ("C14", "1")])
        route_net("3V3", only=[("U7", "9"), ("C16", "1")])
    else:
        route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
# no stitching vias through the silk notes: LEVEL PANEL table, J1's label, back notes,
STITCH_KEEPOUT = [(69.5, 23.0, 90.5, 37.6), (0.5, 60.2, 10.3, 68.5), (3.5, 8.4, 32.5, 20.6),
                  (74.0, 1.6, 92.0, 7.6), (17.0, 86.8, 66.0, 89.8), (58.0, 68.2, 94.2, 75.0)]  # + top notes, sensor labels, back RS485 notes
SILK_FILE = "silk_fresh2.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
