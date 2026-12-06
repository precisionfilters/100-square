"""IO16 board (7 in, 16 out, RS485) built around a Raspberry Pi Pico (RP2040).

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\Programs\KiCad\10.0\bin\python.exe" build_io16.py

Outputs: Pico GP8-GP15 -> ULN2803A -> OUT1-8 (sink to GND).  Inputs: IN1-7 ->
47k -> 3.3 V Zener + 100n -> Pico GP26, GP22, GP21, GP20, GP19, GP18, GP17
(pull-downs enabled in firmware), 10k load per input to GND (a defined low
for a leaky or floating wire).  No per-channel LEDs (removed 2026-12-06:
output and input states read over Modbus / USB; relay4 shows its relays);
an optional power LED (D90).  4-pin bus connectors, pin 4 passed through
(this board keeps its 12 V tabs).  RS485 (Modbus RTU): plug-in module (U4)
on GP27 (TX), GP28 (RX), GP16 (DE); U5 (R-78E5.0-0.5) feeds VSYS from 12 V.
The RS485/5 V block is shared with tc4: ../lib/pico_rs485_block.py.

Placement is fixed below; tracks are laid by the same grid maze router as the
RV level board and checked by KiCad's DRC.  Output: io16.kicad_pcb.
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "io16.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")

W, H = 99.5, 99.5
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

PICO = ("Module", "RaspberryPi_Pico_Common_THT")
IDC20 = ("Connector_IDC", "IDC-Header_2x10_P2.54mm_Vertical")   # 2x10 box header
DIP18 = ("Package_DIP", "DIP-18_W7.62mm_Socket")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
ZV = ("Diode_THT", "D_DO-35_SOD27_P2.54mm_Vertical_AnodeUp")
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
LED3 = ("LED_THT", "LED_D3.0mm")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")
TB2 = ("TerminalBlock_Phoenix", "TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal")

# Pico pin numbers for the GPIOs we use
PICO_OUT = {1: 20, 2: 19, 3: 17, 4: 16, 5: 15, 6: 14, 7: 12, 8: 11}     # GP15..GP8
PICO_IN = {1: 31, 2: 29, 3: 27, 4: 26, 5: 25, 6: 24, 7: 22}           # GP26,22,21,20,19,18,17
PICO_OUT2 = {9: 1, 10: 2, 11: 4, 12: 5, 13: 6, 14: 7, 15: 9, 16: 10}  # GP0..GP7 -> OUT9-16
pico_nets = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
for n, p in PICO_OUT.items():
    pico_nets[str(p)] = f"DRV{n}"
for n, p in PICO_IN.items():
    pico_nets[str(p)] = f"SIG{n}"
for n, p in PICO_OUT2.items():
    pico_nets[str(p)] = f"DRV{n}"
pico_nets["32"] = "TX485"      # GP27 -> RS485 module (U4) DI (PIO UART)
pico_nets["34"] = "RX485"      # GP28 <- U4 RO
pico_nets["21"] = "DE485"      # GP16 -> U4 DE + RE#
pico_nets["39"] = "VSYS"       # from the on-board 5 V regulator
pico_nets["36"] = "3V3"

# ULN2803A rotated 180: inputs (pins 1-8) face the Pico, outputs (11-18) face J1.
# Channel n uses input pin 9-n and output pin 10+n so everything runs top to bottom.
uln = {"9": "GND", "10": "V+"}
for n in range(1, 9):
    uln[str(n)] = f"DRV{n}"
    uln[str(19 - n)] = f"OUT{n}"

# second ULN2803A (OUT9-16), rotated 270: inputs on the top row, outputs on
# the bottom row facing J3 on the bottom edge.  ULN channel c (input pin c,
# output pin 19-c) drives OUT(8+c); OUT9 ends up at the right, like J3's pin 5.
uln2 = {"9": "GND", "10": "V+"}
for c in range(1, 9):          # ULN2803A channel c: input pin c -> output pin 19-c
    uln2[str(c)] = f"DRV{8 + c}"
    uln2[str(19 - c)] = f"OUT{8 + c}"
# Every bank is the same 2x10 box header (ribbon cable), one pinout - the
# series standard (see ../BOARD_SERIES.md):
#   pins 1, 3      = bank V+ (never ground); not connected where unused
#   pins 5..19 odd = channels 1-8
#   all even pins  = GND (the row along the board edge)
def bank(first_two, chans):
    pins = {str(p): "GND" for p in range(2, 21, 2)}
    if first_two:
        pins["1"] = pins["3"] = first_two
    for k in range(8):
        pins[str(5 + 2 * k)] = chans[k] if k < len(chans) else "GND"
    return {p: nn for p, nn in pins.items() if nn}     # None = not connected


j3 = bank("V+", [f"OUT{n}" for n in range(9, 17)])
J3_X1 = 10.8              # left end of the OUT9-16 LED columns (old terminal pitch)

J1_Y0 = 15.2              # reference for the OUT1-8 LED rows (5.08 mm pitch)
J2_Y1 = 56.8              # reference for the IN1-8 rows (5.08 mm pitch)
j1 = bank("V+", [f"OUT{n}" for n in range(1, 9)])
j2 = bank(None, [f"IN{n}" for n in range(1, 8)] + [None])   # pins 1, 3, 19 not connected

PARTS = [
    ("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets),
    ("U2", DIP18, "ULN2803A", (33.5, 52.0), 180, uln),
    # series-standard 12 V screw terminal (left edge, top): feeds the output
    # banks' V+ and gives a GND connection
    # 12 V input (J5 +12V, J50 GND tabs, D80 reverse-polarity diode): ../lib/pico_rs485_block.py
    # ground row (even pins) always on the board-edge side
    ("J1", IDC20, "OUT1-8", (6.9, 54.53), 180, j1),       # left edge, pin 1 at bottom
    ("J2", IDC20, "IN1-7", (92.75, 25.05), 0, j2),        # right edge, pin 1 at top
    ("U3", DIP18, "ULN2803A", (48.0, 66.0), 270, uln2),
    ("J3", IDC20, "OUT9-16", (52.71, 92.75), 270, j3),    # bottom edge, pin 1 at right
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]
OUT_ROW = {n: J1_Y0 + 5.08 * ((9 - n) + 1) for n in range(1, 9)}   # OUT1 at the bottom
IN_ROW = {n: J2_Y1 - 5.08 * (8 - n) for n in range(1, 9)}
for n in range(1, 9):
    y = OUT_ROW[n]
    if n == 8:
        continue                       # GP16 is the RS485 direction pin
    y = IN_ROW[n]
    PARTS += [
        (f"C{10 + n}", CD3, "100n", (60.3, y), 0, {"1": f"SIG{n}", "2": "GND"}),
        (f"D{10 + n}", ZV, "3V3", (65.3, y), 0, {"1": f"SIG{n}", "2": "GND"}),
        (f"R{10 + n}", RV, "47k", (70.5, y), 0, {"1": f"SIG{n}", "2": f"IN{n}"}),
        # input load: a defined low for a leaky or floating wire (was LED + 2k2)
        (f"R{20 + n}", RV, "10k", (76.3, y), 0, {"1": f"IN{n}", "2": "GND"}),
    ]

# RS485 module socket, bus connectors and the 5 V supply (shared block)
# 4-pin bus connectors (12 V + RS485, series 2026-12-06): this board draws
# too much for the bus's 3 A, so it keeps its 12 V tabs and only passes
# pin 4 on from J6 to J7
BUS_POWER = "thru"
GND_PTC_POS = (84.582, 93.472, 0)   # F81: board GND -> bus GND (J6 / J7 pin 3)
PWR_LED_AT = (31.242, 21.844)     # power LED (optional fit), below D80
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
# shared series code: nets, footprints and the grid maze router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# Load current returns through J1's GND pin to the ULN2803A's GND pin (9).
# Route that pair first so it gets a direct trace and doesn't detour through
# the Pico's ground pins.
PAD_FIRST = {"GND": [("J1", "20"), ("U2", "9"), ("U3", "9"), ("J3", "20")]}
WID = {"V+": 1.0, "GND": 1.0}
for n in range(1, 17):
    WID[f"OUT{n}"] = 0.8

ROUTE_ORDER = []
ROUTE_ORDER += RS485_LOCAL_NETS
for n in range(1, 8):
    ROUTE_ORDER += [f"IN{n}", f"SIG{n}"]
ROUTE_ORDER += ["V+"]
for n in range(1, 17):
    ROUTE_ORDER += [f"OUT{n}", f"DRV{n}"]
ROUTE_ORDER += RS485_LONG_NETS + ["3V3"]
ROUTE_ORDER += ["GND"]
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)

# the bus 12 V first: wide, along the right edge
WID["+12V_BUS"] = WID["GND_BUS"] = 1.5
ROUTE_ORDER = ["+12V_BUS", "GND_BUS", "PWRLED"] + [n for n in ROUTE_ORDER if n not in ("+12V_BUS", "GND_BUS", "PWRLED")]
for nn in ROUTE_ORDER:
    route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
# shared series code: stitching vias, outline, GND pours, silkscreen, save
SILK_FILE = "silk_io16.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
