"""level8: 8-channel conductive-probe tank level board for the rv_level_pcb
series, built around a Raspberry Pi Pico (RP2040).

  - J1 PROBES (standard PROBE bank, right edge): pins 1/3 = common probe,
    pins 5-19 = level probes 1-8, even pins GND
  - common probe driven with a ~1 kHz square wave from GP27 through 1k + 1u,
    so only AC reaches the liquid
  - each probe: 100n DC block -> node biased to 1.65 V through 100k (RN1) ->
    10k (RN2) -> 74HC4051 -> Pico ADC0 (GP26).  The firmware samples both
    halves of the drive wave; the difference is the probe's signal.
  - no per-channel LEDs (removed 2026-12-06): wet / slosh / fault read over
    Modbus / USB; GP2-GP9 are free. D90 power LED: optional
  - 12 V on pin 4 of the 4-pin bus connectors (F80 PTC -> D80), no tabs
  - RS485 (Modbus RTU) and 5 V supply: shared block ../lib/pico_rs485_block.py

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\Programs\KiCad\10.0\bin\python.exe" build_level8.py
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "level8.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")

W, H = 99.5, 99.5
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

PICO = ("Module", "RaspberryPi_Pico_Common_THT")
IDC20 = ("Connector_IDC", "IDC-Header_2x10_P2.54mm_Vertical")   # 2x10 box header
DIP16 = ("Package_DIP", "DIP-16_W7.62mm")
DIP16S = ("Package_DIP", "DIP-16_W7.62mm_Socket")
SIP9 = ("Resistor_THT", "R_Array_SIP9")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
LED3 = ("LED_THT", "LED_D3.0mm")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")
TB2 = ("TerminalBlock_Phoenix", "TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal")

# ---- Pico pin map -----------------------------------------------------------
# left column: analog switch select (GP13-GP15); GP2-GP9 free (were the LEDs)
PICO_LEFT = {17: "MS0", 19: "MS1", 20: "MS2"}
# right column: RS485 (GP16-18), ADC0 (GP26), common-probe drive (GP27)
PICO_RIGHT = {21: "DE485", 22: "RX485", 24: "TX485", 31: "AIN", 32: "COMD"}
pico_nets = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
for p, nn in list(PICO_LEFT.items()) + list(PICO_RIGHT.items()):
    pico_nets[str(p)] = nn
pico_nets["36"] = "3V3"
pico_nets["39"] = "VSYS"

# J1 PROBES: rot 0 at the standard right-edge spot, pin 1 at the top, GND row
# on the edge side.  Probe n is pin 2n+3; its row is y = J1_Y + (n + 1) * 2.54.
J1_X, J1_Y = 92.75, 25.05
j1 = {str(p): "GND" for p in range(2, 21, 2)}
j1["1"] = j1["3"] = "COM"
for n in range(1, 9):
    j1[str(2 * n + 3)] = f"PRB{n}"
ROW = {n: J1_Y + (n + 1) * 2.54 for n in range(1, 9)}

# 74HC4051: Z -> ADC0; enable and VEE to GND.  Probe -> pin, chosen so the
# lines from RN2 arrive without crossing: probes 5-8 on the near (right)
# column, probes 1-4 round to the far column.  Channel Yn per probe:
#   P1 Y4, P2 Y6, P3 Y7, P4 Y5, P5 Y3, P6 Y0, P7 Y1, P8 Y2  (firmware table)
MUX_PIN = {1: "1", 2: "2", 3: "4", 4: "5", 5: "12", 6: "13", 7: "14", 8: "15"}
mux = {"16": "3V3", "8": "GND", "7": "GND", "6": "GND", "3": "AIN",
       "11": "MS0", "10": "MS1", "9": "MS2"}
for n, pin in MUX_PIN.items():
    mux[pin] = f"PM{n}"

rn1 = {"1": "VMID"}                         # 100k bussed: bias every probe node to 1.65 V
for n in range(1, 9):
    rn1[str(n + 1)] = f"PN{n}"
rn2 = {}                                    # 10k isolated: probe node -> analog switch
for i in range(1, 9):
    rn2[str(i)] = f"PM{i}"
    rn2[str(17 - i)] = f"PN{i}"

PARTS = [
    ("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets),
    # 12 V input (J5 +12V, J50 GND tabs, D80 reverse-polarity diode): ../lib/pico_rs485_block.py
    ("J1", IDC20, "PROBES", (J1_X, J1_Y), 0, j1),
    ("RN1", SIP9, "100k x8 bussed", (75.0, ROW[1] - 2.54), 270, rn1),
    ("RN2", DIP16, "10k x8 isolated", (63.0, ROW[1]), 0, rn2),
    ("U2", DIP16S, "74HC4051", (40.0, 57.0), 0, mux),
    ("C2", CD3, "100n", (51.0, 57.0), 0, {"1": "3V3", "2": "GND"}),
    # 1.65 V mid-supply bias for the probe nodes
    ("R1", RV, "10k", (64.0, 20.0), 0, {"1": "3V3", "2": "VMID"}),
    ("R2", RV, "10k", (64.0, 24.5), 0, {"1": "VMID", "2": "GND"}),
    # 47u (was 1u): the probes' 100k / 100n loads pump VMID at the drive
    # frequency; 10k||10k with 1u let it ripple 300-600 counts with eight wet
    # probes at 100-200 Hz, enough to read dry probes as wet. 47u: under 15.
    ("C1", ("Capacitor_THT", "CP_Radial_D5.0mm_P2.00mm"), "47u", (70.0, 22.0), 0, {"1": "VMID", "2": "GND"}),
    # common-probe drive: GP27 -> 1k -> 1u -> J1 pins 1/3
    # above the probe block: clear of J1's pull room (the top end of the
    # shroud) and of the 5 V supply group on their left
    ("R3", RV, "1k", (77.0, 16.5), 0, {"1": "COMD", "2": "COMC"}),
    ("C3", CD3, "1u", (82.5, 16.5), 0, {"1": "COMC", "2": "COM"}),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]
# probe DC-block caps in two staggered columns between J1 and RN1.  Each cap
# sits on its probe's row, so PN runs straight left to RN1 and PRB straight
# right to J1, between the other column's caps.  The columns are 4.3 mm apart
# (rows alternate, so the courtyards interleave): the right one stays 1.3 mm
# clear of J1's grip room (1.5 mm beside the shroud).
for n in range(1, 9):
    x0 = 78.3 if n % 2 else 82.6
    PARTS.append((f"C{10 + n}", CD3, "100n", (x0, ROW[n]), 0, {"1": f"PN{n}", "2": f"PRB{n}"}))

# RS485 module socket, bus connectors and the 5 V supply (shared block)
PSU_SILK = {"100n": (83.4, 12.8)}     # beside C82: R3 sits under the default spot
# 4-pin bus connectors (12 V + RS485, series 2026-12-06): 12 V from pin 4
# through F80 (PTC) and D80; no 12 V tabs
BUS_POWER = True
BUS_PTC = "MF-R025"
BUS_MAX = "0.1"            # A from 12 V, printed on the back
BUS_POWER_POS = {"F80": (78.972, 92.0, 90), "D80": (85.272, 92.0, 90)}   # bottom right, by J7
PWR_LED_AT = (70.0, 88.0)        # power LED (optional fit), left of F80
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
# shared series code: nets, footprints and the grid maze router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

PAD_FIRST = {}
WID = {"V+": 1.0, "GND": 1.0, "+5V": 0.8}

ROUTE_ORDER = []
for n in range(1, 9):
    ROUTE_ORDER += [f"PRB{n}", f"PN{n}"]
ROUTE_ORDER += ["COM", "COMC", "COMD", "VMID"]
# the 74HC4051's left column (Z, Y6, Y7 between Y4 and Y5) faces away from
# RN2: route its inner pins first so the outer ones don't wall them in
ROUTE_ORDER += ["3V3@mux", "GND@mux"]       # its supply first, before its signals surround it
ROUTE_ORDER += ["MS0", "MS1", "MS2"]
ROUTE_ORDER += ["AIN", "PM8", "PM7", "PM6", "PM5", "PM4", "PM3", "PM2", "PM1"]
ROUTE_ORDER += RS485_LOCAL_NETS + RS485_LONG_NETS
ROUTE_ORDER += ["V+", "3V3", "GND"]
ROUTE_ORDER = list(dict.fromkeys(ROUTE_ORDER))
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)

PICO_GND = [("U1", str(p)) for p in (3, 8, 13, 18, 23, 28, 33, 38)]
# the bus 12 V first: wide, along the right edge
WID["+12V_BUS"] = 1.5
ROUTE_ORDER = ["+12V_BUS", "PWRLED"] + [n for n in ROUTE_ORDER if n not in ("+12V_BUS", "PWRLED")]
for nn in ROUTE_ORDER:
    if nn == "GND@pico":
        route_net("GND", only=PICO_GND)
    elif nn == "3V3@mux":
        route_net("3V3", only=[("U1", "36"), ("U2", "16"), ("C2", "1")])
    elif nn == "GND@mux":
        route_net("GND", only=[("U1", "18"), ("U2", "8"), ("U2", "7"), ("U2", "6"), ("C2", "2")])
    else:
        route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
# shared series code: stitching vias, outline, GND pours, silkscreen, save
SILK_FILE = "silk_level8.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
