# Shared RS485 + 5 V supply block for the Pico boards (io16, tc4, ui2, level16, fresh2,
# bat1, ac2, dc3, ohm1, tach2).
#
# exec'd by their build scripts after their own PARTS list is set up (needs
# RV and CD3 from the script).  Positions are the series standard - see
# ../BOARD_SERIES.md, "RS485".
#
# RS485 (right edge, below the IN header):
#   U4  socket for the RS485 plug-in module (../rs485mod/): two 1x4 female
#       headers (square 0.64 mm pins, 1.0 mm holes) on the DIP-8 pattern.
#       The module carries the whole transceiver circuit: THVD2410 (3.3 V, A / B
#       +-70 V), its pull-up / pull-down and decoupling, the TERM and BIAS
#       jumpers and an SM24CANB TVS on A/B (module v2). Standard 8-pin transceiver pinout: 1 RO -> RX485, 2 RE# and
#       3 DE <- DE485, 4 DI <- TX485, 5 GND, 6 A, 7 B, 8 3V3. The module
#       covers U4 pin 1 + (-1.4 .. 22.0, -1.4 .. 14.8) mm, less a notch at
#       x > 17.0, y < -0.4: U4's courtyard is that outline, so DRC keeps
#       every other part out from under it.
#   J6, J7  JST-XH, wired straight through: 1 = A, 2 = B, 3 = GND, and with
#       BUS_POWER set (series standard since 2026-12-06) 4-pin, 4 = +12 V, so
#       one cable daisy-chains power and the bus.  BUS_POWER = True: the tabs
#       go and F80 (PTC, per board) feeds D80 from the bus's 12 V.
#       BUS_POWER = "thru": pins 3 and 4 only J6 -> J7, the tabs stay; the
#       board's GND joins pin 3 through F81 (PTC, at GND_PTC_POS).  BUS_POWER
#       False (3-pin) is kept for old boards only.  The board
#       sets BUS_POWER_POS = {"F80": (x, y, rot), "D80": (x, y, rot)} and
#       BUS_PTC = its PTC's part number (hold at 60 C at least 1.25 x the
#       board's maximum, BUS_MAX, both printed on the back).  4 pins, not 5: two 5-pin housings
#       with their finger room don't fit between the IN header and the
#       corner standoff.
#       With BUS_POWER = "thru" (boards that draw too much for the bus's 3 A:
#       io16, tc4, ui2, bat1): the same 4-pin connectors, pin 4 only passed
#       from J6 to J7 so the chain's cable is the same everywhere; the board
#       keeps its 12 V tabs and takes nothing from pin 4.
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
#
# Power LED (optional fit, 2026-12-06): D90 3 mm LED + R90 2k2 from V+, on
# when 12 V reaches the board (tabs or bus), not from USB alone. About
# 4.4 mA: leave it off where the board's own draw matters (bat1). The board
# sets PWR_LED_AT = (x, y): D90's pad 1 there, R90 (upright) 4.0 mm below,
# both pads to the right; or PWR_LED_POS = {"D90": (x, y, rot), "R90": ...}.
# PWR_LED_SILK = (x, y[, rot]) moves the "PWR" label (default: below R90).

DIP8 = ("Package_DIP", "DIP-8_W7.62mm_Socket")      # U4: the RS485 module plugs in
# U4 is two 1x4 female headers: their square 0.64 mm tails need 1.0 mm holes
PAD_DRILL = dict(globals().get("PAD_DRILL", {}), U4=1.0)
JST3 = ("Connector_JST", "JST_XH_B3B-XH-A_1x03_P2.50mm_Vertical")
R78E = ("Converter_DCDC", "Converter_DCDC_RECOM_R-78E-0.5_THT")   # also fits R-78E5.0-1.0
DO41V = ("Diode_THT", "D_DO-41_SOD81_P2.54mm_Vertical_AnodeUp")

# U4 pin 1. The series spot is below the right-edge bank, beside J6 / J7; a
# board whose right side is full sets RS485_AT = (x, y) to move the module
# (J6 / J7 stay at their standard spot; A / B just run further)
RS485_X, RS485_Y = globals().get("RS485_AT", (64.5, 60.0))
# bus connectors on the right edge, 16 mm apart, clear of the corner standoff
JST_X, J6_Y, J7_Y = 95.5, 63.0, 79.0   # pin 1 of each bus connector
BUS_POWER = globals().get("BUS_POWER", False)
assert BUS_POWER in (False, True, "thru"), BUS_POWER
BUS_FEED = BUS_POWER is True             # this board runs from pin 4
if BUS_POWER:
    # 4-pin housings are 2.5 mm longer: J6 just below the IN header's 4 mm
    # pull room, J7 3 mm below J6, its finger room just above the standoff
    J6_Y, J7_Y = 60.7, 77.2
    JST4 = ("Connector_JST", "JST_XH_B4B-XH-A_1x04_P2.50mm_Vertical")
    # a pass-through board keeps its tabs: pin 3 is passed on too (GND_BUS),
    # and the board's GND joins it only through F81, so a board whose J50 GND
    # wire comes off can't send its load current down the bus cable
    _BUS = (JST4, {"1": "RS_A", "2": "RS_B", "3": "GND_BUS" if BUS_POWER == "thru" else "GND",
                   "4": "+12V_BUS"})
else:
    _BUS = (JST3, {"1": "RS_A", "2": "RS_B", "3": "GND"})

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
    ("J6", _BUS[0], "RS485", (JST_X, J6_Y), 270, dict(_BUS[1])),
    ("J7", _BUS[0], "RS485", (JST_X, J7_Y), 270, dict(_BUS[1])),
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
if BUS_FEED:
    # 12 V from the bus connectors (pin 4, straight through J6 -> J7): a PTC
    # per board, so a fault here trips this board, not the chain's fuse
    # radial PTC: Bourns MF-R025 / MF-R040 bodies are 7.4 x 3.1 mm, 12.7-13.7 mm
    # tall, 5.1 mm leads (datasheet); the 7.5 x 4.4 mm disc outline covers them
    # MF-R050 is 7.9 x 3.1 mm, 13.7 mm tall: the 8.0 x 5.0 mm outline
    PTC5 = ("Capacitor_THT", "C_Disc_D8.0mm_W5.0mm_P5.00mm" if BUS_PTC == "MF-R050"
            else "C_Disc_D7.5mm_W4.4mm_P5.00mm")
    _f, _d = BUS_POWER_POS["F80"], BUS_POWER_POS["D80"]
    PARTS += [
        ("F80", PTC5, BUS_PTC, _f[:2], _f[2], {"1": "+12V_BUS", "2": "+12V_IN"}),
        ("D80", D201V, "1N5822", _d[:2], _d[2], {"1": "V+", "2": "+12V_IN"}),
    ]
else:
    PARTS += [
        ("J50", QC_TAB, "GND IN", (5.0, TAB_Y), 0, {"1": "GND"}),
        ("J5", QC_TAB, "+12V IN", (17.0, TAB_Y), 0, {"1": "+12V_IN"}),
        ("D80", D201V, "1N5822", (31.4, 16.0), 90, {"1": "V+", "2": "+12V_IN"}),
    ]
    if BUS_POWER == "thru":
        # board GND -> F81 PTC -> the bus cable's GND (J6 / J7 pin 3). The
        # RS485 reference needs no current; with J50 off, the load current
        # trips F81 instead of running over the 22 AWG wire and XH contacts.
        # The board sets GND_PTC_POS = (x, y, rot); MF-R040 like the bus-fed F80s
        _g = GND_PTC_POS
        PARTS += [("F81", ("Capacitor_THT", "C_Disc_D7.5mm_W4.4mm_P5.00mm"), "MF-R040",
                   _g[:2], _g[2], {"1": "GND", "2": "GND_BUS"})]

if "PWR_LED_AT" in globals() or "PWR_LED_POS" in globals():
    _x, _y = globals().get("PWR_LED_AT", (0, 0))
    _pl = {"D90": (_x, _y, 0), "R90": (_x, _y + 4.0, 0)}
    _pl.update(globals().get("PWR_LED_POS", {}))
    PARTS += [
        ("D90", ("LED_THT", "LED_D3.0mm"), "PWR", _pl["D90"][:2], _pl["D90"][2], {"1": "GND", "2": "PWRLED"}),
        ("R90", ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical"), "2k2",
         _pl["R90"][:2], _pl["R90"][2], {"1": "V+", "2": "PWRLED"}),
    ]
    PWR_LED = _pl
else:
    PWR_LED = None

RS485_LOCAL_NETS = (["+12V_BUS"] if BUS_POWER else []) + (["GND_BUS"] if BUS_POWER == "thru" else []) + (["PWRLED"] if PWR_LED else []) + ["+12V_IN", "RS_A", "RS_B", "VIN", "+5V", "VSYS"]
RS485_LONG_NETS = ["RX485", "TX485", "DE485"]
