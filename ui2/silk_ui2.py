# Silkscreen: legends and reference placement (exec'd by build_ui2.py)

# title: top left, above the 12 V tabs
silk("100-square UI2 v2", 21.5, 2.3, 1.2)
silk("LCD 20x4/16x2 | 8 LED | 8 BTN | 2 ENC", 21.5, 4.6, 0.8)
silk("RS485 Modbus | Raspberry Pi Pico", 68.0, 96.0, 0.8)

# --- 12 V input (series standard): J50 GND and J5 +12V tabs, D80 blocks a reversed supply ---
silk("GND", 9.3, TAB_Y, 0.8, rot=90)        # beside each tab, reading upwards
silk("+12V", 21.3, TAB_Y, 0.8, rot=90)
silk("12V IN  max 1.15 A  fuse 2 A", 15.5, 7.4, 0.8)
for _r in ("J5", "J50", "D80"):
    fps[_r].Reference().SetVisible(False)

# --- banks ---
for k, txt in enumerate(("LED 1-8 (J1)", "1,3: V+ 12V", "5-19: LED1-8", "even: GND")):
    silk(txt, 16.4, 21.6 + 1.7 * k, 0.9 if k == 0 else 0.8)
for k, txt in enumerate(("BTN 1-8", "(J2)", "IN-SW", "5-19:", "switch", "to GND", "1,3: n/c", "even:", "GND")):
    silk(txt, 6.3, 72.5 + 1.6 * k, 0.9 if k < 2 else 0.8)

# --- displays ---
silk("LCD", J11_POS[0] - 1.27, J11_POS[1] - 24.8, 0.8)
silk("CONTRAST", RV_X, 18.7, 0.8)
silk("BACKLIGHT", 60.5, 85.5, 0.8)
silk("BL R (link)", 64.27, 57.4, 0.8)

# --- encoders ---
for e, y0 in ENC_Y.items():
    for k, txt in enumerate(("A", "G", "B", "S", "G")):
        silk(txt, 95.5 - 5.1, y0 + 2.5 * k, 0.8)
    silk(f"ENC{e}", 88.6, y0 + 5.0, 0.8, rot=90)

# references: keep the ICs, hide the rest (legends say what everything is)
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    if not ref.startswith("U"):
        r.SetVisible(False)
fps["U1"].Reference().SetPosition(P(38.61 + 8.89, 30.0))
fps["U2"].Reference().SetPosition(P(ULN_X - 3.81, 54.0 - 10.16))
fps["U2"].Reference().SetTextAngleDegrees(90)
fps["U3"].Reference().SetPosition(P(BTN_X0 + 16.51, 69.0 - 3.81))
fps["U3"].Reference().SetTextAngleDegrees(0)
fps["U6"].Reference().SetPosition(P(BUF_X + 3.81, BUF_Y + 11.43))
fps["U6"].Reference().SetTextAngleDegrees(90)

# --- RS485 + 5 V block (shared with io16 / tc4) ---
RS485_BACK = (70.0, 87.0)        # bottom right: no pads there
RS485_10K_LABELS = False          # the backlight link resistors sit there
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_silk.py")).read())

# --- notes on the back ---
BACK = pcbnew.B_SilkS
# under the Pico: no pads between its pin rows
for k, txt in enumerate((
        "LCD J11: 2x8,",
        "pin n = LCD pin n;",
        "16-way ribbon, solder",
        "its far end into the",
        "LCD's holes in order",
        "R21: wire link;",
        "LCD without its own",
        "backlight R: (5V-Vf)/I",
        "LCD size: holding 7",
        "U6 AHCT541: 3V3->5V",
        "ENC: 1A 2G 3B 4SW 5G",
        "LED J1: OUT-SINK,",
        "V+ = 12V",
        "BTN J2: switch to GND",
        "MCP23017 at I2C 0x20",
        "IDLE ~15 mA @ 12V",
        "(nothing plugged in)")):
    if txt:
        silk(txt, 47.5, 12.0 + 1.55 * k, 0.85 if k == 0 else 0.8, layer=BACK)
