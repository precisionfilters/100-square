# Silkscreen: legends and reference placement (exec'd by build_dc3.py)

# title: top left, above the 12 V tabs; notes: top right, beside the 5 V supply
silk("100-square DC3 v1", 22.0, 2.4, 1.2)
silk("DC monitor: 3 ch, V A W Wh Ah", 22.0, 4.7, 0.8)
for _k, _t in enumerate(("0-60 V  10 A / ch", "RS485 Modbus", "ext shunt: see back")):
    silk(_t, 87.0, 2.6 + 1.6 * _k, 0.8)

# --- 12 V input: pin 4 of J6 / J7 (bus power), F80 PTC, D80 blocks a reversed supply ---
silk("12V IN: J6 / J7 pin 4", 16.0, 7.4, 0.8)
silk("max 0.1 A, F80 PTC 0.25 A", 16.0, 9.0, 0.8)
for _r in ("F80", "D80"):
    fps[_r].Reference().SetVisible(False)
    for item in list(fps[_r].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[_r].Remove(item)
silk("PTC", BUS_POWER_POS["F80"][0], BUS_POWER_POS["F80"][1] + 2.6, 0.8)
silk("5822", BUS_POWER_POS["D80"][0], BUS_POWER_POS["D80"][1] + 3.9, 0.8)

# --- channels ---
# CH1, left edge
silk("CH1 OUT", 6.5, 27.6, 0.9)
silk("CH1 IN", 6.5, 56.4, 0.9)
silk("5 mR", 19.2, 42.35, 0.8, rot=90)
silk("68V", 19.0, 65.4, 0.8)
silk("100R 1k", 25.5, 58.4, 0.8)
# CH2, bottom edge
silk("CH2 OUT", 27.0, 85.0, 0.9)
silk("CH2 IN", 42.3, 85.0, 0.9)
silk("5 mR", 34.65, 83.6, 0.8)
silk("68V", 52.0, 78.4, 0.8, rot=90)
silk("100R 1k", 25.4, 75.0, 0.8)
# CH3, right edge
silk("CH3 IN", 93.0, 20.4, 0.9)
silk("CH3 OUT", 93.0, 51.0, 0.9)
silk("5 mR", 86.2, 36.35, 0.8, rot=90)
silk("68V", 79.0, 19.6, 0.8)
silk("100R 1k", 77.3, 27.6, 0.8)
# the TVS footprints' own A / K letters crowd the "68V" labels
for _d in ("D1", "D2", "D3"):
    for _it in list(fps[_d].GraphicalItems()):
        if _it.GetClass() in ("PCB_TEXT", "FP_TEXT") and _it.GetText() in ("A", "K"):
            fps[_d].Remove(_it)
# I2C pull-ups
silk("4k7", 62.27, 55.2, 0.8)
silk("4k7", 67.77, 55.2, 0.8)
silk("10k", 73.27, 55.2, 0.8)

# references: the INA228 adapters (labelled by channel) and the Pico
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    r.SetVisible(False)
fps["U1"].Reference().SetVisible(True)
fps["U1"].Reference().SetPosition(P(38.61 + 8.89, 30.0))
for _ref, _txt, _x, _y, _rot in (("U2", "INA228 CH1", 28.69, 41.92, 90), ("U3", "INA228 CH2", 36.92, 63.81, 0),
                                 ("U6", "INA228 CH3", 66.11, 37.08, 90)):
    silk(_txt, _x, _y, 0.9, rot=_rot)

# --- RS485 + 5 V block (shared); its notes go on the back, top left ---
RS485_BACK = (18.0, 20.5)
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_silk.py")).read())

# --- notes on the back, bottom right (above F80 / D80 / D90) ---
for k, txt in enumerate((
        "CHANNELS: IN -> 5 mR shunt -> OUT",
        "0-60 V, 10 A max; fuse at the source",
        "system negative common with 12V GND",
        "over 10 A: leave the 5 mR out, wire an",
        "external shunt's sense terminals to IN",
        "(supply side) and OUT, fused at the shunt",
        "I2C: CH1 0x40  CH2 0x41  CH3 0x44")):
    silk(txt, 69.75, 75.5 + 1.55 * k, 0.85 if k == 0 else 0.8, layer=pcbnew.B_SilkS)

# drop the BAT46 footprints' own "A" marker text; it lands on the next pad
for ref in [f"D{c}{i}" for c in (1, 2, 3) for i in (1, 2, 3)]:
    for item in list(fps[ref].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[ref].Remove(item)
