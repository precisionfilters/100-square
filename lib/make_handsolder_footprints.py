"""Hand-soldering versions of dual-row surface-mount footprints, for the
parts in the series that have no through-hole version (BOARD_SERIES.md
section 3a), written into rv_series.pretty.

Each pad is lengthened OUTWARD only: its inner end (under the package) stays
where the standard IPC land pattern puts it, so pin pitch and row spacing are
unchanged and the outer end leaves room for the iron and a fillet you can
see.

    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" make_handsolder_footprints.py

(The AMC3330's DWE0016A footprint has its own generator,
make_dwe16_footprint.py, because it starts from TI's HV land pattern.)
"""
import os

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "rv_series.pretty")

# name, pins, pitch, inner end of the pads (mm from centre), pad length,
# pad width, body half x, body half y, 3D model, description
PARTS = [
    ("SOIC-8_3.9x4.9mm_P1.27mm_HandSolder", 8, 1.27, 1.5, 2.7, 0.6, 1.95, 2.45,
     "Package_SO.3dshapes/SOIC-8_3.9x4.9mm_P1.27mm.step",
     "SOIC-8 3.9 x 4.9 mm, 1.27 mm pitch (JEDEC MS-012AA; KiCad's IPC pads have "
     "their inner ends at 1.5 mm), pads lengthened outward to 2.7 mm for hand "
     "soldering. MAX31855 (tc4)"),
    ("TSSOP-16_4.4x5mm_P0.65mm_HandSolder", 16, 0.65, 2.125, 2.3, 0.4, 2.2, 2.5,
     "Package_SO.3dshapes/TSSOP-16_4.4x5mm_P0.65mm.step",
     "TSSOP-16 4.4 x 5.0 mm, 0.65 mm pitch (JEDEC MO-153; KiCad's IPC pads have "
     "their inner ends at 2.125 mm), pads lengthened outward to 2.3 mm for hand "
     "soldering. ADS1220 (ohm1)"),
    ("SOIC-14_3.9x8.7mm_P1.27mm_HandSolder", 14, 1.27, 1.5, 2.7, 0.6, 1.95, 4.35,
     "Package_SO.3dshapes/SOIC-14_3.9x8.7mm_P1.27mm.step",
     "SOIC-14 3.9 x 8.7 mm, 1.27 mm pitch (JEDEC MS-012AB; KiCad's IPC pads have "
     "their inner ends at 1.5 mm), pads lengthened outward to 2.7 mm for hand "
     "soldering. Was fresh2's MCP3424; no board uses it since 2026-12-07"),
    # Murata's recommended pads (SCL3300-D01 datasheet, Doc. 4921 rev. 4,
    # figure 11): 0.61 x 0.98 mm, 1.0 mm pitch, 7.87 mm over the outer ends,
    # so the inner ends sit 2.955 mm from the centre. Body 8.6 x 7.0 mm (7.6
    # over the leads), 3.3 mm tall; pins 1-6 along one long side, 7-12 back
    # along the other (counter-clockwise, as an IC).
    ("Murata_SCL3300_DFL-12_8.6x7.6mm_P1.0mm_HandSolder", 12, 1.0, 2.955, 2.0, 0.61, 3.5, 4.3,
     None,
     "Murata SCx3300 12-pin flat-lead package (SCL3300-D01 inclinometer), "
     "Murata's pads (0.61 x 0.98 mm, 1.0 mm pitch, 7.87 mm over the outer "
     "ends) lengthened outward to 2.0 mm for hand soldering. fresh2"),
]


def footprint(name, pins, pitch, inner, plen, pw, bx, by, model, descr):
    half = pins // 2
    row = inner + plen / 2
    cx, cy = row + plen / 2 + 0.25, max(by, (half - 1) * pitch / 2 + pw / 2) + 0.25
    out = [
        f'(footprint "{name}" (version 20221018) (generator pcbnew) (layer "F.Cu")',
        f'  (descr "{descr}")',
        f'  (tags "hand soldering {name}")',
        '  (attr smd)',
        f'  (fp_text reference "REF**" (at 0 {-cy - 1.0:.3f}) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
        f'  (fp_text value "{name}" (at 0 {cy + 1.0:.3f}) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))',
        f'  (fp_poly (pts (xy {-bx + 1:.3f} {-by:.3f}) (xy {bx:.3f} {-by:.3f}) (xy {bx:.3f} {by:.3f}) (xy {-bx:.3f} {by:.3f}) '
        f'(xy {-bx:.3f} {-by + 1:.3f})) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
        f'  (fp_line (start {-bx:.3f} {-by - 0.11:.3f}) (end {bx:.3f} {-by - 0.11:.3f}) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))',
        f'  (fp_line (start {-bx:.3f} {by + 0.11:.3f}) (end {bx:.3f} {by + 0.11:.3f}) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))',
        f'  (fp_line (start {-bx:.3f} {-by - 0.11:.3f}) (end {-cx + 0.25:.3f} {-by - 0.11:.3f}) (stroke (width 0.12) (type solid)) (layer "F.SilkS"))',
        f'  (fp_rect (start {-cx:.3f} {-cy:.3f}) (end {cx:.3f} {cy:.3f}) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))',
    ]
    for k in range(half):
        y = -(half - 1) * pitch / 2 + k * pitch
        out.append(f'  (pad "{k + 1}" smd roundrect (at {-row:.3f} {y:.3f}) (size {plen} {pw}) '
                   '(layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.25))')
        out.append(f'  (pad "{pins - k}" smd roundrect (at {row:.3f} {y:.3f}) (size {plen} {pw}) '
                   '(layers "F.Cu" "F.Paste" "F.Mask") (roundrect_rratio 0.25))')
    if model:
        out += [f'  (model "${{KICAD10_3DMODEL_DIR}}/{model}"',
                '    (offset (xyz 0 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))']
    out.append(')')
    path = os.path.join(OUT, name + ".kicad_mod")
    open(path, "w", encoding="utf-8").write("\n".join(out) + "\n")
    print("wrote", path, f"courtyard +/-{cx:.2f} x +/-{cy:.2f}")


for p in PARTS:
    footprint(*p)
