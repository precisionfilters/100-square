# Silkscreen: legends and reference placement (exec'd by build_ohm1.py)

# references: hidden (as dc3), but the Pico's; the legends below name what
# matters
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    r.SetVisible(False)
fps["U1"].Reference().SetVisible(True)
fps["U1"].Reference().SetPosition(P(38.61 + 8.89, 30.0))
# the vertical diodes' "A" marks sit on their neighbours
for ref in ("D5", "D6"):
    for item in list(fps[ref].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[ref].Remove(item)

# title: top left, above the 12 V tabs
silk("100-square OHM1 v1", 22.0, 2.4, 1.2)
silk("Resistance meter 2W / 4W, isolated", 22.0, 4.7, 0.8)

# --- 12 V input (series standard): J50 GND and J5 +12V tabs, D80 blocks a reversed supply ---
silk("GND", 9.3, 14.0, 0.8, rot=90)
silk("+12V", 21.3, 14.0, 0.8, rot=90)
silk("12V IN  max 0.1 A  fuse 1 A", 16.0, 7.4, 0.8)

# --- terminals: the four sockets on the bottom edge, named in the gaps
# between them (each arrow points at its socket); F = force, S = sense ---
for _a, _b, _t in (("J1", "J2", "<S+ F+>"), ("J2", "J3", "<F+ F->"), ("J3", "J4", "<F- S->")):
    silk(_t, (SOCK_X[_a] + SOCK_X[_b]) / 2, 98.0, 0.8)
silk("30 V DC MAX", SOCK_X["J2"] + 8.7, 91.5, 0.8, rot=90)
silk("NOT FOR MAINS", SOCK_X["J2"] + 10.3, 91.5, 0.8, rot=90)
silk("2W: use F+ F- only", 8.0, 85.0, 0.8, rot=90)
silk("F force  S sense", 6.4, 85.0, 0.8, rot=90)
# JST-XH in parallel with the sockets: pin 1 at the bottom
for _k, _t in enumerate(("F+", "S+", "S-", "F-")):
    silk(_t, 9.3, 73.0 - 2.5 * _k, 0.8)

# --- lights ---
for _n, _t in zip(LED_ROWS, ("SHORT", "OPEN", "LIVE", "4W")):
    silk(_t, 73.4, LED_ROWS[_n], 0.8)
silk("1k", 62.0 + 1.27, LED_ROWS[1] - 2.3, 0.8)

# --- the RS485 10k pull-ups, moved off the isolated side ---
for _r in ("R74", "R75"):
    _x, _y = _moved[_r]
    silk("10k", _x + 1.27, _y - 2.2, 0.8)

# --- isolation gap ---
silk("ISOLATED", 3.0, 30.0, 0.8)

# --- RS485 + 5 V block (shared); its notes go on the back, clear of the
# Pico 5 V module's and the caps' pads ---
RS485_10K_LABELS = False
RS485_BACK = (74.0, 16.2)
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_silk.py")).read())
# its TERM label would sit on JP1 (moved up here): left of JP1 instead
for _d in board.GetDrawings():
    if _d.GetClass() == "PCB_TEXT" and _d.GetText() == "TERM":
        _d.SetPosition(P(RS485_POS["JP1"][0] - 3.2, RS485_POS["JP1"][1] + 1.27))

# --- the resistor math, on the back (right, beside the buzzer) ---
OHM_BACK = globals().get("OHM_BACK", (86.0, 36.4))
for _k, _t in enumerate((
        "OHM1: 2W / 4W, isolated",
        "LOW: IDAC 1.0 mA, Rref R9 1k50",
        "  R = Rref x code / 2^23 / gain",
        "DIV: AVDD-K4-9M1 R11-1M00 R10-DUT",
        "  K3 shorts 9M1: Rr 1M00 / 10M1",
        "  R = Rr x yb / (1 - s - yb) - 330R",
        "F: 330R 2W (R1 R2)  S: 10k (R5 R6)",
        "BAV199 clamps to AVDD, 5V6 holds",
        "30V: (30-0.9-5.6-0.9)/660R = 34 mA",
        "  0.39 W in each 330R",
        "2W: K1 K2 join S to F via 2k2",
        "  (R7 R8): 30 V / 2k2 = 14 mA max",
        "9V preload R15 1k (NME0509 10%)",
        "LEDs 1k from 3.3V = 1.3 mA",
        "buzzer 33R")):
    silk(_t, OHM_BACK[0], OHM_BACK[1] + 1.55 * _k, 0.85 if _k == 0 else 0.8, layer=pcbnew.B_SilkS)
