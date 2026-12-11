"""GPIB1: GPIB-to-Ethernet SCPI bridge for a Keysight / HP 3458A, built around
a WIZnet W5500-EVB-Pico2 (RP2350 + W5500 + RJ45). A lab board on the series
outline (BOARD_SERIES.md section 1); its exceptions to the series rules are in
README.md, the circuit in DESIGN.md.

  - J1 GPIB: L-com CIB24SRA right-angle receptacle on the top edge (the rear
    panel, with the module's RJ45 beside it)
  - U2 SN75160B (data), U3 SN75161B (control): terminal side toward the module,
    bus side toward J1; DC (U3 11) and PE (U2 11) tied to GND
  - RN1, RN2: 8 x 470R between the GPIOs and the transceivers; RN3: 10k
    pull-ups to 3V3 on the control lines (all false while the Pico boots)
  - GP0-7 = control (REN IFC NDAC NRFD DAV EOI ATN SRQ), GP8-15 = data
    (DIO1-8), GP22 = TE, GP26 / GP27 = TX / RX LEDs, GP28 = +5V sense
  - J5 / J50 12 V tabs (right edge, series 1287-ST) -> D1 1N5822 -> U4 R-78E5.0-0.5 -> +5V for the
    transceivers, and through D2 1N5819 to the module's VSYS
  - J1's shell and contact 12 -> R7 1M || C7 10n -> GND; JP1 shorts it

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_gpib1.py
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "gpib1.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")
RVS = os.path.join(HERE, "..", "lib", "rv_series")

W, H = 99.5, 99.5
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

MODULE = (RVS, "RaspberryPi_Pico_W5500-EVB-Pico2_THT")
GPIB = (RVS, "IEEE488_L-com_CIB24SRA_Horizontal")
DIP20S = ("Package_DIP", "DIP-20_W7.62mm_Socket")
DIP16 = ("Package_DIP", "DIP-16_W7.62mm")
SIP9 = ("Resistor_THT", "R_Array_SIP9")
QC_TAB = (RVS, "Keystone_1287-ST_QuickFit_6.35mm_Vertical")
R78E = ("Converter_DCDC", "Converter_DCDC_RECOM_R-78E-0.5_THT")
D201V = ("Diode_THT", "D_DO-201AD_P5.08mm_Vertical_AnodeUp")
DO41V = ("Diode_THT", "D_DO-41_SOD81_P2.54mm_Vertical_AnodeUp")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
CD6 = ("Capacitor_THT", "C_Disc_D6.0mm_W4.4mm_P5.00mm")   # 10u X7R radial MLCC, 5.5 x 4 mm
LED3 = ("LED_THT", "LED_D3.0mm")
HDR2 = ("Connector_PinHeader_2.54mm", "PinHeader_1x02_P2.54mm_Vertical")
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")

# ---- names ---------------------------------------------------------------------
DATA = [f"DIO{k}" for k in range(1, 9)]
# control lines in GPIO order GP0..GP7 (U3's terminal pins 19..12, bottom to top)
CTRL = ["REN", "IFC", "NDAC", "NRFD", "DAV", "EOI", "ATN", "SRQ"]
CTRL_U3 = {"REN": 2, "IFC": 3, "NDAC": 4, "NRFD": 5, "DAV": 6, "EOI": 7, "ATN": 8, "SRQ": 9}
# each line: bus side = its GPIB name, terminal side = NAME_T, GPIO side = NAME_G

# ---- module: Pico 2 pinout ------------------------------------------------------------
PICO_GP = {0: 1, 1: 2, 2: 4, 3: 5, 4: 6, 5: 7, 6: 9, 7: 10, 8: 11, 9: 12, 10: 14, 11: 15,
           12: 16, 13: 17, 14: 19, 15: 20, 22: 29, 26: 31, 27: 32, 28: 34}
pico = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
for g, n in enumerate(CTRL):
    pico[str(PICO_GP[g])] = n + "_G"
for k, n in enumerate(DATA):
    pico[str(PICO_GP[8 + k])] = n + "_G"
pico.update({str(PICO_GP[22]): "TE", str(PICO_GP[26]): "LED_TX", str(PICO_GP[27]): "LED_RX",
             str(PICO_GP[28]): "SENSE5", "36": "3V3", "39": "VSYS"})

# module: rotated 180 so the RJ45 end sits on the top edge (it stands about
# 5 mm past it) and pins 1-20 (GP0-15) face the transceivers. Pin 1 at the
# origin; the module's outline runs from 4.37 mm below pin 1 to 75.63 mm above.
MOD_X, MOD_Y = 27.94, 75.692
U1_GP_Y = {g: MOD_Y - 2.54 * (PICO_GP[g] - 1) for g in range(16)}

# ---- U2 SN75160B (data): DIP-20 rotated 180, pin 1 bottom right ------------------------
#   bus column (pins 1-10) x = UX, terminal column (11-20) x = UX - 7.62
UX = 55.88
U2_Y, U3_Y = 50.292, 78.74
u2 = {"1": "TE", "10": "GND", "11": "GND", "20": "+5V"}      # 11 = PE: open-collector
for k in range(1, 9):
    u2[str(k + 1)] = DATA[k - 1]                              # B1-B8
    u2[str(20 - k)] = DATA[k - 1] + "_T"                      # D1-D8
u3 = {"1": "TE", "10": "GND", "11": "GND", "20": "+5V"}      # 11 = DC: always the controller
for n, p in CTRL_U3.items():
    u3[str(p)] = n                                            # bus
    u3[str(21 - p)] = n + "_T"                                # terminal: 19 REN .. 12 SRQ

# ---- RN1 / RN2: 8 x 470R isolated, resistor r = pin r (GPIO side) to pin 17 - r ----
RN_X = 35.56
RN1_Y, RN2_Y = 29.972, 58.42
rn1, rn2 = {}, {}
for r in range(1, 9):
    d = DATA[8 - r]                    # top row = DIO8 (GP15) ... bottom = DIO1 (GP8)
    rn1[str(r)], rn1[str(17 - r)] = d + "_G", d + "_T"
    c = CTRL[8 - r]                    # top row = SRQ (GP7) ... bottom = REN (GP0)
    rn2[str(r)], rn2[str(17 - r)] = c + "_G", c + "_T"
rn3 = {"1": "3V3"}
for r in range(1, 9):
    rn3[str(r + 1)] = CTRL[8 - r] + "_G"

# ---- J1 GPIB --------------------------------------------------------------------------
J1_X = 61.976
j1 = {"MP": "SHIELD", "12": "SHIELD", "5": "EOI", "6": "DAV", "7": "NRFD", "8": "NDAC",
      "9": "IFC", "10": "SRQ", "11": "ATN", "17": "REN"}
for k in range(1, 5):
    j1[str(k)] = f"DIO{k}"
    j1[str(12 + k)] = f"DIO{k + 4}"
for p in range(18, 25):
    j1[str(p)] = "GND"

# ---- power -----------------------------------------------------------------------------
# 12 V tabs: blades along x, so the receptacles are pinched from above and
# below; 13 mm apart, 6 mm grip room between them
TAB_X, TAB_Y = 91.0, (34.0, 47.0)    # J5 +12V, J50 GND
# 5 V supply in the lower right, away from the GPIB tracks (NET_KEEPOUT below)
PSU_X, PSU_Y = 71.12, 71.12           # U4 pin 1; body toward the top edge
CAP_Y = 76.2
LED_X, LR_X = 2.286, 6.096            # left edge, beside the module

PARTS = [
    ("U1", MODULE, "W5500-EVB-Pico2", (MOD_X, MOD_Y), 180, pico),
    ("J1", GPIB, "CIB24SRA", (J1_X, 0.0), 0, j1),
    ("U2", DIP20S, "SN75160BN", (UX, U2_Y), 180, u2),
    ("U3", DIP20S, "SN75161BN", (UX, U3_Y), 180, u3),
    ("RN1", DIP16, "470R x8 isolated", (RN_X, RN1_Y), 0, rn1),
    ("RN2", DIP16, "470R x8 isolated", (RN_X, RN2_Y), 0, rn2),
    ("RN3", SIP9, "10k x8 bussed", (32.004, RN2_Y - 2.54), 270, rn3),
    ("C4", CD3, "100n", (41.91, 52.578), 0, {"1": "+5V", "2": "GND"}),
    ("C5", CD3, "100n", (45.72, 82.55), 0, {"1": "+5V", "2": "GND"}),
    ("R1", RV, "2k2", (59.69, 53.34), 0, {"1": "TE", "2": "GND"}),
    # 12 V in
    ("J5", QC_TAB, "+12V IN", (TAB_X, TAB_Y[0]), 90, {"1": "+12V_IN"}),
    ("J50", QC_TAB, "GND IN", (TAB_X, TAB_Y[1]), 90, {"1": "GND"}),
    ("D1", D201V, "1N5822", (85.09, 62.23), 0, {"1": "VIN", "2": "+12V_IN"}),
    # 12 V power-on LED, beside the tabs: VIN (after D1) -> R4 2k2 -> D3
    ("D3", LED3, "12V", (78.74, 54.61), 90, {"1": "GND", "2": "PWR_A"}),
    ("R4", RV, "2k2", (82.55, 54.61), 90, {"1": "VIN", "2": "PWR_A"}),
    ("U4", R78E, "R-78E5.0-0.5", (PSU_X, PSU_Y), 0, {"1": "VIN", "2": "GND", "3": "+5V"}),
    ("C1", CD3, "1u", (PSU_X - 2.54, CAP_Y), 0, {"1": "VIN", "2": "GND"}),
    ("C2", CD3, "100n", (PSU_X + 2.54, CAP_Y), 0, {"1": "+5V", "2": "GND"}),
    ("C3", CD6, "10u", (PSU_X + 7.62, CAP_Y), 0, {"1": "+5V", "2": "GND"}),
    ("D2", DO41V, "1N5819", (7.62, 86.36), 0, {"1": "VSYS", "2": "+5V"}),
    # LEDs and the 5 V sense divider: left edge, beside the module's GP26-28
    ("D4", LED3, "TX", (LED_X, 48.26), 90, {"1": "GND", "2": "TX_A"}),
    ("R5", RV, "1k", (LR_X, 48.26), 90, {"1": "LED_TX", "2": "TX_A"}),
    ("D5", LED3, "RX", (LED_X, 55.88), 90, {"1": "GND", "2": "RX_A"}),
    ("R6", RV, "1k", (LR_X, 55.88), 90, {"1": "LED_RX", "2": "RX_A"}),
    ("R2", RV, "10k", (LR_X, 64.77), 90, {"1": "+5V", "2": "SENSE5"}),
    ("R3", RV, "10k", (LED_X, 64.77), 90, {"1": "GND", "2": "SENSE5"}),
    ("C6", CD3, "100n", (LED_X, 69.85), 0, {"1": "SENSE5", "2": "GND"}),
    # shield: right of J1
    ("R7", RV, "1M", (93.98, 13.97), 90, {"1": "SHIELD", "2": "GND"}),
    ("C7", CD3, "10n", (97.282, 13.97), 90, {"1": "SHIELD", "2": "GND"}),
    ("JP1", HDR2, "SHIELD-GND", (93.98, 19.05), 0, {"1": "SHIELD", "2": "GND"}),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())

# the module's pins must match its GPIO table (pin 1 = GP0 at the bottom)
for g in range(16):
    pad = [p for p in fps["U1"].Pads() if p.GetNumber() == str(PICO_GP[g])][0]
    assert abs(pcbnew.ToMM(pad.GetPosition().y) - U1_GP_Y[g]) < 0.01, g

PAD_FIRST = {}
# keep every GPIB track (bus and terminal side) clear of the switching regulator,
# its input diode and capacitors
GPIB_NETS = set(DATA + CTRL) | {n + "_T" for n in DATA + CTRL} | {n + "_G" for n in DATA + CTRL}
NET_KEEPOUT = [(GPIB_NETS, (63.5, 56.5, 97.5, 82.5))]
# nothing but a tab's own net under its blade: pushing a receptacle on and off
# presses the blade into the board, and once the mask wears through a track
# there shorts to it (the blade's base, 8 x 3.2 mm, plus 0.5 mm)
_ALL_NETS = {n for prt in PARTS for n in prt[5].values()}
for _ref, _y in (("J5", TAB_Y[0]), ("J50", TAB_Y[1])):
    _own = [prt for prt in PARTS if prt[0] == _ref][0][5]["1"]
    NET_KEEPOUT.append((_ALL_NETS - {_own}, (TAB_X - 4.5, _y - 2.1, TAB_X + 4.5, _y + 2.1)))
WID.update({"+12V_IN": 1.0, "VIN": 1.0, "+5V": 0.8, "VSYS": 0.6, "GND": 1.0, "3V3": 0.5,
            "SHIELD": 0.5})
ROUTE_ORDER = ["+12V_IN", "VIN"]
# terminal side first: short straight links RN -> transceiver
ROUTE_ORDER += [n + "_T" for n in DATA + CTRL]
ROUTE_ORDER += [n + "_G" for n in DATA + CTRL]
ROUTE_ORDER += ["SHIELD"] + DATA + CTRL
ROUTE_ORDER += ["TE", "LED_TX", "LED_RX", "TX_A", "RX_A", "PWR_A", "SENSE5",
                "+5V", "VSYS", "3V3", "GND"]
ROUTE_ORDER = list(dict.fromkeys(ROUTE_ORDER))
assert set(ROUTE_ORDER) >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)
for nn in ROUTE_ORDER:
    route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- finish
STITCH_KEEPOUT = [(16.0, 84.5, 50.0, 97.5)]     # under the back notes
SILK_FILE = "silk_gpib1.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())
