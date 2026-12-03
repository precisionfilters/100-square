# Silkscreen: legends and reference placement (exec'd by build_tc4.py)

# title: top left, above the 12 V tabs; notes: top right, beside the 5 V supply
silk("100-square TC4 v2", 22.0, 2.4, 1.2)
silk("8 in / 8 out / 4 TC / RS485", 22.0, 4.7, 0.8)
for _k, _t in enumerate(("Pico RP2040", "IN 5-24 V", "OUT sink to GND", "math: see back")):
    silk(_t, 84.5, 2.6 + 1.6 * _k, 0.8)

# --- 20-pin box headers: one pinout for every bank -------------------------
for x, y, lines in (
        (5.8, 19.8, ("OUT 1-8", "1,3: V+", "5-19: OUT1-8", "even: GND")),
        (94.0, 11.6, ("IN 1-8", "1,3: n/c", "5-19: IN1-8", "even: GND"))):
    for k, txt in enumerate(lines):
        silk(txt, x, y + 1.7 * k, 0.9 if k == 0 else 0.8)

# --- 12 V input (series standard): J50 GND and J5 +12V tabs, D80 blocks a reversed supply ---
silk("GND", 9.3, TAB_Y, 0.8, rot=90)        # beside each tab, reading upwards
silk("+12V", 21.3, TAB_Y, 0.8, rot=90)
silk("12V IN  max 1.15 A  fuse 2 A", 15.5, 7.4, 0.8)
for _r in ("J5", "J50", "D80"):
    fps[_r].Reference().SetVisible(False)

# --- outputs 1-8 (left) ---------------------------------------------------
top_row = min(OUT_ROW.values())
for n, y in OUT_ROW.items():
    silk(str(n), 23.75, y, 0.8)
silk("2k2", 15.77, top_row - 3.1, 0.8)
silk("LED", 20.73, top_row - 3.1, 0.8)

# --- inputs (right) -------------------------------------------------------
for txt, x in (("100n", 61.55), ("3V3", 66.57), ("47k", 71.77), ("2k2", 77.57), ("LED", 84.23)):
    silk(txt, x, IN_ROW[1] - 3.1, 0.8)

# --- thermocouples (TC1 left edge, TC2-4 bottom edge) ----------------------
silk("TC1", TC_PIN + 3.0, TC1_Y, 1.0, rot=90)        # beside the socket, behind its plug
for n, cx in TC_X.items():
    silk(f"TC{n}", cx, TC_PIN_Y - 2.6, 1.0)            # between converter and socket
silk("TC1-4: type K", 45.0, 64.0, 0.8)
silk("ungrounded probes only", 45.0, 65.7, 0.8)

# references: keep the main parts, hide the small per-channel ones (values are printed above)
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    if not ref.startswith(("U", "J")):
        r.SetVisible(False)
fps["U2"].Reference().SetPosition(P(33.5 - 3.81, 52.0 - 10.16))
fps["U2"].Reference().SetTextAngleDegrees(90)
for ref in ["J1", "J2"] + [f"J{10 + n}" for n in range(1, 5)] + [f"U{10 + n}" for n in range(1, 5)]:
    fps[ref].Reference().SetVisible(False)   # the legends / TCn labels say what these are

fps["U1"].Reference().SetPosition(P(38.61 + 8.89, 30.0))

# drop the Zener/Schottky footprints' own "A"/"K" marker text; it lands on the next pad
for ref in [f"D{10 + i}" for i in range(1, 9)]:
    for item in list(fps[ref].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[ref].Remove(item)

# --- field resistor math and TC notes (back of the board, mirrored) -------
BACK = pcbnew.B_SilkS
back_blocks = (   # (x, y, rotation, lines); line k is 1.55 mm further "down" the text
    # back of the Pico, between its two pin rows and above its debug pads: no copper pads
    (43.25, 27.0, 90, (
        "DIGITAL IN THRESHOLD (each channel)",
        "Von ~ 2.0V x (R + 50k) / 50k  (approx.)",
        "R = R11-R18 (47k)  50k = Pico pull-down",
        "10k 2.4V  47k 3.9V  100k 6V  200k 10V",
        "IN LED: R21-R28 = (Vin - 2V) / 4mA",
        "OUT LED: R1-R8 = (V+ - 2V) / 4mA",
    )),
    # below the RS485 notes, above the thermocouple caps
    (41.0, 64.0, 0, (
        "THERMOCOUPLES: MAX31855K on SPI0",
        "SCK GP2, SO GP0, CS GP1/GP3/GP5/GP6",
        "type K, -200..+1350 C, 0.25 C steps",
        "ungrounded probes (grounded = fault)",
    )),
)
for x, y, rot, lines in back_blocks:
    for k, txt in enumerate(lines):
        # mirrored on the back: rotated lines step +x so they read in order from below
        dx, dy = (1.55 * k, 0.0) if rot == 90 else (0.0, 1.55 * k)
        t = silk(txt, x + dx, y + dy, 0.85 if k == 0 else 0.8, rot=rot, layer=BACK)
        bb = t.GetBoundingBox()
        print("back silk %-42s x %.1f..%.1f y %.1f..%.1f" % (txt, pcbnew.ToMM(bb.GetLeft()), pcbnew.ToMM(bb.GetRight()),
                                                          pcbnew.ToMM(bb.GetTop()), pcbnew.ToMM(bb.GetBottom())))

# --- RS485 + 5 V block (shared with io16) ---
RS485_BACK = (40.0, 55.6)      # below U2 and the Pico, clear of pads
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_silk.py")).read())
