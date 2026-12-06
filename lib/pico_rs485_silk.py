# Silkscreen for the shared RS485 + 5 V block (exec'd by the Pico boards'
# silk scripts).  The board's silk script sets RS485_BACK = (x, y) for the
# back-side notes first.

# --- RS485 (right edge) ---
# U4 is the socket for the RS485 module: its courtyard becomes the module's
# outline (DRC then keeps other parts out from under the module), and the
# outline is drawn on the silkscreen with the module's name in it
_out = [(RS485_X + dx, RS485_Y + dy) for dx, dy in RS485_MOD_OUTLINE]
for _it in list(fps["U4"].GraphicalItems()):
    if _it.GetLayer() in (pcbnew.F_CrtYd, pcbnew.F_SilkS):
        fps["U4"].Remove(_it)
for _layer, _w in ((pcbnew.F_CrtYd, 0.05), (pcbnew.F_SilkS, 0.15)):
    for (_x0, _y0), (_x1, _y1) in zip(_out, _out[1:] + _out[:1]):
        _s = pcbnew.PCB_SHAPE(fps["U4"])
        _s.SetShape(pcbnew.SHAPE_T_SEGMENT)
        _s.SetStart(P(_x0, _y0))
        _s.SetEnd(P(_x1, _y1))
        _s.SetLayer(_layer)
        _s.SetWidth(mm(_w))
        fps["U4"].Add(_s)
silk("RS485 MODULE", RS485_X + 3.81, RS485_Y + 12.0, 0.8)
silk("1", RS485_X + 1.6, RS485_Y, 0.8)
for y0 in (J6_Y, J7_Y):
    for k, txt in enumerate(("A", "B", "G", "12V") if BUS_POWER else ("A", "B", "G")):
        silk(txt, JST_X - 5.1, y0 + 2.5 * k, 0.8)
silk("RS485 MODBUS", 88.2, (J6_Y + J7_Y) / 2 + 2.5, 0.8, rot=90)
fps["U4"].Reference().SetVisible(False)

# --- 5 V supply (top edge, right of the Pico) ---
for _txt, _p in PSU_SILK_POS.items():
    silk(_txt, _p[0], _p[1], 0.8, rot=_p[2] if len(_p) > 2 else 0)
# --- bus GND PTC (pass-through boards) ---
if BUS_POWER == "thru":
    _g = GND_PTC_POS
    _gs = globals().get("GND_PTC_SILK", (_g[0] + 2.5, _g[1] + 3.3) if _g[2] == 0 else (_g[0] + 3.3, _g[1] - 2.5, 90))
    silk("BUS GND PTC", _gs[0], _gs[1], 0.8, rot=_gs[2] if len(_gs) > 2 else 0)
    fps["F81"].Reference().SetVisible(False)
# --- power LED (optional fit) ---
if PWR_LED:
    _dx, _dy = PWR_LED["D90"][:2]
    _ps = globals().get("PWR_LED_SILK", (PWR_LED["R90"][0] + 1.27, PWR_LED["R90"][1] + 2.9))   # the board may move the label
    silk("PWR", _ps[0], _ps[1], 0.8, rot=_ps[2] if len(_ps) > 2 else 0)
    for ref in ("D90", "R90"):
        fps[ref].Reference().SetVisible(False)
        for item in list(fps[ref].GraphicalItems()):
            if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
                fps[ref].Remove(item)

for ref in ("U5", "J6", "J7"):
    fps[ref].Reference().SetVisible(False)
for ref in ("D81", "D82"):
    for item in list(fps[ref].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[ref].Remove(item)

# --- notes on the back ---
for k, txt in enumerate((
        "RS485 / MODBUS RTU: plug-in module in U4",
        ("J6 J7: 1 = A  2 = B  3 = GND  4 = +12V (daisy chain)" if BUS_FEED
         else "J6 J7: 1 A 2 B 3 GND 4 +12V passed on; 3 via F81" if BUS_POWER
         else "J6 J7: 1 = A  2 = B  3 = GND (daisy chain)"),
        *(("TERM, BIAS (2k7, 1 board per bus): module",
           "12V: max %s A, F80 %s, bus fuse 3 A" % (BUS_MAX, BUS_PTC)) if BUS_FEED
          else ("TERM and BIAS jumpers: on the module",
                "BIAS: 2k7 A->3V3 B->GND (1 board per bus)")))):
    silk(txt, RS485_BACK[0], RS485_BACK[1] + 1.55 * k, 0.85 if k == 0 else 0.8, layer=pcbnew.B_SilkS)
