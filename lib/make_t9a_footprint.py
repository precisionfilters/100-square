"""Generic footprint for the TE / Potter & Brumfield T9A relay family, PCB
mounting with termination code 1 or 2 (e.g. T9AS1D22-12, T9AS5D22-12,
T9AS1D12-12, T9AV1D22-24).

Source: TE datasheet "T9A Series, DC Coil 30A PCB or Panel Mount Relay",
06-2022 Rev. 2 (lib/datasheets/TE_T9A_datasheet_06-2022.pdf), page 3,
"PCB layout - bottom view on pins", code 2.
Bottom-view coordinates are mirrored left-right here because KiCad footprints
are drawn as seen from the top.

  pad 1, 2 : contact pins, 2.06 mm holes (A at 0,0 and B 7.62 mm below)
  pad 3    : contact pin, 1.98 mm hole (C)
  pad 4, 5 : coil pins, 1.09 mm holes, 13.97 mm row 22.86 mm below pad 1
Single-throw relays leave some contact holes empty. All contact pads are meant
to be soldered for strength and left unconnected; load wiring goes to the
6.35 mm quick-connect tabs on top of the relay. Rule areas keep tracks, vias
and copper pour 3.2 mm clear of the contact pads (UL 508 spacing, 3.18 mm).

Run with KiCad's Python:  python make_t9a_footprint.py
"""
import os

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
LIBDIR = os.path.join(HERE, "rv_series.pretty")
NAME = "Relay_TE_T9A_PCB_Generic"
mm = pcbnew.FromMM


def V(x, y):
    return pcbnew.VECTOR2I(mm(x), mm(y))


fp = pcbnew.FOOTPRINT(None)
fp.SetFPID(pcbnew.LIB_ID("rv_series", NAME))
fp.SetLibDescription("TE T9A power relay, PCB mount, termination code 1/2 (generic: all contact "
                     "holes, unused ones unconnected). TE datasheet 06-2022 Rev.2 p.3")
fp.SetKeywords("relay T9A T9AS T9AV 30A power quick connect")
fp.SetReference("K**")
fp.SetValue("T9AS1D22-12")
fp.Reference().SetPosition(V(-7.4, -5.2))
fp.Value().SetPosition(V(-7.4, 30.4))
fp.Value().SetLayer(pcbnew.F_Fab)

# (number, x, y, pad dia, drill)  - top view
PADS = [
    ("1", 0.0, 0.0, 3.6, 2.1),          # contact A
    ("2", 0.0, 7.62, 3.6, 2.1),         # contact B
    ("3", -17.78, 10.16, 3.5, 2.0),     # contact C
    ("4", -3.81, 22.86, 2.0, 1.1),      # coil
    ("5", -13.97, 22.86, 2.0, 1.1),     # coil
]
for num, x, y, d, drill in PADS:
    p = pcbnew.PAD(fp)
    p.SetNumber(num)
    p.SetAttribute(pcbnew.PAD_ATTRIB_PTH)
    p.SetShape(pcbnew.F_Cu, pcbnew.PAD_SHAPE_CIRCLE)
    p.SetSize(pcbnew.F_Cu, V(d, d))
    p.SetDrillSize(V(drill, drill))
    p.SetLayerSet(pcbnew.PAD.PTHMask())
    p.SetPosition(V(x, y))
    fp.Add(p)

# body 27.43 x 32.51 mm; pad 1 sits 6.35 mm from one side and 3.56 mm from the top
X0, X1, Y0, Y1 = -21.08, 6.35, -3.56, 28.95


def rect(layer, x0, y0, x1, y1, w):
    s = pcbnew.PCB_SHAPE(fp)
    s.SetShape(pcbnew.SHAPE_T_RECT)
    s.SetStart(V(x0, y0))
    s.SetEnd(V(x1, y1))
    s.SetLayer(layer)
    s.SetWidth(mm(w))
    fp.Add(s)


rect(pcbnew.F_SilkS, X0 - 0.12, Y0 - 0.12, X1 + 0.12, Y1 + 0.12, 0.12)
rect(pcbnew.F_Fab, X0, Y0, X1, Y1, 0.1)
rect(pcbnew.F_CrtYd, X0 - 0.25, Y0 - 0.25, X1 + 0.25, Y1 + 0.25, 0.05)
t = pcbnew.PCB_TEXT(fp)
t.SetText("COIL")
t.SetLayer(pcbnew.F_SilkS)
t.SetTextSize(V(1.0, 1.0))
t.SetTextThickness(mm(0.15))
t.SetPosition(V(-8.89, 25.6))
fp.Add(t)

# simple 3D body (lib/rv_series.3dshapes) so board renders show the relay
m = pcbnew.FP_3DMODEL()
m.m_Filename = "${KIPRJMOD}/../lib/rv_series.3dshapes/Relay_TE_T9A_body.wrl"
m.m_Offset = pcbnew.VECTOR3D((X0 + X1) / 2, -(Y0 + Y1) / 2, 0)
fp.Add3DModel(m)

# keep-outs around the contact pads (tracks, vias, pour) on both copper layers
GAP = 3.2
for (x0, y0, x1, y1) in ((-1.8 - GAP, -1.8 - GAP, 1.8 + GAP, 7.62 + 1.8 + GAP),
                         (-17.78 - 1.75 - GAP, 10.16 - 1.75 - GAP, -17.78 + 1.75 + GAP, 10.16 + 1.75 + GAP)):
    z = pcbnew.ZONE(fp)
    z.SetIsRuleArea(True)
    z.SetDoNotAllowTracks(True)
    z.SetDoNotAllowVias(True)
    z.SetDoNotAllowZoneFills(True)
    z.SetDoNotAllowPads(False)
    z.SetDoNotAllowFootprints(False)
    ls = pcbnew.LSET()
    ls.AddLayer(pcbnew.F_Cu)
    ls.AddLayer(pcbnew.B_Cu)
    z.SetLayerSet(ls)
    ol = z.Outline()
    ol.NewOutline()
    for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
        ol.Append(mm(x), mm(y))
    fp.Add(z)

# write with the KiCad s-expression plugin directly (the pcbnew.FootprintSave
# helper and FootprintLibCreate are broken in KiCad 10's Python bindings)
io = pcbnew.PCB_IO_MGR.FindPlugin(pcbnew.PCB_IO_MGR.KICAD_SEXP)
os.makedirs(LIBDIR, exist_ok=True)       # a .pretty library is just a folder
io.FootprintSave(LIBDIR, fp)
print("saved", os.path.join(LIBDIR, NAME + ".kicad_mod"))
