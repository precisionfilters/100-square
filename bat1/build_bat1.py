"""BAT1: battery monitor for one 12 V LiFePO4 battery (one shunt), built around
a Raspberry Pi Pico (RP2040).

  - J2 SHUNT (JST-XH 3): 1 = shunt battery side, 2 = shunt load side (Kelvin
    sense pair from a 200 A / 75 mV shunt in the battery negative), 3 =
    battery + sense
  - shunt voltage: 10k + 10k + 100n filter -> U3 MCP3421 (18-bit delta-sigma,
    PGA x8 = +/-256 mV, I2C0 on GP20/GP21) -> current, amp-hours, SoC
  - battery voltage: 47k / 10k divider + 100n -> Pico ADC0 (GP26), 0-18.8 V
  - J3, J4 NTC1, NTC2 (JST-XH 2): 10k NTC to GND, 10k pull-up + 100n ->
    Pico ADC1, ADC2 (GP27, GP28)
  - J1 OUT-SINK bank (alarms / disconnect contactor via relay4): U2 ULN2803A
    from GP15..GP8 (no per-output LEDs since 2026-12-06: the alarm states
    read over Modbus / USB, and relay4 shows its relays)
  - D90 power LED: optional, not fitted by default (4.4 mA from the battery)
  - 4-pin bus connectors, pin 4 passed through (this board keeps its tabs)
  - RS485 (Modbus RTU) and 5 V supply: shared block ../lib/pico_rs485_block.py,
    U5 = R-78E5.0-0.5 switcher so the board's own draw stays low

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_bat1.py
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "bat1.kicad_pcb")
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
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
LED3 = ("LED_THT", "LED_D3.0mm")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")
TB2 = ("TerminalBlock_Phoenix", "TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal")
SOT236 = ("Package_TO_SOT_SMD", "SOT-23-6_Handsoldering")
JST2 = ("Connector_JST", "JST_XH_B2B-XH-A_1x02_P2.50mm_Vertical")
JST3B = ("Connector_JST", "JST_XH_B3B-XH-A_1x03_P2.50mm_Vertical")

# ---- Pico pin map -----------------------------------------------------------
PICO_OUT = {1: 20, 2: 19, 3: 17, 4: 16, 5: 15, 6: 14, 7: 12, 8: 11}     # GP15..GP8 (as IO16)
pico_nets = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
for n, p in PICO_OUT.items():
    pico_nets[str(p)] = f"DRV{n}"
pico_nets.update({
    "21": "DE485", "22": "RX485", "24": "TX485",     # GP16, GP17, GP18
    "26": "SDA", "27": "SCL",                        # GP20, GP21 = I2C0
    "31": "VBATD", "32": "NTC1", "34": "NTC2",       # GP26-28 = ADC0-2
    "36": "3V3", "39": "VSYS",
})

# ULN2803A rotated 180, as on IO16: channel n input pin 9-n... (see io16) -
# here channel c = input pin c, output pin 19-c on the same row.
uln = {"9": "GND", "10": "V+"}
for n in range(1, 9):
    uln[str(n)] = f"DRV{n}"
    uln[str(19 - n)] = f"OUT{n}"


def bank(first_two, chans):
    pins = {str(p): "GND" for p in range(2, 21, 2)}
    if first_two:
        pins["1"] = pins["3"] = first_two
    for k in range(8):
        pins[str(5 + 2 * k)] = chans[k] if k < len(chans) else None
    return {p: nn for p, nn in pins.items() if nn}


J1_Y0 = 15.2                     # OUT1-8 LED rows (5.08 mm pitch), as IO16
j1 = bank("V+", [f"OUT{n}" for n in range(1, 9)])
JX = 95.5                        # right-edge JST connectors, pin 1 at the top (rot 270)
J2_Y, J3_Y, J4_Y = 15.0, 32.5, 47.5   # pin 1 of each (J6 RS485 below at 63.0)
RCOL = 83.5                      # resistor column next to them, 1.4 mm clear of the finger room

PARTS = [
    ("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets),
    # 12 V input (J5 +12V, J50 GND tabs, D80 reverse-polarity diode): ../lib/pico_rs485_block.py
    ("J1", IDC20, "OUT1-8", (6.9, 54.53), 180, j1),
    ("U2", DIP18, "ULN2803A", (33.5, 52.0), 180, uln),
    # Right edge: J2, J3, J4 spaced evenly between the corner standoff and the
    # RS485 bus connector J6 (courtyards 6.5-7 mm apart), each with 3 mm of
    # finger room all round; their parts sit 1.5 mm+ clear of that room.
    # shunt input: Kelvin pair + battery + sense
    ("J2", JST3B, "SHUNT", (JX, J2_Y), 270, {"1": "SHB", "2": "SHS", "3": "VBATS"}),
    ("R11", RV, "10k", (RCOL, 15.5), 0, {"1": "AINP", "2": "SHB"}),
    ("R12", RV, "10k", (RCOL, 20.5), 0, {"1": "AINN", "2": "SHS"}),
    ("C11", CD3, "100n", (79.3, 19.75), 90, {"1": "AINN", "2": "AINP"}),
    # MCP3421, rotated so both inputs face the connector and I2C faces the Pico;
    # 2 mm below the 5 V supply group
    ("U3", SOT236, "MCP3421", (74.8, 19.75), 270,
     {"1": "AINP", "2": "GND", "3": "SCL", "4": "SDA", "5": "3V3", "6": "AINN"}),
    ("C14", CD3, "100n", (72.5, 25.0), 0, {"1": "3V3", "2": "GND"}),
    # I2C pull-ups beside the Pico, clear of the 5 V supply group
    ("R13", RV, "10k", (63.0, 21.0), 0, {"1": "3V3", "2": "SDA"}),
    ("R14", RV, "10k", (63.0, 26.0), 0, {"1": "3V3", "2": "SCL"}),
    # battery voltage divider 47k / 10k -> ADC0 (0-18.8 V full scale)
    ("R15", RV, "47k", (RCOL, 26.5), 0, {"1": "VBATD", "2": "VBATS"}),
    ("R16", RV, "10k", (76.5, 30.0), 0, {"1": "GND", "2": "VBATD"}),
    ("C15", CD3, "100n", (69.5, 30.0), 0, {"1": "VBATD", "2": "GND"}),
    # NTC thermistors: 10k pull-up to 3V3, NTC to GND, 100n
    ("J3", JST2, "NTC1", (JX, J3_Y), 270, {"1": "NTC1", "2": "GND"}),
    ("R17", RV, "10k", (RCOL, J3_Y + 2.5), 0, {"1": "NTC1", "2": "3V3"}),
    ("C16", CD3, "100n", (76.5, J3_Y + 3.5), 0, {"1": "NTC1", "2": "GND"}),
    ("J4", JST2, "NTC2", (JX, J4_Y), 270, {"1": "NTC2", "2": "GND"}),
    ("R18", RV, "10k", (RCOL, J4_Y + 1.5), 0, {"1": "NTC2", "2": "3V3"}),
    ("C17", CD3, "100n", (76.5, J4_Y + 1.5), 0, {"1": "NTC2", "2": "GND"}),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]
OUT_ROW = {n: J1_Y0 + 5.08 * ((9 - n) + 1) for n in range(1, 9)}   # OUT1 at the bottom

# RS485 module socket, bus connectors and the 5 V supply (shared block)
# 4-pin bus connectors (12 V + RS485, series 2026-12-06): this board draws
# too much for the bus's 3 A, so it keeps its 12 V tabs and only passes
# pin 4 on from J6 to J7
BUS_POWER = "thru"
GND_PTC_POS = (81.788, 87.884, 0)   # F81: board GND -> bus GND (J6 / J7 pin 3)
PWR_LED_AT = (31.242, 21.844)     # power LED: optional, not fitted by default on bat1 (4.4 mA)
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
# shared series code: nets, footprints and the grid maze router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# Output load current returns through J1's GND pin to the ULN2803A's GND pin.
PAD_FIRST = {"GND": [("J1", "20"), ("U2", "9")]}
WID = {"V+": 1.0, "GND": 1.0}
for n in range(1, 9):
    WID[f"OUT{n}"] = 0.8

ROUTE_ORDER = []
# the analog front end first: short, symmetric, away from everything else
ROUTE_ORDER += ["SHB", "SHS", "AINP", "AINN", "VBATS", "VBATD", "NTC1", "NTC2", "SDA", "SCL"]
ROUTE_ORDER += RS485_LOCAL_NETS
ROUTE_ORDER += ["V+"]
for n in range(1, 9):
    ROUTE_ORDER += [f"OUT{n}", f"DRV{n}"]
ROUTE_ORDER += RS485_LONG_NETS + ["GND@pico", "3V3", "GND"]
ROUTE_ORDER = list(dict.fromkeys(ROUTE_ORDER))
assert set(ROUTE_ORDER) | {"GND@pico"} >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)

PICO_GND = [("U1", str(p)) for p in (3, 8, 13, 18, 23, 28, 33, 38)]
# the bus 12 V first: wide, along the right edge
WID["+12V_BUS"] = WID["GND_BUS"] = 1.5
ROUTE_ORDER = ["+12V_BUS", "GND_BUS", "PWRLED"] + [n for n in ROUTE_ORDER if n not in ("+12V_BUS", "GND_BUS", "PWRLED")]
for nn in ROUTE_ORDER:
    if nn == "GND@pico":
        route_net("GND", only=PICO_GND)
    else:
        route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
# shared series code: stitching vias, outline, GND pours, silkscreen, save
SILK_FILE = "silk_bat1.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
