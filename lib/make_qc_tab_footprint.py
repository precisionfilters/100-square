"""Generate the PCB footprint for a Keystone 1287-ST (or 1287) 0.250" (6.35 mm)
male quick-fit tab, standing upright, into rv_series.pretty.

From the Keystone catalogue page (lib/datasheets/K75p65.pdf, cat. no. 1287-ST):
  - blade .250 [6.4] wide x .032 [.81] thick, .552 [14.0] tall
  - shoulder .312 [7.9] wide (along the blade)
  - two solder legs .045-.050 [1.14-1.27] wide, .200 [5.1] apart, in line with
    the blade; recommended holes .052 [1.3] dia
  - 1287-ST: a lanced foot between the legs, .120 [3.1] across (REF), holds it
    upright while soldering; it needs no hole.

The footprint origin is the middle of the tab; the blade runs along Y. Both
legs are pad "1". Holes are 1.4 mm finished (the datasheet's 1.3 plus room
for plating tolerance: the leg's diagonal is about 1.4 mm). Large pads, as the
tab carries up to 20 A.

    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" make_qc_tab_footprint.py
"""
import os

NAME = "Keystone_1287-ST_QuickFit_6.35mm_Vertical"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "rv_series.pretty", NAME + ".kicad_mod")

LEG = 5.08 / 2          # legs at y = -2.54 and +2.54
DRILL = 1.4
PAD = 2.8
SHOULDER = 7.9 / 2      # half the shoulder width (along y)
BLADE_T = 0.81 / 2
FOOT = 3.1 / 2          # lanced foot, half width (along x)

lines = [
    f'(footprint "{NAME}" (version 20221018) (generator pcbnew) (layer "F.Cu")',
    '  (descr "Keystone 1287-ST Sturdi-Mount 0.250in (6.35 mm) male quick-fit PCB tab, vertical; '
    'two legs 5.08 mm apart; Keystone catalogue p.65 (K75p65.pdf)")',
    '  (tags "faston quick connect quick-fit tab 6.35mm 0.250 Keystone 1287 1287-ST")',
    '  (attr through_hole)',
    '  (fp_text reference "REF**" (at 3.2 0 90) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
    f'  (fp_text value "{NAME}" (at -3.2 0 90) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))',
    # fab: shoulder and blade seen from above, plus the foot
    f'  (fp_rect (start {-BLADE_T:.3f} {-SHOULDER:.3f}) (end {BLADE_T:.3f} {SHOULDER:.3f}) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
    f'  (fp_rect (start {-FOOT:.3f} -0.8) (end {FOOT:.3f} 0.8) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
    # silk: the blade as a bar between the legs (outside the pads)
    f'  (fp_line (start 0 {-(LEG - PAD / 2 - 0.25):.3f}) (end 0 {LEG - PAD / 2 - 0.25:.3f}) (stroke (width 0.5) (type solid)) (layer "F.SilkS"))',
    f'  (fp_line (start -0.6 {-(SHOULDER + 0.3):.3f}) (end 0.6 {-(SHOULDER + 0.3):.3f}) (stroke (width 0.15) (type solid)) (layer "F.SilkS"))',
    f'  (fp_line (start -0.6 {SHOULDER + 0.3:.3f}) (end 0.6 {SHOULDER + 0.3:.3f}) (stroke (width 0.15) (type solid)) (layer "F.SilkS"))',
    # courtyard: shoulder length x foot width (pads stick out further across)
    f'  (fp_rect (start {-max(FOOT, PAD / 2) - 0.25:.3f} {-SHOULDER - 0.25:.3f}) (end {max(FOOT, PAD / 2) + 0.25:.3f} {SHOULDER + 0.25:.3f}) '
    '(stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))',
    f'  (pad "1" thru_hole circle (at 0 {-LEG:.3f}) (size {PAD} {PAD}) (drill {DRILL}) (layers "*.Cu" "*.Mask"))',
    f'  (pad "1" thru_hole circle (at 0 {LEG:.3f}) (size {PAD} {PAD}) (drill {DRILL}) (layers "*.Cu" "*.Mask"))',
    ')',
]
open(OUT, "w", encoding="utf-8").write("\n".join(lines) + "\n")
print("wrote", OUT)
