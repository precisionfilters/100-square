"""ui2: user-interface board for the rv_level_pcb series, built around a
Raspberry Pi Pico (RP2040).

  - 1 HD44780 character display (20x4, 16x2, 20x2 or 16x4) on a keyed 2x8
    box header J11 (16-way IDC ribbon, soldered into the display's own 16
    holes), 4-bit bus from the Pico through U6, a 74AHCT541 buffer on 5 V
    (RS, E, D4-D7; R/W tied to GND), contrast trimmer and BC337 backlight
    switch (PWM)
  - 8 LED outputs: MCP23017 port A -> ULN2803A -> J1 (OUT-SINK bank, V+ = 12 V)
  - 8 button inputs: J2 (IN-SW bank, contact to GND), 10k pull-ups + 10k series;
    buttons 1-7 on MCP23017 port B, button 8 on GP12 (GPB7 is output-only)
  - 2 rotary encoders with push switch on JST-XH 5-pin J8/J9, RC filtered
  - RS485 (Modbus RTU) and 5 V supply: shared block ../lib/pico_rs485_block.py
    (U5 = 0.5 A switching regulator)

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
DIP20 = ("Package_DIP", "DIP-20_W7.62mm_Socket")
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
# left column: the display bus (the U6 buffer stands beside it), backlight,
# button 8, MCP23017 (I2C1); GP0, GP1, GP8, GP9, GP11 spare. The bus is in
# the display header's order (D7, D6, D5, D4, E, RS top to bottom), through
# U6 the same way, so no track crosses another.
PICO_LEFT = {4: "LD7", 5: "LD6", 6: "LD5", 7: "LD4", 9: "LE", 10: "LRS",
             14: "BL", 16: "BTN8", 17: "XINT", 19: "SDA", 20: "SCL"}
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

# Display: keyed 2x8 box header J11, pin n = display pin n (a 16-way IDC
# ribbon keeps conductor n on pin n, so it solders into the display's 1x16
# holes in order). J11 stands right of the Pico, its pull room clear of the
# 5 V regulator, turned 180: its GND / V0 / backlight-supply row (pins 1-5,
# 15) faces the trimmer, its bus row (pins 4, 6, 12, 14) faces the Pico. The Pico's 3.3 V bus goes through U6, a 74AHCT541 on 5 V
# (TTL inputs: high above 2.0 V), so every HD44780-type controller sees
# 5 V levels; the ST7066U wants 0.7 x VDD = 3.5 V. U6 stands where the
# first display's header was, left of the Pico beside the bus pins, with its
# outputs (Y1-Y8, pins 18-11) facing the Pico: they cross under it to J11.
# The inputs come in over its top and down between its pin rows. AHCT inputs
# take 3.3 V with U6 unpowered (Pico on USB alone, no 12 V); HCT inputs don't.
J11_POS = (66.94, 37.0)            # pin 1 (rotated 180: bottom right)
BUF_X, BUF_Y = 25.38, 25.14        # U6 pin 1, top left
RV_X = 76.0                        # contrast trimmer, right of the header
# A1..A6 in the Pico's pin order (top to bottom); Yn (pin 19 - n) is An's
# output. A7, A8 (pins 8, 9) are tied to GND beside pin 10; Y7, Y8 unused.
u6 = {"1": "GND", "8": "GND", "9": "GND", "10": "GND", "19": "GND", "20": "+5V"}
for k, (src, dst) in enumerate((("LD7", "BD7"), ("LD6", "BD6"), ("LD5", "BD5"), ("LD4", "BD4"),
                                 ("LE", "BE"), ("LRS", "BRS"))):
    u6[str(2 + k)] = src           # A1 (pin 2) .. A6 (pin 7)
    u6[str(18 - k)] = dst          # Y1 (pin 18) .. Y6 (pin 13)
PARTS += [
    ("J11", IDC16, "LCD", J11_POS, 180, {
        "1": "GND", "2": "+5V", "3": "V0", "4": "BRS", "5": "GND", "6": "BE",
        "11": "BD4", "12": "BD5", "13": "BD6", "14": "BD7", "15": "+5V", "16": "BLK"}),
    ("U6", DIP20, "74AHCT541", (BUF_X, BUF_Y), 0, u6),
    ("C2", CD3, "100n", (BUF_X + 2.56, BUF_Y + 22.86 + 4.0), 0, {"1": "+5V", "2": "GND"}),
    # contrast: 10k trimmer across 5 V, wiper to V0
    ("RV1", TRIM, "10k", (RV_X, 11.0), 90, {"1": "+5V", "2": "V0", "3": "GND"}),
    # backlight: K -> R21 (wire link unless the module lacks a resistor) -> BC337
    ("R21", RV, "link", (63.0, 55.0), 0, {"1": "BLK", "2": "BLC"}),
    # collector on top, emitter at the bottom
    ("Q1", TO92, "BC337", (58.5, 76.0), 270, {"1": "BLC", "2": "BLB", "3": "GND"}),
    # base resistor beside the transistor, its upper pad level with the base
    ("R11", RV, "1k", (58.5 + 4.4, 76.0 + 5.08), 90, {"1": "BL", "2": "BLB"}),
]

# Encoders: JST-XH 5-pin (1 A, 2 GND, 3 B, 4 switch, 5 GND) on the right
# edge above the RS485 connectors, pins downwards like them; per line 10k
# pull-up, 10k series, 10n to GND at the Pico (Bourns' filter), one column
# per line (A, B, S) beside each connector
ENC_Y = {1: 20.0, 2: 39.7}         # pin 1 of J8 / J9
FILT_X = (75.0, 80.0, 85.0)
for e, y0 in ENC_Y.items():
    PARTS.append((f"J{7 + e}", JST5, f"ENC{e}", (95.5, y0), 270,
                  {"1": f"E{e}A_C", "2": "GND", "3": f"E{e}B_C", "4": f"E{e}S_C", "5": "GND"}))
    # encoder 2's column ends just above the RS485 module (U4): its pull-ups
    # sit 1 mm higher (and the series resistors 0.5 mm) so the module can be
    # gripped along its top edge
    lift = 1.0 if e == 2 else 0.0
    for i, s in enumerate("ABS"):
        x = FILT_X[i]
        n = 3 * (e - 1) + i + 1
        PARTS += [
            (f"R{30 + n}", RV, "10k", (x, y0 + 14.6 - lift), 90, {"1": f"E{e}{s}_C", "2": "3V3"}),
            (f"R{40 + n}", RV, "10k", (x, y0 + 8.1 - lift / 2), 90, {"1": f"E{e}{s}_C", "2": f"ENC{e}{s}"}),
            (f"C{30 + n}", CD3, "10n", (x, y0 + 2.6), 90, {"1": f"ENC{e}{s}", "2": "GND"}),
        ]

# 5 V supply: a row along the top edge above the display headers (the shared
# block's default spot is taken by them): V+ -> D81 -> U5 -> D82 -> VSYS
PSU_POS = {
    "C81": (60.9, 3.4, 270), "D81": (64.6, 5.0, 90),
    # R-78E: body toward the top edge, right of J11's finger room, above RV1
    "U5": (75.5, 7.2, 0),
    "D82": (85.8, 5.0, 90), "C82": (89.2, 3.4, 270),
}
PSU_SILK = {"1u": (60.9, 8.2), "4001": (64.6, 8.2), "Pico 5V": (78.04, 3.2),
            "5819": (85.7, 8.2), "100n": (89.6, 8.2)}       # a value under each part

# RS485 module socket, bus connectors and the 5 V supply (shared block)
# 4-pin bus connectors (12 V + RS485, series 2026-12-06): this board draws
# too much for the bus's 3 A, so it keeps its 12 V tabs and only passes
# pin 4 on from J6 to J7
BUS_POWER = "thru"
GND_PTC_POS = (84.582, 93.472, 0)   # F81: board GND -> bus GND (J6 / J7 pin 3)
PWR_LED_AT = (80.772, 12.7)       # power LED (optional fit), under the 5 V supply
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
# shared series code: nets, footprints and the grid maze router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# ---------------------------------------------------------------- display bus, by hand
# The twelve bus tracks are laid here, on the top layer, before the router
# runs (it treats them as obstacles). Everything lines up on the 2.54 mm grid:
#   Pico -> U6 inputs: each Pico pin steps left into its own lane beside D80,
#     down to its own row above U6, left over U6 and down between its pin
#     rows to the input pad (a staircase: no crossings). GP6 / GP7 (pins 9,
#     10) go straight across, above and between U6's top pins.
#   U6 outputs -> J11: U6's output rows line up with the gaps between the
#     Pico's pins, so each runs straight right under the Pico and out between
#     its right-hand pins, then climbs in its own lane to its J11 pin. D6 and
#     D4 reach J11's far row between pins 14/12 and 12/10.
BUS_W = 0.3
PX_L, PX_R = 38.61, 38.61 + 17.78              # Pico pin columns
def pico_y(n): return 3.5 + 2.54 * (n - 1)     # left column, pin 1-20
def u6_y(row): return BUF_Y + 2.54 * (row - 1)
U6_L, U6_R = BUF_X, BUF_X + 7.62
J11_L, J11_R = J11_POS[0] - 2.54, J11_POS[0]   # J11 turned 180: even pins on the left
def j11_y(pin): return J11_POS[1] - 2.54 * ((pin - 1) // 2)
HAND_ROUTED = ["LD7", "LD6", "LD5", "LD4", "LE", "LRS", "BD7", "BD6", "BD5", "BD4", "BE", "BRS"]


def hand(netname, pts):
    for a, b in zip(pts, pts[1:]):
        add_track(netname, a, b, 0, BUS_W)


# inputs: (net, Pico pin, U6 row); lanes beside D80, rows under it, columns inside U6
stair = [("LD7", 4, 2), ("LD6", 5, 3), ("LD5", 6, 4), ("LD4", 7, 5)]
for k, (nn, pin, row) in enumerate(stair):
    xc, yh, xv = 34.2 + 0.6 * k, 19.6 + 0.6 * k, U6_L + 1.42 + 0.6 * k
    hand(nn, [(PX_L, pico_y(pin)), (xc, pico_y(pin)), (xc, yh), (xv, yh), (xv, u6_y(row)), (U6_L, u6_y(row))])
for k, (nn, pin, row) in enumerate([("LE", 9, 6), ("LRS", 10, 7)]):
    xv = U6_L + 1.42 + 0.6 * (len(stair) + k)
    hand(nn, [(PX_L, pico_y(pin)), (xv, pico_y(pin)), (xv, u6_y(row)), (U6_L, u6_y(row))])
# outputs: (net, U6 row, J11 pin, reaches J11's far row)
outs = [("BD7", 3, 14, False), ("BD6", 4, 13, True), ("BD5", 5, 12, False), ("BD4", 6, 11, True),
        ("BE", 7, 6, False), ("BRS", 8, 4, False)]
for k, (nn, row, jp, far) in enumerate(outs):
    xl = PX_R + 1.31 + 0.6 * k                   # lane, clear of the Pico's right pads
    y = u6_y(row)
    if far:                                       # between two near-row pins, then up to the far pin
        ye = j11_y(jp) + 1.27
        hand(nn, [(U6_R, y), (xl, y), (xl, ye), (J11_L + 1.27, ye), (J11_R, j11_y(jp))])
    else:
        hand(nn, [(U6_R, y), (xl, y), (xl, j11_y(jp)), (J11_L, j11_y(jp))])

# LED load current returns through J1's GND pin to the ULN2803A's GND pin.
PAD_FIRST = {"GND": [("J1", "20"), ("U2", "9")]}
WID = {"V+": 1.0, "GND": 1.0, "+5V": 1.0}
WID["BLK"] = WID["BLC"] = 0.4      # backlight, up to about 0.2 A
for n in range(1, 9):
    WID[f"LED{n}"] = 0.6

# the supply first: wide, and it crosses the board. The logic supply (U6, C2,
# J11 pin 2: a few mA) waits for the bus, at 0.5 mm: a wide track down the
# channel between U6 and the Pico, or along J11's bus row, would wall it off.
ROUTE_ORDER = ["+12V_IN", "V+", "VIN", "+5V@main", "VSYS"]
ROUTE_ORDER += ["3V3"]     # its Pico pin (36) is boxed in by J11 and the bus later on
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
ROUTE_ORDER += ["+5V@logic", "V0", "BLK", "BLC", "BLB", "BL"]
ROUTE_ORDER += ["GND@q"]                # backlight emitters, before the encoder nets box them in
for e in (1, 2):
    for s in "ABS":
        ROUTE_ORDER += [f"E{e}{s}_C", f"ENC{e}{s}"]
ROUTE_ORDER += RS485_LOCAL_NETS
ROUTE_ORDER += RS485_LONG_NETS
ROUTE_ORDER += ["V+", "3V3", "+5V", "GND"]
ROUTE_ORDER = list(dict.fromkeys(ROUTE_ORDER))
assert set(ROUTE_ORDER) | set(HAND_ROUTED) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER) - set(HAND_ROUTED)

PICO_GND = [("U1", str(p)) for p in (3, 8, 13, 18, 23, 28, 33, 38)]   # all joined early
# the bus 12 V first: wide, along the right edge
WID["+12V_BUS"] = WID["GND_BUS"] = 1.5
ROUTE_ORDER = ["+12V_BUS", "GND_BUS", "PWRLED"] + [n for n in ROUTE_ORDER if n not in ("+12V_BUS", "GND_BUS", "PWRLED")]
for nn in ROUTE_ORDER:
    if nn == "+5V@main":
        route_net("+5V", only=[(r, n) for r, n, *_ in pad_info["+5V"]
                               if r not in ("U6", "C2") and (r, n) != ("J11", "2")])
    elif nn == "+5V@logic":
        WID["+5V"] = 0.5
        route_net("+5V")
        WID["+5V"] = 1.0
    elif nn == "GND@pico":
        route_net("GND", only=PICO_GND)
    elif nn == "GND@q":
        route_net("GND", only=[("Q1", "3"), ("U1", "18")])
    else:
        route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
# shared series code: stitching vias, outline, GND pours, silkscreen, save
SILK_FILE = "silk_ui2.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
