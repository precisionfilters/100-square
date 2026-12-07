"""level16: RV holding-tank levels for the 100-square series - 16
conductive probes in two standard PROBE banks, grouped in firmware into up
to 4 tanks, around a Raspberry Pi Pico (RP2040); reports over RS485 (Modbus
RTU) and USB. Replaces level8 (8 probes); it is the probe half of the
retired tank5 (archive/tank5/), on tank5's layout.

  - J1 PROBES 1-8 (standard PROBE bank, right edge) and J2 PROBES 9-16
    (standard PROBE bank, left edge). Pins 1/3 = common probe, driven at
    ~1 kHz from GP27 through 1k + 1u (only AC reaches the liquid; BAT46
    clamps on the 1k / 1u node keep a ground step off GP27); each
    probe: 100n DC block -> node biased to 1.65 V through 100k (RN1 / RN3)
    -> 10k (RN2 / RN4) -> 74HC4051 (U2 -> ADC0 GP26, U3 -> ADC2 GP28). Both
    switches share the select lines GP13-15. Tanks are groups of probes,
    set in firmware (default J1: tanks 1-2, J2: tanks 3-4).
  - No LEDs but the optional power LED: the Pico's own LED shows status;
    levels go to USB and Modbus.
  - RS485 (Modbus RTU) and 5 V supply: shared block ../lib/pico_rs485_block.py;
    12 V from pin 4 of the 4-pin bus connector.

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_level16.py
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.environ.get("PCB_OUT") or os.path.join(HERE, "level16.kicad_pcb")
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
DIP16 = ("Package_DIP", "DIP-16_W7.62mm")
DIP16S = ("Package_DIP", "DIP-16_W7.62mm_Socket")
SIP9 = ("Resistor_THT", "R_Array_SIP9")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
CP5 = ("Capacitor_THT", "CP_Radial_D5.0mm_P2.00mm")
DV = ("Diode_THT", "D_DO-35_SOD27_P2.54mm_Vertical_AnodeUp")       # BAT46: pad 1 = K
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")

# ---- Pico pin map -----------------------------------------------------------
# left column: analog switch select (GP13-GP15)
PICO_LEFT = {17: "MS0", 19: "MS1", 20: "MS2"}
# right column: RS485 (GP16-18), ADC0 (GP26, U2), common-probe drive (GP27),
# ADC2 (GP28, U3)
PICO_RIGHT = {21: "DE485", 22: "RX485", 24: "TX485", 31: "AIN1", 32: "COMD", 34: "AIN2"}
pico_nets = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
for p, nn in list(PICO_LEFT.items()) + list(PICO_RIGHT.items()):
    pico_nets[str(p)] = nn
pico_nets["36"] = "3V3"
pico_nets["39"] = "VSYS"

# ---- J1 PROBES 1-8: right edge, as level8 -----------------------------------
# rot 0, pin 1 at the top, GND row on the edge side. Probe n is pin 2n+3.
J1_X, J1_Y = 92.75, 25.05
j1 = {str(p): "GND" for p in range(2, 21, 2)}
j1["1"] = j1["3"] = "COM"
for n in range(1, 9):
    j1[str(2 * n + 3)] = f"PRB{n}"
ROW = {n: J1_Y + (n + 1) * 2.54 for n in range(1, 9)}

# 74HC4051 channel per probe (pin), as level8: Y4 Y6 Y7 Y5 Y3 Y0 Y1 Y2
MUX_PIN = {1: "1", 2: "2", 3: "4", 4: "5", 5: "12", 6: "13", 7: "14", 8: "15"}
# U2 lies on its side under RN2 (pins 9-16 toward RN2): its own order, so the
# 8 runs come straight down from RN2 without crossing (firmware: probe 1-8 ->
# Y5 Y3 Y7 Y0 Y1 Y6 Y2 Y4 on U2; level8's order on U3)
MUX_PIN_U2 = {1: "5", 2: "12", 3: "4", 4: "13", 5: "14", 6: "2", 7: "15", 8: "1"}


def mux_nets(z, first, mux_pin=MUX_PIN):
    nets = {"16": "3V3", "8": "GND", "7": "GND", "6": "GND", "3": z,
            "11": "MS0", "10": "MS1", "9": "MS2"}
    for n, pin in mux_pin.items():
        nets[pin] = f"PM{first + n - 1}"
    return nets


def rn_bias(first):             # 100k bussed: every probe node to VMID
    nets = {"1": "VMID"}
    for n in range(1, 9):
        nets[str(n + 1)] = f"PN{first + n - 1}"
    return nets


def rn_series(first):           # 10k isolated: probe node -> analog switch
    nets = {}
    for i in range(1, 9):
        nets[str(i)] = f"PM{first + i - 1}"
        nets[str(17 - i)] = f"PN{first + i - 1}"
    return nets


# ---- J2 PROBES 9-16: left edge (series standard spot, as io16's J1) --------
# rot 180, pin 1 at the bottom, GND row on the edge side. Probe 8+n is pin
# 2n+3, its row y = J2_Y - (n + 1) * 2.54 (probe 9 lowest).
J2_X, J2_Y = 6.9, 54.53
j2 = {str(p): "GND" for p in range(2, 21, 2)}
j2["1"] = j2["3"] = "COM"
for n in range(1, 9):
    j2[str(2 * n + 3)] = f"PRB{8 + n}"
ROW2 = {n: J2_Y - (n + 1) * 2.54 for n in range(1, 9)}

PARTS = [
    ("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets),
    # 12 V input: pin 4 of the bus connectors J6 / J7 (BUS_POWER, below)
    # -> F80 PTC -> D80 1N5822: ../lib/pico_rs485_block.py
    ("J1", IDC20, "PROBES 1-8", (J1_X, J1_Y), 0, j1),
    ("RN1", SIP9, "100k x8 bussed", (75.0, ROW[1] - 2.794), 270, rn_bias(1)),
    ("RN2", DIP16, "10k x8 isolated", (63.0, ROW[1] - 0.254), 0, rn_series(1)),
    # U2 lies on its side under RN2, in the space the RS485 module left (it
    # moved to the bottom middle, RS485_AT below): the 8 PM runs stay short,
    # with room above U2 for C4
    ("U2", DIP16S, "74HC4051", (61.22, 62.484), 90, mux_nets("AIN1", 1, MUX_PIN_U2)),
    # U2's decoupling right at its pin 16 (3V3), left of the PM runs
    ("C4", CD3, "100n", (60.4, 52.3), 90, {"1": "3V3", "2": "GND"}),
    # the RS485 module's 3V3 (U4 pin 8), beside it
    ("C2", CD3, "100n", (46.5, 72.6), 0, {"1": "3V3", "2": "GND"}),
    # 1.65 V mid-supply bias for the probe nodes (level8's 47u, see its note on
    # VMID ripple: 16 probes load it twice as hard, so 100u here)
    ("R1", RV, "10k", (64.0, 20.0), 0, {"1": "3V3", "2": "VMID"}),
    ("R2", RV, "10k", (64.0, 24.0), 0, {"1": "VMID", "2": "GND"}),
    ("C1", CP5, "100u", (69.5, 21.5), 0, {"1": "VMID", "2": "GND"}),
    # common-probe drive: GP27 -> 1k -> 1u -> pins 1/3 of J1 and J2
    ("R3", RV, "1k", (77.0, 16.5), 0, {"1": "COMD", "2": "COMC"}),
    ("C3", CD3, "1u", (82.5, 16.5), 0, {"1": "COMC", "2": "COM"}),
    # BAT46 clamps on COMC to 3V3 and GND: with 12 V reversed while a tank's
    # liquid touches grounded metal, the board's GND steps 14.6 V and C3
    # passes the step to COMC. The clamps take it (a 14.6 uC pulse), so R3
    # feeds GP27 from a node held within about 1 V of the rails (0.4 V
    # below about 10 mA).
    ("D1", DV, "BAT46", (81.5, 20.5), 0, {"1": "3V3", "2": "COMC"}),
    ("D2", DV, "BAT46", (81.5, 24.0), 0, {"1": "COMC", "2": "GND"}),
    ("J2", IDC20, "PROBES 9-16", (J2_X, J2_Y), 180, j2),
    ("RN3", SIP9, "100k x8 bussed", (24.65, ROW2[1] + 2.54), 90, rn_bias(9)),
    ("RN4", DIP16, "10k x8 isolated", (24.0, 57.0), 0, rn_series(9)),
    ("U3", DIP16S, "74HC4051", (11.5, 66.0), 0, mux_nets("AIN2", 9)),
    ("C5", CD3, "100n", (16.5, 62.5), 180, {"1": "3V3", "2": "GND"}),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]
# J1's DC-block caps in two staggered columns between J1 and RN1 (level8)
for n in range(1, 9):
    x0 = 78.3 if n % 2 else 82.6
    PARTS.append((f"C{20 + n}", CD3, "100n", (x0, ROW[n]), 0, {"1": f"PN{n}", "2": f"PRB{n}"}))
# J2's, mirrored: pin 1 (node) toward RN3, pin 2 (probe) toward J2
for n in range(1, 9):
    x0 = 21.35 if n % 2 else 17.05
    PARTS.append((f"C{30 + n}", CD3, "100n", (x0, ROW2[n]), 180, {"1": f"PN{8 + n}", "2": f"PRB{8 + n}"}))

# RS485 module socket, bus connectors and the 5 V supply (shared block). The
# module sits in the bottom middle, below the Pico, not at the series spot
# beside J6 / J7: that leaves the right side to the J1 bank's parts and U2.
RS485_AT = (42.0, 76.0)
PSU_SILK = {"100n": (83.4, 12.8)}     # beside C82: R3 sits under the default spot
# 12 V from pin 4 of the 4-pin bus connector; F80 (MF-R025: 0.16 A hold at
# 60 C, 1.6 x the 0.1 A maximum) and D80 below the RS485 module, beside J7
# (level8's positions).
BUS_POWER = True
BUS_PTC = "MF-R025"
BUS_MAX = "0.1"            # A from 12 V, printed on the back
BUS_POWER_POS = {"F80": (78.972, 92.0, 90), "D80": (85.272, 92.0, 90)}
PWR_LED_AT = (70.0, 88.0)      # power LED (optional fit), left of F80
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

PAD_FIRST = {}
WID = {"+12V_BUS": 1.5, "+12V_IN": 0.8, "V+": 0.8, "GND": 1.0, "+5V": 0.8}

ROUTE_ORDER = []
for n in range(1, 17):
    ROUTE_ORDER += [f"PRB{n}", f"PN{n}"]
ROUTE_ORDER += [f"PM{n}" for n in range(1, 9)]       # RN2 -> U2: the tightest runs
ROUTE_ORDER += ["GND@c4"]                            # C4 (U2 pin 16) to the Pico's pin 23, before it is boxed in
ROUTE_ORDER += ["DE485", "RX485", "TX485"]           # then the Pico -> RS485 module gap
ROUTE_ORDER += ["COM", "COMC", "COMD", "VMID"]
ROUTE_ORDER += ["AIN1"]                              # U2 -> GP26 before U2's ground track to C4 walls it in
ROUTE_ORDER += ["3V3@mux", "GND@mux", "GND@pico"]     # pin 18 before MS0-2 wall it in
ROUTE_ORDER += ["MS0", "MS1", "MS2"]
ROUTE_ORDER += [f"PM{n}" for n in range(1, 9)] + ["AIN1"]
ROUTE_ORDER += ["AIN2"] + [f"PM{n}" for n in range(16, 8, -1)]
ROUTE_ORDER += RS485_LOCAL_NETS + RS485_LONG_NETS
ROUTE_ORDER += ["+5V", "V+", "3V3", "GND"]
ROUTE_ORDER = list(dict.fromkeys(ROUTE_ORDER))
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)

for nn in ROUTE_ORDER:
    if nn == "GND@pico":
        route_net("GND", only=[("U1", "13"), ("U1", "18")])
    elif nn == "3V3@mux":
        route_net("3V3", only=[("U1", "36"), ("C4", "1"), ("U2", "16")])
    elif nn == "GND@c4":
        route_net("GND", only=[("C4", "2"), ("U1", "23")])
    elif nn == "GND@mux":
        # U2's ground pins to its decoupling cap C4 (at pin 16, the far corner
        # of the turned DIP): the cap's return to U2 is a track, not the pour
        route_net("GND", only=[("U2", "8"), ("U2", "7"), ("U2", "6"), ("C4", "2")])
    else:
        route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
# no stitching vias through the silk notes: top-right notes, back notes, back RS485 notes
STITCH_KEEPOUT = [(74.0, 1.6, 92.0, 7.6), (3.5, 8.4, 32.5, 22.0), (28.0, 84.0, 68.0, 91.0)]
SILK_FILE = "silk_level16.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
