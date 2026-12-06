# Silkscreen: legends and reference placement (exec'd by build_level8.py)

# title: top left, above the 12 V tabs; notes: top right, beside the 5 V supply
silk("100-square LEVEL8 v1", 22.0, 2.4, 1.2)
silk("8-channel tank level, common probe", 22.0, 4.7, 0.8)
for _k, _t in enumerate(("Pico RP2040", "RS485 Modbus RTU", "sensitivity: USB/Modbus")):
    silk(_t, 83.0, 2.6 + 1.6 * _k, 0.8)

# --- 12 V input: pin 4 of J6 / J7 (bus power), F80 PTC, D80 blocks a reversed supply ---
silk("12V IN: J6 / J7 pin 4", 15.5, 7.4, 0.8)
silk("max 0.1 A, F80 PTC 0.25 A", 15.5, 9.0, 0.8)
for _r in ("F80", "D80"):
    fps[_r].Reference().SetVisible(False)
    for item in list(fps[_r].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[_r].Remove(item)
silk("PTC", BUS_POWER_POS["F80"][0], BUS_POWER_POS["F80"][1] + 2.6, 0.8)
silk("5822", BUS_POWER_POS["D80"][0], BUS_POWER_POS["D80"][1] + 3.9, 0.8)

# --- probe bank (right edge) ---
for k, txt in enumerate(("PROBES", "1,3: COM", "5-19: P1-P8", "even: GND")):
    silk(txt, 94.0, 11.6 + 1.7 * k, 0.9 if k == 0 else 0.8)

# references: keep the ICs, hide the rest
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    if not ref.startswith("U"):
        r.SetVisible(False)
fps["U1"].Reference().SetPosition(P(38.61 + 8.89, 30.0))
fps["U2"].Reference().SetPosition(P(40.0 + 3.81, 57.0 + 8.89))
fps["U2"].Reference().SetTextAngleDegrees(90)

# --- RS485 + 5 V block (shared) ---
RS485_BACK = (72.0, 79.5)
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_silk.py")).read())

# --- notes on the back ---
BACK = pcbnew.B_SilkS
for k, txt in enumerate((
        "PROBES (J1): AC only, ~1 kHz",
        "COM: GP27 -> 1k -> 1u -> pins 1,3",
        "probe: 100n -> 100k to 1.65V,",
        "10k -> 74HC4051 -> ADC0 (GP26)",
        "wet = signal above the channel's",
        "threshold (set over USB/Modbus)",
        "wet / slosh / probe fault: read",
        "over Modbus or USB")):
    silk(txt, 24.0, 76.0 + 1.55 * k, 0.85 if k == 0 else 0.8, layer=BACK)
