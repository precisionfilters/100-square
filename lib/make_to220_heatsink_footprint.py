"""Generate a TO-220-3 (vertical) + Aavid 576802B03900G clip-on heatsink
footprint into rv_series.pretty, so the MOSFET and its heatsink share one
courtyard (the two library footprints overlap when placed together).

Geometry from KiCad's own footprints:
  - TO-220-3_Vertical: pads 2.54 mm apart, 1.1 mm drill, 1.905 x 2.0 mm pads;
    body 4.4 mm deep, its metal back 3.15 mm behind the pin row.
  - Heatsink_AAVID_576802B03900G: one solder pin (1.1 x 2.28 mm slot) at the
    heatsink's back plate; the TO-220's metal back rests on the plate 0.45 mm
    in front of that pin; wings flare forward to 12.4 mm; courtyard
    -1.55 .. 12.55 x +/-7.49 mm around the pin.

So with the pins along Y and the heatsink behind them (-X): heatsink pin at
x = -(0.45 + 3.15) = -3.6. Pin 1 (G) at y = +2.54, 2 (D) at 0, 3 (S) at
-2.54: KiCad's TO-220-3_Vertical turned 90 degrees, tab toward -X. The
heatsink pin is pad "2" too: the clip presses the heatsink onto the drain
tab, so it is at drain potential, and soldering it adds a drain connection.

    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" make_to220_heatsink_footprint.py
"""
import os

NAME = "TO-220-3_Vertical_Heatsink_Aavid_576802B"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "rv_series.pretty", NAME + ".kicad_mod")

HSX = -3.6                    # heatsink pin x (its plate is at HSX +/- 0.4)
P = 2.54
BACK, FRONT = -3.15, 1.25     # TO-220 body, x
BODY_W = 5.0                  # half width of the TO-220 body (10 mm)


def hs(x):                    # heatsink-frame x -> footprint x
    return round(x + HSX, 3)


def line(x1, y1, x2, y2, layer, w):
    return (f'  (fp_line (start {x1} {y1}) (end {x2} {y2}) (stroke (width {w}) (type solid)) '
            f'(layer "{layer}"))')


L = [
    f'(footprint "{NAME}" (version 20221018) (generator pcbnew) (layer "F.Cu")',
    '  (descr "TO-220-3 vertical with an Aavid/Boyd 576802B03900G clip-on heatsink (27.3 C/W); '
    'heatsink solder pin = drain. From KiCad TO-220-3_Vertical + Heatsink_AAVID_576802B03900G")',
    '  (tags "TO-220 heatsink 576802")',
    '  (attr through_hole)',
    '  (fp_text reference "REF**" (at 2.5 -8.6 0) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
    f'  (fp_text value "{NAME}" (at 2.5 8.6 0) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))',
    # fab: TO-220 body and tab, heatsink outline
    f'  (fp_rect (start {BACK} {-BODY_W}) (end {FRONT} {BODY_W}) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
    line(BACK + 1.27, -BODY_W, BACK + 1.27, BODY_W, "F.Fab", 0.1),
    line(hs(-0.405), -6.35, hs(-0.405), 6.35, "F.Fab", 0.1),
    line(hs(-0.405), -6.35, hs(12.295), -7.24, "F.Fab", 0.1),
    line(hs(-0.405), 6.35, hs(12.295), 7.24, "F.Fab", 0.1),
    line(hs(12.295), -7.24, hs(12.295), 7.24, "F.Fab", 0.1),
    # silk: heatsink outline (as the library footprint) and the TO-220 front
    line(hs(-0.515), -6.46, hs(-0.515), -2.1, "F.SilkS", 0.12),
    line(hs(-0.515), 2.1, hs(-0.515), 6.46, "F.SilkS", 0.12),
    line(hs(-0.515), -6.46, hs(12.405), -7.35, "F.SilkS", 0.12),
    line(hs(-0.515), 6.46, hs(12.405), 7.35, "F.SilkS", 0.12),
    line(hs(12.405), -7.35, hs(12.405), 7.35, "F.SilkS", 0.12),
    line(FRONT + 0.12, -BODY_W, FRONT + 0.12, -3.6, "F.SilkS", 0.12),
    line(FRONT + 0.12, 3.6, FRONT + 0.12, BODY_W, "F.SilkS", 0.12),
    # courtyard: the heatsink's
    f'  (fp_rect (start {hs(-1.55)} -7.49) (end {hs(12.55)} 7.49) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))',
    # pads: 1 G, 2 D, 3 S, heatsink pin = 2
    f'  (pad "1" thru_hole rect (at 0 {P}) (size 2.0 1.905) (drill 1.1) (layers "*.Cu" "*.Mask"))',
    '  (pad "2" thru_hole oval (at 0 0) (size 2.0 1.905) (drill 1.1) (layers "*.Cu" "*.Mask"))',
    f'  (pad "3" thru_hole oval (at 0 {-P}) (size 2.0 1.905) (drill 1.1) (layers "*.Cu" "*.Mask"))',
    f'  (pad "2" thru_hole oval (at {HSX} 0) (size 2.6 3.78) (drill oval 1.1 2.28) (layers "*.Cu" "*.Mask"))',
    # 3D: KiCad's models; the TO-220 turned so its pin 1 sits at (0, +2.54)
    '  (model "${KICAD10_3DMODEL_DIR}/Package_TO_SOT_THT.3dshapes/TO-220-3_Vertical.step"',
    f'    (offset (xyz 0 {-P} 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 -90)))',
    '  (model "${KICAD10_3DMODEL_DIR}/Heatsink.3dshapes/Heatsink_AAVID_576802B03900G.step"',
    f'    (offset (xyz {HSX} 0 0)) (scale (xyz 1 1 1)) (rotate (xyz 0 0 0)))',
    ')',
]
open(OUT, "w", encoding="utf-8").write("\n".join(L) + "\n")
print("wrote", OUT)
