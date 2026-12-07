# Silkscreen: legends and reference placement (exec'd by build_tilt6.py)

silk("100-square TILT6 v1", 22.0, 2.4, 1.2)
silk("trailer level panel", 22.0, 4.7, 0.8)

# --- the cross: what each LED means ---
for n in (1, 3):
    (x, y), _, _ = LEDS[n]
    silk("LOW", x, y - 7.6, 1.4)
silk("FRONT LOW", CX - 14.0, CY - ARM, 1.4)
silk("REAR LOW", CX - 14.0, CY + ARM, 1.4)
silk("LEVEL", CX, CY - 7.6, 1.4)
silk("WIDTH", CX - 7.0, CY + 7.4, 0.9)
silk("LENGTH", CX + 7.0, CY + 7.4, 0.9)
# resistor values beside each resistor (fitting aid)
for n, (x, y) in R_POS.items():
    silk(LEDS[n][2], x + 1.27, y + 2.6, 0.8)

# how to read it (bottom right)
for k, txt in enumerate(("green: level",
                         "red: that side low,",
                         "steady > 1 deg,",
                         "blinking 0.3-1 deg",
                         "both greens fast:",
                         "tilt sensor fault")):
    silk(txt, 83.0, 64.0 + 1.7 * k, 0.8)

# --- J1 (left edge) ---
for k, txt in enumerate(("LEVEL LEDS", "to FRESH2 J1", "1,3: V+ 12V", "5-15: OUT1-6",
                         "17,19: n/c", "even: n/c")):
    silk(txt, 5.4, 61.0 + 1.7 * k, 0.9 if k == 0 else 0.8)

# references: hidden (the legends say what each LED is)
for ref, fp in fps.items():
    fp.Reference().SetVisible(False)

# --- back: wiring and resistor math ---
BACK = pcbnew.B_SilkS
for k, txt in enumerate((
        "EACH LED: V+ -> R -> LED -> OUTn",
        "(fresh2's ULN2803A sinks it)",
        "R = (12V - Vf - 0.9V) / 10 mA:",
        "red 910R (Vf 2.0V)",
        "green 820R (Vf 2.1-3.0V)",
        "even pins n/c: a backwards",
        "ribbon leaves the LEDs off",
        "which red is which: fresh2",
        "axis codes (holding 0 / 1)")):
    silk(txt, 30.0, 80.0 + 1.55 * k, 0.8, layer=BACK)
