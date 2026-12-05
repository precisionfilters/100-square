# Silkscreen for the shared RS485 + 5 V block (exec'd by the Pico boards'
# silk scripts).  The board's silk script sets RS485_BACK = (x, y) for the
# back-side notes first.

# --- RS485 (right edge) ---
_p = RS485_PARTS_POS
silk("BIAS", _p["JP2"][0] + 1.27, _p["JP2"][1] - 3.2, 0.8)
# shunt direction: two short bars beside JP2, one per row (1-2 and 3-4).
# 3V3 and GND are on the diagonal, so a shunt fitted the other way can't
# short them, but it biases the bus the wrong way round.
for _dy in (0.0, 2.54):
    _s = pcbnew.PCB_SHAPE(board)
    _s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    _s.SetStart(P(_p["JP2"][0] - 3.3, _p["JP2"][1] + _dy))
    _s.SetEnd(P(_p["JP2"][0] - 2.1, _p["JP2"][1] + _dy))
    _s.SetLayer(pcbnew.F_SilkS)
    _s.SetWidth(mm(0.2))
    board.Add(_s)
silk("TERM", _p["JP1"][0] + 1.27, _p["JP1"][1] + 3.4, 0.8)
for y0 in (J6_Y, J7_Y):
    for k, txt in enumerate(("A", "B", "G")):
        silk(txt, JST_X - 5.1, y0 + 2.5 * k, 0.8)
silk("RS485 MODBUS", 88.6, (J6_Y + J7_Y) / 2 + 2.5, 0.8, rot=90)
if globals().get("RS485_10K_LABELS", True):      # ui2 has parts there
    silk("10k", 54.5, 60.4, 0.8)
    silk("10k", 54.5, 64.6, 0.8)
for _r in ("R72", "R73"):
    silk("390", _p[_r][0], _p[_r][1] + 2.6, 0.8)
silk("120", _p["R71"][0] + 1.27, _p["R71"][1] + 2.3, 0.8)
fps["U4"].Reference().SetPosition(P(RS485_X + 3.81, RS485_Y + 3.81))
fps["U4"].Reference().SetTextAngleDegrees(90)

# --- 5 V supply (top edge, right of the Pico) ---
for _txt, _p in PSU_SILK_POS.items():
    silk(_txt, _p[0], _p[1], 0.8, rot=_p[2] if len(_p) > 2 else 0)
for ref in ("U5", "J6", "J7", "JP1", "JP2"):
    fps[ref].Reference().SetVisible(False)
for ref in ("D81", "D82"):
    for item in list(fps[ref].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[ref].Remove(item)

# --- notes on the back ---
for k, txt in enumerate((
        "RS485 / MODBUS RTU (MAX3485, 3.3 V)",
        "J6 J7: 1 = A  2 = B  3 = GND (daisy chain)",
        "TERM: fit at the 2 ends of the bus (120R)",
        "BIAS: fit 1-2 and 3-4, ONE node per bus",
        "Vab = 3.3V x 60R / (2 x 390R + 60R) = 0.24V")):
    silk(txt, RS485_BACK[0], RS485_BACK[1] + 1.55 * k, 0.85 if k == 0 else 0.8, layer=pcbnew.B_SilkS)
