# Silkscreen: legends and reference placement (exec'd by build_ipfind1.py)

silk("100-square IPFIND1 v1", 49.75, 1.6, 1.2)
silk("Chassis IP finder", 10.0, 33.2, 0.8)

# connectors and controls
silk("ETHERNET", 92.0, 6.0, 0.8)
silk("USB-C: charge + serial", 9.6, 7.2, 0.8)
silk("POWER", 8.6, 65.5, 0.8, rot=90)
silk("CHG", 45.72, 77.0, 0.8)
silk("CAPTURE", 59.13, 78.6, 0.8)
silk("NEXT", 74.37, 78.6, 0.8)
silk("CONTRAST", 8.6, 52.0, 0.8, rot=90)

# power, with the math
silk("18650 on back (1043P): + at left", 49.75, 84.0, 0.8)
silk("charge 1000V / 4k7 = 213mA", 49.75, 86.0, 0.8)

# backlight sink (right strip)
silk("BL", QX, 33.4, 0.8)
silk("0.3V/27R = 11mA", QX - 2.9, 63.0, 0.8, rot=90)

# references: keep the ICs and switches, hide the rest
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    if not ref.startswith(("U", "Q")):
        r.SetVisible(False)
fps["U1"].Reference().SetPosition(P(MOD_X + 24.0, MOD_Y - 8.9))
fps["U1"].Reference().SetTextAngleDegrees(0)
fps["U2"].Reference().SetPosition(P(33.02, BT_Y + 3.4))
fps["U2"].Reference().SetTextAngleDegrees(0)
fps["Q1"].Reference().SetPosition(P(19.05, BT_Y + 3.4))
fps["Q1"].Reference().SetTextAngleDegrees(0)
fps["Q2"].Reference().SetPosition(P(QX - 4.1, 49.53))
fps["Q2"].Reference().SetTextAngleDegrees(90)

# --- notes on the back ---
BACK = pcbnew.B_SilkS
for k, txt in enumerate((
        "IPFIND1: listen-only IP finder (W5500 MACRAW)",
        "18650 PROTECTED cells only; Q1 blocks a reversed cell",
        "charge: VBUS -> MCP73831, I = 1000V / R2 (4k7: 213mA)",
        "LCD 3.3V: GP7 RS, GP6 E, GP5-2 DB4-7, R/W = GND",
        "backlight: VSYS -> LED -> Q2, (0.95V - 0.65V) / 27R = 11mA",
        "GP14 CAPTURE, GP15 NEXT, GP26 CHG_STAT, GP10 BL")):
    silk(txt, 50.0, 36.0 + 1.4 * k, 0.8, layer=BACK)
