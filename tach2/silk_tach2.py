# Silkscreen: legends and reference placement (exec'd by build_tach2.py)
# Text is 0.8 mm or larger (the series' DRC minimum). The front-end columns
# are too dense for a value beside every part on the front: their values are
# on the back, under each part; the front carries the DIP legend (the values
# you would change) and the threshold math.

silk("100-square TACH2 v1", 22.0, 2.4, 1.2)
silk("2 x tach / pulse in, pulse out", 22.0, 4.7, 0.8)
for _k, _t in enumerate(("RS485 Modbus", "inputs +/-60 V", "wiring: see back")):
    silk(_t, 82.5, 2.6 + 1.6 * _k, 0.8)

# --- 12 V input: pin 4 of J6 / J7 (bus power), F80 PTC, D80 blocks a reversed supply ---
silk("12V IN: J6 / J7 pin 4", 16.0, 7.4, 0.8)
silk("max 0.25 A, F80 PTC 0.4 A", 16.0, 9.0, 0.8)
for _r in ("F80", "D80"):
    fps[_r].Reference().SetVisible(False)
    for item in list(fps[_r].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[_r].Remove(item)
silk("PTC", BUS_POWER_POS["F80"][0], BUS_POWER_POS["F80"][1] + 2.6, 0.8)
silk("5822", BUS_POWER_POS["D80"][0], BUS_POWER_POS["D80"][1] + 3.9, 0.8)

# BAT46 footprints carry an "A" by the bent lead: it collides with the next
# part's outline in the dense columns (the body outline marks the cathode)
for _r, _fp in fps.items():
    if _r.startswith("D") and _fp.GetValue() == "BAT46":
        for item in list(_fp.GraphicalItems()):
            if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
                _fp.Remove(item)

BACK = pcbnew.B_SilkS


def _pad(ref, num):
    for _pd in fps[ref].Pads():
        if _pd.GetNumber() == num:
            return pcbnew.ToMM(_pd.GetPosition().x), pcbnew.ToMM(_pd.GetPosition().y)


def value_beside(ref, side=1, layer=pcbnew.F_SilkS):
    """Value of an upright 2-pad part, reading along the column, in the gap
    beside its pad 2 (the end without the body outline)."""
    x, y = _pad(ref, "2")
    silk(fps[ref].GetValue(), x + side * 2.25, y, 0.8, rot=90, layer=layer)


# --- channel inputs (left edge), one block per channel ---
for c, jref, ytitle in (("1", "J1", 24.6), ("2", "J2", 2 * MIRROR_Y - 24.6)):
    silk("CH" + c, 5.0 if c == "2" else 4.0, ytitle, 1.0)
    for num, txt in (("1", "PWR"), ("2", "SIG+"), ("3", "SIG-"), ("4", "GND")):
        silk(txt, 9.9, _pad(jref, num)[1], 0.8)
    # front-end columns: values on the back
    for ref in [r for r in fps if len(r) == 4 and r[1] == c and r[0] in "RCD"
                and r[2:] < "14" and r != f"D{c}05"]:
        value_beside(ref, layer=BACK)
    # pulse LED + 1k; sensor power jumper (12 V or 5 V) and its PTC
    _x, _y = _pad(f"R{c}14", "1")
    silk("1k", _x + 1.27, _y + (-2.6 if c == "1" else 2.6), 0.8)
    _x1, _y1 = _pad(f"JP{int(c) + 2}", "1")
    _x3, _y3 = _pad(f"JP{int(c) + 2}", "3")
    _s = 1 if _y3 > _y1 else -1
    silk("12V", _x1, _y1 - _s * 2.3, 0.8)
    silk("5V", _x3, _y3 + _s * 2.3, 0.8)
    _a, _b = _pad(f"F{c}", "1"), _pad(f"F{c}", "2")
    silk("PTC", (_a[0] + _b[0]) / 2, (_a[1] + _b[1]) / 2, 0.8, rot=90)
silk("values on the back", 28.3, 20.3, 0.8)
silk("values on the back", 28.3, 2 * MIRROR_Y - 20.3, 0.8)

# DIP switches S1 / S2: legend between the channels (the switch prints 1-6)
for k, txt in enumerate(("DIP ON:", "1 SE  SIG- GND", "2 PU12 2k2 12V", "3 PU5  4k7 5V",
                         "4 F20k  220p", "5 F2k   2n2", "6 HYST+ 470k")):
    silk(txt, 16.6, 52.6 + 1.4 * k, 0.8)

# --- comparator and threshold buffers ---
# names in the gaps above and below U2 (the chips' bodies would hide them)
silk("U2 LM2903", U2_X - 3.81, U2_Y + 9.65, 0.8)
silk("U3 MCP6024", U3_X + 3.81, U3_Y - 2.3, 0.8)
for ref in ("R1", "C1", "R2", "C2", "R6", "R3", "C3", "R4", "C4", "C5"):
    value_beside(ref, layer=BACK)
value_beside("C6")
_x, _y = _pad("R5", "1")
silk("10k", _x + 1.27, _y + 2.0, 0.8, layer=BACK)

# --- pulse outputs (right edge) ---
silk("OUT", J3_X, J3_Y - 4.8, 0.9)
for num, txt in (("1", "OUT1"), ("2", "OUT2"), ("3", "GND")):
    silk(txt, 89.6, _pad("J3", num)[1], 0.8)
silk("30V 100mA max", 92.0, 35.0, 0.8)
for ref in ("F3", "F4"):
    _a, _b = _pad(ref, "1"), _pad(ref, "2")
    silk("PTC", (_a[0] + _b[0]) / 2, _a[1], 0.8)
for ref in ("Q1", "Q2"):
    _x, _y = _pad(ref, "3")
    silk("BC337", _x + 2.0, _y, 0.8, rot=90)
for ref in ("R7", "R8", "R11", "R12", "C7"):
    value_beside(ref)
for ref, dy in (("R9", -2.0), ("R10", 2.0)):
    _x, _y = _pad(ref, "1")
    silk("2k2", _x + 1.27, _y + dy, 0.8)
for ref, txt in (("JP5", "OUT1 PU"), ("JP6", "OUT2 PU")):
    _x, _y = _pad(ref, "1")
    silk(txt, _x + 1.27, _y - 2.75, 0.8)
silk("V+ sense", 62.0, 50.3, 0.8)

# --- field math (front, right of the Pico) ---
for k, txt in enumerate((
        "THRESHOLD at the input:",
        "Vth = 4.55 x (VT - 1.65 V), +/-7.5 V",
        "4.55 = 100k in / 22k bias (P and N)",
        "hyst 70 mV (4.7M); HYST+ 0.7 V (470k)",
        "filter 220p: 20 kHz, 2n2: 2 kHz",
        "ADC = P x 150k / 250k (GP26, GP27)",
        "V+ = ADC x 5.7 (47k / 10k, GP28)")):
    silk(txt, 77.6, 45.0 + 1.5 * k, 0.8)

# references: keep the ICs, hide the rest
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    if not ref.startswith("U") or ref in ("U2", "U3"):
        r.SetVisible(False)
fps["U1"].Reference().SetPosition(P(38.61 + 8.89, 30.0))

# --- RS485 + 5 V block (shared); its back notes go bottom right ---
RS485_BACK = (73.75, 79.25)
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_silk.py")).read())

# --- notes on the back (right of the Pico) ---
for k, txt in enumerate((
        "SENSOR WIRING  J1 / J2:",
        "1 PWR  2 SIG+  3 SIG-  4 GND",
        "3-wire Hall / open collector: PWR,",
        "  SIG+, GND; DIP SE on, PU5 or PU12",
        "2-wire VR pickup: SIG+, SIG-; SE off",
        "1 signal wire: SIG+ (and GND); SE on",
        "PWR: jumper 12V or 5V, 100 mA PTC",
        "J3 OUT: open collector 30 V 100 mA;",
        "  OUT PU jumper: 2k2 to 12 V")):
    silk(txt, 77.0, 44.4 + 1.5 * k, 0.85 if k == 0 else 0.8, layer=BACK)
