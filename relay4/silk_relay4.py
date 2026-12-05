# Silkscreen for the 4 x T9A relay board (exec'd by build_relay4.py)

silk("100-square RELAY4 v1", 49.7, 3.4, 1.0)

# --- power and IN header (left) ------------------------------------------
# IN legend in the free top-left corner, right above J1
for k, txt in enumerate(("IN (J1)", "1,3: V+", "5,7,9,11:", "K1-K4", "13-19: to THRU", "even: GND")):
    silk(txt, 8.0, 10.6 + 1.7 * k, 0.8)
# 12 V input: tabs on the lower-left edge, below J1
for k, txt in enumerate(("12V IN: max 0.7 A", "(0.35 A + THRU bd)")):
    silk(txt, 8.0, 63.2 + 1.6 * k, 0.8)

# --- THRU header (right) ---------------------------------------------------
for k, txt in enumerate(("THRU (J2)", "1,3: V+", "5-11: IN 13-19", "13-19: n/c", "even: GND", "2nd board here", "= relays 5-8")):
    silk(txt, 91.5, 63.4 + 1.7 * k, 0.8)

# --- load wiring note (centre gap) ------------------------------------------
for k, txt in enumerate(("LOADS: use the 6.35 mm tabs", "on each relay, NOT this PCB",
                         "NO contact: 20 A @ 28 VDC,", "30 A @ 240 VAC",
                         "LED on = relay energized")):
    silk(txt, 45.0, 40.4 + 1.7 * k, 0.8)

# --- references: relays only --------------------------------------------------
for ref, fp in fps.items():
    r = fp.Reference()
    r.SetTextSize(P(1.2, 1.2))
    r.SetTextThickness(mm(0.18))
    r.SetVisible(ref.startswith("K"))

# --- back: coil / LED / current math (mirrored) ----------------------------------
BACK = pcbnew.B_SilkS
for k, txt in enumerate(("RELAY BOARD MATH",
                         "coil (D type) 144 ohm,",
                         "83 mA @ 12 V, 1 W",
                         "12V max = relays x 83 mA",
                         "+ LEDs (2k2 = 4.5 mA)",
                         "LED R = (12V - 2V) / I")):
    silk(txt, 45.0, 40.0 + 1.6 * k, 0.85 if k == 0 else 0.8, layer=BACK)

# --- 12 V input tabs (lower-left edge): J50 GND, J5 +12V; D1 blocks a reversed supply ---
silk("J50 GND", 11.6, 71.0, 0.8)
silk("fuse 2 A", 11.6, 77.0, 0.8)
silk("J5 +12V", 11.6, 83.0, 0.8)
