"""AC2: AC power monitor for a 120/240 V split-phase service (two 120 V legs,
L1 and L2, plus neutral; e.g. RV 50 A shore power), up to 50 A per leg, built
around a Raspberry Pi Pico (RP2040).

Mains section (bottom left, inside the isolation boundary):
  - J1 L1, J2 N, J3 L2: Keystone 1287-ST 6.35 mm tabs, for fully insulated
    receptacles on 18 AWG taps, each hot tap fused at the panel end
  - per leg: 2 x 1.1 M (high-voltage axial, e.g. Vishay VR25) + 10 k sense
    resistor to N -> 1 nF -> U2 / U3 AMC3330 (reinforced isolated amplifier
    with its own isolated DC/DC). 120 V rms -> 0.77 V peak; linear to about
    150 V rms (1 V), clips at about 195 V rms
  - each AMC3330's high-side decoupling (TI's recommended values, through-hole
    discs next to the pins): DCDC_OUT/HLDO_IN 1 u + 1 n, HLDO_OUT 100 n + 1 n, all to N
  - a routed slot under each AMC3330; mains copper stays inside MAINS_BOX and
    low-voltage copper (and the GND pour) outside LV_KEEPOUT, 6 mm apart

Low-voltage side:
  - AMC3330 outputs OUTP/OUTN (gain 2, 1.44 V common mode) straight to U6
    MCP3208 CH0-CH3 (12-bit SPI ADC, SPI1 on GP26/27/28, CS GP22)
  - J10 CT1, J11 CT2: JST-XH 3-pin on the right edge (the RS485 connector;
    1 = CT tip, 2 = CT sleeve, 3 = GND for a shield) for clamp-on CTs with a
    1 V output (e.g.
    SCT-013-050, 50 A : 1 V): tip -> 10 k -> ADC -> 15 k -> VMID, sleeve ->
    VMID, 10 n to GND. 70 A rms -> 1.19 V peak at the ADC
  - U7 LM4040-2.5 reference, TO-92 (VREF, from VSYS through 3.3 k); VMID =
    VREF / 2
    (22 k / 22 k + 10 u)
  - CH6: V+ through 47 k / 10 k (supply monitor); CH7: GND
  - AMC3330 DIAG -> GP6, GP7 (10 k pull-ups); LEDs L1, L2, FAULT on GP10-12
  - RS485 (Modbus RTU) and 5 V supply: shared block ../lib/pico_rs485_block.py,
    U5 = R-78E5.0-0.5 switcher (series standard; the AMC3330s draw up to 82 mA)

Run with KiCad's bundled Python:
    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" build_ac2.py
"""
import heapq
import math
import os

import numpy as np
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "ac2.kicad_pcb")
LIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0",
                   "share", "kicad", "footprints")
SERIES = os.path.join(HERE, "..", "lib", "rv_series")

W, H = 99.5, 99.5
mm = pcbnew.FromMM


def P(x, y):
    return pcbnew.VECTOR2I(mm(float(x)), mm(float(y)))


board = pcbnew.BOARD()

PICO = ("Module", "RaspberryPi_Pico_Common_THT")
DIP16 = ("Package_DIP", "DIP-16_W7.62mm_Socket")
DWE16 = (SERIES, "TI_DWE0016A_SOIC-16W_7.5x10.3mm_P1.27mm_HV_HandSolder")   # BOARD_SERIES.md 3a
TO92 = ("Package_TO_SOT_THT", "TO-92_Inline_Wide")
RV = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P2.54mm_Vertical")
RH = ("Resistor_THT", "R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal")   # mains divider
CD3 = ("Capacitor_THT", "C_Disc_D3.0mm_W1.6mm_P2.50mm")
CD6 = ("Capacitor_THT", "C_Disc_D6.0mm_W4.4mm_P5.00mm")   # 10u 50 V X7R radial MLCC (no electrolytics)
LED3 = ("LED_THT", "LED_D3.0mm")
QC = (SERIES, "Keystone_1287-ST_QuickFit_6.35mm_Vertical")
JST3 = ("Connector_JST", "JST_XH_B3B-XH-A_1x03_P2.50mm_Vertical")   # as RS485 J6 / J7
HOLE = ("MountingHole", "MountingHole_3.2mm_M3")

# ---- isolation boundary -------------------------------------------------------
# Mains copper only inside MAINS_BOX; low-voltage copper (tracks, vias, pour)
# never inside LV_KEEPOUT, which is MAINS_BOX grown by 6 mm. The AMC3330s
# straddle the gap: their pad rows are 8.1 mm apart (TI's HV land pattern).
YB = 66.0                                    # AMC3330 centre line
MAINS_BOX = (13.0, YB + 3.0, 55.0, H)        # x0, y0, x1, y1
LV_KEEPOUT = (7.0, YB - 3.0, 61.0, H)
# (1 mm strips under each AMC3330 body, between its pads and the boundary,
# carry N on the mains side and LDO_OUT -> DCDC_IN on the low side)
AMC_X = (22.0, 45.0)
SLOT_HALF = (4.9, 0.5)                       # routed slot under each AMC3330 (inside its body)
HV_NETS = {"L1", "L1A", "L2", "L2A"}         # up to 170 V peak to N, 340 V L1-L2
MAINS_NETS = HV_NETS | {"N", "VS1", "VS2", "HDC1", "HDC2", "HLDO1", "HLDO2"}
HV_CLR = 1.5                                 # extra clearance around HV copper

# ---- Pico pin map -----------------------------------------------------------
pico_nets = {str(p): "GND" for p in (3, 8, 13, 18, 23, 28, 33, 38)}
pico_nets.update({
    "9": "DIAG1", "10": "DIAG2",                     # GP6, GP7
    "14": "LED1", "15": "LED2", "16": "LED3",        # GP10-12: L1, L2, FAULT
    "21": "DE485", "22": "RX485", "24": "TX485",     # GP16, GP17, GP18
    "29": "ADC_CS",                                  # GP22
    "31": "ADC_SCK", "32": "ADC_MOSI", "34": "ADC_MISO",   # GP26-28 = SPI1
    "36": "3V3", "39": "VSYS",
})


def amc(n):
    """AMC3330 pins for leg n (1 or 2)."""
    return {"1": f"HDC{n}", "2": "N", "3": f"HDC{n}", "5": f"HLDO{n}", "6": f"VS{n}",
            "7": "N", "8": "N", "9": "GND", "10": f"V{n}N", "11": f"V{n}P", "12": "3V3",
            "13": f"LDO{n}", "14": f"DIAG{n}", "15": "GND", "16": f"LDO{n}"}


def cap_hi(x, sig):          # high-side disc, vertical: signal at the top (AMC side), N below
    return (x, 77.2), 90, {"2": sig, "1": "N"}


def cap_lo(x, sig):          # low-side disc, vertical: signal at the bottom (AMC side), GND on top
    return (x, 57.9), 90, {"1": sig, "2": "GND"}


ROW1, ROW2 = 80.6, 84.2      # mains divider rows
TAB_MAINS_Y = 91.5
JX = 95.5                    # CT connectors: JST-XH, pins on the RS485 connectors' line
J10_Y, J11_Y = 27.0, 45.0    # pin 2 (CT sleeve) of each
MCP = (75.0, 42.0)           # U6 pin 1 (rotated 180: inputs face the CT jacks)
COLA = 79.0                  # CT front-end column between U6 and the jacks

PARTS = [
    ("U1", PICO, "Raspberry Pi Pico", (38.61, 3.5), 0, pico_nets),
    # ---------------- mains section ----------------
    ("J1", QC, "L1", (18.0, TAB_MAINS_Y), 0, {"1": "L1"}),
    ("J2", QC, "N", (33.5, TAB_MAINS_Y), 0, {"1": "N"}),
    ("J3", QC, "L2", (49.0, TAB_MAINS_Y), 0, {"1": "L2"}),
    # leg 1: L1 -> R1 -> R2 -> VS1 -> R3 (10 k) -> N
    # R1 and R2 end to end in one row, the L1 end outermost: no low-voltage
    # pad sits beside an L1 or L1A pad, so a flashover can't skip a resistor.
    # R3 stands in the gap between the two capacitor rows.
    ("R1", RH, "1.1M HV", (14.3, ROW2), 0, {"1": "L1", "2": "L1A"}),
    ("R2", RH, "1.1M HV", (24.2, ROW2), 0, {"1": "L1A", "2": "VS1"}),
    ("R3", RH, "10k 0.1%", (30.0, 79.0), 90, {"1": "VS1", "2": "N"}),
    ("U2", DWE16, "AMC3330", (AMC_X[0], YB), 90, amc(1)),
    # leg 2, mirrored where the tab is
    ("R11", RH, "1.1M HV", (53.52, ROW2), 180, {"1": "L2", "2": "L2A"}),
    ("R12", RH, "1.1M HV", (43.62, ROW2), 180, {"1": "L2A", "2": "VS2"}),
    ("R13", RH, "10k 0.1%", (34.6, 79.0), 90, {"1": "VS2", "2": "N"}),
    ("U3", DWE16, "AMC3330", (AMC_X[1], YB), 90, amc(2)),
    # ---------------- ADC, reference, CT inputs (right) ----------------
    ("U6", DIP16, "MCP3208", MCP, 180,
     {"1": "V1P", "2": "V1N", "3": "V2P", "4": "V2N", "5": "ICT1", "6": "ICT2", "7": "VSUPD",
      "8": "GND", "9": "GND", "10": "ADC_CS", "11": "ADC_MOSI", "12": "ADC_MISO",
      "13": "ADC_SCK", "14": "GND", "15": "VREF", "16": "3V3"}),
    ("C25", CD3, "100n", (66.2, 46.4), 0, {"1": "3V3", "2": "GND"}),
    # LM4040 TO-92: 1 NC, 2 cathode, 3 anode (only made at 2.5/4.1/5/10 V in TO-92)
    ("U7", TO92, "LM4040-2.5", (62.2, 40.2), 90, {"2": "VREF", "3": "GND"}),
    ("R27", RV, "3k3", (61.0, 45.0), 90, {"1": "VREF", "2": "VSYS"}),
    ("C24", CD3, "100n", (61.0, 31.6), 0, {"1": "VREF", "2": "GND"}),
    # VMID = VREF / 2 for both CTs
    ("R25", RV, "22k", (66.6, 50.6), 0, {"1": "VMID", "2": "VREF"}),
    ("R26", RV, "22k", (66.6, 54.2), 0, {"1": "VMID", "2": "GND"}),
    ("C23", CD6, "10u", (73.2, 51.0), 0, {"1": "VMID", "2": "GND"}),
    # CT1, CT2: JST-XH 3-pin (the series' RS485 connector) on the right edge,
    # rotated like J6 / J7 (pins downward); front end beside U6
    ("J10", JST3, "CT1", (JX, J10_Y - 2.5), 270, {"1": "CT1T", "2": "VMID", "3": "GND"}),
    ("J11", JST3, "CT2", (JX, J11_Y - 2.5), 270, {"1": "CT2T", "2": "VMID", "3": "GND"}),
    ("R21", RV, "10k", (COLA, J10_Y - 5.0), 0, {"1": "ICT1", "2": "CT1T"}),
    ("R22", RV, "15k", (COLA, J10_Y - 1.6), 0, {"1": "ICT1", "2": "VMID"}),
    ("C21", CD3, "10n", (COLA, J10_Y + 1.8), 0, {"1": "ICT1", "2": "GND"}),
    ("R23", RV, "10k", (COLA, J11_Y - 5.0), 0, {"1": "ICT2", "2": "CT2T"}),
    ("R24", RV, "15k", (COLA, J11_Y - 1.6), 0, {"1": "ICT2", "2": "VMID"}),
    ("C22", CD3, "10n", (COLA, J11_Y + 1.8), 0, {"1": "ICT2", "2": "GND"}),
    # 12 V supply monitor -> CH6
    ("R28", RV, "47k", (66.0, 19.2), 0, {"1": "V+", "2": "VSUPD"}),
    ("R29", RV, "10k", (72.0, 19.2), 0, {"1": "VSUPD", "2": "GND"}),
    ("C26", CD3, "100n", (77.0, 19.2), 0, {"1": "VSUPD", "2": "GND"}),
    # ---------------- status LEDs and DIAG pull-ups (left) ----------------
    ("R4", RV, "10k", (31.0, 24.4), 0, {"1": "3V3", "2": "DIAG1"}),
    ("R14", RV, "10k", (31.0, 28.6), 0, {"1": "3V3", "2": "DIAG2"}),
    ("H1", HOLE, "M3", (4.0, 4.0), 0, {}),
    ("H2", HOLE, "M3", (W - 4.0, 4.0), 0, {}),
    ("H3", HOLE, "M3", (4.0, H - 4.0), 0, {}),
    ("H4", HOLE, "M3", (W - 4.0, H - 4.0), 0, {}),
]
# AMC3330 decoupling (TI SBASA34B section 7.4), through-hole discs at the pins.
# The high-side row is spaced for the real leaded-MLCC bodies, not the small
# disc footprint: they stand with their thickness along the row, KEMET C320
# (1u) up to 3.18 mm thick and C315 (1n, 100n) up to 2.54 mm. Centre to
# centre: 3.16 mm next to the C320, 2.84 mm between C315s (0.3 mm gap).
for n, x0 in ((1, AMC_X[0]), (2, AMC_X[1])):
    k = 0 if n == 1 else 10
    for ref, val, x, sig in ((f"C{k + 2}", "1u", x0 - 7.0, f"HDC{n}"), (f"C{k + 3}", "1n", x0 - 3.84, f"HDC{n}"),
                             (f"C{k + 4}", "100n", x0 - 1.0, f"HLDO{n}"), (f"C{k + 5}", "1n", x0 + 1.84, f"HLDO{n}"),
                             (f"C{k + 1}", "1n C0G", x0 + 4.68, f"VS{n}")):
        xy, rot, pads = cap_hi(x, sig)
        PARTS.append((ref, CD3, val, xy, rot, pads))
    # low side: 100 n over DCDC_IN (pin 16), 1 n over VDD (pin 12), 1 u beside the
    # package; gaps left over DCDC_GND, DIAG, OUTP, OUTN and GND for their escapes
    for ref, val, x, sig in ((f"C{k + 6}", "100n", x0 - 5.2, f"LDO{n}"), (f"C{k + 7}", "1n", x0 + 0.0, "3V3"),
                             (f"C{k + 8}", "1u", x0 + 6.4, "3V3")):
        xy, rot, pads = cap_lo(x, sig)
        PARTS.append((ref, CD3, val, xy, rot, pads))
LED_ROWS = {1: 34.0, 2: 39.0, 3: 44.0}       # L1, L2, FAULT
for n, y in LED_ROWS.items():
    PARTS += [
        (f"R3{n}", RV, "1k", (31.0, y), 0, {"1": f"LDA{n}", "2": f"LED{n}"}),
        (f"D{n}", LED3, "LED", (24.0, y), 0, {"1": "GND", "2": f"LDA{n}"}),
    ]

# RS485 module socket, bus connectors and the 5 V supply (shared block)
# 4-pin bus connectors (12 V + RS485, series 2026-12-06): 12 V from pin 4
# through F80 (PTC) and D80; no 12 V tabs
BUS_POWER = True
BUS_PTC = "MF-R040"
BUS_MAX = "0.15"            # A from 12 V, printed on the back
BUS_POWER_POS = {"F80": (78.972, 92.0, 90), "D80": (85.272, 92.0, 90)}   # bottom right, by J7
PWR_LED_AT = (70.0, 88.0)        # power LED (optional fit)
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_block.py")).read())

# ---------------------------------------------------------------- placement + router
exec(open(os.path.join(HERE, "..", "lib", "pcb_router.py")).read())
# Isolation: wrap the router's masks so mains nets stay inside MAINS_BOX (and
# HV nets keep HV_CLR extra from every other mains net), and low-voltage nets
# stay out of LV_KEEPOUT.
_build_masks = build_masks


def _box_mask(box, grow):
    x0, y0, x1, y1 = box
    return ((XS[None, :] >= x0 - grow) & (XS[None, :] <= x1 + grow) &
            (YS[:, None] >= y0 - grow) & (YS[:, None] <= y1 + grow))


def build_masks(netname, w):
    blk, vblk = _build_masks(netname, w)
    if netname in MAINS_NETS:
        out_t = ~_box_mask(MAINS_BOX, -(w / 2 + MARGIN))
        out_v = ~_box_mask(MAINS_BOX, -(VIA_D / 2 + MARGIN))
        blk[0] |= out_t
        blk[1] |= out_t
        vblk |= out_v
        for kind, lays, nn, prm, extra in shapes:
            if nn in MAINS_NETS and nn != netname and (netname in HV_NETS or nn in HV_NETS):
                for L in lays:
                    rasterize(blk[L], kind, prm, w / 2 + CLR + HV_CLR + MARGIN)
                rasterize(vblk, kind, prm, VIA_D / 2 + CLR + HV_CLR + MARGIN)
    else:
        in_t = _box_mask(LV_KEEPOUT, w / 2 + MARGIN)
        blk[0] |= in_t
        blk[1] |= in_t
        vblk |= _box_mask(LV_KEEPOUT, VIA_D / 2 + MARGIN)
    return blk, vblk


WID = {"V+": 1.0, "GND": 1.0, "3V3": 0.6, "N": 0.6, "L1": 0.6, "L2": 0.6}
PAD_FIRST = {}

ROUTE_ORDER = []
# mains side first: the sense nodes short and direct, then the decoupling
ROUTE_ORDER += ["N", "VS1", "VS2", "HDC1", "HDC2", "HLDO1", "HLDO2", "L1", "L2", "L1A", "L2A"]
# low side of the isolators and the analog front end
# DCDC_GND straight up to its 100 n and GND to its 1 u, DIAG up between them;
# that leaves LDO_OUT -> DCDC_IN only the strip under the body
ROUTE_ORDER += ["GND@amc", "DIAG1", "DIAG2", "LDO1", "LDO2", "V1P", "V1N", "V2P", "V2N",
                "CT1T", "CT2T", "ICT1", "ICT2", "VREF", "VMID", "VSUPD"]
ROUTE_ORDER += ["ADC_CS", "ADC_SCK", "ADC_MOSI", "ADC_MISO"]
ROUTE_ORDER += RS485_LOCAL_NETS
for n in LED_ROWS:
    ROUTE_ORDER += [f"LDA{n}", f"LED{n}"]
ROUTE_ORDER += ["V+"]
ROUTE_ORDER += ["3V3"] + RS485_LONG_NETS + ["GND@pico", "GND"]   # 3V3 before the RS485 lines wall in U6 pin 16
ROUTE_ORDER = list(dict.fromkeys(ROUTE_ORDER))
assert set(ROUTE_ORDER) | {"GND@pico"} >= set(pad_info), set(pad_info) - set(ROUTE_ORDER)
AMC_GND = [[("U2", "15"), ("C6", "2")], [("U3", "15"), ("C16", "2")],
           [("U2", "9"), ("C8", "2")], [("U3", "9"), ("C18", "2")]]

PICO_GND = [("U1", str(p)) for p in (3, 8, 13, 18, 23, 28, 33, 38)]
# the bus 12 V first: wide, along the right edge
WID["+12V_BUS"] = 1.5
ROUTE_ORDER = ["+12V_BUS", "PWRLED"] + [n for n in ROUTE_ORDER if n not in ("+12V_BUS", "PWRLED")]
for nn in ROUTE_ORDER:
    if nn == "GND@pico":
        route_net("GND", only=PICO_GND)
    elif nn == "GND@amc":
        for pair in AMC_GND:
            route_net("GND", only=pair)
    else:
        route_net(nn)
    print("routed", nn)

# ---------------------------------------------------------------- isolation features
# routed slots under the AMC3330s (board cut-outs)
for x0 in AMC_X:
    s = pcbnew.PCB_SHAPE(board)
    s.SetShape(pcbnew.SHAPE_T_RECT)
    s.SetStart(P(x0 - SLOT_HALF[0], YB - SLOT_HALF[1]))
    s.SetEnd(P(x0 + SLOT_HALF[0], YB + SLOT_HALF[1]))
    s.SetLayer(pcbnew.Edge_Cuts)
    s.SetWidth(mm(0.1))
    board.Add(s)
# no pour (or anything else) in the low-voltage keep-out, on either layer
ko = pcbnew.ZONE(board)
ko.SetIsRuleArea(True)
ko.SetDoNotAllowZoneFills(True)
ko.SetDoNotAllowTracks(False)
ko.SetDoNotAllowVias(False)
ko.SetDoNotAllowPads(False)
ko.SetDoNotAllowFootprints(False)
_ls = pcbnew.LSET()
_ls.AddLayer(pcbnew.F_Cu)
_ls.AddLayer(pcbnew.B_Cu)
ko.SetLayerSet(_ls)
ol = ko.Outline()
ol.NewOutline()
for x, y in ((LV_KEEPOUT[0], LV_KEEPOUT[1]), (LV_KEEPOUT[2], LV_KEEPOUT[1]),
             (LV_KEEPOUT[2], H - 0.05), (LV_KEEPOUT[0], H - 0.05)):
    ol.Append(mm(x), mm(y))
ko.SetZoneName("isolation")
board.Add(ko)

# ---------------------------------------------------------------- finish
SILK_FILE = "silk_ac2.py"
exec(open(os.path.join(HERE, "..", "lib", "pcb_finish.py")).read())

# ---------------------------------------------------------------- tidy
# The shared stub filter keeps a 1-cell stub whose loose end lies inside
# another track's width, and DRC calls it dangling. Ask DRC which short
# tracks dangle and drop just those.
import json
import subprocess
import tempfile

_cli = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0", "bin", "kicad-cli.exe")
with tempfile.TemporaryDirectory() as _td:
    _rep = os.path.join(_td, "drc.json")
    subprocess.run([_cli, "pcb", "drc", "--format", "json", "-o", _rep, OUT], capture_output=True)
    _drc = json.load(open(_rep))
_dangling = {i["uuid"] for v in _drc["violations"] if v["type"] == "track_dangling" for i in v["items"]}
_tidy = [t for t in board.GetTracks() if t.GetClass() == "PCB_TRACK" and t.GetLength() <= mm(0.3)
         and t.m_Uuid.AsString() in _dangling]
for t in _tidy:
    board.Remove(t)
if _tidy:
    print("removed dangling stubs:", len(_tidy))
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    board.Save(OUT)

# ---------------------------------------------------------------- isolation check
# every mains copper item inside MAINS_BOX, every other copper item (zone
# fills included) clear of LV_KEEPOUT
def _bbox_mm(bb):
    return (pcbnew.ToMM(bb.GetLeft()), pcbnew.ToMM(bb.GetTop()), pcbnew.ToMM(bb.GetRight()), pcbnew.ToMM(bb.GetBottom()))


def _inside(b, box):
    return b[0] >= box[0] and b[1] >= box[1] and b[2] <= box[2] and b[3] <= box[3]


def _overlaps(b, box):
    return b[0] < box[2] and box[0] < b[2] and b[1] < box[3] and box[1] < b[3]


iso_bad = []
items = [(t.GetNetname(), _bbox_mm(t.GetBoundingBox()), "track/via") for t in board.GetTracks()]
for fp in board.GetFootprints():
    for pad in fp.Pads():
        if pad.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
            continue
        items.append((pad.GetNetname(), _bbox_mm(pad.GetBoundingBox()), f"{fp.GetReference()}.{pad.GetNumber()}"))
for nn, bb, what in items:
    if not nn and _inside(bb, MAINS_BOX):
        continue            # AMC3330 pin 4 (NC) on the mains side
    if nn in MAINS_NETS:
        if not _inside(bb, MAINS_BOX):
            iso_bad.append(f"mains {nn} {what} outside the mains area {tuple(round(v, 2) for v in bb)}")
    elif _overlaps(bb, LV_KEEPOUT):
        iso_bad.append(f"low-voltage {nn or '(no net)'} {what} in the isolation keep-out")
kbox = pcbnew.SHAPE_POLY_SET()
kbox.NewOutline()
for x, y in ((LV_KEEPOUT[0], LV_KEEPOUT[1]), (LV_KEEPOUT[2], LV_KEEPOUT[1]), (LV_KEEPOUT[2], H), (LV_KEEPOUT[0], H)):
    kbox.Append(mm(x), mm(y))
for z in board.Zones():
    if z.GetIsRuleArea():
        continue
    for L in (pcbnew.F_Cu, pcbnew.B_Cu):
        if not z.IsOnLayer(L):
            continue
        f = z.GetFilledPolysList(L).CloneDropTriangulation()
        f.BooleanIntersection(kbox)
        if f.OutlineCount():
            iso_bad.append(f"{z.GetNetname()} pour in the isolation keep-out on {board.GetLayerName(L)}")
print("ISOLATION:", iso_bad if iso_bad else "ok (mains copper 6 mm from low-voltage copper)")
if iso_bad:
    raise SystemExit("isolation check failed")
