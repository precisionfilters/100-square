# Silkscreen: legends and reference placement (exec'd by build_gpib1.py)

silk("100-square GPIB1 v1", 61.0, 92.0, 1.2)
silk("3458A GPIB -> SCPI over TCP 5025", 61.0, 94.6, 0.8)

# connectors
silk("GPIB IEEE-488", J1_X, 18.6, 0.9)
silk("+12V", TAB_X - 7.6, TAB_Y[0], 0.9)
silk("GND", TAB_X - 7.6, TAB_Y[1], 0.9)
silk("12V IN (9-14V)", TAB_X - 0.5, TAB_Y[1] + 7.2, 0.8)
silk("max 0.25A, fuse 1A", TAB_X - 0.5, TAB_Y[1] + 9.0, 0.8)
silk("12V ON", 80.6, 57.6, 0.8)
silk("SHIELD-GND", 93.98, 24.6, 0.8)
silk("1M||10n", 95.6, 9.0, 0.8)

# LEDs (left edge) with their resistor math
for y, txt in ((43.9, "TX"), (51.5, "RX")):
    silk(txt, 4.2, y, 0.8)
silk("5V", 4.2, 60.4, 0.8)

# resistor networks
silk("470R", RN_X + 3.81, RN1_Y - 2.6, 0.8)
silk("470R", RN_X + 3.81, RN2_Y + 20.4, 0.8)
silk("10k", 32.0, RN2_Y + 20.4, 0.8)
silk("(3.3-0.5)/470 = 6mA max", 43.0, 88.6, 0.8)

# power
silk("R-78E 5V", PSU_X + 2.54, PSU_Y - 4.6, 0.8)
silk("5822", 87.63, 66.6, 0.8)
silk("5819", 7.62, 89.6, 0.8)

# references: keep the ICs, hide the rest
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    if not ref.startswith("U"):
        r.SetVisible(False)
fps["U1"].Reference().SetPosition(P(MOD_X - 8.89, 20.0))
fps["U1"].Reference().SetTextAngleDegrees(0)          # the module is turned 180
fps["U2"].Reference().SetPosition(P(UX - 3.81, U2_Y - 11.43))
fps["U2"].Reference().SetTextAngleDegrees(90)
fps["U3"].Reference().SetPosition(P(UX - 3.81, U3_Y - 11.43))
fps["U3"].Reference().SetTextAngleDegrees(90)
fps["U4"].Reference().SetPosition(P(PSU_X + 2.54, PSU_Y - 2.4))

# --- notes on the back ---
BACK = pcbnew.B_SilkS
for k, txt in enumerate((
        "GPIB1: GP0-7 REN IFC NDAC NRFD DAV EOI ATN SRQ",
        "GP8-15 DIO1-8, GP22 TE, GP26 TX, GP27 RX",
        "GP28 = 5V x 10k / 20k = 2.5V",
        "U3 DC = GND (controller), U2 PE = GND",
        "TE low = listen (2k2 pull-down)",
        "RN3 10k: control lines false at boot",
        "12V LED (12V - 2.4V) / 2k2 = 4.4 mA",
        "TX, RX (3.3V - 2V) / 1k = 1.3 mA")):
    silk(txt, 33.0, 86.0 + 1.6 * k, 0.8, layer=BACK)
