# Silkscreen: legends and reference placement (exec'd by build_ac2.py)


def silk_line(x1, y1, x2, y2, width=0.15, layer=pcbnew.F_SilkS):
    s = pcbnew.PCB_SHAPE(board)
    s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(P(x1, y1))
    s.SetEnd(P(x2, y2))
    s.SetLayer(layer)
    s.SetWidth(mm(width))
    board.Add(s)


# title: top left, above the 12 V tabs; notes: top right, beside the 5 V supply
silk("100-square AC2 v1", 22.0, 2.4, 1.2)
silk("AC monitor: 2 legs, V A W", 22.0, 4.7, 0.8)
for _k, _t in enumerate(("120/240 V split phase", "RS485 Modbus", "CTs: 1 V output", "wiring: see back")):
    silk(_t, 84.5, 2.6 + 1.6 * _k, 0.8)

# --- 12 V input: pin 4 of J6 / J7 (bus power), F80 PTC, D80 blocks a reversed supply ---
silk("12V IN: J6 / J7 pin 4", 16.0, 7.4, 0.8)
silk("max 0.15 A, F80 PTC 0.25 A", 16.0, 9.0, 0.8)
for _r in ("F80", "D80"):
    fps[_r].Reference().SetVisible(False)
    for item in list(fps[_r].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[_r].Remove(item)
silk("PTC", BUS_POWER_POS["F80"][0], BUS_POWER_POS["F80"][1] + 2.6, 0.8)
silk("5822", BUS_POWER_POS["D80"][0], BUS_POWER_POS["D80"][1] + 3.9, 0.8)

# --- mains section: boundary of the isolation keep-out, tab names, warning ---
_x0, _y0, _x1, _y1 = LV_KEEPOUT
_gaps = sorted((x - 6.0, x + 6.0) for x in AMC_X)          # the AMC3330 bodies cross the line
_xs = [_x0] + [v for g in _gaps for v in g] + [_x1]
for _k in range(0, len(_xs), 2):
    silk_line(_xs[_k], _y0, _xs[_k + 1], _y0, width=0.3)
for _x in (_x0, _x1):
    silk_line(_x, _y0, _x, _y1 - 0.4, width=0.3)
silk("ISOLATION", (AMC_X[0] + AMC_X[1]) / 2, YB - 0.6, 0.8)
silk("6 mm", (AMC_X[0] + AMC_X[1]) / 2, YB + 0.9, 0.8)
silk("MAINS 120/240 V", 9.6, 81.0, 0.9, rot=90)
for _ref, _txt in (("J1", "L1"), ("J2", "N"), ("J3", "L2")):
    _p = fps[_ref].GetPosition()
    silk(_txt, pcbnew.ToMM(_p.x) + 4.6, pcbnew.ToMM(_p.y), 1.0, rot=90)
    fps[_ref].Reference().SetVisible(False)
silk("L1 sense", 18.6, ROW2 + 2.25, 0.8)       # between the divider and the tabs
silk("L2 sense", 44.7, ROW2 + 2.25, 0.8)

# --- ADC and CT inputs (right) ---
for _y in (J10_Y, J11_Y):                 # pin letters beside the pins, as RS485
    for _k, _t in enumerate(("T", "S", "G")):
        silk(_t, JX - 5.1, _y - 2.5 + 2.5 * _k, 0.8)
silk("CT1", JX - 1.0, J10_Y - 6.6, 0.9)
silk("CT2", JX - 1.0, J11_Y - 6.6, 0.9)
silk("1V out CT", JX - 6.0, J11_Y + 6.4, 0.8)
for _r in ("J10", "J11"):
    fps[_r].Reference().SetVisible(False)
silk("VREF 2.5V", 62.3, 29.6, 0.8)
silk("VMID", 70.0, 56.2, 0.8)

# --- status LEDs ---
for _n, _t in ((1, "L1"), (2, "L2"), (3, "FAULT")):
    silk(_t, 19.0, LED_ROWS[_n], 0.9)
silk("1k", 32.3, LED_ROWS[1] - 2.6, 0.8)
silk("DIAG 10k", 32.3, 24.4 - 2.6, 0.8)

# references: keep the ICs, hide the rest (legends say what everything is)
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    if not ref.startswith("U"):
        r.SetVisible(False)
fps["U1"].Reference().SetPosition(P(38.61 + 8.89, 30.0))
for _u, _x in (("U2", AMC_X[0]), ("U3", AMC_X[1])):
    fps[_u].Reference().SetPosition(P(_x - 7.3, YB))
    fps[_u].Reference().SetTextAngleDegrees(90)
fps["U6"].Reference().SetPosition(P(MCP[0] - 3.81, MCP[1] - 8.9))
fps["U6"].Reference().SetTextAngleDegrees(90)
fps["U7"].Reference().SetVisible(False)

# --- RS485 + 5 V block (shared) ---
RS485_BACK = (72.0, 79.5)
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_silk.py")).read())

# --- notes on the back ---
for k, txt in enumerate((
        "MAINS WIRING - power off, qualified",
        "person, board in a closed enclosure",
        "J1 L1, J3 L2: 18 AWG taps, each",
        "fused 1 A at the panel end",
        "J2 N: from the neutral bar",
        "fully insulated 1/4in receptacles",
        "",
        "CT1 on L1, CT2 on L2, arrow to load",
        "(SCT-013-050: 50 A per 1 V)",
        "CT plug: tip T, sleeve S, shield G",
        "",
        "V = Vamc x (2 x 1.1M + 10k) / 10k",
        "  = Vamc x 221 (AMC3330 gain 2)",
        "I = Vadc x 2.5k / 1.5k x 50 A/V",
        "ADC MCP3208, VREF LM4040 2.5 V",
        "low side: GND = 12 V negative",
        "high side: AMC3330 ground = N")):
    if txt:
        silk(txt, 12.5, 25.0 + 1.55 * k, 0.85 if k == 0 else 0.8, layer=pcbnew.B_SilkS)
