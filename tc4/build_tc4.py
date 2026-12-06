"""TC4 (I/O + thermocouple) board (8 in, 8 out, 4 type-K thermocouples, RS485)
built around a Raspberry Pi Pico (RP2040).  Started from ../io16: the
OUT9-16 bank is replaced by four MAX31855K thermocouple converters with Omega
PCC-SMP miniature sockets (TC2-TC4 on the bottom edge, TC1 on the left edge).

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\Programs\KiCad\10.0\bin\python.exe" build_tc4.py

Thermocouples: socket -> 10n across T+/T- -> MAX31855K (SOIC-8, 3V3), SPI0:
GP2 = SCK, GP0 = SO (MISO), chip selects GP1, GP3, GP5, GP6 for TC1-TC4.
GP4 is spare.

RS485 (Modbus RTU): plug-in module in U4 on GP27 (TX), GP28 (RX), GP7 (DE); U5 (R-78E5.0-0.5)
feeds VSYS from the 12 V input.  The RS485/5 V block is shared with io16:
../lib/pico_rs485_block.py.

Outputs: Pico GP8-GP15 -> ULN2803A -> OUT1-8 (sink to GND).  Inputs: IN1-8 ->
47k -> 3.3 V Zener + 100n -> Pico GP26, GP22, GP21, GP20, GP19, GP18, GP17,
GP16 (pull-downs enabled in firmware), 10k load per input to GND (a defined
low for a leaky or floating wire).  No per-channel LEDs (removed 2026-12-06:
states read over Modbus / USB); an optional power LED (D90).  4-pin bus
connectors, pin 4 passed through (this board keeps its 12 V tabs).

Placement is fixed below; tracks are laid by the same grid maze router as the
RV level board and checked by KiCad's DRC.  Output: tc4.kicad_pcb.
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "tc4.kicad_pcb")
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
SOIC8 = (os.path.join(HERE, "..", "lib", "rv_series"), "SOIC-8_3.9x4.9mm_P1.27mm_HandSolder")   # extended pads, BOARD_SERIES.md 3a
# shared series library (an absolute library path wins in os.path.join)
TCSOCK = (os.path.join(HERE, "..", "lib", "rv_series"), "Thermocouple_Omega_PCC-SMP_Horizontal")

# Pico pin numbers for the GPIOs we use
PICO_OUT = {1: 20, 2: 19, 3: 17, 4: 16, 5: 15, 6: 14, 7: 12, 8: 11}     # GP15..GP8
PICO_IN = {1: 31, 2: 29, 3: 27, 4: 26, 5: 25, 6: 24, 7: 22, 8: 21}      # GP26,22,21,20,19,18,17,16
# thermocouple SPI (SPI0): GP0 = SO/MISO, GP2 = SCK, chip selects GP1, GP3, GP5, GP6
PICO_TC = {1: "SO", 2: "CS1", 4: "SCK", 5: "CS2", 7: "CS3", 9: "CS4"}   # pin -> net
pico_nets = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
for n, p in PICO_OUT.items():
    pico_nets[str(p)] = f"DRV{n}"
for n, p in PICO_IN.items():
    pico_nets[str(p)] = f"SIG{n}"
for p, nn in PICO_TC.items():
    pico_nets[str(p)] = nn
pico_nets["32"] = "TX485"      # GP27 -> RS485 module (U4) DI (PIO UART)
pico_nets["34"] = "RX485"      # GP28 <- U4 RO
pico_nets["10"] = "DE485"      # GP7  -> U4 DE + RE#
pico_nets["39"] = "VSYS"       # from the on-board 5 V regulator
pico_nets["36"] = "3V3"

# ULN2803A rotated 180: inputs (pins 1-8) face the Pico, outputs (11-18) face J1.
# Channel n uses input pin 9-n and output pin 10+n so everything runs top to bottom.
uln = {"9": "GND", "10": "V+"}
for n in range(1, 9):
    uln[str(n)] = f"DRV{n}"
    uln[str(19 - n)] = f"OUT{n}"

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
    return pins



J1_Y0 = 15.2              # reference for the OUT1-8 LED rows (5.08 mm pitch)
J2_Y1 = 55.8              # reference for the IN1-8 rows (5.08 mm pitch); row 8 ends
                          # 1.2 mm above the RS485 module (room to grip it)
j1 = bank("V+", [f"OUT{n}" for n in range(1, 9)])
j2 = bank(None, [f"IN{n}" for n in range(1, 9)])   # pins 1, 3 not connected

PARTS = [
    ("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets),
    ("U2", DIP18, "ULN2803A", (33.5, 52.0), 180, uln),
    # series-standard 12 V screw terminal (left edge, top): feeds the output
    # banks' V+ and gives a GND connection
    # 12 V input (J5 +12V, J50 GND tabs, D80 reverse-polarity diode): ../lib/pico_rs485_block.py
    # ground row (even pins) always on the board-edge side
    ("J1", IDC20, "OUT1-8", (6.9, 54.53), 180, j1),       # left edge, pin 1 at bottom
    ("J2", IDC20, "IN1-8", (92.75, 25.05), 0, j2),        # right edge, pin 1 at top
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]
OUT_ROW = {n: J1_Y0 + 5.08 * ((9 - n) + 1) for n in range(1, 9)}   # OUT1 at the bottom
IN_ROW = {n: J2_Y1 - 5.08 * (8 - n) for n in range(1, 9)}
for n in range(1, 9):
    y = OUT_ROW[n]
    y = IN_ROW[n]
    PARTS += [
        (f"C{10 + n}", CD3, "100n", (60.3, y), 0, {"1": f"SIG{n}", "2": "GND"}),
        (f"D{10 + n}", ZV, "3V3", (65.3, y), 0, {"1": f"SIG{n}", "2": "GND"}),
        (f"R{10 + n}", RV, "47k", (70.5, y), 0, {"1": f"SIG{n}", "2": f"IN{n}"}),
        # input load: a defined low for a leaky or floating wire (was LED + 2k2)
        (f"R{20 + n}", RV, "10k", (76.3, y), 0, {"1": f"IN{n}", "2": "GND"}),
    ]

# thermocouples: Omega PCC-SMP sockets (plug face flush with the board edge).
# Each MAX31855K sits on the bottom side directly under its own socket, its
# T-/T+ pins 2.5 mm from the socket pins: the chip's cold-junction sensor is
# right at the joints where the thermocouple metals meet copper.  Its 10n
# (T+/T-) and 100n (decoupling) stay through-hole on top, just outside the
# socket's plug room.
# Four sockets with plug room (1.5 mm round each socket) don't fit on the
# bottom edge between the corner standoff and the RS485 connectors' finger
# room, so TC1 sits on the left edge below the OUT header and TC2-TC4 on the
# bottom edge.
TC_PIN = 18.29                  # socket pins to plug face (board edge)
TC_PIN_Y = H - TC_PIN           # bottom-edge sockets
TC_X = {2: 33.4, 3: 54.9, 4: 76.0}
TC1_Y = 76.0                    # left-edge socket (TC1), pins at x = TC_PIN
TC_CHIP = 5.0                   # chip centre behind the socket pins, under the socket body
TC_CAP_Y = 76.4                 # bottom-edge sockets' caps, just above the plug room
BOTTOM_SIDE = {"U11", "U12", "U13", "U14"}     # placed, flipped, then rotated (pcb_router.py)
TC_PARTS = {   # n -> (x, y, rot): socket, converter (bottom side), 10n across T+/T-, 100n decoupling
    1: [(TC_PIN, TC1_Y, 270), (TC_PIN - TC_CHIP, TC1_Y, 180), (23.6, 71.6, 90), (23.6, 76.6, 90)],
}
for n, cx in TC_X.items():
    TC_PARTS[n] = [(cx, TC_PIN_Y, 0), (cx, TC_PIN_Y + TC_CHIP, 270),
                   (cx - 6.5, TC_CAP_Y, 0), (cx + 1.0, TC_CAP_Y, 0)]
# TC4's caps sit under the RS485 module's bottom edge: as low as TC4's plug
# room allows (0.86 mm below the module)
TC_PARTS[4][2] = (TC_PARTS[4][2][0], TC_CAP_Y + 0.35, 0)
TC_PARTS[4][3] = (TC_PARTS[4][3][0], TC_CAP_Y + 0.35, 0)
for n in range(1, 5):
    js, us, c5, c6 = TC_PARTS[n]
    PARTS += [
        (f"J{10 + n}", TCSOCK, f"TC{n} PCC-SMP-K", js[:2], js[2], {"+": f"TP{n}", "-": f"TN{n}"}),
        # SOIC-8 pins 1-4 (GND, T-, T+, VCC) face the socket pins, T- toward "-"
        (f"U{10 + n}", SOIC8, "MAX31855KASA+", us[:2], us[2], {
            "1": "GND", "2": f"TN{n}", "3": f"TP{n}", "4": "3V3",
            "5": "SCK", "6": f"CS{n}", "7": "SO"}),
        (f"C{50 + n}", CD3, "10n", c5[:2], c5[2], {"1": f"TN{n}", "2": f"TP{n}"}),
        (f"C{60 + n}", CD3, "100n", c6[:2], c6[2], {"1": "3V3", "2": "GND"}),
    ]
# RS485 module socket, bus connectors and the 5 V supply (shared block)
# 4-pin bus connectors (12 V + RS485, series 2026-12-06): this board draws
# too much for the bus's 3 A, so it keeps its 12 V tabs and only passes
# pin 4 on from J6 to J7
BUS_POWER = "thru"
GND_PTC_POS = (83.312, 56.134, 90)   # F81: board GND -> bus GND (J6 / J7 pin 3)
PWR_LED_AT = (31.242, 21.844)     # power LED (optional fit), below D80
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
# shared series code: nets, footprints and the grid maze router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# Load current returns through J1's GND pin to the ULN2803A's GND pin (9).
# Route that pair first so it gets a direct trace and doesn't detour through
# the Pico's ground pins.
PAD_FIRST = {"GND": [("J1", "20"), ("U2", "9")]}
WID = {"V+": 1.0, "GND": 1.0}
for n in range(1, 9):
    WID[f"OUT{n}"] = 0.8

ROUTE_ORDER = []
for n in range(1, 9):
    ROUTE_ORDER += [f"IN{n}", f"SIG{n}"]
# thermocouple pairs first: short, symmetric and kept away from everything else
for n in range(1, 5):
    ROUTE_ORDER += [f"TP{n}", f"TN{n}"]
# Pico GND pin 18 sits where the SPI runs pass: tie it to pin 13 first or
# it ends up boxed in (the hand-solder SOIC pads move the SPI paths)
ROUTE_ORDER += ["GND@pico18"]
# SPI next: long runs from the Pico's top-left pins down to the converters
# chip selects before SCK/SO: on the rotated SOIC-8 the CS pin sits between them
# TC4's SO pin sits right under U4 (RS485): give it its own path before CS4
# and SCK take the two ways in, then join the other converters' SO pins
ROUTE_ORDER += ["CS1", "CS2", "CS3", "SO@tc4", "CS4", "SCK", "SO@rest"]
ROUTE_ORDER += RS485_LOCAL_NETS          # after the SPI lines: U4 sits right above TC4
ROUTE_ORDER += ["V+"]
for n in range(1, 9):
    ROUTE_ORDER += [f"OUT{n}", f"DRV{n}"]
# join the Pico's own GND pins right after the drive lines, before the analog
# nets take the remaining room: routed last, pin 18 ends up boxed in
ROUTE_ORDER += ["GND@pico"]
ROUTE_ORDER += RS485_LONG_NETS + ["3V3"]
ROUTE_ORDER += ["GND"]
assert set(ROUTE_ORDER) | {"SO"} >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)

PICO_GND = [("U1", str(p)) for p in (3, 8, 13, 18)]      # joined early; the rest join last
# the bus 12 V first: wide, along the right edge
WID["+12V_BUS"] = WID["GND_BUS"] = 1.5
ROUTE_ORDER = ["+12V_BUS", "GND_BUS", "PWRLED"] + [n for n in ROUTE_ORDER if n not in ("+12V_BUS", "GND_BUS", "PWRLED")]
for nn in ROUTE_ORDER:
    if nn == "GND@pico18":
        route_net("GND", only=[("U1", "13"), ("U1", "18")])
    elif nn == "GND@pico":
        route_net("GND", only=PICO_GND)
    elif nn == "SO@tc4":
        route_net("SO", only=[("U1", "1"), ("U14", "7")])
    elif nn == "SO@rest":
        route_net("SO", only=[("U1", "1"), ("U11", "7"), ("U12", "7"), ("U13", "7")])
    else:
        route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
# shared series code: stitching vias, outline, GND pours, silkscreen, save
SILK_FILE = "silk_tc4.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
