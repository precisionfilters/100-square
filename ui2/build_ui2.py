"""ui2: user-interface board for the rv_level_pcb series, built around a
Raspberry Pi Pico (RP2040).

  - 2 HD44780 character displays (20x4) on keyed 2x8 box headers J11-J12
    (16-way IDC ribbon, soldered into the display's own 16 holes),
    4-bit bus straight off the Pico (RS + D4-D7 shared, one E each, R/W tied
    to GND), contrast trimmer and BC337 backlight switch per display (PWM)
  - 8 LED outputs: MCP23017 port A -> ULN2803A -> J1 (OUT-SINK bank, V+ = 12 V)
  - 8 button inputs: J2 (IN-SW bank, contact to GND), 10k pull-ups + 10k series;
    buttons 1-7 on MCP23017 port B, button 8 on GP12 (GPB7 is output-only)
  - 2 rotary encoders with push switch on JST-XH 5-pin J8/J9, RC filtered
  - RS485 (Modbus RTU) and 5 V supply: shared block ../lib/pico_rs485_block.py
    (U5 = 1 A switching regulator for the backlights)

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\Programs\KiCad\10.0\bin\python.exe" build_ui2.py

Placement is fixed below; tracks are laid by the series' grid maze router and
checked by KiCad's DRC.  Output: ui2.kicad_pcb.
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "ui2.kicad_pcb")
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
DIP28 = ("Package_DIP", "DIP-28_W7.62mm")
DIP16 = ("Package_DIP", "DIP-16_W7.62mm")
SIP9 = ("Resistor_THT", "R_Array_SIP9")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")
TB2 = ("TerminalBlock_Phoenix", "TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal")
IDC16 = ("Connector_IDC", "IDC-Header_2x08_P2.54mm_Vertical")   # 2x8 box header (keyed)
TRIM = ("Potentiometer_THT", "Potentiometer_Bourns_3266Y_Vertical")
TO92 = ("Package_TO_SOT_THT", "TO-92_Inline_Wide")
JST5 = ("Connector_JST", "JST_XH_B5B-XH-A_1x05_P2.50mm_Vertical")

# ---- Pico pin map -----------------------------------------------------------
# left column: the display bus (J11 stands beside it), backlights, button 8,
# MCP23017 (I2C1); GP0, GP1, GP9 spare
PICO_LEFT = {4: "LD4", 5: "LD5", 6: "LD6", 7: "LD7", 9: "E2", 10: "E1", 11: "LRS",
             14: "BL1", 15: "BL2", 16: "BTN8", 17: "XINT", 19: "SDA", 20: "SCL"}
# right column: RS485 and the encoders (their filters are on the right); GP28 spare
PICO_RIGHT = {21: "DE485", 22: "RX485", 24: "TX485", 25: "ENC2S", 26: "ENC2B",
              27: "ENC2A", 29: "ENC1S", 31: "ENC1B", 32: "ENC1A"}
pico_nets = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
for p, nn in list(PICO_LEFT.items()) + list(PICO_RIGHT.items()):
    pico_nets[str(p)] = nn
pico_nets["36"] = "3V3"
pico_nets["39"] = "VSYS"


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
    return {p: nn for p, nn in pins.items() if nn}


# LEDs: MCP23017 GPA(8-c) -> ULN2803A channel c -> J1 LEDc.  The ULN is
# rotated 180 (inputs on the right, outputs on the left facing J1); its
# channel c input pin c and output pin 19-c sit on the same row.
uln = {"9": "GND", "10": "V+"}
for c in range(1, 9):
    uln[str(c)] = f"LDRV{c}"
    uln[str(19 - c)] = f"LED{c}"

# MCP23017 (rot 90, on its side): port B pins 1-7 face the button resistors
# below, port A pins 21-28 face the ULN2803A above.
mcp = {"9": "3V3", "10": "GND", "12": "SCL", "13": "SDA", "15": "GND", "16": "GND",
       "17": "GND", "18": "XRST", "19": "XINT"}
for c in range(1, 9):
    mcp[str(29 - c)] = f"LDRV{c}"          # GPA7 (pin 28) -> channel 1
for k in range(1, 8):
    mcp[str(k)] = f"BTN{8 - k}"            # GPB0 -> BTN7 ... GPB6 -> BTN1

# Buttons: J2 lies along the bottom edge (pin 1 at the right, ground row on
# the edge side), the button chain stacks above it in columns that line up
# with J2's channel pins: J2 pin -> RN1 10k pull-up -> RN2 10k -> MCP23017
# port B (or GP12 for button 8).  J2 pin 19 (SW8) is at x = BTN_X0.
J2_X, J2_Y = 41.5, 92.6            # pin 1; courtyard 0.64 mm in from the edge
U3_Y = 67.5                        # MCP23017 pin 1 (port B row)
BTN_X0 = J2_X - 22.86
rn1 = {"1": "3V3"}
for k in range(2, 10):
    rn1[str(k)] = f"SW{10 - k}"
rn2 = {}
for i in range(1, 9):
    rn2[str(i)] = f"SW{9 - i}"
    rn2[str(17 - i)] = f"BTN{9 - i}"

ULN_X = 21.33                      # as far left as J1's side room allows: J11 sits right of it
j1 = bank("V+", [f"LED{n}" for n in range(1, 9)])
j2 = bank(None, [f"SW{n}" for n in range(1, 9)])      # pins 1, 3 not connected

PARTS = [
    ("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets),
    # 12 V input (J5 +12V, J50 GND tabs, D80 reverse-polarity diode): ../lib/pico_rs485_block.py
    # left edge: LEDs (OUT-SINK), ground row on the edge side, 4 mm+ below
    # the 12 V tabs' finger room so the ribbon plug comes off
    ("J1", IDC20, "LED1-8", (6.9, 52.0), 180, j1),
    ("U2", DIP18, "ULN2803A", (ULN_X, 54.0), 180, uln),
    # bottom edge: buttons (IN-SW), ground row on the edge side
    ("J2", IDC20, "BTN1-8", (J2_X, J2_Y), 270, j2),
    ("RN1", SIP9, "10k x8 bussed", (BTN_X0 - 2.54, 84.0), 0, rn1),
    ("RN2", DIP16, "10k x8 isolated", (BTN_X0, 79.3), 90, rn2),
    # expander lying on its side: port B (pins 1-7) faces RN2 below, port A
    # (pins 21-28) the ULN2803A above
    ("U3", DIP28, "MCP23017", (BTN_X0, U3_Y), 90, mcp),
    ("C1", CD3, "100n", (40.0, 73.5), 0, {"1": "3V3", "2": "GND"}),
    ("R1", RV, "10k", (46.0, 74.0), 0, {"1": "3V3", "2": "SDA"}),
    ("R2", RV, "10k", (46.0, 78.5), 0, {"1": "3V3", "2": "SCL"}),
    ("R3", RV, "10k", (46.0, 83.0), 0, {"1": "3V3", "2": "XRST"}),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]

# Displays: keyed 2x8 box headers, pin n = display pin n (a 16-way IDC
# ribbon keeps conductor n on pin n, so it solders into the display's 1x16
# holes in order). J11 stands left of the Pico, between the ULN2803A and the
# Pico's courtyard (1.5 mm side room each way, 4 mm pull room above, clear of
# D80); J12 right of the Pico, its pull room clear of the 5 V regulator.
DISP_POS = {1: (28.14, 28.84), 2: (64.4, 19.2)}     # pin 1
DISP_X = {k: xy[0] for k, xy in DISP_POS.items()}
BL_LINK_X = {1: 63.0, 2: 68.5}     # backlight links, under the old header row
RV_X = {1: 76.0, 2: 82.0}          # contrast trimmers, right of the headers
Q_X = {1: 58.5, 2: 67.5}           # backlight switches, below the RS485 transceiver
Q_Y = 76.0
for k, x in DISP_X.items():
    PARTS += [
        (f"J{10 + k}", IDC16, f"LCD{k}", DISP_POS[k], 0, {
            "1": "GND", "2": "+5V", "3": f"V0{k}", "4": "LRS", "5": "GND", "6": f"E{k}",
            "11": "LD4", "12": "LD5", "13": "LD6", "14": "LD7", "15": "+5V", "16": f"BLK{k}"}),
        # contrast: 10k trimmer across 5 V, wiper to V0
        (f"RV{k}", TRIM, "10k", (RV_X[k], 11.0), 90,
         {"1": "+5V", "2": f"V0{k}", "3": "GND"}),
        # backlight: K -> Rk (wire link unless the module lacks a resistor) -> BC337
        (f"R{20 + k}", RV, "link", (BL_LINK_X[k], 55.0), 0, {"1": f"BLK{k}", "2": f"BLC{k}"}),
        # collector on top, emitter at the bottom
        (f"Q{k}", TO92, "BC337", (Q_X[k], Q_Y), 270, {"1": f"BLC{k}", "2": f"BLB{k}", "3": "GND"}),
        # base resistor beside the transistor, its upper pad level with the base
        (f"R{10 + k}", RV, "1k", (Q_X[k] + 4.4, Q_Y + 5.08), 90, {"1": f"BL{k}", "2": f"BLB{k}"}),
    ]

# Encoders: JST-XH 5-pin (1 A, 2 GND, 3 B, 4 switch, 5 GND) on the right
# edge above the RS485 connectors, pins downwards like them; per line 10k
# pull-up, 10k series, 10n to GND at the Pico (Bourns' filter), one column
# per line (A, B, S) beside each connector
ENC_Y = {1: 22.0, 2: 42.0}         # pin 1 of J8 / J9
FILT_X = (75.0, 80.0, 85.0)
for e, y0 in ENC_Y.items():
    PARTS.append((f"J{7 + e}", JST5, f"ENC{e}", (95.5, y0), 270,
                  {"1": f"E{e}A_C", "2": "GND", "3": f"E{e}B_C", "4": f"E{e}S_C", "5": "GND"}))
    for i, s in enumerate("ABS"):
        x = FILT_X[i]
        n = 3 * (e - 1) + i + 1
        PARTS += [
            (f"R{30 + n}", RV, "10k", (x, y0 + 14.6), 90, {"1": f"E{e}{s}_C", "2": "3V3"}),
            (f"R{40 + n}", RV, "10k", (x, y0 + 8.1), 90, {"1": f"E{e}{s}_C", "2": f"ENC{e}{s}"}),
            (f"C{30 + n}", CD3, "10n", (x, y0 + 2.6), 90, {"1": f"ENC{e}{s}", "2": "GND"}),
        ]

# 5 V supply: a row along the top edge above the display headers (the shared
# block's default spot is taken by them): V+ -> D81 -> U5 -> D82 -> VSYS
PSU_POS = {
    "C81": (60.9, 3.4, 270), "D81": (64.6, 5.0, 90),
    # R-78E: body toward the top edge, right of J12's finger room, above RV1
    "U5": (75.5, 7.2, 0),
    "D82": (85.8, 5.0, 90), "C82": (89.2, 3.4, 270),
}
PSU_SILK = {"1u": (60.9, 8.2), "4001": (64.6, 8.2), "Pico 5V": (78.04, 3.2),
            "5819": (85.7, 8.2), "100n": (89.6, 8.2)}       # a value under each part

# RS485 transceiver, bus connectors and the 5 V supply (shared block)
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())
# four 20x4 backlights: the 1 A version of the series' switching module
PARTS = [(r, f, "R-78E5.0-1.0" if r == "U5" else v, xy, rot, pads) for r, f, v, xy, rot, pads in PARTS]

# ---------------------------------------------------------------- placement + router
# shared series code: nets, footprints and the grid maze router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# LED load current returns through J1's GND pin to the ULN2803A's GND pin.
PAD_FIRST = {"GND": [("J1", "20"), ("U2", "9")]}
WID = {"V+": 1.0, "GND": 1.0, "+5V": 1.0}
for k in DISP_X:
    WID[f"BLK{k}"] = WID[f"BLC{k}"] = 0.4      # backlight, up to about 0.2 A
for n in range(1, 9):
    WID[f"LED{n}"] = 0.6

ROUTE_ORDER = ["+12V_IN", "V+", "VIN", "+5V", "VSYS"]     # the supply first: wide, and it crosses the board
ROUTE_ORDER += ["3V3"]     # its Pico pin (36) is boxed in by J12 and the bus later on
ROUTE_ORDER += ["BLK1", "BLK2"]     # backlight returns: wider, through the channel under the Pico
# the encoder lines cross from the right edge to the Pico's left column: early
for e in (1, 2):
    for s in "ABS":
        ROUTE_ORDER += [f"ENC{e}{s}"]
for n in range(1, 9):
    ROUTE_ORDER += [f"SW{n}", f"BTN{n}"]
for c in range(1, 9):
    ROUTE_ORDER += [f"LED{c}", f"LDRV{c}"]
# the expander's control lines reach its far corner: give them their path first
ROUTE_ORDER += ["SDA", "SCL", "XINT", "XRST", "BTN8", "GND@pico"]
ROUTE_ORDER += RS485_LONG_NETS          # under the Pico before the backlight lines
ROUTE_ORDER += ["LRS", "LD4", "LD5", "LD6", "LD7"]
for k in DISP_X:
    ROUTE_ORDER += [f"E{k}", f"V0{k}", f"BLK{k}", f"BLC{k}", f"BLB{k}", f"BL{k}"]
ROUTE_ORDER += ["GND@q"]                # backlight emitters, before the encoder nets box them in
for e in (1, 2):
    for s in "ABS":
        ROUTE_ORDER += [f"E{e}{s}_C", f"ENC{e}{s}"]
ROUTE_ORDER += RS485_LOCAL_NETS
ROUTE_ORDER += RS485_LONG_NETS
ROUTE_ORDER += ["V+", "3V3", "GND"]
ROUTE_ORDER = list(dict.fromkeys(ROUTE_ORDER))
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)

PICO_GND = [("U1", str(p)) for p in (3, 8, 13, 18, 23, 28, 33, 38)]   # all joined early
for nn in ROUTE_ORDER:
    if nn == "GND@pico":
        route_net("GND", only=PICO_GND)
    elif nn == "GND@q":
        route_net("GND", only=[("Q1", "3"), ("Q2", "3"), ("U1", "18")])
    else:
        route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
# shared series code: stitching vias, outline, GND pours, silkscreen, save
SILK_FILE = "silk_ui2.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
