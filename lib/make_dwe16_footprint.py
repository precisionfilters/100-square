"""Generate the PCB footprint for TI's DWE0016A package (16-pin wide-body SOIC,
used by the AMC3330 isolated amplifier) with TI's "HV / isolation option"
land pattern, into rv_series.pretty.

From the AMC3330 datasheet (SBASA34B), DWE0016A example board layout:
  - IPC-7351 nominal: pads 2.0 x 0.6 mm, rows 9.3 mm apart -> 7.3 mm creepage
  - HV / isolation option: pads 1.65 x 0.6 mm, rows 9.75 mm apart -> 8.1 mm
    clearance/creepage between the two pad rows (used here)
  - 1.27 mm pitch, body 7.5 x 10.3 mm

For hand soldering (BOARD_SERIES.md section 3a) the pads are lengthened
OUTWARD to 2.6 mm: their inner ends stay where TI puts them, so the 8.1 mm
between the rows is unchanged.

Pins 1-8 (high side) down the left column, 9-16 (low side) up the right
column, pin 1 top left, as KiCad's SOIC-16W footprint. The 3D model is
KiCad's own SOIC-16W body.

    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" make_dwe16_footprint.py
"""
import os

NAME = "TI_DWE0016A_SOIC-16W_7.5x10.3mm_P1.27mm_HV_HandSolder"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "rv_series.pretty", NAME + ".kicad_mod")

INNER = 9.75 / 2 - 1.65 / 2   # inner pad ends at x = -/+4.05 (TI HV pattern: 8.1 mm apart)
PL, PW = 2.6, 0.6       # pad length (x, lengthened outward), width (y)
ROW = INNER + PL / 2    # pad centres at x = -/+5.35
PITCH = 1.27
BX, BY = 7.5 / 2, 10.3 / 2
CX, CY = ROW + PL / 2 + 0.25, BY + 0.25     # courtyard half sizes


def pad_y(k):           # k = 0..7 from the top
    return -3.5 * PITCH + k * PITCH


lines = [
    f'(footprint "{NAME}" (version 20221018) (generator pcbnew) (layer "F.Cu")',
    '  (descr "TI DWE0016A 16-pin wide SOIC, HV / isolation option land pattern '
    '(8.1 mm creepage between pad rows), pads lengthened outward for hand soldering, AMC3330 datasheet SBASA34B")',
    '  (tags "SOIC-16W DWE AMC3330 isolation HV")',
    '  (attr smd)',
    f'  (fp_text reference "REF**" (at 0 {-CY - 1.0:.3f}) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
    f'  (fp_text value "{NAME}" (at 0 {CY + 1.0:.3f}) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))',
    f'  (fp_poly (pts (xy {-BX + 1:.3f} {-BY:.3f}) (xy {BX:.3f} {-BY:.3f}) (xy {BX:.3f} {BY:.3f}) (xy {-BX:.3f} {BY:.3f}) '
    f'(xy {-BX:.3f} {-BY + 1:.3f})) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
    # silk: top and bottom edges of the body, pin-1 tick
    f'  (fp_line (start {-BX:.3f} {-BY - 0.11:.3f}) (end {BX:.3f} {-BY - 0.11:.3f}) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))',
    f'  (fp_line (start {-BX:.3f} {BY + 0.11:.3f}) (end {BX:.3f} {BY + 0.11:.3f}) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))',
    f'  (fp_line (start {-BX:.3f} {-BY - 0.11:.3f}) (end {-ROW - PL / 2:.3f} {-BY - 0.11:.3f}) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))',
    f'  (fp_rect (start {-CX:.3f} {-CY:.3f}) (end {CX:.3f} {CY:.3f}) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))',
]
for k in range(8):
    lines.append(f'  (pad "{k + 1}" smd roundrect (at {-ROW:.3f} {pad_y(k):.3f}) (size {PL} {PW}) '
                 '(layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.25))')
for k in range(8):
    lines.append(f'  (pad "{16 - k}" smd roundrect (at {ROW:.3f} {pad_y(k):.3f}) (size {PL} {PW}) '
                 '(layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.25))')
lines += [
    '  (model "${KICAD10_3DMODEL_DIR}/Package_SO.3dshapes/SOIC-16W_7.5x10.3mm_P1.27mm.step"',
    '    (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))',
    ')',
]
open(OUT, "w", encoding="utf-8").write("\n".join(lines) + "\n")
print("wrote", OUT)
