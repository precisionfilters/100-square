# Silkscreen for LPS1 (exec'd by build_lps1.py through pcb_finish.py)

silk("100-square LPS1 v1", 34.0, 2.6, 1.0)

for ref, fp in fps.items():
    fp.Reference().SetVisible(False)

# U1's tab overhangs the top edge by 1 mm (for the heatsink): drop the parts
# of its outline that would print over or beyond the edge
for it in list(fps["U1"].GraphicalItems()):
    if it.GetLayer() == pcbnew.F_SilkS and pcbnew.ToMM(it.GetBoundingBox().GetTop()) < 0.8:
        fps["U1"].Remove(it)

# the diode footprints' own "A" letters land on neighbours; the band / circle
# on the silk still marks the cathode
for ref in ("D1", "D2", "D3", "D4", "D5", "D6", "D9"):
    for it in list(fps[ref].GraphicalItems()):
        if isinstance(it, pcbnew.PCB_TEXT) and it.GetText() in ("A", "K"):
            fps[ref].Remove(it)

# --- tabs ------------------------------------------------------------------------
for y, txt in ((20.0, "AC IN"), (34.0, "AC IN"), (58.0, "EARTH")):
    silk(txt, 2.2, y, 1.0, rot=90)
for y, txt in ((20.0, "+ OUT1"), (32.0, "0V"), (44.0, "+ OUT2"), (56.0, "0V"), (68.0, "+ OUT3"), (80.0, "0V")):
    silk(txt, 98.1, y, 1.0, rot=90)
silk("BRIDGE 4 x SB560", 12.6, 27.25, 0.8, rot=90)
silk("JP5 0V-EARTH", 6.8, 71.27, 0.8, rot=90)

# --- fuses -----------------------------------------------------------------------
silk("F1 MAIN 5A", 34.0, 12.3, 0.8)
for y, txt in ((16.5, "F2 OUT1"), (39.5, "F3 OUT2"), (62.5, "F4 OUT3")):
    silk(txt, 76.2, y, 0.8, rot=90)

# --- LEDs ------------------------------------------------------------------------
silk("4k7", 28.27, 17.4, 0.8)
silk("FUSE", 34.27, 18.3, 0.8)
silk("1k5", 39.77, 17.4, 0.8)
silk("OUT", 45.27, 18.3, 0.8)

# --- regulator -------------------------------------------------------------------
silk("120", 47.4, 8.5, 0.8)
silk("100n", 65.3, 3.8, 0.8)

# --- voltage select --------------------------------------------------------------
for y, txt in ((21.0, "360"), (25.0, "390"), (29.0, "270")):
    silk(txt, 39.6, y, 0.8)
silk("REG", 51.5, 18.6, 0.8)
silk("BAR", 57.0, 18.6, 0.8)
silk("5V", 60.3, 22.27, 0.9)
silk("9V", 60.3, 30.27, 0.9)
for k, txt in enumerate(("OUTPUT VOLTAGE",
                         "12V: no jumpers",
                         "9V: JP1 + JP2",
                         "5V: JP3 + JP4",
                         "9V/5V: solder links",
                         "transformer: back")):
    silk(txt, 31.0, 44.0 + 1.5 * k, 0.8 if k else 0.9)

# --- crowbar ---------------------------------------------------------------------
for y, txt in ((35.0, "2k67"), (39.0, "3k40"), (43.0, "3k01"), (47.0, "1k"), (51.0, "10k")):
    silk(txt, 39.4, y, 0.8)
silk("100n", 56.6, 39.0, 0.8)
silk("2k00", 56.6, 43.0, 0.8)
silk("TL431", 53.54, 51.1, 0.8)
silk("BC327", 53.54, 58.3, 0.8)
silk("100", 63.9, 53.0, 0.8)
silk("1k", 63.6, 57.0, 0.8)
silk("BT152 SCR", 67.54, 33.4, 0.8)
silk("1N5822", 66.54, 41.8, 0.8)
silk("4k7", 33.0, 61.0, 0.8)

# --- back: the math (mirrored, so it reads with the board flipped) -------------
BACK = pcbnew.B_SilkS


def block(x, y0, lines, size=0.8, pitch=1.3):
    for k, txt in enumerate(lines):
        if txt:
            silk(txt, x, y0 + pitch * k, size, layer=BACK)


# under the two snap-in capacitors: above their pins, then below
block(41.0, 63.6, ("OUTPUT: Vout = 1.25 x (1 + R2 / 120R)",
                   "12V: R2 = 360 + 390 + 270 = 1020R: 11.88 V",
                   "9V: JP1 shorts the 270: 750R: 9.06 V",
                   "5V: JP3 shorts 390 + 270: 360R: 5.00 V",
                   "CROWBAR: 2.495 x (1 + Rtop / 2k00)",
                   "12V: 2k67 + 3k40 + 3k01: 13.8 V",
                   "9V: JP2 shorts 2k67: 10.5 V",
                   "5V: JP4 shorts 2k67 + 3k40: 6.25 V",
                   "fires the SCR across U1's input: F1",
                   "blows, D6 pulls OUT down: FUSE LED on"))
block(41.0, 82.2, ("TRANSFORMER (120 V primary, 120 VA):",
                   "12V out: 15 VAC   9V: 12 VAC   5V: 9 VAC",
                   "5V from 15 VAC: 1.4 A max (U1 heat)",
                   "primary: T1.6A slow-blow, switch, IEC",
                   "U1: heatsink 0.7 C/W on its tab, 1 mm",
                   "over the top edge; mica + grease (tab = OUT)",
                   "JP5: 0V to EARTH on ONE supply only"))
# left of the crowbar, behind the voltage table
block(32.5, 21.0, ("U1 LM338T",
                   "R11 120R",
                   "D5 1N4001",
                   "D6 1N5401",
                   "C11 10u 50V X7R",
                   "C12 C14 100n",
                   "C13 470u 25V",
                   "D9 1N5822",
                   "",
                   "C1 C2 10,000u",
                   "35V snap-in",
                   "R43 4k7 0.5W",
                   "bleeder"), size=0.8, pitch=1.4)
