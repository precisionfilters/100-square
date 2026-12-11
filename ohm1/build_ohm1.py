"""OHM1: one-channel resistance meter (2-wire or 4-wire, 0 to about 100 MOhm)
with a short-circuit buzzer and OPEN / SHORT / LIVE / 4W lights, built around
a Raspberry Pi Pico. The measuring side is isolated from the board's GND.
See DESIGN.md for the circuit.

Pico side (GND):
  - U10 TBD62003APG (DMOS, ULN2003A pinout) drives the 12 V reed relay coils K1-K4 (from V+) (GP6-9) and the buzzer
    BZ1 (GP10, through 33R from +5V); LEDs SHORT / OPEN / LIVE / 4W on
    GP19-22 through 1k
  - SPI1 to the isolator: GP12 MISO, GP13 CS, GP14 SCK, GP15 MOSI
  - RS485 (Modbus RTU), 12 V input and 5 V supply: ../lib/pico_rs485_block.py

Isolated side (AGND), left column and bottom:
  - U9 NME0509SC (5 V -> 9 V, 1 kV), 1k preload; U7 LP2950-50 -> AVDD 5.0 V,
    U8 LP2950-33 -> DVDD 3.3 V; D6 1N5819 across U7, D5 1N4734A on AVDD
  - U3 ISO7741 across the gap (SPI forward, DOUT back)
  - U2 ADS1220 (24-bit ADC, IDACs, PGA), Rref R9 1k50 0.1 %
  - K1 / K2 join sense to force (2-wire) through R7 / R8 2k2; K4 switches
    the divider (AVDD -> 9M1 -> 1M00 -> FP) on, K3 shorts the 9M1
  - U6 MCP6022: follower of FP to AIN2 (10k) and the guard pour (1k)
  - protection: R1 / R2 330R 2 W flameproof (force), R5 / R6 10k (sense),
    D1-D4 BAV199 to the clamped AVDD
  - J1 S+, J2 F+, J3 F-, J4 S-: Cliff S16N-2PC right-angle 4 mm sockets on
    the bottom edge, 19.05 mm apart; J8 JST-XH 4-pin in parallel
    (1 F+, 2 S+, 3 S-, 4 F-)

The isolated side and the Pico side keep 3 mm of bare board between their
copper (the gap is crossed only by U9, U3 and the relays K1-K4). The relays'
coil pins sit in the middle of each relay, between its contact pins, so the
Pico side reaches them through a tongue running down between the contacts.

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_ohm1.py
Set PLACE_ONLY=1 in the environment to stop after placement (for checking
part positions before routing).
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "ohm1.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")
SERIES = os.path.join(HERE, "..", "lib", "rv_series")

W, H = 99.5, 99.5
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

PICO = ("Module", "RaspberryPi_Pico_Common_THT")
DIP8 = ("Package_DIP", "DIP-8_W7.62mm")
DIP16 = ("Package_DIP", "DIP-16_W7.62mm")
TSSOP16 = (SERIES, "TSSOP-16_4.4x5mm_P0.65mm_HandSolder")             # BOARD_SERIES.md 3a
DW16 = (SERIES, "TI_DWE0016A_SOIC-16W_7.5x10.3mm_P1.27mm_HV_HandSolder")   # ac2's; same land as DW
SOT23 = ("Package_TO_SOT_SMD", "SOT-23_Handsoldering")
TO92 = ("Package_TO_SOT_THT", "TO-92_Inline_Wide")
SIP4 = ("Converter_DCDC", "Converter_DCDC_Murata_MEE1SxxxxSC_THT")    # NME0509SC: same SIP-4 pinout
RELAY = ("Relay_THT", "Relay_SPST_StandexMeder_SIL_Form1A")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
R2W = ("Resistor_THT", "R_Axial_DIN0414_L11.9mm_D4.5mm_P5.08mm_Vertical")
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
CD6 = ("Capacitor_THT", "C_Disc_D6.0mm_W4.4mm_P5.00mm")   # 10u 50 V X7R radial MLCC (no electrolytics)
DO41V = ("Diode_THT", "D_DO-41_SOD81_P2.54mm_Vertical_AnodeUp")       # pad 1 K, pad 2 A
LED3 = ("LED_THT", "LED_D3.0mm")                                       # pad 1 K, pad 2 A
JST4 = ("Connector_JST", "JST_XH_B4B-XH-A_1x04_P2.50mm_Vertical")
BANANA = (SERIES, "Cliff_S16N-2PC_4mm_Socket_RightAngle")
BUZZER = (SERIES, "Buzzer_CEM-1206S_D12mm_RM6.5")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")

# ---- isolation boundary -------------------------------------------------------
# The isolated side is the union of ISO_RECTS minus the relay tongue; the rest
# of the board is the Pico side. Copper of each side keeps GAP / 2 from the
# boundary (only the parts that cross it have pads closer).
GAP = 3.0
XB = 29.7            # left column's edge: between U9's pins 2 and 3
YT = 31.0            # top of the left column (U10 driver above)
YB = 57.0            # top of the bottom region (Pico above)
YU = 53.7            # ... except left of the Pico, just below U9's pins: room
                     # for the nets coming down the left column to turn right
ISO_RECTS = [(-5.0, YT, XB, 105.0), (-5.0, YU, 36.0, 105.0), (-5.0, YB, 62.0, 105.0),
             (-5.0, 79.0, 81.0, 105.0)]
KX = 4.0             # relays: pin 1 at x = KX, pins 3 / 5 (coil) at KX + 5.08 / + 10.16
K_ROWS = {"K4": 34.0, "K3": 39.7, "K1": 45.4, "K2": 51.1}
TONGUE = (KX + 2.54, 20.0, KX + 12.70, max(K_ROWS.values()) + 2.4)

# ---- Pico pin map -----------------------------------------------------------
pico_nets = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
pico_nets.update({
    # GP2-6 drive U10 (top to bottom in U10's input order, so the tracks
    # don't cross): K1 GP2, K4 GP3, K3 GP4, K2 GP5, buzzer PWM GP6
    "4": "K1D", "5": "K4D", "6": "K3D", "7": "K2D", "9": "BUZD",
    # GP8-11 = SPI1 (GP9 CS as GPIO), beside the ISO7741's logic pins
    "11": "MISO", "12": "CS", "14": "SCK", "15": "MOSI",
    "21": "DE485", "22": "RX485", "24": "TX485",             # GP16, GP17, GP18
    "25": "LED1", "26": "LED2", "27": "LED3", "29": "LED4",  # GP19-22: SHORT OPEN LIVE 4W
    "36": "3V3", "39": "VSYS",
})

SOCK_Y = H                         # sockets' LEVEL X on the bottom edge
SOCK_X = {"J1": 16.0, "J2": 16.0 + 19.05, "J3": 16.0 + 2 * 19.05, "J4": 16.0 + 3 * 19.05}

PARTS = [
    ("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),

    # ---------------- Pico side: relay / buzzer driver, LEDs, buzzer ----------------
    # pins 9-14 sit on the relay pin columns (9 over the coils' V+ pins 3,
    # 11 over the pin-5 column), so the coil tracks drop straight into the
    # tongue (see "coil wiring" below); channels 1 and 2 are spare
    ("U10", DIP16, "TBD62003APG", (KX + 5.08 + 7 * 2.54, 21.0), 270,
     {"1": "GND", "2": "GND", "3": "BUZD", "4": "K2D", "5": "K3D", "6": "K4D", "7": "K1D", "8": "GND",
      "9": "V+", "10": "K1C", "11": "K4C", "12": "K3C", "13": "K2C", "14": "BUZC"}),
    ("BZ1", BUZZER, "CEM-1206S", (78.0, 34.0), 0, {"1": "BZP", "2": "BUZC"}),
    ("R16", RV, "33", (78.0, 26.0), 0, {"1": "+5V", "2": "BZP"}),

    # ---------------- across the gap ----------------
    ("U9", SIP4, "NME0509SC", (33.5, 51.0), 270, {"1": "GND", "2": "+5V", "3": "AGND", "4": "V9"}),
    ("C1", CD3, "1u", (32.4, 47.9), 0, {"1": "+5V", "2": "GND"}),
    ("U3", DW16, "ISO7741", (28.8, 38.0), 180,
     {"1": "3V3", "2": "GND", "3": "MOSI", "4": "SCK", "5": "CS", "6": "MISO", "7": "3V3", "8": "GND",
      "9": "AGND", "10": "DVDD", "11": "DOUT", "12": "CS_I", "13": "SCLK_I", "14": "DIN_I",
      "15": "AGND", "16": "DVDD"}),
    ("C8", CD3, "100n", (32.4, 45.2), 0, {"1": "3V3", "2": "GND"}),
    # on the column's right edge, clear of the way down under U3; (no cap at
    # U9's output: the NME needs none, and C4 is at the LDO inputs)
    ("C9", CD3, "100n", (27.4, 44.6), 270, {"1": "DVDD", "2": "AGND"}),

    # ---------------- isolated supply ----------------
    ("R15", RV, "1k", (23.15, 67.0), 0, {"1": "V9", "2": "AGND"}),
    ("U7", TO92, "LP2950-50", (12.8, 59.6), 0, {"1": "AVDD", "2": "AGND", "3": "V9"}),
    # turned round (input west, output east) so V9 and AGND run from U9 to it
    # side by side without crossing, and DVDD leaves on the ADC's side
    ("U8", TO92, "LP2950-33", (25.08, 59.6), 180, {"1": "DVDD", "2": "AGND", "3": "V9"}),
    ("C3", CD3, "1u", (12.3, 63.4), 0, {"1": "AVDD", "2": "AGND"}),
    ("C4", CD3, "1u", (17.2, 63.4), 0, {"1": "V9", "2": "AGND"}),
    ("C6", CD3, "1u", (24.6, 63.4), 180, {"1": "DVDD", "2": "AGND"}),
    ("D6", DO41V, "1N5819", (17.6, 67.0), 0, {"1": "V9", "2": "AVDD"}),
    ("D5", DO41V, "1N4734A", (27.9, 63.4), 0, {"1": "AVDD", "2": "AGND"}),

    # ---------------- ADC ----------------
    ("U2", TSSOP16, "ADS1220", (41.0, 64.0), 0,
     {"1": "SCLK_I", "2": "CS_I", "3": "AGND", "4": "AGND", "5": "AGND", "6": "IDAC", "7": "AIN2",
      "8": "AGND", "9": "RT", "10": "SM", "11": "SP", "12": "AVDD", "13": "DVDD", "15": "DOUT",
      "16": "DIN_I"}),
    ("C5", CD6, "10u", (56.5, 60.6), 270, {"1": "AVDD", "2": "AGND"}),
    ("C7", CD3, "100n", (50.3, 60.4), 0, {"1": "DVDD", "2": "AGND"}),
    ("C13", CD3, "100n", (50.3, 63.4), 0, {"1": "AVDD", "2": "AGND"}),
    ("R9", RV, "1k50 0.1%", (38.6, 70.0), 0, {"1": "AGND", "2": "RT"}),
    ("R3", RV, "100", (33.6, 65.8), 90, {"1": "FP", "2": "IDAC"}),
    ("R4", RV, "100", (43.9, 70.0), 0, {"1": "RT", "2": "FM"}),
    ("C11", CD3, "1n C0G", (49.3, 67.6), 0, {"1": "SP", "2": "SM"}),
    ("C12", CD3, "1n C0G", (38.6, 73.3), 0, {"1": "AIN2", "2": "SM"}),

    # ---------------- buffer / guard ----------------
    ("U6", DIP8, "MCP6022", (13.3, 77.5), 90,
     {"1": "BUFOUT", "2": "BUFOUT", "3": "BUFIN", "4": "AGND", "5": "AGND", "6": "OPB", "7": "OPB",
      "8": "AVDD"}),
    ("C10", CD3, "100n", (12.3, 67.0), 0, {"1": "AVDD", "2": "AGND"}),
    ("R12", RV, "100k", (28.3, 73.6), 0, {"1": "FP", "2": "BUFIN"}),
    ("R13", RV, "10k", (28.3, 77.0), 0, {"1": "BUFOUT", "2": "AIN2"}),
    ("R14", RV, "1k", (44.58, 83.0), 90, {"1": "BUFOUT", "2": "GUARD"}),

    # ---------------- divider ----------------
    ("R11", RV, "9M1 1%", (28.3, 66.8), 0, {"1": "T", "2": "A"}),
    ("R10", RV, "1M00 0.1%", (28.3, 70.2), 0, {"1": "A", "2": "FP"}),

    # ---------------- relays: contacts on the isolated side, coils on the tongue ----------------
    ("K1", RELAY, "SIL12-1A72-71Q", (KX, K_ROWS["K1"]), 0, {"1": "FPJ", "7": "K1B", "3": "V+", "5": "K1C"}),
    ("K2", RELAY, "SIL12-1A72-71Q", (KX, K_ROWS["K2"]), 0, {"1": "FMJ", "7": "K2B", "3": "V+", "5": "K2C"}),
    ("K3", RELAY, "SIL12-1A72-71Q", (KX, K_ROWS["K3"]), 0, {"1": "A", "7": "T", "3": "V+", "5": "K3C"}),
    ("K4", RELAY, "SIL12-1A72-71Q", (KX, K_ROWS["K4"]), 0, {"1": "AVDD", "7": "T", "3": "V+", "5": "K4C"}),
    ("R7", RV, "2k2", (25.53, 88.5), 90, {"1": "K1B", "2": "SPJ"}),
    # beside K2 and J8 (SMJ runs to J8 anyway), so K2B stays short
    ("R8", RV, "2k2", (2.5, 57.0), 0, {"1": "SMJ", "2": "K2B"}),

    # ---------------- terminals and protection ----------------
    ("J1", BANANA, "S+", (SOCK_X["J1"], SOCK_Y), 0, {"1": "SPJ", "2": "SPJ"}),
    ("J2", BANANA, "F+", (SOCK_X["J2"], SOCK_Y), 0, {"1": "FPJ", "2": "FPJ"}),
    ("J3", BANANA, "F-", (SOCK_X["J3"], SOCK_Y), 0, {"1": "FMJ", "2": "FMJ"}),
    ("J4", BANANA, "S-", (SOCK_X["J4"], SOCK_Y), 0, {"1": "SMJ", "2": "SMJ"}),
    ("J8", JST4, "OHM", (4.0, 73.0), 90, {"1": "FPJ", "2": "SPJ", "3": "SMJ", "4": "FMJ"}),
    ("R1", R2W, "330 2W FP", (34.6, 76.0), 90, {"1": "FPJ", "2": "FP"}),
    ("R2", R2W, "330 2W FP", (55.0, 76.0), 90, {"1": "FMJ", "2": "FM"}),
    ("R5", RV, "10k", (25.53, 83.0), 90, {"1": "SPJ", "2": "SP"}),
    ("R6", RV, "10k", (63.63, 83.0), 90, {"1": "SMJ", "2": "SM"}),
    # BAV199: pin 1 A1 -> AGND, pin 2 K2 -> AVDD, pin 3 common -> the node
    ("D1", SOT23, "BAV199", (41.5, 76.5), 0, {"1": "AGND", "2": "AVDD", "3": "FP"}),
    ("D2", SOT23, "BAV199", (59.4, 75.5), 90, {"1": "AGND", "2": "AVDD", "3": "FM"}),
    ("D3", SOT23, "BAV199", (47.0, 75.3), 0, {"1": "AGND", "2": "AVDD", "3": "SP"}),
    ("D4", SOT23, "BAV199", (59.4, 69.5), 90, {"1": "AGND", "2": "AVDD", "3": "SM"}),
]
LED_ROWS = {1: 30.0, 2: 35.0, 3: 40.0, 4: 45.0}       # SHORT OPEN LIVE 4W
for n, y in LED_ROWS.items():
    PARTS += [
        (f"R2{n}", RV, "1k", (62.0, y), 0, {"1": f"LDA{n}", "2": f"LED{n}"}),
        (f"D1{n}", LED3, "LED", (67.0, y), 0, {"1": "GND", "2": f"LDA{n}"}),
    ]

# RS485 module socket, bus connectors and the 5 V supply (shared block)
# 4-pin bus connectors (12 V + RS485, series 2026-12-06): 12 V from pin 4
# through F80 (PTC) and D80; no 12 V tabs
BUS_POWER = True
BUS_PTC = "MF-R040"
BUS_MAX = "0.15"            # A from 12 V, printed on the back
BUS_POWER_POS = {"F80": (83.544, 22.352, 90), "D80": (89.844, 22.352, 90)}   # top right (the back notes fill the right edge below)
PWR_LED_AT = (89.662, 29.972)       # power LED (optional fit), below D80
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())


def _rect_poly(x0, y0, x1, y1):
    s = pcbnew.SHAPE_POLY_SET()
    s.NewOutline()
    for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
        s.Append(mm(x), mm(y))
    return s


ISO_POLY = _rect_poly(*ISO_RECTS[0])
for _r in ISO_RECTS[1:]:
    ISO_POLY.BooleanAdd(_rect_poly(*_r))
ISO_POLY.BooleanSubtract(_rect_poly(*TONGUE))


def in_iso(x, y):
    return ISO_POLY.Contains(P(x, y))


ISO_G = np.zeros((NY, NX), bool)
for _j in range(NY):
    for _i in range(NX):
        ISO_G[_j, _i] = in_iso(XS[_i], YS[_j])
PICO_G = ~ISO_G

# which side each net is on: the side its pads are on
NET_SIDE = {}
_side_bad = []
for _n, _pads in pad_info.items():
    _sides = {in_iso(p[2], p[3]) for p in _pads}
    if len(_sides) > 1:
        _side_bad.append(_n)
    NET_SIDE[_n] = "iso" if True in _sides else "pico"
if _side_bad:
    raise SystemExit(f"nets with pads on both sides of the gap: {_side_bad}")

_dil_cache = {}


def dilate(side, d):
    """Cells within d of the other side's region (+ half a cell diagonal)."""
    key = (side, round(d, 3))
    if key not in _dil_cache:
        m = PICO_G if side == "iso" else ISO_G
        d = d + G * 0.71
        r = int(math.ceil(d / G))
        pad = np.pad(m, r)
        out = m.copy()
        for dj in range(-r, r + 1):
            for di in range(-r, r + 1):
                if (dj * dj + di * di) * G * G <= d * d:
                    out |= pad[r + dj:r + dj + NY, r + di:r + di + NX]
        _dil_cache[key] = out
    return _dil_cache[key]


EXEMPT = 1.2      # a net may come this close to its own pads across the gap


def _own_pad_zone(netname):
    m = np.zeros((NY, NX), bool)
    for p in pad_info.get(netname, []):
        if p[4] == "c" and p[5][2] <= 0.13:     # a track end (fan-out, hand-drawn), not a pad
            continue
        rasterize(m, p[4], p[5], EXEMPT)
    return m


_build_masks = build_masks


# areas only some nets may enter: the ADS1220 and its fan-out, so the relay
# and terminal nets go round it
RESERVE = [((34.0, 58.6, 47.8, 68.2),
            {"SCLK_I", "CS_I", "DIN_I", "DOUT", "DVDD", "AVDD", "AGND", "RT", "IDAC", "AIN2", "SP", "SM"})]


def build_masks(netname, w):
    blk, vblk = _build_masks(netname, w)
    for (_x0, _y0, _x1, _y1), _ok in RESERVE:
        if netname not in _ok:
            _m = ((XS[None, :] >= _x0) & (XS[None, :] <= _x1) & (YS[:, None] >= _y0) & (YS[:, None] <= _y1))
            blk[0] |= _m
            blk[1] |= _m
            vblk |= _m
    side = NET_SIDE.get(netname, "pico")
    own = _own_pad_zone(netname)
    t = dilate(side, GAP / 2 + w / 2 + MARGIN) & ~own
    v = dilate(side, GAP / 2 + VIA_D / 2 + MARGIN) & ~own
    blk[0] |= t
    blk[1] |= t
    vblk |= v
    return blk, vblk


if os.environ.get("PLACE_ONLY"):
    edge = pcbnew.PCB_SHAPE(board)
    edge.SetShape(pcbnew.SHAPE_T_RECT)
    edge.SetStart(P(0, 0))
    edge.SetEnd(P(W, H))
    edge.SetLayer(pcbnew.Edge_Cuts)
    edge.SetWidth(mm(0.1))
    board.Add(edge)
    for _x0, _y0, _x1, _y1 in [TONGUE] + ISO_RECTS:
        s = pcbnew.PCB_SHAPE(board)
        s.SetShape(pcbnew.SHAPE_T_RECT)
        s.SetStart(P(max(_x0, 0), max(_y0, 0)))
        s.SetEnd(P(min(_x1, W), min(_y1, H)))
        s.SetLayer(pcbnew.User_1)
        s.SetWidth(mm(0.2))
        board.Add(s)
    board.Save(OUT)
    print("placement saved", OUT)
    raise SystemExit(0)

# ---------------------------------------------------------------- routing
WID = {"V+": 1.0, "GND": 1.0, "+5V": 0.6, "3V3": 0.6, "AGND": 0.5, "AVDD": 0.5, "V9": 0.5,
       "DVDD": 0.4, "FPJ": 0.5, "FMJ": 0.5, "FP": 0.4, "FM": 0.4}
PAD_FIRST = {}

# ---------------------------------------------------------------- fan-out
# The ADS1220's 0.65 mm pitch doesn't fit the router's 0.254 mm grid: the
# nearest grid line can sit 0.13 mm off a pin's centre, too close to the next
# pin for any track, and two tracks can't run side by side on it. So each
# used pin gets a 0.25 mm stub straight out past its pad tip and then out to a
# grid point on a 3-cell (0.762 mm) pitch, and the router starts there.
FAN_W = 0.25


def fanout(ref, depth=0.4, run=0.7, pitch=3 * G, row_pitch=0.65, skip=()):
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
                s = 1 if y > cy else -1
                ex, ey = snap(cx + (x - cx) * pitch / row_pitch), snap(y + s * (hy + depth + run))
                pts = [(x, y), (x, y + s * (hy + depth)), (ex, ey)]
            else:
                s = 1 if x > cx else -1
                ex, ey = snap(x + s * (hx + depth + run)), snap(cy + (y - cy) * pitch / row_pitch)
                pts = [(x, y), (x + s * (hx + depth), y), (ex, ey)]
            for a, b in zip(pts, pts[1:]):
                add_track(nn, a, b, 0, FAN_W)
            lst[k] = (ref, num, ex, ey, "c", (ex, ey, 0.13), (0,))
            # the end point is copper too: other nets keep clear of it
            shapes.append(("c", (0,), nn, (ex, ey, FAN_W / 2), 0.0))


# The ADS1220's ground pins 3, 4, 5 (CLK tied low, DGND, AGND) join pin 8
# (REFN0) under the body, so they need no fan-out of their own and nothing
# has to run round pins 6 and 7 to reach them; Rref's low end then comes
# straight to pin 8 (AGND@ref below).
fanout("U2", skip=("3", "4", "5"))
_u2 = {p.GetNumber(): (pcbnew.ToMM(p.GetPosition().x), pcbnew.ToMM(p.GetPosition().y)) for p in fps["U2"].Pads()}
_gx = _u2["8"][0] + 1.9         # under the body, 0.75 mm in from the pads' inner ends
for _n in ("3", "4", "5", "8"):
    add_track("AGND", _u2[_n], (_gx, _u2[_n][1]), 0, 0.3)
add_track("AGND", (_gx, _u2["3"][1]), (_gx, _u2["8"][1]), 0, 0.3)
pad_info["AGND"] = [p for p in pad_info["AGND"] if not (p[0] == "U2" and p[1] in ("3", "4", "5"))]

# The band over the ADS1220, drawn by hand: DIN, DOUT, DVDD and AVDD all
# come in over the top to the right-hand pins 16, 15, 13, 12, so they nest
# (DIN innermost, AVDD outermost), each in its own row and dropping down
# the right side to its fan-out end. DVDD takes in C7; AVDD runs on round
# C7 to C5, back between C7 and C13 into C13 and on to pin 12 (C7's and
# C13's ground ends are through-hole, on the bottom AGND pour). The rows sit
# off the grid, packed at 0.2 mm clearance between the isolation keep-out
# (y 58.5 east of x 36) and the SCLK fan-out end (DIN no nearer than 0.51
# mm, or the router can't get in). At the left DIN, DOUT and DVDD each turn
# north in their own lane, 3 grid steps apart, nested, into the wider strip
# west of x 36, where the isolator's nets come down; AVDD comes from the LDO
# in the south-west, so it has to cross them: its row starts at a via and the
# router brings it in on the bottom. The isolator's pins run DVDD, DOUT, CS,
# SCLK, DIN, the wrong way round for the ADC, so DOUT and DVDD must cross
# too: their lanes end at vias (staggered, 0.2 mm clear of the next lane).
# The router only has to reach the lane tops and the vias.
_XR, _YTOP = 183 * G, 225 * G                     # 46.482, 57.15
_band = {"DIN_I": ("16", 60.50, 0, 0.25, 125 * G), "DOUT": ("15", 59.98, 2, 0.25, 128 * G),
         "DVDD": ("13", 59.45, 4, 0.3, 131 * G), "AVDD": ("12", 58.80, None, 0.5, 134 * G)}
_AV = (134 * G, 58.42)          # AVDD's via: 1.5 mm clear of the gap, 0.2 of DVDD
# (DOUT's via sits higher than DVDD's, so neither crowds DIN's lane top)
_LANE_TOP = {"DIN_I": (_YTOP, False), "DOUT": (_YTOP - 3 * G, True), "DVDD": (_YTOP, True)}
for _nn, (_pin, _yr, _dx, _w, _xl) in _band.items():
    _ex, _ey = [(p[2], p[3]) for p in pad_info[_nn] if p[0] == "U2" and p[1] == _pin][0]
    if _dx is not None:
        _xv = _XR + _dx * G
        _yt, _via = _LANE_TOP[_nn]
        _pts = [(_xl, _yt), (_xl, _yr), (_xv, _yr), (_xv, _ey), (_ex, _ey)]
        if _via:
            add_via(_nn, _xl, _yt)
    else:   # AVDD: round C7 to C5, between C7 and C13, through C13 to pin 12
        _c5, _c13 = (56.5, 60.6), (50.3, 63.4)   # C5 stands upright: pin 1 here, AGND 5 mm below
        _pts = [_AV, (_xl, _yr), (_c5[0], _yr), _c5, (55.4, 61.9), (51.3, 61.9), _c13,
                (_c13[0], _ey), (_ex, _ey)]
        add_via(_nn, *_AV)
    _pts = [p for k, p in enumerate(_pts) if k == 0 or p != _pts[k - 1]]
    for _a, _b in zip(_pts, _pts[1:]):
        add_track(_nn, _a, _b, 0, _w)
    _end = ((_xl, _LANE_TOP[_nn][0], (0, 1) if _LANE_TOP[_nn][1] else (0,)) if _dx is not None
            else (_AV[0], _AV[1], (0, 1)))
    pad_info[_nn] = [p if not (p[0] == "U2" and p[1] == _pin) else
                     ("U2", _pin, _end[0], _end[1], "c", (_end[0], _end[1], 0.13), _end[2]) for p in pad_info[_nn]]
add_track("DVDD", (_XR + 4 * G, 60.4), (50.3, 60.4), 0, 0.3)          # into C7
pad_info["DVDD"] = [p for p in pad_info["DVDD"] if p[0] != "C7"]
pad_info["AVDD"] = [p for p in pad_info["AVDD"] if p[0] != "C13"]

# ---------------------------------------------------------------- DC/DC outputs
# Drawn by hand on the bottom (all four pads through-hole): V9 and the AGND
# return from U9 straight down to U8, side by side, so the top is left clear
# for the isolator's signals crossing on their way to the ADC. C9's ground
# end joins U9's on the bottom too, and U3's ground pin 15 (boxed in by
# DVDD's pin 16 below it) drops through a via under U3's body to C9.
_pp = lambda r, n: [(pcbnew.ToMM(p.GetPosition().x), pcbnew.ToMM(p.GetPosition().y))
                    for p in fps[r].Pads() if p.GetNumber() == n][0]
add_track("V9", _pp("U9", "4"), _pp("U8", "3"), 1, 0.5)
add_track("AGND", _pp("U9", "3"), _pp("U8", "2"), 1, 0.5)
_c9g, _u9g = _pp("C9", "2"), _pp("U9", "3")
add_track("AGND", _c9g, (_c9g[0], _u9g[1] - 1.6), 1, 0.5)
add_track("AGND", (_c9g[0], _u9g[1] - 1.6), _u9g, 1, 0.5)
_u3g = _pp("U3", "15")
_v15 = (25.3, _u3g[1])
add_track("AGND", _u3g, _v15, 0, 0.3)
add_via("AGND", *_v15)
add_track("AGND", _v15, (_v15[0], _c9g[1] - 0.8), 1, 0.3)
add_track("AGND", (_v15[0], _c9g[1] - 0.8), (_v15[0] + 0.8, _c9g[1]), 1, 0.3)
add_track("AGND", (_v15[0] + 0.8, _c9g[1]), _c9g, 1, 0.3)
pad_info["V9"] = [p for p in pad_info["V9"] if (p[0], p[1]) != ("U9", "4")]
ISO_EXEMPT_EXTRA = {"V9": [("U9", "4")], "AGND": [("U9", "3")]}   # for the isolation check
pad_info["AGND"] = [p for p in pad_info["AGND"]
                     if (p[0], p[1]) not in (("U9", "3"), ("C9", "2"), ("U3", "15"))]

# The isolator's CS, SCLK and DIN (pins 12-14) leave to the west and run down
# between U3 and the relays' pin-7 column in three hand-drawn columns, 0.508
# mm apart, so DIN isn't shut in against the pads; below U3 they spread to
# 0.762 mm and end in a staircase, DIN highest, so the router can take each
# one on from the east (it keeps 0.51 mm from other copper).
for _nn, _pin, _k in (("CS_I", "12", 0), ("SCLK_I", "13", 1), ("DIN_I", "14", 2)):
    _a = _pp("U3", _pin)
    _xc, _xs, _ye = (80 + 2 * _k) * G, (80 + 3 * _k) * G, (213 - 3 * _k) * G
    _yj = 44.0 - (_k > 1)          # DIN jogs 1 mm higher, so SCLK's jog clears it
    _pts = [_a, (_xc, _a[1]), (_xc, _yj), (_xs, _yj + _xs - _xc), (_xs, _ye)]
    _pts = [p for k, p in enumerate(_pts) if k == 0 or p != _pts[k - 1]]
    for _p0, _p1 in zip(_pts, _pts[1:]):
        add_track(_nn, _p0, _p1, 0, 0.25)
    pad_info[_nn] = [p if (p[0], p[1]) != ("U3", _pin) else
                     ("U3", _pin, _xs, _ye, "c", (_xs, _ye, 0.13), (0,)) for p in pad_info[_nn]]

# DVDD's LDO end: U8.1 and C6 straight to DVDD's lane via on the bottom,
# under the isolator's signals (the router joins the isolator's end to it)
_u8o = _pp("U8", "1")
add_track("DVDD", _pp("C6", "1"), _u8o, 0, 0.4)
add_track("DVDD", _u8o, (_u8o[0] + 2.45, _YTOP), 1, 0.3)
add_track("DVDD", (_u8o[0] + 2.45, _YTOP), (131 * G, _YTOP), 1, 0.3)     # 0.2 mm past DOUT's via
pad_info["DVDD"] = [p for p in pad_info["DVDD"] if p[0] not in ("U8", "C6")]

# C9's and D5's ground pins are wired on the bottom; on top they reach only
# a scrap of AGND pour, so they join it solid rather than by one spoke
for _r in ("C9", "D5"):
    for _p in fps[_r].Pads():
        if _p.GetNumber() == "2":
            _p.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)

# K1B (K1's contact to R7, the 2-wire link to S+) is fenced in at K1 by K2B
# and the isolator's columns, and the LDO block's links lie across any way
# south on the top, so it runs on the bottom (both ends through-hole): down
# beside the relays' pin-7 column (east of K2.7, 1.5 mm clear of the coil
# tongue), west under the tongue, down x 9.5 beside J8 and under the S+ socket.
_k1b = [_pp("K1", "7"), (20.4, 46.56), (20.4, 54.2), (19.3, 55.3), (11.0, 55.3), (9.5, 56.8),
        (9.5, 86.0), (12.0, 88.5), _pp("R7", "1")]
for _p0, _p1 in zip(_k1b, _k1b[1:]):
    add_track("K1B", _p0, _p1, 1, 0.3)
del pad_info["K1B"]

# The clamp pairs D4 / D2 (BAV199, turned so their AGND pins face west): SM
# runs down past their west side and the isolation keep-out (x 60.5) closes
# the east, so each AGND pin drops through a via just below it to the bottom.
for _r in ("D4", "D2"):
    _g = _pp(_r, "1")
    _v = (_g[0], _g[1] + 1.75)          # 0.2 mm clear of the next diode's pin 3
    add_track("AGND", _g, _v, 0, 0.3)
    add_via("AGND", *_v)
    pad_info["AGND"] = [p if (p[0], p[1]) != (_r, "1") else
                         (_r, "1", _v[0], _v[1], "c", (_v[0], _v[1], 0.13), (0, 1)) for p in pad_info["AGND"]]

# ---------------------------------------------------------------- coil wiring
# Drawn by hand: the tongue is only 10 mm wide, and the coil tracks must nest
# (deepest relay leftmost) to reach the pin-5 column without crossing. U10's
# bottom row (y 28.62) lines up with the relay columns: pin 9 (V+, the 12 V
# coils' supply and the driver's clamp) over the
# pins 3, pin 11 over the pins 5. K3C and K2C come round under U10's body and
# drop through the gaps between pins 10/11 and 9/10.
_c3, _c5 = KX + 5.08, KX + 10.16
_yb = 21.0 + 7.62
_kr = K_ROWS
COIL_TRACKS = {
    "V+": [(_c3, _yb), (_c3, _kr["K2"])],
    "K4C": [(_c5, _yb), (_c5, _kr["K4"])],
    "K1C": [(_c3 + 2.54, _yb), (_c3 + 2.54, _kr["K1"] - 1.27), (_c5 - 1.27, _kr["K1"]), (_c5, _kr["K1"])],
    "K3C": [(_c5 + 2.54, _yb), (_c5 + 2.54, 26.6), (_c5 - 1.27, 26.6), (_c5 - 1.27, _kr["K3"]), (_c5, _kr["K3"])],
    "K2C": [(_c5 + 5.08, _yb), (_c5 + 5.08, 25.4), (_c3 + 1.27, 25.4), (_c3 + 1.27, _kr["K2"]), (_c5, _kr["K2"])],
}
for _n, _pts in COIL_TRACKS.items():
    for _a, _b in zip(_pts, _pts[1:]):
        add_track(_n, _a, _b, 0, width_of(_n))
    if _n == "V+":      # the relays' pins 3 hang off U10 pin 9 now
        pad_info["V+"] = [p for p in pad_info["V+"] if not (p[0].startswith("K") and p[1] == "3")]
    else:
        del pad_info[_n]

ROUTE_ORDER = []
# the reference: Rref's low end straight to REFN0 / AVSS (Kelvin), RT to REFP0
ROUTE_ORDER += ["AGND@ref", "K2B", "FM", "IDAC", "AIN2"]
# Then the isolated supply: V9 straight down from U9 to the LDOs, AGND's
# trunk. The ADC's inputs, reference and AVDD (its lower right-hand pins).
# The relay contacts take the left side of the left column. The isolator's
# four signals come down under its body and turn right below U9; DIN, DOUT
# and then DVDD all reach the ADC's upper right-hand pins along the 2 mm band
# over its top, so they go in that order (DIN innermost). Only the ADC's
# nets may enter the box round it (RESERVE). If anything fails, the
# rip-up loop below promotes it and routes again.
ROUTE_ORDER += ["V9", "AGND@trunk", "SP", "SM", "RT", "AVDD@left", "DVDD", "DOUT", "DIN_I", "SCLK_I", "CS_I"]
ROUTE_ORDER += ["AVDD@right", "T", "K1B", "K2B", "FP", "FM", "BUFIN", "BUFOUT", "OPB"]
ROUTE_ORDER += ["A", "FPJ", "FMJ", "SPJ", "SMJ", "AGND"]
# Pico side (the relay coils are drawn by hand above): the isolator's own
# supply pins (after SPI, which runs straight across from the Pico's pins),
# buzzer, coil supply
ROUTE_ORDER += ["MOSI", "SCK", "CS", "MISO", "3V3@iso", "GND@iso"]
ROUTE_ORDER += ["BUZC", "BZP", "+5V"]
ROUTE_ORDER += ["K1D", "K2D", "K3D", "K4D", "BUZD"]
for n in LED_ROWS:
    ROUTE_ORDER += [f"LDA{n}", f"LED{n}"]
ROUTE_ORDER += RS485_LOCAL_NETS + ["V+"]
ROUTE_ORDER += RS485_LONG_NETS + ["GND@pico", "3V3", "GND"]
ROUTE_ORDER = list(dict.fromkeys(ROUTE_ORDER))
# the bus 12 V first: wide, along the right edge
WID["+12V_BUS"] = 1.5
ROUTE_ORDER = ["+12V_BUS", "PWRLED"] + [n for n in ROUTE_ORDER if n not in ("+12V_BUS", "PWRLED")]
_single = {n for n, p in pad_info.items() if len(p) < 2}
_named = {n.split("@")[0] for n in ROUTE_ORDER}
assert _named | _single >= set(pad_info), set(pad_info) - _named - _single

PICO_GND = [("U1", str(p)) for p in (3, 8, 13, 18, 23, 28, 33, 38)]
REF_GND = [("R9", "1"), ("U2", "8")]
AGND_TRUNK = [("U8", "2"), ("U7", "2")]      # (U9.3 and C9.2 hand-drawn to U8.2)
# "net@part": route only these pads of the net, in this order
AVDD_RIGHT = [("C5", "1"), ("D4", "2"), ("D2", "2"), ("D3", "2"), ("D1", "2")]
SUBSETS = {"AVDD@left": [(p[0], p[1]) for p in pad_info["AVDD"] if (p[0], p[1]) not in AVDD_RIGHT],
           "AVDD@right": AVDD_RIGHT,
           "GND@pico": PICO_GND, "AGND@ref": REF_GND, "AGND@trunk": AGND_TRUNK,
           "3V3@iso": [("U3", "7"), ("U3", "1"), ("C8", "1")], "GND@iso": [("U3", "8"), ("U3", "2"), ("C8", "2")]}


def route_all(order):
    failures.clear()
    for nn in order:
        if nn in SUBSETS:
            base = nn.split("@")[0]
            PAD_FIRST[base] = SUBSETS[nn]
            route_net(base, only=SUBSETS[nn])
            PAD_FIRST[base] = []
        else:
            route_net(nn)
    return list(failures)


# Rip up and retry: when nets fail, tear the routing back to the hand-drawn
# base (fan-out, coil wiring), move the failed nets to the front and route
# again. The poured grounds stay at the back: the pours join what they miss.
POURED = {"GND", "AGND"}
_base_shapes = len(shapes)
_base_items = {t.m_Uuid.AsString() for t in board.GetTracks()}


def rip_up():
    for t in list(board.GetTracks()):
        if t.m_Uuid.AsString() not in _base_items:
            board.Remove(t)
    del shapes[_base_shapes:]


order = list(ROUTE_ORDER)
best = None                # (score: 3 x unrouted signal connections + all failures, -, order)
for attempt in range(int(os.environ.get("ROUTE_TRIES", "8"))):
    fails = route_all(order)
    bad_conn = [f for f in fails if f[0] not in POURED]
    bad = list(dict.fromkeys(n for n, _ in bad_conn))
    print(f"pass {attempt + 1}: {len(fails)} failed connections; nets to promote: {bad}")
    if best is None or 3 * len(bad_conn) + len(fails) < best[0]:
        best = (3 * len(bad_conn) + len(fails), None, list(order))
    if not bad:
        break
    rip_up()
    # a failed net goes to the front with its subsets, in their order
    up = [n for n in order if n.split("@")[0] in bad]
    order = ["AGND@ref"] + up + [n for n in order if n not in up and n != "AGND@ref"]
else:
    # out of passes: route the best order found again
    rip_up()
    order = best[2]
    route_all(order)
print("route order used:", order)

# ---------------------------------------------------------------- pours
# GND on the Pico side, AGND on the isolated side, GUARD (the buffered FP,
# through R14 1k) round the high-impedance front end; each GAP / 2 from the
# boundary.
GUARD_BOX = (15.0, 68.0, 48.0, 104.5)
_BOARD = _rect_poly(0.3, 0.3, W - 0.3, H - 0.3)


def _shrunk(poly):
    p = poly.CloneDropTriangulation()
    p.Inflate(mm(-GAP / 2), pcbnew.CORNER_STRATEGY_CHAMFER_ACUTE_CORNERS, mm(0.01))
    p.BooleanIntersection(_BOARD)
    return p


def _outlines(poly):
    out = []
    for k in range(poly.OutlineCount()):
        assert poly.HoleCount(k) == 0, "pour outline with a hole"
        o = poly.Outline(k)
        out.append([(pcbnew.ToMM(o.CPoint(i).x), pcbnew.ToMM(o.CPoint(i).y)) for i in range(o.PointCount())])
    return out


_pico_poly = _rect_poly(-5, -5, W + 5, H + 5)
_pico_poly.BooleanSubtract(ISO_POLY)
_iso_in = _shrunk(ISO_POLY)
_guard = _iso_in.CloneDropTriangulation()
_guard.BooleanIntersection(_rect_poly(*GUARD_BOX))
_agnd = _iso_in.CloneDropTriangulation()
_agnd.BooleanSubtract(_rect_poly(GUARD_BOX[0] - 0.6, GUARD_BOX[1] - 0.6, GUARD_BOX[2] + 0.6, GUARD_BOX[3] + 0.6))
GROUND_POURS = {"GND": _outlines(_shrunk(_pico_poly)), "AGND": _outlines(_agnd), "GUARD": _outlines(_guard)}

# ---------------------------------------------------------------- finish
SILK_FILE = "silk_ohm1.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())

# ---------------------------------------------------------------- isolation check
# Every copper item (zone fills included) GAP / 2 from the other side's
# region, except where a net leaves its own pad on a part that crosses the gap
# (within EXEMPT of that pad).
_iso_grow = ISO_POLY.CloneDropTriangulation()
_iso_grow.Inflate(mm(GAP / 2 - 0.02), pcbnew.CORNER_STRATEGY_ROUND_ALL_CORNERS, mm(0.005))
_pico_grow = _pico_poly.CloneDropTriangulation()
_pico_grow.Inflate(mm(GAP / 2 - 0.02), pcbnew.CORNER_STRATEGY_ROUND_ALL_CORNERS, mm(0.005))


def _exempt_poly(netname):
    s = pcbnew.SHAPE_POLY_SET()
    for p in pad_info.get(netname, []) + ISO_EXEMPT_EXTRA.get(netname, []):
        fp = fps[p[0]]
        for pad in fp.Pads():
            if pad.GetNumber() == p[1]:
                for L in (pcbnew.F_Cu, pcbnew.B_Cu):
                    if pad.IsOnLayer(L):
                        pad.TransformShapeToPolygon(s, L, mm(EXEMPT + 0.6), mm(0.005), pcbnew.ERROR_INSIDE)
    return s


iso_bad = []
_ex = {}
for t in board.GetTracks():
    nn = t.GetNetname()
    other = _pico_grow if NET_SIDE.get(nn, "pico") == "iso" else _iso_grow
    s = pcbnew.SHAPE_POLY_SET()
    t.TransformShapeToPolygon(s, t.GetLayer() if t.GetClass() == "PCB_TRACK" else pcbnew.F_Cu, 0,
                              mm(0.005), pcbnew.ERROR_OUTSIDE)
    s.BooleanIntersection(other)
    if s.OutlineCount():
        if nn not in _ex:
            _ex[nn] = _exempt_poly(nn)
        s.BooleanSubtract(_ex[nn])
        if s.OutlineCount():
            bb = t.GetBoundingBox()
            iso_bad.append(f"{nn} {t.GetClass()} near ({pcbnew.ToMM(bb.GetCenter().x):.2f}, "
                           f"{pcbnew.ToMM(bb.GetCenter().y):.2f})")
for z in board.Zones():
    if z.GetIsRuleArea():
        continue
    other = _pico_grow if NET_SIDE.get(z.GetNetname(), "pico") == "iso" else _iso_grow
    for L in (pcbnew.F_Cu, pcbnew.B_Cu):
        if z.IsOnLayer(L):
            f = z.GetFilledPolysList(L).CloneDropTriangulation()
            f.BooleanIntersection(other)
            if f.OutlineCount():
                iso_bad.append(f"{z.GetNetname()} pour across the gap on {board.GetLayerName(L)}")
print("ISOLATION:", iso_bad if iso_bad else f"ok ({GAP} mm between the two sides' copper)")
if iso_bad:
    raise SystemExit("isolation check failed")
