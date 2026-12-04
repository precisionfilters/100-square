# Silkscreen for TOW7 v2 (exec'd by build_tow7.py). Footprint references are
# hidden; every label names its part instead.

for fp in fps.values():
    fp.Reference().SetVisible(False)

RV_COL = ["WHT", "BLU", "GRN", "BLK", "RED", "BRN", "YEL"]     # RV style (Hopkins / Pollak)
STD_COL = ["WHT", "BLU", "BRN", "BLK", "YEL", "GRN", "PUR"]    # 4-pin based, utility trailers
FUNC = ["GND", "BRAKE", "TAIL", "+12V AUX", "LEFT", "RIGHT", "REV"]


def tab_label(x, y, lines, side):
    """Three short lines above (side -1) or below (side +1) a tab, read top
    down, outside the receptacle (+/- 3.25 mm) so they show with it plugged in."""
    ys = [y + side * d for d in (6.8, 5.55, 4.3)] if side < 0 else [y + d for d in (4.3, 5.55, 6.8)]
    for k, (txt, yy) in enumerate(zip(lines, ys)):
        if txt:
            silk(txt, x, yy, 0.8, bold=(k == 0))


# --- each tab: function and the two colour codes; IN above, OUT below --------
for i in range(7):
    cols = (f"RV {RV_COL[i]}", f"STD {STD_COL[i]}")
    tab_label(X[i], YA, (f"J{i + 1} {FUNC[i]}",) + cols, -1)
    tab_label(X[i], YB, (f"J{i + 11} {FUNC[i]}",) + cols, +1)

# --- breakers and the fused / extra tabs ----------------------------------------
for i, (ref, val, fnet, jref) in FUSED.items():
    amps = val.split()[-1]
    # beside the breaker, on the side away from its neighbour (F2 left, F1 / F3 right)
    side = -1 if FSHIFT[i] < 0 else 1
    silk(f"{ref} {amps} {FUNC[i]}", X[i] + FSHIFT[i] + side * 4.55, FY + 6.4, 0.9, rot=90, bold=True)
    tab_label(X[i], YF, (f"{jref} {FUNC[i]}", "FUSED", f"via {ref} {amps}"), +1)
for i, jref in ((0, "J31"), (4, "J32")):
    tab_label(X[i], YF, (f"{jref} GND", "EXTRA", ""), +1)
tab_label(X[1], YF, ("J24 BRAKE", "BREAKAWAY", "switch out"), +1)

# --- D7: brake magnet freewheel diode, across the BRAKE lane's left edge ---------
silk("D7 1N5408", XD7 - 2.54, YD7 + 4.0, 0.8, bold=True)
silk("brake flyback", XD7 - 2.54, YD7 + 5.3, 0.8)

# --- LED stacks: one line beside the row -----------------------------------------
silk("LED lit = line live", X[0] + 1.5, (YLK + YR) / 2, 0.8, rot=90)

# --- right-hand strip: title and notes --------------------------------------------
RX = X[6] + 7.0
silk("100-square TOW7 v2", RX, 10.0, 1.0, bold=True, just="left")
silk("7-way trailer lights", RX, 12.0, 0.8, just="left")
for k, txt in enumerate(("IN: 7-WAY PIGTAIL", "(tow vehicle)")):
    silk(txt, RX, YA - 0.8 + 1.6 * k, 0.8, bold=(k == 0), just="left")
for k, txt in enumerate(("OUT: TRAILER", "LIGHTS")):
    silk(txt, RX, YB - 0.8 + 1.6 * k, 0.8, bold=(k == 0), just="left")
for k, txt in enumerate(("Jn = 7-way cavity n",
                         "J1n = out of Jn",
                         "colours: RV / STD,",
                         "check with a tester",
                         "",
                         "tabs 6.35 mm (1/4 in)",
                         "20 A per line max",
                         "J1-J7 -> J11-J17",
                         "NOT fused",
                         "",
                         "J21 +12V AUX via F1",
                         "J22 TAIL via F2",
                         "J23 REV via F3",
                         "auto-reset ATO",
                         "breakers",
                         "",
                         "J24 BRAKE: breakaway",
                         "switch out")):
    if txt:
        silk(txt, RX, 54.0 + 1.5 * k, 0.8, just="left")

# --- back: ratings and notes (mirrored), between F1 and F3 ------------------------
BACK = pcbnew.B_SilkS
for k, txt in enumerate(("100-square TOW7 v2",
                         "7-way trailer light pass-through",
                         "Jn = SAE J2863 7-way cavity n",
                         "1 oz copper, 1.6 mm FR4",
                         "tabs: Keystone 1287-ST, 6.35 mm",
                         "lanes 9 mm both layers: 20 A",
                         "J1-J7 -> J11-J17 NOT fused:",
                         "the tow vehicle's fuses protect them",
                         "F1 20A: J21   F2 10A: J22",
                         "F3 10A: J23",
                         "J24 = BRAKE, for the breakaway switch",
                         "LED: (13.8-0.7-2) V / 2k2 = 5 mA")):
    silk(txt, (X[3] + FSHIFT[3] + X[6] + FSHIFT[6]) / 2, 54.0 + 1.6 * k, 1.0 if k == 0 else 0.8, layer=BACK, bold=(k == 0))
