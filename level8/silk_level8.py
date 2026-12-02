# Silkscreen: legends and reference placement (exec'd by build_level8.py)

# title: top left, above the 12 V tabs; notes: top right, beside the 5 V supply
silk("100-square LEVEL8 v1", 22.0, 2.4, 1.2)
silk("8-channel tank level, common probe", 22.0, 4.7, 0.8)
for _k, _t in enumerate(("Pico RP2040", "RS485 Modbus RTU", "sensitivity: USB/Modbus")):
    silk(_t, 83.0, 2.6 + 1.6 * _k, 0.8)

# --- 12 V input (series standard): J50 GND and J5 +12V tabs, D80 blocks a reversed supply ---
silk("GND", 9.3, TAB_Y, 0.8, rot=90)        # beside each tab, reading upwards
silk("+12V", 21.3, TAB_Y, 0.8, rot=90)
silk("12V IN  max 0.1 A  fuse 1 A", 15.5, 7.4, 0.8)
for _r in ("J5", "J50", "D80"):
    fps[_r].Reference().SetVisible(False)

# --- probe bank (right edge) ---
for k, txt in enumerate(("PROBES", "1,3: COM", "5-19: P1-P8", "even: GND")):
    silk(txt, 94.0, 11.6 + 1.7 * k, 0.9 if k == 0 else 0.8)

# --- troubleshooting LEDs ---
silk("WET", 13.6, LED_Y[1] - 1.6, 0.8)
for n, y in LED_Y.items():
    silk(str(n), 13.6, y, 0.9)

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
RS485_BACK = (72.0, 86.0)      # below R71/JP1, clear of their pads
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
        "LED: on = wet, slow blink = slosh",
        "delay, fast blink = probe fault")):
    silk(txt, 24.0, 76.0 + 1.55 * k, 0.85 if k == 0 else 0.8, layer=BACK)
