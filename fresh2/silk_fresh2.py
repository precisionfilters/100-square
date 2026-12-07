# Silkscreen: legends and reference placement (exec'd by build_fresh2.py)

# title: top left; notes: top right, beside the 5 V supply
silk("100-square FRESH2 v1", 22.0, 2.4, 1.2)
silk("2 fresh tanks + tilt, level LEDs", 22.0, 4.7, 0.8)
for _k, _t in enumerate(("Pico RP2040", "RS485 Modbus RTU", "setup: USB/Modbus")):
    silk(_t, 83.0, 2.6 + 1.6 * _k, 0.8)

# --- 12 V input: pin 4 of J6 / J7 (bus power), F80 PTC, D80 blocks a reversed supply;
#     max current and PTC are in the back RS485 notes (lib/pico_rs485_silk.py) ---
for _r in ("F80", "D80"):
    fps[_r].Reference().SetVisible(False)
silk("PTC", BUS_POWER_POS["F80"][0], BUS_POWER_POS["F80"][1] + 2.6 + 1.0, 0.8)
silk("5822", BUS_POWER_POS["D80"][0], BUS_POWER_POS["D80"][1] + 3.9, 0.8)
for _r in ("D1", "D80"):                       # their "A" marks crowd R22 / J7
    for item in list(fps[_r].GraphicalItems()):
        if item.GetClass() in ("PCB_TEXT", "FP_TEXT") and item.GetText() in ("A", "K"):
            fps[_r].Remove(item)

# --- level LED bank (left edge) ---
for k, txt in enumerate(("LEVEL LEDS", "OUT-SINK", "1,3: V+ 12V", "5-19: OUT1-8", "even: GND")):
    silk(txt, 5.4, 61.0 + 1.7 * k, 0.9 if k == 0 else 0.8)
# what each channel shows (the panel is wired to match)
for k, txt in enumerate(("LEVEL PANEL",
                         "OUT1 width + end low (red)",
                         "OUT2 width level (green)",
                         "OUT3 width - end low (red)",
                         "OUT4 length + end low (red)",
                         "OUT5 length level (green)",
                         "OUT6 length - end low (red)",
                         "OUT7 OUT8 spare",
                         "red blinking: nearly level")):
    silk(txt, 81.5, 24.0 + 1.6 * k, 0.9 if k == 0 else 0.8)

# --- ADC dividers (right of the Pico, rows GP28 / GP27 / GP26 from the top) ---
for k, txt in ((3, "5V"), (2, "S2"), (1, "S1")):
    silk(txt, ADC_X - 2.4, ADC_ROWS[k], 0.8)
for k, txt in enumerate(("ADC 20k / 22k", "x 22/42 = 0.524")):
    silk(txt, ADC_X + 4.25, ADC_ROWS[1] + 5.6 + 1.6 * k, 0.8)

# --- sensors, pump (bottom edge): label above each connector ---
for ref, txt in (("J3", "SENSOR 1"), ("J4", "SENSOR 2")):
    x = SENS_X[ref] + 2.5
    silk(txt, x, SENS_Y - 4.4, 0.8)
    silk("5V SIG GND", x, SENS_Y + 4.6, 0.8)
silk("PUMP", PUMP_X + 1.25, SENS_Y - 4.4, 0.8)
silk("12V GND", PUMP_X + 1.25, SENS_Y + 4.6, 0.8)

# references: keep the ICs, hide the rest
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.0, 1.0))
    r.SetTextThickness(mm(0.15))
    if not ref.startswith("U"):
        r.SetVisible(False)
fps["U1"].Reference().SetPosition(P(38.61 + 8.89, 30.0))
fps["U2"].Reference().SetPosition(P(33.5 - 3.81, 52.0 - 10.16))     # inside the ULN2803A's socket
fps["U2"].Reference().SetTextAngleDegrees(90)
fps["U7"].Reference().SetPosition(P(24.5, 19.8))                  # above the SCL3300 (turned 180, its own spot is on U2)
fps["U7"].Reference().SetTextAngleDegrees(0)

# --- RS485 + 5 V block (shared) ---
RS485_BACK = (76.5, 69.6)        # under the RS485 module, right of its pins
exec(open(os.path.join(HERE, "..", "lib", "pico_rs485_silk.py")).read())

# --- notes on the back: top left (no tabs on this board) ---
BACK = pcbnew.B_SilkS
for k, txt in enumerate((
        "LEDS: GP15..GP8 -> ULN2803A -> J1 OUT1-8",
        "panel: V+ -> R -> LED -> OUTn (sunk)",
        "R = (12V - Vf - 0.9V) / 10 mA:",
        "red 910R, green 820R",
        "SENSORS: SIG x 22k / (20k + 22k) -> ADC",
        "GP26 S1  GP27 S2  GP28 5V (ratio)",
        "S5V: +5V -> F1 PTC 0.1 A",
        "PUMP: 47k + 3V3 Zener -> GP22")):
    silk(txt, 18.0, 9.2 + 1.55 * k, 0.8, layer=BACK)
