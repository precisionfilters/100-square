"""tank5: RV tank monitor for the 100-square series - three holding tanks
(grey / black) on conductive probes and two fresh-water tanks on pressure
sensors, around a Raspberry Pi Pico (RP2040). Replaces an RV's old tank
panel; reports over RS485 (Modbus RTU) and USB.

  - J1 PROBES 1-8 (standard PROBE bank, right edge) and J2 PROBES 9-16
    (standard PROBE bank, left edge): level8's circuit twice over. Pins 1/3
    = common probe, driven at ~1 kHz from GP27 through 1k + 1u (only AC
    reaches the liquid); each probe: 100n DC block -> node biased to 1.65 V
    through 100k (RN1 / RN3) -> 10k (RN2 / RN4) -> 74HC4051 (U2 -> ADC0
    GP26, U3 -> ADC2 GP28). Both switches share the select lines GP13-15.
    Tanks are groups of probes, set in firmware (e.g. J1: tanks 1-2, J2:
    tank 3).
  - J3 / J4 SENSOR 1 / 2 (JST XH 3-pin: 5 V, signal, GND): 0.5-4.5 V
    pressure sensors on the fresh tanks' bottom fittings. J8 AUX: the same,
    with a pull-up footprint (R32, not fitted) for a resistive sender.
    Each signal is divided by 3 (20k over 10k, R41-R48) into U6, an MCP3424
    (4-channel 18-bit I2C ADC, I2C0 GP20/GP21); its 4th channel reads the
    sensor supply (S5V) the same way, so ratiometric sensors cancel the
    supply. F1 (PTC, 0.1 A) feeds the sensors from +5V, so a shorted
    sensor cable can't pull the board down.
  - U7 SCL3300 inclinometer (SPI0 GP2-5): the RV's pitch and roll, for
    correcting a flat tank's single-point pressure reading.
  - J9 PUMP (JST XH 2-pin): 12 V while the water pump runs (47k + 3V3 Zener
    -> GP22), so the firmware can ignore readings taken on the pump's suction.
  - No LEDs: the Pico's own LED shows status; levels go to USB and Modbus.
  - RS485 (Modbus RTU) and 5 V supply: shared block ../lib/pico_rs485_block.py

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_tank5.py
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "tank5.kicad_pcb")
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
CD5 = ("Capacitor_THT", "C_Disc_D5.0mm_W2.5mm_P5.00mm")       # PTC fuse F1 (5.1 mm leads)
CP5 = ("Capacitor_THT", "CP_Radial_D5.0mm_P2.00mm")
ZV = ("Diode_THT", "D_DO-35_SOD27_P2.54mm_Vertical_AnodeUp")
JST2 = ("Connector_JST", "JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical")
JST3 = ("Connector_JST", "JST_XH_B3B-XH-A_1x03_P2.50mm_Vertical")
SOIC14 = (RVS, "SOIC-14_3.9x8.7mm_P1.27mm_HandSolder")
SCL = (RVS, "Murata_SCL3300_DFL-12_8.6x7.6mm_P1.0mm_HandSolder")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")

# ---- Pico pin map -----------------------------------------------------------
# left column: SPI0 to the SCL3300 (GP2 SCK, GP3 MOSI, GP4 MISO, GP5 CS),
# analog switch select (GP13-GP15)
PICO_LEFT = {4: "SCK", 5: "MOSI", 6: "MISO", 7: "CSB", 17: "MS0", 19: "MS1", 20: "MS2"}
# right column: RS485 (GP16-18), I2C0 to the MCP3424 (GP20 SDA, GP21 SCL),
# pump input (GP22), ADC0 (GP26, U2), common-probe drive (GP27), ADC2 (GP28, U3)
PICO_RIGHT = {21: "DE485", 22: "RX485", 24: "TX485", 26: "SDA", 27: "SCL",
              29: "PUMP", 31: "AIN1", 32: "COMD", 34: "AIN2"}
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

# ---- pressure sensors, AUX, pump: bottom edge --------------------------------
SENS_Y = 93.0                                   # XH pin row
SENS_X = {"J3": 20.0, "J4": 34.0, "J8": 48.0}   # pin 1 of each: 14 mm apart, 3 mm finger room
PUMP_X = 62.0

PARTS = [
    ("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets),
    # 12 V input: pin 4 of the bus connectors J6 / J7 (BUS_POWER, below)
    # -> F80 PTC -> D80 1N5822: ../lib/pico_rs485_block.py
    ("J1", IDC20, "PROBES 1-8", (J1_X, J1_Y), 0, j1),
    ("RN1", SIP9, "100k x8 bussed", (75.0, ROW[1] - 5.334), 270, rn_bias(1)),
    ("RN2", DIP16, "10k x8 isolated", (63.0, ROW[1] - 2.794), 0, rn_series(1)),
    # U2 lies on its side under RN1 / RN2 (RN1 / RN2 one row up from level8 to
    # make room), between the Pico and the RS485 module: the 8 PM runs stay
    # short and the bottom centre is free for the pressure front end
    ("U2", DIP16S, "74HC4051", (61.22, 56.134), 90, mux_nets("AIN1", 1, MUX_PIN_U2)),
    ("C2", CD3, "100n", (84.0, 51.0), 270, {"1": "3V3", "2": "GND"}),
    # 1.65 V mid-supply bias for the probe nodes (level8's 47u, see its note on
    # VMID ripple: 16 probes load it twice as hard, so 100u here)
    ("R1", RV, "10k", (64.0, 20.0), 0, {"1": "3V3", "2": "VMID"}),
    ("R2", RV, "10k", (64.0, 24.0), 0, {"1": "VMID", "2": "GND"}),
    ("C1", CP5, "100u", (69.5, 21.5), 0, {"1": "VMID", "2": "GND"}),
    # common-probe drive: GP27 -> 1k -> 1u -> pins 1/3 of J1 and J2
    ("R3", RV, "1k", (77.0, 16.5), 0, {"1": "COMD", "2": "COMC"}),
    ("C3", CD3, "1u", (82.5, 16.5), 0, {"1": "COMC", "2": "COM"}),
    ("J2", IDC20, "PROBES 9-16", (J2_X, J2_Y), 180, j2),
    ("RN3", SIP9, "100k x8 bussed", (24.65, ROW2[1] + 2.54), 90, rn_bias(9)),
    ("RN4", DIP16, "10k x8 isolated", (24.0, 57.0), 0, rn_series(9)),
    ("U3", DIP16S, "74HC4051", (11.5, 66.0), 0, mux_nets("AIN2", 9)),
    ("C5", CD3, "100n", (16.5, 62.5), 180, {"1": "3V3", "2": "GND"}),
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
    ("C12", CD3, "100n", (74.5, 85.0), 0, {"1": "PUMP", "2": "GND"}),
    # SCL3300 inclinometer, top left below the 12 V tabs: 3.3 V, SPI0; 100n
    # on A_EXTC (2) and VDD (4) left of it, D_EXTC (10) and DVIO (9) right
    ("U7", SCL, "SCL3300-D01", (24.5, 25.0), 0,
     {"1": "GND", "2": "AEXTC", "3": "GND", "4": "3V3", "5": "CSB", "6": "MISO",
      "7": "MOSI", "8": "SCK", "9": "3V3", "10": "DEXTC", "11": "GND", "12": "GND"}),
    ("C13", CD3, "100n", (17.5, 21.5), 270, {"1": "AEXTC", "2": "GND"}),
    ("C14", CD3, "100n", (14.7, 23.5), 270, {"1": "3V3", "2": "GND"}),
    ("C15", CD3, "100n", (31.8, 22.0), 270, {"1": "DEXTC", "2": "GND"}),
    ("C16", CD3, "100n", (34.6, 23.5), 270, {"1": "3V3", "2": "GND"}),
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
# J1's DC-block caps in two staggered columns between J1 and RN1 (level8)
for n in range(1, 9):
    x0 = 78.3 if n % 2 else 82.6
    PARTS.append((f"C{20 + n}", CD3, "100n", (x0, ROW[n]), 0, {"1": f"PN{n}", "2": f"PRB{n}"}))
# J2's, mirrored: pin 1 (node) toward RN3, pin 2 (probe) toward J2
for n in range(1, 9):
    x0 = 21.35 if n % 2 else 17.05
    PARTS.append((f"C{30 + n}", CD3, "100n", (x0, ROW2[n]), 180, {"1": f"PN{8 + n}", "2": f"PRB{8 + n}"}))

# RS485 module socket, bus connectors and the 5 V supply (shared block)
PSU_SILK = {"100n": (83.4, 12.8)}     # beside C82: R3 sits under the default spot
# trial of the bus-powered connector (2026-12-06): 12 V + RS485 on one 4-pin
# JST-XH, daisy-chained; no 12 V tabs. F80 (PTC, 1.5 x the 0.15 A maximum,
# rounded up) and D80 stand below the RS485 module, beside J7.
BUS_POWER = True
BUS_PTC = "MF-R040"
BUS_MAX = "0.15"            # A from 12 V, printed on the back
BUS_POWER_POS = {"F80": (80.1, 92.7, 90), "D80": (85.6, 92.7, 90)}
PWR_LED_AT = (73.66, 89.408)      # power LED (optional fit), left of F80
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

PAD_FIRST = {}
WID = {"+12V_BUS": 1.5, "+12V_IN": 0.8, "V+": 0.8, "GND": 1.0, "+5V": 0.8}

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
    boxed in by signal pins need no route of their own, and nothing signal
    runs under the body (the SCL3300 asks for ground under it)."""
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
ground_spine("U7", ("1", "3", "11", "12"), (-1.5,))
ground_spine("U6", ("2", "4", "5", "9", "10", "12", "14"), (-1.905, 1.905))

# the bottom-edge sensor front end and the SCL3300 first: short, local nets
# that the long mux / select runs would otherwise wander through
ROUTE_ORDER = ["AD2", "AD4", "AD1", "AD3", "SIG1", "SIG2", "SIG3", "S5V", "SDA", "SCL"]
ROUTE_ORDER += ["3V3@u7", "AEXTC", "DEXTC", "CSB", "MISO", "MOSI", "SCK"]
for n in range(1, 17):
    ROUTE_ORDER += [f"PRB{n}", f"PN{n}"]
ROUTE_ORDER += [f"PM{n}" for n in range(1, 9)]       # RN2 -> U2: the tightest runs
ROUTE_ORDER += ["DE485", "RX485", "TX485"]           # then the Pico -> RS485 module gap
ROUTE_ORDER += ["COM", "COMC", "COMD", "VMID"]
ROUTE_ORDER += ["3V3@mux", "GND@mux", "GND@pico"]     # pin 18 before MS0-2 wall it in
ROUTE_ORDER += ["MS0", "MS1", "MS2"]
ROUTE_ORDER += [f"PM{n}" for n in range(1, 9)] + ["AIN1"]
ROUTE_ORDER += ["AIN2"] + [f"PM{n}" for n in range(16, 8, -1)]
ROUTE_ORDER += RS485_LOCAL_NETS + RS485_LONG_NETS
ROUTE_ORDER += ["PUMP_IN", "PUMP"]
ROUTE_ORDER += ["+5V", "V+", "3V3", "GND"]
ROUTE_ORDER = list(dict.fromkeys(ROUTE_ORDER))
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)

for nn in ROUTE_ORDER:
    if nn == "3V3@u7":
        route_net("3V3", only=[("U7", "4"), ("U7", "9"), ("C14", "1"), ("C16", "1")])
    elif nn == "GND@pico":
        route_net("GND", only=[("U1", "13"), ("U1", "18")])
    elif nn == "3V3@mux":
        route_net("3V3", only=[("U1", "36"), ("U2", "16"), ("C2", "1")])
    elif nn == "GND@mux":
        route_net("GND", only=[("U2", "8"), ("U2", "7"), ("U2", "6"), ("C2", "2")])
    else:
        route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
SILK_FILE = "silk_tank5.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
