"""Generate the footprint for an INA228 on an MSOP-10 to DIP-10 adapter board,
plugged into two 1x5 female header strips, into rv_series.pretty.

The INA228 comes only in VSSOP-10 (= MSOP-10, 3 x 3 mm, 0.5 mm pitch). A
generic MSOP-10 -> DIP-10 adapter (300 mil rows, 0.1 in pitch: Proto-Advantage,
Protosupplies, Artekit, ...) brings chip pin n out on DIP pin n, so the pads
here are numbered as the chip: 1-5 down one row, 6-10 back up the other.
The adapter plugs into two 1x5 female header strips (square 0.64 mm pins), so
the holes are 1.0 mm like KiCad's PinSocket footprints.

The courtyard is the adapter board, not the socket: 18.5 mm along the rows x
13.5 mm across (the Proto-Advantage adapter is 17.78 x 12.7 mm, Artekit's
14.1 x 11.2 mm), centred on the pin array, so nothing tall sits under it.

    "%LOCALAPPDATA%\\Programs\\KiCad\\10.0\\bin\\python.exe" make_ina228_adapter_footprint.py
"""
import os

NAME = "INA228_MSOP10-DIP10_Adapter_W7.62mm_Socket"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "rv_series.pretty", NAME + ".kicad_mod")

ROW = 7.62
PITCH = 2.54
PAD, DRILL = 1.7, 1.0
CX, CY = ROW / 2, 2 * PITCH          # centre of the pin array
HX, HY = 6.75, 9.25                   # courtyard half sizes (adapter + 0.4 mm)
SX, SY = 6.35, 8.89                   # silk: adapter outline


def pin_xy(n):
    return (0.0, (n - 1) * PITCH) if n <= 5 else (ROW, (10 - n) * PITCH)


lines = [
    f'(footprint "{NAME}" (version 20221018) (generator pcbnew) (layer "F.Cu")',
    '  (descr "INA228 (VSSOP-10) on a generic MSOP-10 to DIP-10 adapter (300 mil, 0.1 in), '
    'in two 1x5 female header strips; courtyard = adapter board 18.5 x 13.5 mm")',
    '  (tags "INA228 MSOP-10 DIP-10 adapter socket")',
    '  (attr through_hole)',
    f'  (fp_text reference "REF**" (at {CX:.2f} {CY - SY - 1.2:.2f}) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
    f'  (fp_text value "INA228" (at {CX:.2f} {CY:.2f} 90) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))',
    # fab: the adapter board and the two header strips
    f'  (fp_rect (start {CX - SX:.3f} {CY - SY:.3f}) (end {CX + SX:.3f} {CY + SY:.3f}) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
    f'  (fp_rect (start -1.27 -1.27) (end 1.27 {4 * PITCH + 1.27:.3f}) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
    f'  (fp_rect (start {ROW - 1.27:.3f} -1.27) (end {ROW + 1.27:.3f} {4 * PITCH + 1.27:.3f}) (stroke (width 0.1) (type solid)) (fill none) (layer "F.Fab"))',
    # silk: the adapter outline, with a notch mark at the pin-1 end
    f'  (fp_rect (start {CX - SX:.3f} {CY - SY:.3f}) (end {CX + SX:.3f} {CY + SY:.3f}) (stroke (width 0.12) (type solid)) (fill none) (layer "F.SilkS"))',
    f'  (fp_line (start -1.6 -1.9) (end 1.6 -1.9) (stroke (width 0.25) (type solid)) (layer "F.SilkS"))',
    f'  (fp_rect (start {CX - HX:.3f} {CY - HY:.3f}) (end {CX + HX:.3f} {CY + HY:.3f}) (stroke (width 0.05) (type solid)) (fill none) (layer "F.CrtYd"))',
]
for n in range(1, 11):
    x, y = pin_xy(n)
    shape = "rect" if n == 1 else "circle"
    lines.append(f'  (pad "{n}" thru_hole {shape} (at {x:.3f} {y:.3f}) (size {PAD} {PAD}) (drill {DRILL}) (layers "*.Cu" "*.Mask"))')
lines.append(')')
open(OUT, "w", encoding="utf-8").write("\n".join(lines) + "\n")
print("wrote", OUT)
