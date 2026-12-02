# Silkscreen: legends and reference placement (exec'd by build_bat1.py)

# title: top left, above the 12 V tabs; notes: top right, beside the 5 V supply
silk("100-square BAT1 v1", 22.0, 2.4, 1.2)
silk("Battery monitor: 1 shunt, SoC", 22.0, 4.7, 0.8)
for _k, _t in enumerate(("LiFePO4 12 V", "RS485 Modbus", "shunt in BAT NEG", "wiring: see back")):
    silk(_t, 82.5, 2.6 + 1.6 * _k, 0.8)

# --- 12 V input (series standard): J50 GND and J5 +12V tabs, D80 blocks a reversed supply ---
silk("GND", 9.3, TAB_Y, 0.8, rot=90)        # beside each tab, reading upwards
silk("+12V", 21.3, TAB_Y, 0.8, rot=90)
silk("12V IN  max 1.05 A  fuse 2 A", 16.0, 7.4, 0.8)   # clear of the H1 standoff
for _r in ("J5", "J50", "D80"):
    fps[_r].Reference().SetVisible(False)

# --- alarm outputs (OUT-SINK bank, left edge) ---
for k, txt in enumerate(("OUT 1-8", "1,3: V+", "5-19: OUT1-8", "even: GND")):
    silk(txt, 5.8, 19.8 + 1.7 * k, 0.9 if k == 0 else 0.8)
top_row = min(OUT_ROW.values())
for n, y in OUT_ROW.items():
    silk(str(n), 23.75, y, 0.8)
silk("2k2", 15.57, top_row - 3.1, 0.8)
silk("LED", 20.73, top_row - 3.1, 0.8)

# --- shunt and temperature inputs (right edge) ---
silk("SHUNT", JX, J2_Y - 4.8, 0.9)
for _k, _t in enumerate(("BAT-", "LOAD-", "BAT+")):
    silk(_t, 89.4, J2_Y + 2.5 * _k, 0.8)
silk("NTC1", 89.6, J3_Y + 1.25, 0.8)
silk("NTC2", 89.6, J4_Y + 1.25, 0.8)
silk("MCP3421", 71.8, 19.75, 0.8, rot=90)

# references: keep the ICs, hide the rest (legends say what everything is)
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    if not ref.startswith("U") or ref == "U3":
        r.SetVisible(False)
fps["U1"].Reference().SetPosition(P(38.61 + 8.89, 30.0))
fps["U2"].Reference().SetPosition(P(33.5 - 3.81, 52.0 - 10.16))
fps["U2"].Reference().SetTextAngleDegrees(90)

# --- RS485 + 5 V block (shared) ---
RS485_BACK = (30.0, 83.0)
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_silk.py")).read())

# --- notes on the back ---
for k, txt in enumerate((
        "SHUNT WIRING (battery negative)",
        "battery NEG post -> shunt -> everything else;",
        "nothing else may touch the battery NEG post",
        "J2: 1 = shunt BAT side, 2 = shunt LOAD side,",
        "3 = battery + (fuse each sense wire at its end)",
        "board GND = load side of the shunt",
        "I = Vshunt x 200 A / 75 mV (MCP3421 +/-256 mV)",
        "Vbat = Vadc x (47k + 10k) / 10k = Vadc x 5.7",
        "NTC: 10k (B 3950) to GND, 10k pull-up to 3V3")):
    silk(txt, 30.0, 66.0 + 1.55 * k, 0.85 if k == 0 else 0.8, layer=pcbnew.B_SilkS)
