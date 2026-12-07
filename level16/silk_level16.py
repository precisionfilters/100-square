# Silkscreen: legends and reference placement (exec'd by build_level16.py)

# title: top left; notes: top right, beside the 5 V supply
silk("100-square LEVEL16 v1", 22.0, 2.4, 1.2)
silk("16 probes, up to 4 tanks, common probe", 22.0, 4.7, 0.8)
for _k, _t in enumerate(("Pico RP2040", "RS485 Modbus RTU", "sensitivity: USB/Modbus")):
    silk(_t, 83.0, 2.6 + 1.6 * _k, 0.8)

# --- 12 V input: pin 4 of J6 / J7 (bus power), F80 PTC, D80 blocks a reversed supply;
#     max current and PTC are in the back RS485 notes (lib/pico_rs485_silk.py) ---
for _r in ("F80", "D80"):
    fps[_r].Reference().SetVisible(False)
silk("PTC", BUS_POWER_POS["F80"][0], BUS_POWER_POS["F80"][1] + 2.6, 0.8)
silk("5822", BUS_POWER_POS["D80"][0], BUS_POWER_POS["D80"][1] + 3.9, 0.8)
for _r in ("D80",):                            # its "A" mark crowds J7
    for item in list(fps[_r].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[_r].Remove(item)

# --- probe banks ---
for k, txt in enumerate(("PROBES 1-8", "1,3: COM", "5-19: P1-P8", "even: GND")):
    silk(txt, 94.0, 11.6 + 1.7 * k, 0.9 if k == 0 else 0.8)
for k, txt in enumerate(("PROBES 9-16", "1,3: COM", "5-19: P9-P16", "even: GND")):
    silk(txt, 5.0, 64.0 + 1.7 * k, 0.9 if k == 0 else 0.8)   # left of U3

# references: keep the ICs, hide the rest
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    if not ref.startswith("U"):
        r.SetVisible(False)
fps["U1"].Reference().SetPosition(P(38.61 + 8.89, 30.0))
fps["U2"].Reference().SetPosition(P(61.22 + 8.89, 56.134 - 3.81))
fps["U3"].Reference().SetPosition(P(11.5 + 3.81, 66.0 + 8.89))
fps["U3"].Reference().SetTextAngleDegrees(90)

# --- RS485 + 5 V block (shared) ---
RS485_BACK = (76.5, 69.6)        # under the RS485 module, right of its pins
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_silk.py")).read())

# --- notes on the back: top left (no tabs on this board) ---
BACK = pcbnew.B_SilkS
for k, txt in enumerate((
        "PROBES: AC only, ~1 kHz",
        "COM: GP27 -> 1k -> 1u -> J1 / J2 pins 1,3",
        "probe: 100n -> 100k to 1.65V,",
        "10k -> 74HC4051: J1 -> ADC0 (GP26),",
        "J2 -> ADC2 (GP28)",
        "wet = signal above the probe's",
        "threshold (set over USB/Modbus)",
        "tanks 1-4: probe groups (USB/Modbus)")):
    silk(txt, 18.0, 9.2 + 1.55 * k, 0.8, layer=BACK)
