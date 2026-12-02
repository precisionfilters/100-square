"""Footprint for the Omega PCC-SMP miniature PCB thermocouple socket
(e.g. PCC-SMP-K-5 / -100, horizontal mount, with its mounting bracket).

Hole pattern: Omega spec "PCC-OST-SMP Series" (lib/datasheets/PCC-OST-SMP_spec.pdf):
four 1.77 mm holes; the isometric drawing's 13.7 / 6.8 / 15.7 / 13.5 mm map to
  - contact pins 13.716 mm apart (+/-6.858 mm)
  - bracket legs 15.748 mm apart (+/-7.874 mm), 13.462 mm in front of the pins
cross-checked against the SparkFun Qwiic Thermocouple (PCC) board, which uses
the same pattern (package "PCC-SMP", SparkFun-Electromechanical).

Top view, KiCad axes: the pins are at y = 0, the plug face is at y = +18.29
(set it on the board edge). Pad "+" is the positive (chromel, yellow for K)
contact, "-" the negative. The bracket legs are mechanical (pads CLIP1/CLIP2).

Run with KiCad's Python:  python make_pcc_smp_footprint.py
"""
import os

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
LIBDIR = os.path.join(HERE, "rv_series.pretty")
NAME = "Thermocouple_Omega_PCC-SMP_Horizontal"
mm = pcbnew.FromMM


def V(x, y):
    return pcbnew.VECTOR2I(mm(x), mm(y))


fp = pcbnew.FOOTPRINT(None)
fp.SetFPID(pcbnew.LIB_ID("rv_series", NAME))
fp.SetLibDescription("Omega PCC-SMP miniature thermocouple socket, horizontal, with mounting bracket. "
                     "Plug face at y=+18.29 (board edge). Omega PCC-OST-SMP spec; matches SparkFun PCC-SMP package")
fp.SetKeywords("thermocouple PCC-SMP omega miniature socket type K")
fp.SetReference("J**")
fp.SetValue("PCC-SMP-K")
fp.Reference().SetPosition(V(0.0, -2.6))
fp.Value().SetPosition(V(0.0, 10.0))
fp.Value().SetLayer(pcbnew.F_Fab)

for num, x, y in (("+", 6.858, 0.0), ("-", -6.858, 0.0), ("CLIP1", -7.874, 13.462), ("CLIP2", 7.874, 13.462)):
    p = pcbnew.PAD(fp)
    p.SetNumber(num)
    p.SetAttribute(pcbnew.PAD_ATTRIB_PTH)
    p.SetShape(pcbnew.F_Cu, pcbnew.PAD_SHAPE_CIRCLE)
    p.SetSize(pcbnew.F_Cu, V(3.0, 3.0))
    p.SetDrillSize(V(1.8, 1.8))
    p.SetLayerSet(pcbnew.PAD.PTHMask())
    p.SetPosition(V(x, y))
    fp.Add(p)

# body 15.5 wide x 16.0 long, rear 2.29 mm in front of the pins, face at 18.29
BX, BY0, BY1 = 7.75, 2.29, 18.29


def line(layer, x0, y0, x1, y1, w):
    s = pcbnew.PCB_SHAPE(fp)
    s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(V(x0, y0))
    s.SetEnd(V(x1, y1))
    s.SetLayer(layer)
    s.SetWidth(mm(w))
    fp.Add(s)


def rect(layer, x0, y0, x1, y1, w):
    s = pcbnew.PCB_SHAPE(fp)
    s.SetShape(pcbnew.SHAPE_T_RECT)
    s.SetStart(V(x0, y0))
    s.SetEnd(V(x1, y1))
    s.SetLayer(layer)
    s.SetWidth(mm(w))
    fp.Add(s)


rect(pcbnew.F_Fab, -BX, BY0, BX, BY1, 0.1)
# silkscreen: rear edge and the sides, stopping short of the pads and of the
# board edge (the face sits on the edge)
line(pcbnew.F_SilkS, -BX - 0.12, BY0 - 0.12, BX + 0.12, BY0 - 0.12, 0.12)
for sx in (-1, 1):
    line(pcbnew.F_SilkS, sx * (BX + 0.12), BY0 - 0.12, sx * (BX + 0.12), 11.6, 0.12)
t = pcbnew.PCB_TEXT(fp)
t.SetText("+")
t.SetLayer(pcbnew.F_SilkS)
t.SetTextSize(V(1.2, 1.2))
t.SetTextThickness(mm(0.18))
t.SetPosition(V(6.858, -2.4))
fp.Add(t)
rect(pcbnew.F_CrtYd, -9.6, -1.8, 9.6, BY1 + 0.25, 0.05)

m = pcbnew.FP_3DMODEL()
m.m_Filename = "${KIPRJMOD}/../lib/rv_series.3dshapes/Thermocouple_PCC-SMP_body.wrl"
m.m_Offset = pcbnew.VECTOR3D(0.0, -(BY0 + BY1) / 2, 0.0)
fp.Add3DModel(m)

io = pcbnew.PCB_IO_MGR.FindPlugin(pcbnew.PCB_IO_MGR.KICAD_SEXP)
os.makedirs(LIBDIR, exist_ok=True)       # a .pretty library is just a folder
io.FootprintSave(LIBDIR, fp)
print("saved", os.path.join(LIBDIR, NAME + ".kicad_mod"))
