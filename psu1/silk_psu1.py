# Silkscreen for PSU1 (exec'd by build_psu1.py through pcb_finish.py)

silk("100-square PSU1 v1", 30.0, 2.6, 1.0)

for ref, fp in fps.items():
    fp.Reference().SetVisible(False)

# the DO-41 footprints' "A"/"K" pin letters collide with neighbours here; the
# cathode band on the silk still marks them
for ref in ("D14", "D16", "D20"):
    for it in list(fps[ref].GraphicalItems()):
        if isinstance(it, pcbnew.PCB_TEXT) and it.GetText() in ("A", "K"):
            fps[ref].Remove(it)

# --- LED legend, under each LED ------------------------------------------------
for x, txt in zip(LEDX, ("AC", "OUT", "ON BAT", "CHG", "BAT OFF", "BAT REV", "FUSE")):
    silk(txt, x + 1.27, 12.6, 0.8)

# --- JP1 ---------------------------------------------------------------------------
silk("CHARGE", 7.3, 12.8, 0.8, rot=90)

# --- tabs ----------------------------------------------------------------------------
# right edge, outside the tabs (reads bottom to top)
for y, txt in ((14.0, "VIN-"), (26.0, "BAT-"), (38.0, "OUT-"), (50.0, "OUT-"), (62.0, "OUT+"), (74.0, "OUT+")):
    silk(txt, 98.1, y, 1.0, rot=90)
silk("VIN+  supply +V", 15.3, 71.5, 0.8, rot=90)
silk("BAT+", 47.7, 69.0, 1.0, rot=90)
silk("20 A fuse at batt", 46.0, 69.0, 0.8, rot=90)
silk("F1: 15 A ATO breaker, Type I", 58.5, 95.6, 0.8)

# --- back: the math (mirrored, so it reads with the board flipped) -------------------
BACK = pcbnew.B_SilkS


def block(x, y0, lines, size=0.7, pitch=1.25):
    for k, txt in enumerate(lines):
        if txt:
            silk(txt, x, y0 + pitch * k, size, layer=BACK)


# along the bottom, on the OUT lane (0.8 mm text is about 0.67 mm a character)
block(54.0, 90.4, ("THRESHOLDS (TL431 REF 2.495 V)",
                   "VREF = 2.495 x (1 + 10k/10k) = 4.99 V",
                   "AC on: 2.495 x 56.3k / 9.9k = 14.19 V",
                   "(10k || 1M = 9.9k); AC off < 13.96 V",
                   "BAT: off < 11.6 V, on > 13.0 V"), size=0.8, pitch=1.3)
# on the OUTF lane (right)
block(86.6, 59.0, ("CHARGER",
                   "2.495 x (1 +",
                   "22k6/4k99)",
                   "= 13.80 V float",
                   "I = (14.45 V",
                   "- Vbat) / 5.6R",
                   "0.12 A @ 13.8 V",
                   "off < 10 V batt",
                   "",
                   "LEDS",
                   "(14 V - 2 V)",
                   "/ 4.7k = 2.5 mA",
                   "",
                   "GATES",
                   "VPUMP = 2 VCTL",
                   "- 2.6 V = 26 V",
                   "30 V clamp",
                   "Vgs 15 V zeners",
                   "AC on 15 ms",
                   "after AC OK"), size=0.8, pitch=1.4)
# on the S_A lane
block(32.0, 64.5, ("SUPPLY",
                   "LRS-200-15",
                   "115 V switch",
                   "V ADJ 14.9 V",
                   "fused C14 inlet",
                   "T6.3 A slow",
                   "-V to FG: gnd",
                   "12 AWG wiring"), size=0.8, pitch=1.4)
# on the S_B lane
block(64.0, 61.0, ("BATTERY",
                   "100k / 25.5k",
                   "340k hysteresis",
                   "20 A ATO fuse",
                   "at battery +",
                   "",
                   "bare lanes:",
                   "12 AWG wire may",
                   "be soldered on"), size=0.8, pitch=1.4)
