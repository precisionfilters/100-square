"""Footprints for gpib1:

1. IEEE488_L-com_CIB24SRA_Horizontal: L-com CIB24SRA right-angle PCB-mount
   IEEE-488 (GPIB) 24-pin receptacle, M3.5 screwlocks. From L-com drawing
   CIB24SRA rev H (2024-01-12), "recommended PCB hole layout":
     - two rows of 12 contacts, 2.16 mm (0.085") pitch, rows 4.3 mm apart,
       0.81 mm holes
     - 2 x 3.18 mm bracket holes (4-40 screws) 46.8 mm apart, on the line
       midway between the rows, 11.5 mm outside the end contacts
     - from the bracket's front face: front row 9.4 mm, hole line 11.55 mm,
       body 16.1 mm deep; the shell and screwlocks stand about 8.5 mm in
       front of the face
   KiCad axes: the bracket's front face is y = 0 (set it on the board edge),
   the body runs to +y. Looking into the receptacle, contact 1 is top right,
   12 top left, 13 bottom right, 24 bottom left; seen from above with the
   face at the top that puts contacts 1 / 13 on the left (-x). The top row
   (1-12) is taken as the rear row (y = 13.7), the usual right-angle
   arrangement; the drawing doesn't say, so ring contact 1 to its tail on a
   real part before ordering boards. The bracket holes are plated pads "MP"
   (the shell) so the shell can be tied to the board's shield net.

2. RaspberryPi_Pico_W5500-EVB-Pico2_THT: WIZnet W5500-EVB-Pico2 on 2 x 20
   female headers. KiCad's RaspberryPi_Pico_Common_THT pads (Pico 2 pinout,
   pin 1 at the origin, USB end toward -y) with the module's own outline:
   80.00 x 21.00 mm, pin 1/40 4.37 mm from the USB end, the RJ45 at the other
   end standing about 5 mm past the module's edge (WIZnet's dimension
   drawing). The Pico's keep-out zones are dropped (no SWD pads, no micro-USB
   here). The name keeps "RaspberryPi_Pico" so make_schematic.py draws the
   Pico symbol (same pin numbers).

Run with KiCad's Python:  python make_gpib1_footprints.py
"""
import os
import re

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
LIBDIR = os.path.join(HERE, "rv_series.pretty")
KLIB = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "KiCad", "10.0", "share", "kicad", "footprints")
mm = pcbnew.FromMM


def V(x, y):
    return pcbnew.VECTOR2I(mm(x), mm(y))


def rect(fp, layer, x0, y0, x1, y1, w):
    s = pcbnew.PCB_SHAPE(fp)
    s.SetShape(pcbnew.SHAPE_T_RECT)
    s.SetStart(V(x0, y0))
    s.SetEnd(V(x1, y1))
    s.SetLayer(layer)
    s.SetWidth(mm(w))
    fp.Add(s)


def line(fp, layer, x0, y0, x1, y1, w):
    s = pcbnew.PCB_SHAPE(fp)
    s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(V(x0, y0))
    s.SetEnd(V(x1, y1))
    s.SetLayer(layer)
    s.SetWidth(mm(w))
    fp.Add(s)


def text(fp, s, x, y, size=1.0, layer=pcbnew.F_SilkS):
    t = pcbnew.PCB_TEXT(fp)
    t.SetText(s)
    t.SetLayer(layer)
    t.SetTextSize(V(size, size))
    t.SetTextThickness(mm(0.15))
    t.SetPosition(V(x, y))
    fp.Add(t)


io = pcbnew.PCB_IO_MGR.FindPlugin(pcbnew.PCB_IO_MGR.KICAD_SEXP)

# ---------------------------------------------------------------- 1. GPIB receptacle
NAME = "IEEE488_L-com_CIB24SRA_Horizontal"
fp = pcbnew.FOOTPRINT(None)
fp.SetFPID(pcbnew.LIB_ID("rv_series", NAME))
fp.SetLibDescription("L-com CIB24SRA IEEE-488 (GPIB) 24-pin receptacle, right angle, PCB mount, "
                     "M3.5 screwlocks. Bracket face at y=0 (board edge). L-com drawing CIB24SRA rev H")
fp.SetKeywords("IEEE-488 GPIB HPIB receptacle right angle CIB24SRA")
fp.SetReference("J**")
fp.SetValue("CIB24SRA")
fp.Reference().SetPosition(V(0.0, 18.0))
fp.Value().SetPosition(V(0.0, 5.0))
fp.Value().SetLayer(pcbnew.F_Fab)

PITCH, X1 = 2.16, -5.5 * 2.16          # contact 1 / 13 column
Y_FRONT, Y_REAR, Y_HOLE = 9.4, 13.7, 11.55
for k in range(1, 13):
    for num, y in ((k, Y_REAR), (k + 12, Y_FRONT)):
        p = pcbnew.PAD(fp)
        p.SetNumber(str(num))
        p.SetAttribute(pcbnew.PAD_ATTRIB_PTH)
        p.SetShape(pcbnew.F_Cu, pcbnew.PAD_SHAPE_RECT if num == 1 else pcbnew.PAD_SHAPE_CIRCLE)
        p.SetSize(pcbnew.F_Cu, V(1.4, 1.4))
        p.SetDrillSize(V(0.9, 0.9))
        p.SetLayerSet(pcbnew.PAD.PTHMask())
        p.SetPosition(V(X1 + PITCH * (k - 1), y))
        fp.Add(p)
for sx in (-1, 1):
    p = pcbnew.PAD(fp)
    p.SetNumber("MP")
    p.SetAttribute(pcbnew.PAD_ATTRIB_PTH)
    p.SetShape(pcbnew.F_Cu, pcbnew.PAD_SHAPE_CIRCLE)
    p.SetSize(pcbnew.F_Cu, V(6.0, 6.0))
    p.SetDrillSize(V(3.3, 3.3))
    p.SetLayerSet(pcbnew.PAD.PTHMask())
    p.SetPosition(V(sx * 23.4, Y_HOLE))
    fp.Add(p)

BX, BD = 27.4, 16.1                     # half width 54.8 / 2, body depth
rect(fp, pcbnew.F_Fab, -BX, 0.0, BX, BD, 0.1)
rect(fp, pcbnew.F_Fab, -BX, -8.5, BX, 0.0, 0.1)        # shell + screwlocks past the edge
line(fp, pcbnew.F_SilkS, -BX - 0.12, BD + 0.12, BX + 0.12, BD + 0.12, 0.12)
for sx in (-1, 1):
    line(fp, pcbnew.F_SilkS, sx * (BX + 0.12), 1.0, sx * (BX + 0.12), BD + 0.12, 0.12)
text(fp, "1", X1, Y_REAR + 1.9, 0.8)
text(fp, "13", X1 - 1.6, Y_FRONT - 1.7, 0.8)
rect(fp, pcbnew.F_CrtYd, -BX - 0.25, 0.0, BX + 0.25, BD + 0.25, 0.05)
io.FootprintSave(LIBDIR, fp)
print("saved", NAME)

# ---------------------------------------------------------------- 2. W5500-EVB-Pico2
NAME = "RaspberryPi_Pico_W5500-EVB-Pico2_THT"
fp = pcbnew.FootprintLoad(os.path.join(KLIB, "Module.pretty"), "RaspberryPi_Pico_Common_THT")
fp.SetFPID(pcbnew.LIB_ID("rv_series", NAME))
fp.SetLibDescription("WIZnet W5500-EVB-Pico2 (RP2350 + W5500 + RJ45), Pico 2 pinout, on 2x20 female "
                     "headers: 80 x 21 mm, RJ45 about 5 mm past the end opposite USB. Pads from "
                     "KiCad RaspberryPi_Pico_Common_THT")
fp.SetKeywords("WIZnet W5500 EVB Pico2 RP2350 ethernet module")
for z in list(fp.Zones()):
    fp.Remove(z)
for item in list(fp.GraphicalItems()):
    if item.GetClass() in ("PCB_TEXT", "FP_TEXT"):
        fp.Remove(item)
    elif item.GetLayer() in (pcbnew.F_CrtYd, pcbnew.F_Fab, pcbnew.F_SilkS, pcbnew.B_SilkS):
        fp.Remove(item)
try:
    fp.Models().clear()            # the Pico's 3D model would mislead
except Exception:
    pass
MX0, MX1 = 17.78 / 2 - 10.5, 17.78 / 2 + 10.5          # 21 mm wide, centred on the pin rows
MY0, MY1 = -4.37, -4.37 + 80.0                          # USB end .. RJ45 end
RJ = (MX0 + 2.5, MY1, MX1 - 2.5, MY1 + 5.0)            # RJ45 body past the end (approx.)
rect(fp, pcbnew.F_Fab, MX0, MY0, MX1, MY1, 0.1)
rect(fp, pcbnew.F_Fab, *RJ, 0.1)
# silk on three sides: the RJ45 end sits on the board edge
line(fp, pcbnew.F_SilkS, MX0 - 0.12, MY0 - 0.12, MX1 + 0.12, MY0 - 0.12, 0.12)
for _x in (MX0 - 0.12, MX1 + 0.12):
    line(fp, pcbnew.F_SilkS, _x, MY0 - 0.12, _x, MY1 - 1.0, 0.12)
text(fp, "W5500-EVB-Pico2", 17.78 / 2, 60.0, 1.0)
text(fp, "RJ45", 17.78 / 2, MY1 - 3.0, 1.0)
text(fp, "USB", 17.78 / 2, MY0 + 2.2, 1.0)
rect(fp, pcbnew.F_CrtYd, MX0 - 0.25, MY0 - 1.2, MX1 + 0.25, RJ[3] + 0.25, 0.05)
io.FootprintSave(LIBDIR, fp)
# 3D: keep only the 8.5 mm pin sockets (shown), not the Pico boards
_path = os.path.join(LIBDIR, NAME + ".kicad_mod")
_t = open(_path, encoding="utf-8", newline="").read()
_out, _i = [], 0
while True:
    _j = _t.find("(model ", _i)
    if _j < 0:
        _out.append(_t[_i:])
        break
    _d, _k = 0, _j                          # find the block's closing bracket
    while True:
        _d += {"(": 1, ")": -1}.get(_t[_k], 0)
        _k += 1
        if _d == 0:
            break
    _blk = _t[_j:_k]
    _ls = _t.rfind("\n", 0, _j) + 1        # start of its line (the indent)
    _out.append(_t[_i:_ls])
    if "PinSockets_H8.50mm" in _blk:
        _out.append(_t[_ls:_j] + re.sub(r"\s*\(hide yes\)", "", _blk))
    _i = _k
open(_path, "w", encoding="utf-8", newline="").write("".join(_out))
print("saved", NAME)
