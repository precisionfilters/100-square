# Shared RS485 + 5 V supply block for the Pico boards (io16, tc4, ui2, level8,
# bat1, ac2, dc3, ohm1, tach2).
#
# exec'd by their build scripts after their own PARTS list is set up (needs
# RV and CD3 from the script).  Positions are the series standard - see
# ../BOARD_SERIES.md, "RS485".
#
# RS485 (right edge, below the IN header):
#   U4  socket for the RS485 plug-in module (../rs485mod/): two 1x4 female
#       headers (square 0.64 mm pins, 1.0 mm holes) on the DIP-8 pattern.
#       The module carries the whole transceiver circuit: SP3485 (3.3 V), its
#       pull-up / pull-down and decoupling, the TERM and BIAS jumpers and an
#       SM712 TVS on A/B. Standard 8-pin transceiver pinout: 1 RO -> RX485, 2 RE# and
#       3 DE <- DE485, 4 DI <- TX485, 5 GND, 6 A, 7 B, 8 3V3. The module
#       covers U4 pin 1 + (-1.4 .. 22.0, -1.4 .. 14.8) mm, less a notch at
#       x > 17.0, y < -0.4: U4's courtyard is that outline, so DRC keeps
#       every other part out from under it.
#   J6, J7  JST-XH 3-pin, wired straight through: 1 = A, 2 = B, 3 = GND
#
# 5 V supply (top edge, right of the Pico, next to its VSYS pin):
#   V+ -> D81 1N4001 (reverse protection) -> U5 R-78E5.0-0.5 -> D82 1N5819
#   -> VSYS.  U5 is RECOM's switching 7805 replacement (7805 pinout, 0.5 A,
#   11.6 x 8.5 x 10.4 mm, about half a TO-220's height, runs cool, and draws
#   about half the 12 V current of a 7805 for the same load).  It stands with
#   its body toward the top edge, pins 8 mm in; D81, C81, D82, C82 in one row
#   under it.  C81 1u on its input, C82 100n on its output.  The Pico's own
#   Schottky diode ORs VSYS with USB VBUS, so USB and 12 V can both be on.
#
# 12 V input (series standard, BOARD_SERIES.md section 3; replaces any "J5"
# the board script listed):
#   J50 GND and J5 +12V: Keystone 1287-ST 6.35 mm quick-connect tabs, blades
#   along Y, at (5.0, 14.0) and (17.0, 14.0)
#   D80 1N5822 Schottky in series: +12V_IN -> V+, so a reversed supply is
#   blocked for the whole board (output banks included)

DIP8 = ("Package_DIP", "DIP-8_W7.62mm_Socket")      # U4: the RS485 module plugs in
# U4 is two 1x4 female headers: their square 0.64 mm tails need 1.0 mm holes
PAD_DRILL = dict(globals().get("PAD_DRILL", {}), U4=1.0)
JST3 = ("Connector_JST", "JST_XH_B3B-XH-A_1x03_P2.50mm_Vertical")
R78E = ("Converter_DCDC", "Converter_DCDC_RECOM_R-78E-0.5_THT")   # also fits R-78E5.0-1.0
DO41V = ("Diode_THT", "D_DO-41_SOD81_P2.54mm_Vertical_AnodeUp")

RS485_X, RS485_Y = 64.5, 60.0          # U4 pin 1
# bus connectors on the right edge, 16 mm apart, clear of the corner standoff
JST_X, J6_Y, J7_Y = 95.5, 63.0, 79.0   # pin 1 of each bus connector

# 5 V supply: top edge, right of the Pico (next to its VSYS pin). A board
# that needs another arrangement sets PSU_POS = {ref: (x, y, rot)} and
# PSU_SILK = {label: (x, y)} before exec'ing this file.
# U5's body reaches 6.8 mm behind its pins (toward the top edge) and 2.3 mm
# in front; its courtyard is x -3.6..+8.6 from pin 1.
PSU_X, PSU_Y = globals().get("PSU_ORIGIN", (63.5, 8.0))     # U5 pin 1
_ROW = PSU_Y + 4.8                                          # D81 C81 D82 C82
_psu = {
    "U5": (PSU_X, PSU_Y, 0),
    "D81": (PSU_X + 0.4, _ROW, 180),
    "C81": (PSU_X + 3.4, _ROW, 0),
    "D82": (PSU_X + 11.4, _ROW, 180),
    "C82": (PSU_X + 14.4, _ROW, 0),
}
_psu.update(globals().get("PSU_POS", {}))
PSU_SILK_POS = {"4001": (PSU_X - 0.7, _ROW + 2.9), "1u": (PSU_X + 4.65, _ROW + 2.9),
                "5819": (PSU_X + 10.3, _ROW + 2.9), "100n": (PSU_X + 15.65, _ROW + 2.9),
                "Pico 5V": (PSU_X + 2.54, PSU_Y - 4.0)}   # (x, y[, rotation]); on U5's body
PSU_SILK_POS.update(globals().get("PSU_SILK", {}))

# the RS485 module's outline, relative to U4 pin 1 (rs485mod/build_rs485mod.py)
RS485_MOD_OUTLINE = [(-1.4, -1.4), (17.0, -1.4), (17.0, -0.4), (22.0, -0.4),
                     (22.0, 14.8), (-1.4, 14.8)]

PARTS += [
    # socket for the RS485 module (the module plugs in; it is its own board)
    ("U4", DIP8, "RS485MOD", (RS485_X, RS485_Y), 0,
     {"1": "RX485", "2": "DE485", "3": "DE485", "4": "TX485",
      "5": "GND", "6": "RS_A", "7": "RS_B", "8": "3V3"}),
    ("J6", JST3, "RS485", (JST_X, J6_Y), 270, {"1": "RS_A", "2": "RS_B", "3": "GND"}),
    ("J7", JST3, "RS485", (JST_X, J7_Y), 270, {"1": "RS_A", "2": "RS_B", "3": "GND"}),
    # 5 V supply so the Pico runs from 12 V without USB
    ("U5", R78E, "R-78E5.0-0.5", _psu["U5"][:2], _psu["U5"][2], {"1": "VIN", "2": "GND", "3": "+5V"}),
    ("D81", DO41V, "1N4001", _psu["D81"][:2], _psu["D81"][2], {"1": "VIN", "2": "V+"}),
    ("C81", CD3, "1u", _psu["C81"][:2], _psu["C81"][2], {"1": "VIN", "2": "GND"}),
    ("D82", DO41V, "1N5819", _psu["D82"][:2], _psu["D82"][2], {"1": "VSYS", "2": "+5V"}),
    ("C82", CD3, "100n", _psu["C82"][:2], _psu["C82"][2], {"1": "+5V", "2": "GND"}),
]

# 12 V input: two tabs + the reverse-polarity diode (see the header). The
# tabs are 12 mm apart with 6 mm of finger room beside each receptacle; the
# diode sits beyond J5's finger room.
QC_TAB = (os.path.join(HERE, "..", "lib", "rv_series"), "Keystone_1287-ST_QuickFit_6.35mm_Vertical")
D201V = ("Diode_THT", "D_DO-201AD_P5.08mm_Vertical_AnodeUp")
TAB_Y = 14.0
PARTS = [p for p in PARTS if p[0] != "J5"]
PARTS += [
    ("J50", QC_TAB, "GND IN", (5.0, TAB_Y), 0, {"1": "GND"}),
    ("J5", QC_TAB, "+12V IN", (17.0, TAB_Y), 0, {"1": "+12V_IN"}),
    ("D80", D201V, "1N5822", (31.4, 16.0), 90, {"1": "V+", "2": "+12V_IN"}),
]

RS485_LOCAL_NETS = ["+12V_IN", "RS_A", "RS_B", "VIN", "+5V", "VSYS"]
RS485_LONG_NETS = ["RX485", "TX485", "DE485"]
