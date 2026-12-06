# Silkscreen: legends (exec'd by build_rs485mod.py). The module is small:
# 0.8 mm text, the smallest the DRC allows.

silk("BIAS", 20.27, 7.65, 0.8)
# JP2's shunts go along the rows (1-2 A to 3V3, 3-4 GND to B): a bar beside
# each row, left of the header (where the header body doesn't hide it).
# Shunts across the rows reverse the bias.
for _y in (3.0, 3.0 + 2.54):
    _l = pcbnew.PCB_SHAPE(board)
    _l.SetShape(pcbnew.SHAPE_T_SEGMENT)
    _l.SetStart(P(16.1, _y))
    _l.SetEnd(P(17.25, _y))
    _l.SetLayer(pcbnew.F_SilkS)
    _l.SetWidth(mm(0.2))
    board.Add(_l)
silk("TERM", 3.47, 11.6, 0.8)          # above JP1

# references: hidden (the legends say what everything is)
for ref, fp in fps.items():
    fp.Reference().SetVisible(False)

# J1 is the plug underneath, not a chip on top: no 3D body, no chip
# outline or courtyard (R4, R5 sit between its rows), just a pin-1
# mark (the module goes in pin 1 to pin 1, as a DIP transceiver would) and a
# label saying the pins are underneath
fps["J1"].Models().clear()
for _it in list(fps["J1"].GraphicalItems()):
    if _it.GetLayer() in (pcbnew.F_SilkS, pcbnew.F_CrtYd):
        fps["J1"].Remove(_it)
# its courtyard: just the two pin rows
for _x in (1.4, 1.4 + 7.62):
    _r = pcbnew.PCB_SHAPE(fps["J1"])
    _r.SetShape(pcbnew.SHAPE_T_RECT)
    _r.SetStart(P(_x - 1.05, 1.4 - 1.05))
    _r.SetEnd(P(_x + 1.05, 1.4 + 3 * 2.54 + 1.05))
    _r.SetLayer(pcbnew.F_CrtYd)
    _r.SetWidth(mm(0.05))
    fps["J1"].Add(_r)
silk("1", 3.0, 1.4, 0.8)
silk("PINS", 5.2, 8.45, 0.8)
silk("UNDER", 5.2, 9.75, 0.8)
# what it is, on the underside (seen when it is unplugged)
silk("RS485 THVD2410 v2", 16.0, 12.0, 0.8, layer=pcbnew.B_SilkS)
