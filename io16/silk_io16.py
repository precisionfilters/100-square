# Silkscreen: legends and reference placement (exec'd by build_io16.py)

# title: top left, above the 12 V tabs; notes: top right, beside the 5 V supply
silk("100-square IO16 v2", 22.0, 2.4, 1.2)
silk("7 in / 16 out / RS485 Modbus", 22.0, 4.7, 0.8)
for _k, _t in enumerate(("Pico RP2040", "IN 5-24 V", "OUT sink to GND")):
    silk(_t, 84.5, 2.6 + 1.6 * _k, 0.8)

# --- 20-pin box headers: one pinout for every bank -------------------------
#   pins 1,3 = V+ (outputs) or GND (inputs/analog), pins 5-19 odd = ch 1-8,
#   every even pin = GND
for x, y, lines in (
        (5.8, 19.8, ("OUT 1-8", "1,3: V+", "5-19: OUT1-8", "even: GND")),
        (94.0, 11.6, ("IN 1-7", "1,3,19: n/c", "5-17: IN1-7", "even: GND")),
        (16.0, 88.6, ("OUT 9-16", "1,3: V+", "5-19: OUT9-16", "even: GND"))):
    for k, txt in enumerate(lines):
        silk(txt, x, y + 1.7 * k, 0.9 if k == 0 else 0.8)

# --- 12 V input (series standard): J50 GND and J5 +12V tabs, D80 blocks a reversed supply ---
silk("GND", 9.3, TAB_Y, 0.8, rot=90)        # beside each tab, reading upwards
silk("+12V", 21.3, TAB_Y, 0.8, rot=90)
silk("12V IN  max 2.2 A  fuse 4 A", 15.5, 7.4, 0.8)
for _r in ("J5", "J50", "D80"):
    fps[_r].Reference().SetVisible(False)

# --- outputs 1-8 (left) ---------------------------------------------------
top_row = min(OUT_ROW.values())
for n, y in OUT_ROW.items():
    silk(str(n), 23.75, y, 0.8)
silk("2k2", 15.57, top_row - 3.1, 0.8)
silk("LED", 20.73, top_row - 3.1, 0.8)

# --- outputs 9-16 (bottom) ------------------------------------------------
for n, x in OUT2_X.items():
    silk(str(n), x, 87.3, 0.8)
silk("2k2", 16.2, 78.3, 0.8)
silk("LED", 16.2, 84.1, 0.8)

# --- inputs (right) -------------------------------------------------------
for txt, x in (("100n", 61.55), ("3V3", 66.57), ("47k", 71.77), ("2k2", 77.57), ("LED", 84.23)):
    silk(txt, x, IN_ROW[1] - 3.1, 0.8)

# references: keep the main parts, hide the small per-channel ones (values are printed above)
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    if not ref.startswith(("U", "J")):
        r.SetVisible(False)
fps["U2"].Reference().SetPosition(P(33.5 - 3.81, 52.0 - 10.16))
fps["U2"].Reference().SetTextAngleDegrees(90)
for ref in ("J1", "J2", "J3"):
    fps[ref].Reference().SetVisible(False)   # the legends say what each header is
fps["U3"].Reference().SetPosition(P(48.0 - 10.16, 66.0 + 3.81))
fps["U3"].Reference().SetTextAngleDegrees(0)

fps["U1"].Reference().SetPosition(P(38.61 + 8.89, 30.0))

# drop the Zener/Schottky footprints' own "A"/"K" marker text; it lands on the next pad
for ref in [f"D{10 + i}" for i in range(1, 8)]:
    for item in list(fps[ref].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[ref].Remove(item)

# --- field resistor math (back of the board, mirrored) -----------------
silk("math: see back", 84.5, 7.4, 0.8)
BACK = pcbnew.B_SilkS
back_blocks = (
    (39.0, 55.2, (           # back of the board, between U2 and U3: no pads there
        "DIGITAL IN THRESHOLD (each channel)",
        "Von ~ 2.0V x (R + 50k) / 50k  (approx.)",
        "R = R11-R17 (47k)  50k = Pico pull-down",
        "10k 2.4V  47k 3.9V  100k 6V  200k 10V",
        "IN LED: R21-R27 = (Vin - 2V) / 4mA",
        "OUT LED: R1-8, R31-38 = (V+ - 2V) / 4mA",
    )),
)
for x, y, lines in back_blocks:
    for k, txt in enumerate(lines):
        t = silk(txt, x, y + 1.55 * k, 0.85 if k == 0 else 0.8, layer=BACK)
        bb = t.GetBoundingBox()
        print("back silk %-42s x %.1f..%.1f" % (txt, pcbnew.ToMM(bb.GetLeft()), pcbnew.ToMM(bb.GetRight())))

# --- RS485 + 5 V block (shared with tc4) ---
RS485_BACK = (75.0, 83.3)      # below the RS485 parts, clear of their pads
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_silk.py")).read())
